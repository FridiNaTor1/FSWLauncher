#pragma once
// The game-facing input layer (C:/FSW/LIBRARIES/SOURCE/INPUT/PS2/Input.cpp, SLES_531.14 0x40d930-0x40dff0), ported:
//   Input::Init 0x40de18, Input::Update 0x40de80 (-> FUN_0040d930), Input::Query 0x40def0, Input::Reset 0x40df90,
//   Input::SetInputEventHandler 0x40dea0, Input::SetGamepadChangeHandler 0x40dea8, Input::SetInputFeedback 0x40ddd0
//   (the motors, mmi/controller.h), Input::MousePos / ShowCursor / IsCursorVisible.
// Update runs MMI::InputUpdate, then for each of 4 controllers turns MMI::gController into 6 axes (left x/y, right
// x/y as (int)(v * 31) * 0x380, L1 / R1 as 0 / 0x7fff) and 14 button bytes (0 / 0x80), raises the axis / button
// callbacks on changes and latches presses (buttonValue) and releases (buttonClear) for Query. The face buttons'
// order differs in the shell (g_IsInShell): in a mission byte 11 is Triangle and byte 9 Circle, in the shell the
// other way round. Select has no byte (byte 5 stays 0). The original never reads R3 and leaves byte 7 at 0, although its
// HUD has the command (THUDButtonID 8, the team's facing); QoL: byte 7 is R3 here, for the controls that give it (a
// controller's Facing row, the keyboard's FACING key, the VR gesture).
#include <cstdint>

// The game's "in the front end" flag (Main.cpp: RunLevel sets it); Input::Update reads it. Defined with the input
// layer so the engine library links on its own.
extern int g_IsInShell;

namespace Input {

inline constexpr int kAxes = 25;       // axisValue[0..24]: 1 + 6 per controller (index 0 unused)
inline constexpr int kButtons = 0x138; // buttonValue / buttonClear: 0x100 + 14 per controller (+ keyboard below 0x100)
inline constexpr int kButtonBase = 0x100;
inline constexpr int kButtonsPerController = 14;
// Button bytes of a controller (index into the 14): 0 Up, 1 Down, 2 Left, 3 Right, 4 Start, 6 L3, 7 R3, 8 Cross,
// 9 Circle (shell: Triangle), 10 Square, 11 Triangle (shell: Circle), 12 R2, 13 L2.
enum : int { kUp = 0, kDown = 1, kLeft = 2, kRight = 3, kStart = 4, kL3 = 6, kR3 = 7, kCross = 8, kFace9 = 9, kSquare = 10,
             kFace11 = 11, kR2 = 12, kL2 = 13 };

using AxisHandler = void (*)(int axis, int delta);
using ButtonHandler = void (*)(int button, int down);
using GamepadChangeHandler = void (*)(int controller, bool connected);
struct InputEvent;
using InputEventHandler = bool (*)(InputEvent&);

extern int axisValue[kAxes];
extern uint8_t buttonValue[kButtons];
extern uint8_t buttonClear[kButtons];

void Init();
void Update(unsigned flags = 0);
void Query(float dt, short* axes, bool* buttons);  // axes: kAxes entries, buttons: kButtons entries
void Reset();
void SetInputFeedback(unsigned controller, float big, float small);
void SetInputEventHandler(InputEventHandler handler);
void SetGamepadChangeHandler(GamepadChangeHandler handler);
void SetAxisHandler(AxisHandler handler);      // (the original's 0x70fe60; no setter is named in the binary)
void SetButtonHandler(ButtonHandler handler);  // (0x70fe64)
const uint8_t* ControllerButtons(int controller);  // the 14 bytes of the last Update
void ResetState();                                 // tests: power-on state

}  // namespace Input
