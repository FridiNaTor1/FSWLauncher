#pragma once
// The interactive music each PS2 level's world file starts: the IMUS record of the level's world (LevelData::musicCue,
// fsw/main/wld.cpp; CInteractiveMusic::Init from the level's entries), a Music bank cue. Read with the port's world
// reader from the PS2 Europe disc (`sound_tests --data` checks the table against the install it is given). Epilogue 3
// plays Chapter 3 part 1's music.
//
// The launcher's PS2 level import (launcher/core/epilogue3.h) uses it to leave out of BOLT/FSWAUDIO.BLT the music
// streams that only the world music of levels it does not import plays (notes/ASSETS.md section 6).
#include <cstdint>

namespace fsw::sound {

struct Ps2WorldMusic {
    const char* level;  // the runtime's level name ("Epilogue3")
    uint32_t cue;       // CalcLowerCRC of the Music bank cue ("Music::mu_final_3_1")
};
inline constexpr Ps2WorldMusic kPs2WorldMusic[] = {
    {"Training1", 0xb56164e7u},   // Music::training_music
    {"Chapter1_1", 0xd5a3ea77u},  // Music::mu_final_1_1
    {"Chapter1_2", 0xd8e0ccaeu},  // Music::mu_final_1_2
    {"Chapter2_1", 0xd7ca1ffeu},  // Music::mu_final_2_1
    {"Chapter2_2", 0xda893927u},  // Music::mu_final_2_2
    {"Chapter3_1", 0xd612b379u},  // Music::mu_final_3_1
    {"Chapter3_2", 0xdb5195a0u},  // Music::mu_final_3_2
    {"Chapter4_1", 0xd319f4ecu},  // Music::mu_final_4_1
    {"Chapter4_2", 0xde5ad235u},  // Music::mu_final_4_2
    {"Chapter5_1", 0xd2c1586bu},  // Music::mu_final_5_1
    {"Chapter6_1", 0xd0a8ade2u},  // Music::mu_final_6_1
    {"Chapter6_2", 0xddeb8b3bu},  // Music::mu_final_6_2
    {"Epilogue1", 0xfaa1efbau},   // Music::mu_final_DL1
    {"Epilogue2", 0xf7e2c963u},   // Music::mu_final_DL2
    {"Epilogue3", 0xd612b379u},   // Music::mu_final_3_1
};

}  // namespace fsw::sound
