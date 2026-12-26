#include "fswth/ai/actions/CAITeamMoveFormationAction.h"

#include "fswth/ai/CAIFormationManager.h"
#include "fswth/ai/CAIGesticulator.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIOrator.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAISoldierPeekAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/threat/CAIThreatTracker.h"
#include "fswth/ai/vo/CAIVOManager.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/LoadSaveList.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/main/Messages.h"
#include "fswth/network/player_view.h"
#include "fswth/runtime/unported.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAITeamMoveFormationAction::CreateNewInstance, "CAITeamMoveFormationAction");
CRC CAITeamMoveFormationAction::_TypeName;

bool CAITeamMoveFormationAction::Init(CAITeamMoveFormationActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    _Flags = 0;
    CAITeam *const pTeam = GetTeam();
    if (!pTeam->_pLeaderAI || !pTeam->_pLeaderAI->GetAISoldier())
        return false;
    _bEarlyFinish = false;
    _State = POSTURESYNC;
    _InternalDir = _ExternalDir = _Data._bForceFinalDir ? _Data._ForceFinalDir : ZeroVector3(0.0f, 0.0f, 0.0f);
    Update_DirDist();
    if (!Setup_Formations())
        return false;
    if (_Data._bComputeFormationOnly)
        End(AER_COMPLETED);
    else
        ++pTeam->_MoveActionDepth;
    return true;
}

float CAITeamMoveFormationAction::CalculateFitment() {
    return _Data._ExtraFitment + CAITuning::Get().FORMATION_EDGESELECTIONSNAPDISTANCE;
}

bool CAITeamMoveFormationAction::Setup_Formations() {
    if (!_Data._bComputeFormationOnly)
        GetTeam()->_LastFormationType = CAIFormationManager::NONE;
    if (_Data._bUseTargetFormation)
        return true;
    const CAIFormationManager::TFormationType eType = _Data._FormationType;
    CAICellEdge *const pEdge = _Data._ActionData.pEdge;
    ZeroVector3 &kTarget = _Data._ActionData.Target;
    CAIFormation &kFormation = _Data._TargetFormation;
    // At a corner the file runs away from the nearer end of the edge
    const bool bFlipped = ((eType == CAIFormationManager::FILE_LEADERFRONT || eType == CAIFormationManager::CORNERFIRE) &&
                                  (kTarget - pEdge->_v1).GetLengthSq() < (kTarget - pEdge->_v2).GetLengthSq()) ||
            _Data._bFlipFormations;
    kFormation.Setup(_TeamHandle, eType, _ExternalDir, _InternalDir, _Data._bVirtualFormation, bFlipped);
    switch (eType) {
        case CAIFormationManager::FILE_LEADERMIDDLE:
            if (!pEdge)
                return true;
            if (pEdge->_pCoverZone && kFormation.FitToCoverZone(pEdge, pEdge->_pCoverZone, kTarget, _ExternalDir,
                                              _InternalDir, _Data._bForceFinalDir, _Data._bAllowLocalFitment))
                return true;
            return kFormation.FitToEdge(pEdge, kTarget, _ExternalDir, _InternalDir, CalculateFitment(), 0, 4, true,
                    _Data._bForceFinalDir, true);
        case CAIFormationManager::FILE_LEADERFRONT:
            if (pEdge)
                kFormation.FitToCorner(pEdge, kTarget, _ExternalDir, _InternalDir, CalculateFitment(),
                        _Data._bForceFinalDir, _Data._bAllowLocalFitment);
            break;
        case CAIFormationManager::FILE_WINDOW:
            if (pEdge)
                kFormation.FitToWindow(pEdge, kTarget, _ExternalDir, _InternalDir, CalculateFitment(),
                        _Data._bForceFinalDir);
            break;
        case CAIFormationManager::VEE:
            kFormation.FitToTerrain(_Data._bForceFinalDir ? _InternalDir : _ExternalDir, kTarget);
            break;
        case CAIFormationManager::LANDING:
            kFormation.FitToLanding(pEdge, kTarget);
            break;
        case CAIFormationManager::CORNERFIRE:
            if (pEdge)
                kFormation.FitToCornerFire(pEdge, kTarget, _ExternalDir, _InternalDir, CalculateFitment(),
                        _Data._bForceFinalDir, _Data._bAllowLocalFitment);
            break;
        case CAIFormationManager::BODY:
            kFormation.FitToBody(_ExternalDir, kTarget, nullptr);
            break;
        case CAIFormationManager::ROOM:
            kFormation.FitToRoom(kTarget);
            break;
        default:
            break;
    }
    return true;
}

