#pragma once
#include "game/level_data.h"
#include <span>
#include <string_view>

namespace fsw {
// The generator links the same importer without the embedded reference.
std::span<const char> CollisionPatch(std::string_view level);
std::vector<char> PackCollision(const game::LevelData& data);
bool ApplyCollision(std::span<const char> patch, game::LevelData& data);
}
