#include "fswth/ai/actions/CAITeamStackAction.h"

#include "fswth/ai/CAIFormationManager.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAITeamMoveFormationAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAISquad.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

// No code of the original ever starts this action, only the factory of the save files knows it.
// It is here for own maps and scripts, there is no mission to compare it with.
[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAITeamStackAction::CreateNewInstance, "CAITeamStackAction");
CRC CAITeamStackAction::_TypeName;

CAISoldier *CAITeamStackAction::FindPullerByDistance() {
    CAISoldier *pClosest = nullptr;
    float closestD = 1e36f;
    for (auto *n = GetTeam()->_Soldiers.first; n; n = n->next) {
        CAISoldier *const pSoldier = n->info->GetAISoldier();
        if (!pSoldier)
            continue;
        const ZeroVector3 v = _Data._Target - pSoldier->_Pos;
        const float d = v.x * v.x + v.z * v.z + v.y * v.y;
        if (d < closestD && d > 0.0f) {
            pClosest = pSoldier;
            closestD = d;
        }
    }
    return pClosest;
}

ZeroVector3 CAITeamStackAction::CalculateFormationTarget() {
    CAITeam *const pTeam = GetTeam();
    ZeroVector3 vPoint = _Data._Target;
    if (_TargetFormation._StandardType != CAIFormationManager::FILE_LEADERFRONT &&
            _TargetFormation._StandardType != CAIFormationManager::FILE_WINDOW) {
        // The man in the middle of the team, else the one nearest to the target
        vPoint = ZeroVector3(0.0f, 0.0f, 0.0f);
        for (auto *n = pTeam->_Soldiers.first; n; n = n->next)
            if (CAISoldier *const pSoldier = n->info->GetAISoldier())
                vPoint = vPoint + pSoldier->GetWorldPos();
        vPoint = vPoint * (1.0f / static_cast<float>(pTeam->_Soldiers.count));
    }
    CAISoldier *pClosest = nullptr;
    float closestD = 1e36f;
    for (auto *n = pTeam->_Soldiers.first; n; n = n->next) {
        CAISoldier *const pSoldier = n->info->GetAISoldier();
        if (!pSoldier)
            continue;
        const ZeroVector3 v = vPoint - pSoldier->GetWorldPos();
        const float d = v.z * v.z + v.y * v.y + v.x * v.x;
        if (d < closestD) {
            pClosest = pSoldier;
            closestD = d;
        }
    }
    return pClosest->GetWorldPos();
}

bool CAITeamStackAction::ReformNeeded(ZeroVector3 &prevTravelDir, ZeroVector3 &finalFormationDir) {
    return true;
}

void CAITeamStackAction::Setup_Firing() {
    CAITeam *const pTeam = GetTeam();
    if (!CanUsePorcupineRush())
        return;
    for (auto *n = pTeam->_Soldiers.first; n; n = n->next) {
        CAISoldier *const pSoldier = n->info->GetAISoldier();
        if (!pSoldier || !pSoldier->ShouldEngage())
            continue;
        CAISoldierFireActionSetup setup(pSoldier, ZeroVector3(0.0f, 0.0f, 0.0f), MODE_POINT, pSoldier->GetFeetPos(), true, nullptr,
                0.0f, nullptr, false, true, false, false, nullptr, -1.5f, nullptr, BT_NORMAL, false, false, true, false, false, false,
                WEAPON_NONE, true, -1, FIRE_NORMAL, false, false, true, false, false, false, false, 1.0f, true, false, 0.0f, nullptr,
                true, nullptr, nullptr, nullptr);
        CAIActionHandle actionH = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierFireAction *>(nullptr), &setup);
        pSoldier->QueueAction(actionH, AQT_DEFAULT, this, false);
    }
}

bool CAITeamStackAction::Setup_Reform(CAICellmap::TPosCode destPosCode) {
    // The team counts as in need of a new order as soon as there is any edge near it. The original looks the edge and its
    // distance up and uses neither.
    CAICellEdge *pReformEdge = nullptr;
    float curDtoE = 0.0f;
    const ZeroVector3 formationTarget = CalculateFormationTarget();
    return CAICellmap::Get().GetEdgeDataNearPoint(formationTarget, nullptr, nullptr, nullptr, nullptr, nullptr, &curDtoE,
            &pReformEdge, nullptr, nullptr, nullptr);
}