bool CAITeamMoveFormationAction::Begin() {
    CAIAction::Begin();
    CAITeam *const pTeam = GetTeam();
    if (pTeam->_Soldiers.GetCount() == 0) {
        End(AER_COMPLETED);
        return true;
    }
    if (_Dist < CAITuning::Get().MOVEFORMATION_MINDISTFORHANDSIGNAL || !g_AIUseHandSignals)
        _Data._bHandSignal = false;
    if (!_Data._bCustomFormationPositions) {
        unsigned short formationIndices[5] = {};
        CAISoldier *const pLeader = pTeam->_pLeaderAI->GetAISoldier();
        const ZeroVector3 lpos = pLeader->_Pos;
        _Data._TargetFormation.Assign(_Data._ActionData.Target, lpos, pTeam->_Soldiers, pLeader, formationIndices,
                CAIFormation::REFORM_ROLE);
        int i = 0;
        for (auto *pNode = pTeam->_Soldiers.GetFirst(); pNode; pNode = pNode->next, ++i) {
            if (CAISoldier *const pSoldier = pNode->info->GetAISoldier())
                pSoldier->_FormationPos = formationIndices[i];
        }
    }
    if (!_Data._bStayPseudoSplit)
        pTeam->GetRoot()->_bBuddiesMoved = true;
    return true;
}

void CAITeamMoveFormationAction::Update_DirDist() {
    CAITeam *const pTeam = GetTeam();
    CAISoldier *const pLeader = pTeam->_pLeaderAI ? pTeam->_pLeaderAI->GetAISoldier() : nullptr;
    _Dist = (pLeader->GetFeetPos() - _Data._ActionData.Target).GetLength();
    ZeroVector3 internalDir(0.0f, 0.0f, 0.0f);
    pTeam->CalcDirAtPos(_ExternalDir, internalDir, _Data._ActionData.Target,
            _Data._bForcePosCode ? &_Data._ForcePosCode : nullptr, _Data._ActionData.pEdge, &_DestPosCode);
    if (!_Data._bForceFinalDir)
        _InternalDir = internalDir;
}

bool CAITeamMoveFormationAction::Process(float dt) {
    CAITeam *const pTeam = GetTeam();
    if (!CAIAction::Process(dt))
        return false;
    CAIResourceManager &kResources = CAIResourceManager::Get();
    CAIFormation &kFormation = _Data._TargetFormation;
    if (_State == POSTURESYNC) {
        if (g_AIPostureSync && !pTeam->IsSyncedForMove())
            return true;
        _State = HANDSIGNAL;
    } else if (_State == HANDSIGNAL) {
        if (_Data._bHandSignal && pTeam->GetLeader()->_Gesticulator.Busy(true))
            return true;
        _State = RUNNING;
        for (auto *pNode = pTeam->_Soldiers.GetFirst(); pNode; pNode = pNode->next) {
            CAISoldier *const pSoldier = pNode->info->GetAISoldier();
            if (!pSoldier || !kFormation._Included[pSoldier->_FormationPos])
                continue;
            ZeroVector3 finalPos = kFormation.GetPos(pSoldier->_FormationPos);
            const ZeroVector3 formationFacing = kFormation._Facings[pSoldier->_FormationPos];
            pSoldier->_RequestedPosture = _Data._PostureRequest;
            const TIdlePosture stopPosture =
                    pSoldier->ChooseStopPosture(kFormation._StandardType, _Data._ActionData.pEdge, finalPos);
            const TMovePosture movePosture = pSoldier->ChooseMovePosture(&_Data._ActionData);
            CAIActionHandle thisHandle = kResources.BuildHandleForAction(this);
            CAISoldierPathActionSetup setup(*pSoldier, finalPos, formationFacing, movePosture, stopPosture,
                    _Data._bForceFullPath, &thisHandle, nullptr, false, false, false, false, false, false, nullptr,
                    0.0f);
            setup._bAvoidTeammates = _Data._bAvoidTeammates;
            setup._bCrossThresholds = _Data._bCrossThresholds;
            setup._ActionData = _Data._ActionData;
            setup._bHaveActionData = true;
            CAIActionHandle actionH = kResources.AllocAction(static_cast<CAISoldierPathAction *>(nullptr), &setup);
            pSoldier->QueueAction(actionH, AQT_DEFAULT, this, false);
            _PathActions.Prepend(actionH);
        }
        _TeamAvoider.Setup(_TeamHandle, _Data._ActionData.Target, kFormation, this, _Data._bAvoidTeammates,
                _Data._bTightAvoider);
        if (_Data._bPeek && !pTeam->_pLeaderAI->GetAISoldier()->_ThreatTracker.ChooseThreat() &&
                _DestPosCode == CAICellmap::POS_CORNER) {
            CAISoldier *const pLeader = pTeam->GetLeader();
            ZeroVector3 leaderPos = kFormation.GetPos(pLeader->_FormationPos);
            CAISoldierPeekActionSetup setup(pLeader, leaderPos);
            CAIActionHandle actionH = kResources.AllocAction(static_cast<CAISoldierPeekAction *>(nullptr), &setup);
            pLeader->QueueAction(actionH, AQT_FIRSTMOVE, this, false);
        }
        if (pTeam->GetRoot() != pTeam) {
            // The rest of the split team closes up to where these left
            CAITeam *const pParent = pTeam->GetParent();
            pParent->_CuddleTime = 2.0f;
            ZeroList<ZeroVector3> kSpots;
            for (auto *pNode = pTeam->_Soldiers.GetFirst(); pNode; pNode = pNode->next)
                kSpots.Append(pNode->info->GetAISoldier()->GetFeetPos());
            for (auto *pNode = kSpots.GetFirst(); pNode; pNode = pNode->next)
                pParent->_CuddleSpots.Append(pNode->info);
        }
    } else if (_State == RUNNING) {
        if (_Dependencies.GetCount() == 0) {
            End(AER_COMPLETED);
        } else if (!_bEarlyFinish && player_view::Any([&](const player_view::View &view) {
                       // The team the player looks at takes new orders as soon as its man has arrived
                       if (view.GetNonRootTeam() != pTeam || view.Has(player_view::SPECTATOR))
                           return false;
                       return view.pViewed->GetAISoldier()->IsFinished(nullptr, AQT_ANYMOVE);
                   })) {
            --pTeam->_MoveActionDepth;
            _bEarlyFinish = true;
        }
    }
    Update_DirDist();
    _TeamAvoider._ElapsedTime += dt;
    return true;
}

