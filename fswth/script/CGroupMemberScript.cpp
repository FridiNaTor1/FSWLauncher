#include "fswth/script/CGroupMemberScript.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAISquad.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/threat/CAIThreat.h"
#include "fswth/ai/vo/CAIVOManager.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/gameobject/GameObjectFactory.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_misc/HUDFacade.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/main/Constants.h"
#include "fswth/managers/CRulesCache.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/unported.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/CCivilianScript.h"
#include "fswth/script/CGroupBlackboard.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CGroupOrder.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/triggers/CBusyTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/script/triggers/CTimerTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CSoldierCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

// Runs there and stands.
static void QueueRun(CAIActor *pActor, const ZeroVector3 &vTo, const ZeroVector3 &vFinalDir) {
    CAISoldierPathActionSetup setup(*static_cast<CAISoldier *>(pActor), vTo, vFinalDir, MOVE_RUN, IDLE_STD, false, nullptr,
            nullptr, false, false, false, false, false, false, nullptr, 0.0f);
    CAIActionHandle moveActionH =
            CAIResourceManager::Get().AllocAction(static_cast<CAISoldierPathAction *>(nullptr), &setup);
    pActor->QueueAction(moveActionH, AQT_DEFAULT, nullptr, false);
}

// The coverage counts the man as covered from somewhere at all.
static bool HasCover(TCoverage coverage) {
    return coverage != COVERAGE_NONE && coverage != COVERAGE_PRONE;
}

[[maybe_unused]] static CObjectFactoryT<CScript,CScriptDescriptor,CGroupMemberScript> g_CGroupMemberScript("CGroupMemberScript");
CRC CGroupMemberScript::crcOnPreDespawn = RegisterScriptAction<CGroupMemberScript>(&CGroupMemberScript::OnPreDespawn, CRC("CGroupMemberScript::OnPreDespawn"));
CRC CGroupMemberScript::crcOnDespawn = RegisterScriptAction<CGroupMemberScript>(&CGroupMemberScript::OnDespawn,
        CRC("CGroupMemberScript::OnDespawn"));
CRC CGroupMemberScript::crcOnCaptureNode = RegisterScriptAction<CGroupMemberScript>(&CGroupMemberScript::OnCaptureNode, CRC("CGroupMemberScript::OnCaptureNode"));
CRC CGroupMemberScript::crcOnSpawn = RegisterScriptAction<CGroupMemberScript>(&CGroupMemberScript::OnSpawn,
        CRC("CGroupMemberScript::OnSpawn"));
CRC CGroupMemberScript::crcOnDoneScoring = RegisterScriptAction<CGroupMemberScript>(&CGroupMemberScript::OnDoneScoring, CRC("CGroupMemberScript::OnDoneScoring"));
CRC CGroupMemberScript::crcOnDoneCapturing = RegisterScriptAction<CGroupMemberScript>(&CGroupMemberScript::OnDoneCapturing, CRC("CGroupMemberScript::OnDoneCapturing"));

CGroupMemberScript::CGroupMemberScript() {
    _vDestination.x = 0.0f;
    _vDestination.y = 0.0f;
    _bIsOfficer = false;
    _bIsSpawning = false;
    _bIsDespawning = false;
    _bIsPreDespawning = false;
    _pSpawnNode = nullptr;
    _bPlaySpawnedVO = false;
    _eController = CONTROLLER_COMPUTER;
    _vDestination.z = -1000.0f;
}

CRC CGroupMemberScript::GetAutoFireteamCRC() {
    if (CGroup *pGroup = GetGroup(); pGroup && pGroup->_bFireteam)
        return pGroup->_crcGroupName;
    return GetSoloFireteamCRC();
}

