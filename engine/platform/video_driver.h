#pragma once

#include <string_view>

namespace fsw::window {

// Steam's X11 client can see XWayland windows in a Wayland desktop session.
constexpr bool preferX11(std::string_view display, std::string_view overrideDriver) {
    return !display.empty() && overrideDriver.empty();
}

constexpr std::string_view envValue(const char* value) { return value ? value : ""; }

}  // namespace fsw::window