void CAITeamMoveFormationAction::ChildDied(CAIAction *pAction, TActionEndReason kReason) {
    if (CAIAction *const pParent = _Parent.GetPtr())
        pParent->ChildDied(pAction, kReason);
}

bool CAITeamMoveFormationAction::End(TActionEndReason reason) {
    CAITeam *const pTeam = GetTeam();
    if (!pTeam)
        return true;
    CAIAction::End(reason);
    if (_Data._bComputeFormationOnly)
        return true;
    if (reason != AER_COMPLETED && !_Data._bQuietFinish) {
        // At once, not with SendVO: whoever killed the action silences the speaker next, so the new order's line is heard
        MVOMacroEvent vo;
        vo._Type = VOMACROEVENT_CANCELMOVE;
        vo._TeamHandle = _TeamHandle;
        DispatchMsg(vo, CAIVOManager::Get().GetID(), CAIManager::Get().GetID());
    }
    pTeam->_LastFormationType = _Data._TargetFormation._StandardType;
    pTeam->_LastFormationTarget = _Data._ActionData.Target;
    pTeam->_LastFormationDir = _ExternalDir;
    if (pTeam->_pLeaderAI && pTeam->_pLeaderAI->GetAISoldier())
        pTeam->_pLeaderAI->GetAISoldier()->GetRulesHelperRoot().BalanceShields();
    if (pTeam->_LastFormationType < 6 || pTeam->_LastFormationType > 8)
        pTeam->ValidateFacings(nullptr);
    if (!_bEarlyFinish)
        --pTeam->_MoveActionDepth;
    MAIMoveActionDone msg;
    msg._hAITeam = pTeam->FindHandle();
    msg.Target = _Data._ActionData.Target;
    msg.FormationType = pTeam->_LastFormationType;
    msg.FinalDir = _ExternalDir;
    DispatchMsg(msg, CAIManager::Get()._MsgGroup.GetID(), CAIManager::Get().GetID());
    if (_Data._TargetFormation._StandardType != CAIFormationManager::FILE_LEADERFRONT) {
        for (auto *pNode = pTeam->_Soldiers.GetFirst(); pNode; pNode = pNode->next) {
            CAISoldier *const pSoldier = pNode->info->GetAISoldier();
            if (pSoldier && pSoldier->_ThreatTracker.ChooseThreat())
                break;
        }
    }
    return true;
}

