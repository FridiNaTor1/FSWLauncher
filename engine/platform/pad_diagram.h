#pragma once
// The controllers' pictures on both games' control pages (fsw/ui/assets/pad-*.png, controller-vita.png) and where the
// buttons lie in them.
#include "platform/controller_family.h"

namespace fsw::prompts {

// SafeHouse Sly2-Release/controlspage.cpp (MIT), prompts_devices.png (Kenney, CC0).
// The crop in SVG units, then button centres in PadPrompt order through the D-pad centre.
enum class PadPicture { Xbox, Nintendo, SteamDeck, SteamController, PS4, PS5, SteamController2026, Vita };
struct PadDiagram {
    PadPicture picture;
    float x, y, w, h;
    struct { float x, y; } buttons[15];
};
inline constexpr PadDiagram kXbox{PadPicture::Xbox, 6.875f, 14.000f, 50.25f, 35.125f, {
    {42.9f, 28.9f}, {46.9f, 24.9f}, {38.9f, 24.9f}, {42.9f, 20.9f},
    {17.0f, 16.4f}, {47.0f, 16.4f}, {17.0f, 12.0f}, {47.0f, 12.0f},
    {28.0f, 24.8f}, {35.6f, 24.8f}, {20.4f, 23.4f}, {35.9f, 31.9f},
    {20.4f, 23.4f}, {35.9f, 31.9f}, {25.5f, 32.4f},
}};
inline constexpr PadDiagram kNintendo{PadPicture::Nintendo, 7.000f, 13.875f, 50.0f, 35.125f, {
    {44.9f, 27.9f}, {48.9f, 24.9f}, {40.9f, 24.9f}, {44.9f, 21.9f},
    {17.5f, 16.1f}, {46.5f, 16.1f}, {17.5f, 11.7f}, {46.5f, 11.7f},
    {28.0f, 21.5f}, {36.0f, 21.5f}, {18.9f, 23.9f}, {37.9f, 31.9f},
    {18.9f, 23.9f}, {37.9f, 31.9f}, {24.9f, 31.9f},
}};
inline constexpr PadDiagram kSteamDeck{PadPicture::SteamDeck, 3.000f, 16.500f, 58.125f, 28.625f, {
    {55.2f, 28.3f}, {57.2f, 26.3f}, {53.2f, 26.3f}, {55.2f, 24.3f},
    {10.0f, 19.6f}, {54.0f, 19.6f}, {10.0f, 16.1f}, {54.0f, 16.1f},
    {16.1f, 22.3f}, {47.9f, 22.3f}, {15.2f, 27.6f}, {48.8f, 27.6f},
    {15.2f, 27.6f}, {48.8f, 27.6f}, {8.8f, 26.3f},
}};
inline constexpr PadDiagram kSteamController{PadPicture::SteamController, 7.000f, 15.000f, 50.125f, 35.125f, {
    {37.4f, 35.4f}, {40.4f, 32.5f}, {34.4f, 32.5f}, {37.4f, 29.4f},
    {17.5f, 16.4f}, {46.5f, 16.4f}, {17.5f, 12.4f}, {46.5f, 12.4f},
    {28.5f, 24.0f}, {35.5f, 24.0f}, {26.4f, 32.4f}, {44.9f, 24.9f},
    {26.4f, 32.4f}, {44.9f, 24.9f}, {18.9f, 24.9f},
}};
inline constexpr PadDiagram kPS4{PadPicture::PS4, 7.000f, 14.875f, 50.0f, 32.25f, {
    {46.4f, 29.4f}, {49.4f, 26.4f}, {43.4f, 26.4f}, {46.4f, 23.4f},
    {17.9f, 16.4f}, {46.1f, 16.4f}, {17.9f, 12.4f}, {46.1f, 12.4f},
    {23.4f, 19.5f}, {40.6f, 19.5f}, {24.0f, 31.9f}, {40.0f, 31.9f},
    {24.0f, 31.9f}, {40.0f, 31.9f}, {17.9f, 25.9f},
}};
inline constexpr PadDiagram kPS5{PadPicture::PS5, 6.875f, 15.000f, 50.25f, 34.125f, {
    {46.4f, 29.4f}, {49.4f, 26.4f}, {43.4f, 26.4f}, {46.4f, 23.4f},
    {17.9f, 16.5f}, {46.1f, 16.5f}, {17.9f, 12.5f}, {46.1f, 12.5f},
    {22.6f, 18.8f}, {41.4f, 18.8f}, {25.0f, 31.9f}, {39.0f, 31.9f},
    {25.0f, 31.9f}, {39.0f, 31.9f}, {17.9f, 25.9f},
}};
inline constexpr PadDiagram kSteamController2026{PadPicture::SteamController2026, 7.000f, 14.000f, 50.125f, 36.125f, {
    {47.2f, 28.0f}, {50.2f, 25.0f}, {44.2f, 25.0f}, {47.2f, 22.0f},
    {17.5f, 16.3f}, {46.5f, 16.3f}, {17.5f, 12.0f}, {46.5f, 12.0f},
    {28.6f, 19.8f}, {35.4f, 19.8f}, {25.2f, 26.0f}, {38.8f, 26.0f},
    {25.2f, 26.0f}, {38.8f, 26.0f}, {16.0f, 25.0f},
}};
// tools/ui-art/ui_art.py vita(). The touch stand-ins (ui/vita_touch.h): REPORT (L2) and GPS (R2) are the icons in
// the screen's top right and top left corners, the Facing tap (L3) the rear panel behind the screen's middle; the
// handheld has no R3 (its marker stays on the right stick).
inline constexpr PadDiagram kVita{PadPicture::Vita, 0, 0, 256, 160, {
    {222,82}, {234,70}, {210,70}, {222,58}, {48,34}, {208,34}, {175,57}, {81,57},
    {204,117}, {224,117}, {44,104}, {212,104}, {128,85}, {212,104}, {38,70},
}};

// `dualSense`: which of the two PlayStation pictures
constexpr const PadDiagram& padDiagram(input::ControllerFamily family, bool dualSense) {
    using Family = input::ControllerFamily;
    switch (family) {
    case Family::Xbox: return kXbox;
    case Family::Nintendo: return kNintendo;
    case Family::SteamDeck: return kSteamDeck;
    case Family::SteamController: return kSteamController;
    case Family::SteamController2026: return kSteamController2026;
    case Family::Vita: return kVita;
    default: return dualSense ? kPS5 : kPS4;
    }
}

}  // namespace fsw::prompts
