#include "fswth/ai/actions/CAITeamCoverPortalAction.h"

#include "fswth/ai/CAIFormationManager.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIRSPManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierCoverWindowAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAITeamClimbStairsAction.h"
#include "fswth/ai/actions/CAITeamCoverWindowAction.h"
#include "fswth/ai/actions/CAITeamFireAction.h"
#include "fswth/ai/actions/CAITeamMoveFormationAction.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/runtime/unported.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

namespace {

// The edge on the other side of the way through a door or up a flight of stairs
CAICellEdge *ThroughPortal(CAICellEdge *pEdge) {
    CAICellEdge *const pFar = pEdge->_pOtherCell->GetEdge((pEdge->_OtherEdgeIndex + 2) & 3);
    return pFar->_pOtherCell->GetEdge(pFar->_OtherEdgeIndex);
}

}  // namespace

[[maybe_unused]] static const float COVERPORTAL_SECTORARC = 0.7f;
[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAITeamCoverPortalAction::CreateNewInstance, "CAITeamCoverPortalAction");
CRC CAITeamCoverPortalAction::_TypeName;

bool CAITeamCoverPortalAction::Init(CAITeamCoverPortalActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    _Flags = 0;
    CAITeam *const pTeam = GetTeam();
    CAIManager::ActionData &kData = _Data._ActionData;
    _bSingle = kData.pIndividual && !kData.pEdge->IsPortal();
    for (bool &bFiring : _bFiring)
        bFiring = false;
    _pSwapper = nullptr;
    _StartPos = ZeroVector3(0.0f, 0.0f, 0.0f);
    _bKillProof = _bSingle;
    _pStartEdge = nullptr;
    _StartBreachIndex = -1;
    if (kData.bPreferAtomic)
        _bAtomic = 1;
    ComputeDestination();
    CAITeamMoveFormationActionSetup setup(*pTeam, &kData, ChooseFormationType(nullptr), false, false, false, nullptr, true, false,
            false, true, nullptr, true, nullptr, false, true, false, 0.0f, true, false, IDLE_NONE, false, false);
    CAIActionHandle actionH = CAIResourceManager::Get().AllocAction(static_cast<CAITeamMoveFormationAction *>(nullptr), &setup);
    CAIAction *const pAction = CAIResourceManager::Get().GetActionPtrFromHandle(actionH);
    if (!pAction)
        return false;
    _TargetFormation = *pAction->GetTargetFormation();
    if (kData.bLiveForm) {
        _pOriginalFireFromEdge = nullptr;
        _pOriginalPortalEdge = nullptr;
        _pPortalEdge = nullptr;
        _pFarPortalEdge = nullptr;
        _pPortalCell = nullptr;
        _pStartEdge = nullptr;
        _pSwapper = nullptr;
        End(AER_COMPLETED);
    }
    return true;
}

