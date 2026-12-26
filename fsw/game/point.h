#pragma once
// The place that a hand (or a controller) in a headset points at, as the player's own cursors take it: the movement cursor
// goes there by the mouse pointer's way (CMovementCursor::UpdatePlace), the fire sector looks there, the throw lands there.
// The orders that follow are the ordinary ones, with the cursors' own values.
#include <cstdint>
#include <optional>

#include "scene/scene_math.h"

namespace fsw::game::point {
void reset();
void sample(uint64_t word);  // an input poll (platform/point_input.h)
uint64_t take();             // the newest one, for a tick
void submit(uint64_t word);  // this tick's
// This tick's place; none while the lesson holds the left stick, whose part it plays
std::optional<scene::Vec3> place();
}  // namespace fsw::game::point
