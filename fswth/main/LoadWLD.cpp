// CGameWorld::LoadWLD, the records of a level's world file. A file of its own next to GameWorld.cpp.
#include "fswth/effects/CEmitter.h"
#include "fswth/effects/CLeaves.h"
#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/hud/gps/CHUDGPSManager.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/import/records.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/main/GameWorld.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/objects/buildings/Building.h"
#include "fswth/objects/flags/CFlagManager.h"
#include "fswth/objects/foliage/CAnimGrass.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CCivilian.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/runtime/local_players.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CStrategicData.h"
#include "fswth/script/CTriggerParser.h"
#include "fswth/script/gameplayobjects/CUseEmplacedWeapon.h"
#include "fswth/sky/SkyHorizon.h"
#include "fswth/sky/SkyInfo.h"
#include "fswth/sound/CAmbientSound.h"
#include "fswth/sound/CInteractiveMusic.h"
#include "fswth/sound/CPositionedAmbientSound.h"
#include "fswth/spawning/CSpawnManager.h"

#include <cstring>
#include <vector>

namespace fswth {

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"  // plain records with constructors
#endif
static_assert(offsetof(WLDStationaryWeapon, weapon) == offsetof(import::WLDStationaryWeapon, weapon));
static_assert(offsetof(WLDVehicle, factory) == offsetof(import::WLDVehicle, factory));
static_assert(offsetof(WLDVehicle, physicalVehicle) == offsetof(import::WLDVehicle, physicalVehicle));
static_assert(sizeof(WLDPhysicalVehicle) == sizeof(import::WLDPhysicalVehicle));
static_assert(offsetof(WLDSoldier, noshadow) == offsetof(import::WLDSoldier, noshadow));
static_assert(offsetof(WLDCivilian, noshadow) == offsetof(import::WLDCivilian, noshadow));
static_assert(sizeof(WLDSoldier) == sizeof(import::WLDSoldier));    // names follow
static_assert(sizeof(WLDCivilian) == sizeof(import::WLDCivilian));  // names follow
static_assert(sizeof(WLDTrigger) == sizeof(import::WLDTrigger));    // names follow
static_assert(sizeof(WLDMultiPath) == sizeof(import::WLDMultiPath));  // matrices follow
static_assert(offsetof(WLDProp, gfxFlags) == offsetof(import::WLDProp, gfxFlags));
static_assert(offsetof(WLDAnimProp, gfxFlags) == offsetof(import::WLDAnimProp, gfxFlags));
static_assert(offsetof(WLDEmitter, hidden) == offsetof(import::WLDEmitter, hidden));
static_assert(offsetof(WLDParticleEffect, physical) == offsetof(import::WLDParticleEffect, physical));
static_assert(offsetof(WLDWorld, worldCamera) == offsetof(import::WLDWorld, worldCamera));
static_assert(offsetof(WLDWeapon, extra) == offsetof(import::WLDWeapon, extra));
static_assert(offsetof(WLDTrigger, CEMin) == offsetof(import::WLDTrigger, CEMin));
static_assert(offsetof(WLDBoxTrigger, sticky) == offsetof(import::WLDBoxTrigger, sticky));
static_assert(sizeof(WLDCloth) == sizeof(import::WLDCloth));
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace {

constexpr uint32_t Tag(const char (&name)[5]) {
    return static_cast<uint32_t>(name[0]) << 24 | static_cast<uint32_t>(name[1]) << 16 |
            static_cast<uint32_t>(name[2]) << 8 | static_cast<uint32_t>(name[3]);
}

// One record, in memory of its own that is aligned for every type and zero behind the end
class CRecord {
public:
    CRecord(const char *pData, int lSize) : _kData(static_cast<size_t>(lSize) / sizeof(Block) + 32) {
        std::memcpy(_kData.data(), pData, static_cast<size_t>(lSize));
    }
    template <typename T>
    T *As() {
        return reinterpret_cast<T *>(_kData.data());
    }
    // The names behind the fixed part
    CRC *List(int nWord) { return As<CRC>() + nWord; }

private:
    struct alignas(16) Block {
        char bytes[16];
    };
    std::vector<Block> _kData;
};

template <typename T>
T MakeRecord(const char *pData) {
    T record;
    std::memcpy(&record, pData, sizeof(T));
    return record;
}

CRC Name(uint32_t crc) {
    return CRC(static_cast<int>(crc));
}

CTriggerParser *MakeTriggerParser(const CRC type) {
    struct Kind {
        CRC name;
        CTriggerParser *(*make)();
    };
    static const Kind kinds[] = {
            {CRC("Down"), [] { return static_cast<CTriggerParser *>(new CDownTriggerParser); }},
            {CRC("Proximity"), [] { return static_cast<CTriggerParser *>(new CProxTriggerParser); }},
            {CRC("Timer"), [] { return static_cast<CTriggerParser *>(new CTimerTriggerParser); }},
            {CRC("See"), [] { return static_cast<CTriggerParser *>(new CSeeTriggerParser); }},
            {CRC("Cover"), [] { return static_cast<CTriggerParser *>(new CCoverTriggerParser); }},
            {CRC("Threat"), [] { return static_cast<CTriggerParser *>(new CThreatTriggerParser); }},
            {CRC("Detected"), [] { return static_cast<CTriggerParser *>(new CDetectedTriggerParser); }},
            {CRC("Manual"), [] { return static_cast<CTriggerParser *>(new CManualTriggerParser); }},
            {CRC("Explosion"), [] { return static_cast<CTriggerParser *>(new CExplosionTriggerParser); }},
            {CRC("CELevel"), [] { return static_cast<CTriggerParser *>(new CCELevelTriggerParser); }},
            {CRC("Expression"), [] { return static_cast<CTriggerParser *>(new CExpressionTriggerParser); }},
            {CRC("SpawnDestroyed"), [] { return static_cast<CTriggerParser *>(new CSpawnNodeDestroyedTriggerParser); }},
            {CRC("SpawningDone"), [] { return static_cast<CTriggerParser *>(new CSpawningDoneTriggerParser); }},
            {CRC("InRole"), [] { return static_cast<CTriggerParser *>(new CInRoleTriggerParser); }},
            {CRC("BulletSound"), [] { return static_cast<CTriggerParser *>(new CBulletSoundTriggerParser); }},
            {CRC("ExplosionFrom"), [] { return static_cast<CTriggerParser *>(new CExplosionTargetTriggerParser); }},
            {CRC("Engaged"), [] { return static_cast<CTriggerParser *>(new CEngagedTriggerParser); }},
            {CRC("Pinned"), [] { return static_cast<CTriggerParser *>(new CPinnedTriggerParser); }},
            {CRC("Grenade"), [] { return static_cast<CTriggerParser *>(new CGrenadeTriggerParser); }},
    };
    for (const Kind &kind : kinds)
        if (kind.name == type)
            return kind.make();
    return nullptr;
}

void LoadStrategicData(CRecord &record) {
    const char *at = record.As<char>();
    const auto count = [&at] {
        const int n = static_cast<signed char>(*at);
        at += 4;
        return n;
    };
    const auto name = [&at] {
        uint32_t crc;
        std::memcpy(&crc, at, 4);
        at += 4;
        return Name(crc);
    };
    for (int encounters = count(); encounters > 0; encounters--) {
        CStrategicEncounter *encounter = CGroupManager::Get()._strategicData.GetNewEncounter();
        const CRC path = name();
        if (encounter)
            encounter->_cPathName = path;
        const int nodes = count();
        for (int i = 0; i < nodes; i++) {
            CStrategicNode *node = encounter ? encounter->AddNewNode(i) : nullptr;
            for (int cells = count(); cells > 0; cells--) {
                const CRC cell = name();
                if (node)
                    node->_cellList.Append(cell);
            }
        }
    }
}

void LoadOccluder(import::WLDGeoOccluder desc, const ZeroMatrix &kMatrix) {
    if (Name(desc.type) == CRC("quad"))
        desc.scaleX = 1.0f;
    toccluder occluder;
    static_cast<ZeroMatrix &>(occluder.Sphere) = kMatrix;
    // Stands on the ground, as high as twice the middle
    const float half = kMatrix.posit___.y * 0.5f;
    occluder.Sphere.posit___.y = half;
    occluder.Sphere.size = ZeroVector4(desc.scaleX, half, desc.scaleZ,
            Zero_sqrt(desc.scaleZ * desc.scaleZ + half * half + desc.scaleX * desc.scaleX));
    occluder.Sphere.offset = ZeroVector3(0.0f, 0.0f, 0.0f);
    occluder.fArea = 0.0f;
    occluder.bInFrustum = false;
    CSceneManager::Get()._kSoftOccArray.Add(occluder);
}

void LoadWorld(const WLDWorld *pDesc) {
    CGameWorld::_pBuilding = new CBuilding;
    CGameWorld::_pBuilding->InitInstance(pDesc);
    CGameWorld::_crcLevelMesh = pDesc->mesh;
    CFactionManager::Get()._crcSinglePlayerFaction = pDesc->singlePlayerFaction;
    Load_Sky("level.sky");
    Build_Sky();
    CParticleManager::Get().CreateAmbientWind(skyInfo.windDirection, skyInfo.windDirectionChangeSpeed,
            skyInfo.windMinSpeed, skyInfo.windMaxSpeed, skyInfo.windGustFrequency, 15.0f);
}

void LoadStationaryWeapon(const WLDStationaryWeapon *pDesc) {
    CProp *prop = new CProp;
    prop->InitInstance(pDesc);
    CMultiplayerGameManager *manager = CScriptManager::Get()._pMPGameManager;
    CUseEmplacedWeapon *use = manager ? manager->CreateUseEmplacedWeapon() : nullptr;
    if (use && prop->GetMountedWeapon())
        use->SetEmplacedWeapon(prop);
    prop->Release();
}

}  // namespace

void CGameWorld::LoadWLD(char *pBuffer, int lSize) {
    // A version and the names of the meshes, which nothing reads any more
    const char *at = pBuffer + 4;
    const char *const end = pBuffer + lSize;
    int32_t names;
    std::memcpy(&names, at, 4);
    at += 4;
    for (; names > 0; names--)
        at += std::strlen(at) + 1;
    at += 4;

    ZeroCamera &camera = *ZeroVideo::GetVideo()->_pCamera;
    ZeroViewport &view = camera.viewport;
    view.fov = 0.027337238f;
    view.farPlane = 500.0f;
    view.nearPlane = 1.0f;
    view.zoomFactor = 1.0f;
    camera.SetViewport(static_cast<int>(view.origx - view.width2), static_cast<int>(view.origy - view.height2),
            static_cast<int>(view.width2 + view.origx), static_cast<int>(view.height2 + view.origy));
    camera.UpdatePosition(0.0f);

    const float total = static_cast<float>(end - at);
    while (at < end) {
        UpdateLoadingBar(-1.0f, 1.0f - static_cast<float>(end - at) / total);
        uint32_t tag;
        int32_t size;
        std::memcpy(&tag, at, 4);
        std::memcpy(&size, at + 4, 4);
        at += 8;
        CRecord record(at, size);
        switch (tag) {
        case Tag("PRTC"):
            CParticleManager::Get().ParseAndCreate(record.As<WLDParticleEffect>());
            break;
        case Tag("FLAG"):
            CFlagManager::Get().CreateFlag(record.As<WLDCloth>());
            break;
        case Tag("CIVL"):
            CSpawnManager::Get().AddCivilianCore(record.As<WLDCivilian>());
            break;
        case Tag("APRP"):
            if (CAnimProp *prop = CAnimProp::CreateAnimProp(record.As<WLDAnimProp>()))
                prop->Release();
            break;
        case Tag("BEHV"):
            CBehaviorFactory::CreateScript(pBuffer + (at - pBuffer), size);
            break;
        case Tag("BTRG"): {
            WLDBoxTrigger *desc = record.As<WLDBoxTrigger>();
            if (desc->targetType == CRC("gps"))
                local_players::ForEach([&] { CHUDGPSManager::Get().SetupMapArea(desc); });
            (new CBoxTriggerParser)->Parse(desc);
            break;
        }
        case Tag("EMT2"):
            CEmitter::ParseAndCreate(record.As<WLDEmitter>());
            break;
        case Tag("FACT"): {
            const auto desc = MakeRecord<import::WLDFaction>(record.As<char>());
            CFactionManager::Get().AddFaction(Name(desc.name), desc.count, record.List(15), desc.squad != 0, desc.color,
                    Name(desc.alpha), Name(desc.bravo), Name(desc.charlie), Name(desc.delta), Name(desc.nativeKey),
                    Name(desc.eliminatedTrigger), Name(desc.victoryTrigger), Name(desc.displayName));
            break;
        }
        case Tag("MPAT"):
            CMultiPath::ParseAndCreate(record.As<WLDMultiPath>());
            if (CPath *path = CScriptManager::Get().GetPath(record.As<WLDMultiPath>()->name))
                CSpawnManager::Get().AddSpawnNode(path);
            break;
        case Tag("GRPD"): {
            const auto desc = MakeRecord<import::WLDGroup>(record.As<char>());
            if (CGroupDefinition *group = CGroupManager::Get().CreateGroupDefinition(Name(desc.name))) {
                group->_bFireteam = desc.fireteam != 0;
                for (int i = 0; i < desc.count; i++)
                    group->_CRCList.Append(record.List(3)[i]);
            }
            break;
        }
        case Tag("IMU2"):
            CInteractiveMusic::Get().Init(record.As<char>());
            break;
        case Tag("LGHT"): {
            const auto desc = MakeRecord<import::WLDLight>(record.As<char>());
            const ZeroVector3 &position = *record.As<ZeroVector3>();
            const ZeroColorValue color(ZeroColor{desc.color});
            if (desc.type == 0)
                CSceneManager::Get().CreateStaticLight(color, position, desc.radius);
            else
                CSceneManager::Get().CreateAnimLight(Name(desc.prop), desc.type, color,
                        ZeroColorValue(ZeroColor{desc.altcolor}), position, desc.radius, -1.0f);
            break;
        }
        case Tag("OCCC"):
            CSceneManager::Get()._OccColor = *record.As<ZeroColor>();
            break;
        case Tag("PROP"): {
            CProp *prop = new CProp;
            prop->InitInstance(record.As<WLDProp>(), true);
            prop->Release();
            break;
        }
        case Tag("STDA"):
            LoadStrategicData(record);
            break;
        case Tag("SND3"):
            CPositionedAmbientSound::ParseAndCreate(record.As<WLD3DSound>());
            break;
        case Tag("SND2"):
            CAmbientSound::ParseAndCreate(record.As<WLD2DSound>());
            break;
        case Tag("SLDR"): {
            WLDSoldier *desc = record.As<WLDSoldier>();
            if (desc->secWeapon.NotEmpty()) {
                desc->priWeapon = desc->secWeapon;
                desc->priAmmo = desc->secAmmo;
                desc->secWeapon = CRC();
                desc->secAmmo = 0;
            }
            CSpawnManager::Get().AddSoldierCore(desc);
            break;
        }
        case Tag("SLOT"): {
            const auto desc = MakeRecord<import::WLDSlot>(record.As<char>());
            CFactionManager::Get().AddSlot(Name(desc.name), desc.count, record.List(8), desc.optional == 0,
                    Name(desc.noSpawnsTrigger), Name(desc.noTicketsTrigger), desc.tickets);
            break;
        }
        case Tag("SOCC"):
            LoadOccluder(MakeRecord<import::WLDGeoOccluder>(record.As<char>()), *record.As<ZeroMatrix>());
            break;
        case Tag("SPWN"): {
            const auto desc = MakeRecord<import::WLDLocator>(record.As<char>());
            CScriptManager::Get().AddLocator(*record.As<ZeroMatrix>(), Name(desc.name), Name(desc.type));
            break;
        }
        case Tag("VHCL"):
            CSpawnManager::Get().AddVehicleCore(record.As<WLDVehicle>());
            break;
        case Tag("SWPN"):
            LoadStationaryWeapon(record.As<WLDStationaryWeapon>());
            break;
        case Tag("TRIG"): {
            WLDTrigger *desc = record.As<WLDTrigger>();
            if (CTriggerParser *parser = MakeTriggerParser(desc->type))
                parser->Parse(desc);
            break;
        }
        case Tag("WEPN"):
            CWeapon::UpdateWeaponParams(record.As<WLDWeapon>());
            break;
        case Tag("WRLD"):
            LoadWorld(record.As<WLDWorld>());
            break;
        default:
            break;
        }
        at += size;
    }
}

}  // namespace fswth