bool CAITeamCoverPortalAction::Begin() {
    CAIAction::Begin();
    CAIManager::ActionData &kData = _Data._ActionData;
    CAITeam *const pRoot = GetTeam()->GetRoot();
    CAITeam *const pTeam = kData.kBuddyTeam >= 0 ? pRoot->_pBuddyTeams[kData.kBuddyTeam] : pRoot;
    if (!_bSingle) {
        if (kData.kBuddyTeam < 0) {
            _bRegroupWhenDone = 1;
        } else if (!pRoot->_bSplit && !pRoot->Split(false)) {
            End(AER_COMPLETED);
            return true;
        }
    }
    ComputeNearDestination();
    if (kData.bHotMove)
        pTeam->SetSelfPreservationLockoutDeep(true);
    if ((kData.bHotMove || _Data._bNearPortal) && !IsAtPortal(pTeam)) {
        // First to this side of the way through
        CAIManager::ActionData kNear = kData;
        kNear.Target = _OriginalFormationTarget;
        kNear.pEdge = _pOriginalFireFromEdge;
        kNear.bHotMove = kData.bHotMove && _Data._bNearPortal;
        CAITeamMoveFormationActionSetup kFormSetup(*pTeam, &kNear, CAIFormationManager::FILE_LEADERFRONT, false, false, false,
                nullptr, true, false, false, true, nullptr, true, nullptr, false, true, false, 0.0f, true, false, IDLE_NONE, false,
                false);
        CAIActionHandle kFormHandle =
                CAIResourceManager::Get().AllocAction(static_cast<CAITeamMoveFormationAction *>(nullptr), &kFormSetup);
        CAIFormation kFormation = *CAIResourceManager::Get().GetActionPtrFromHandle(kFormHandle)->GetTargetFormation();
        CAITeamMoveFormationActionSetup kSetup(*pTeam, &kNear, CAIFormationManager::FILE_LEADERFRONT, true, false, false, nullptr,
                true, false, false, false, &kFormation, false, nullptr, false, true, false, 0.0f, true, false, IDLE_NONE, false,
                false);
        CAIActionHandle kAdvanceHandle =
                CAIResourceManager::Get().AllocAction(static_cast<CAITeamMoveFormationAction *>(nullptr), &kSetup);
        pTeam->QueueAction(kAdvanceHandle, AQT_LASTMOVE, this, false);
    }
    if (!_bSingle && !_Data._bNearPortal) {
        if (_pPortalEdge->IsStairs()) {
            CAICellEdge *const pEdge = kData.pEdge;
            kData.pEdge = _pOriginalPortalEdge;
            CAIFormation kFormation;
            const bool bIndoor = !kData.bHotMove && _pPortalEdge->IsIndoor();
            if (bIndoor)
                kFormation.SetupAndFitToPoint(pTeam->FindHandle(), nullptr, _TargetFormation.GetPos(3), nullptr, nullptr, false);
            CAITeamClimbStairsActionSetup kSetup(pTeam, &kData, false, true, bIndoor ? &kFormation : &_TargetFormation, true);
            _LastMovementH = CAIResourceManager::Get().AllocAction(static_cast<CAITeamClimbStairsAction *>(nullptr), &kSetup);
            pTeam->QueueAction(_LastMovementH, AQT_LASTMOVE, this, false);
            kData.pEdge = pEdge;
        } else {
            CAITeamMoveFormationActionSetup kSetup(*pTeam, &kData, ChooseFormationType(nullptr), true, false, false, nullptr, true,
                    false, false, false, &_TargetFormation, false, nullptr, false, true, false, 0.0f, true, false, IDLE_NONE, false,
                    false);
            _LastMovementH = CAIResourceManager::Get().AllocAction(static_cast<CAITeamMoveFormationAction *>(nullptr), &kSetup);
            pTeam->QueueAction(_LastMovementH, AQT_LASTMOVE, this, false);
        }
    }
    ++pTeam->_MoveActionDepth;
    return true;
}

bool CAITeamCoverPortalAction::Process(float dt) {
    CAITeam *pTeam = GetTeam();
    if (_Data._ActionData.kBuddyTeam >= 0)
        pTeam = pTeam->_pBuddyTeams[_Data._ActionData.kBuddyTeam];
    if (!CAIAction::Process(dt))
        return false;
    if (_Data._ActionData.bHotMove) {
        for (auto *n = pTeam->_Soldiers.first; n; n = n->next) {
            CAISoldier *const pSoldier = n->info->_pActor ? n->info->_pActor->GetSoldierPtr() : nullptr;
            if (pSoldier && !pSoldier->IsOut() && CAISoldier::CloseToPoint(pSoldier->GetFeetPos(), _TargetFormation._Origin, 1.0f) &&
                    pSoldier->_pSoldier->_pAnim->_Mode == CHuman::MODE_IDLE)
                pSoldier->_bSelfPreservationLockout = 0;
        }
    }
    return true;
}

void CAITeamCoverPortalAction::ChildDied(CAIAction *pAction, TActionEndReason kReason) {
    if (kReason == AER_ABORTED || kReason == AER_ABORTED_CANCEL)
        End(AER_ABORTED);
}

