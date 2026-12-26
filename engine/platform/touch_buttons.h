#pragma once
// What the touch controls of both games share (notes/TOUCH.md): the places and sizes of the buttons, the icons, the
// floating sticks and the menus' pointer. What a button does is each game's own (fsw/ui/touch_ui.h,
// fswth/input/InputSysTouch.h).
#include <array>
#include <cstdint>
#include <deque>

namespace fsw::touch {

// The places buttons can take; which ones show depends on the game's state
enum Slot { kBig, kAim, kSpecial, kStop, kTeam, kFace, kZoom, kSoldier, kGps, kReport, kPause, kSlots };

// The atlas cells (tools/ui-art/touch_icons.py NAMES, fsw/ui/assets/touch-icons.png)
enum class Icon {
    Move, GoBound, Aim, Specials, FireSuppress, Fire, StopCover, Back, Team, Face, Facing, Zoom, Soldier, Gps, Report,
    Pause, Throw, Page, Help, Recon, Rim, Disc, Stick, Finger, Count
};
constexpr int kIconCell = 160, kIconColumns = 8;

struct Place {
    float x, y, r;  // output pixels
};
// A map fills the middle; a cutscene has PAUSE only: both leave the top edge free
enum class View { Buttons, Map, Cutscene };
// u = 1 % of the height; the right thumb's cluster in the bottom-right corner, the left column above the D-pad, the top
// row. `hudLeft`, `hudRight`: the 4:3 HUD's edges.
std::array<Place, kSlots> Places(int width, int height, float hudLeft, float hudRight, View view);

// A floating stick: its centre is where the finger went down
struct Stick {
    float x0, y0, x, y, r;
};
constexpr float StickRadius(int height) { return float(height) * 0.09f; }
// -1..1 each, a resting finger 0
struct StickValue {
    float x, y;
};
StickValue Read(const Stick& stick);
uint8_t StickByte(float value);  // 0..255

// The menus' pointer: the menu finger's downs, moves and releases in order, one per VBlank (the menus see a button edge
// only between two frames, so a tap within one VBlank, or the next finger landing in the VBlank the last one lifted,
// must not merge two taps into one press or lose one)
class MenuPointer {
public:
    void Clear();                    // a menu closed: what is queued is gone, the place stays
    void Reset();
    void Down(float x, float y);
    void Move(float x, float y);
    void Up(float x, float y);
    struct State {
        bool active;                 // the pointer counts in this VBlank
        bool down;
        float x, y;
    };
    State Step();                    // once per VBlank

private:
    struct Point {
        bool down;
        float x, y;
        bool move = false;
    };
    std::deque<Point> m_queue;
    Point m_now{false, 0, 0};
};

}  // namespace fsw::touch
