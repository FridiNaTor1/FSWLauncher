#include "fswth/ai/CAIManager.h"

#include <algorithm>

#include "engine/once.h"
#include "fswth/ai/CAIFormation.h"
#include "fswth/ai/CAIFormationManager.h"
#include "fswth/ai/CAIRSPManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAIRoomManager.h"
#include "fswth/ai/CAIRulesHelper.h"
#include "fswth/ai/CAITeamAvoider.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAIBuddyTeamMoveAction.h"
#include "fswth/ai/actions/CAIBuddyTeamSwapAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierGrenadeAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierMapAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAISoldierSmartFireAction.h"
#include "fswth/ai/actions/CAISoldierTakeCoverAction.h"
#include "fswth/ai/actions/CAITeamAutoFireAction.h"
#include "fswth/ai/actions/CAITeamCASEVACAction.h"
#include "fswth/ai/actions/CAITeamCoverPortalAction.h"
#include "fswth/ai/actions/CAITeamCoverWindowAction.h"
#include "fswth/ai/actions/CAITeamFireAction.h"
#include "fswth/ai/actions/CAITeamHaltAction.h"
#include "fswth/ai/actions/CAITeamMoveFormationAction.h"
#include "fswth/ai/actions/CAITeamPickupAction.h"
#include "fswth/ai/actions/CAITeamPreBoundAction.h"
#include "fswth/ai/actions/CAITeamReloadAction.h"
#include "fswth/ai/actions/CAITeamTakeCoverAction.h"
#include "fswth/ai/actions/CAITeamTurnAction.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAISquad.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/cellmap/CAIDynamicCell.h"
#include "fswth/ai/path/CAIPathfinder.h"
#include "fswth/ai/threat/CAIThreat.h"
#include "fswth/ai/vo/CAIVOManager.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/cinematics/eventcinematics/CKillCam.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroID.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMessages.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/loadsave/LoadSaveList.h"
#include "fswth/main/Messages.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CRulesCache.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/CNetCommands.h"
#include "fswth/objects/havok/CRagdoll.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CCivilian.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/objects/special_assets/CAirstrikeChopper.h"
#include "fswth/runtime/trace.h"
#include "fswth/runtime/unported.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/CGroupBlackboard.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/behaviors/opfor_behaviors/CRecruitment.h"
#include "fswth/script/gameplayobjects/CBaseObject.h"
#include "fswth/script/gameplayobjects/CContainerObject.h"
#include "fswth/script/gameplayobjects/CSoldierStorage.h"
#include "fswth/spawning/CAITeamHandle.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/spawning/cores/CSoldierCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

static CAISoldier *SoldierOf(CCore *pCore) {
    return pCore->_pActor ? pCore->_pActor->GetSoldierPtr() : nullptr;
}

static CAIVehicle *VehicleOf(CCore *pCore) {
    return pCore->_pActor ? pCore->_pActor->GetVehiclePtr() : nullptr;
}

// The team or, with a buddy team named in the data, that one
static CAITeam *OrderedTeam(CAITeam *pTeam, const CAIManager::ActionData &kData) {
    CAITeam *const pRoot = pTeam->GetRoot();
    return kData.kBuddyTeam < 0 ? pRoot : pRoot->_pBuddyTeams[kData.kBuddyTeam];
}

// The buddy team (0 or 1) a soldier belongs to, or would after a split; -1 is none
static int BuddyTeamIndex(CAITeam *pTeam, CAISoldier *pSoldier) {
    if (pTeam->IsBuddyTeam())
        return pTeam->GetRoot()->_pBuddyTeams[0] != pTeam;
    const int size = pTeam->ComputeBuddyTeamSize(0);
    if (size >= 2)
        return pSoldier->_Role < CAISoldier::ROLE_AUTORIFLEMAN;
    if (size == 1)
        return pSoldier->_Role != CAISoldier::ROLE_TEAMLEADER;
    return -1;
}

template <class A, class S>
static CAIActionHandle Queue(CAIActor *pActor, S &setup, CAIActionHandle *pStorage) {
    CAIActionHandle actionH = CAIResourceManager::Get().AllocAction(static_cast<A *>(nullptr), &setup);
    if (pStorage)
        *pStorage = actionH;
    else
        pActor->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
    return actionH;
}

// Where a selected corner puts the point: half a man's spacing back from the corner and off the wall. The edge is the
// one round the corner where that one is the cover.
static ZeroVector3 SnapToCorner(CAICellEdge *pEdge, ZeroVector3 *pClosestV, bool bAlongWall, CAICellEdge *&pOutEdge) {
    CAICellEdge *const pShared = CAICellmap::Get().FindSharedClosedEdge(
            pEdge->GetParentCell(nullptr), pEdge, pClosestV == &pEdge->_v2, nullptr, nullptr);
    pOutEdge = pEdge->_typeBits & 0x2000 ? pShared : pEdge;
    const CAITuning &kTuning = CAITuning::Get();
    ZeroVector3 adjust(0.0f, 0.0f, 0.0f);
    if (bAlongWall) {
        const ZeroVector3 &kFar = *pClosestV == pOutEdge->_v1 ? pOutEdge->_v2 : pOutEdge->_v1;
        adjust = Normalize(*pClosestV - kFar) * kTuning.FORMATION_LINEFORMATIONSPACING * 0.5f;
    }
    return *pClosestV - adjust + pOutEdge->GetNormal() * kTuning.FORMATION_EDGESELECTIONSNAPDISTANCE;
}

static ZeroVector3 SnapToMiddle(CAICellEdge *pEdge) {
    return (pEdge->_v1 + pEdge->_v2) * 0.5f +
            pEdge->GetNormal() * CAITuning::Get().FORMATION_EDGESELECTIONSNAPDISTANCE;
}

// A point moved off one wall may have come too near to another one. False where the map has no edge any more.
static bool KeepOffOtherWall(ZeroVector3 &ioPoint, CAICellEdge *pEdge) {
    CAICellEdge *pOther = nullptr;
    if (!CAICellmap::Get().GetEdgeDataNearPoint(ioPoint, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &pOther,
                nullptr, nullptr, nullptr) || !pOther)
        return false;
    if (pOther != pEdge && pOther->_pCoverZone != pEdge->_pCoverZone)
        ioPoint = ioPoint + pOther->GetNormal() * CAITuning::Get().FORMATION_EDGESELECTIONSNAPDISTANCE;
    return true;
}

static void SendOrderVO(CAIManager &kManager, TVOMacroEventType eType, const ZeroVector3 &vPoint,
        CAITeamHandle kTeamHandle, CCore *pOther) {
    MVOMacroEvent vo;
    vo._Type = eType;
    vo._Point = vPoint;
    vo._TeamHandle = kTeamHandle;
    vo._pOther = pOther;
    SendMsg(vo, CAIVOManager::Get().GetID(), kManager.GetID());
}

// The three ways to a place differ in the formation only
static void QueueMoveTo(CAITeam *pTeam, CAIManager::ActionData *pData, CAIFormationManager::TFormationType eFormation,
        bool bPeek) {
    const bool bLive = pData->bLiveForm;
    CAITeamMoveFormationActionSetup setup(*pTeam, pData, eFormation, true, false, false, nullptr, true, false, false,
            bLive, nullptr, bPeek, pData->bUseFormationDir ? &pData->FormationDir : nullptr, bLive, true, false, 0.0f,
            true, false, IDLE_NONE, false, false);
    Queue<CAITeamMoveFormationAction>(pTeam, setup, pData->pStorage);
}

// The hot move: the team goes there firing
static void QueueHotMove(CAITeam *pTeam, CAIManager::ActionData *pData, const ZeroVector3 &vDirection) {
    MFireOrderSoldierInfo kInfo[5]{};
    kInfo[0]._Origin = pData->Target;
    kInfo[0]._Direction = vDirection;
    kInfo[0]._CosineOfArc = pTeam->GetLeader()->_CurFOVDot;
    CAITeamAutoFireActionSetup setup(pTeam, pData, MFireOrder::POINT_FIRE_MFTYP,
            MFireOrder::SECTORS_USAGE_DOWNRANGE_TWO, nullptr, kInfo, true, &pData->Target, pData->bHotMove, true);
    Queue<CAITeamAutoFireAction>(pTeam, setup, nullptr);
}

void CAIManager::SendVO(TVOMacroEventType eType, const ZeroVector3 &vPoint, CAITeamHandle kTeamHandle, CCore *pSoldier) {
    MVOMacroEvent vo;
    vo._Type = eType;
    vo._Point = vPoint;
    vo._TeamHandle = kTeamHandle;
    vo._pSoldier = pSoldier;
    SendMsg(vo, CAIVOManager::Get().GetID(), GetID());
}

bool g_bAIAllowScanning = true;
bool g_AIAllowSelfPreservation = true;
bool g_AIAllowThreatTracking = true;
bool g_AIAllowDeath = true;
bool g_bFormationAvoid = true;
bool g_bLiveFormations = true;
bool g_AIThreatSharing = true;
bool g_AIUSFriendlyFire = true;
bool g_AIAllowPorcupineRush = true;
bool g_bAIPanic = true;
bool g_bSyncDelay = true;
bool g_bAIFogOfWar = true;
float g_fAIFogOfWarDelay = 1.0f;
bool g_AIUseHandSignals = true;
bool g_bNoUSDamage;
bool g_bNoUSCER;
bool g_AIShowDeaths;
bool g_bFormationAvoidDisplay;
bool g_bDrawVisibleOnly;
bool g_AIPostureSync;
bool g_XAICones;
bool g_XAILines;
bool g_AIThreatPoolDisplay;
bool g_AITargetLock;
bool g_bAIDisplayShortRange;
bool g_bAICoverPreview;
bool g_bAIOPFORProxy;
CAIActor *g_AISelectedActor;
bool g_AIShowCornerCover;
bool g_AIShowActors;
bool g_AIShowSquads;
bool g_AISides;
bool g_AISoldierVO;
bool g_AIEvilBravo;
bool g_AIAllSuppress;

CAIManager::CAIManager()
    : _pTrackSoldier(nullptr), _zID(ZeroID::Create()), _humanCount(0), _vehicleCount(0) {
    ZeroMsgManagerImp::Get().RegisterGroup(&_MsgGroup, _MsgGroup.GetID());
    _MFireOrder.Init(*this);
    _MCommandOrder.Init(*this);
    _MCancelOrder.Init(*this);
    _MGrenadeOrder.Init(*this);
    _MSoldierFireOrder.Init(*this);
    _MTakeCover.Init(*this);
    _MTurnInPlaceOrder.Init(*this);
    _MFallbackOrder.Init(*this);
    _MSoldierGPSOrder.Init(*this);
    _MTeamResurrect.Init(*this);
    _MTeamRespawn.Init(*this);
    _MTeamSplitRegroup.Init(*this);
    _MTeamReload.Init(*this);
    _MSoldierPrecisionFire.Init(*this);
    _MPosseOrder.Init(*this);
    _MFakeFire.Init(*this);
    CAISoldier::_bGlobalScanPermission = true;
}

CAIManager::~CAIManager() {
    ZeroMsgManagerImp::Get().UnregisterGroup(_MsgGroup.GetID());
}

void CAIManager::ActionData::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    switch (pass) {
    case LSP_LINK_SAVE:
        CLoadSave::SavePtr(pStream, pSoldierCore);
        CLoadSave::SavePtr(pStream, pIndividual);
        break;
    case LSP_LINK_LOAD:
        pSoldierCore = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
        pIndividual = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
        break;
    case LSP_SAVE:
        pStream->WriteBits(Mode, 32);
        pStream->WriteBits(Priority, 32);
        pStream->WriteBits(DistCode, 32);
        pStream->WriteVector3(Target);
        pStream->WriteBits(PosCode, 32);
        pStream->WriteCRC(pEdge ? pEdge->_Name : CRC());
        pStream->WriteCRC(pOtherEdge ? pOtherEdge->_Name : CRC());
        pStream->WriteBit(bHiV);
        pStream->WriteVector3(FormationDir);
        pStream->WriteVector3(MoveFacing);
        pStream->WriteBits(static_cast<uint32_t>(kBuddyTeam), 32);
        pStream->WriteBits(Flags, 32);
        break;
    case LSP_LOAD:
        Mode = static_cast<tActionMode>(pStream->ReadBits(32));
        Priority = static_cast<tPriority>(pStream->ReadBits(32));
        DistCode = static_cast<tDistance>(pStream->ReadBits(32));
        Target = pStream->ReadVector3();
        PosCode = static_cast<CAICellmap::TPosCode>(pStream->ReadBits(32));
        pEdge = CAICellmap::Get().FindEdgeByName(pStream->ReadCRC());
        pOtherEdge = CAICellmap::Get().FindEdgeByName(pStream->ReadCRC());
        bHiV = pStream->ReadBit();
        FormationDir = pStream->ReadVector3();
        MoveFacing = pStream->ReadVector3();
        kBuddyTeam = static_cast<int>(pStream->ReadBits(32));
        Flags = pStream->ReadBits(32);
        break;
    default:
        break;
    }
}

void CAIManager::SetGlobalScanPermission(bool b) {
    CAISoldier::_bGlobalScanPermission = b;
}

CAITeam *CAIManager::GetTeamByCRC(CRC TeamCRC, bool) {
    for (auto *pSquad = _Squads.first; pSquad; pSquad = pSquad->next)
        for (auto *pTeam = pSquad->info->_Teams.first; pTeam; pTeam = pTeam->next)
            if (CAITeam *const pFound = pTeam->info.GetAITeam(); pFound && pFound->_Label == TeamCRC)
                return pFound;
    return nullptr;
}

