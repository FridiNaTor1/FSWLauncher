#include "fswth/ai/actions/CAITeamClimbStairsAction.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAIRoomManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAITeamMoveFormationAction.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/threat/CAIThreat.h"
#include "fswth/ai/threat/CAIThreatTracker.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/runtime/unported.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAITeamClimbStairsAction::CreateNewInstance, "CAITeamClimbStairsAction");
CRC CAITeamClimbStairsAction::_TypeName;

bool CAITeamClimbStairsAction::AtStairs(CAITeam *pTeam, CAICellEdge *pStairEdge) {
    const ZeroVector3 stairPos = (pStairEdge->_v1 + pStairEdge->_v2) * 0.5f;
    for (auto *n = pTeam->_Soldiers.first; n; n = n->next) {
        CAISoldier *const pSoldier = n->info->_pActor ? n->info->_pActor->GetSoldierPtr() : nullptr;
        if (pSoldier && !CAISoldier::CloseToPoint(pSoldier->GetFeetPos(), stairPos, 4.0f))
            return false;
    }
    return true;
}

void CAITeamClimbStairsAction::FindLandingData(bool bClimbing, CAICellEdge *pStairEdge, CAICellEdge **ppOutExitEdge,
        ZeroVector3 *pOutTarget) {
    if (bClimbing) {
        CAICellEdge *const pFar = pStairEdge->_pOtherCell->GetEdge((pStairEdge->_OtherEdgeIndex + 2) & 3);
        pStairEdge = pFar->_pOtherCell->GetEdge(pFar->_OtherEdgeIndex);
    }
    if (pOutTarget)
        *pOutTarget = pStairEdge->GetNormal() * CAITuning::Get().FORMATION_EDGESELECTIONSNAPDISTANCE +
                (pStairEdge->_v1 + pStairEdge->_v2) * 0.5f;
    if (ppOutExitEdge)
        *ppOutExitEdge = pStairEdge;
}

bool CAITeamClimbStairsAction::GoingDown() {
    return _pStairEdge->GetPlane() > _pExitEdge->GetPlane();
}

bool CAITeamClimbStairsAction::Setup_MoveToStairs() {
    CAITeam *const pTeam = GetTeam();
    CAIManager::ActionData &kData = _Data._ActionData;
    FindLandingData(false, _pStairEdge, nullptr, &kData.Target);
    if (!_Data._bUseTargetFormation && !_Data._bUseTargetFormationAtTop) {
        CAITeamMoveFormationActionSetup mSetup(*pTeam, &kData, CAIFormationManager::LANDING, true, false, false, &kData.PosCode, true,
                false, true, true, nullptr, true, nullptr, false, true, false, 0.0f, true, false, IDLE_NONE, false, false);
        CAIActionHandle mActionH = CAIResourceManager::Get().AllocAction(static_cast<CAITeamMoveFormationAction *>(nullptr), &mSetup);
        _Data._TargetFormation = *CAIResourceManager::Get().GetActionPtrFromHandle(mActionH)->GetTargetFormation();
    }
    if (!kData.bLiveForm) {
        CAITeamMoveFormationActionSetup setup(*pTeam, &kData, CAIFormationManager::LANDING, true, false, false, &kData.PosCode, true,
                false, true, false, &_Data._TargetFormation, true, nullptr, false, true, false, 0.0f, true, false, IDLE_NONE, false,
                false);
        setup._bAvoidTeammates = 0;
        CAIActionHandle actionH = CAIResourceManager::Get().AllocAction(static_cast<CAITeamMoveFormationAction *>(nullptr), &setup);
        pTeam->QueueAction(actionH, AQT_ANYMOVE, this, false);
    }
    return true;
}

