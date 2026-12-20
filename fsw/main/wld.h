#pragma once
// The PS2 level's world file (C:/FSW/FSW/Main/GameWorld.cpp, SLES_531.14): the memory file named after the level
// ("training1"), read by LoadWLD 0x16c510 -> LoadGame 0x15c3e0 -> GameSimWorld::LoadAll 0x1698b0.
//
// Layout: u32 version (5 in Train1), u32 name count, the names (NUL-terminated; LoadAll runs CalcStrCRC over each
// so InvertCRC knows them), u32 (skipped), then records {u32 tag, u32 size, size bytes} up to the end. LoadAll
// copies each record's bytes to a stack buffer and switches on the tag (FourCC, first character in the top byte):
//   WRLD  CBuilding::InitInstance (the level's world object + its scene objects), CScript::CreateScript(+8),
//         Load_Sky("level.sky"), Build_Sky
//   BLCK  CSceneManager::InitBlock(InvertCRC(+0), +4 float)
//   PROP  new CProp + CProp::InitInstance            SLDR  new CSoldier + CSoldier::InitInstance(rec, true, ..)
//   CIVL  new CCivilian + CCivilian::InitInstance    VHCL  CVehicle::CreateVehicle (factory by +0x60)
//   SWPN  CStationaryWeapon::InitInstance            APRP  CAnimProp::CreateAnimProp
//   BEHV  CBehaviorFactory::CreateScript             BTRG  "occ_" names: occluder boxes; else CBoxTriggerParser
//   TRIG  trigger parsers by +0 CRC ("StressLevel", "Down", "Proximity", "Timer", "See", "Cover", "Bullet",
//         "Detected", "Manual", "Explosion", "Engaged")
//   LGHT  CSceneManager::CreateStaticLight / CreateAnimLight    FLAG  CFlagManager::CreateFlag
//   IMUS  CInteractiveMusic::Init(+0)                MPAT  CMultiPath::ParseAndCreate
//   OCCC  CSceneManager+0xc6 = +0                    SND2 / SND3  CAmbientSound / CPositionedAmbientSound
//   EMT2  CEmitter::ParseAndCreate                   PRTC  CParticleManager::ParseAndCreate
//   SPWN  CScriptManager::AddSpawnLocator(matrix, +0x40)        WEPN  CPropManager::AddWeaponDescriptor
//   WIND  CParticleManager::CreateAmbientWind(+0 degrees as int * 2 pi / 360, 0.1)
//   (DCEL, SPRP: no case in LoadAll; the dynamic cells are read by CAIDynamicCellPrototype::Setup from the pak)
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "game/level_data.h"
#include "scene/scene_math.h"

namespace fsw {

constexpr uint32_t FourCC(const char (&s)[5]) { return game::LevelTag(s); }

struct WldRecord {
    uint32_t tag = 0;
    const uint8_t* data = nullptr;
    size_t size = 0;
    uint32_t U32(size_t off) const;  // 0 past the end
    int32_t S32(size_t off) const { return int32_t(U32(off)); }
    float F32(size_t off) const;
    uint8_t U8(size_t off) const { return off < size ? data[off] : 0; }
    uint16_t U16(size_t off) const { return uint16_t(U8(off) | U8(off + 1) << 8); }
    scene::Mat4 Matrix(size_t off) const;  // 16 floats
};

struct WldFile {
    uint32_t version = 0;
    std::vector<std::string> names;
    std::vector<WldRecord> records;
    std::string error;
};

// Parses a world file in place (`data` must outlive the result). False (and error) when a record runs past the end.
bool ParseWld(const uint8_t* data, size_t size, WldFile* out);

// The records' platform-neutral form (game/level_data.h), in file order; unknown tags become `Other` entries.
void DecodeLevel(const WldFile& f, game::LevelData* out);

// Record layouts (from the InitInstance functions; offsets into the record)
// WLDWorld (WRLD, 12): +4 world object CRC (LoadMesh), +8 script CRC
// WLDProp (PROP, 0x60): +0 matrix, +0x40 name CRC ("<name>_inst" becomes the object's name), +0x44 mesh CRC,
//   +0x48 dynamic cell prototype (-1 none), +0x4c health percent, +0x54 (CProp +0xb0), +0x58 degradable,
//   +0x59 own Havok group, +0x5a pinned, +0x5c bit 0 -> CGameObject +0xa0 bit 4
// WLDSoldier (SLDR, 0xa6..): +0 matrix, +0x40 name CRC, +0x44 body mesh CRC, +0x48 head (CAnimHead) CRC, +0x4c,
//   +0x50 flags (bits 0..2 team, 26..31 AI flags), +0x54 side (0 US), +0x58 role (4: radio on the back), +0x5c
//   script CRC, +0x60 primary weapon CRC, +0x64 ammo, +0x68 secondary weapon / grenade CRC, +0x6c grenades,
//   +0x70, +0x74.. +0x94 (CSoldier +0x660..), +0x98 active, +0xa0 the human's name (NUL-terminated: GameSimWorld::LoadAll
//   0x1698b0 hands it to CSoldier::InitInstance, CHuman +0xdc, e.g. "PvtShehadi"; HUDSoldierDisplayNameKey)
// WLDCivilian (CIVL): +0 matrix, +0x40 name CRC, +0x44 mesh CRC, +0x48 head CRC, +0x4c side, +0x50 script CRC,
//   +0x54 active
// WLDVehicle (VHCL): WLDProp fields through +0x5b, +0x60 factory type CRC, +0x64 physics type CRC
// WLDSpawn (SPWN, 0x50): +0 matrix, +0x40 name CRC
// WLDMultiPath (MPAT): +0 name CRC, +4 waypoint count, +8 link count, +0xc the waypoints' matrices (0x40 each; the
//   locator takes row 3 as its position and row 0 as its direction), then the links {u32 from, u32 to}
// WLDBlock (BLCK, 8): +0 name CRC, +4 float (CLODObject +0xb0)

}  // namespace fsw