CAIActor *CAIManager::GetActorByCRC(CRC actorLabel) {
    ZeroList<CCore *> actors;
    GetTargetList(actors);
    for (auto *pNode = actors.first; pNode; pNode = pNode->next)
        if (pNode->info->_pActor && pNode->info->_pActor->_Label == actorLabel)
            return pNode->info->_pActor;
    return GetTeamByCRC(actorLabel, true);
}

CSoldier *CAIManager::GetSoldierByCRC(CRC actorLabel) {
    CAIActor *const pActor = GetActorByCRC(actorLabel);
    CAISoldier *const pSoldier = pActor ? pActor->GetSoldierPtr() : nullptr;
    return pSoldier && pSoldier->_pSoldier ? pSoldier->_pSoldier->GetSoldier() : nullptr;
}

CAISquad *CAIManager::GetSquad(CRC squadCRC) {
    for (auto *pNode = _Squads.first; pNode; pNode = pNode->next)
        if (pNode->info && pNode->info->_Label == squadCRC)
            return pNode->info;
    return nullptr;
}

CHuman *CAIManager::GetActiveSoldier(CRC SelectedTeamCRC) {
    CAITeam *const pTeam = GetTeamByCRC(SelectedTeamCRC, true);
    if (!pTeam)
        return nullptr;
    CAISoldier *const pSquadLeader = pTeam->GetSquad()->_pLeader;
    CAISoldier *const pTeamLeader = pTeam->_pLeaderAI ? SoldierOf(pTeam->_pLeaderAI) : nullptr;
    if (pSquadLeader && !pSquadLeader->IsDead() && !pSquadLeader->IsKOd() && pSquadLeader->GetTeam() == pTeam)
        return pSquadLeader->_pSoldier;
    return pTeamLeader ? pTeamLeader->_pSoldier : nullptr;
}

void CAIManager::Setup() {
    CAICellmap::Get().Setup();
    CAIFormationManager::Get().Setup();
    CAIRoomManager::Get().Setup();
    CFactionManager &factions = CFactionManager::Get();
    unsigned short side = 0;
    for (auto it = factions._factionList.GetHead(); it.GetNode(); ++it) {
        auto *pSquad = new CAISquad((*it)->_crcFactionName);
        pSquad->Setup(side++);
        _Squads.Prepend(pSquad);
    }
    _LiveFormation.Setup();
    _pTrackSoldier = nullptr;
}

void CAIManager::Cleanup() {
    CAIRoomManager::Get().Cleanup();
    _LiveFormation.Cleanup();
    CAIFormationManager::Get().Cleanup();
    CAIPathfinder::Get().Cleanup();
    CAICellmap::Get().Cleanup();
    _movingDynamicCells.RemoveAll();
    CAIResourceManager::Get().Cleanup();
    CAIVOManager::Get().Cleanup();
    _Squads.DeleteAll();
    _teamHandleManager.Cleanup();
    _humanCount = 0;
    _vehicleCount = 0;
}

void CAIManager::HaltTeam(CAITeam *pTeam, CAISoldier *pIndividual) {
    CAITeamHaltActionSetup setup(*pTeam);
    CAIActionHandle actionH = CAIResourceManager::Get().AllocAction(static_cast<CAITeamHaltAction *>(nullptr), &setup);
    pTeam->QueueAction(actionH, AQT_ANYMISC, nullptr, false);
}

void CAIManager::UpdateVisibility() {
    if (!g_bDrawVisibleOnly || g_CameraManager->_CameraStack[g_CameraManager->_StackIndex] == CAMERA_ID_DEBUG_FREE)
        return;
    ZeroList<CCore *> soldiers;
    GetHumanTargetList(soldiers);
    for (auto *pNode = soldiers.first; pNode; pNode = pNode->next) {
        CAISoldier *const pSoldier = SoldierOf(pNode->info);
        if (!pSoldier)
            continue;
        pSoldier->SetHidden(true);
        CCore *const pViewed = CHUDCmd::Get()._pViewedCore;
        CAITeam *const pTeam = pViewed && pViewed->_pActor ? pViewed->_pActor->GetTeam() : nullptr;
        CAITeam *const pRoot = pTeam ? pTeam->GetRoot() : nullptr;
        if (pRoot && (pSoldier->GetTeam()->GetRoot() == pRoot || !pSoldier->IsHostileTo(*pRoot)))
            pSoldier->SetHidden(false);
    }
}

void CAIManager::UpdateActors(float dt) {
    for (auto *pNode = _Squads.first; pNode; pNode = pNode->next)
        pNode->info->BeginFrame();
    for (auto *pNode = _MiscActors.first; pNode; pNode = pNode->next)
        if (pNode->info->_pActor)
            pNode->info->_pActor->BeginFrame();
    for (auto *pNode = _Squads.first; pNode; pNode = pNode->next)
        pNode->info->Update(dt);
    for (auto *pNode = _MiscActors.first; pNode; pNode = pNode->next)
        if (pNode->info->_pActor)
            pNode->info->_pActor->Update(dt);
    for (auto *pNode = _Squads.first; pNode; pNode = pNode->next)
        pNode->info->EndFrame();
    for (auto *pNode = _MiscActors.first; pNode; pNode = pNode->next)
        if (pNode->info->_pActor)
            pNode->info->_pActor->EndFrame();
}

void CAIManager::Update(float dt) {
    trace::Seeds("CAIManager::Update");
    if (CCinematicManager::Get()._KillCam->_DeadGuys.GetCount() > 0)
        return;
    CAIResourceManager::Get().Update(dt);
    UpdateVisibility();
    ShortRangeCleanCache();
    UpdateActors(dt);
    _LiveFormation.Update(dt);
    CAIVOManager::Get().Update(dt);
    _humanCount = static_cast<int>(GetHumanTargetList(_lplpHumans, 128));
    _vehicleCount = static_cast<int>(GetVehicleTargetList(_lplpVehicles, 128));
    UpdateMovingDynamicCellStatus();
}

CCore **CAIManager::GetCachedHumanTargetList(int *pCount) {
    *pCount = _humanCount;
    return _lplpHumans;
}

CCore **CAIManager::GetCachedVehicleTargetList(int *pCount) {
    *pCount = _vehicleCount;
    return _lplpVehicles;
}

void CAIManager::AddMovingDynamicCell(CAIDynamicCell *pCell) {
    if (!_movingDynamicCells.Find(pCell))
        _movingDynamicCells.Append(pCell);
}

void CAIManager::UpdateMovingDynamicCellStatus() {
    for (auto *pNode = _movingDynamicCells.first; pNode;) {
        CAIDynamicCell *const pCell = pNode->info;
        pNode = pNode->next;
        // One whose object moves no more is put on the map again and leaves the list
        if (pCell->IsActive())
            _movingDynamicCells.Remove(pCell);
        else if (pCell->_pObject)
            pCell->SetMatrixFast(pCell->_pObject->_WorldMtx);
    }
}

void CAIManager::SnapSelectionPoint(ZeroVector3 &outPoint, CAICellEdge **pioEdge, ZeroVector3 &pointOnEdge,
        CAICellmap::TPosCode posCode, ZeroVector3 *pClosestV, const ZeroVector3 *pSourcePoint, CAISoldier *pSoldier,
        CAITeam *pTeam, bool bCornerFireAlignment) {
    // The place of another man of the side, or of one that can be secured, is the place itself
    const ZeroVector3 preSnap = outPoint;
    if (pSoldier && pTeam) {
        CFactionManager &kFactions = CFactionManager::Get();
        CFaction *const pFaction = kFactions.GetFaction(pTeam);
        if (kFactions.GetFaction(pSoldier->_pCore->_cFaction) == pFaction ||
                pSoldier->_pCore == MovementCursor()._pSecurableSoldier) {
            CAICell *const pCell = CAICellmap::Get().GetCell(outPoint, nullptr, 2.0f);
            if (pCell && !pCell->IsIndoor()) {
                outPoint = pSoldier->GetWorldPos();
                return;
            }
        }
    }
    CAICellEdge *const pEdge = *pioEdge;
    if (!pEdge)
        return;
    const CAITuning &kTuning = CAITuning::Get();
    switch (posCode) {
    case CAICellmap::POS_CORNER:
        outPoint = SnapToCorner(pEdge, pClosestV, !bCornerFireAlignment, *pioEdge);
        break;
    case CAICellmap::POS_WINDOW:
    case CAICellmap::POS_STAIRS:
        outPoint = SnapToMiddle(pEdge);
        break;
    case CAICellmap::POS_DOOR:
        break;
    default: {
        outPoint = pEdge->GetNormal() * kTuning.FORMATION_EDGESELECTIONSNAPDISTANCE + pointOnEdge;
        CCoverZone *const pZone = pEdge->_pCoverZone;
        if (pZone && pTeam) {
            // All of them have to have room behind the cover
            int count = pTeam->_Soldiers.GetCount();
            for (CAIBuddyTeam *pBuddy : pTeam->_pBuddyTeams)
                if (pBuddy)
                    count += pBuddy->GetSoldierCount(false);
            const float fSpacing = kTuning.FORMATION_LINEFORMATIONSPACING;
            const ZeroVector3 coverNormal = pZone->GetNormal() * kTuning.FORMATION_EDGESELECTIONSNAPDISTANCE;
            const float roomNeeded = fSpacing * 3.0f;
            if (roomNeeded < (pZone->_v1 - pZone->_v2).GetLength()) {
                float roomNeededL = roomNeeded * 0.5f, roomNeededR = roomNeededL;
                if (count == 4) {
                    roomNeededL = fSpacing * 0.5f + roomNeededL;
                    roomNeededR = roomNeededR - fSpacing * 0.5f;
                } else if (count == 2) {
                    roomNeededL = roomNeededL - fSpacing * 0.5f;
                    roomNeededR = fSpacing * 0.5f + roomNeededR;
                }
                if (Distance(pointOnEdge, pZone->_v1) < roomNeededL)
                    outPoint = pZone->_v1 + pZone->GetVector() * roomNeededL + coverNormal;
                else if (Distance(pointOnEdge, pZone->_v2) < roomNeededR)
                    outPoint = pZone->_v2 + pZone->GetVector() * (0.0f - roomNeededR) + coverNormal;
                else
                    outPoint = coverNormal + pointOnEdge;
            } else {
                outPoint = (pZone->_v1 + pZone->_v2) * 0.5f + coverNormal;
            }
        }
        if (!KeepOffOtherWall(outPoint, pEdge))
            outPoint = preSnap;
        break;
    }
    }
    outPoint.y = pEdge->_pParentCell->GetPlane();
}

unsigned int CAIManager::GetUSSoldierList(CAISoldier **lplpOutList, int bufSize, bool bIncludeNPCs,
        bool bIncludeMedics) {
    return 0;
}

void CAIManager::DeleteTeam(CAITeam *pTeam) {
    const CRC NULLTeam("NULLBuddyTeam");
    if (pTeam->_Label == NULLTeam)
        return;
    CAITeam *const pRootTeam = pTeam->GetRoot();
    CAIBuddyTeam *const pBuddies[2] = {pRootTeam->_pBuddyTeams[0], pRootTeam->_pBuddyTeams[1]};
    for (CAIBuddyTeam *pBuddy : pBuddies)
        if (pBuddy && pBuddy->_Label != NULLTeam)
            _teamHandleManager.DeleteAITeam(_teamHandleManager.FindAITeamHandle(pBuddy));
    _teamHandleManager.DeleteAITeam(_teamHandleManager.FindAITeamHandle(pRootTeam));
}

CAITeam *CAIManager::MakeTeam(unsigned short teamNum, CRC TeamCRC, CRC BuddyTeam0, CRC BuddyTeam1, CAISquad *pSquad) {
    CAITeam *const pTeam = _teamHandleManager.GetNewAITeam(TeamCRC).GetAITeam();
    CAIBuddyTeam *pBuddies[2] = {};
    if (BuddyTeam0.NotEmpty())
        pBuddies[0] = static_cast<CAIBuddyTeam *>(_teamHandleManager.GetNewAIBuddyTeam(BuddyTeam0).GetAITeam());
    if (BuddyTeam1.NotEmpty())
        pBuddies[1] = static_cast<CAIBuddyTeam *>(_teamHandleManager.GetNewAIBuddyTeam(BuddyTeam1).GetAITeam());
    pTeam->Setup(teamNum);
    if (pBuddies[0] && pBuddies[1]) {
        for (CAIBuddyTeam *pBuddy : pBuddies) {
            pBuddy->Setup(teamNum, pTeam, nullptr);
            pBuddy->CAITeam::Setup(teamNum);
        }
    }
    pTeam->_pBuddyTeams[0] = pBuddies[0];
    pTeam->_pBuddyTeams[1] = pBuddies[1];
    if (!pSquad)
        pSquad = GetSquad(CRC("DEFAULT"));
    if (pBuddies[0])
        pSquad->AddTeam(pBuddies[0]->FindHandle());
    if (pBuddies[1])
        pSquad->AddTeam(pBuddies[1]->FindHandle());
    pSquad->AddTeam(pTeam->FindHandle());
    return pTeam;
}

