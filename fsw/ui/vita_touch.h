#pragma once
// QoL (Vita, owner 2026-12-17; notes/VITA.md "Touch controls"): the handheld's touch panels for the PS2 buttons it
// lacks. Not in the original.
//   - GPS (R2) and REPORT (L2): the Android touch controls' yellow icons (tools/ui-art/vita_touch_icons.py) in the
//     front screen's top corners, GPS top left, REPORT top right. Only in team view (CHUDInactiveState) and, GPS
//     alone (lit) to close it, while the GPS is open; never with the HUD hidden (menus, cutscenes, movies, loading,
//     the cineractive mode) nor in the zoom. A finger that goes down on an icon holds its button until it lifts,
//     as the pad's button would; the icon lights while pressed and for a moment after a quick tap.
//   - Facing (L3): a tap on the rear panel (fsw::vita::RearTap), only in move mode (CHUDMoveCursorState); the
//     rear panel does nothing anywhere else.
// Controls is pure (the game's state and the contacts in, pad bits out) so the tests drive it; Gather / Frame / Draw
// are the runtime's hooks (runtime/vita_main.cpp, main/mission_handler.cpp).
#include <array>
#include <cstdint>

#include "platform/vita_controls.h"

namespace fsw::render {
class DisplayList;
struct FrameLayout;
}
namespace fsw::input {
struct InputFrame;
}

namespace ui::vitatouch {

// The HUD state the touch stand-ins follow. None: no HUD (menus, cutscenes, loading, movies).
enum class Mode { None, Team, Move, Gps, Other };

struct Context {
    Mode mode = Mode::None;
    bool zoomed = false;  // the main camera's zoom (flag 8): the icons hide
    bool drawn = true;    // the icons were drawn lately (the runtime: Draw ran with the HUD up)
};

enum { kGps, kReport, kIcons };
struct Icon {
    bool shown = false;
    bool pressed = false;  // a finger holds it (or a quick tap's highlight still shows)
    bool lit = false;      // its state is on (GPS while the GPS is open)
    uint16_t bit = 0;
    float x = 0, y = 0, r = 0;  // screen pixels (960 x 544)
};

class Controls {
public:
    static constexpr float kScreenW = 960, kScreenH = 544;
    // Icon size and place: a 52-pixel button (about 6 mm on the handheld's screen), 6 pixels from the edges,
    // in the corners outside the 4:3 HUD (which starts 117 pixels in on 960 x 544).
    static constexpr float kRadius = 26, kMargin = 6;
    static constexpr float kHitScale = 1.25f;  // a finger may land a little outside the drawn disc
    static constexpr uint32_t kFlashMs = 150;  // a quick tap's highlight
    static constexpr int kPulseFrames = 2;     // a rear tap holds L3 for this many polls (a press and its release)

    // One poll at `nowMs` (the panels: platform/vita_controls.h, 0..1 of each panel). Returns pad 1's bits.
    uint16_t Update(const Context& ctx, const fsw::vita::Touches& touches, uint32_t nowMs,
                    const fsw::vita::TouchOptions& options = fsw::vita::touchOptions);
    void Reset();
    const std::array<Icon, kIcons>& Icons() const { return m_icons; }
    // The icons' places for a context (shown or not), so Draw and the tests share them.
    static std::array<Icon, kIcons> Layout(const Context& ctx, const fsw::vita::TouchOptions& options);

private:
    fsw::vita::RearTap m_tap;
    int m_pulse = 0;
    std::array<Icon, kIcons> m_icons{};
    std::array<int, kIcons> m_finger{-1, -1};      // the contact holding each icon
    std::array<uint32_t, kIcons> m_releasedMs{};   // its last release (the tap highlight)
    std::array<bool, kIcons> m_flash{};
    std::array<int, fsw::vita::Panel::kMax> m_seen{};  // last poll's front contacts (new ones may press)
    unsigned m_seenCount = 0;
};

// The game's state for the controls.
Context Gather();
// The runtime's poll (live: the platform's panels; a trace: its scripted touches): pad 1's bits OR-ed in.
void Frame(fsw::input::InputFrame& in, const fsw::vita::Touches& touches, uint32_t nowMs);
// Draws the icons over the HUD (after the HUD and menus); `hidden`: a loading screen is up.
void Draw(fsw::render::DisplayList& list, const fsw::render::FrameLayout& layout, bool hidden);
Controls& Get();

}  // namespace ui::vitatouch
