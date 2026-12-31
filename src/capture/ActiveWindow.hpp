#pragma once

#include <expected>
#include <string>
#include <string_view>
#include <vector>

#include <hyprutils/math/Box.hpp>

// the focused window, from Hyprland's IPC
namespace ActiveWindow {
    // from the reply to "j/activewindow". In the layout of all outputs, logical
    std::expected<Hyprutils::Math::CBox, std::string> parseReply(std::string_view reply);

    // asks Hyprland, blocking
    std::expected<Hyprutils::Math::CBox, std::string> query();
}

// visible windows for click selection, from Hyprland's IPC
namespace Windows {
    // from the reply to "j/monitors". Active and open special workspaces
    std::vector<int> parseActiveWorkspaces(std::string_view reply);

    // from the reply to "j/clients". In the layout of all outputs, logical. An empty list skips the workspace filter
    std::vector<Hyprutils::Math::CBox> parseClients(std::string_view reply, const std::vector<int>& workspaceIds = {});

    // asks Hyprland, blocking
    std::expected<std::vector<Hyprutils::Math::CBox>, std::string> query();
}
