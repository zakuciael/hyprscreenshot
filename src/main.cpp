#include "app/App.hpp"
#include "capture/ActiveWindow.hpp"
#include "helpers/Logger.hpp"
#include "helpers/OS.hpp"
#include "ocr/Engine.hpp"
#include "ocr/Languages.hpp"

#include <hyprutils/cli/ArgumentParser.hpp>
#include <hyprutils/path/Path.hpp>

#include <ctime>
#include <expected>
#include <format>
#include <optional>
#include <print>
#include <string>
#include <string_view>
#include <utility>

using namespace Hyprutils::CLI;

static bool registerOptions(CArgumentParser& parser) {
    return parser.registerBoolOption("verbose", "", "Enable more logging") &&
        parser.registerStringOption("output-dir", "o", "Where to save screenshots ($XDG_SCREENSHOTS_DIR or Pictures/Screenshots by default)") &&
        parser.registerStringOption("filename", "f", "How to name screenshots, e.g. \"%Y-%m-%d_%H-%M-%S\" (default). See strftime(3) for the format") &&
        parser.registerStringOption("decorate", "d", "Decorate the image, e.g. \"round,shadow\" or \"round=12,shadow=12\". Sizes are in logical pixels") &&
        parser.registerBoolOption("cursor", "c", "Capture the cursor, too") &&
        parser.registerStringOption("region", "r", "Capture a region without selecting it, e.g. \"10,20 300x400\". In logical pixels, same as slurp") &&
        parser.registerStringOption("monitor", "m", "Capture a monitor without selecting it, e.g. DP-1") &&
        parser.registerBoolOption("all", "a", "Capture all monitors without selecting them") &&
        parser.registerBoolOption("window", "w", "Capture the focused window without selecting it, as it is on screen. Hyprland only") &&
        parser.registerStringOption("action", "", "What to do with a region, a monitor, all of them or a window: copy, save or copy,save (default)") &&
        parser.registerStringOption("ocr", "", "Show the text in the selection, in these languages of tesseract, e.g. \"eng\" or \"eng+jpn\"") &&
        parser.registerBoolOption("stdout", "", "Write the image to stdout, instead of copying or saving it") &&
        parser.registerBoolOption("notify", "n", "Send a notification about how it went") && parser.registerBoolOption("help", "h", "Show the help menu");
}

// nullopt if the user should select something
static std::expected<std::optional<STarget>, std::string> targetFrom(CArgumentParser& parser) {
    const auto REGION  = parser.getString("region");
    const auto MONITOR = parser.getString("monitor");
    const bool ALL     = parser.getBool("all").value_or(false);
    const bool WINDOW  = parser.getBool("window").value_or(false);

    if (REGION.has_value() + MONITOR.has_value() + ALL + WINDOW > 1)
        return std::unexpected("Only one of --region, --monitor, --all and --window can be used");

    if (ALL)
        return STarget{};

    if (WINDOW) {
        const auto BOX = ActiveWindow::query();
        if (!BOX)
            return std::unexpected(std::format("Can't use --window: {}", BOX.error()));

        return STarget{.region = *BOX};
    }

    if (MONITOR)
        return STarget{.monitor = std::string{*MONITOR}};

    if (!REGION)
        return std::nullopt;

    const auto BOX = STarget::parseRegion(*REGION);
    if (!BOX)
        return std::unexpected(std::format("Failed parsing --region: {}", BOX.error()));

    return STarget{.region = *BOX};
}

static std::expected<eToolbarAction, std::string> parseAction(std::string_view str) {
    if (str == "copy")
        return TOOLBAR_ACTION_COPY;

    if (str == "save")
        return TOOLBAR_ACTION_SAVE;

    if (str == "copy,save" || str == "save,copy")
        return TOOLBAR_ACTION_COPY_AND_SAVE;

    return std::unexpected(std::format("unknown action \"{}\"", str));
}

