#pragma once
// What the game's program expects of a pak, made of what another machine's has (WldPak::load calls it). So packages, the
// Vita's set and a game that runs from the makers' files get the same. kCanonicalVersion (content_number.h) rises with a
// change that the simulation can notice.
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace fswth::import {
class WldPak;
struct ObjectTree;
struct Vec3;
void MakeCanonical(WldPak& pak);
// What a level's makers got wrong and mended in a later release, or got wrong everywhere, by rules (level_rules.cpp)
void MendLevel(WldPak& pak, std::string_view level);
// Solid things of which this copy has no picture get one of something alike (level_pictures.cpp); the simulation does not
// see it. UnseenThings: the names of those without one.
bool ShowEverything(WldPak& pak, std::string_view level, std::string* error = nullptr);
bool UnseenThings(const WldPak& pak, std::string_view level, std::vector<uint32_t>& out, std::string* error = nullptr);
// Which of these objects with one model stands in the light that is most like that of `place` (level_light.cpp); -1: of none
int LitAlike(const WldPak& pak, const ObjectTree& tree, Vec3 place, const std::vector<int>& objects);
}  // namespace fswth::import
