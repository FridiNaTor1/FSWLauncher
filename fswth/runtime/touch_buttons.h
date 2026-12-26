#pragma once
// QoL (PS Vita): the handheld's touch panels for the buttons it has not. Not in the original.
//   - BLACK and WHITE (buddy team 1 / 2): an icon in each of the front screen's top corners, size and places as in the
//     first game (platform/vita_controls.h). A finger that goes down on one holds the button until it lifts, so the
//     menus that open while a button is held work too.
//   - The click of the left stick: a tap anywhere on the rear panel.
// The shoulder buttons are the triggers. The icons stand with the HUD, and only while the input maps in use know their
// button; the rear panel does nothing where the click does nothing.
namespace fsw::ini {
struct Document;
}
namespace fsw::input {
struct InputFrame;
}

namespace fswth::touch_buttons {

#ifdef __vita__
void Read(fsw::input::InputFrame &input);  // vita::padHook: the panels into the first controller
void Submit();                             // before the HUD's icons are drawn
// [controls] touch_icons and rear_click
void Load(const fsw::ini::Document &doc);
void Save(fsw::ini::Document &doc);
#else
inline void Submit() {}
inline void Load(const fsw::ini::Document &) {}
inline void Save(fsw::ini::Document &) {}
#endif

}  // namespace fswth::touch_buttons