void CAIManager::ResurrectTeam(CRC teamCRC) {
    CAITeam *const pTeam = GetTeamByCRC(teamCRC, true);
    if (!pTeam)
        return;
    const auto Raise = [](CAISoldier *pSoldier) {
        pSoldier->SetDamageState(DMG_NONE, nullptr, true, DAMAGE_ST_UNKNOWN);
        CHuman *const pHuman = pSoldier->_pSoldier;
        pHuman->QueueCustomAnim(CRC("sld1_aided_toStd"), nullptr, IDLE_NONE, IDLE_STD, false, true, nullptr);
        CSoldier *const pBody = pHuman->GetSoldier();
        pSoldier->_PrePosture = pHuman->_IdleReq;
        pHuman->SetIdlePosture(pBody && pBody->_pCarriedBody ? IDLE_KNL_CARRY : IDLE_STD);
    };
    for (auto *n = pTeam->_Soldiers.GetFirst(); n; n = n->next) {
        CAISoldier *const pSoldier = SoldierOf(n->info);
        if (pSoldier && pSoldier->IsOut())
            Raise(pSoldier);
    }
    // And those who are out of the team's list because they are down
    for (auto *n = _MiscActors.GetFirst(); n; n = n->next) {
        CAISoldier *const pSoldier = SoldierOf(n->info);
        if (pSoldier && pSoldier->IsOut() && pSoldier->GetTeam() == pTeam) {
            pSoldier->_bRejoinTeam = true;
            Raise(pSoldier);
        }
    }
}

void CAIManager::ResurrectTeamAt(CRC teamCRC, const ZeroVector3 &pos, const ZeroVector3 &dir) {
    CAITeam *const pTeam = GetTeamByCRC(teamCRC, true);
    if (!pTeam)
        return;
    CAIFormation aiFormation;
    aiFormation.Setup(pTeam->FindHandle(), CAIFormationManager::VEE, dir, dir, true, false);
    ZeroVector3 vFinalDir = dir;
    aiFormation.FitToTerrain(vFinalDir, pos);
    unsigned short place = 0;
    const auto Place = [&](CAISoldier *pSoldier) {
        pSoldier->_pSoldier->SetInitialPosition(aiFormation._Offsets[place] + pos);
        pSoldier->_pSoldier->SetInitialOrientation(dir);
        place++;
    };
    for (auto *n = pTeam->_Soldiers.GetFirst(); n; n = n->next) {
        CAISoldier *const pSoldier = SoldierOf(n->info);
        if (!pSoldier)
            continue;
        if (pSoldier->IsOut()) {
            pSoldier->SetDamageState(DMG_NONE, nullptr, true, DAMAGE_ST_UNKNOWN);
            pSoldier->_pSoldier->ResetIdle();
        }
        Place(pSoldier);
    }
    for (auto *n = _MiscActors.GetFirst(); n; n = n->next) {
        CAISoldier *const pSoldier = SoldierOf(n->info);
        if (!pSoldier || pSoldier->GetTeam() != pTeam)
            continue;
        pSoldier->_bRejoinTeam = true;
        pSoldier->SetDamageState(DMG_NONE, nullptr, true, DAMAGE_ST_UNKNOWN);
        pSoldier->_pSoldier->ResetIdle();
        Place(pSoldier);
    }
}

void CAIManager::AddVehicle(CCore *pVehicle) {
    _MiscActors.Prepend(pVehicle);
}

void CAIManager::RemoveVehicle(CCore *pVehicle) {
    _MiscActors.Remove(pVehicle);
}

void CAIManager::AddSoldier(CAISoldier *pSoldier, CRC TeamCRC, bool bAutoRank, bool, bool bInsertRank, bool bCreateBuddyTeams) {
    if (!TeamCRC.NotEmpty()) {
        _MiscActors.Prepend(pSoldier->_pCore);
        return;
    }
    CRC BuddyTeam0, BuddyTeam1;
    if (bCreateBuddyTeams) {
        BuddyTeam0 = CRC(CalcLowerCRC("_BT0", TeamCRC.crc));
        BuddyTeam1 = CRC(CalcLowerCRC("_BT1", TeamCRC.crc));
    }
    CAITeam *pTeam = GetTeamByCRC(TeamCRC, true);
    if (!pTeam) {
        pTeam = MakeTeam(pSoldier->_Side, TeamCRC, BuddyTeam0, BuddyTeam1, GetSquad(pSoldier->_pCore->_cFaction));
    } else {
        for (auto *pNode = pTeam->_Soldiers.first; pNode; pNode = pNode->next) {
            if (SoldierOf(pNode->info) == pSoldier) {
                pSoldier->SetTeam(_teamHandleManager.FindAITeamHandle(pTeam));
                return;
            }
        }
    }
    const auto StartingRole = [](CCore *pCore, CAISoldier *pMan) {
        return pCore->_eType == CCore::CT_SOLDIER ? static_cast<CSoldierCore *>(pCore)->_iRole : static_cast<int>(pMan->_Role);
    };
    if (bAutoRank && bInsertRank) {
        // The whole team in the order of the men's own ranks, the new one last of his
        const int role = std::clamp(StartingRole(pSoldier->_pCore, pSoldier), 1, 5);
        ZeroList<CCore *> SoldierList, NewSoldierList;
        pTeam->GetSoldiersDeep(SoldierList, false);
        for (int i = 4; i > 0; i--) {
            for (auto *pNode = SoldierList.first; pNode; pNode = pNode->next)
                if (StartingRole(pNode->info, SoldierOf(pNode->info)) == i)
                    NewSoldierList.Append(pNode->info);
            if (i == role)
                NewSoldierList.Append(pSoldier->_pCore);
        }
        int iNewRole = CAISoldier::ROLE_TEAMLEADER;
        for (auto *pNode = NewSoldierList.first; pNode; pNode = pNode->next) {
            SoldierOf(pNode->info)->_Role = static_cast<CAISoldier::TRole>(iNewRole);
            if (--iNewRole < 1)
                iNewRole = CAISoldier::ROLE_TEAMLEADER;
        }
    } else if (bAutoRank) {
        // Below the lowest rank there is
        int iRole = CAISoldier::ROLE_RIFLEMAN;
        while (iRole <= CAISoldier::ROLE_TEAMLEADER &&
                !pTeam->FindSoldierByRole(static_cast<CAISoldier::TRole>(iRole), false))
            iRole++;
        pSoldier->_Role = iRole > CAISoldier::ROLE_TEAMLEADER ? CAISoldier::ROLE_TEAMLEADER
                                                              : static_cast<CAISoldier::TRole>(iRole - 1);
    } else if (bInsertRank) {
        ZeroList<CCore *> demoteList;
        for (int iRole = pSoldier->_Role; iRole > 0; iRole--) {
            CAISoldier *const pMan = pTeam->FindSoldierByRole(static_cast<CAISoldier::TRole>(iRole), false);
            if (!pMan || !pMan->_pCore)
                break;
            demoteList.Prepend(pMan->_pCore);
        }
        for (auto *pNode = demoteList.first; pNode; pNode = pNode->next) {
            CAISoldier *const pMan = SoldierOf(pNode->info);
            pMan->_Role = static_cast<CAISoldier::TRole>(pMan->_Role - 1);
        }
    }
    const bool bSquadLeader = pSoldier->_Role == CAISoldier::ROLE_SQUADLEADER;
    pTeam->AddSoldier(*pSoldier, pSoldier->_Role == CAISoldier::ROLE_TEAMLEADER);
    _MiscActors.Remove(pSoldier->_pCore);
    if (bSquadLeader)
        if (CAISquad *const pSquad = GetSquad(pSoldier->_pCore->_cFaction))
            pSquad->_pLeader = pSoldier;
}

void CAIManager::RemoveSoldier(CCore *pSoldier) {
    _MiscActors.Remove(pSoldier);
}

void CAIManager::SnapPoint(ZeroVector3 &ioPoint, const ZeroVector3 &inComingFrom) {
    ZeroVector3 pointOnEdge;
    ZeroVector3 *pClosestV = nullptr;
    CAICellEdge *pEdge = nullptr;
    CAICellmap::TPosCode posCode = CAICellmap::POS_OPEN;
    if (!CAICellmap::Get().GetEdgeDataNearPoint(ioPoint, &inComingFrom, nullptr, nullptr, &pClosestV, nullptr, nullptr,
                &pEdge, &posCode, nullptr, &pointOnEdge))
        return;
    if (posCode == CAICellmap::POS_NOORDER || posCode == CAICellmap::POS_OPEN || !pEdge)
        return;
    const ZeroVector3 preSnap = ioPoint;
    switch (posCode) {
    case CAICellmap::POS_CORNER: {
        CAICellEdge *pSnapEdge;
        ioPoint = SnapToCorner(pEdge, pClosestV, true, pSnapEdge);
        break;
    }
    case CAICellmap::POS_WINDOW:
    case CAICellmap::POS_STAIRS:
        ioPoint = SnapToMiddle(pEdge);
        break;
    case CAICellmap::POS_DOOR:
        break;
    default:
        ioPoint = pointOnEdge + pEdge->GetNormal() * CAITuning::Get().FORMATION_EDGESELECTIONSNAPDISTANCE;
        if (!KeepOffOtherWall(ioPoint, pEdge))
            ioPoint = preSnap;
        break;
    }
    ioPoint.y = pEdge->_pParentCell->GetPlane();
}

bool CAIManager::NeedPickup(CAITeam *pTeam, CCore *pBody) {
    return pBody && SoldierOf(pBody);
}

bool CAIManager::EntersCASEVAC(CAITeam *pTeam, CAIManager::ActionData *pData) {
    return CCASEVACManager::Get().Find(pTeam, pData->Target) != nullptr;
}

void CAIManager::MoveToIndoorPosition(CCore *pSoldier, const ZeroVector3 &vPos, bool bAtomic) {
    ActionData kData;
    kData.Target = vPos;
    kData.bPreferAtomic = bAtomic;
    kData.pIndividual = pSoldier;
    SetupAction(SoldierOf(pSoldier)->GetTeamHandle(), &kData);
}

bool CAIManager::SetupAction(CAITeamHandle kTeamHandle, CAIManager::ActionData *pData) {
    CAITeam *const pTeam = kTeamHandle.GetAITeam();
    if (!pData->bLiveForm)
        CAIVOManager::Get().MicroEvent(VOMICROEVENT_ORDERGIVEN, pTeam);
    if (!pTeam || !pTeam->_pLeaderAI)
        return false;
    CAISoldier *const pLeader = SoldierOf(pTeam->_pLeaderAI);
    if (!pLeader || (!pTeam->_bSplit && !pTeam->_Soldiers.GetCount()))
        return false;
    CAITeam *const pOrdered = pData->kBuddyTeam >= 0 ? pTeam->_pBuddyTeams[pData->kBuddyTeam] : pTeam;
    ZeroVector3 leaderPos = pLeader->GetWorldPos();

    // What is at the target, and again when the target is moved to it
    CAICellmap &kMap = CAICellmap::Get();
    ZeroVector3 pointOnEdge;
    ZeroVector3 *pClosestV = nullptr;
    if (!kMap.GetEdgeDataNearPoint(pData->Target, nullptr, nullptr, nullptr, &pClosestV, nullptr, nullptr,
                &pData->pEdge, &pData->PosCode, nullptr, &pointOnEdge))
        return false;
    if (pData->bAllowSnapping && (pData->PosCode != CAICellmap::POS_OPEN || pData->pSoldierCore))
        SnapSelectionPoint(pData->Target, &pData->pEdge, pointOnEdge, pData->PosCode, pClosestV, nullptr,
                pData->pSoldierCore ? pData->pSoldierCore->GetAISoldier() : nullptr, pOrdered, false);
    if (!kMap.GetEdgeDataNearPoint(pData->Target, nullptr, nullptr, nullptr, nullptr, &pData->pOtherEdge, nullptr,
                &pData->pEdge, &pData->PosCode, &pData->bHiV, nullptr))
        return false;
    if (pData->PosCode != CAICellmap::POS_WINDOW && !pData->bLiveForm &&
            !NeedIntraTeamSwap(pData->Target, pData->kBuddyTeam, pData->pIndividual, pTeam))
        pData->pIndividual = nullptr;
    if (pData->PosCode == CAICellmap::POS_NOORDER)
        return false;
    if (!pData->bLiveForm)
        _LiveFormation._LastOrder = pData->Target;

    const float d = Distance(leaderPos, pData->Target);
    const CAITuning &kTuning = CAITuning::Get();
    pData->DistCode = d < kTuning.MOVEMENT_SHORTDISTANCE ? DISTANCE_SHORT
            : d < kTuning.MOVEMENT_MEDIUMDISTANCE        ? DISTANCE_MEDIUM
                                                         : DISTANCE_LONG;
    pData->bSameWall = pLeader->_PositionCode != CAICellmap::POS_OPEN && pLeader->_pCellEdge && pData->pEdge &&
            !pData->pSoldierCore && !pTeam->IsUnderFireDeep() &&
            kMap.TraceWall(pLeader->_pCellEdge, &leaderPos, pData->pEdge, &pData->Target,
                    kTuning.STACK_MAXDISTANCE * 2.0f, true, true, nullptr, false);
    pData->bIndoor = pData->pEdge && pData->pEdge->IsIndoor();
    pData->bWasSplit = pTeam->_bSplit;
    pData->bWasFullySplit = pTeam->IsFullySplit();

    CAITeamHandle kTeamHandle2;
    int kBuddyTeam2 = -1;
    if (NeedBuddyTeamSwap(pData, pData->pIndividual ? pData->pIndividual->GetAISoldier() : nullptr, kTeamHandle,
                kTeamHandle2, kBuddyTeam2))
        return SetupAction_SwapBuddyTeams(kTeamHandle, kTeamHandle2, kBuddyTeam2, pData);

    if (!pData->bLiveForm) {
        if (pData->kBuddyTeam < 0) {
            if (pTeam->_bSplit)
                pTeam->Regroup();
        } else if (!pTeam->_bSplit) {
            pTeam->Split(false);
        }
        CAISoldier *const pIndividual = pData->pIndividual ? pData->pIndividual->GetAISoldier() : nullptr;
        if (pIndividual) {
            if (!pIndividual->KillActions(true, nullptr, false, false, AER_ABORTED))
                return false;
        } else {
            if (!pOrdered->KillActions(true, nullptr, true, false, AER_ABORTED))
                return false;
            // The scout of a buddy move is of the team that has other orders now
            CAIBuddyTeamMoveAction *const pMove = pTeam->GetBuddyTeamMovePtr();
            if (pMove && pMove->_Data._bScout && pMove->GetScout() && pMove->GetScout()->GetTeam() == pOrdered) {
                pTeam->_bBuddiesMoved = true;
                pMove->End(AER_ABORTED);
            }
        }
    }
    if (NeedPickup(pTeam, pData->pSoldierCore))
        return SetupAction_Pickup(kTeamHandle, pData);
    if (pData->bCASEVAC && EntersCASEVAC(pTeam, pData) && SetupAction_CASEVAC(kTeamHandle, pData))
        return true;
    if (pData->pEdge && pData->pEdge->_typeBits & 0x100 && pData->PosCode == CAICellmap::POS_STAIRS)
        return SetupAction_ClimbStairs(kTeamHandle, pData);

    if (!pData->bLiveForm) {
        pTeam->_bTookCover = false;
        if (pOrdered->_Soldiers.GetCount() < 3) {
            if (CAISoldier *pSoldier = pOrdered->FindSoldierByFormationPos(3))
                SendOrderVO(*this, VOMACROEVENT_SOLDIER1ORDER, pData->Target, kTeamHandle, pSoldier->_pCore);
            if (CAISoldier *pSoldier = pOrdered->FindSoldierByFormationPos(2))
                SendOrderVO(*this, VOMACROEVENT_SOLDIER2ORDER, pData->Target, kTeamHandle, pSoldier->_pCore);
        } else {
            SendVO(pTeam->IsAlpha()         ? VOMACROEVENT_ALPHAORDER
                            : pTeam->IsBravo()   ? VOMACROEVENT_BRAVOORDER
                            : pTeam->IsCharlie() ? VOMACROEVENT_CHARLIEORDER
                                                 : VOMACROEVENT_DELTAORDER,
                    pData->Target, kTeamHandle);
        }
    }
    switch (pData->PosCode) {
    case CAICellmap::POS_WALL:
    case CAICellmap::POS_CUBBY:
        return SetupAction_MoveToWall(kTeamHandle, pData);
    case CAICellmap::POS_CORNER:
        return SetupAction_MoveToCorner(kTeamHandle, pData);
    case CAICellmap::POS_OPEN:
        return SetupAction_MoveToOpen(kTeamHandle, pData);
    case CAICellmap::POS_WINDOW:
        return SetupAction_MoveToWindow(kTeamHandle, pData);
    default:
        break;
    }
    if (!pData->bLiveForm)
        SendVO(VOMACROEVENT_AFFIRMATIVE, ZeroVector3(0.0f, 0.0f, 0.0f), kTeamHandle);
    return false;
}