bool CAITeamCoverPortalAction::End(TActionEndReason kReason) {
    CAITeam *const pRoot = GetTeam();
    if (!pRoot)
        return true;
    const CAIManager::ActionData &kData = _Data._ActionData;
    CAITeam *const pTeam = kData.kBuddyTeam >= 0 ? pRoot->_pBuddyTeams[kData.kBuddyTeam] : pRoot;
    if (_bKillProof)
        return true;
    if (kData.bLiveForm) {
        CAIAction::End(AER_COMPLETED);
        return true;
    }
    if (_bRegroupWhenDone && _bWaitingToRegroup) {
        if (!CoveringFireInPosition())
            return false;
        pTeam->GetRoot()->_bBuddiesMoved = 0;
        CAIAction::End(kReason);
        return true;
    }
    pTeam->SetSelfPreservationLockoutDeep(false);
    if (kReason != AER_COMPLETED && !kData.bWasSplit)
        pTeam->GetRoot()->_bBuddiesMoved = 0;
    pRoot->SetTempInvincibleDeep(false);
    if (!_bReturnedControl) {
        _bReturnedControl = 1;
        --pTeam->_MoveActionDepth;
    }
    if (!kData.bHotMove && _pPortalEdge->IsIndoor() && kReason == AER_COMPLETED) {
        // Inside, both buddy teams' leaders watch the ways in
        const bool bBuddyTeam = pTeam->IsBuddyTeam();
        CAISoldier *pFirst = (bBuddyTeam || !pRoot->_pBuddyTeams[0] ? pTeam : pRoot->_pBuddyTeams[0])->GetLeader();
        if (!pFirst && !bBuddyTeam)
            pFirst = pRoot->GetLeader();
        CAISoldier *const pSecond = bBuddyTeam || !pRoot->_pBuddyTeams[1] ? nullptr : pRoot->_pBuddyTeams[1]->GetLeader();
        if (pFirst && !pFirst->IsOut() && !CAIRSPManager::Get().IsAnyEnemyWithinShortRange(pFirst->_pCore))
            CoveringFire(pFirst, 0);
        if (pSecond && !pSecond->IsOut() && !CAIRSPManager::Get().IsAnyEnemyWithinShortRange(pSecond->_pCore))
            CoveringFire(pSecond, 1);
        if (_bRegroupWhenDone) {
            _bWaitingToRegroup = 1;
            return false;
        }
    }
    CAIAction::End(kReason);
    return true;
}

void CAITeamCoverPortalAction::CoveringFire(CAISoldier *pSoldier, int iHandleIndex) {
    const unsigned short fPos = pSoldier->_FormationPos;
    CFireSectorCone pseudoCone;
    ZeroVector3 pseudoTarget;
    const ZeroVector3 vFeet = pSoldier->GetFeetPos();
    CAICellEdge *const pFiringEdge = pSoldier->_pCellEdge;
    if (pFiringEdge->IsCover() && pFiringEdge->_typeParm >= 10.0f) {
        CAICellEdge *pNewEdge = pFiringEdge;
        CAICellmap::Get().GetEdgeDataNearPoint(vFeet, nullptr, nullptr, nullptr, nullptr, &pNewEdge, nullptr, nullptr, nullptr, nullptr,
                nullptr);
        if (!pNewEdge)
            return;
    }
    if (!ComputePortalCoveringData(vFeet, pFiringEdge, pseudoTarget, pseudoCone)) {
        End(AER_COMPLETED);
        return;
    }
    if ((_TargetFormation._StandardType == CAIFormationManager::CORNERFIRE && fPos != 3 && fPos != 2 && !_bSingle) ||
            _TargetFormation._bCornerFireFail) {
        _bFiring[fPos] = true;
        return;
    }
    CAIActionHandle *const pHandle = iHandleIndex ? &_CornerF2H : &_CornerF1H;
    CAICellEdge *pEdge = nullptr;
    bool bFlipped = false;
    if (CAITeamFireAction::IsCornerFire(nullptr, pseudoCone, false, &pEdge, &bFlipped, nullptr, nullptr, nullptr, nullptr, false,
                nullptr, true, 1.0f, false)) {
        if (pSoldier->_pSoldier->_pAnim->_Mode != CHuman::MODE_IDLE)
            return;
        CAISoldierFireActionSetup kCornerF1S(pSoldier, pseudoTarget, MODE_CORNER, pSoldier->GetFeetPos(), false, &bFlipped, 0.0f,
                nullptr, false, true, false, false, nullptr, pseudoCone._fDotArc, nullptr, BT_ANY, false, false, false, false, false,
                false, WEAPON_NONE, false, -1, FIRE_NORMAL, false, false, true, false, false, false, false, 1.0f, true, false, 0.0f,
                nullptr, true, nullptr, nullptr, nullptr);
        *pHandle = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierFireAction *>(nullptr), &kCornerF1S);
        pSoldier->QueueAction(*pHandle, AQT_ANYFIRE, nullptr, false);
        _bFiring[fPos] = true;
        return;
    }
    // No corner to fire from: the man covers the way he looks
    _bFiring[fPos] = true;
    CAIManager::ActionData kActionData;
    kActionData.bLiveForm = 0;
    kActionData.bPreferAtomic = 0;
    kActionData.Target = pSoldier->GetFeetPos();
    kActionData.pEdge = pSoldier->_pCellEdge;
    kActionData.bHotMove = 0;
    kActionData.pIndividual = pSoldier->_pCore;
    kActionData.kBuddyTeam = -1;
    CFireSectorCone kCone;
    kCone._CenterV = pSoldier->GetStopFacing();
    kCone._Origin = pSoldier->GetEyePos(false, false);
    kCone._fDotArc = CRulesManager::Get().FIRING_SECTORDOT;
    CAITeamCoverWindowActionSetup setup(pSoldier->GetTeam(), &kActionData, kCone, false, false);
    CAIActionHandle actionH = CAIResourceManager::Get().AllocAction(static_cast<CAITeamCoverWindowAction *>(nullptr), &setup);
    pSoldier->GetTeam()->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
}

