#pragma once

#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>

namespace fsw::input {

// Vita: the handheld's own buttons (L / R, Start / Select) and the touch zones that stand in for L2 / R2 / L3 / R3
// (platform/vita_controls.h); the Vita build's only family, a prompt style elsewhere.
enum class ControllerFamily { Keyboard, Xbox, PlayStation, Nintendo, SteamDeck, SteamController, SteamController2026,
                              Vita };
// Positional order in the bundled controller prompt atlases.
enum class PadPrompt { South, East, West, North, LB, RB, LT, RT, Back, Start, LS, RS, LSPress, RSPress,
                       DpadUp, DpadDown, DpadLeft, DpadRight };

constexpr bool isSteamVirtual(uint16_t vendor, uint16_t product) {
    return vendor == 0x28de && (product == 0x11ff || product == 0x11fc);
}

inline ControllerFamily controllerFamily(uint16_t vendor, uint16_t product, std::string_view name,
                                         bool steamDeck, ControllerFamily fallback = ControllerFamily::Xbox) {
    using Family = ControllerFamily;
    if (isSteamVirtual(vendor, product)) {
        if (fallback == Family::PlayStation || fallback == Family::Nintendo) return fallback;
        return steamDeck ? Family::SteamDeck : Family::SteamController;
    }
    if (vendor == 0x054c) return Family::PlayStation;
    if (vendor == 0x045e) return Family::Xbox;
    if (vendor == 0x057e) return Family::Nintendo;
    if (vendor == 0x28de) {
        if (product == 0x1205) return Family::SteamDeck;
        switch (product) {
        case 0x1101: case 0x1102: case 0x1105: case 0x1106: case 0x1142: case 0x1201: case 0x1202:
            return Family::SteamController;
        case 0x1302: case 0x1303: case 0x1304: case 0x1305:
            return Family::SteamController2026;
        }
    }
    std::string lower;
    for (unsigned char c : name) lower += char(std::tolower(c));
    if (lower.find("steam deck") != std::string::npos || lower == "steamdeck") return Family::SteamDeck;
    if (lower.find("triton") != std::string::npos || lower.find("steam controller (2026)") != std::string::npos ||
        lower == "steamcontroller2026")
        return Family::SteamController2026;
    if (lower.find("steam controller") != std::string::npos || lower.find("steam virtual gamepad") != std::string::npos ||
        lower == "steamcontroller")
        return steamDeck ? Family::SteamDeck : Family::SteamController;
    if (lower.find("dualsense") != std::string::npos || lower.find("dualshock") != std::string::npos ||
        lower.find("playstation") != std::string::npos || lower.find("ps5") != std::string::npos ||
        lower.find("ps4") != std::string::npos || lower.find("ps3") != std::string::npos)
        return Family::PlayStation;
    if (lower.find("nintendo") != std::string::npos || lower.find("switch") != std::string::npos ||
        lower.find("joy-con") != std::string::npos || lower.find("pro controller") != std::string::npos)
        return Family::Nintendo;
    return fallback;
}

inline const char* controllerFamilyName(ControllerFamily family) {
    switch (family) {
    case ControllerFamily::Keyboard: return "Keyboard & mouse";
    case ControllerFamily::Xbox: return "Xbox";
    case ControllerFamily::PlayStation: return "PlayStation";
    case ControllerFamily::Nintendo: return "Nintendo";
    case ControllerFamily::SteamDeck: return "Steam Deck";
    case ControllerFamily::SteamController: return "Steam Controller";
    case ControllerFamily::SteamController2026: return "Steam Controller (2026)";
    case ControllerFamily::Vita: return "PS Vita";
    }
    return "";
}

}  // namespace fsw::input
