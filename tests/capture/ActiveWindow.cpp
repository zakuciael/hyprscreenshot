#include "capture/ActiveWindow.hpp"
#include "helpers/Memory.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <hyprutils/os/FileDescriptor.hpp>

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

using namespace Hyprutils::Math;
using namespace Hyprutils::OS;

// trimmed from a real reply. Keys inside of the escaped title must be ignored
constexpr std::string_view REPLY = R"({
    "address": "0x5629144cf1d0",
    "title": "a \"size\": [1, 1] \\\"at\\\": [2, 2] title",
    "initialTitle": "size",
    "mapped": true,
    "at": [22, -62],
    "size": [1492, 780],
    "workspace": {
        "id": 3,
        "name": "3"
    }
})";

TEST(ActiveWindow, parseReply) {
    EXPECT_EQ(ActiveWindow::parseReply(REPLY), (CBox{22, -62, 1492, 780}));
    EXPECT_EQ(ActiveWindow::parseReply(R"({"at":[0,0],"size":[1,2]})"), (CBox{0, 0, 1, 2}));
}

TEST(ActiveWindow, parseReplyWithoutAWindow) {
    EXPECT_EQ(ActiveWindow::parseReply("{}").error(), "no window is focused");
    EXPECT_FALSE(ActiveWindow::parseReply("").has_value());
}

TEST(ActiveWindow, parseReplyInvalid) {
    EXPECT_FALSE(ActiveWindow::parseReply(R"({"at": [1, 2]})").has_value());
    EXPECT_FALSE(ActiveWindow::parseReply(R"({"at": [1, 2], "size": [0, 5]})").has_value());
    EXPECT_FALSE(ActiveWindow::parseReply(R"({"at": [1, 2], "size": [3 4]})").has_value());
    EXPECT_FALSE(ActiveWindow::parseReply(R"({"at": "1, 2", "size": [3, 4]})").has_value());
}

TEST(ActiveWindow, queryWithoutHyprland) {
    const auto OLD   = std::getenv("HYPRLAND_INSTANCE_SIGNATURE");
    const auto SAVED = OLD ? std::optional<std::string>{OLD} : std::nullopt;

    unsetenv("HYPRLAND_INSTANCE_SIGNATURE");
    EXPECT_FALSE(ActiveWindow::query().has_value());

    if (SAVED)
        setenv("HYPRLAND_INSTANCE_SIGNATURE", SAVED->c_str(), 1);
}

constexpr std::string_view CLIENTS = R"([
    {
        "mapped": true,
        "hidden": false,
        "at": [10, 20],
        "size": [300, 400],
        "pinned": false,
        "workspace": { "id": 1, "name": "1" },
        "title": "a \"size\": [9, 9] window"
    },
    {
        "mapped": false,
        "hidden": false,
        "at": [0, 0],
        "size": [100, 100],
        "workspace": { "id": 1, "name": "1" }
    },
    {
        "mapped": true,
        "hidden": true,
        "at": [1, 1],
        "size": [100, 100],
        "workspace": { "id": 1, "name": "1" }
    },
    {
        "mapped": true,
        "hidden": false,
        "at": [50, 50],
        "size": [80, 90],
        "pinned": false,
        "workspace": { "id": 2, "name": "2" }
    },
    {
        "mapped": true,
        "hidden": false,
        "at": [5, 5],
        "size": [20, 20],
        "pinned": true,
        "workspace": { "id": 9, "name": "9" }
    }
])";

constexpr std::string_view MONITORS = R"([
    {
        "id": 0,
        "name": "DP-1",
        "activeWorkspace": { "id": 1, "name": "1" },
        "specialWorkspace": { "id": 0, "name": "" }
    },
    {
        "id": 1,
        "name": "DP-2",
        "activeWorkspace": { "id": 3, "name": "3" },
        "specialWorkspace": { "id": -98, "name": "special:magic" }
    }
])";

TEST(Windows, parseActiveWorkspaces) {
    EXPECT_EQ(Windows::parseActiveWorkspaces(MONITORS), (std::vector<int>{1, 3, -98}));
}

TEST(Windows, parseClients) {
    const auto ALL = Windows::parseClients(CLIENTS);
    ASSERT_EQ(ALL.size(), 3);
    EXPECT_EQ(ALL[0], (CBox{10, 20, 300, 400}));
    EXPECT_EQ(ALL[1], (CBox{50, 50, 80, 90}));
    EXPECT_EQ(ALL[2], (CBox{5, 5, 20, 20}));

    const auto VISIBLE = Windows::parseClients(CLIENTS, {1});
    ASSERT_EQ(VISIBLE.size(), 2);
    EXPECT_EQ(VISIBLE[0], (CBox{10, 20, 300, 400}));
    EXPECT_EQ(VISIBLE[1], (CBox{5, 5, 20, 20}));
}

TEST(ActiveWindow, queryAsksTheSocket) {
    const auto DIR = std::filesystem::temp_directory_path() / std::format("hyprscreenshot-test-{}", getpid());
    std::filesystem::create_directories(DIR / "hypr" / "sig");

    const auto  PATH = (DIR / "hypr" / "sig" / ".socket.sock").string();
    sockaddr_un addr = {.sun_family = AF_UNIX};
    ASSERT_LT(PATH.size(), sizeof(addr.sun_path));
    PATH.copy(addr.sun_path, PATH.size());

    CFileDescriptor server{socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0)};
    ASSERT_TRUE(server.isValid());
    ASSERT_EQ(bind(server.get(), rc<sockaddr*>(&addr), sizeof(addr)), 0);
    ASSERT_EQ(listen(server.get(), 1), 0);

    std::string request;
    std::thread thread([&] {
        CFileDescriptor      client{accept(server.get(), nullptr, nullptr)};
        std::array<char, 64> buf = {};
        const auto           LEN = read(client.get(), buf.data(), buf.size());
        if (LEN > 0)
            request.assign(buf.data(), LEN);

        write(client.get(), REPLY.data(), REPLY.size());
    });

    const auto  OLD_SIG       = std::getenv("HYPRLAND_INSTANCE_SIGNATURE");
    const auto  OLD_RUNTIME   = std::getenv("XDG_RUNTIME_DIR");
    const auto  SAVED_SIG     = OLD_SIG ? std::optional<std::string>{OLD_SIG} : std::nullopt;
    const auto  SAVED_RUNTIME = OLD_RUNTIME ? std::optional<std::string>{OLD_RUNTIME} : std::nullopt;

    setenv("HYPRLAND_INSTANCE_SIGNATURE", "sig", 1);
    setenv("XDG_RUNTIME_DIR", DIR.c_str(), 1);

    const auto BOX = ActiveWindow::query();
    thread.join();

    SAVED_SIG ? setenv("HYPRLAND_INSTANCE_SIGNATURE", SAVED_SIG->c_str(), 1) : unsetenv("HYPRLAND_INSTANCE_SIGNATURE");
    SAVED_RUNTIME ? setenv("XDG_RUNTIME_DIR", SAVED_RUNTIME->c_str(), 1) : unsetenv("XDG_RUNTIME_DIR");
    std::filesystem::remove_all(DIR);

    EXPECT_EQ(request, "j/activewindow");
    EXPECT_EQ(BOX, (CBox{22, -62, 1492, 780}));
}