void CGroupMemberScript::SetFireteam(CRC fireteamName, bool) {
    if (GetCivilianScript() || _pActor->IsOut())
        return;
    CSoldierCore *pCore = static_cast<CSoldierCore *>(GetCore());
    CAISoldier *pSoldier = GetSoldierPtr();
    if (pSoldier->GetTeam()) {
        CAITeam *pOrgTeam = pSoldier->GetTeam()->GetRoot();
        const bool bWasSplit = pOrgTeam->_bSplit;
        if (bWasSplit)
            pOrgTeam->Regroup();
        pSoldier->_pSoldier->GetSoldier()->RemoveInventory(pCore);
        pSoldier->GetTeam()->RemoveSoldier(pSoldier, true, false, false);
        if (bWasSplit)
            pOrgTeam->Split(false);
    }
    bool bWasSplit = false;
    CAITeam *pTeam = CAIManager::Get().GetTeamByCRC(fireteamName, true);
    if (pTeam && pTeam->GetRoot()) {
        pTeam = pTeam->GetRoot();
        bWasSplit = pTeam->_bSplit;
        if (bWasSplit)
            pTeam->Regroup();
    }
    pSoldier->_Role = static_cast<CAISoldier::TRole>(pCore->_iRole);
    if (CGroup *pGroup = GetGroup(); pGroup && pGroup->_bFireteam) {
        CAIManager::Get().AddSoldier(pSoldier, fireteamName, true, false, true, true);
        static_cast<CAISoldier *>(_pActor)->_bSelfPreservationLockout = false;
    } else {
        CAIManager::Get().AddSoldier(pSoldier, fireteamName, true, false, false, false);
        static_cast<CAISoldier *>(_pActor)->_bSelfPreservationLockout = true;
    }
    if (pSoldier->GetTeam())
        pSoldier->_pSoldier->GetSoldier()->AddInventory(pCore);
    if (bWasSplit)
        pTeam->Split(false);
}

CRC CGroupMemberScript::GetSoloFireteamCRC() {
    return CRC(CalcLowerCRC("_FT", id.crc));
}

void CGroupMemberScript::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CNPCScript::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE:
        pStream->WriteBit(_pSpawnNode != nullptr);
        if (_pSpawnNode)
            pStream->WriteBits(_pSpawnNode->_pPath->_crcName.crc, 32);
        break;
    case LSP_LINK_LOAD:
        if (pStream->ReadBit())
            _pSpawnNode = CSpawnManager::Get().FindSpawnNode(pStream->ReadCRC());
        break;
    case LSP_SAVE:
        pStream->WriteVector3(_vDestination);
        pStream->WriteCRC(_crcParentEncounter);
        pStream->WriteCRC(_crcParentFaction);
        pStream->WriteBit(_bIsPreDespawning);
        pStream->WriteBit(_bIsDespawning);
        pStream->WriteBit(_bIsSpawning);
        pStream->WriteBit(_bIsOfficer);
        pStream->WriteBit(_bPlaySpawnedVO);
        break;
    case LSP_LOAD:
        _vDestination = pStream->ReadVector3();
        _crcParentEncounter = pStream->ReadCRC();
        _crcParentFaction = pStream->ReadCRC();
        _bIsPreDespawning = pStream->ReadBit();
        _bIsDespawning = pStream->ReadBit();
        _bIsSpawning = pStream->ReadBit();
        _bIsOfficer = pStream->ReadBit();
        _bPlaySpawnedVO = pStream->ReadBit();
        if (!_bIsSpawning)
            HUDFacade::SoldierSpawned(GetCore(), false);
        break;
    default:
        break;
    }
}

void CGroupMemberScript::Kill() {
    KillAllScriptActions(this);
    if (!_pActor)
        return;
    KillAIActions();
    _bDead = true;
    GetSoldierPtr()->SetDamageState(DMG_DEAD, nullptr, true, DAMAGE_ST_UNKNOWN);
    _pActor->KillActions(true, nullptr, true, false, AER_ABORTED);
    _pActor->CAIActor::Update(0.0f);
    _pActor->_bActive = false;
    SetActive(false);
}

CGroupOrder CGroupMemberScript::GetCurrentOrder() {
    return GetCore()->_currentOrder;
}

