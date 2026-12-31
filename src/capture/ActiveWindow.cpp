#include "ActiveWindow.hpp"

#include "../helpers/Memory.hpp"
#include "../helpers/OS.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <vector>

#include <hyprutils/os/FileDescriptor.hpp>

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

using namespace Hyprutils::Math;
using namespace Hyprutils::OS;

static void skipSpaces(std::string_view& str) {
    while (!str.empty() && (str.front() == ' ' || str.front() == '\t' || str.front() == '\n' || str.front() == '\r')) {
        str.remove_prefix(1);
    }
}

static bool consume(std::string_view& str, char c) {
    skipSpaces(str);
    if (!str.starts_with(c))
        return false;

    str.remove_prefix(1);
    return true;
}

static std::optional<int> consumeInt(std::string_view& str) {
    skipSpaces(str);

    int number            = 0;
    const auto [ptr, err] = std::from_chars(str.data(), str.data() + str.size(), number);
    if (err != std::errc{})
        return std::nullopt;

    str.remove_prefix(ptr - str.data());
    return number;
}

// "key": [a, b]. Strings in the reply are escaped, so a quoted string followed by ':' is always a key
static std::optional<std::array<int, 2>> pairOf(std::string_view reply, std::string_view key) {
    const auto QUOTED = std::string{"\""} + std::string{key} + "\"";
    auto       pos    = reply.find(QUOTED);
    auto       str    = std::string_view{};

    while (true) {
        if (pos == std::string_view::npos)
            return std::nullopt;

        str = reply.substr(pos + QUOTED.size());
        if (consume(str, ':'))
            break;

        pos = reply.find(QUOTED, pos + 1);
    }

    if (!consume(str, '['))
        return std::nullopt;

    const auto A = consumeInt(str);
    if (!A || !consume(str, ','))
        return std::nullopt;

    const auto B = consumeInt(str);
    if (!B || !consume(str, ']'))
        return std::nullopt;

    return std::array<int, 2>{*A, *B};
}

std::expected<CBox, std::string> ActiveWindow::parseReply(std::string_view reply) {
    const auto AT   = pairOf(reply, "at");
    const auto SIZE = pairOf(reply, "size");

    if (!AT && !SIZE)
        return std::unexpected("no window is focused");

    if (!AT || !SIZE)
        return std::unexpected("Hyprland's reply has no position or size");

    const auto [X, Y] = *AT;
    const auto [W, H] = *SIZE;

    if (W <= 0 || H <= 0)
        return std::unexpected("the focused window has no size");

    return CBox{sc<double>(X), sc<double>(Y), sc<double>(W), sc<double>(H)};
}

static std::expected<std::filesystem::path, std::string> socketPath() {
    const auto SIGNATURE = std::getenv("HYPRLAND_INSTANCE_SIGNATURE");
    if (!SIGNATURE || !*SIGNATURE)
        return std::unexpected("this only works on Hyprland, $HYPRLAND_INSTANCE_SIGNATURE is not set");

    const auto RUNTIME = std::getenv("XDG_RUNTIME_DIR");
    if (!RUNTIME || !*RUNTIME)
        return std::unexpected("$XDG_RUNTIME_DIR is not set");

    return std::filesystem::path{RUNTIME} / "hypr" / SIGNATURE / ".socket.sock";
}

static std::expected<std::string, std::string> request(const std::filesystem::path& path, std::string_view what) {
    sockaddr_un addr = {.sun_family = AF_UNIX};
    if (path.native().size() >= sizeof(addr.sun_path))
        return std::unexpected("the path of Hyprland's socket is too long");

    path.native().copy(addr.sun_path, path.native().size());

    CFileDescriptor fd{socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0)};
    if (!fd.isValid())
        return OS::lastError("couldn't create a socket");

    if (connect(fd.get(), rc<sockaddr*>(&addr), sizeof(addr)) < 0)
        return OS::lastError("couldn't connect to Hyprland");

    if (const auto WRITTEN = OS::writeAll(fd.get(), {rc<const uint8_t*>(what.data()), what.size()}); !WRITTEN)
        return std::unexpected(WRITTEN.error());

    std::string            reply;
    std::array<char, 4096> buf = {};
    while (true) {
        const auto LEN = read(fd.get(), buf.data(), buf.size());

        if (LEN < 0 && errno == EINTR)
            continue;

        if (LEN < 0)
            return OS::lastError("couldn't read Hyprland's reply");

        if (LEN == 0)
            break;

        reply.append(buf.data(), sc<size_t>(LEN));
    }

    return reply;
}

std::expected<CBox, std::string> ActiveWindow::query() {
    const auto PATH = socketPath();
    if (!PATH)
        return std::unexpected(PATH.error());

    const auto REPLY = request(*PATH, "j/activewindow");
    if (!REPLY)
        return std::unexpected(REPLY.error());

    return parseReply(*REPLY);
}

static bool skipString(std::string_view& str) {
    if (!str.starts_with('"'))
        return false;

    str.remove_prefix(1);

    while (!str.empty()) {
        if (str.front() == '\\') {
            str.remove_prefix(str.size() >= 2 ? 2 : 1);
            continue;
        }

        if (str.front() == '"') {
            str.remove_prefix(1);
            return true;
        }

        str.remove_prefix(1);
    }

    return false;
}