bool CAITeamCoverPortalAction::CoveringFireInPosition() {
    for (CAIActionHandle *const pHandle : {&_CornerF1H, &_CornerF2H}) {
        CAIAction *const pAction = CAIResourceManager::Get().GetActionPtrFromHandle(*pHandle);
        if (!pAction || pAction->_bFinished)
            continue;
        if (CAISoldierFireAction *const pFire = pAction->GetSoldierFirePtr())
            if (pFire->_State == CAISoldierFireAction::STATE_INIT || pFire->_State == CAISoldierFireAction::STATE_MOVINGINTOPOS)
                return false;
        if (CAISoldierCoverWindowAction *const pWindow = pAction->GetSoldierCoverWindowPtr())
            if (!pWindow->InPosition())
                return false;
    }
    return true;
}

bool CAITeamCoverPortalAction::ComputeNearDestination() {
    bool bHiV;
    _OriginalFormationTarget =
            ChoosePortalSide(_pOriginalPortalEdge, bHiV, &_pOriginalFireFromEdge, _Data._ActionData.pEdge, false);
    CAIManager::Get().SnapPoint(_OriginalFormationTarget, _OriginalFormationTarget);
    return true;
}

ZeroVector3 CAITeamCoverPortalAction::ChoosePortalSide(CAICellEdge *pEdge, bool &bOutHiV, CAICellEdge **ppOutEdge,
        CAICellEdge *pFireFromEdge, bool bPretendFar) {
    CAITeam *const pTeam = GetTeam();
    // A little out of the opening and to the side of each of its ends
    const ZeroVector3 vAlong = Normalize(pEdge->_v2 - pEdge->_v1) * 0.2f;
    const ZeroVector3 vOut = pEdge->GetNormal() * 0.2f;
    ZeroVector3 vPoint1 = pEdge->_v1 + vOut - vAlong;
    ZeroVector3 vPoint2 = pEdge->_v2 + vOut + vAlong;
    CAICellmap &kCellmap = CAICellmap::Get();
    CAIManager::Get().SnapPoint(vPoint1, pTeam->GetLeader()->GetFeetPos());
    CAIManager::Get().SnapPoint(vPoint2, pTeam->GetLeader()->GetFeetPos());
    CAICell *const pCell1 = kCellmap.GetCell(vPoint1, nullptr, 2.0f);
    CAICell *const pCell2 = kCellmap.GetCell(vPoint2, nullptr, 2.0f);
    CAICellEdge *pEdge1 = nullptr;
    CAICellEdge *pEdge2 = nullptr;
    kCellmap.GetEdgeDataNearPoint(vPoint1, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &pEdge1, nullptr, nullptr, nullptr);
    kCellmap.GetEdgeDataNearPoint(vPoint2, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &pEdge2, nullptr, nullptr, nullptr);
    const bool bNearPortal = !bPretendFar && _Data._bNearPortal;
    // The nearer end with a wall long enough to stand at
    bOutHiV = true;
    if (pCell1 && pEdge1 && !pEdge1->IsWorldEdge() && Distance(pEdge1->_v1, pEdge1->_v2) > 1.5f &&
            (!bNearPortal || pEdge1 == pFireFromEdge)) {
        const float d1 = Distance(vPoint1, pTeam->GetLeader()->GetFeetPos());
        const float d2 = Distance(vPoint2, pTeam->GetLeader()->GetFeetPos());
        if (d2 > d1 || !pCell2 || !pEdge2 || pEdge2->GetLength() < 1.5f || pEdge2->IsWorldEdge() ||
                (bNearPortal && pEdge2 != pFireFromEdge))
            bOutHiV = false;
    }
    const ZeroVector3 &vPoint = bOutHiV ? vPoint2 : vPoint1;
    kCellmap.GetEdgeDataNearPoint(vPoint, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, ppOutEdge, nullptr, nullptr, nullptr);
    return vPoint;
}

