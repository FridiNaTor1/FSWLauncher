#pragma once

#include <functional>
#include <string>
#include "game/display_modes.h"

class CUIMenu;

namespace ui {
struct DisplaySettings {
#ifdef __ANDROID__
    static constexpr int defaultCap = 60;
    static constexpr int defaultHeight(int native) { return native > 900 ? 900 : 0; }
#else
    static constexpr int defaultCap = 0;
    static constexpr int defaultHeight(int) { return 0; }
#endif
    int width = 0, height = 0, mode = 1, fps = defaultCap;
    bool vsync = true;
    // QoL "Smooth motion" (fsw.ini [display] smooth_motion): above a 60 frame cap or unlocked on a faster display,
    // frames between the 60 Hz game ticks blend the last two (platform/frame_pacer.h TickWindow); the game's speed
    // and timing never change. Off: one frame per tick.
    int smooth = 1;
    int aspect = 0, dynamic = 0, target = 50, minimum = 60, fsr = 0;
    int brightness = 100, aa = 0, anisotropy = 1, filter = 0;  // aa: MSAA samples (0 off, 2, 4, 8)
    // Colours (fsw.ini [display] colours = pc / ps2 / port, ToneName): the output's tone. 2 PC (default, owner
    // 2026-12-15: the PC version's display gamma ramp, render/display_remap.h PcGammaRamp), 1 PS2 (PCSX2's whiter
    // look), 0 Port (the frame as drawn, the earlier default).
    int tone = 2;
    int ps2Picture = 0;
    int sharpFonts = 1;  // QoL: the game's text redrawn at the output's scale (main/sharp_fonts.h)
    int internalHeight = 0;
    int renderScale = 100;  // QoL: percent of the resolution the scene is drawn at (upscaled; 100 = off)
    fsw::display::Screen screen;
    std::function<void()> apply;
};
DisplaySettings& DisplayOptions();
inline const char* ToneName(int tone) { return tone == 1 ? "ps2" : tone == 0 ? "port" : "pc"; }
// [display] colours, else the older ps2_colours = 1 (PS2); anything else is the default (PC)
inline int ToneFromSettings(const std::string* colours, const std::string* ps2Colours) {
    if (colours) return *colours == "ps2" ? 1 : *colours == "port" ? 0 : 2;
    return ps2Colours && *ps2Colours == "1" ? 1 : 2;
}
void AddVideoEntry(CUIMenu& menu);
void OpenDisplayMenu();
// QoL: Options > Controls' rebinding pages (keyboard and mouse, controller). While a row waits for its key or button
// (RebindWaiting: 1 a key, 2 a controller button) the runtime feeds it the next one: FinishRebind(key / PadBit), or
// cancel (Esc). The menus take no other input meanwhile.
void OpenKeyboardMenu();
void OpenControllerMenu();
int RebindWaiting();
void FinishRebind(int value, bool cancel = false);
}  // namespace ui
