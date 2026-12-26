#pragma once
// The four controllers as InputXB reads them. The frame loop fills them from the platform's pads and keyboard, or
// from a recorded input file, before each InputSysManager::Update.
#include <cstdint>

namespace fsw::input {
struct PadState;
}

namespace fswth::gamepad {

enum Button : uint16_t {
    UP = 0x0001, DOWN = 0x0002, LEFT = 0x0004, RIGHT = 0x0008, START = 0x0010, BACK = 0x0020, LEFT_THUMB = 0x0040,
    RIGHT_THUMB = 0x0080,
};
enum Analog { A, B, X, Y, BLACK, WHITE, LEFT_TRIGGER, RIGHT_TRIGGER, ANALOG_COUNT };

struct State {
    bool connected = false;
    uint16_t buttons = 0;
    uint8_t analog[ANALOG_COUNT] = {};
    int16_t leftX = 0, leftY = 0, rightX = 0, rightY = 0;  // right and up are positive
};

// The original takes the first half of a stick's way for nothing, at every place that reads one. This moves the stick so that
// the half is reached where the player's dead zone ends.
void SetDeadZone(fsw::input::PadState &pad, int percent);
State FromPad(const fsw::input::PadState &pad);

inline constexpr int PORTS = 4;
void Set(int port, const State &state);
const State &Get(int port);

struct Motors {
    uint16_t left = 0, right = 0;
};
void SetMotors(int port, Motors motors);
Motors GetMotors(int port);

}  // namespace fswth::gamepad
