#pragma once
// The PS2 level loader's part of a mission (C:/FSW/FSW/Main/LoadPAK.cpp, GameWorld.cpp; SLES_531.14): everything that
// reads the pak's layout, then the game side (game::SetupMission) over the platform-neutral result.
//   LoadLevel 0x16bbe0           the level's name list (WldHeader+0x17c / +0x180: CalcStrCRC of each, so InvertCRC
//                                knows the object names)
//   InitLevel 0x16c150           the object templates (fsw::BuildScene, nothing added as a scene object), the name
//                                tree (FUN_0016bb48: WldHeader+0xec, count +0x164, {CRC, ZeroObject*}), the
//                                AnimationSets (FUN_0016b538)
//   LoadWLD 0x16c510             the world memory file named after the level (CSettings+0, "training1"):
//                                fsw::ParseWld + fsw::DecodeLevel
//   SetupLighting 0x16b780       WldHeader+0x19c ambient, +0x1ac sun colour, +0x1bc sun direction
//   GetTRI 0x16c8a0              WldHeader+0x190: the static collision triangles (CHavokManager::Setup)
//   Main / ZeroSurface           the lightmap (lightmap/<level>.LM, fsw::LoadSceneLightmap)
#include <string>

#include "game/mission.h"
#include "main/pakview.h"

namespace fsw {

// The level's static collision mesh (GetTRI 0x16c8a0: WldHeader+0x190, CHavokManager::Setup's hkMeshShape subpart).
// False when it does not fit the pak.
bool DecodeCollision(const PakView& pak, game::LevelCollision* out);
bool DecodeHavokDescriptors(const PakView& pak, game::ZeroWorld& world, game::LevelData* out);

// `withTextures` false: no render textures (tests / tools without a device). `lightmapPath` (with textures): the level
// lightmap (RunLevel's g_PS2lightmapName, LightmapNameForPak). False with out->error on a failure.
bool LoadMission(const PakView& pak, const char* levelName, bool withTextures, game::MissionLevel* out,
                 const char* lightmapPath = nullptr, game::StartMissionReplay startReplay = nullptr);

}  // namespace fsw