bool CAITeamStackAction::CanUsePorcupineRush() {
    if (!g_AIAllowPorcupineRush || !_Data._bAttemptPorcupine)
        return false;
    const ZeroVector3 myPos = GetTeam()->_pLeaderAI->GetAISoldier()->GetFeetPos();
    CAICellEdge *pSourceEdge = nullptr;
    return CAICellmap::Get().GetEdgeDataNearPoint(myPos, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &pSourceEdge, nullptr,
                   nullptr, nullptr) &&
           pSourceEdge;
}

void CAITeamStackAction::Setup_Pull() {
    CAITeam *const pTeam = GetTeam();
    for (unsigned short i = 0; i < 5; ++i) {
        CAISoldier *const pSoldier = pTeam->FindSoldierByFormationPos(i);
        if (!pSoldier || !_TargetFormation._Included[i])
            continue;
        ZeroVector3 finalPos = _TargetFormation._Origin + _TargetFormation._Offsets[i];
        pSoldier->ChooseStopPosture(_TargetFormation._StandardType, _pDestEdge, finalPos);
        if (!_bNeedReforming)
            pTeam->SetScanPermission(true);
    }
}

float CAITeamStackAction::CalculateFitment() {
    return CAITuning::Get().FORMATION_EDGESELECTIONSNAPDISTANCE;
}

bool CAITeamStackAction::Init(CAITeamStackActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    _Flags = 0;
    CAITeam *const pTeam = GetTeam();
    if (_Data._bComputeFormationOnly)
        _bVirtual = 1;
    _State = POSTURESYNC;
    _FitmentDist = CalculateFitment();
    if (!CAICellmap::Get().GetEdgeDataNearPoint(_Data._Target, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &_pDestEdge,
                &_PosCode, nullptr, nullptr))
        return false;
    if (_Data._bUseForcePosCode)
        _PosCode = _Data._ForcePosCode;
    if (_Data._bUseForceEdge)
        _pDestEdge = _Data._pForceEdge;
    _FinalDir = ZeroVector3(0.0f, 0.0f, 0.0f);
    if (_Data._bUseForceDir)
        _FinalDir = _Data._ForceFinalDir;
    CAIManager::ActionData kActionData;
    kActionData.Target = _Data._Target;
    kActionData.pEdge = _pDestEdge;
    CAITeamMoveFormationActionSetup setup(*pTeam, &kActionData,
            _PosCode == CAICellmap::POS_CORNER ? CAIFormationManager::FILE_LEADERFRONT : CAIFormationManager::FILE_LEADERMIDDLE, false,
            false, false, _Data._bUseForcePosCode ? &_Data._ForcePosCode : nullptr, true, false, false, _Data._bComputeFormationOnly,
            nullptr, true, _Data._bUseForceDir ? &_Data._ForceFinalDir : nullptr, false, true, false, 0.0f, true, false, IDLE_NONE,
            false, false);
    CAIActionHandle actionH = CAIResourceManager::Get().AllocAction(static_cast<CAITeamMoveFormationAction *>(nullptr), &setup);
    auto *const pMove = static_cast<CAITeamMoveFormationAction *>(CAIResourceManager::Get().GetActionPtrFromHandle(actionH));
    _FinalDir = pMove->_ExternalDir;
    _TargetFormation = *pMove->GetTargetFormation();
    if (_Data._bComputeFormationOnly) {
        End(AER_COMPLETED);
        return true;
    }
    if (CAISquad *const pSquad = pTeam->GetSquad())
        pSquad->AddDestinations(pTeam, _TargetFormation);
    if (CAITuning::Get().MOVEFORMATION_MINDISTFORHANDSIGNAL >
            Distance(_Data._Target, pTeam->_pLeaderAI->GetAISoldier()->GetWorldPos()))
        _Data._bHandSignal = 0;
    _bNeedSync = 1;
    if (Setup_Reform(_PosCode))
        _bNeedReforming = 1;
    else
        Setup_Pull();
    Setup_Firing();
    pTeam->_LastFormationType = CAIFormationManager::NONE;
    if (_PosCode == CAICellmap::POS_CORNER)
        pTeam->GetLeader()->_ThreatTracker.ChooseThreat();
    ++pTeam->_MoveActionDepth;
    return true;
}

