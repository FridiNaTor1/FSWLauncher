#pragma once
// The buttons and keys in the texts and on the HUD: those of the device the player holds, at once when it changes. The
// pictures are the first game's (engine/platform/prompt_atlas.h).
//
// A text names a button by the console's, "{A}", where it lies on the controller. With the keyboard that is the key for
// the same thing: in a menu the menu's, in a mission the one the player chose (input/InputSysBindings.h). The port's own
// tables (menu_text.h) can also write "{confirm}", a command by its name, and "{=ESC}", a key that stays.
#include <array>
#include <string>
#include <string_view>

#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "platform/controller_family.h"
#include "platform/input_frame.h"
#include "platform/pad_diagram.h"
#include "platform/touch_buttons.h"

namespace fswth::prompts {

using Family = fsw::input::ControllerFamily;

// Before each step's input is used. `bLive`: from the devices of this machine, not from a recording
void SetInput(const fsw::input::InputFrame &input, bool bLive);
// The settings' style: "auto", or the pictures of one controller ("xbox", "ps5" ...) whatever is in use
void SetStyle(std::string_view style);
const std::string &GetStyle();

// What the player whose turn it is plays with
Family GetFamily();
bool IsKeyboard();
bool IsTouch();  // the touch screen, whose buttons are input/InputSysTouch.h's
// The controller to show on the control pages: the one in use, with the keyboard the last one
Family GetPadFamily();
bool IsDualSense();

// Each player's button map
fsw::input::ButtonMap &GetButtonMap(int player);

// A button in a text: a picture, or a name for a key without one
struct Picture {
    ZeroTexGroup *texture = nullptr;
    std::u16string label;
    explicit operator bool() const { return texture || !label.empty(); }
};
Picture GetPicture(wchar code);
Picture GetKeyPicture(int key);
Picture GetPadPicture(fsw::input::PadPrompt button);  // the button itself, whatever it is mapped to
// A touch button's picture; `bText`: without the room around it
ZeroTexGroup *GetTouchPicture(fsw::touch::Icon icon, bool bText);
// The controller's button (PadBit) that a "{A}" at the start of `text` names; `move`: the command that opens the cursor
struct PadCode {
    uint16_t bit = 0;
    bool move = false;
};
PadCode GetPadCode(const wchar *text);
// One of the port's own pictures (PNG); the group stays empty when it can't be read
void ReadPicture(ZeroTexGroup &group, const unsigned char *data, size_t size);
ZeroTexGroup *GetControllerPicture(fsw::prompts::PadPicture picture);
// The Vita's icon for a buddy team (runtime/touch_buttons.h), 0 or 1: its disc, its ring and the soldiers
std::array<ZeroTexGroup *, 3> GetTouchPictures(int team);
wchar GetButtonCode(fsw::input::PadPrompt button);  // the same in a text
// The code of a table's name in braces, 0: none
wchar GetCode(std::string_view name);

// The HUD's and the pop-ups' own pictures of buttons; null: not one of them. It stays the same one when the device changes.
ZeroTexGroup *GetHUDPicture(CRC texture);
// What they show for the current player; before the HUD is drawn
void UpdateHUDPictures();

// Texts drawn meanwhile belong to a menu
class InMenu {
public:
    InMenu();
    ~InMenu();
    InMenu(const InMenu &) = delete;
    InMenu &operator=(const InMenu &) = delete;
};

}  // namespace fswth::prompts
