#pragma once
// The platform's pads: SDL game controllers (SDL's own table plus the bundled SDL_GameControllerDB, then
// SDL_GAMECONTROLLERCONFIG) and the keyboard, turned into the DualShock 2 states the game's pad layer reads
// (input_frame.h -> MMI::sPs2pads). Port 0 follows the last controller used. Port 1 takes another available pad.
// The keyboard is also a pad on port 0, so the game sees a controller even with none plugged in
// (ShellInit waits for controller 1 before the language menu).
// Positions, not labels: the bottom face button is Cross, right Circle, left Square, top Triangle; LB/RB = L1/R1,
// the triggers L2/R2 with their travel as the pressure, Back = Select.
// Default keyboard: arrows = D-pad, WASD = left stick, IJKL = right stick, Space = Cross, Backspace = Circle,
// Q = Square, E = Triangle, 1 / 3 = L1 / R1, Z / C = L2 / R2, Return = Start, Tab = Select, F / H = L3 / R3.
#include <SDL.h>

#include <array>
#include <string>
#include <vector>

#include "platform/input_frame.h"
#include "platform/controller_family.h"
#include "platform/screen_keyboard.h"

namespace fsw::pad {
bool init();      // SDL_INIT_GAMECONTROLLER + mappings; false: keyboard only
void shutdown();
void handleEvent(const SDL_Event& e);  // device added / removed, keys, mouse
// The input of this VBlank. `keyboardFocus`: keys count (the window has focus; headless: false).
input::InputFrame poll(bool keyboardFocus);
// Typing into a menu's text field (typing.h): `field` names the open one, 0 when there is none; call it before a frame's
// events. The field's keys are missing from poll(). typed(): the text since the last call.
// `screen`: the field for the system's screen keyboard, which comes up when a finger or the mouse opened the field or
// asks for it; null: never (VR). With a controller the page's own letters stay.
void setTyping(uint32_t field, const keyboard::Field* screen = nullptr);
bool typing();
std::u32string typed();
// In local co-op pad motion never changes ownership. Keyboard reserves
// port zero for keyboard/mouse and puts the first pad on port one.
enum class Assignment { Active, TwoPads, Keyboard, Swapped };
void assign(Assignment assignment);
int connectedControllers();
// The controller a port played with was unplugged and no other controller took the port: port 0 only while the
// player is still on the pad (a key, the mouse or the touch screen counts as playing on), until a controller comes
// back. Drives the game's ControllerReconnectManager (fsw/main/controller_reconnect.h).
bool controllerLost(int port);
input::ControllerFamily lastInputFamily();
bool activeDualSense();
// The touch screen was used (touch_input.h): it is the device in use until a controller, a key or a real mouse is.
void noteTouch();
bool touchActive();
const char* controllerName(int port);  // "" when none
// Captured mouse (relative mode: hidden, held in the window): the motion is reported as a running position (mouseX /
// mouseY move by the relative motion, unclamped), so the frames keep their format. Leaving it puts the pointer at
// (x, y) in the window.
void setCapturedMouse(SDL_Window* window, bool captured, int x, int y);
// The captured mouse's motion since the last poll(), up to now: takes the motion events waiting in SDL's queue (the
// next poll() reports them too). Main thread.
std::array<int, 2> freshMotion();
// The same for the free pointer: its newest place in the window. False: it is captured, or nobody has seen it yet
bool freshPointer(int& x, int& y);
// Call it once before each step's reads: from then on a controller's button that went down and up again between two steps
// (the game stood still for a moment) is down for one of the next steps, in the order they were pressed (press_queue.h).
void nextPresses();
// Controller rebinding (every controller; not the keyboard pad): poll's buttons go through the map of their port (a
// split screen player's own; port 0 the single player's). physicalButtons: a port's buttons before the map in the
// last poll (the rebinding page waits on them).
void setButtonMap(const input::ButtonMap& map, int port = 0);
uint16_t physicalButtons(int port);
// For more players at one machine than the two ports above: each controller by itself, in the order they were connected.
// A controller that is plugged in again has a new id; one that is gone reads as not connected. Its buttons go through `map` only.
std::vector<SDL_JoystickID> controllers();
SDL_JoystickID controllerOf(int port);  // the one a port above plays with now, -1: none
input::PadState readController(SDL_JoystickID id, const input::ButtonMap& map = {});
input::ControllerFamily controllerFamily(SDL_JoystickID id);
void rumbleController(SDL_JoystickID id, uint16_t low, uint16_t high);  // kept on until changed
// The pad's motors (the game's PS2PAD_DirectActuators, mmi/controller.h MotorOutput): the DualShock 2's small motor is
// on / off, the big one 0..255; SDL's high / low frequency motors of the port's controller. Kept on until changed.
void setMotors(int port, bool small, int big);
}  // namespace fsw::pad
