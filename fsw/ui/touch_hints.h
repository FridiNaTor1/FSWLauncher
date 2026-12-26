#pragma once
// QoL, not in the original (notes/TOUCH.md "Hints"): on the touch screen the lessons show what to touch. The step's
// waiting condition says what the player must do (script/player_goals.h); Choose turns that, by the HUD's state, into one
// control or finger movement and a short line of text. That one table serves all lessons. Drawn: the wanted button
// blinks, an arrow points at it; for a finger movement a mark shows it; an arrow stands over a place in the world.
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "scene/scene_math.h"
#include "script/expression.h"
#include "ui/touch_ui.h"

namespace fsw::render {
class DisplayList;
struct FrameLayout;
}

namespace ui::touch {

struct Hint {
    enum class Gesture { None, Tap, Hold, Swipe, Place } gesture = Gesture::None;
    int slot = -1;                          // the button (Slot), -1 none
    uint16_t arm = 0;                       // or an arm of the D-pad (a PadBit)
    std::optional<fsw::scene::Vec3> place;  // Swipe: what to turn or aim at; Place: where the finger goes
    const char* text = nullptr;             // the line's key (port-<LANG>.txt)
    bool operator==(const Hint& o) const { return gesture == o.gesture && slot == o.slot && arm == o.arm && text == o.text; }
};

// What Choose has to know of the HUD
struct Situation {
    Mode mode = Mode::Team;
    bool zoomed = false;
    int item = 0;            // the special-item state's pick (Context::specialItem)
    bool launcher = false;   // the grenade launcher's sight is up
    bool aimed = false;      // the sight or the throw is on the target
    bool placed = false;     // the movement cursor is where the order goes
    bool underway = false;   // the team is on its way
    std::optional<fsw::scene::Vec3> target;  // the enemy or training target that must fall
    std::function<bool(int)> locked;         // a TUIActionID
};
Hint Choose(const fsw::script::PlayerGoal& goal, const Situation& now);

// One VBlank: `ctx` as the controls have it, whether a finger is down
void UpdateHint(const Context& ctx, bool finger, float dt);
void ResetHint();
// The hint to draw (strength 0..1), and the buttons that a script has locked (a bit per Slot; the D-pad's arms by PadBit)
struct HintView {
    Hint hint;
    float strength = 0, time = 0;
    std::optional<fsw::scene::Vec3> way;  // Place: where the finger goes first, around what is between
    bool hidden = false;                  // the camera does not see that place
};
const HintView& CurrentHint();
struct Locks {
    uint32_t slots = 0;
    uint16_t arms = 0;
};
Locks LockedControls(const Context& ctx, const std::array<Button, kSlots>& buttons);
void DrawHint(fsw::render::DisplayList& list, const fsw::render::FrameLayout& layout);

// The place of the text's box (output pixels) for an arrow at (x, y) that comes from it: clear of `taken` and inside the
// screen, as near as possible. False: nowhere.
struct Area {
    float x0, y0, x1, y1;
};
bool PlaceText(float x, float y, float gap, float w, float h, const Area& screen, const std::vector<Area>& taken, Area* out);

}  // namespace ui::touch
