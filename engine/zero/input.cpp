#include "zero/input.h"

#include <cstring>

#include "mmi/controller.h"

int g_IsInShell = 0;

namespace Input {

int axisValue[kAxes];
uint8_t buttonValue[kButtons];
uint8_t buttonClear[kButtons];

namespace {
struct ControllerInput {        // 0x7671a8, 0x28 bytes per controller
    int axis[6];                // left x, left y, right x, right y, L1, R1
    uint8_t button[kButtonsPerController];
};
ControllerInput sControllers[4];
uint8_t sDisconnected[4][kButtonsPerController];  // 0x767900: cleared when a controller goes away (not read here)
uint32_t sLastActive = 0;                         // 0x711844
bool sInited = false;                             // 0x70fe5b
InputEventHandler sEventHandler = nullptr;        // 0x70fe5c
AxisHandler sAxisHandler = nullptr;               // 0x70fe60
ButtonHandler sButtonHandler = nullptr;           // 0x70fe64
GamepadChangeHandler sGamepadChange = nullptr;    // 0x70fe68
}  // namespace

// 0x40de18
void Init() {
    // (axisName 100 bytes and buttonName 0x4e0 bytes: name tables for the debug UI, cleared here, filled nowhere)
    MMI::InputUpdate();
    sInited = true;
    sLastActive = MMI::BOLTActiveControllers;
}

// 0x40d930 (Update 0x40de80 calls it)
void Update(unsigned) {
    MMI::InputUpdate();
    for (int c = 0; c < 4; ++c) {
        const uint32_t bit = 1u << c;
        const uint32_t was = sLastActive & bit, is = MMI::BOLTActiveControllers & bit;
        if (was == 0) {
            if (is != 0) {
                MMI::BOLTControllerSetMotors(c, 0, 0);
                if (sGamepadChange) sGamepadChange(c, true);
            }
        } else if (is == 0) {
            // Neutralize held input before the disconnected port stops polling.
            sControllers[c] = {};
            for (int i = 0; i < 6; ++i) axisValue[1 + c * 6 + i] = 0;
            const int first = kButtonBase + c * kButtonsPerController;
            std::memset(buttonValue + first, 0, kButtonsPerController);
            std::memset(buttonClear + first, 0, kButtonsPerController);
            std::memset(sDisconnected[c], 0, kButtonsPerController);
            if (sGamepadChange) sGamepadChange(c, false);
        }
        if (!is) continue;

        ControllerInput& in = sControllers[c];
        const MMI::CONTROLLERDATA& d = MMI::gController[c];
        const uint32_t b = d.buttons;
        int oldAxis[6];
        uint8_t oldButton[kButtonsPerController];
        std::memcpy(oldAxis, in.axis, sizeof oldAxis);
        std::memcpy(oldButton, in.button, sizeof oldButton);
        auto on = [b](uint32_t mask) { return uint8_t((b & mask) ? 0x80 : 0); };
        in.button[kUp] = on(MMI::kButtonUp);
        in.button[kDown] = on(MMI::kButtonDown);
        in.button[kLeft] = on(MMI::kButtonLeft);
        in.button[kRight] = on(MMI::kButtonRight);
        in.button[kStart] = on(MMI::kButtonStart);
        in.button[kL3] = on(MMI::kButtonL3);
        in.button[kR3] = on(MMI::kButtonR3);  // (QoL: not in the original, input.h)
        in.button[kR2] = on(MMI::kButtonR2);
        in.button[kL2] = on(MMI::kButtonL2);
        in.button[kCross] = on(MMI::kButtonCross);
        in.button[kSquare] = on(MMI::kButtonSquare);
        if (g_IsInShell == 0) {
            in.button[kFace11] = on(MMI::kButtonTriangle);
            in.button[kFace9] = on(MMI::kButtonCircle);
        } else {
            in.button[kFace11] = on(MMI::kButtonCircle);
            in.button[kFace9] = on(MMI::kButtonTriangle);
        }
        in.axis[0] = int(d.lx * 31.0f) * 0x380;
        in.axis[1] = int(d.ly * 31.0f) * 0x380;
        in.axis[2] = int(d.rx * 31.0f) * 0x380;
        in.axis[3] = int(d.ry * 31.0f) * 0x380;
        in.axis[4] = (b & MMI::kButtonL1) ? 0x7fff : 0;
        in.axis[5] = (b & MMI::kButtonR1) ? 0x7fff : 0;
        for (int k = 0; k < 6; ++k) {
            const int axis = c * 6 + k + 1;
            if (sAxisHandler) sAxisHandler(axis, in.axis[k] - oldAxis[k]);
            axisValue[axis] = in.axis[k];
        }
        for (int k = 0; k < kButtonsPerController; ++k) {
            if (in.button[k] == oldButton[k]) continue;
            const int id = c * kButtonsPerController + k + kButtonBase;
            const bool down = (in.button[k] & 0x80) != 0;
            if (sButtonHandler) sButtonHandler(id, down ? 1 : 0);
            (down ? buttonValue : buttonClear)[id] = 1;
        }
    }
    sLastActive = MMI::BOLTActiveControllers;
}

// 0x40def0
void Query(float, short* axes, bool* buttons) {
    axes[0] = 0;
    for (int i = 1; i < kAxes; ++i) axes[i] = short(axisValue[i]);
    for (int i = 0; i < kButtons; ++i) {
        buttons[i] = buttonValue[i] != 0;
        const uint8_t cleared = buttonClear[i];
        buttonClear[i] = 0;
        buttonValue[i] = uint8_t(buttonValue[i] != 0 && !cleared);
    }
}

// 0x40df90
void Reset() {
    std::memset(axisValue, 0, sizeof axisValue);
    std::memset(buttonValue, 0, sizeof buttonValue);
    std::memset(buttonClear, 0, sizeof buttonClear);
}

// 0x40ddd0: the small motor's pulse level from `small`, the big motor from `big` (0..1 each)
void SetInputFeedback(unsigned controller, float big, float small) {
    if (controller == 6) controller = 0;
    MMI::BOLTControllerSetMotorsProfile(int(controller), int(small * 255.0f), int(big * 255.0f));
}

void SetInputEventHandler(InputEventHandler handler) { sEventHandler = handler; }
void SetGamepadChangeHandler(GamepadChangeHandler handler) { sGamepadChange = handler; }
void SetAxisHandler(AxisHandler handler) { sAxisHandler = handler; }
void SetButtonHandler(ButtonHandler handler) { sButtonHandler = handler; }
const uint8_t* ControllerButtons(int controller) { return sControllers[controller].button; }

void ResetState() {
    Reset();
    std::memset(sControllers, 0, sizeof sControllers);
    std::memset(sDisconnected, 0, sizeof sDisconnected);
    sLastActive = 0;
    sInited = false;
    sEventHandler = nullptr;
    sAxisHandler = nullptr;
    sButtonHandler = nullptr;
    sGamepadChange = nullptr;
    g_IsInShell = 0;
}

}  // namespace Input
