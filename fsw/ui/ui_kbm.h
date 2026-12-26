#pragma once
#include <string>
// QoL (not in the original): keyboard and mouse in the front end's menus, and the button legend's prompts for the
// device used last. Kept apart from the ported menu code, which only calls the hooks below:
//   - CUIInputManager::Update -> kbm::Update after the pads' messages;
//   - CUIMenu::Render's legend -> kbm::DrawLegendKey for each visible action, or the legend as buttons
//     (CUIMenu::RenderButtonLegend, kbm::ButtonLegend) on touch and while the keyboard / mouse are in use.
//
// Keyboard: the keys already reach the menus as pad 0 (engine/platform/pad.h: arrows = D-pad, Space = Cross,
// E = Triangle, Q = Square, Backspace = Circle, Return = Start). On top of that, Escape is the menus' Back (kMsgBack,
// the shell's Triangle) and Return / keypad Enter select (kMsgA) where Start would not (a menu without a
// StartFunction, a focus that is not a movie; there Start already does the job).
// A text field (the name grid, the chat's key page) takes the keyboard's own letters (platform/typing.h, SetTyped):
// Backspace deletes, Delete clears, Return is OK, Escape Back, Tab shows / hides a password, Ctrl+V pastes. After an
// arrow key Return (or Space, where the field has no spaces) presses the key chosen in the grid instead.
// Mouse: moving over a control's rectangle (the one its Render draws: pos, width x height; a selector's data
// rectangle too; a list box's rows; the name grid's cells) focuses it as the D-pad would (CUIMenuManager::SetFocus);
// the left button sends kMsgA / kMsgAUp to it (a selector or slider steps left / right by the half clicked instead),
// the right button Back, the wheel Up / Down (Left / Right on a focused selector or slider). A click on no control
// is Start on a menu with a StartFunction (the title's "press start") and kMsgA on a movie.
// The legend: while the keyboard / mouse are in use its entries are buttons in the front end's button art, as on
// touch (CUIMenu::LegendRect's layout): the mouse over one highlights it, the left button pressed on it shows it
// pressed and its release there sends the entry's message (Select on a name grid finishes it, as on touch); the
// entry's key held shows it pressed too, and a small keycap names that key. A controller brings the glyphs back.
// Prompts follow the last input family. The controller layouts and the keyboard keycaps use the bundled CC0
// Kenney Input Prompts atlases.
#include <cstdint>
#include <optional>
#include <vector>

#include "platform/screen_keyboard.h"
#include "platform/controller_family.h"
#include "platform/input_frame.h"
#include "ui/ui_core.h"

class CUIMenu;

