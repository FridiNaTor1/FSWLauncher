#include "fswth/cinematics/eventcinematics/CVehicleEnterExitCinematic.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierEnterExitVehicleAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/havok/CPhysicalVehicle.h"
#include "fswth/objects/havok/CPhysicalVehicleData.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CVehicleScript.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

#include <iterator>

namespace fswth {

namespace {

constexpr int kMaxPositions = 8;

// The seat or door (checksum of its node's name) decides which animations belong to it
struct EnterExitPositions {
    const char *pCinematic;
    bool bEnter;
    uint32_t positions[kMaxPositions];
};

constexpr EnterExitPositions kPositions[] = {
    {"EVENT_BMPEnter", true, {0x886e4da5, 0x8d9efed7, 0x9aaeaeb8, 0x9f5e1dca}},
    {"EVENT_BMPExit", false, {0xe05e1017, 0xe5aea365, 0xf29ef30a, 0xf76e4078}},
    {"EVENT_BusEnter", true, {0xa0a8d383, 0xb268309e}},
    {"EVENT_BusExit", false, {0x6057ce67, 0x72972d7a}},
    {"EVENT_CarEnter", true, {0x274fde07, 0xe2e49b5d}},
    {"EVENT_CarExit", false, {0x67dca615, 0x86d607e7}},
    {"EVENT_CivBusEnter", true, {0x818adfc0, 0x89662eb1, 0x934a3cdd}},
    {"EVENT_CivBusExit", false, {0x838de611, 0x8a1e0c87, 0x98deef9a}},
    {"EVENT_CivCarEnter", true, {0x9ffe14e7, 0xae2cc6e9}},
    {"EVENT_CivCarExit", false, {0x4d2026d3, 0x4f0158f4}},
    {"EVENT_CivM923BackEnter", true, {0x48f6e9b0, 0x5a360aad, 0x6d772f8a, 0xbaf643d6}},
    {"EVENT_CivM923BackExit", false, {0x79abae15, 0x8bab0473, 0x996be76e, 0xae2ac249}},
    {"EVENT_HumveeEnter", true, {0x4ea3c1f7, 0x5153d591, 0x773f7c04, 0x7bfbc57f, 0xb4b44b94, 0xc50d817c,
            0xd36ed1fa, 0xdef25183}},
    {"EVENT_HumveeExit", false, {0x323efe18, 0x36a8c1b6, 0x393f2cd2, 0x88b9200b, 0xd3f50c7f, 0xd660f410,
            0xe41915eb, 0xf670a239}},
    {"EVENT_M923BackEnter", true, {0x423b756e, 0x95ba1932, 0xa2fb3c15, 0xb03bdf08}},
    {"EVENT_M923BackExit", false, {0x1b2d06a4, 0xccac6af8, 0xe92dacc2, 0xfbed4fdf}},
    {"EVENT_M923Enter", true, {0x2cc07f72, 0xb25d58e5}},
    {"EVENT_M923Exit", false, {0x1f708921, 0x68905178, 0x9bc485b5}},
    {"EVENT_SUVEnter", true, {0xa08b798e, 0xa90942e0, 0xadc85f57}},
    {"EVENT_SUVEnterAlone", true, {0x8d914a4c}},
    {"EVENT_TechnicalEnter", true, {0x42ad9993, 0x688ac35e, 0x7b1c099f, 0xb1dcade1, 0xb9f505b3}},
    {"EVENT_TechnicalExit", false, {0x253aebf5, 0x617a3283, 0x8360f0ea, 0xce41b3c8, 0xf224bb7a}},
};

constexpr uint32_t kTypeHumvee = 0x30d14768;
constexpr uint32_t kTypeTruck = 0x80ad950e;

constexpr uint32_t kHumveeEnter[] = {0xd36ed1fa, 0x5153d591, 0x4ea3c1f7, 0x773f7c04};
constexpr uint32_t kHumveeExit[] = {0xd660f410, 0xd3f50c7f, 0x88b9200b, 0xe41915eb};
constexpr uint32_t kTruckEnter[] = {0xa2fb3c15, 0xb03bdf08, 0x423b756e, 0x95ba1932};
constexpr uint32_t kTruckExit[] = {0xfbed4fdf, 0xe92dacc2, 0x1b2d06a4, 0xccac6af8};

}  // namespace

CVehicleEnterExitCinematic::CVehicleEnterExitCinematic() : _bEnter(false) {
    _Handle._ResourceIndex = -1;
    _Handle._ID = 0;
    _Name = CRC("EVENT_VehicleEnterExitCinematic");
    _LoadSaveType = ENTEREXIT_LOADSAVE;
}

CVehicleEnterExitCinematic::~CVehicleEnterExitCinematic() {}

void CVehicleEnterExitCinematic::Update(float) {
    const CAIAction *action = CAIResourceManager::Get().GetActionPtrFromHandle(_Handle);
    if (!action || action->_bFinished)
        _bIsDone = true;
}

ZeroList<CCinematic *> *CVehicleEnterExitCinematic::CreateAndPlay(CRC cTeamOrGroup, CRC cVehicle, bool bEnter,
        TMovePosture tMove, CRC cFinishTrigger, bool bGunner, bool bEnterInstant) {
    auto *cinematics = new ZeroList<CCinematic *>;
    ZeroList<CCore *> cores;
    if (CAITeam *team = CAIManager::Get().GetTeamByCRC(cTeamOrGroup, false)) {
        team->GetSoldiersDeep(cores, false);
        cTeamOrGroup = CRC("FIRETEAM");
    } else {
        CGroupDefinition *group = CGroupManager::Get().GetGroupDefinition(cTeamOrGroup);
        if (!group)
            return cinematics;
        for (auto *node = group->_coreList.GetFirst(); node; node = node->next)
            cores.Append(node->info);
    }

    CVehicle *vehicle = CVehicleScript::FindVehicleScriptByCRC(cVehicle)->GetVehicle().GetVehicle();
    const bool bGunnerIn = vehicle->_pMountedWeapon && vehicle->_pMountedWeapon->_pUser;
    const bool bUseGun = bGunner && (bEnter ? vehicle->GetMountedWeapon() && !bGunnerIn : bGunnerIn);
    CRC nodes[4];
    GetNodes(vehicle->_pPhysicalVehicle->_pData->_crcType, bEnter, nodes, bUseGun);

    int position = 0;
    for (auto *node = cores.GetFirst(); node; node = node->next, position++) {
        // The original reads past the list with more than four people
        if (position >= static_cast<int>(std::size(nodes)))
            break;
        if (CAISoldier *soldier = node->info->GetAISoldier()) {
            cinematics->Append(CreateAndPlay(soldier, cVehicle, nodes[position], tMove, cFinishTrigger, cTeamOrGroup,
                    bEnterInstant));
        }
    }
    return cinematics;
}

CVehicleEnterExitCinematic *CVehicleEnterExitCinematic::CreateAndPlay(CAISoldier *pSoldier, CRC cVehicle,
        CRC cPosition, TMovePosture tMove, CRC cFinishTrigger, CRC cGroup, bool bEnterInstant) {
    auto *cinematic = new CVehicleEnterExitCinematic;
    cinematic->Setup(cPosition);
    CCinematicManager &manager = CCinematicManager::Get();
    if (manager.LoadCinematicData(cinematic, false)) {
        manager._LoadingCinematics.Append(cinematic);
        cinematic->_bIsDone = false;
    }
    CAISoldierEnterExitVehicleActionSetup setup(pSoldier, cVehicle, cPosition, cinematic->_pCinData, tMove,
            cinematic->_bEnter, cFinishTrigger, cGroup, bEnterInstant);
    pSoldier->KillActions(false, nullptr, false, false, AER_ABORTED);
    cinematic->_Handle = CAIResourceManager::Get().AllocAction(
            static_cast<CAISoldierEnterExitVehicleAction *>(nullptr), &setup);
    pSoldier->QueueAction(cinematic->_Handle, AQT_DEFAULT, nullptr, false);
    return cinematic;
}

void CVehicleEnterExitCinematic::GetNodes(CRC cType, bool bEnter, CRC *cOutLocs, bool bGunner) {
    const uint32_t *nodes;
    if (cType == CRC(kTypeHumvee))
        nodes = bEnter ? kHumveeEnter : kHumveeExit;
    else if (cType == CRC(kTypeTruck))
        nodes = bEnter ? kTruckEnter : kTruckExit;
    else
        return;
    for (int i = 0; i < 4; i++)
        cOutLocs[i] = CRC(nodes[i]);
    if (bGunner && cType == CRC(kTypeHumvee))
        cOutLocs[0] = CRC(bEnter ? "LB_ENTER_GUN" : "LB_EXIT_GUN");
}

void CVehicleEnterExitCinematic::Setup(CRC positionCRC) {
    for (const EnterExitPositions &entry : kPositions) {
        for (const uint32_t position : entry.positions) {
            if (position && positionCRC == CRC(position)) {
                _Name = CRC(entry.pCinematic);
                _bEnter = entry.bEnter;
                return;
            }
        }
    }
}

void CVehicleEnterExitCinematic::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CCinematic::LoadSave(pStream, pass);
    if (pass == LSP_TYPE_SAVE) {
        pStream->WriteBit(_bEnter);
        pStream->WriteBits(static_cast<uint32_t>(_Handle._ResourceIndex), 32);
        pStream->WriteBits(static_cast<uint32_t>(_Handle._ID), 32);
    } else if (pass == LSP_TYPE_LOAD) {
        _bEnter = pStream->ReadBit();
        _Handle._ResourceIndex = static_cast<int>(pStream->ReadBits(32));
        _Handle._ID = static_cast<int>(pStream->ReadBits(32));
    }
}

bool CVehicleEnterExitCinematic::UsesCamera() {
    return false;
}

}  // namespace fswth
