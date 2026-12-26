#pragma once
#include <cstdint>

#include "fswth/libraries/zero/ZeroCRC.h"

// Not in the original, where all had the same disc: whether two machines have the same mission.
namespace fswth::game_content {

// The number of what the simulation reads of a mission (import/content_number.h), 0: the mission isn't there or can't be
// read. The first time it reads the mission's files, which takes some tenths of a second.
uint32_t Of(CRC level);

}  // namespace fswth::game_content
