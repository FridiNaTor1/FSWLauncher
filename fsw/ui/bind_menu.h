#pragma once
// QoL: Options > Controls' two mapping pages as one table (kbm_bindings.h, input::ButtonMap): a label column, then a
// cell per key (the PC's three KeyMap slots) or per player's controller, under the group headings of the PC version's
// ControllerHelp page. The PC only shows its keys there (they are changed in KeyMap.txt); here Select on a cell waits
// for the next key, mouse button, wheel step or controller button.
//   d-pad / arrows   move between the cells (held: repeats), sliders and selectors change with Left / Right
//   Select           change the cell; X / Delete clears a key; Y the defaults (asks first); L1 / R1 the next group
//   mouse            hover, click a cell, drag a slider or the scroll bar, wheel; touch: tap, swipe, taller rows
// The table is one control (CUIControl's Pointer* hooks, ui_kbm.cpp). Both maps are kept in fsw.ini ([controls],
// [pad], [pad2]) by SaveSettings (ui/settings_file.h).
#include <cstdint>
#include <string>

#include "platform/input_frame.h"

namespace ui {
void OpenKeyboardMenu();
void OpenControllerMenu();

// What the page waits for: 0 nothing, 1 a key, 2 a controller button. The menus take no other input meanwhile.
int RebindWaiting();
// One input frame, before the menus see it: `physical` the pads' buttons before their maps, the sizes as SetFrame's.
// Esc (a pad's Circle or Triangle, the page's Cancel button, ten seconds) cancels, Delete or Backspace (a pad's Square,
// the Clear button) clear the key. True while the page owns the input.
bool RebindFrame(const fsw::input::InputFrame& in, uint16_t physical, int winW, int winH, int outW, int outH);
// The key / PadBit pressed for the waiting cell, or its end without a change.
void FinishRebind(int value, bool cancel = false);

// The table's state, for the tests.
struct BindView {
    int row = 0, column = 0;    // the selected row (headings count) and cell
    int first = 0, visible = 0, rows = 0;
    int command = -1;           // the selected row's kbm::Command / ButtonMap index, -1 a setting
    bool warning = false;       // the status names another command that lost or shares the key
    std::u16string label, status;
};
bool BindPage(BindView* out);  // false: neither page is open
}  // namespace ui