bool CAITeamStackAction::Process(float dt) {
    CAITeam *const pTeam = GetTeam();
    if (!CAIAction::Process(dt))
        return false;
    if (_State == POSTURESYNC) {
        if (_bNeedSync && g_AIPostureSync && !pTeam->IsSyncedForMove())
            return true;
        _State = HANDSIGNAL;
        _TeamAvoider.Setup(_TeamHandle, _Data._Target, _TargetFormation, nullptr, true, false);
    } else if (_State == HANDSIGNAL) {
        CAISoldier *const pLeader = pTeam->_pLeaderAI->GetAISoldier();
        CAISoldier *const pSignaller = pLeader->_Gesticulator._pParent;
        if (!pSignaller->IsDead() && !pSignaller->IsKOd() &&
                (pSignaller->_Orator.HandsignalInQueue() || pLeader->_Gesticulator._State != CAIGesticulator::STATE_IDLE))
            return true;
        _State = RUNNING;
    }
    _TeamAvoider._ElapsedTime += dt;
    return true;
}

bool CAITeamStackAction::End(TActionEndReason reason) {
    CAITeam *const pTeam = GetTeam();
    CAIAction::End(reason);
    if (_Data._bComputeFormationOnly)
        return true;
    pTeam->_LastFormationTarget = _Data._Target;
    pTeam->_LastFormationDir = _FinalDir;
    pTeam->_LastFormationType = _TargetFormation._StandardType;
    pTeam->SetScanPermission(false);
    if (reason >= AER_ABORTED)
        CAIManager::Get().SendVO(VOMACROEVENT_CANCELMOVE, ZeroVector3(0.0f, 0.0f, 0.0f), _TeamHandle, nullptr);
    --pTeam->_MoveActionDepth;
    if (reason == AER_COMPLETED) {
        MAIMoveActionDone msg;
        msg._hAITeam = pTeam->FindHandle();
        msg.Target = _Data._Target;
        msg.FormationType = _TargetFormation._StandardType;
        msg.FinalDir = _FinalDir;
        DispatchMsg(msg, CAIManager::Get()._MsgGroup.GetID(), CAIManager::Get().GetID());
    }
    return true;
}

void CAITeamStackActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _Target, _ForceFinalDir, _pForceEdge, _Flags);
}

void CAITeamStackAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    _TargetFormation.LoadSave(pStream, pass);
    _TeamAvoider.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _State, _FinalDir, _pDestEdge, _PosCode, _FitmentDist, _Flags);
}

// The program holds no copy of this constructor, it follows from the names of its arguments and members
CAITeamStackActionSetup::CAITeamStackActionSetup(CAITeam &Team, ZeroVector3 &Target, CAICellEdge *pForceEdge,
        CAICellmap::TPosCode *pForcePosCode, bool bHandSignal, bool bComputeFormationOnly, ZeroVector3 *pForceFinalDir,
        bool bAttemptPorcupine)
    : CAIActionSetup(&Team) {
    _Target = Target;
    _bHandSignal = bHandSignal;
    _bComputeFormationOnly = bComputeFormationOnly;
    _bAttemptPorcupine = bAttemptPorcupine;
    if (pForceEdge) {
        _bUseForceEdge = 1;
        _pForceEdge = pForceEdge;
    }
    if (pForcePosCode) {
        _bUseForcePosCode = 1;
        _ForcePosCode = *pForcePosCode;
    }
    if (pForceFinalDir) {
        _bUseForceDir = 1;
        _ForceFinalDir = *pForceFinalDir;
    }
}

CAITeamStackActionSetup::CAITeamStackActionSetup() {}

CRC CAITeamStackAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAITeamStackAction::GetDebugName() const {
    return "CAITeamStackAction";
}

CAIAction *CAITeamStackAction::CreateNewInstance() {
    return new CAITeamStackAction;
}

bool CAITeamStackAction::ClearToMove(CAISoldier *pS) {
    return _TeamAvoider.ClearToMove(pS);
}

CAIFormation *CAITeamStackAction::GetTargetFormation() {
    return &_TargetFormation;
}

}  // namespace fswth
