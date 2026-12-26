#pragma once

#include "game/ai.h"
#include <string>
#include <string_view>
#include <vector>

namespace fsw::coop {
enum class SoldierOrder { Recon = 21, Turn = 23, Point = 24, Special = 28, GPSBegin = 29, GPSEnd = 30 };
std::string Encode(SoldierOrder type, uint32_t actor, scene::Vec3 vector = {});
std::string Encode(SoldierOrder type, uint32_t actor, const game::CTargetBoxInfo& box);
std::string Encode(const game::CAISoldier& actor, const game::CGrenadeCursor& cursor, int item);
enum class TeamOrder { Cover = 6, Cancel = 7 };
std::string Report(uint32_t teamCrc);
std::string UIDenyVO(uint32_t teamCrc, uint32_t event);
std::string Encode(TeamOrder type, int team);
std::string Encode(int team, scene::Vec3 heading);
std::string EncodeIndirect(int team, scene::Vec3 target);
std::string EncodeFallback(int team, scene::Vec3 direction);
std::string Encode(const game::MCommandOrder& order);
std::string Encode(const game::MFireOrder& order);
// The port's order 32 (not in PAL): a casualty ragdoll's published pose (game::UpdateCosmeticRagdolls), sent by
// the host and applied by both machines on its turn: the human's index in the mission's humans, the activation,
// carry (1) or rest (0), and each body's world as 12 floats (rows 0..3, three columns). Empty when it does not fit.
std::string EncodeRagdollPose(uint32_t human, uint32_t activation, bool carry, const std::vector<scene::Mat4>& pose);
std::string EncodeRifle(uint32_t actor, uint32_t word);
bool Dispatch(std::string_view bytes);
}

namespace fsw::game {
void ApplySoldierOrder(CAISoldier& actor, coop::SoldierOrder type, scene::Vec3 direction, const CTargetBoxInfo& box);
}