bool CGroupMemberScript::OnMemberDown() {
    return MemberDown();
}

bool CGroupMemberScript::OnPreDespawn() {
    return PreDespawn();
}

bool CGroupMemberScript::OnDespawn() {
    return Despawn();
}

bool CGroupMemberScript::OnSpawn() {
    return Spawn();
}

bool CGroupMemberScript::AtMissionArea() {
    if (!GetCurrentOrder()._bUseSearchArea)
        return false;
    const ZeroVector3 vPos = GetPosition();
    return GetCurrentOrder()._searchArea.PointInBox(vPos);
}

bool CGroupMemberScript::MemberDown() {
    return false;
}

void CGroupMemberScript::BeginSpawn(CLocator *pSpawnLocator, CLocator *pLocator, bool bReplacement, bool bPlayVO) {
    KillAllScriptActions(this);
    KillAIActions();
    KillTeamAIActions();
    _bPlaySpawnedVO = bPlayVO;
    const ZeroVector3 vSpawnDestination = pLocator->_position;
    const ZeroVector3 vSpawnDirection = pLocator->_direction;
    ClearSpawningFlags();
    _bIsSpawning = true;
    const ZeroVector3 vPos = _pActor->GetFeetPos();
    const float dx = vPos.x - vSpawnDestination.x;
    const float dz = vPos.z - vSpawnDestination.z;
    if (Zero_sqrt(dx * dx + dz * dz) <= 0.1f)
        static_cast<CAISoldier *>(_pActor)->_pSoldier->SetOrientation(vSpawnDirection);
    else
        QueueRun(_pActor, vSpawnDestination, vSpawnDirection);
    CTrigger tBusy = CBusyTrigger::CreateTrigger(GetCore(), false);
    CreateScriptAction(this, crcOnSpawn, !tBusy, 0.0f);
    CAISoldier *pSoldier = GetSoldierPtr();
    CScoreManager::s_pMe->Increment(0x16, pSoldier ? pSoldier->_pCore->_cFaction : CRC(), 1);
}

bool CGroupMemberScript::Spawn() {
    SetFireteam(GetAutoFireteamCRC(), false);
    _bIsSpawning = false;
    SetController(CONTROLLER_COMPUTER);
    HUDFacade::SoldierSpawned(GetCore(), false);
    if (_bPlaySpawnedVO) {
        MVOMacroEvent vo;
        vo._Type = VOMACROEVENT_JUSTSPAWNED;
        vo._pSoldier = GetCore();
        SendMsg(vo, CAIVOManager::Get().GetID(), CAIManager::Get().GetID());
        _bPlaySpawnedVO = false;
    }
    return false;
}

void CGroupMemberScript::BeginDespawn() {
    if (!_pActor || !IsActive() || IsDead() || _bIsDespawning)
        return;
    _pSpawnNode = CSpawnManager::Get().FindNearestDespawnNode(GetPosition(), _pActor->_pCore->_cFaction);
    if (_pSpawnNode)
        BeginDespawn(_pSpawnNode);
}

void CGroupMemberScript::BeginDespawn(CSpawnNode *pNode) {
    if (!_pActor || !IsActive() || IsDead() || _bIsDespawning)
        return;
    _pSpawnNode = pNode;
    if (!pNode)
        return;
    SetFireteam(GetSoloFireteamCRC(), false);
    _bIsPreDespawning = true;
    ChangeBehavior(nullptr);
    if (GetCivilianScript())
        GetCivilianScript()->SetBehavior(nullptr);
    KillAIActions();
    KillTeamAIActions();
    KillAllScriptActions(this);
    PauseAI();
    _bIsPreDespawning = true;
    const ZeroVector3 vDespawnPoint = _pSpawnNode->GetEndLocator(0)->_position;
    ZeroVector3 vFinalDir = _pSpawnNode->_pPath->GetLocator(0)->_position - vDespawnPoint;
    vFinalDir.y = 0.0f;
    vFinalDir.Normalize();
    QueueRun(_pActor, vDespawnPoint, vFinalDir);
    CTrigger busy = CBusyTrigger::CreateTrigger(GetCore(), true);
    CreateScriptAction(this, crcOnPreDespawn, !busy, 0.0f);
}