CAISoldierPathAction *CAITeamMoveFormationAction::GetPathAction(CAISoldier *pSoldier) {
    for (auto *pNode = _PathActions.GetFirst(); pNode; pNode = pNode->next) {
        auto *const pAction = static_cast<CAISoldierPathAction *>(pNode->info.GetPtr());
        if (pAction && pAction->GetActor() == pSoldier)
            return pAction;
    }
    return nullptr;
}

void CAITeamMoveFormationActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    _TargetFormation.LoadSave(pStream, pass);
    _ActionData.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _ForceFinalDir, _ForcePosCode, _FormationType, _ExtraFitment, _PostureRequest, _Flags);
}

void CAITeamMoveFormationAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    _TeamAvoider.LoadSave(pStream, pass);
    LoadSave_List(_PathActions, pStream, pass, pass != LSP_LINK_SAVE && pass != LSP_LINK_LOAD);
    LoadSave_Values(pStream, pass, _State, _InternalDir, _ExternalDir, _Dist, _DestPosCode, _Flags);
}

CAITeamMoveFormationAction *CAITeamMoveFormationAction::GetTeamMoveFormationPtr() {
    return this;
}

ZeroVector3 &CAITeamMoveFormationAction::GetExternalDir() {
    return _ExternalDir;  // inlined
}

CAITeamAvoider *CAITeamMoveFormationAction::GetTeamAvoider() {
    return &_TeamAvoider;  // inlined
}

const ZeroVector3 &CAITeamMoveFormationAction::GetTarget() {
    UNPORTED_RETURN("CAITeamMoveFormationAction::GetTarget", const ZeroVector3 &);  // inlined
}

bool CAITeamMoveFormationAction::PlanningToMove() {
    return true;
}

CAITeamMoveFormationActionSetup::CAITeamMoveFormationActionSetup() {}

CAITeamMoveFormationActionSetup::CAITeamMoveFormationActionSetup(CAITeam &Team, CAIManager::ActionData *pActionData,
        CAIFormationManager::TFormationType newFormation, bool bHandSignal, bool bFlipFormations,
        bool bWantReforming, CAICellmap::TPosCode *pPosCode, bool bAllowPathfinding, bool bForceFullPath,
        bool bQuietFinish, bool bFormationOnly, CAIFormation *pTargetFormation, bool bPeek,
        ZeroVector3 *pForceFinalDir, bool bVirtualFormation, bool bAvoidTeammates, bool bCrossThresholds,
        float fExtraFitment, bool bAllowLocalFitment, bool bCustomFormationPositions, TIdlePosture ePostureRequest,
        bool bTightAvoider, bool bStayPseudoSplit)
    : CAIActionSetup(&Team) {
    _ActionData = *pActionData;
    _FormationType = newFormation;
    _ExtraFitment = fExtraFitment;
    _PostureRequest = ePostureRequest;
    _ForcePosCode = CAICellmap::POS_OPEN;
    _bAllowPathfinding = bAllowPathfinding;
    _bHandSignal = bHandSignal;
    _bQuietFinish = bQuietFinish;
    _bComputeFormationOnly = bFormationOnly;
    _bPeek = bPeek;
    _bForceFullPath = bForceFullPath;
    _bVirtualFormation = bVirtualFormation;
    _bFlipFormations = bFlipFormations;
    _bAvoidTeammates = bAvoidTeammates;
    _bCrossThresholds = bCrossThresholds;
    _bAllowLocalFitment = bAllowLocalFitment;
    _bCustomFormationPositions = bCustomFormationPositions;
    _bTightAvoider = bTightAvoider;
    _bStayPseudoSplit = bStayPseudoSplit;
    if (pPosCode) {
        _bForcePosCode = true;
        _ForcePosCode = *pPosCode;
    }
    if (pForceFinalDir) {
        _bForceFinalDir = true;
        _ForceFinalDir = *pForceFinalDir;
    }
    if (pTargetFormation) {
        _bUseTargetFormation = true;
        _TargetFormation = *pTargetFormation;
    }
    if (bFormationOnly)
        _bVirtual = true;
}

CRC CAITeamMoveFormationAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAITeamMoveFormationAction::GetDebugName() const {
    return "CAITeamMoveFormationAction";
}

CAIAction *CAITeamMoveFormationAction::CreateNewInstance() {
    return new CAITeamMoveFormationAction;
}

CAIFormation *CAITeamMoveFormationAction::GetTargetFormation() {
    return &_Data._TargetFormation;
}

bool CAITeamMoveFormationAction::ClearToMove(CAISoldier *pS) {
    return _TeamAvoider.ClearToMove(pS);
}

}  // namespace fswth