bool CAITeamCoverPortalAction::ComputeDestination() {
    CAIManager::ActionData &kData = _Data._ActionData;
    ZeroVector3 *pCorner;
    if (!CAICellmap::Get().GetEdgeDataNearPoint(kData.Target, nullptr, nullptr, nullptr, &pCorner, &_pPortalEdge, nullptr, nullptr,
                nullptr, nullptr, nullptr))
        return false;
    _PortalCorner = *pCorner;
    _pOriginalPortalEdge = _Data._bNearPortal ? _pPortalEdge : kData.pEdge;
    _OriginalTarget = kData.Target;
    if (!_Data._bNearPortal)
        _pPortalEdge = kData.pEdge;
    _pPortalCell = _pPortalEdge->_pOtherCell->GetEdge(_pPortalEdge->_OtherEdgeIndex)->GetParentCell(nullptr);
    const unsigned char kStartIndex = (_pPortalEdge->_OtherEdgeIndex + 2) & 3;
    CAICell *const pOtherCell = _pPortalCell->GetEdge(kStartIndex)->_pOtherCell;
    CAICellEdge *const pOtherEdge = pOtherCell->GetEdge(_pPortalCell->GetEdge(kStartIndex)->_OtherEdgeIndex);
    CAICellEdge *pOtherFireFromEdge = CAICellmap::Get().FindSharedClosedEdge(pOtherCell, pOtherEdge, kData.bHiV, nullptr, nullptr);
    bool bHiV;
    CAICellEdge *pJunk;
    ZeroVector3 kOtherTarget = ChoosePortalSide(pOtherEdge, bHiV, &pJunk, pOtherFireFromEdge, true);
    if (bHiV != kData.bHiV)
        pOtherFireFromEdge = CAICellmap::Get().FindSharedClosedEdge(pOtherCell, pOtherEdge, bHiV, nullptr, nullptr);
    if (_Data._bNearPortal) {
        _pFarPortalEdge = pOtherEdge;
        return true;
    }
    if (kData.bHotMove)
        kOtherTarget = (pOtherEdge->_v2 + pOtherEdge->_v1) * 0.5f +
                pOtherEdge->GetNormal() *
                        (CAITuning::Get().FORMATION_LINEFORMATIONSPACING + CAITuning::Get().FORMATION_EDGESELECTIONSNAPDISTANCE);
    _PortalCorner = bHiV ? pOtherFireFromEdge->_v1 : pOtherFireFromEdge->_v2;
    _pFarPortalEdge = _pPortalEdge;
    _pPortalEdge = pOtherEdge;
    kData.pEdge = pOtherFireFromEdge;
    kData.Target = kOtherTarget;
    return true;
}

bool CAITeamCoverPortalAction::ComputePortalCoveringData(const ZeroVector3 &vFiringPos, CAICellEdge *pFiringEdge,
        ZeroVector3 &outTarget, CFireSectorCone &outCone) {
    if (pFiringEdge->IsCover() && pFiringEdge->_typeParm >= 10.0f)
        CAICellmap::Get().GetEdgeDataNearPoint(vFiringPos, nullptr, nullptr, nullptr, nullptr, &pFiringEdge, nullptr, nullptr, nullptr,
                nullptr, nullptr);
    outTarget = (pFiringEdge->_v1 + pFiringEdge->_v2) * 0.5f - pFiringEdge->GetNormal();
    outTarget.y = pFiringEdge->GetPlane() + 1.4f;
    if (pFiringEdge->IsPortal()) {
        CAICellEdge *const pFarEdge = ThroughPortal(pFiringEdge);
        outTarget = (pFarEdge->_v1 + pFarEdge->_v2) * 0.5f;
        outTarget.y = pFarEdge->GetPlane() + 1.4f;
    }
    const ZeroVector3 kPseudoEyePos(vFiringPos.x, pFiringEdge->GetPlane() + 1.4f, vFiringPos.z);
    outCone._CenterV = (outTarget - kPseudoEyePos).GetNormalize();
    outCone._Origin = kPseudoEyePos;
    outCone._bActive = 1;
    outCone._fDotArc = COVERPORTAL_SECTORARC;
    return true;
}