void CGroupMemberScript::InstantDespawn() {
    if (GetCivilianScript())
        PauseAI();
    _bIsDespawning = true;
}

bool CGroupMemberScript::PreDespawn() {
    if (!IsActive()) {
        ClearSpawningFlags();
        return false;
    }
    _bIsDespawning = true;
    local_players::ForEach([&] {
        if (CHUDCmd::Get()._pViewedCore == GetCore()) {
            CHUDCmd::Get().SetViewedCore(nullptr, false, true, true, false);
            g_HUD->ShowTeamDestroyedMessage(HUD_TEAM_DEATH_REINFORCEMENTS);
        }
    });
    KillAIActions();
    KillTeamAIActions();
    KillAllScriptActions(this);
    if (_pSpawnNode)
        QueueRun(_pActor, _pSpawnNode->_pPath->GetLocator(0)->_position, ZeroVector3(0.0f, 0.0f, 1.0f));
    CTrigger busy = CBusyTrigger::CreateTrigger(GetCore(), true);
    CreateScriptAction(this, crcOnDespawn, !busy, 0.0f);
    return false;
}

bool CGroupMemberScript::Despawn() {
    if (IsActive()) {
        if (_pSpawnNode && !_pSpawnNode->CoreDespawningHere(_pActor->_pCore)) {
            KillAllScriptActions(this);
            KillAIActions();
            KillTeamAIActions();
            CreateScriptAction(this, crcOnDoneScoring, CTimerTrigger::CreateTrigger(5.0f, false, true, false), 0.0f);
            return false;
        }
        CSpawnManager::Get().DespawnCore(GetCore());
        Kill();
        _pSpawnNode = nullptr;
    }
    ClearSpawningFlags();
    return false;
}

void CGroupMemberScript::BeginCaptureNode(CSpawnNode *pNode) {
    if (!pNode)
        return;
    // The camera stays with the team when the man it follows leaves it.
    CAITeamHandle hTeam;
    bool bChangeView[local_players::kMax] = {};
    local_players::ForEach([&] {
        CCore *pViewedCore = CHUDCmd::Get()._pViewedCore;
        if (pViewedCore && GetCore() && pViewedCore->GetAISoldier() && GetCore()->GetAISoldier() &&
                pViewedCore->GetAISoldier()->GetTeam() == GetCore()->GetAISoldier()->GetTeam()) {
            if (GetCore()->GetAISoldier()->GetTeam()->GetRoot()->GetSoldierCount(true) > 1)
                hTeam = GetCore()->GetAISoldier()->GetTeamHandle();
            bChangeView[local_players::Current()] = true;
        }
    });
    SetFireteam(GetSoloFireteamCRC(), false);
    local_players::ForEach([&] {
        if (!bChangeView[local_players::Current()])
            return;
        CAITeam *pTeam = hTeam.GetAITeam();
        CAISoldier *pLeader = pTeam && pTeam->_pLeaderAI ? pTeam->GetLeader() : nullptr;
        CHUDCmd::Get().SetViewedCore(pLeader ? pLeader->_pCore : nullptr, false, true, true, false);
    });
    _pSpawnNode = pNode;
    KillAIActions();
    KillTeamAIActions();
    KillAllScriptActions(this);
    PauseAI();
    _bIsDespawning = true;
    _bIsPreDespawning = true;
    CPath *pPath = _pSpawnNode->_pPath;
    const ZeroVector3 vDespawnPoint = pPath->GetLocator(pPath->GetNbLocators() == 1 ? 0 : 1)->_position;
    ZeroVector3 vFinalDir = pPath->GetLocator(0)->_position - vDespawnPoint;
    vFinalDir.y = 0.0f;
    vFinalDir.Normalize();
    QueueRun(_pActor, vDespawnPoint, vFinalDir);
    CTrigger busy = CBusyTrigger::CreateTrigger(GetCore(), true);
    CreateScriptAction(this, crcOnCaptureNode, !busy, 0.0f);
}

