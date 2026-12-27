#pragma once
// The missions' keyboard and mouse, as in the PC version of the game (this build of it knows the devices and the ways
// their axes take, but nothing fills them). The frame loop gives the state of the keys, the input system reads two more
// devices from it, and the game's input maps get lines for them; the menus' keys are in ui/menusystem/MenuKeyboard.
#include "fswth/fwd.h"
#include "fswth/input/InputArray.h"

namespace fsw::input {
struct KbmState;
}

namespace fswth::mission_mouse {

// Adds the keys' and buttons' lines to the maps of xbox_controls.ini
void AddInputMaps();

// Before each InputSysManager::Update. `keys`: without what was down before a menu closed. `bPadUsed`: the controller is
// what the player plays with. `bOwnPointer`: the state comes from the window; else (a route, a recording) the mouse's
// place counts only by its changes.
void SetState(const fsw::input::KbmState &keys, bool bPadUsed, bool bOwnPointer);
void ReadDevices(InputArray<InputDevice> &Devices);

// True while the maps in use are a mission's or a replay's
bool IsInMission();

enum Use {
    NONE,      // the pointer is the system's: menus, films, or the player plays with a controller
    CAPTURED,  // the mouse's way turns the camera or the aim, there is no pointer
    POINTER,   // the pointer shows a place in the world or on the radar
};
Use GetUse();
bool TurnsCamera();  // now the mouse's way turns the camera, and nothing else
// The pointer's place, 0..1 from the left and from the top: in the player's window, and on the whole display
void GetPointer(float &x, float &y);
void GetPlace(float &x, float &y);
// Its place in the player's window by now, not that of the last step: for pictures
void GetFreshPointer(float &x, float &y);
void ForgetPlace();  // the window's pointer was put somewhere else: that was no motion

// What the axis callbacks multiply a device's value with
float AxisScale(int DeviceID);
// The camera's tilt is turned round by the controller's setting; this one undoes it if the mouse has its own
float CameraTiltSign();

// At the picture's edges the pointer turns the camera; for the cursors that lie where it points
void ScrollAtEdges(float dt);
// From the camera through the pointer
void GetPointerRay(ZeroVector3 &from, ZeroVector3 &way);
// True once for each new place of the pointer or of the picture under it
bool HasPointerMoved();
void PickAgain();

// An open radial menu: a short way of the mouse takes a direction, like the stick
void UpdateRadial();

struct Settings {
    int camera = 192;        // [controls] camera_sensitivity, 0..254; 192: the original's
    int invertY = -1;        // [controls] mouse_invert_y: 0 or 1; -1: as the controller's
};
extern Settings g_Settings;

}  // namespace fswth::mission_mouse
