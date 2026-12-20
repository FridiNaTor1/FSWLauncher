#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "game/pc_options.h"

class CUIFunctionalButton;
class CUIControl;
struct XBSurfaceRef;

namespace ui {
std::unique_ptr<CUIControl> ServiceLogo();
void OpenWarriorSpy();
void OpenAdhoc();
void OpenLan();
// Only local mission identifiers can resolve to a path. Unknown IDs are unavailable.
bool OnlineMissionAvailable(uint32_t missionCRC);
std::vector<uint32_t> HostMissions();
uint32_t AdvertisedMission(std::string_view map);
int AdvertisedDifficulty(std::string_view map);
bool CanJoinMission(std::string_view map);
// The room's gameplay options (fsw::game::SessionGameplay): ",go=N" in the map field, the host's values. A room
// without the field (an older build) or with values this build does not know: nullopt.
std::optional<fsw::game::SessionGameplay> AdvertisedGameplay(std::string_view map);
// ",pv=P,go=N" for the host's room: the co-op protocol version (fsw::coop::protocolVersion) and the gameplay options
// in use
std::string GameplayField();
// The map without its ",pv=" and ",go=" fields (rooms that differ only by the host's options are the same room
// description)
std::string WithoutGameplay(std::string_view map);
// The room's co-op protocol version (",pv="); 0 for a room without one (a build before protocol 3).
uint32_t AdvertisedProtocol(std::string_view map);
// Why the join list cannot join a room (another game version, the mission is not installed), empty when it can.
// (The mission content check with the host's options follows in the join itself.)
std::u16string_view JoinRestriction(std::string_view map);
// The guest at the session's start: play with the room's gameplay options (restored by fsw::coop::Finish)
void TakeRoomGameplay(std::string_view map);
#ifndef __vita__
void OpenSplit(const CUIFunctionalButton& source);
uint32_t SelectSplitMission();
#endif
void OpenMultiplayer(const CUIFunctionalButton& source);
}