static std::expected<void, std::string> addOCROptions(CArgumentParser& parser, SAppOptions& options) {
    const auto LANGUAGES = parser.getString("ocr");
    if (!LANGUAGES)
        return {};

    if (options.target)
        return std::unexpected("--ocr can't be used with --region, --monitor, --all or --window");

    if (parser.getBool("stdout"))
        return std::unexpected("--ocr can't be used with --stdout");

    options.ocrLanguages = OCR::parseLanguages(*LANGUAGES);
    if (options.ocrLanguages.empty())
        return std::unexpected("--ocr needs at least one language");

    auto engine = OCR::makeEngine(OCR::joinLanguages(options.ocrLanguages));
    if (!engine)
        return std::unexpected(std::format("Can't use --ocr: {}", engine.error()));

    options.ocrEngine = std::move(*engine);
    return {};
}

static std::expected<SAppOptions, std::string> optionsFrom(CArgumentParser& parser) {
    if (parser.getBool("stdout") && (parser.getString("output-dir") || parser.getString("filename")))
        return std::unexpected("--stdout doesn't save anything, so it can't be used with --output-dir or --filename");

    SAppOptions options = {
        .notify = parser.getBool("notify").value_or(false),
        .cursor = parser.getBool("cursor").value_or(false),
    };

    const auto TARGET = targetFrom(parser);
    if (!TARGET)
        return std::unexpected(TARGET.error());

    options.target = *TARGET;

    if (const auto ACTION = parser.getString("action")) {
        if (!options.target)
            return std::unexpected("--action needs one of --region, --monitor, --all and --window");

        if (parser.getBool("stdout"))
            return std::unexpected("--action can't be used with --stdout");

        const auto PARSED = parseAction(*ACTION);
        if (!PARSED)
            return std::unexpected(std::format("Failed parsing --action: {}", PARSED.error()));

        options.action = *PARSED;
    }

    const auto DECORATIONS = Output::parseDecorations(parser.getString("decorate").value_or(""));
    if (!DECORATIONS)
        return std::unexpected(std::format("Failed parsing --decorate: {}", DECORATIONS.error()));

    options.decorations = *DECORATIONS;

    if (const auto DIR = parser.getString("output-dir")) {
        const auto RESOLVED = Hyprutils::Path::resolvePath(std::string{*DIR});
        if (!RESOLVED)
            return std::unexpected(std::format("Failed resolving --output-dir: {}", RESOLVED.error()));

        options.outputDir = *RESOLVED;
    }

    if (const auto FILENAME = parser.getString("filename")) {
        // better now than after it was drawn onto
        if (const auto NAME = Output::expandName(*FILENAME, std::time(nullptr)); !NAME)
            return std::unexpected(std::format("Can't use --filename: {}", NAME.error()));

        options.filename = *FILENAME;
    }

    if (const auto ADDED = addOCROptions(parser, options); !ADDED)
        return std::unexpected(ADDED.error());

    return options;
}

int main(int argc, const char** argv) {
    CArgumentParser parser({argv, sc<size_t>(argc)});

    g_logger->setLogLevel(LOG_WARN);

    if (!registerOptions(parser)) {
        g_logger->log(LOG_CRIT, "Failed registering arguments");
        return 1;
    }

    if (const auto RET = parser.parse(); !RET) {
        g_logger->log(LOG_ERR, "Failed parsing arguments: {}", RET.error());
        return 1;
    }

    if (parser.getBool("help").value_or(false)) {
        std::println("{}", parser.getDescription(std::format("hyprscreenshot v{}", HYPRSCREENSHOT_VERSION)));
        return 0;
    }

    if (parser.getBool("verbose").value_or(false))
        g_logger->setLogLevel(LOG_TRACE);

    Hyprutils::OS::CFileDescriptor stdoutFD;
    if (parser.getBool("stdout").value_or(false)) {
        // before anything is logged, that goes to stdout
        auto claimed = OS::claimStdout();
        if (!claimed) {
            g_logger->log(LOG_ERR, "Can't use --stdout: {}", claimed.error());
            return 1;
        }

        stdoutFD = std::move(*claimed);
    }

    auto options = optionsFrom(parser);
    if (!options) {
        g_logger->log(LOG_ERR, "{}", options.error());
        return 1;
    }

    options->stdoutFD = std::move(stdoutFD);

    return CApp{std::move(*options)}.run();
}