char *CAIManager::TeamCallout(CAITeam *pTeam) {
    static char alpha[] = "alphateam", bravo[] = "bravoteam", charlie[] = "charlieteam";
    CAISoldier *const pLeader = pTeam->_pLeaderAI ? SoldierOf(pTeam->_pLeaderAI) : nullptr;
    if (!pLeader || !pTeam->GetSquad()->_pLeader)
        return nullptr;
    CAITeam *const pLeadersTeam = pLeader->GetTeam();
    return pLeadersTeam->IsAlpha() ? alpha : pLeadersTeam->IsBravo() ? bravo : charlie;
}

bool CAIManager::SetupAction_MoveBuddyTeam(CAITeamHandle kTeamHandle, CAIManager::ActionData *pData, int eFormation) {
    CAITeam *const pTeam = kTeamHandle.GetAITeam();
    CAITeam *const pBuddy = pData->kBuddyTeam >= 0 ? pTeam->_pBuddyTeams[pData->kBuddyTeam] : pTeam;
    TAIActionQueueType eQueue = AQT_DEFAULT;
    if (!pData->bLiveForm) {
        // The others first go where they can cover the way
        if (pBuddy->GetLeader() && CAITeamPreBoundAction::PreBoundNeeded(pTeam, pData)) {
            CAITeamPreBoundActionSetup setupPB(pTeam, pData->kBuddyTeam, pData);
            CAIActionHandle actionPB =
                    CAIResourceManager::Get().AllocAction(static_cast<CAITeamPreBoundAction *>(nullptr), &setupPB);
            eQueue = pTeam->QueueAction(actionPB, AQT_DEFAULT, nullptr, false);
        }
        SendVO(VOMACROEVENT_SCOUT, ZeroVector3(0.0f, 0.0f, 0.0f), kTeamHandle);
    }
    CAIBuddyTeamMoveActionSetup setup(pBuddy, pData, static_cast<CAIFormationManager::TFormationType>(eFormation),
            pData->Mode == MODE_SPECIAL, true, 0.0f, true);
    CAIActionHandle actionH =
            CAIResourceManager::Get().AllocAction(static_cast<CAIBuddyTeamMoveAction *>(nullptr), &setup);
    if (pData->pStorage)
        *pData->pStorage = actionH;
    else
        pBuddy->QueueAction(actionH, eQueue, nullptr, false);
    return true;
}

bool CAIManager::SetupAction_MoveToOpen(CAITeamHandle kTeamHandle, CAIManager::ActionData *pData) {
    CAITeam *pTeam = kTeamHandle.GetAITeam();
    if (!pData->bLiveForm)
        SendVO(pData->bHotMove ? VOMACROEVENT_HOTMOVE : VOMACROEVENT_MOVE, pData->Target, kTeamHandle);
    pData->pEdge = nullptr;
    if (pData->Mode == MODE_SPECIAL)
        return SetupAction_MoveBuddyTeam(kTeamHandle, pData, CAIFormationManager::VEE);
    if (pData->kBuddyTeam >= 0)
        pTeam = pTeam->GetRoot()->_pBuddyTeams[pData->kBuddyTeam];
    if (!pData->bLiveForm && pData->bHotMove)
        QueueHotMove(pTeam, pData, (pData->Target - pTeam->GetLeader()->GetFeetPos()).GetNormalizeXZ());
    else
        QueueMoveTo(pTeam, pData, CAIFormationManager::VEE, false);
    return true;
}

bool CAIManager::SetupAction_MoveToWall(CAITeamHandle kTeamHandle, CAIManager::ActionData *pData) {
    CAITeam *pTeam = kTeamHandle.GetAITeam();
    if (!pData->bLiveForm)
        SendVO(pData->bHotMove ? VOMACROEVENT_HOTMOVE : VOMACROEVENT_MOVE, pData->Target, kTeamHandle);
    if (pData->Mode == MODE_SPECIAL)
        return SetupAction_MoveBuddyTeam(kTeamHandle, pData, CAIFormationManager::FILE_LEADERMIDDLE);
    if (pData->kBuddyTeam >= 0)
        pTeam = pTeam->GetRoot()->_pBuddyTeams[pData->kBuddyTeam];
    if (!pData->bLiveForm && pData->bHotMove)
        QueueHotMove(pTeam, pData, -pData->pEdge->GetNormal());
    else
        QueueMoveTo(pTeam, pData, CAIFormationManager::FILE_LEADERMIDDLE, false);
    return true;
}

bool CAIManager::SetupAction_MoveToCorner(CAITeamHandle kTeamHandle, CAIManager::ActionData *pData) {
    CAITeam *pTeam = kTeamHandle.GetAITeam();
    if (!pTeam)
        return false;
    if (!pData->bLiveForm)
        SendVO(pData->bHotMove ? VOMACROEVENT_HOTMOVE : VOMACROEVENT_MOVETOCORNER, pData->Target, kTeamHandle);
    if (pData->Mode == MODE_SPECIAL)
        return SetupAction_MoveBuddyTeam(kTeamHandle, pData, CAIFormationManager::FILE_LEADERFRONT);
    if (pData->kBuddyTeam >= 0)
        pTeam = pTeam->GetRoot()->_pBuddyTeams[pData->kBuddyTeam];
    if (!pTeam->_pLeaderAI || !SoldierOf(pTeam->_pLeaderAI))
        return false;
    if (!pData->bLiveForm && pData->bHotMove)
        QueueHotMove(pTeam, pData, -pData->pEdge->GetNormal());
    else
        QueueMoveTo(pTeam, pData, CAIFormationManager::FILE_LEADERFRONT, !pData->bHotMove);
    return true;
}

bool CAIManager::SetupAction_MoveToWindow(CAITeamHandle kTeamHandle, CAIManager::ActionData *pData) {
    CAITeam *const pTeam = kTeamHandle.GetAITeam();
    CAITeam *const pOrdered = pData->kBuddyTeam >= 0 ? pTeam->_pBuddyTeams[pData->kBuddyTeam] : pTeam;
    if (!pData->bLiveForm) {
        SendVO(VOMACROEVENT_COVERWINDOW, pData->Target, kTeamHandle);
        if (!pOrdered->KillActions(true, nullptr, true, false, AER_ABORTED))
            return false;
    }
    pData->bHotMove = false;
    CAITeamCoverWindowActionSetup setup(pTeam, pData, CFireSectorCone(), true, false);
    Queue<CAITeamCoverWindowAction>(pOrdered, setup, pData->pStorage);
    return true;
}

bool CAIManager::NeedIntraTeamSwap(const ZeroVector3 &vCursorPos, int iBuddyTeam, CCore *pSelected, CAITeam *pTeam) {
    if (iBuddyTeam == -1 || !pSelected || !pTeam || pTeam->_bSplit)
        return false;
    pTeam->Split(false);
    CAISoldier *const pLeader = pTeam->_pBuddyTeams[1 - iBuddyTeam]->GetLeader();
    pTeam->Regroup();
    return pLeader && CAISoldier::CloseToPoint(vCursorPos, pLeader->GetFeetPos(), 1.0f);
}

bool CAIManager::NeedBuddyTeamSwap(CAIManager::ActionData *pData, CAISoldier *pCurSoldier, CAITeamHandle kTeamHandle1, CAITeamHandle &outTeamHandle2, int &outBuddyTeam2) {
    if (!pData->bAllowSwapping || pData->bLiveForm)
        return false;
    CAITeam *const pCurTeam = kTeamHandle1.GetAITeam();
    if (!pCurTeam)
        return false;
    CAITeam *const pRoot = pCurTeam->GetRoot();
    const bool bIntra = NeedIntraTeamSwap(pData->Target, pData->kBuddyTeam, pData->pIndividual, pRoot);
    if (!pData->bIndoor && !bIntra)
        return false;
    if (pData->PosCode != CAICellmap::POS_CORNER && pData->PosCode != CAICellmap::POS_WINDOW)
        return false;
    if (!pCurSoldier || (pRoot->_bSplit && pData->kBuddyTeam == -1))
        return false;
    const int iCurBuddyTeam = BuddyTeamIndex(pCurTeam, pCurSoldier);
    float fClosest = 9.9999996e35f;
    CAITeamHandle kClosestHandle;
    int kClosestBuddyTeam = -1;
    for (auto *pNode = pCurTeam->GetSquad()->_Teams.first; pNode; pNode = pNode->next) {
        CAITeam *const pOther = pNode->info.GetAITeam();
        if (!pOther || (pOther == pCurTeam && !bIntra))
            continue;
        for (auto *pMan = pOther->_Soldiers.first; pMan; pMan = pMan->next) {
            CAISoldier *const pSoldier = SoldierOf(pMan->info);
            if (!pSoldier || pSoldier->IsOut() || (pSoldier == pCurSoldier && !bIntra))
                continue;
            const ZeroVector3 vPos = pSoldier->GetFeetPos();
            const float x = pData->Target.x - vPos.x, y = pData->Target.y - vPos.y, z = pData->Target.z - vPos.z;
            const float fDistSq = z * z + y * y + x * x;
            // The squared distance against the plain one, as in the original
            if (!(fDistSq < fClosest) || !(fDistSq < CAITuning::Get().FORMATION_LINEFORMATIONSPACING))
                continue;
            const int iBuddyTeam = BuddyTeamIndex(pOther, pSoldier);
            CAITeam *const pOtherRoot = pOther->GetRoot();
            if (pOtherRoot != pRoot || iCurBuddyTeam != iBuddyTeam || bIntra) {
                kClosestHandle = pOtherRoot->FindHandle();
                fClosest = fDistSq;
                kClosestBuddyTeam = iBuddyTeam;
            }
        }
    }
    if (!kClosestHandle)
        return false;
    outTeamHandle2 = kClosestHandle;
    outBuddyTeam2 = kClosestBuddyTeam;
    return true;
}

bool CAIManager::SetupAction_SwapBuddyTeams(CAITeamHandle kTeamHandle1, CAITeamHandle kTeamHandle2, int kBuddyTeam2, CAIManager::ActionData *pData) {
    CAITeam *const pTeam = kTeamHandle1.GetAITeam();
    if (!pTeam)
        return false;
    CAIBuddyTeamSwapActionSetup setup(pTeam, kTeamHandle2, kBuddyTeam2, pData);
    Queue<CAIBuddyTeamSwapAction>(pTeam, setup, pData->pStorage);
    if (!pData->bLiveForm)
        SendVO(VOMACROEVENT_MOVE, pData->Target, kTeamHandle1);
    return true;
}

