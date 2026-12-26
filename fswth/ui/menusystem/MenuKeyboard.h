#pragma once
// The port's own: in the menus the keyboard and mouse as a further way to press the first controller's buttons, and the
// pointer and the letters through the functions the original has for them (CMenuSystem::InputDigitalEventCallback,
// HandleKeyEvent). The missions' are in input/InputSysMouse.

namespace fsw::input {
struct KbmState;
struct PadState;
}

namespace fswth::menu_keyboard {

// Before the controllers are read; `pad`: that of the player whose keyboard it is. Keys held while a menu opens or closes count again once they have been released.
// `bOwnPointer`: the mouse's place is that of the window's pointer, not one from a route.
void Merge(const fsw::input::KbmState &keys, fsw::input::PadState &pad, bool bOwnPointer);
// The keyboard or the mouse, not a controller, was used last
bool IsInUse();
// After InputSysManager::Update, before the menus look at the events
void Update();
// The map of the reports and objectives, beside what the pad says: W A S D and a drag move it, the wheel brings it nearer.
// `x`, `y`, `zoom`: -1..1, -1..1, 0..1
void ControlMap(float &x, float &y, float &zoom);

}  // namespace fswth::menu_keyboard