namespace ui::kbm {

enum class Device { Pad, Keyboard };
using Family = fsw::input::ControllerFamily;
using fsw::input::PadPrompt;


// The device used last, from consecutive input frames: a key / mouse button / wheel change or a mouse move is the
// keyboard; a pad button change or a stick past half travel with no key held is a pad (the keyboard drives pad 0 too).
class DeviceTracker {
public:
    Device Update(const fsw::input::InputFrame& f);
    Device Last() const { return m_last; }

private:
    bool m_have = false;
    fsw::input::InputFrame m_prev;
    Device m_last = Device::Pad;
};

// A window position (SDL window coordinates) -> UI units: window -> output (the drawable, `outW` x `outH`) -> frame
// (frame_layout.h, inverted) -> the menu plane (UnprojectUi).
Vec2 WindowToUi(float mx, float my, int winW, int winH, int outW, int outH);

// This VBlank's input (fsw/runtime: after the pads are read) and the window / output sizes for the mouse.
void SetFrame(const fsw::input::InputFrame& f, int winW, int winH, int outW, int outH,
              std::optional<Family> family = {}, bool menuInputBlocked = false);
// A key or a button of the mouse is down (KbmState::any)
bool AnythingHeld();
// The output (target) size SetFrame last received (0 x 0 before the first frame)
void OutputSize(int* outW, int* outH);
// Store a decoded RGBA8 prompt atlas.
using AtlasLoader = bool (*)(Family, std::vector<uint8_t>*, int*, int*);
void SetAtlasLoader(AtlasLoader loader);
void SetPromptAtlas(Family family, const std::vector<uint8_t>& rgba, int width, int height);
void SetPromptStyle(std::string_view style);
Family PromptFamily();
void SetDualSense(bool active);
bool DualSensePicture();
PadPrompt BoundPrompt(PadPrompt button);
// The name of a physical pad button (input_frame.h bit) on a controller family, as the controls page and the text's
// button tokens show it (the Vita's L2 / R2 / L3 / R3: the touch zone the player assigned).
std::u16string PadButtonLabel(Family family, uint16_t bit);
bool PadPromptMaterial(PadPrompt button, fsw::render::Material2D* m, float uv[4]);
// The controller whose names and pictures the pages show: the one in use, with the keyboard the last one. And the
// picture of a physical button (input_frame.h bit), whatever it is mapped to.
Family PadFamily();
bool PadButtonMaterial(uint16_t bit, fsw::render::Material2D* m, float uv[4]);

// The open text field for this frame's typing (pad.h setTyping): another number for every field, 0 without one.
uint32_t TypingField();
// That field for the system's screen keyboard: what it holds, and its text line in window coordinates.
fsw::keyboard::Field ScreenField();
// The system's screen keyboard is open (it leaves only the field in sight).
void SetScreenKeyboard(bool open);
bool ScreenKeyboard();
// The text typed for it since the last call; Update writes it.
void SetTyped(std::u32string text);

// CUIInputManager::Update's hook. `menuBefore`: the current menu before the pads' messages of this frame (a menu
// they changed takes no keyboard / mouse message in the same frame). `enabled`: CUIInputManager::enabled.
void Update(const CUIMenu* menuBefore, bool enabled);
// The keyboard atlas' keycap `cell` (row-major, 7 cells of 144 x 144 per row from (16, 16), the 112 x 112 keycap at
// the cell's top left: 0 Return, 1 Escape, 2 Tab, 3 Space, 4 Backspace, 6..9 the arrows up, down, left, right,
// 13..38 'A'..'Z', 39..48 '0'..'9'): its material (Modulate, the texel alpha) and texture window u0, v0, u1, v1;
// false without an atlas.
bool KeycapMaterial(int cell, fsw::render::Material2D* m, float uv[4]);
// Replaces a menu legend icon with the active device's glyph.
void DrawLegendKey(int i, Vec2 pos, float width, float height, uint32_t colour);
// The port's L1 / R1 legend icon (CUIMenu::shoulderText): the shoulder button's glyph or its key ('1' / '3').
void DrawShoulderKey(bool right, Vec2 pos, float width, float height, uint32_t colour);
Device LastDevice();
// QoL (Android touch, ui/touch_ui.h): the mouse is a finger: focus on touch, choose on release, drag sliders and
// selectors, swipe lists (no hover, no right button).
void SetTouchMenus(bool on);
bool TouchMenus();
bool TakesFinger(float x, float y, int winW, int winH, int outW, int outH, bool hand, bool on);
// The finger touching a menu, not dragging: where it went down (UI units); false otherwise
bool TouchPointerDown(Vec2* p);
// The legend drawn as buttons (touch, or the keyboard / mouse used last) instead of the controller's glyphs.
bool ButtonLegend();
void DrawMenuRay();
const char16_t* VrLegend(int index);
// How legend button i (CUIMenu::LegendAt's 0..5) of menu m looks now.
enum class LegendLook { Plain, Hovered, Pressed };
LegendLook LegendButtonLook(const CUIMenu* m, int i);
// The keyboard atlas' keycap cell (KeycapMaterial) of the key that does legend entry i (0..5); -1 none.
int LegendKeycap(int i);
int LegendMouseKeycap(int i);
// A mapping page waits for a key (ui/bind_menu.h): the legend's X is Delete, and no mouse button does an entry.
void SetRebindLegend(bool on);

}  // namespace ui::kbm