bool CAIManager::SetupAction_ClimbStairs(CAITeamHandle kTeamHandle, CAIManager::ActionData *pData) {
    CAITeam *const pTeam = kTeamHandle.GetAITeam();
    CAITeam *const pOrdered = OrderedTeam(pTeam, *pData);
    if (!pData->bLiveForm)
        pOrdered->KillActions(true, nullptr, true, false, AER_ABORTED);
    CAITeamCoverPortalActionSetup setup(pTeam, pData, false);
    Queue<CAITeamCoverPortalAction>(pOrdered, setup, pData->pStorage);
    if (!pData->bLiveForm)
        SendVO(pData->bHotMove ? VOMACROEVENT_BREACH : VOMACROEVENT_MOVE, pData->Target, pOrdered->FindHandle());
    return true;
}

bool CAIManager::SetupAction_Despawn(CAITeamHandle kTeamHandle, CAIManager::ActionData *pData) {
    if (pData->bLiveForm)
        return false;
    CAITeam *const pTeam = OrderedTeam(kTeamHandle.GetAITeam(), *pData);
    if (!pData->pEdge || !pTeam || !pTeam->GetLeader())
        return false;
    CCore *const pLeader = pTeam->GetLeader()->_pCore;
    if (!pLeader->GetGroupMemberScript())
        return false;
    const ZeroVector3 &a = pData->pEdge->_v1, &b = pData->pEdge->_v2;
    const ZeroVector3 vPos((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, (a.z + b.z) * 0.5f);
    CSpawnNode *const pNode = CSpawnManager::Get().FindNearestDespawnNode(vPos, pLeader->_cFaction);
    if (!pNode || !(Distance(pNode->GetStartLocator()->_position, vPos) < 4.0f))
        return false;
    if (pLeader->_pStorage->GetObjectCount(CBaseObject::FLAG) > 0 && pNode->_bScoreZone) {
        if (!pNode->_bDespawnOnScore) {
            pLeader->GetGroupMemberScript()->BeginDespawn(pNode);
            return true;
        }
    } else if (!pNode->_bManualDespawn || !pNode->CoreCanSpawnHere(pLeader)) {
        return false;
    }
    ZeroList<CCore *> coreList;
    pTeam->GetSoldiersDeep(coreList, false);
    for (auto *pMan = coreList.first; pMan; pMan = pMan->next)
        if (CGroupMemberScript *const pScript = pMan->info->GetGroupMemberScript())
            pScript->BeginDespawn(pNode);
    return true;
}

bool CAIManager::SetupAction_Pickup(CAITeamHandle kTeamHandle, CAIManager::ActionData *pData) {
    CAITeam *const pTeam = kTeamHandle.GetAITeam();
    CAITeam *const pOrdered = pData->kBuddyTeam >= 0 ? pTeam->_pBuddyTeams[pData->kBuddyTeam] : pTeam;
    if (!pData->bLiveForm)
        pOrdered->KillActions(true, nullptr, true, false, AER_ABORTED);
    if (!pData->pSoldierCore)
        return false;
    const ZeroVector3 kNowhere(0.0f, 0.0f, 0.0f);
    CAIActionHandle actionH;
    if (pData->Mode == MODE_SPECIAL) {
        if (!pData->bLiveForm)
            SendVO(VOMACROEVENT_DRAG, kNowhere, kTeamHandle, pData->pSoldierCore);
        CAIBuddyTeamDragActionSetup setup(pTeam, pData);
        actionH = CAIResourceManager::Get().AllocAction(static_cast<CAIBuddyTeamDragAction *>(nullptr), &setup);
    } else if (CCASEVACManager::Get()._CASEVACHereList.GetCount() > 0) {
        // The medics are there: they are called to him
        if (!pData->bLiveForm) {
            CCASEVACManager::Get().CallForMedic(pData->pSoldierCore);
            SendVO(VOMACROEVENT_CASEVACHERE, kNowhere, kTeamHandle);
        }
        return true;
    } else {
        if (!pData->bLiveForm)
            SendVO(VOMACROEVENT_PICKUP, kNowhere, kTeamHandle, pData->pSoldierCore);
        CAITeamPickupActionSetup setup(pTeam, pData, false);
        actionH = CAIResourceManager::Get().AllocAction(static_cast<CAITeamPickupAction *>(nullptr), &setup);
    }
    if (!actionH.GetPtr())
        return false;
    if (pData->pStorage)
        *pData->pStorage = actionH;
    else
        pOrdered->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
    return true;
}

bool CAIManager::SetupAction_CASEVAC(CAITeamHandle kTeamHandle, CAIManager::ActionData *pData) {
    CAITeam *pTeam = kTeamHandle.GetAITeam();
    if (pData->kBuddyTeam >= 0)
        pTeam = pTeam->_pBuddyTeams[pData->kBuddyTeam];
    CCASEVAC *const pPlace = CCASEVACManager::Get().Find(pTeam, pData->Target);
    if (!pPlace || (!pData->bLiveForm && !pTeam->KillActions(true, nullptr, true, false, AER_ABORTED)) ||
            pData->pSoldierCore)
        return false;
    CAITeamCASEVACActionSetup setup(*pTeam, pData, pPlace->_id);
    CAIActionHandle actionH =
            CAIResourceManager::Get().AllocAction(static_cast<CAITeamCASEVACAction *>(nullptr), &setup);
    if (!actionH.GetPtr())
        return false;
    if (pData->pStorage)
        *pData->pStorage = actionH;
    else
        pTeam->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
    return true;
}

CAIManager &CAIManager::Get() {
    return fsw::Once([]() -> auto & {
        static CAIManager Manager;
        return Manager;
    });
}

void CAIManager::RemoveOPFORFromUSSoldiersThreatTrackers(CAIActor *pActor) {
    CFactionManager &factions = CFactionManager::Get();
    CFaction *pFaction = factions.GetFaction(factions._crcSinglePlayerFaction);
    if (!pFaction)
        pFaction = factions.GetFaction(CRC("FirstFaction"));
    ZeroList<CCore *> coreList;
    if (CAISquad *const pSquad = GetSquad(pFaction->_crcFactionName))
        pSquad->GetCoreList(coreList);
    for (auto *pNode = coreList.first; pNode; pNode = pNode->next) {
        CAISoldier *const pSoldier = SoldierOf(pNode->info);
        if (!pSoldier)
            continue;
        for (auto *pThreat = pSoldier->_ThreatTracker._pOwner->_ThreatTracker._Threats.first; pThreat; pThreat = pThreat->next) {
            if (pThreat->info._pActor->_pActor == pActor) {
                pThreat->info._bTargetLost = 1;
                pThreat->info._bLostAndGone = 1;
                pThreat->info._TimeLeft = 0.0f;
                break;
            }
        }
    }
}

void CAIManager::GetHumanTargetsInRadius(ZeroList<CCore *> &outList, ZeroVector3 vCenter, float fRadius) {
    const auto Try = [&](CCore *pCore) {
        CAISoldier *const pSoldier = SoldierOf(pCore);
        if (!pSoldier || pSoldier->IsOut() || !pSoldier->_bActive)
            return;
        const ZeroVector3 vPos = pSoldier->GetWorldPos();
        const float x = vPos.x - vCenter.x, y = vPos.y - vCenter.y, z = vPos.z - vCenter.z;
        if (z * z + y * y + x * x < fRadius * fRadius)
            outList.Prepend(pCore);
    };
    for (auto *pNode = _MiscActors.first; pNode; pNode = pNode->next)
        Try(pNode->info);
    for (auto *pSquad = _Squads.first; pSquad; pSquad = pSquad->next)
        for (auto *pTeam = pSquad->info->_Teams.first; pTeam; pTeam = pTeam->next)
            if (CAITeam *const pAITeam = pTeam->info.GetAITeam())
                for (auto *pNode = pAITeam->_Soldiers.first; pNode; pNode = pNode->next)
                    Try(pNode->info);
}

void CAIManager::GetHumanTargetList(ZeroList<CCore *> &outList) {
    for (auto *pNode = _MiscActors.first; pNode; pNode = pNode->next)
        if (SoldierOf(pNode->info))
            outList.Prepend(pNode->info);
    for (auto *pSquad = _Squads.first; pSquad; pSquad = pSquad->next)
        for (auto *pTeam = pSquad->info->_Teams.first; pTeam; pTeam = pTeam->next)
            if (CAITeam *const pAITeam = pTeam->info.GetAITeam())
                for (auto *pNode = pAITeam->_Soldiers.first; pNode; pNode = pNode->next)
                    if (SoldierOf(pNode->info))
                        outList.Prepend(pNode->info);
}

void CAIManager::GetTeamList(ZeroList<CAITeamHandle> &outList) {
    for (auto *pSquad = _Squads.first; pSquad; pSquad = pSquad->next)
        for (auto *pTeam = pSquad->info->_Teams.first; pTeam; pTeam = pTeam->next)
            outList.Prepend(pTeam->info);
}

unsigned int CAIManager::GetTeamList(CAITeamHandle *lpOutList, int bufSize) {
    int iCount = 0;
    for (auto *pSquad = _Squads.first; bufSize > 0 && pSquad; pSquad = pSquad->next)
        for (auto *pTeam = pSquad->info->_Teams.first; pTeam && iCount < bufSize; pTeam = pTeam->next)
            lpOutList[iCount++] = pTeam->info;
    return static_cast<unsigned int>(iCount);
}

unsigned int CAIManager::GetHumanTargetList(CCore **lplpOutList, int bufSize) {
    int iCount = 0;
    for (auto *pNode = _MiscActors.first; pNode && iCount < bufSize; pNode = pNode->next)
        if (SoldierOf(pNode->info))
            lplpOutList[iCount++] = pNode->info;
    for (auto *pSquad = _Squads.first; pSquad; pSquad = pSquad->next)
        for (auto *pTeam = pSquad->info->_Teams.first; pTeam && iCount < bufSize; pTeam = pTeam->next)
            if (CAITeam *const pAITeam = pTeam->info.GetAITeam())
                for (auto *pNode = pAITeam->_Soldiers.first; pNode && iCount < bufSize; pNode = pNode->next)
                    if (SoldierOf(pNode->info))
                        lplpOutList[iCount++] = pNode->info;
    return static_cast<unsigned int>(iCount);
}

// The first one of that name in the list of the function above, or nobody
CCore *CAIManager::FindHumanTarget(CRC Label, int bufSize) {
    const auto Is = [&](CCore *pCore) {
        if (!SoldierOf(pCore))
            return false;
        bufSize--;
        return pCore->_pActor->_Label == Label;
    };
    for (auto *pNode = _MiscActors.first; pNode && bufSize > 0; pNode = pNode->next)
        if (Is(pNode->info))
            return pNode->info;
    for (auto *pSquad = _Squads.first; pSquad; pSquad = pSquad->next)
        for (auto *pTeam = pSquad->info->_Teams.first; pTeam && bufSize > 0; pTeam = pTeam->next)
            if (CAITeam *const pAITeam = pTeam->info.GetAITeam())
                for (auto *pNode = pAITeam->_Soldiers.first; pNode && bufSize > 0; pNode = pNode->next)
                    if (Is(pNode->info))
                        return pNode->info;
    return nullptr;
}

void CAIManager::GetVehicleTargetList(ZeroList<CCore *> &outList) {
    for (auto *pNode = _MiscActors.first; pNode; pNode = pNode->next)
        if (VehicleOf(pNode->info))
            outList.Prepend(pNode->info);
}

unsigned int CAIManager::GetVehicleTargetList(CCore **lplpOutList, int bufSize) {
    int iCount = 0;
    for (auto *pNode = _MiscActors.first; pNode && iCount < bufSize; pNode = pNode->next)
        if (VehicleOf(pNode->info))
            lplpOutList[iCount++] = pNode->info;
    return static_cast<unsigned int>(iCount);
}

unsigned int CAIManager::GetPropTargetList(CCore **lplpOutList, int bufSize) {
    return 0;
}

void CAIManager::GetTargetList(ZeroList<CCore *> &outList) {
    GetHumanTargetList(outList);
    GetVehicleTargetList(outList);
}

void CAIManager::GetActorList(ZeroList<CCore *> &outList) {
    // Soldiers and vehicles are in the list twice, as in the original
    GetTargetList(outList);
    for (auto *pNode = _MiscActors.first; pNode; pNode = pNode->next)
        outList.Prepend(pNode->info);
    for (auto *pSquad = _Squads.first; pSquad; pSquad = pSquad->next)
        for (auto *pTeam = pSquad->info->_Teams.first; pTeam; pTeam = pTeam->next)
            if (CAITeam *const pAITeam = pTeam->info.GetAITeam())
                for (auto *pNode = pAITeam->_Soldiers.first; pNode; pNode = pNode->next)
                    outList.Prepend(pNode->info);
}

unsigned int CAIManager::GetTargetList(CCore **lplpOutList, int bufSize) {
    if (bufSize < 1)
        return 0;
    const unsigned int humans = GetHumanTargetList(lplpOutList, bufSize);
    return humans + GetVehicleTargetList(lplpOutList + humans, bufSize - static_cast<int>(humans));
}

ZeroMsgHandlerResult CAIManager::HandleMsg(MSoldierGPSOrder &Msg, const ZeroMsgInfo &Info) {
    CAISoldier *const pSoldier = Msg._pCore ? SoldierOf(Msg._pCore) : nullptr;
    if (!pSoldier || pSoldier->IsOut() || Msg._pCore->IsSpawningOrDespawning() ||
            CCinematicManager::Get().AreControlsLocked(pSoldier->GetTeam()))
        return CAPTURED_MSGRES;
    if (!Msg._bBegin && !pSoldier->GetMapActionPtr())
        return CAPTURED_MSGRES;
    if (pSoldier->KillActions(true, nullptr, false, false, AER_ABORTED)) {
        if (Msg._bBegin) {
            CAISoldierMapActionSetup setup(*pSoldier);
            Queue<CAISoldierMapAction>(pSoldier, setup, nullptr);
        }
        CCinematicManager::Get().CheckOrderForInterrupt(pSoldier->GetTeam()->GetRoot());
    }
    return CAPTURED_MSGRES;
}

ZeroMsgHandlerResult CAIManager::HandleMsg(MFireOrder &Msg, const ZeroMsgInfo &Info) {
    CAITeam *const pTeam = Msg._TeamHandle.GetAITeam();
    if (!pTeam)
        return PROCESSED_MSGRES;
    CAITeam *pWorkingTeam = Msg._BuddyTeam >= 0 ? pTeam->_pBuddyTeams[Msg._BuddyTeam] : pTeam;
    if (!pWorkingTeam)
        return PROCESSED_MSGRES;
    if (!pWorkingTeam->GetRoot()->_bAllowOrders || CCinematicManager::Get()._bCineractiveMode)
        return CAPTURED_MSGRES;
    // One man of them only fires indoors
    CAISoldier *pIndividual = Msg._pIndividualCore ? SoldierOf(Msg._pIndividualCore) : nullptr;
    if (pIndividual && !(pIndividual->_pCell && pIndividual->_pCell->IsIndoor()))
        pIndividual = nullptr;

    const ZeroVector3 kNowhere(0.0f, 0.0f, 0.0f);
    CAIRulesHelper &kRules = pTeam->GetRulesHelperRoot();
    if (!kRules.CanAcceptFireOrders(false, true, &Msg._SoldierInfo[0]._Direction, &Msg._SoldierInfo[0]._Origin)) {
        // Kept until they can
        kRules._bHaveFireBuffer = true;
        kRules._FireBuffer = Msg;
        SendVO(VOMACROEVENT_FIRESECTORSUPPRESSED, kNowhere, pTeam->FindHandle());
        return PROCESSED_MSGRES;
    }
    if (Msg._BuddyTeam < 0) {
        if (pWorkingTeam->IsPseudoSplit())
            pWorkingTeam->Regroup();
        else if (pWorkingTeam->_bSplit)
            return PROCESSED_MSGRES;
    } else {
        CAITeam *const pRoot = pTeam->GetRoot();
        const bool bWasSplit = pRoot->_bSplit;
        if (bWasSplit && !pRoot->_bBuddiesMoved)
            pRoot->Regroup();
        if (!pRoot->Split(true) && !pRoot->_bSplit)
            pWorkingTeam = pTeam;
        if (!bWasSplit)
            pRoot->_bBuddiesMoved = false;
    }
    if (!pWorkingTeam->GetLeader())
        return PROCESSED_MSGRES;
    bool bHandsFree = false;
    for (auto *n = pWorkingTeam->_Soldiers.GetFirst(); n && !bHandsFree; n = n->next) {
        CSoldier *const pSoldier = SoldierOf(n->info)->_pSoldier->GetSoldier();
        bHandsFree = !pSoldier || !pSoldier->_pCarriedBody;
    }
    if (!bHandsFree) {
        SendVO(VOMACROEVENT_CANNOTOBEY, kNowhere, pTeam->FindHandle());
        return PROCESSED_MSGRES;
    }

    ActionData kActionData;
    kActionData.bLiveForm = false;
    kActionData.bPreferAtomic = false;
    if (pIndividual && pIndividual->_PositionCode == CAICellmap::POS_WINDOW) {
        if (!pWorkingTeam->KillActions(true, nullptr, false, false, AER_ABORTED))
            return PROCESSED_MSGRES;
        kActionData.bHotMove = false;
        kActionData.Target = pIndividual->GetFeetPos();
        kActionData.pEdge = pIndividual->_pCellEdge;
        kActionData.pIndividual = Msg._pIndividualCore;
        kActionData.kBuddyTeam = Msg._BuddyTeam;
        CFireSectorCone kCone;
        kCone._CenterV = Msg._SoldierInfo[0]._Direction;
        kCone._fDotArc = Msg._SoldierInfo[0]._CosineOfArc;
        kCone._Origin = Msg._SoldierInfo[0]._Origin;
        CAITeamCoverWindowActionSetup setup(pTeam, &kActionData, kCone, false, true);
        Queue<CAITeamCoverWindowAction>(pWorkingTeam, setup, nullptr);
        return PROCESSED_MSGRES;
    }
    CAISoldier *const pLeader = pWorkingTeam->GetLeader();
    kActionData.Target = pLeader->GetFeetPos();
    kActionData.pEdge = pLeader->_pCellEdge;
    if (!pLeader->_pVehicle &&
            !CAICellmap::Get().GetEdgeDataNearPoint(kActionData.Target, nullptr, nullptr, nullptr, nullptr, nullptr,
                    nullptr, nullptr, &kActionData.PosCode, nullptr, nullptr))
        return PROCESSED_MSGRES;
    CAITeamAutoFireActionSetup setup(pWorkingTeam, &kActionData, Msg._Type, Msg._SectorsUsage,
            Msg._pCore ? Msg._pCore->GetAISoldier() : nullptr, Msg._SoldierInfo, true, nullptr, true, true);
    setup._bWasSplit = Msg._bTeamSplit;
    CAIActionHandle actionH =
            CAIResourceManager::Get().AllocAction(static_cast<CAITeamAutoFireAction *>(nullptr), &setup);
    if (!actionH.GetPtr()) {
        SendVO(VOMACROEVENT_NEGATIVE, kNowhere, Msg._TeamHandle);
        return PROCESSED_MSGRES;
    }
    pTeam->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
    SendVO(VOMACROEVENT_POINTFIRE, kNowhere, Msg._TeamHandle);
    SendVO(VOMACROEVENT_AFFIRMATIVE, kNowhere, Msg._TeamHandle);
    CCinematicManager::Get().CheckOrderForInterrupt(Msg._TeamHandle.GetAITeam()->GetRoot());
    return PROCESSED_MSGRES;
}

void CAIManager::GroupMove(CAISoldier *pSoldier, ZeroVector3 &vPos) {
    if (!pSoldier || !pSoldier->GetTeam())
        return;
    pSoldier->KillActions(true, nullptr, true, false, AER_ABORTED);
    ZeroVector3 vThreat = pSoldier->GetEyePos(false, false);
    CAIThreatTracker &kTracker = pSoldier->_ThreatTracker;
    // The original takes the chosen threat only where its actor is gone, and then reads through it
    kTracker.ChooseThreat();
    if (CAIThreat *pThreat = kTracker.ForceChooseThreat()) {
        vThreat = pThreat->_pActor->_pActor->GetEyePos(false, false);
    } else {
        for (auto *n = CSpawnManager::Get()._aiActorList.GetFirst(); n; n = n->next) {
            CAIActor *const pActor = n->info;
            if (pActor->IsOut())
                continue;
            // The last one within the distance, not the nearest
            const ZeroVector3 v = pSoldier->GetWorldPos() - pActor->GetWorldPos();
            if (Zero_sqrt(v.x * v.x + v.y * v.y + v.z * v.z) < 9999.0f)
                vThreat = pActor->GetEyePos(false, false);
        }
    }
    CAISoldierTakeCoverActionSetup setup(pSoldier, CAITakeCoverSearchShape(15.0f), false, &vPos, nullptr, COVER_EITHER,
            false, false, true, nullptr, nullptr, false, false, &vThreat, SEARCH_NEUTRAL, false, 0.0f, 0);
    setup._SearchType = static_cast<TSearchType>(6);
    setup._iCustomSearchFlags = 2;
    CAIActionHandle actionH =
            CAIResourceManager::Get().AllocAction(static_cast<CAISoldierTakeCoverAction *>(nullptr), &setup);
    pSoldier->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
    CCore *const pCore = pSoldier->_pCore;
    if (auto *pAction = static_cast<CAISoldierTakeCoverAction *>(actionH.GetPtr())) {
        if (CAISquad *pSquad = pSoldier->GetSquad()) {
            pSquad->_DestMap.Remove(pSoldier);
            pSquad->AddDestination(pSoldier, pAction->_CoverPos);
            pSoldier->_bMoving = true;
        }
        if (pCore->_pCurrentGroup)
            pCore->_pCurrentGroup->_Blackboard.ReportMovement(pCore, pAction->_CoverPos);
    }
    CHumanScript *const pScript = pCore->GetHumanScript();
    if (pScript && pScript->_eController == CEntityScript::CONTROLLER_COMPUTER)
        pScript->PauseAIUntilIdle();
}

ZeroMsgHandlerResult CAIManager::HandleMsg(MCommandOrder &Msg, const ZeroMsgInfo &Info) {
    CAITeam *const pTeam = GetTeamByCRC(Msg._Team, true);
    if (!pTeam || pTeam->IsOut())
        return PROCESSED_MSGRES;
    CAITeam *const pOrdered = Msg._BuddyTeam >= 0 ? pTeam->_pBuddyTeams[Msg._BuddyTeam] : pTeam;
    if (!pOrdered)
        return PROCESSED_MSGRES;
    if (CCinematicManager::Get().AreControlsLocked(pOrdered))
        return CAPTURED_MSGRES;

    ActionData actionData;
    actionData.Target = Msg._Target;
    actionData.bHotMove = Msg._OrderType == MCommandOrder::HOT_MOVE_ORDER_CMDORD;
    actionData.Mode = Msg._OrderType == MCommandOrder::SPECIAL_ORDER_CMDORD ||
                    Msg._OrderType == MCommandOrder::GROUP_MOVE_TO_AREA_CMDORD
            ? MODE_SPECIAL
            : MODE_MOVEMENT;
    actionData.Priority = static_cast<decltype(actionData.Priority)>(1);
    actionData.bLiveForm = false;
    actionData.pSoldierCore = Msg._pDeadOrInjuredCore;
    actionData.bUseFormationDir = Msg._bUseFormationDir;
    actionData.FormationDir = Msg._FormationDir;
    actionData.bCASEVAC = Msg._bCASEVAC;
    if (Msg._bCASEVAC)
        actionData.bAllowSnapping = false;
    actionData.kBuddyTeam = Msg._BuddyTeam;
    actionData.pPriorityTarget = pTeam->_pPriorityTarget;
    actionData.pIndividual = Msg._pIndividualCore;
    CAISoldier *const pLeader = pTeam->GetLeader();
    if (pLeader && pLeader->_ThreatTracker._bUseFavouredArc && !pLeader->_pSoldier->IsMoving()) {
        actionData.MoveFacing = pLeader->_ThreatTracker._FavouredConeDir;
        actionData.bUseMoveFacing = true;
    }

    for (auto *n = pOrdered->_Soldiers.GetFirst(); n; n = n->next)
        if (SoldierOf(n->info) && CAIRSPManager::Get().IsAnyEnemyWithinShortRange(n->info))
            return PROCESSED_MSGRES;

    bool bNoGoZone = false, bCommonCinematic = false, bActivateObject = false, bCinematic = false;
    CRC crcCinematic;
    int cid = 0;
    if (pLeader && !(Msg._pDeadOrInjuredCore && SoldierOf(Msg._pDeadOrInjuredCore))) {
        CMovementCursor &kCursor = MovementCursor();
        bNoGoZone = kCursor.IsTempNoGo(Msg._Target, crcCinematic, bCommonCinematic, pLeader) ||
                kCursor.IsPermNoGo(Msg._Target, crcCinematic, bCommonCinematic, pLeader);
        if (!bNoGoZone) {
            bCinematic = kCursor.IsCinematic(Msg._Target, cid, pLeader);
            kCursor.ActivateManualTriggers(Msg._Target, pLeader);
            if (Msg._UseObjectID != -1 && pOrdered->GetLeader())
                bActivateObject = kCursor.ActivateUseObject(Msg._UseObjectID, Msg._Target, pOrdered->GetLeader());
        }
    }
    CBaseObject *const pObject = bActivateObject
            ? CScriptManager::Get()._pMPGameManager->GetGameplayObject(Msg._UseObjectID)
            : nullptr;
    if (!pObject || pObject->_objectType != CBaseObject::CAP_SPAWN)
        pOrdered->SetWeaponsFreeDeep(Msg._OrderType == MCommandOrder::HOT_MOVE_ORDER_CMDORD);
    if (!bActivateObject && !bNoGoZone && !bCinematic && SetupAction(pTeam->FindHandle(), &actionData)) {
        pTeam->FreeFire();
        if (pTeam->GetSoldierCount(true) == 1 && pTeam->GetLeader()) {
            CHumanScript *const pScript = pTeam->GetLeader()->_pCore->GetHumanScript();
            if (pScript && pScript->_eController == CEntityScript::CONTROLLER_COMPUTER)
                pScript->PauseAIUntilIdle();
        }
        CCinematicManager::Get().CheckOrderForInterrupt(pTeam->GetRoot());
        return PROCESSED_MSGRES;
    }
    MActionSetupFailed msg;
    msg._Team = Msg._Team;
    msg._BuddyTeam = Msg._BuddyTeam;
    msg._bNoGoZone = bNoGoZone;
    msg._crcCinematic = crcCinematic;
    msg._bCommonCinematic = bCommonCinematic;
    msg._CID = cid;
    DispatchMsg(msg, _MsgGroup.GetID(), GetID());
    return PROCESSED_MSGRES;
}

ZeroMsgHandlerResult CAIManager::HandleMsg(MCancelOrder &Msg, const ZeroMsgInfo &Info) {
    CAITeam *const pTeam = GetTeamByCRC(Msg._Team, true);
    if (!pTeam)
        return PROCESSED_MSGRES;
    CAITeam *const pOrdered = Msg._BuddyTeam >= 0 ? pTeam->_pBuddyTeams[Msg._BuddyTeam] : pTeam;
    if (!pOrdered || !pOrdered->GetLeader())
        return PROCESSED_MSGRES;
    if (CCinematicManager::Get().AreControlsLocked(pOrdered))
        return CAPTURED_MSGRES;
    CCore *const pLeader = pOrdered->GetLeader()->_pCore;
    if (pLeader && pLeader->IsSpawningOrDespawning())
        return CAPTURED_MSGRES;
    // One man of them only halts indoors
    CAISoldier *pIndividual = Msg._pIndividualCore ? Msg._pIndividualCore->GetAISoldier() : nullptr;
    if (pIndividual && !(pIndividual->_pCell && pIndividual->_pCell->IsIndoor()))
        pIndividual = nullptr;
    HaltTeam(pOrdered, pIndividual);
    CCinematicManager::Get().CheckOrderForInterrupt(pTeam->GetRoot());
    return PROCESSED_MSGRES;
}

ZeroMsgHandlerResult CAIManager::HandleMsg(MSoldierFireOrder &Msg, const ZeroMsgInfo &Info) {
    CAISoldier *const pSoldier = Msg._pCore ? SoldierOf(Msg._pCore) : nullptr;
    if (!pSoldier || pSoldier->IsOut())
        return PROCESSED_MSGRES;
    const ZeroVector3 kNowhere(0.0f, 0.0f, 0.0f);
    pSoldier->_LazyTime = CAITuning::Get().XP_LAZYTIME;
    if (pSoldier->GetTeam()) {
        CAIRulesHelper &kRules = pSoldier->GetRulesHelperRoot();
        CAITeam *const pTeam = kRules._pParent->GetTeamPtr();
        if ((pTeam && pTeam->FinishingMove()) ||
                (kRules._State != CAIRulesHelper::STATE_NORMAL && kRules._State != CAIRulesHelper::STATE_ENGAGED)) {
            SendVO(VOMACROEVENT_NEGATIVE, kNowhere, pSoldier->GetTeamHandle());
            return PROCESSED_MSGRES;
        }
        if (CCinematicManager::Get().AreControlsLocked(pSoldier->GetTeam()))
            return CAPTURED_MSGRES;
    }
    if (!pSoldier->KillActions(true, nullptr, false, false, AER_ABORTED))
        return PROCESSED_MSGRES;
    if (Msg._OrderType == MSoldierFireOrder::SOLDIER_REORIENT) {
        pSoldier->SetStopFacing(Msg._ReorientFacing);
        pSoldier->_bSelfPreservationLockout = false;
        return PROCESSED_MSGRES;
    }
    if (pSoldier->_Role != CAISoldier::ROLE_TEAMLEADER)
        SendVO(VOMACROEVENT_POINTFIRE, kNowhere, pSoldier->GetTeamHandle(), Msg._pCore);
    float fFocusDot = Msg._FireTargetBox._CosOfAngle;
    const ZeroVector3 target = CAITeamFireAction::GenerateTargetPointFromRay(Msg._FireTargetBox._ReferencePoint,
            Msg._FireTargetBox._Center, nullptr, true, true, 100.0f);
    const bool bGrenade = Msg._OrderType == MSoldierFireOrder::SOLDIER_FIRE_M4203;
    CAISoldierSmartFireActionSetup setup(pSoldier, target, false, false, BT_NORMAL, &fFocusDot, bGrenade, true, true,
            static_cast<TFiring>(bGrenade), false, 0.0f, WEAPON_NONE, true, true, nullptr);
    Queue<CAISoldierSmartFireAction>(pSoldier, setup, nullptr);
    CCinematicManager::Get().CheckOrderForInterrupt(pSoldier->GetTeam()->GetRoot());
    return PROCESSED_MSGRES;
}

ZeroMsgHandlerResult CAIManager::HandleMsg(MGrenadeOrder &Msg, const ZeroMsgInfo &Info) {
    CAITeam *const pTeam = GetTeamByCRC(Msg._NudgeInfo._Team, true);
    if (!pTeam || pTeam->IsOut())
        return PROCESSED_MSGRES;
    CAISoldier *const pSoldier = pTeam->FindSoldierByRole(static_cast<CAISoldier::TRole>(Msg._NudgeInfo._Role), true);
    if (!pSoldier || pSoldier->IsOut())
        return PROCESSED_MSGRES;
    if (CCinematicManager::Get().AreControlsLocked(pTeam))
        return CAPTURED_MSGRES;
    // In the place of what he fires at now
    TAIActionQueueType eQueue = AQT_DEFAULT;
    if (CAIAction *pAction = pSoldier->GetFirePtr(false))
        eQueue = pSoldier->FindAction(pAction);
    CAISoldierGrenadeActionSetup setup(pSoldier, Msg._Direction, &Msg._Origin, &Msg._Target, Msg._HighToss,
            Msg._SideOffset, Msg._GrenadeType);
    CAIActionHandle actionH =
            CAIResourceManager::Get().AllocAction(static_cast<CAISoldierGrenadeAction *>(nullptr), &setup);
    pSoldier->QueueAction(actionH, eQueue, nullptr, true);
    if (!pSoldier->IsLeader()) {
        const ZeroVector3 kNowhere(0.0f, 0.0f, 0.0f);
        SendVO(Msg._GrenadeType == GRENADE_SMOKE ? VOMACROEVENT_THROWSMOKE : VOMACROEVENT_THROWFRAG, kNowhere,
                pSoldier->GetTeamHandle(), pSoldier->_pCore);
        SendVO(VOMACROEVENT_AFFIRMATIVE, kNowhere, pSoldier->GetTeamHandle(), pSoldier->_pCore);
    }
    CCinematicManager::Get().CheckOrderForInterrupt(pTeam->GetRoot());
    return PROCESSED_MSGRES;
}

ZeroMsgHandlerResult CAIManager::HandleMsg(MTakeCoverOrder &Msg, const ZeroMsgInfo &Info) {
    CAITeam *pTeam = GetTeamByCRC(Msg._Team, true);
    if (!pTeam)
        return PROCESSED_MSGRES;
    pTeam = pTeam->GetRoot();
    if (Msg._BuddyTeam >= 0)
        pTeam = pTeam->_pBuddyTeams[Msg._BuddyTeam];
    if (!pTeam)
        return PROCESSED_MSGRES;
    if (!pTeam->GetRoot()->_bAllowOrders || CCinematicManager::Get()._bCineractiveMode)
        return CAPTURED_MSGRES;
    if (Msg._BuddyTeam == -1 && pTeam->_bSplit)
        pTeam->Regroup();
    if (!pTeam->KillActions(true, nullptr, true, false, AER_ABORTED))
        return PROCESSED_MSGRES;
    CAITeamTakeCoverActionSetup coverS(pTeam, false, nullptr, false);
    Queue<CAITeamTakeCoverAction>(pTeam, coverS, nullptr);
    SendVO(VOMACROEVENT_TAKECOVER, ZeroVector3(0.0f, 0.0f, 0.0f), pTeam->FindHandle());
    SendVO(VOMACROEVENT_AFFIRMATIVE, ZeroVector3(0.0f, 0.0f, 0.0f), pTeam->FindHandle());
    CCinematicManager::Get().CheckOrderForInterrupt(pTeam->GetRoot());
    return PROCESSED_MSGRES;
}

ZeroMsgHandlerResult CAIManager::HandleMsg(MTurnInPlaceOrder &Msg, const ZeroMsgInfo &Info) {
    CAITeam *const pTeam = GetTeamByCRC(Msg._Team, true);
    if (!pTeam || pTeam->IsOut() || !pTeam->KillActions(true, nullptr, false, false, AER_ABORTED))
        return PROCESSED_MSGRES;
    if (CCinematicManager::Get().AreControlsLocked(pTeam))
        return CAPTURED_MSGRES;
    CAITeamTurnActionSetup setup(pTeam, Msg._NewDir);
    Queue<CAITeamTurnAction>(pTeam, setup, nullptr);
    SendVO(VOMACROEVENT_AFFIRMATIVE, ZeroVector3(0.0f, 0.0f, 0.0f), pTeam->FindHandle());
    CCinematicManager::Get().CheckOrderForInterrupt(pTeam->GetRoot());
    return PROCESSED_MSGRES;
}

ZeroMsgHandlerResult CAIManager::HandleMsg(MFallbackOrder &Msg, const ZeroMsgInfo &Info) {
    CAITeam *const pTeam = GetTeamByCRC(Msg._Team, true);
    if (pTeam && pTeam->KillActions(true, nullptr, true, false, AER_ABORTED))
        CCinematicManager::Get().CheckOrderForInterrupt(pTeam->GetRoot());
    return PROCESSED_MSGRES;
}

ZeroMsgHandlerResult CAIManager::HandleMsg(MTeamResurrect &Msg, const ZeroMsgInfo &Info) {
    ResurrectTeam(Msg._team);
    return CAPTURED_MSGRES;
}

ZeroMsgHandlerResult CAIManager::HandleMsg(MTeamRespawn &Msg, const ZeroMsgInfo &Info) {
    ResurrectTeamAt(Msg._team, Msg._pos, Msg._dir);
    return CAPTURED_MSGRES;
}

ZeroMsgHandlerResult CAIManager::HandleMsg(MTeamSplitRegroup &Msg, const ZeroMsgInfo &Info) {
    CAITeam *const pTeam = GetTeamByCRC(Msg._team, true);
    if (pTeam && !pTeam->IsOut()) {
        if (Msg._bSplit) {
            if (!pTeam->_bSplit) {
                pTeam->Split(false);
                pTeam->_bBuddiesMoved = 1;
            }
        } else if (pTeam->_bSplit) {
            pTeam->Regroup();
        }
    }
    return PROCESSED_MSGRES;
}

ZeroMsgHandlerResult CAIManager::HandleMsg(MTeamReload &Msg, const ZeroMsgInfo &Info) {
    CAITeam *const pTeam = GetTeamByCRC(Msg._team, true);
    if (!pTeam || !pTeam->KillActions(true, nullptr, false, false, AER_ABORTED))
        return PROCESSED_MSGRES;
    if (pTeam->GetRoot()->_bAllowOrders && !CCinematicManager::Get()._bCineractiveMode) {
        CAITeamReloadActionSetup setup(*pTeam);
        Queue<CAITeamReloadAction>(pTeam, setup, nullptr);
    }
    return CAPTURED_MSGRES;
}

ZeroMsgHandlerResult CAIManager::HandleMsg(MFakeFire &Msg, const ZeroMsgInfo &Info) {
    CAISoldier *const pSoldier = Msg._pCore ? SoldierOf(Msg._pCore) : nullptr;
    if (!pSoldier || pSoldier->IsOut() || pSoldier->_pSoldier->IsMoving())
        return PROCESSED_MSGRES;
    if (CCinematicManager::Get().AreControlsLocked(pSoldier->GetTeam()))
        return CAPTURED_MSGRES;
    bool bSuccess;
    const ZeroVector3 kTarget = CAITeamFireAction::GenerateTargetPointFromRay(pSoldier->GetEyePos(false, false), Msg._Dir, &bSuccess,
            true, false, 100.0f);
    CFireSectorCone kCone;
    kCone._CenterV = Msg._Dir;
    kCone._Origin = pSoldier->GetEyePos(false, true);
    kCone._bActive = 1;
    kCone._fDotArc = CRulesManager::Get().FIRING_SECTORDOT;
    kCone._pCore = Msg._pCore;
    CAICellEdge *pCornerEdge = nullptr;
    bool bFlipped = false;
    ZeroVector3 kCorner;
    if (!CAITeamFireAction::IsCornerFire(pSoldier, kCone, false, &pCornerEdge, &bFlipped, &kCorner, nullptr, nullptr, nullptr, false,
                nullptr, false, 100.0f, false))
        return PROCESSED_MSGRES;
    const CAISoldierFireAction *const pFire = pSoldier->GetFirePtr(false);
    if ((pFire && pFire->_Data._Mode == MODE_CORNER) || !pSoldier->KillActions(true, nullptr, false, false, AER_ABORTED))
        return PROCESSED_MSGRES;
    CAISoldierFireActionSetup fireS(pSoldier, kTarget, MODE_CORNER, pSoldier->GetFeetPos(), false, &bFlipped, 0.0f, &kCorner, false,
            true, false, false, pCornerEdge, CRulesManager::Get().FIRING_SECTORDOT, nullptr, BT_ANY, false, false, false, false, false,
            false, WEAPON_NONE, false, -1, FIRE_NORMAL, false, false, true, false, false, false, false, 1.0f, true, false, 0.0f,
            nullptr, true, nullptr, nullptr, nullptr);
    fireS._bHoldFire = 1;
    Queue<CAISoldierFireAction>(pSoldier, fireS, nullptr);
    return PROCESSED_MSGRES;
}

ZeroMsgHandlerResult CAIManager::HandleMsg(MSoldierPrecisionFire &Msg, const ZeroMsgInfo &Info) {
    const ZeroVector3 kNowhere(0.0f, 0.0f, 0.0f);
    CAISoldier *const pSoldier = Msg._pCore ? SoldierOf(Msg._pCore) : nullptr;
    if (!pSoldier || pSoldier->IsOut())
        return PROCESSED_MSGRES;
    pSoldier->_LazyTime = CAITuning::Get().XP_LAZYTIME;
    CWeapon *const pWeapon = pSoldier->GetWeapon();
    const bool bProjectile = pWeapon && pWeapon->_pParams->projectileType != AMMO_NONE;
    const bool bM203 = bProjectile && pWeapon->_pParams->projectileType == AMMO_M203;
    if (CAITeam *const pTeam = pSoldier->GetTeam()) {
        CAITeam *const pRulesTeam = pSoldier->GetRulesHelperRoot()._pParent->GetTeamPtr();
        if (pTeam->GetMoveFormationActionPtr() || (pRulesTeam && pRulesTeam->FinishingMove())) {
            SendVO(VOMACROEVENT_NEGATIVE, kNowhere, pSoldier->GetTeamHandle());
            return PROCESSED_MSGRES;
        }
        if (CCinematicManager::Get().AreControlsLocked(pTeam))
            return CAPTURED_MSGRES;
    }
    const bool bSuppress = pWeapon && pWeapon->_pParams->bCanSuppress;
    const bool bAirstrike = pWeapon && pWeapon->_pParams->bAirStrike &&
            CAirstrikeChopper::Get().GetNumAirstrikes(pSoldier->_pCore->_cFaction) > 0;
    if (Msg._Type == MSoldierPrecisionFire::ENTER) {
        if (bM203) {
            if (!pSoldier->_pSoldier->GetInventory()->GetCount(AMMO_M203)) {
                if (!pSoldier->IsLeader())
                    SendVO(VOMACROEVENT_NOM203, kNowhere, CAITeamHandle(), pSoldier->_pCore);
                return PROCESSED_MSGRES;
            }
        } else if (pSoldier->_pSoldier->IsOutOfAmmo() && !bAirstrike) {
            SendVO(VOMACROEVENT_AMMOOUT, kNowhere, CAITeamHandle(), pSoldier->_pCore);
            return PROCESSED_MSGRES;
        }
        if (!pSoldier->IsLeader())
            SendVO(bSuppress           ? VOMACROEVENT_SUPPRESSIONFIRE
                            : bM203      ? VOMACROEVENT_GRENADIERFIRE
                            : bAirstrike ? VOMACROEVENT_CALLAIRSTRIKE
                                         : VOMACROEVENT_PRECISIONAIMING,
                    kNowhere, pSoldier->GetTeamHandle());
    }
    const auto CheckForInterrupt = [&] { CCinematicManager::Get().CheckOrderForInterrupt(pSoldier->GetTeam()->GetRoot()); };
    if (Msg._Type < MSoldierPrecisionFire::ENTER || Msg._Type > MSoldierPrecisionFire::CANCEL) {
        CheckForInterrupt();
        return CAPTURED_MSGRES;
    }
    CAISoldierFireAction *const pFire = pSoldier->GetFirePtr(false);
    if (Msg._Type == MSoldierPrecisionFire::CANCEL) {
        if (pFire && pFire->_Data._bPrecision)
            pFire->End(AER_COMPLETED);
        return PROCESSED_MSGRES;
    }
    // What the camera looks at, then what the man hits when he aims there
    bool bSuccess;
    const ZeroVector3 kCamTarget =
            CAITeamFireAction::GenerateTargetPointFromRay(Msg._Origin, Msg._Direction, &bSuccess, true, false, 100.0f);
    const ZeroVector3 kSoldierVector = Normalize(kCamTarget - pSoldier->GetEyePos(false, false));
    const ZeroVector3 kTarget = CAITeamFireAction::GenerateTargetPointFromRay(pSoldier->GetEyePos(false, false), kSoldierVector,
            &bSuccess, true, false, 100.0f);
    if (Distance(kTarget, pSoldier->GetWorldPos()) < 2.0f) {
        SendVO(VOMACROEVENT_CANNOTOBEY, kNowhere, pSoldier->GetTeamHandle());
        return PROCESSED_MSGRES;
    }
    CFireSectorCone kCone;
    kCone._CenterV = Msg._Direction;
    kCone._Origin = Msg._Origin;
    kCone._bActive = 1;
    kCone._fDotArc = Msg._CosineOfCurrentArc;
    kCone._pCore = pSoldier->_pCore;
    CAICellEdge *pCornerEdge = nullptr;
    bool bFlipped = false, bStanding = false;
    ZeroVector3 kCorner(0.0f, 0.0f, 0.0f);
    const bool bCorner = CAITeamFireAction::IsCornerFire(pSoldier, kCone, false, &pCornerEdge, &bFlipped, &kCorner, nullptr, nullptr,
            &bStanding, false, nullptr, false, 100.0f, false);
    if (Msg._Type == MSoldierPrecisionFire::ENTER) {
        TAIActionQueueType eQueue = AQT_DEFAULT;
        if (pFire ? pFire->_Data._bPrecision || (bCorner && pFire->_Data._Mode != MODE_CORNER) : bCorner) {
            SendVO(VOMACROEVENT_CANNOTOBEY, kNowhere, pSoldier->GetTeamHandle());
            return PROCESSED_MSGRES;
        }
        if (pFire)
            eQueue = pSoldier->FindAction(pFire);
        else if (!pSoldier->KillActions(true, nullptr, false, false, AER_ABORTED))
            return PROCESSED_MSGRES;
        const bool bRestsOnCover = pCornerEdge && pCornerEdge->IsLowCover() && pSoldier->GetWeapon()->_pParams->name == CRC("M82A1");
        const bool bShouldStandAtLowCover = !bRestsOnCover &&
                CRulesManager::Get().GetTotalCoverage(pSoldier, nullptr, nullptr, false) != COVERAGE_NONE;
        CAISoldierFireActionSetup fireS(pSoldier, kTarget, bCorner ? MODE_CORNER : MODE_POINT, pSoldier->GetFeetPos(),
                bCorner ? bStanding : bShouldStandAtLowCover, &bFlipped, 0.0f, &kCorner, false, true, false, false, pCornerEdge,
                Msg._CosineOfCurrentArc, nullptr, BT_ANY, false, false, false, false, false, false, WEAPON_NONE, false, -1, FIRE_NORMAL,
                false, false, true, false, false, false, false, 1.0f, true, false, 0.0f, nullptr, true, nullptr, nullptr, nullptr);
        fireS._bAllowGetLOSMovement = 0;
        fireS._bGetLOS = bSuccess;
        fireS._bReturnWhenFinished = bCorner;
        fireS._bFireAtPointOnly = bProjectile;
        fireS._bHoldFire = 1;
        fireS._bLoseCover = 1;
        fireS._bPrecision = 1;
        CAIActionHandle actionH = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierFireAction *>(nullptr), &fireS);
        pSoldier->QueueAction(actionH, eQueue, nullptr, eQueue != AQT_DEFAULT);
    } else {
        if (!pFire || !pFire->_Data._bPrecision || (!bSuccess && !bCorner))
            return PROCESSED_MSGRES;
        if (Msg._Type == MSoldierPrecisionFire::REORIENT) {
            CAISoldierPathAction *const pPath = pSoldier->GetPathActionPtr();
            if (pPath && !pPath->_bFinished)
                pPath->End(AER_ABORTED);
        } else {
            pFire->SetSuppression(bSuppress);
            pFire->SetStopWhenShotsFired(!bSuppress);
            pFire->SetStopWhenClipDone(bSuppress);
        }
        pFire->SetHolding(Msg._Type != MSoldierPrecisionFire::FIRE);
        pFire->_Data._Accuracy = Msg._Accuracy;
        pFire->_Data._FiringMode = bProjectile ? FIRE_SECONDARY : FIRE_NORMAL;
        pFire->SetNewTarget(kTarget, Msg._CosineOfCurrentArc);
    }
    CheckForInterrupt();
    return PROCESSED_MSGRES;
}

