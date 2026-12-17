#pragma once
// Controller and keyboard handling for the launcher, after SafeHouse's launcher/ui/gamepad_nav.h, face_buttons.h and
// prompt_bar.h (MIT, same author), reduced to what this launcher needs:
// - the pad that was used last drives the interface (not only GLFW joystick 1);
// - D-pad / left stick move ImGui's focus, South confirms and East goes back (swapped for Nintendo's layout),
//   LB / RB switch pages, Start is the page's main action;
// - the prompt bar shows the icons of the device used last: the pad's family (Kenney Input Prompts, CC0), keycaps
//   after keyboard input, nothing after mouse input.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include <GLFW/glfw3.h>
#include <imgui.h>

#include "platform/controller_family.h"


namespace fsw::ui {
using Family = input::ControllerFamily;
enum class Device { Mouse, Keyboard, Pad };
// The status bar's name of a pad family ("STEAM CONTROLLER"): every family has one.
const char* familyLabel(Family family);
// Pad buttons by position (GLFW's gamepad layout), the atlas cell order of the prompt images.
enum class Button { South, East, West, North, LB, RB, LT, RT, Back, Start, LS, RS, LSPress, RSPress,
                    DpadUp, DpadDown, DpadLeft, DpadRight, Dpad, Guide, None };

struct PadEdges {
    bool back = false, start = false, lb = false, rb = false, west = false, north = false;
};

class Input {
public:
    // Installs the key / mouse callbacks that track the last used device (before ImGui's backend, which chains them).
    void attach(GLFWwindow* window);
    // Once per frame after the platform backend's NewFrame: reads the pads and feeds ImGui.
    PadEdges update(int promptStyle);
    // After the window was away (a game was running): take the pads' current state as the baseline, so buttons
    // held or pressed during the game don't act on the launcher when it comes back, and release ImGui's pad keys.
    void resync();
    Device lastDevice() const { return m_device; }
    Family family() const;  // what the prompts show: the forced style, else the device used last
    std::string padName() const { return m_padName; }
    bool padPresent() const { return m_jid >= 0; }
    // For the screenshot hook: pretend this device was used last.
    void forceDevice(Device device, Family family) { m_device = device, m_padFamily = family, m_forced = true; }

    static Input& instance();
    void noteKeyboard() { if (!m_forced) m_device = Device::Keyboard; }
    void noteMouse() { if (!m_forced) m_device = Device::Mouse; }

private:
    Device m_device = Device::Mouse;
    Family m_padFamily = Family::Xbox;
    int m_promptStyle = 0;
    int m_jid = -1;
    std::string m_padName;
    bool m_forced = false;
    std::array<GLFWgamepadstate, GLFW_JOYSTICK_LAST + 1> m_previous{};
    bool m_prevStick[4] = {};
    double m_repeatAt[4] = {};
    // Buttons still held from the game when the launcher came back (resync): ignored until released, so the press
    // that quit the game does not also press the launcher's focused button (Play: the game started again).
    std::array<bool, GLFW_GAMEPAD_BUTTON_LAST + 1> m_latched{};
};

// ---------------------------------------------------------------- prompts
struct Hint {
    Button button;      // pad button (Button::None: keyboard only)
    int key;            // GLFW key shown after keyboard input, 0: none
    const char* label;  // "Select"
};
// Loads the prompt atlases (needs the GL context).
void loadPromptAtlases();
// Draws the hints right-aligned ending at `right` (vertical centre `centerY`); returns the width used.
float drawHints(ImDrawList* dl, float right, float centerY, const std::vector<Hint>& hints);
}  // namespace fsw::ui
