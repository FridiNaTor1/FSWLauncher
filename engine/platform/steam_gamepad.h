#pragma once

#include <charconv>
#include <cstdlib>
#include <optional>

#include "platform/controller_family.h"
#include "platform/settings_ini.h"

namespace fsw::input {

// Steam appends the zero-based slot to the virtual joystick's name on Linux.
// The per-game metadata identifies which physical controller owns that slot.
inline std::optional<ControllerFamily> steamGamepadFamily(std::string_view joystickName, const ini::Document& info) {
    const size_t marker = joystickName.rfind("pad ");
    if (marker == std::string_view::npos) return {};
    const auto digits = joystickName.substr(marker + 4);
    unsigned slot;
    const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), slot);
    if (parsed.ec != std::errc{} || parsed.ptr != digits.data() + digits.size()) return {};
    const std::string section = "slot " + std::to_string(slot);
    if (!info.section(section)) return {};
    auto id = [&](const char* key) -> uint16_t {
        const std::string* value = info.find(section, key);
        if (!value) return 0;
        char* end = nullptr;
        const unsigned long number = std::strtoul(value->c_str(), &end, 0);
        return end != value->c_str() && *end == '\0' && number <= 0xffff ? uint16_t(number) : 0;
    };
    const uint16_t vendor = id("VID"), product = id("PID");
    const auto* name = info.find(section, "name");
    const auto* type = info.find(section, "type");
    if (!vendor && !name && !type) return {};
    return controllerFamily(vendor, product, name ? *name : type ? *type : "", false,
                            type ? controllerFamily(0, 0, *type, false) : ControllerFamily::Xbox);
}

#if defined(__linux__) && !defined(__ANDROID__)
inline std::optional<ControllerFamily> readSteamGamepadFamily(std::string_view joystickName) {
    const auto* path = std::getenv("SteamVirtualGamepadInfo");
    std::string text;
    if (!path || !*path || !ini::readFile(pathFromUtf8(path), text)) return {};
    return steamGamepadFamily(joystickName, ini::parse(text));
}
#endif

}  // namespace fsw::input