bool CGroupMemberScript::OnCaptureNode() {
    if (!IsActive()) {
        ClearSpawningFlags();
        return false;
    }
    _bIsDespawning = true;
    KillAIActions();
    KillTeamAIActions();
    KillAllScriptActions(this);
    _bIsDespawning = true;
    QueueRun(_pActor, _pSpawnNode->_pPath->GetLocator(0)->_position, ZeroVector3(0.0f, 0.0f, 1.0f));
    CTrigger busy = CBusyTrigger::CreateTrigger(GetCore(), true);
    CreateScriptAction(this, crcOnDoneCapturing, !busy, 5.0f);
    ClearSpawningFlags();
    _bIsDespawning = true;
    return false;
}

bool CGroupMemberScript::OnDoneCapturing() {
    MVOMacroEvent vo;
    vo._Type = VOMACROEVENT_CAPTUREDCUBBY;
    vo._pSoldier = GetCore();
    SendMsg(vo, CAIVOManager::Get().GetID(), CAIManager::Get().GetID());
    _pSpawnNode->CapturedByFaction(GetCore()->_cFaction);
    const CRC crcTrigger = _pSpawnNode->_cNodeCapturedTrigger;
    if (crcTrigger.crc && !(crcTrigger == NO_VALUE))
        CManualTrigger::SetManualTrigger(crcTrigger, true, CRC());
    OnDoneScoring();
    return false;
}

bool CGroupMemberScript::OnDoneScoring() {
    if (_pSpawnNode) {
        KillAIActions();
        KillTeamAIActions();
        KillAllScriptActions(this);
        QueueRun(_pActor, _pSpawnNode->GetOpenEndLocator(GetCore(), -1)->_position, ZeroVector3(0.0f, 0.0f, 1.0f));
        CTrigger busy = CBusyTrigger::CreateTrigger(GetCore(), true);
        CreateScriptAction(this, crcOnSpawn, !busy, 0.0f);
    }
    _pSpawnNode = nullptr;
    ClearSpawningFlags();
    _bIsSpawning = true;
    return false;
}

void CGroupMemberScript::SetParentFaction(CRC crcFaction) {
    _crcParentFaction = crcFaction;
}

CRC CGroupMemberScript::GetParentFaction() {
    return _crcParentFaction;
}

CRC CGroupMemberScript::GetGroupName() {
    CGroup *pGroup = GetGroup();
    return pGroup ? pGroup->_crcGroupName : CRC();
}

CGroup *CGroupMemberScript::GetGroup() {
    CCore *pCore = GetCore();
    return pCore && pCore->_coreState == CCore::CSTATE_ACTIVE ? pCore->_pCurrentGroup : nullptr;
}

bool CGroupMemberScript::IsActive() {
    return _IsActive && !IsDead() && _pActor;
}

bool CGroupMemberScript::PositionClean(const ZeroVector3 &vPos) {
    for (auto *pNode = _pActor->_ThreatTracker._Threats.first; pNode; pNode = pNode->next) {
        CAIActor *pThreat = pNode->info._pActor->_pActor;
        if (pThreat && !HasCover(CRulesManager::Get().GetCoverageByPos(vPos, pThreat->GetFeetPos(), nullptr, nullptr, false,
                               false)))
            return false;
    }
    return true;
}