ZeroMsgHandlerResult CAIManager::HandleMsg(MPosseOrder &Msg, const ZeroMsgInfo &Info) {
    ZeroVector3 vPos = SoldierOf(Msg._pRecruiter)->GetFeetPos();
    CRecruitment::SetHold(Msg._pRecruiter, Msg._bUsePos ? &Msg._pos : Msg._bHold ? &vPos : nullptr);
    return CAPTURED_MSGRES;
}

void CAIManager::Render() {
    ZeroCamera *const pCamera = ZeroVideo::GetVideo()->_pCamera;
    for (auto *pNode = _MiscActors.first; pNode; pNode = pNode->next)
        if (pNode->info->_pActor)
            pNode->info->_pActor->Render(pCamera);
    for (auto *pNode = _Squads.first; pNode; pNode = pNode->next)
        pNode->info->Render(pCamera);
}

void CAIManager::Resync() {
    // A test of the original's desync handling: the list it walks stays empty
    static bool bCalled = false;
    if (bCalled || CCinematicManager::Get()._bCineractiveMode)
        return;
    bCalled = true;
    ZeroList<CCore *> soldiers;
    GetUSSoldierList(soldiers, false, false);
    int hits = 0;
    for (auto *n = soldiers.GetFirst(); n && hits < 2; n = n->next) {
        CAISoldier *const pSoldier = SoldierOf(n->info);
        if (!pSoldier || pSoldier->IsOut() || !pSoldier->GetTeam())
            continue;
        CWeapon::BulletHit(pSoldier, nullptr, nullptr, 7, nullptr, DAMAGE_ST_BULLET);
        hits++;
    }
}

