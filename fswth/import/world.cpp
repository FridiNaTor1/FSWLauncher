#include "import/world.h"

#include <algorithm>
#include <cstddef>
#include <cstring>

#ifdef __GNUC__  // WLDVehicle has members of its own behind its base's; offsetof knows their places all the same
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
#endif

namespace fswth::import {
using namespace fsw::import::xbox;
namespace {
constexpr WorldChunkInfo kChunks[] = {
    {WorldTag("WRLD"), 96, "WLDWorld: CBuilding::InitInstance, level.sky, wind", true},
    {WorldTag("PROP"), 112, "WLDProp: CProp", true},
    {WorldTag("APRP"), 96, "WLDAnimProp: CAnimProp::CreateAnimProp", true},
    {WorldTag("SWPN"), 128, "WLDStationaryWeapon: CProp, CUseEmplacedWeapon", true},
    {WorldTag("VHCL"), 448, "WLDVehicle: CSpawnManager::AddVehicleCore", true},
    {WorldTag("SLDR"), 160, "WLDSoldier, text: CSpawnManager::AddSoldierCore", true},
    {WorldTag("CIVL"), 112, "WLDCivilian, text: CSpawnManager::AddCivilianCore", true},
    {WorldTag("FLAG"), 80, "WLDCloth: CFlagManager::CreateFlag", true},
    {WorldTag("LGHT"), 32, "WLDLight: CSceneManager::CreateStaticLight / CreateAnimLight", true},
    {WorldTag("SOCC"), 80, "WLDGeoOccluder: CSceneManager's soft occluders", true},
    {WorldTag("SPWN"), 80, "WLDLocator: CScriptManager::AddLocator", true},
    {WorldTag("EMT2"), 384, "WLDEmitter: CEmitter::ParseAndCreate", true},
    {WorldTag("PRTC"), 96, "WLDParticleEffect: CParticleManager::ParseAndCreate", true},
    {WorldTag("SND2"), 28, "WLD2DSound: CAmbientSound::ParseAndCreate", true},
    {WorldTag("SND3"), 96, "WLD3DSound: CPositionedAmbientSound::ParseAndCreate", true},
    {WorldTag("IMU2"), 1, "CInteractiveMusic::Init", true},
    {WorldTag("BTRG"), 96, "WLDBoxTrigger: CBoxTriggerParser, CHUDGPSManager::SetupMapArea", true},
    {WorldTag("TRIG"), 56, "WLDTrigger, text: the trigger parsers", true},
    {WorldTag("BEHV"), 4, "CBehaviorFactory::CreateScript", true},
    {WorldTag("MPAT"), 12, "WLDMultiPath, points, links: CMultiPath::ParseAndCreate", true},
    {WorldTag("GRPD"), 12, "WLDGroup, member names: CGroupManager::CreateGroupDefinition", true},
    {WorldTag("STDA"), 1, "CStrategicData::GetNewEncounter", true},
    {WorldTag("FACT"), 60, "WLDFaction, slot names: CFactionManager::AddFaction", true},
    {WorldTag("SLOT"), 32, "WLDSlot, unit names: CFactionManager::AddSlot", true},
    {WorldTag("WEPN"), 120, "WLDWeapon: CWeapon::UpdateWeaponParams", true},
    {WorldTag("OCCC"), 4, "CSceneManager::_OccColor", true},
    {WorldTag("SPRP"), 40, "static props: compiled into STATIC_PROP_DESCRIPTOR", false},
    {WorldTag("DCEL"), 8, "dynamic cells: compiled into DYNAMIC_CELL_DESCRIPTOR", false},
    {WorldTag("BLCK"), 12, "blocks of the level mesh (name, LOD distance, flags): compiled into its objects", false},
    {WorldTag("FILL"), 16, "the filler light: compiled into the pak's header", false},
    {WorldTag("WIND"), 4, "exporter", false},
};
bool Fail(std::string* error, std::string what) {
    if (error) *error = std::move(what);
    return false;
}
}  // namespace

const WorldChunkInfo* FindWorldChunk(uint32_t tag) {
    for (const auto& c : kChunks)
        if (c.tag == tag) return &c;
    return nullptr;
}

std::vector<uint8_t> CleanChunk(const WorldChunk& chunk) {
    std::vector<uint8_t> data(chunk.data.begin(), chunk.data.end());
    // From `after` to `end`: the padding behind the members of a record
    const auto pad = [&](size_t after, size_t end) {
        for (size_t i = after; i < std::min(end, data.size()); ++i) data[i] = 0;
    };
    constexpr size_t kProp = offsetof(WLDProp, gfxFlags) + 1;
    switch (chunk.tag) {
    case WorldTag("WRLD"): pad(offsetof(WLDWorld, padding), offsetof(WLDWorld, worldCamera)); break;
    case WorldTag("PROP"): pad(kProp, sizeof(WLDProp)); break;
    case WorldTag("APRP"): pad(offsetof(WLDAnimProp, gfxFlags) + 1, sizeof(WLDAnimProp)); break;
    case WorldTag("SWPN"):
        pad(kProp, sizeof(WLDProp)), pad(sizeof(WLDProp) + 4, sizeof(WLDStationaryWeapon));
        break;
    case WorldTag("VHCL"):
        pad(kProp, sizeof(WLDProp));
        pad(offsetof(WLDVehicle, controllable) + 1, offsetof(WLDVehicle, physicalVehicle));
        pad(offsetof(WLDVehicle, physicalVehicle) + offsetof(WLDPhysicalVehicle, _bIsTank) + 1,
            offsetof(WLDVehicle, physicalVehicle) + offsetof(WLDPhysicalVehicle, _crcSoundCueAccel));
        break;
    case WorldTag("SLDR"): pad(offsetof(WLDSoldier, noshadow) + 1, sizeof(WLDSoldier)); break;
    case WorldTag("CIVL"): pad(offsetof(WLDCivilian, noshadow) + 1, sizeof(WLDCivilian)); break;
    case WorldTag("SPWN"): pad(offsetof(WLDLocator, type) + 4, sizeof(WLDLocator)); break;
    case WorldTag("SND3"): pad(offsetof(WLD3DSound, complex) + 1, sizeof(WLD3DSound)); break;
    case WorldTag("PRTC"): pad(offsetof(WLDParticleEffect, physical) + 1, sizeof(WLDParticleEffect)); break;
    case WorldTag("EMT2"): pad(offsetof(WLDEmitter, hidden) + 1, sizeof(WLDEmitter)); break;
    case WorldTag("BTRG"): pad(offsetof(WLDBoxTrigger, sticky) + 1, sizeof(WLDBoxTrigger)); break;
    case WorldTag("TRIG"): pad(offsetof(WLDTrigger, cheat) + 1, offsetof(WLDTrigger, CEMax)); break;
    case WorldTag("GRPD"): pad(offsetof(WLDGroup, fireteam) + 1, offsetof(WLDGroup, count)); break;
    case WorldTag("FACT"): pad(offsetof(WLDFaction, squad) + 1, sizeof(WLDFaction)); break;
    case WorldTag("SLOT"): pad(offsetof(WLDSlot, hidden) + 1, sizeof(WLDSlot)); break;
    case WorldTag("WEPN"):
        pad(offsetof(WLDWeapon, used) + 1, offsetof(WLDWeapon, ClipSize));
        pad(offsetof(WLDWeapon, HasInfiniteAmmo) + 1, offsetof(WLDWeapon, HorizLimit));
        pad(offsetof(WLDWeapon, DrawStreaks) + 1, offsetof(WLDWeapon, ShotSound));
        pad(offsetof(WLDWeapon, gfxFlags) + 1, offsetof(WLDWeapon, extra));
        break;
    default: break;
    }
    return data;
}

bool World::read(Bytes file, std::string* error) {
    names.clear();
    chunks.clear();
    if (file.size() < 12 || U32(file, 0) != kVersion) return Fail(error, "not a version 22 world file");
    const uint32_t count = U32(file, 4);
    size_t at = 8;
    for (uint32_t i = 0; i < count; ++i) {
        const auto* end = at < file.size() ? static_cast<const uint8_t*>(std::memchr(file.data() + at, 0, file.size() - at)) : nullptr;
        if (!end) return Fail(error, "the name list runs out of the world file");
        names.emplace_back(reinterpret_cast<const char*>(file.data() + at), size_t(end - (file.data() + at)));
        at += names.back().size() + 1;
    }
    if (!Fits(file, at, 4) || U32(file, at) != file.size() - at - 4) return Fail(error, "the world file has the wrong length");
    at += 4;
    while (at < file.size()) {
        const uint32_t tag = U32(file, at), size = U32(file, at + 4);
        const char text[] = {char(tag >> 24), char(tag >> 16), char(tag >> 8), char(tag), 0};
        if (!Fits(file, at, 8) || !Fits(file, at + 8, size)) return Fail(error, std::string("the chunk ") + text + " runs out of the world file");
        const auto* info = FindWorldChunk(tag);
        if (!info) return Fail(error, std::string("an unknown chunk ") + text);
        if (size < info->size) return Fail(error, std::string("the chunk ") + text + " is too short");
        chunks.push_back({tag, file.subspan(at + 8, size)});
        at += 8 + size_t(size);
    }
    return true;
}

std::vector<uint8_t> WriteWorld(const std::vector<std::string_view>& names, const std::vector<WorldPart>& chunks) {
    std::vector<uint8_t> out;
    const auto word = [&](size_t v) {
        for (int i = 0; i < 4; ++i) out.push_back(uint8_t(v >> 8 * i));
    };
    word(World::kVersion), word(names.size());
    for (const auto n : names) out.insert(out.end(), n.begin(), n.end()), out.push_back(0);
    size_t size = 0;
    for (const auto& c : chunks) size += 8 + c.data.size();
    word(size);
    for (const auto& c : chunks) word(c.tag), word(c.data.size()), out.insert(out.end(), c.data.begin(), c.data.end());
    return out;
}
}  // namespace fswth::import
