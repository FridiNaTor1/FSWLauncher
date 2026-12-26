#include "fswth/runtime/gamepad.h"

#include <algorithm>
#include <cmath>

#include "platform/input_frame.h"

namespace fswth::gamepad {

static State states[PORTS];
static Motors motors[PORTS];

void Set(int port, const State &state) {
    states[port] = state;
}

const State &Get(int port) {
    return states[port];
}

void SetMotors(int port, Motors value) {
    motors[port] = value;
}

Motors GetMotors(int port) {
    return motors[port];
}

static uint8_t FromDeadZone(uint8_t axis, float zone) {
    const float way = (static_cast<float>(axis) - 128.0f) / 128.0f, size = std::fabs(way);
    const float scaled = size <= zone ? size / zone * 0.5f : 0.5f + (size - zone) / (1.0f - zone) * 0.5f;
    return static_cast<uint8_t>(std::clamp(std::lround(128.0f + std::copysign(scaled, way) * 128.0f), 0l, 255l));
}

void SetDeadZone(fsw::input::PadState &pad, int percent) {
    if (percent == 50 || percent <= 0 || percent >= 100)
        return;
    for (uint8_t *axis : {&pad.lx, &pad.ly, &pad.rx, &pad.ry})
        *axis = FromDeadZone(*axis, static_cast<float>(percent) * 0.01f);
}

// By position: the bottom button is A. The console's black and white buttons are the shoulders, as on later pads.
State FromPad(const fsw::input::PadState &pad) {
    using namespace fsw::input;
    static constexpr struct { PadBit bit; Button button; } BUTTONS[] = {
        {kUp, UP}, {kDown, DOWN}, {kLeft, LEFT}, {kRight, RIGHT},
        {kStart, START}, {kSelect, BACK}, {kL3, LEFT_THUMB}, {kR3, RIGHT_THUMB},
    };
    static constexpr struct { PadBit bit; PressureIndex pressure; Analog analog; } ANALOGS[] = {
        {kCross, kPCross, A}, {kCircle, kPCircle, B}, {kSquare, kPSquare, X},
        {kTriangle, kPTriangle, Y}, {kR1, kPR1, BLACK}, {kL1, kPL1, WHITE},
        {kL2, kPL2, LEFT_TRIGGER}, {kR2, kPR2, RIGHT_TRIGGER},
    };
    State state;
    state.connected = pad.connected;
    for (const auto &b : BUTTONS)
        if (pad.buttons & b.bit)
            state.buttons = static_cast<uint16_t>(state.buttons | b.button);
    for (const auto &a : ANALOGS)
        state.analog[a.analog] = pad.pressure[a.pressure] ? pad.pressure[a.pressure] : pad.buttons & a.bit ? 255 : 0;
    const auto axis = [](int v) { return static_cast<int16_t>(v * 256 + (v > 0 ? v * 2 : 0)); };
    state.leftX = axis(pad.lx - 128);
    state.leftY = axis(128 - pad.ly > 127 ? 127 : 128 - pad.ly);
    state.rightX = axis(pad.rx - 128);
    state.rightY = axis(128 - pad.ry > 127 ? 127 : 128 - pad.ry);
    return state;
}

}  // namespace fswth::gamepad
