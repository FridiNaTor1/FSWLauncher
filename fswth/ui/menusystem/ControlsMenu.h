#pragma once
// The port's pages behind OPTIONS / CONTROLLER OPTIONS: what each button and key does in every situation, on a picture of
// the device in use; other keys for the commands (input/InputSysBindings.h); other buttons on the controller. They are
// drawn here, nothing of them is in menu.ui. Their states are the original's NETSTATE_CONTROLLERSELECT, KEYMAPPINGBASIC and
// CONTROLLERSETUP; the last two have a place in the state flow but had no page in this version.

namespace fsw::input {
struct PadState;
}

namespace fswth::controls_menu {

void AddMenus();
void RestoreDefaults();  // of CONTROLLER OPTIONS

// A page waits for the key or button that is to be the new one: the menus get none
bool IsWaiting();
// The controller of `player` before the menus: nothing while a page waits, and nothing of what is still held then
void Filter(int player, fsw::input::PadState &pad);

}  // namespace fswth::controls_menu