void CAIManager::TrackObjectDeleted(ZeroObject *pObject) {
    ZeroList<CCore *> kSoldiers;
    GetHumanTargetList(kSoldiers);
    for (auto *pNode = kSoldiers.first; pNode; pNode = pNode->next) {
        CAISoldier *const pSoldier = SoldierOf(pNode->info);
        if (pSoldier && !pSoldier->IsOut() && pSoldier->_Scanner._pTrackObject == pObject)
            pSoldier->_Scanner._pTrackObject = nullptr;
    }
}

void CAIManager::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    _teamHandleManager.LoadSave(pStream, pass);
    CAIResourceManager::Get().LoadSave(pStream, pass);
    if (pass == LSP_LINK_LOAD)
        _MiscActors.RemoveAll();
    LoadSave_PtrList(_MiscActors, pStream, pass);
}

void CAIManager::DrawVisibleOnly(bool bVisibleOnly) {
    g_bDrawVisibleOnly = bVisibleOnly;
    if (bVisibleOnly)
        return;
    ZeroList<CCore *> soldiers;
    GetHumanTargetList(soldiers);
    for (auto *pNode = soldiers.first; pNode; pNode = pNode->next) {
        CAISoldier *const pSoldier = SoldierOf(pNode->info);
        if (pSoldier && !pSoldier->IsDead() && !pSoldier->IsKOd() && !pSoldier->_bSecure)
            pSoldier->_pSoldier->SetHidden(false);
    }
}