bool CGroupMemberScript::PositionClear(const ZeroVector3 &vPos) {
    CAISoldier *pSoldier = GetSoldierPtr();
    if (pSoldier && pSoldier->GetSquad()) {
        CAISquad *pSquad = pSoldier->GetSquad();
        if (pSquad->DestinationTaken(pSoldier, vPos, 0.9f) || pSquad->LocationTaken(pSoldier, vPos))
            return false;
    }
    if (QG_PositionTaken(vPos, 0.9f))
        return false;
    if (CGroup *pGroup = GetGroup()) {
        ZeroList<CGroupMessage> msgsOut;
        for (auto *pNode = pGroup->_Blackboard._messageList.first; pNode; pNode = pNode->next)
            if (pNode->info._messageType == CGroupMessage::GM_MOVING)
                msgsOut.Append(pNode->info);
        for (auto *pNode = msgsOut.first; pNode; pNode = pNode->next) {
            const CGroupMessage &msg = pNode->info;
            const float dx = msg._vTargetPosition.x - vPos.x;
            const float dz = msg._vTargetPosition.z - vPos.z;
            if (!(Zero_sqrt(dx * dx + dz * dz) < 0.9f) || msg._pSender == _pActor->_pCore)
                continue;
            CAISoldier *pSender = msg._pSender->_pActor ? msg._pSender->_pActor->GetSoldierPtr() : nullptr;
            if (!pSender)
                continue;
            if (pSender->_bMoving || ZeroTime::GetSimTime().GetTime() - msg._fMessageTime < 1.0f)
                return false;
        }
    }
    return !PositionIsInLDR(vPos);
}

bool CGroupMemberScript::PositionNaked(const ZeroVector3 &vPos) {
    const float fGutsNeeded = _pActor->CalcGuts(_pActor->GetFeetPos(), vPos);
    return GetGutsFactor() >= fGutsNeeded;
}

bool CGroupMemberScript::PositionFlanksTarget(const ZeroVector3 &vPos, CAISoldier *pTarget) {
    // The name says the opposite: a place the target has cover from is the one that counts.
    return pTarget && HasCover(CRulesManager::Get().GetCoverageByPos(pTarget->GetFeetPos(), vPos, pTarget, nullptr, false,
                              false));
}

bool CGroupMemberScript::PositionIsInLDR(const ZeroVector3 &vPosition) {
    if (!_pActor)
        return false;
    for (auto *pNode = CSpawnManager::Get()._aiActorList.first; pNode; pNode = pNode->next) {
        CAIActor *pActor = pNode->info;
        if (!pActor->IsOut() && pActor->IsHostileTo(*_pActor) &&
                CRulesManager::Get().WithinShortRange(pActor->GetFeetPos(), vPosition))
            return true;
    }
    return false;
}

bool CGroupMemberScript::PositionIsFiringPos(const ZeroVector3 &vPos, const ZeroVector3 &vTarget) {
    CAISoldier *pSoldier = GetSoldierPtr();
    ZeroVector3 checkPos = vPos;
    CCoverZone *pZone = nullptr;
    const bool bHaveCover =
            CRulesManager::Get().GetCoverageByPos(vPos, vTarget, pSoldier, &pZone, false, false) > COVERAGE_NONE;
    CAICellEdge *pEdge = nullptr;
    if (pZone) {
        pEdge = pZone->GetEdge(_pActor->GetFeetPos());
        if (!pEdge)
            return false;
    }
    // Behind high cover the shot is the one around its corner.
    if (bHaveCover && !(pEdge && pEdge->IsLowerCoverOrWindow())) {
        const float dx = vPos.x - pEdge->_v2.x;
        const float dz = vPos.z - pEdge->_v2.z;
        const bool bHighVertex = 0.8f >= (dx > 0.0f ? dx : 0.0f - dx) && 0.8f >= (dz > 0.0f ? dz : 0.0f - dz);
        if (!bHighVertex) {
            const ZeroVector3 d = vPos - pEdge->_v1;
            if (Zero_sqrt(d.z * d.z + d.x * d.x + d.y * d.y) > 0.8f)
                return false;
        }
        const ZeroVector3 toTarget = Normalize(vTarget - vPos);
        const ZeroVector3 normal = pEdge->GetNormal();
        if (normal.y * toTarget.y + normal.z * toTarget.z + normal.x * toTarget.x > CAITuning::Get().CORNERFIRE_THRESHDOT)
            return false;
        CAICellmap::TPosCode posCode = CAICellmap::POS_OPEN;
        CAICellmap::Get().GetEdgeDataNearPoint(vPos, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &posCode,
                nullptr, nullptr);
        if (posCode != CAICellmap::POS_CORNER)
            return false;
        checkPos = CAISoldierFireAction::ComputeHighVisibilityCornerPos(bHighVertex ? pEdge->_v2 : pEdge->_v1, pEdge);
    }
    return pSoldier->HaveSafeShotAt(vTarget, &checkPos, false, nullptr);
}

