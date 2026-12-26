#pragma once
// The touch screen (Android; FSW_DEV_TOUCH=1 on a computer), with the first game's places, sizes and icons
// (platform/touch_buttons.h, notes/TOUCH.md). The fingers become what the first controller, the missions' pointer
// (InputSysMouse.h) or the menus' mouse would give the game:
//   - A button is one of the controller's for as long as a finger is on it. One that opens a radial menu: hold it, swipe
//     from it in one of the four ways, let go. A short tap gives the order without the menu, as on the controller.
//   - ZOOM and SHOT stay on until the next tap; so does the map, which a longer press on TEAM opens.
//   - A finger on free screen is a floating stick: the camera, or what is aimed. With a cursor on the ground, or on the
//     map, the first one is the pointer.
//   - The D-pad of the HUD takes taps on its four soldiers.
//   - Menus and films: the finger is the mouse.
#include <array>
#include <cstdint>
#include <vector>

#include "platform/input_frame.h"
#include "platform/touch_buttons.h"
#include "platform/touch_input.h"

namespace fswth {
class ZeroCamera;
class ZeroTexGroup;
}

namespace fswth::mission_touch {

using fsw::touch::Icon;
// Behind the first game's: fswth/data/touch-icons.png (tools/ui-art/touch_icons.py NAMES_TH)
enum class OwnIcon { Go = static_cast<int>(Icon::Count), Shot, TeamMap, One, Two, Units, Axis, FaceReload };
constexpr Icon Own(OwnIcon icon) { return static_cast<Icon>(icon); }

enum class Screen { NONE, MENU, CUTSCENE, HUD };
enum class Mode {
    TEAM, MOVE, SECTOR, GRENADE, PRECISION, VEHICLE, VEHICLE_MOVE, VEHICLE_TARGET, RADAR, SPAWN, GPS, CHOICE, WATCH, REPLAY
};
struct Context {
    Screen screen = Screen::NONE;
    Mode mode = Mode::TEAM;
    bool zoomed = false;
    bool precision = false;   // the aimed shot, of a team or a vehicle
    bool radial = false;      // a radial menu waits for its button to be let go
    bool opFor = false;       // no fire teams, but a group and a posse
    int width = 0, height = 0;
    float hudLeft = 0.0f, hudRight = 0.0f;       // the 4:3 HUD's edges
    std::array<fsw::touch::Place, 4> soldiers{}; // the D-pad's: up, right, down, left; r 0: not there
};

struct Button {
    enum Kind { HOLD, LATCH, MOVE } kind = HOLD;
    bool shown = false, lit = false;
    bool radial = false;      // the way of its finger chooses
    Icon icon = Icon::Move;
    uint16_t bit = 0;
    fsw::touch::Place place{};
};

struct Output {
    uint16_t buttons = 0;
    int lx = -1, ly = -1, rx = -1, ry = -1;      // 0..255, -1: untouched
    bool move = false;                           // the command MOVE_CURSOR
    bool pointer = false, click = false;         // the missions' pointer at x, y
    bool mouse = false, mouseDown = false;       // the menus' at x, y
    float x = 0.0f, y = 0.0f;
};

// Pure: fingers and the game's state in, input out
class Controls {
public:
    Output Update(const Context &context, const std::vector<fsw::touch::Event> &events, float dt);
    void Reset();
    void CloseMap() { _bMap = false; }
    const std::array<Button, fsw::touch::kSlots> &GetButtons() const { return _Buttons; }
    bool HasButton(uint16_t padBit) const;  // shown now
    const Context &GetContext() const { return _Context; }
    float GetHeld(int slot) const { return _Held[static_cast<size_t>(slot)]; }
    std::vector<fsw::touch::Stick> GetSticks() const;

private:
    enum class Role { NONE, BUTTON, SOLDIER, POINTER, LEFT_STICK, RIGHT_STICK, CHOICE, MENU };
    struct Finger {
        int64_t id;
        Role role;
        int slot;
        uint16_t bit;
        float x0, y0, x, y;
        bool fresh;
    };
    struct Latch {
        bool on = false;
        float wait = 0.0f;
        void Settle(bool state, float dt);
    };
    void Layout();
    Role FreeRole() const;
    bool IsTaken(Role role) const;

    Context _Context;
    std::array<Button, fsw::touch::kSlots> _Buttons{};
    std::array<float, fsw::touch::kSlots> _Held{};
    std::vector<Finger> _Fingers;
    Latch _Zoom, _Shot;
    bool _bMap = false;
    // What a finger chose has to be seen by the menu before its button goes up
    int _WayX = 0, _WayY = 0, _WaySteps = 0, _KeepSteps = 0;
    uint16_t _KeepBit = 0;
    int _ClickSteps = 0;
    float _PointerX = 0.0f, _PointerY = 0.0f;
    fsw::touch::MenuPointer _Menu;
};

// The touch screen is what the player plays with
bool IsActive();
// Before the devices' state goes to the game: the fingers into `input` and into the two below
void SetInput(fsw::input::InputFrame &input, float dt);
// For InputSysMouse
struct Pointer {
    bool finger = false;         // on the screen now
    float x = 0.5f, y = 0.5f;    // of the picture
};
const Pointer &GetPointer();
bool IsMoveDown();               // the command MOVE_CURSOR
bool IsClickDown();              // CONFIRM on what is under the pointer

// The buttons, over the HUD
void Submit(ZeroCamera *pCam);
// The picture of the button that does now what the controller's does, for the texts; null: none
ZeroTexGroup *GetPicture(uint16_t padBit);
ZeroTexGroup *GetFinger();
ZeroTexGroup *GetMove();
Controls &Get();

extern bool g_bHints;            // [extras] touch_hints: the button a lesson speaks of blinks

}  // namespace fswth::mission_touch
