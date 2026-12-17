#pragma once
#include "game/level_data.h"
#include "game/pc_options.h"
#include <string_view>

namespace fsw {
namespace game { struct CinFile; class CCinematicManager; }
// Lobby preflight includes cast events, cue timing, the embedded FSM1 soldier motion
// table and the decoded FSC2 mesh and navigation
// payload (including prop footprints, environmental colliders and hinges).
// `gameplay`: the gameplay options to count (a room's host's, fsw::ui::AdvertisedGameplay); null: the ones in use
std::optional<uint64_t> MissionContentVersion(const char* name, const game::SessionGameplay* gameplay = nullptr);
void UnifyCinema(game::CinFile& file);
bool UnifyContent(std::string_view level, game::LevelData& data);
std::string GameplayRecords(const game::LevelData& data, const game::CCinematicManager* cinema = nullptr);
uint64_t ContentVersion(const game::LevelData& data, const game::CCinematicManager* cinema = nullptr,
                        const game::SessionGameplay* gameplay = nullptr);
}