bool CGroupMemberScript::PositionSafeFromTank(const ZeroVector3 &vPos) {
    for (auto *pNode = _pActor->_ThreatTracker._Threats.first; pNode; pNode = pNode->next) {
        CAIActor *pThreat = pNode->info._pActor->_pActor;
        CAIVehicle *pAIVehicle = pThreat->GetVehiclePtr();
        if (!pAIVehicle || pAIVehicle->IsOut() || !pThreat->IsHostileTo(*_pActor) || !pAIVehicle->GetVehicle()->_pTurret)
            continue;
        const ZeroVector3 vAimDirection = pAIVehicle->GetVehicle()->GetScanVector();
        ZeroVector3 vAngleOff = vPos - pAIVehicle->GetVehicle()->GetTurretPos();
        vAngleOff.Normalize();
        // Only the first tank decides.
        return vAimDirection.z * vAngleOff.z + vAimDirection.y * vAngleOff.y + vAngleOff.x * vAimDirection.x < 0.93f;
    }
    return true;
}

bool CGroupMemberScript::PositionInOrderArea(const ZeroVector3 &vPos) {
    return !GetCurrentOrder()._bUseSearchArea || GetCurrentOrder()._searchArea.PointInBox(vPos);
}

int CGroupMemberScript::QG_SizeOfGroup() {
    CGroup *pGroup = GetGroup();
    return pGroup ? pGroup->_memberList.count : 1;
}

int CGroupMemberScript::QG_GetUnitCountAtLocation(const ZeroVector3 &vPosition) {
    CGroup *pGroup = GetGroup();
    return pGroup ? pGroup->GetUnitCountAtLocation(vPosition) : 0;
}

int CGroupMemberScript::QG_UnitsCloserToPosition(const ZeroVector3 &vPosition) {
    CGroup *pGroup = GetGroup();
    return pGroup ? pGroup->UnitsCloserToPosition(GetCore(), vPosition) : 0;
}

int CGroupMemberScript::QG_UnitsFurtherFromPosition(const ZeroVector3 &vPosition) {
    CGroup *pGroup = GetGroup();
    return pGroup ? pGroup->UnitsFurtherFromPosition(GetCore(), vPosition) : 0;
}

int CGroupMemberScript::QG_UnitsMoving() {
    CGroup *pGroup = GetGroup();
    return pGroup ? pGroup->UnitsMoving() : 0;
}

ZeroVector3 CGroupMemberScript::QG_GetAveragePosition() {
    CGroup *pGroup = GetGroup();
    return pGroup ? pGroup->GetAveragePosition() : GetPosition();
}

CAIActor *CGroupMemberScript::QG_GetGroupThreat() {
    CGroup *pGroup = GetGroup();
    return pGroup ? pGroup->GetGroupTarget(GetCore()) : nullptr;
}

bool CGroupMemberScript::QG_PositionTaken(ZeroVector3 vPosition, float fSearchRadius) {
    CGroup *pGroup = GetGroup();
    return pGroup && pGroup->PositionTaken(GetCore(), vPosition, fSearchRadius);
}

bool CGroupMemberScript::QG_OfficerPresent() {
    CGroup *pGroup = GetGroup();
    return pGroup && pGroup->OfficerPresent();
}

