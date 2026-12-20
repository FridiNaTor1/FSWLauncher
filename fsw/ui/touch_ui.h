#pragma once
// QoL (Android, owner's design 2026-12-16; notes/TOUCH.md): the touch screen's controls. Not in the original.
//
// The fingers (platform/touch_input.h) become what a controller or the PC's own keyboard / mouse layer would give the
// game: pad 1's buttons and sticks, the PC's MOVEMENT_CURSOR command (29) and its pointer (game/kbm_input.h), or the
// menus' mouse (ui/ui_kbm.h). The simulation does not know the difference.
//   - Gameplay: buttons in the screen's corners (outside the 4:3 HUD on wide screens); a finger on free screen is a
//     floating stick: the right stick (camera / GPS scroll), or in the aiming states the left stick; in move mode
//     the first free finger places the movement cursor (the PC's pointer pick and edge scroll). The game's D-pad
//     (drawn bigger in the bottom-left corner, hud_dpad.h) takes taps on its arms.
//   - A button holds its pad button for as long as the finger stays on it, so the game's own repeat (0.5 s) is the
//     hold action of the press / hold buttons; ZOOM (L1) and SOLDIER (R1) are toggles. SPECIALS holds Square until the
//     game opens its special-item state (the D-pad then picks frag / GL / smoke / support, one button executes).
//   - While zoomed only what the zoom is for stays: aiming, specials, firing / throwing, back, zoom off, pause.
//   - Cutscenes: PAUSE only. Movies: a tap skips (Cross). Loading: nothing. Menus: the finger is the pointer.
// Controls is pure (contacts and the game's state in, input out) so the tests drive it; Frame / Draw are the
// runtime's hooks.
#include <array>
#include <cstdint>
#include <deque>
#include <vector>

#include "platform/input_frame.h"
#include "platform/touch_input.h"

namespace fsw::render {
class DisplayList;
struct FrameLayout;
}