uint32_t CAIManager::HashState() {
    uint32_t uHash = static_cast<uint32_t>(_MiscActors.GetCount()), uLast = uHash;
    for (auto *pNode = _MiscActors.first; pNode; pNode = pNode->next) {
        if (pNode->info->_pActor)
            uLast = pNode->info->_pActor->HashState();
        uHash ^= uLast;
    }
    for (auto *pNode = _Squads.first; pNode; pNode = pNode->next)
        uHash ^= pNode->info->HashState();
    return CRagdoll::HashRagdollBones() ^ uHash;
}

void CAIManager::AddMiscActor(CCore *pCore) {
    _MiscActors.Prepend(pCore);  // inlined
}

ZeroList<CCore *> *CAIManager::GetMiscActors() {
    return &_MiscActors;  // inlined
}

ZeroList<CAISquad *> *CAIManager::GetSquads() {
    return &_Squads;  // inlined
}

void CAIManager::GetPropTargetList(ZeroList<CCore *> &outList) {

}

CAILiveFormation &CAIManager::GetLiveFormation() {
    return _LiveFormation;  // inlined
}

ZeroList<CAIDynamicCell *> *CAIManager::GetMovingDynamicCells() {
    return &_movingDynamicCells;  // inlined
}

void CAIManager::GetUSSoldierList(ZeroList<CCore *> &outList, bool bIncludeNPCs, bool bIncludeMedics) {

}

ZeroMsgGroup &CAIManager::GetMsgGroup() {
    return _MsgGroup;  // inlined
}

TMovePosture CAIManager::SetupAction_ChooseTravelPosture(CAITeamHandle, CAIManager::ActionData *) {
    UNPORTED_RETURN("CAIManager::SetupAction_ChooseTravelPosture", TMovePosture);  // inlined
}

ZeroVector3 CAIManager::SetupAction_ChooseTravelFacing(CAISoldier *, CAIManager::ActionData *, const ZeroVector3 &) {
    UNPORTED_RETURN("CAIManager::SetupAction_ChooseTravelFacing", ZeroVector3);  // inlined
}

CAIManager::ActionData::ActionData() {
    Mode = MODE_MOVEMENT;
    DistCode = DISTANCE_SHORT;
    Priority = PRIORITY_HIGH;
    PosCode = CAICellmap::POS_OPEN;
    pEdge = nullptr;
    pOtherEdge = nullptr;
    bHiV = false;
    pSoldierCore = nullptr;
    kBuddyTeam = -1;
    pPriorityTarget = nullptr;
    pIndividual = nullptr;
    pStorage = nullptr;
    Flags = 0;
    bAllowSwapping = 1;
    bAllowSnapping = 1;
}

ZeroID CAIManager::GetID() {
    return _zID;
}

}  // namespace fswth