bool CGroupMemberScript::CheckCoverPosition(const ZeroVector3 &vPosition, int iFlags) {
    CAIThreat *pThreat = _pActor->_ThreatTracker.ForceChooseThreat();
    CAISoldier *pTarget =
            pThreat && pThreat->_pActor->_pActor ? pThreat->_pActor->_pActor->GetSoldierPtr() : nullptr;
    if ((iFlags & 1) && !PositionClean(vPosition))
        return false;
    if ((iFlags & 2) && !PositionClear(vPosition))
        return false;
    if ((iFlags & 4) && !PositionNaked(vPosition))
        return false;
    if ((iFlags & 0x10) && pTarget && !PositionFlanksTarget(vPosition, pTarget))
        return false;
    if ((iFlags & 0x20) && pTarget && !PositionIsFiringPos(vPosition, pTarget->GetEyePos(false, false)))
        return false;
    if ((iFlags & 0x40) && !PositionSafeFromTank(vPosition))
        return false;
    return !(iFlags & 0x80) || PositionInOrderArea(vPosition);
}

int CGroupMemberScript::FindPathPoint(CPath *pPath, int iSearchFlags) {
    if (!pPath)
        return -1;
    const int iSize = pPath->GetNbLocators();
    for (int i = 0; i < iSize; i++)
        if (CheckCoverPosition(pPath->GetLocator(i)->_position, iSearchFlags))
            return i;
    return -1;
}

int CGroupMemberScript::FindClosestPathPoint(CPath *pPath, const ZeroVector3 &vCheckPos, int iSearchFlags) {
    if (!pPath)
        return -1;
    const int iSize = pPath->GetNbLocators();
    float fClosestDist = 10000.0f;
    int iClosest = -1;
    for (int i = 0; i < iSize; i++) {
        const ZeroVector3 &vPos = pPath->GetLocator(i)->_position;
        if (!CheckCoverPosition(vPos, iSearchFlags))
            continue;
        const ZeroVector3 d = vPos - vCheckPos;
        const float fDistance = Zero_sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
        if (fClosestDist > fDistance || iClosest == -1) {
            iClosest = i;
            fClosestDist = fDistance;
        }
    }
    return iClosest;
}

void CGroupMemberScript::ClearSpawningFlags() {
    _bIsSpawning = false;
    _bIsDespawning = false;
    _bIsPreDespawning = false;
}

void CGroupMemberScript::SetupGoalTree() {}

void CGroupMemberScript::StartCoverFire(CAIActor *pActor) {}

CScriptAction *CGroupMemberScript::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

CGroupMemberScript *CGroupMemberScript::GetGroupMemberScript() {
    return this;
}

float CGroupMemberScript::GetGutsFactor() {
    return 0.0f;
}

CRC CGroupMemberScript::GetParentEncounter() {
    return _crcParentEncounter;  // inlined
}

void CGroupMemberScript::SetParentEncounter(CRC value) {
    _crcParentEncounter = value;  // inlined
}

void CGroupMemberScript::SetFollow(CCore *pTarget, bool bHumanShield, CRC) {}

void CGroupMemberScript::SetHold(ZeroVector3 *pTarget, CCore *pLeader) {}

bool CGroupMemberScript::IsInPosse() {
    return false;
}

void CGroupMemberScript::SetStateInfo(const char *) {
    UNPORTED("CGroupMemberScript::SetStateInfo");  // inlined
}

void CGroupMemberScript::FollowOrder() {}

CGroupMemberScript::~CGroupMemberScript() {}

bool CGroupMemberScript::IsPreDespawning() {
    return _bIsPreDespawning;
}

bool CGroupMemberScript::IsDespawning() {
    return _bIsDespawning;
}

bool CGroupMemberScript::IsSpawning() {
    return _bIsSpawning;
}

bool CGroupMemberScript::IsOfficer() {
    return _bIsOfficer;
}

const char *CGroupMemberScript::GetDebugName() const {
    return "CGroupMemberScript";
}

}  // namespace fswth