static std::optional<std::string_view> afterKey(std::string_view json, std::string_view key) {
    const auto QUOTED = std::string{"\""} + std::string{key} + "\"";
    auto       pos    = json.find(QUOTED);

    while (pos != std::string_view::npos) {
        auto str = json.substr(pos + QUOTED.size());
        if (consume(str, ':'))
            return str;

        pos = json.find(QUOTED, pos + 1);
    }

    return std::nullopt;
}

static std::optional<bool> boolOf(std::string_view json, std::string_view key) {
    auto str = afterKey(json, key);
    if (!str)
        return std::nullopt;

    skipSpaces(*str);

    if (str->starts_with("true"))
        return true;

    if (str->starts_with("false"))
        return false;

    return std::nullopt;
}

static std::optional<int> intOf(std::string_view json, std::string_view key) {
    auto str = afterKey(json, key);
    if (!str)
        return std::nullopt;

    return consumeInt(*str);
}

static std::optional<std::string_view> nextObject(std::string_view& str) {
    while (!str.empty()) {
        skipSpaces(str);
        if (str.empty())
            break;

        if (str.front() == '"') {
            if (!skipString(str))
                return std::nullopt;

            continue;
        }

        if (str.front() == ']')
            return std::nullopt;

        if (str.front() != '{') {
            str.remove_prefix(1);
            continue;
        }

        auto s     = str;
        int  depth = 0;

        while (!s.empty()) {
            if (s.front() == '"') {
                if (!skipString(s))
                    return std::nullopt;

                continue;
            }

            if (s.front() == '{')
                depth++;
            else if (s.front() == '}') {
                depth--;
                s.remove_prefix(1);
                if (depth != 0)
                    continue;

                const auto OBJ = str.substr(0, str.size() - s.size());
                str            = s;
                return OBJ;
            }

            s.remove_prefix(1);
        }

        return std::nullopt;
    }

    return std::nullopt;
}

static std::optional<std::string_view> objectOf(std::string_view json, std::string_view key) {
    auto str = afterKey(json, key);
    if (!str)
        return std::nullopt;

    skipSpaces(*str);
    return nextObject(*str);
}

std::vector<int> Windows::parseActiveWorkspaces(std::string_view reply) {
    std::vector<int> ids;
    auto             str = reply;

    while (const auto OBJ = nextObject(str)) {
        if (const auto WORKSPACE = objectOf(*OBJ, "activeWorkspace")) {
            if (const auto ID = intOf(*WORKSPACE, "id"))
                ids.emplace_back(*ID);
        }

        if (const auto WORKSPACE = objectOf(*OBJ, "specialWorkspace")) {
            if (const auto ID = intOf(*WORKSPACE, "id"); ID && *ID != 0)
                ids.emplace_back(*ID);
        }
    }

    return ids;
}

std::vector<CBox> Windows::parseClients(std::string_view reply, const std::vector<int>& workspaceIds) {
    std::vector<CBox> boxes;
    auto              str = reply;

    while (const auto OBJ = nextObject(str)) {
        if (const auto MAPPED = boolOf(*OBJ, "mapped"); MAPPED && !*MAPPED)
            continue;

        if (const auto HIDDEN = boolOf(*OBJ, "hidden"); HIDDEN && *HIDDEN)
            continue;

        // A tile behind a maximized window can stay mapped with "hidden" set to false.
        if (const auto VISIBLE = boolOf(*OBJ, "visible"); VISIBLE && !*VISIBLE)
            continue;

        if (!workspaceIds.empty()) {
            const auto PINNED    = boolOf(*OBJ, "pinned").value_or(false);
            const auto WORKSPACE = objectOf(*OBJ, "workspace");
            const auto ID        = WORKSPACE ? intOf(*WORKSPACE, "id") : std::nullopt;

            if (!PINNED && (!ID || !std::ranges::contains(workspaceIds, *ID)))
                continue;
        }

        const auto AT   = pairOf(*OBJ, "at");
        const auto SIZE = pairOf(*OBJ, "size");
        if (!AT || !SIZE)
            continue;

        const auto [X, Y] = *AT;
        const auto [W, H] = *SIZE;
        if (W <= 0 || H <= 0)
            continue;

        boxes.emplace_back(sc<double>(X), sc<double>(Y), sc<double>(W), sc<double>(H));
    }

    return boxes;
}

std::expected<std::vector<CBox>, std::string> Windows::query() {
    const auto PATH = socketPath();
    if (!PATH)
        return std::unexpected(PATH.error());

    const auto CLIENTS = request(*PATH, "j/clients");
    if (!CLIENTS)
        return std::unexpected(CLIENTS.error());

    std::vector<int> workspaces;
    if (const auto MONITORS = request(*PATH, "j/monitors"); MONITORS)
        workspaces = parseActiveWorkspaces(*MONITORS);

    return parseClients(*CLIENTS, workspaces);
}