bool CAITeamCoverPortalAction::IsAtPortal(CAITeam *pTeam) {
    CAISoldier *const pLeader = pTeam->GetLeader();
    if (!CAISoldier::CloseToPoint(pLeader->GetFeetPos(), _OriginalTarget, 2.0f))
        return false;
    for (auto *n = pTeam->_Soldiers.first; n; n = n->next) {
        CAISoldier *const pSoldier = n->info->_pActor ? n->info->_pActor->GetSoldierPtr() : nullptr;
        if (pSoldier && !pSoldier->IsLeader() && !CAISoldier::CloseToPoint(pLeader->GetFeetPos(), pSoldier->GetFeetPos(), 5.0f))
            return false;
    }
    return true;
}

CAIFormationManager::TFormationType CAITeamCoverPortalAction::ChooseFormationType(CAICellEdge *pEdge) {
    if (_Data._ActionData.bHotMove)
        return CAIFormationManager::LANDING;
    return !_pOriginalPortalEdge->IsIndoor() && _pPortalEdge->IsIndoor() ? CAIFormationManager::ROOM
                                                                         : CAIFormationManager::FILE_LEADERFRONT;
}

void CAITeamCoverPortalActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    _ActionData.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _Flags);
}

void CAITeamCoverPortalAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    _TargetFormation.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _CornerF1H, _CornerF2H, _LastMovementH);
    LoadSave_Pointers(pStream, pass, _pSwapper);
    LoadSave_Values(pStream, pass, _PortalCorner, _pPortalEdge, _pFarPortalEdge);
    CRC kPortalCell = _pPortalCell ? _pPortalCell->GetName() : CRC();
    LoadSave_Values(pStream, pass, kPortalCell);
    if (pass == LSP_LOAD)
        _pPortalCell = CAICellmap::Get().FindCellByName(kPortalCell);
    LoadSave_Values(pStream, pass, _pOriginalPortalEdge, _pOriginalFireFromEdge, _OriginalTarget, _OriginalFormationTarget, _StartPos,
            _pStartEdge, _StartBreachIndex, _bFiring, _Flags);
}

CAITeamCoverPortalAction *CAITeamCoverPortalAction::GetCoverPortalPtr() {
    return this;
}

CAICell *CAITeamCoverPortalAction::GetCoveredCell() {
    UNPORTED_RETURN("CAITeamCoverPortalAction::GetCoveredCell", CAICell *);  // inlined
}

bool CAITeamCoverPortalAction::IsSingle() {
    return _bSingle != 0;  // inlined
}

CAITeam *CAITeamCoverPortalAction::GetRootTeam() {
    return GetTeam()->GetRoot();
}

CAITeamCoverPortalActionSetup::CAITeamCoverPortalActionSetup() {}

CAITeamCoverPortalActionSetup::CAITeamCoverPortalActionSetup(CAITeam *pTeam, CAIManager::ActionData *pActionData,
        bool bNearPortal)
    : CAIActionSetup(pTeam) {
    _ActionData = *pActionData;
    _bNearPortal = bNearPortal;
    if (_ActionData.bLiveForm)
        _bVirtual = true;
}

CRC CAITeamCoverPortalAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAITeamCoverPortalAction::GetDebugName() const {
    return "CAITeamCoverPortalAction";
}

CAIAction *CAITeamCoverPortalAction::CreateNewInstance() {
    return new CAITeamCoverPortalAction;
}

CAIFormation *CAITeamCoverPortalAction::GetTargetFormation() {
    return &_TargetFormation;
}

TAIActionQueueType CAITeamCoverPortalAction::GetDefaultQueue() {
    return AQT_ANYMOVE;
}

CAITeam *CAITeamCoverPortalAction::GetWorkingTeam() {
    const int kBuddyTeam = _Data._ActionData.kBuddyTeam;
    CAITeam *const pRoot = GetTeam()->GetRoot();
    return kBuddyTeam >= 0 ? pRoot->_pBuddyTeams[kBuddyTeam] : pRoot;
}

}  // namespace fswth