bool CAITeamClimbStairsAction::Begin() {
    CAIAction::Begin();
    CAITeam *const pTeam = GetTeam();
    FindLandingData(true, _pStairEdge, &_pExitEdge, &_ExitPoint);
    CAIFormation targetFormation = _Data._TargetFormation;
    if (_Data._bUseTargetFormation && !_Data._bUseTargetFormationAtTop) {
        CAICellmap::TPosCode posCode = CAICellmap::POS_STAIRS;
        CAIManager::ActionData kActionData = _Data._ActionData;
        kActionData.Target = _ExitPoint;
        kActionData.pEdge = _pExitEdge;
        CAITeamMoveFormationActionSetup mSetup(*pTeam, &kActionData, CAIFormationManager::FILE_LEADERFRONT, true, false, false,
                &posCode, true, false, true, true, nullptr, true, nullptr, false, true, false, 0.0f, true, false, IDLE_NONE, false,
                false);
        mSetup._bCrossThresholds = 1;
        CAIActionHandle actionH = CAIResourceManager::Get().AllocAction(static_cast<CAITeamMoveFormationAction *>(nullptr), &mSetup);
        targetFormation = *CAIResourceManager::Get().GetActionPtrFromHandle(actionH)->GetTargetFormation();
    }
    if (_Data._ActionData.bHotMove) {
        // On the way up everybody fires at the landing
        for (auto *n = pTeam->_Soldiers.first; n; n = n->next) {
            CAISoldier *const pSoldier = n->info->_pActor ? n->info->_pActor->GetSoldierPtr() : nullptr;
            if (!pSoldier)
                continue;
            const ZeroVector3 vFirePoint(_ExitPoint.x, _ExitPoint.y + 1.4f, _ExitPoint.z);
            CAISoldierFireActionSetup setupF(pSoldier, vFirePoint, MODE_POINT, targetFormation.GetPos(pSoldier->_FormationPos), false,
                    nullptr, 0.0f, nullptr, true, true, false, false, nullptr, -1.5f, nullptr, BT_ANY, false, false, false, false,
                    false, false, WEAPON_NONE, false, -1, FIRE_NORMAL, false, false, true, false, false, false, false, 1.0f, true,
                    false, 0.0f, nullptr, true, nullptr, nullptr, nullptr);
            setupF._bSuppression = 0;
            setupF._bWhileMoving = 1;
            setupF._bStopWhenDoneMoving = 1;
            CAIActionHandle actionFH = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierFireAction *>(nullptr), &setupF);
            pSoldier->QueueAction(actionFH, AQT_ANYFIRE, this, false);
        }
    }
    CAIManager::ActionData kActionData = _Data._ActionData;
    kActionData.Target = _ExitPoint;
    kActionData.pEdge = _pExitEdge;
    CAITeamMoveFormationActionSetup setup(*pTeam, &kActionData, CAIFormationManager::LANDING, true, false, false,
            &_Data._ActionData.PosCode, true, false, true, false, &targetFormation, true, nullptr, false, true, false, 0.0f, true, false,
            IDLE_NONE, false, false);
    setup._bAvoidTeammates = 0;
    setup._bCrossThresholds = 1;
    setup._bTightAvoider = 1;
    _MoveActionH = CAIResourceManager::Get().AllocAction(static_cast<CAITeamMoveFormationAction *>(nullptr), &setup);
    pTeam->QueueAction(_MoveActionH, AQT_ANYMISC, this, false);
    return true;
}

bool CAITeamClimbStairsAction::Init(CAITeamClimbStairsActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    _pStairEdge = _Data._ActionData.pEdge;
    _pExitEdge = nullptr;
    _Flags = 0;
    if ((_Data._bMoveToOnly || _Data._ActionData.bLiveForm) && !Setup_MoveToStairs())
        return false;
    if (_Data._bClimbStairs && _Data._ActionData.bLiveForm)
        End(AER_COMPLETED);
    return true;
}

bool CAITeamClimbStairsAction::Process(float dt) {
    if (!CAIAction::Process(dt))
        return false;
    CAITeam *const pRoot = GetTeam()->GetRoot();
    CAITeam *const pTeam =
            _Data._ActionData.kBuddyTeam >= 0 ? pRoot->_pBuddyTeams[_Data._ActionData.kBuddyTeam] : pRoot;
    const ZeroVector3 vFeet = pRoot->GetLeader()->GetFeetPos();
    const ZeroVector3 vClosest = _pStairEdge->ClosestPoint(vFeet);
    const float dx = vClosest.x - vFeet.x;
    const float dz = vClosest.z - vFeet.z;
    // One team at a time on the stairs
    if (!_bMadeReservation && Zero_sqrt(dz * dz + dx * dx) < 10.0f) {
        CAICell *const pStairs = _pStairEdge->_pOtherCell;
        CAITeam *const pOwner = CAICellmap::Get().GetCellReservation(pStairs);
        if (pOwner && pOwner != pRoot) {
            End(AER_ABORTED);
            return true;
        }
        if (pOwner == pRoot || CAICellmap::Get().ReserveCell(pStairs, pRoot))
            _bMadeReservation = 1;
    }
    if (!_Data._ActionData.bHotMove || !_pExitEdge->IsIndoor())
        return true;
    const ZeroVector3 vMagicPoint = (_pExitEdge->_v1 + _pExitEdge->_v2) * 0.5f - _pExitEdge->GetNormal();
    if (!_bStartedBreachAnim1) {
        CAISoldier *const pSoldier = pTeam->FindSoldierByFormationPos(3);
        if (pSoldier && CAISoldier::CloseToPoint(pSoldier->GetFeetPos(), vMagicPoint, 0.5f)) {
            _bStartedBreachAnim1 = 1;
            const ZeroVector3 vBreachPos = _Data._TargetFormation.GetPos(3);
            const ZeroVector3 vCheck = vBreachPos - _pExitEdge->GetEdgeVector() * 2.0f;
            if (CAICellmap::Get().GetCell(vCheck, nullptr, 2.0f) && pSoldier->ShouldEngage())
                pSoldier->_pSoldier->StairsBreach(vBreachPos, _Data._TargetFormation._Facings[3], false);
        }
    }
    if (!_bStartedBreachAnim2) {
        CAISoldier *const pSoldier = pRoot->FindSoldierByFormationPos(2);
        if (pSoldier && CAISoldier::CloseToPoint(pSoldier->GetFeetPos(), vMagicPoint, 0.5f)) {
            _bStartedBreachAnim2 = 1;
            const ZeroVector3 vBreachPos = _Data._TargetFormation.GetPos(2);
            const ZeroVector3 vCheck = _pExitEdge->GetEdgeVector() * 2.0f + vBreachPos;
            if (CAICellmap::Get().GetCell(vCheck, nullptr, 2.0f) && pSoldier->ShouldEngage())
                pSoldier->_pSoldier->StairsBreach(vBreachPos, _Data._TargetFormation._Facings[2], true);
        }
    }
    return true;
}