namespace ui::touch {

enum class Screen { None, Menu, Video, Cutscene, Hud };
// The HUD state the buttons follow (CHUDCmd's states, hud_cmd.h)
enum class Mode { Team, Move, Facing, Aim, Grenade, Gps, Soldier, SoldierAim };

// The places buttons can take (output pixels from the layout; which ones show depends on the mode)
enum Slot { kBig, kAim, kSpecial, kStop, kTeam, kFace, kZoom, kSoldier, kGps, kReport, kPause, kSlots };

// The atlas cells (tools/ui-art/touch_icons.py NAMES, fsw/ui/assets/touch-icons.png)
enum class Icon {
    Move, GoBound, Aim, Specials, FireSuppress, Fire, StopCover, Back, Team, Face, Facing, Zoom, Soldier, Gps, Report,
    Pause, Throw, Page, Help, Recon, Rim, Disc, Stick, Count
};

struct Context {
    Screen screen = Screen::None;
    Mode mode = Mode::Team;
    bool zoomed = false;       // the main camera's zoom (flag 8)
    bool soldierView = false;  // the soldier states (superstate 2)
    int specialItem = 0;       // the special-item state's pick (CHUDDPad::grenadeItem: 1 frag, 2 smoke, 3 support, 4 GL)
    // the game's D-pad as drawn last (output pixels): its centre and the reach of its arms
    bool dpad = false;
    float dpadX = 0, dpadY = 0, dpadR = 0;
    int outW = 0, outH = 0;    // output pixels
    float hudLeft = 0, hudRight = 0;  // the 4:3 HUD's edges (output pixels)
};

struct Button {
    bool shown = false;
    Icon icon = Icon::Move;
    // Hold: the bit while the finger stays; Latch: a toggle (ZOOM, SOLDIER); Until: the bit from a tap until the game
    // opens the state it asks for (SPECIALS: Square's hold); MoveCommand: MOVE (the PC's MOVEMENT_CURSOR)
    enum Kind { Hold, Latch, Until, MoveCommand } kind = Hold;
    uint16_t bit = 0;
    bool holdAction = false;  // a press / hold button (its ring fills in the repeat delay)
    bool lit = false;
    float x = 0, y = 0, r = 0;
};

struct Output {
    uint16_t buttons = 0;
    int lx = -1, ly = -1, rx = -1, ry = -1;  // stick bytes (0..255), -1: untouched
    bool pointer = false;                    // a finger places the movement cursor at (px, py)
    float px = 0, py = 0;
    bool moveCommand = false;                // MOVE released: the PC's MOVEMENT_CURSOR command this tick
    bool mouse = false;                      // the menus' pointer (mx, my), the left button down
    float mx = 0, my = 0;
    bool mouseDown = false;
};

class Controls {
public:
    // One VBlank: the context, the fingers' events (output pixels) and the time step.
    Output Update(const Context& ctx, const std::vector<fsw::touch::Event>& events, float dt);
    void Reset();
    const std::array<Button, kSlots>& Buttons() const { return m_buttons; }
    const Context& Last() const { return m_ctx; }
    // the pressed time of a slot (its hold ring), 0 when not pressed
    float Held(int slot) const { return m_held[size_t(slot)]; }
    struct Stick {
        float x0, y0, x, y, r;
    };
    std::vector<Stick> Sticks() const;
    static constexpr float kRepeatDelay = 0.5f;  // CInputMap's first repeat (input_map.h): the hold actions

private:
    enum class Role { None, Button, DPad, Pointer, LeftStick, RightStick, Menu, Tap };
    struct Finger {
        int64_t id;
        Role role;
        int slot;
        uint16_t bit;
        float x0, y0, x, y;
        bool fresh;  // went down in this Update (a tap within one VBlank)
    };
    // The menus' pointer: the menu finger's downs, moves and releases in order, one per VBlank (the menus see a
    // button edge only between two frames, so a tap within one VBlank, or the next finger landing in the VBlank the
    // last one lifted, must not merge two taps into one press or lose one)
    struct MenuPoint {
        bool down;
        float x, y;
        bool move = false;
    };
    void Layout(const Context& ctx);
    Role FreeRole() const;
    uint16_t DPadBit(float x, float y) const;
    float StickRadius() const { return float(m_ctx.outH) * 0.09f; }

    Context m_ctx;
    std::array<Button, kSlots> m_buttons{};
    std::array<float, kSlots> m_held{};
    std::vector<Finger> m_fingers;
    bool m_zoomLatch = false, m_soldierLatch = false, m_specialLatch = false;
    float m_zoomWait = 0, m_soldierWait = 0, m_specialWait = 0;
    int m_pulse = 0;  // ticks of Cross left (a movie's skip tap)
    std::deque<MenuPoint> m_menuQueue;
    MenuPoint m_menu{false, 0, 0};
};

// The runtime's hooks (fsw/runtime/main.cpp, main/mission_handler.cpp).
// Whether the touch controls are in use this VBlank (the platform has them and touch is the last device).
bool Active();
// The game's state for the controls (output size in pixels).
Context Gather(int outW, int outH);
// The VBlank (the runtime, which owns the platform): `active` = touch is the device in use; the fingers' events
// (window pixels of winW x winH; the output is outW x outH) -> pad 1 (OR-ed, sticks set) and the menus' mouse.
// Call before the frame is recorded. AfterMapping: the pointer and the MOVE command into the PC layer (after
// kbm::MapToPad). Both leave the input alone while touch is not in use.
void Frame(bool active, const std::vector<fsw::touch::Event>& events, fsw::input::InputFrame& in, int winW, int winH,
           int outW, int outH, float dt);
void AfterMapping();
// Draws the buttons over everything in a mission (after the HUD and menus).
void Draw(fsw::render::DisplayList& list, const fsw::render::FrameLayout& layout);
Controls& Get();
// Whether a full-screen movie (PlayMovie: the logos, the attract loop) is playing (ui_video.cpp sets it).
void SetFullScreenMovie(bool on);

}  // namespace ui::touch
