#pragma once
// With several players at this machine: who plays with what. Each player has a port of their own, in their order; a
// controller stays with its player and never changes hands because somebody presses a button. One player may have the
// keyboard and the mouse. With one player nothing here is set, and the last device used is theirs.
#include <array>
#include <cstdint>
#include <vector>

namespace fsw::input {
struct KbmState;
struct PadState;
}

namespace fswth::player_devices {

struct Device {
    bool keyboard = false;
    int32_t controller = -1;  // the platform's id; -1: none now
    bool operator==(const Device &) const = default;
};

// In the players' order; empty: one player
void Set(const std::vector<Device> &devices);
const std::vector<Device> &Get();

// Whose the keyboard and the mouse are: 0 with one player, -1 if everybody has a controller
int GetKeyboardPlayer();
// The player's controller is unplugged. The next one that is plugged in, or a free one, becomes theirs.
bool IsLost(int player);

// The devices nobody plays with yet that ask to join: a controller's A or START, the keyboard's Return or Space. True
// once for each press.
bool HasJoined(Device &device, const fsw::input::KbmState &keys);

// The controller the only player has now; -1: none
int32_t GetFirst();

// The players' controllers in this step; `keyboard`: the keyboard counts, its player has a controller without one
std::array<fsw::input::PadState, 4> Read(bool keyboard);
// How far a player's sticks have to go before they count, per cent
int GetDeadZone(int player);
// What the game wants its controllers to do, onto the players' own
void Rumble();

}  // namespace fswth::player_devices