bool CAITeamClimbStairsAction::End(TActionEndReason reason) {
    CAIAction::End(reason);
    if (GetTeam() && _bMadeReservation) {
        CAICell *const pStairs = _pStairEdge->_pOtherCell;
        if (CAICellmap::Get().GetCellReservation(pStairs))
            CAICellmap::Get()._ReservedCells.Remove(pStairs->GetName());
    }
    return true;
}

void CAITeamClimbStairsActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    _ActionData.LoadSave(pStream, pass);
    _TargetFormation.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _Flags);
}

void CAITeamClimbStairsAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _MoveActionH, _pStairEdge, _pExitEdge, _ExitPoint, _Flags);
}

void CAITeamClimbStairsAction::BreachKill(CAISoldier *pSoldier) {
    pSoldier->_ThreatTracker.Update(0.0f, true, false);
    CAICell *const pOurCell = pSoldier->_pCell;
    if (!pOurCell)
        return;
    CWeapon *const pWeapon = pSoldier->GetWeapon();
    bool bSomeoneDied = false;
    ZeroVector3 vTarget(0.0f, 0.0f, 0.0f);
    for (auto *n = pSoldier->_ThreatTracker._Threats.first; n; n = n->next) {
        CAISoldier *const pThreat = n->info._pActor->_pActor ? n->info._pActor->_pActor->GetSoldierPtr() : nullptr;
        if (!pThreat || pThreat->IsOut() || !pOurCell->IsIndoor() ||
                CAIRoomManager::Get().FindRoom(pThreat->_pCell) != CAIRoomManager::Get().FindRoom(pOurCell))
            continue;
        const ZeroVector3 vToThreat = Normalize(n->info._LastKnownPos - pSoldier->GetWorldPos());
        const ZeroVector4 &vForward = pWeapon->_WorldMtx.front___;
        if (!(vToThreat.z * vForward.z + vToThreat.y * vForward.y + vToThreat.x * vForward.x >= 0.95f))
            continue;
        pThreat->SetDamageState(CRulesManager::Get().ChooseWound(pThreat, nullptr), pSoldier->_pCore, true, DAMAGE_ST_BULLET);
        bSomeoneDied = true;
        vTarget = pThreat->GetWorldPos();
    }
    if (bSomeoneDied) {
        pWeapon->_Target = vTarget;
        pWeapon->_pTarget = nullptr;
        pWeapon->FireBullet();
    }
}

TAIActionQueueType CAITeamClimbStairsAction::GetDefaultQueue() {
    return static_cast<TAIActionQueueType>(0);
}

bool CAITeamClimbStairsAction::Setup_ClimbStairs() {
    UNPORTED_RETURN("CAITeamClimbStairsAction::Setup_ClimbStairs", bool);  // inlined
}

CAITeamClimbStairsActionSetup::CAITeamClimbStairsActionSetup() {}

CAITeamClimbStairsActionSetup::CAITeamClimbStairsActionSetup(CAITeam *pTeam, CAIManager::ActionData *pData,
        bool bMoveToOnly, bool bClimbStairs, CAIFormation *pTargetFormation, bool bUseTargetFormationAtTop)
    : CAIActionSetup(pTeam) {
    _ActionData = *pData;
    _bMoveToOnly = bMoveToOnly;
    _bClimbStairs = bClimbStairs;
    _bUseTargetFormationAtTop = bUseTargetFormationAtTop;
    if (pTargetFormation) {
        _bUseTargetFormation = 1;
        _TargetFormation = *pTargetFormation;
    }
    if (_ActionData.bLiveForm)
        _bVirtual = true;
}

CRC CAITeamClimbStairsAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAITeamClimbStairsAction::GetDebugName() const {
    return "CAITeamClimbStairsAction";
}

CAIAction *CAITeamClimbStairsAction::CreateNewInstance() {
    return new CAITeamClimbStairsAction;
}

CAIFormation *CAITeamClimbStairsAction::GetTargetFormation() {
    return &_Data._TargetFormation;
}

}  // namespace fswth
