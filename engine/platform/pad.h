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

#include "platform/input_frame.h"
#include "platform/controller_family.h"

namespace fsw::pad {
bool init();      // SDL_INIT_GAMECONTROLLER + mappings; false: keyboard only
void shutdown();
void handleEvent(const SDL_Event& e);  // device added / removed, keys, mouse
// The input of this VBlank. `keyboardFocus`: keys count (the window has focus; headless: false).
input::InputFrame poll(bool keyboardFocus);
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
void noteKeyboardMouse();
// The touch screen was used (touch_input.h): it is the device in use until a controller, a key or a real mouse is.
void noteTouch();
bool touchActive();
const char* controllerName(int port);  // "" when none
// Captured mouse (relative mode: hidden, held in the window): the motion is reported as a running position (mouseX /
// mouseY move by the relative motion, unclamped), so the frames keep their format. Leaving it puts the pointer at
// (x, y) in the window.
void setCapturedMouse(SDL_Window* window, bool captured, int x, int y);
// Controller rebinding (every controller; not the keyboard pad): poll's buttons go through the map of their port (a
// split screen player's own; port 0 the single player's). physicalButtons: a port's buttons before the map in the
// last poll (the rebinding page waits on them).
void setButtonMap(const input::ButtonMap& map, int port = 0);
uint16_t physicalButtons(int port);
// The pad's motors (the game's PS2PAD_DirectActuators, mmi/controller.h MotorOutput): the DualShock 2's small motor is
// on / off, the big one 0..255; SDL's high / low frequency motors of the port's controller. Kept on until changed.
void setMotors(int port, bool small, int big);
}  // namespace fsw::pad
