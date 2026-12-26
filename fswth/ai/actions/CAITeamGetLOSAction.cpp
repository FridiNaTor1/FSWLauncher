#include "fswth/ai/actions/CAITeamGetLOSAction.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAITeamAvoider.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierGetLOSAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroIntersections.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/LoadSaveList.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/managers/CRulesCache.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static const float TWOMIDDLEDOWNRANGECUTOFF = 0.6f;
[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAITeamGetLOSAction::CreateNewInstance, "CAITeamGetLOSAction");
CRC CAITeamGetLOSAction::_TypeName;

bool CAITeamGetLOSAction::Init(CAITeamGetLOSActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    CAITeam *pTeam = GetTeam();
    _pFrontShooter = nullptr;
    _bBringUp = false;
    if (!_Data._bUseSearchArea)
        _Data._bUseTeamAvoider = false;
    for (CAIGetLOSPrediction &kPrediction : _Predictions) {
        kPrediction.pSoldier = nullptr;
        kPrediction.futurePos = ZeroVector3(0.0f, 0.0f, 0.0f);
        kPrediction.futurePostureHeight = 0;
        kPrediction.bInitialized = false;
    }
    if (_Data._bLockThreatAssignments)
        pTeam->_ThreatPool._bLocked = true;
    return true;
}

bool CAITeamGetLOSAction::Begin() {
    CAIAction::Begin();
    CAITeam *pTeam = GetTeam();

    // The middle of the sectors in use
    ZeroVector3 kMeanSector(0.0f, 0.0f, 0.0f);
    int nSectors = 0;
    for (const CFireSectorCone &kSector : _Data._FireSectors) {
        if (!kSector._bActive)
            continue;
        kMeanSector.x = kSector._CenterV.x + kMeanSector.x;
        kMeanSector.y = kSector._CenterV.y + kMeanSector.y;
        kMeanSector.z = kMeanSector.z + kSector._CenterV.z;
        nSectors++;
    }
    bool bHaveMean = false;
    if (nSectors > 0) {
        const float fInv = 1.0f / float(nSectors);
        kMeanSector = ZeroVector3(kMeanSector.x * fInv, kMeanSector.y * fInv, kMeanSector.z * fInv);
        const float fLengthSq =
                kMeanSector.x * kMeanSector.x + kMeanSector.z * kMeanSector.z + kMeanSector.y * kMeanSector.y;
        if (Zero_sqrt(fLengthSq) > 0.01f) {
            kMeanSector = kMeanSector.GetNormalizeXZ();
            bHaveMean = true;
        }
    }

    const ZeroVector3 vCentroid =
            _Data._bUseFailureFormation ? _Data._FailureFormation.GetCentroid() : pTeam->GetCentroid();
    const ZeroVector3 vDefence = bHaveMean ? -kMeanSector : pTeam->GetLeader()->GetStopFacing();
    // The far end of the line that the men without a sector are sorted along
    const ZeroVector3 vSideEnd(
            (0.0f - vDefence.z) * 100.0f + vCentroid.x, vCentroid.y, vCentroid.z + vDefence.x * 100.0f);

    ZeroList<CCore *> soldiers;
    for (auto *n = pTeam->_Soldiers.GetFirst(); n; n = n->next) {
        CAISoldier *pSoldier = n->info->GetAISoldier();
        if (!pSoldier)
            continue;
        soldiers.Append(n->info);
        _Predictions[pSoldier->_FormationPos].pSoldier = pSoldier;
        pSoldier->_t = 0.0f;
    }

    // A man who stands in the line of another goes behind him in the list, everybody else behind the first
    ZeroList<CCore *> sortedSoldiers, kDefenders;
    for (auto *sit = soldiers.GetFirst(); sit; sit = sit->next) {
        CAISoldier *pSoldier = sit->info->GetAISoldier();
        const int iPos = pSoldier->_FormationPos;
        const bool bActive = _Data._FireSectors[iPos]._bActive;
        const ZeroVector3 worldPos = pSoldier->GetWorldPos();
        const ZeroVector3 kTarget = _Data._TargetPoints[iPos];
        const ZeroVector3 kToTarget = (kTarget - worldPos).GetNormalizeXZ();
        pSoldier->_bUserFlag = true;
        if (!bActive) {
            ZeroVector3 vIP(0.0f, 0.0f, 0.0f);
            ZeroPointRayDistance(pSoldier->GetFeetPos(), vCentroid, vSideEnd, vIP);
            const float dx = vIP.x - vSideEnd.x, dy = vIP.y - vSideEnd.y, dz = vIP.z - vSideEnd.z;
            pSoldier->_t = Zero_sqrt(dx * dx + dy * dy + dz * dz);
            kDefenders.InsertSortedFunc(sit->info, SortCompareCAIActors);
            continue;
        }
        ZeroList<CCore *>::Node *pInsertionPoint = sortedSoldiers.GetFirst();
        for (auto *n = sortedSoldiers.GetFirst(); n; n = n->next) {
            ZeroVector3 kBlockerPos = n->info->GetAISoldier()->GetWorldPos();
            const ZeroVector3 kToBlocker = (kBlockerPos - worldPos).GetNormalizeXZ();
            if (kToBlocker.x * kToTarget.x + kToBlocker.z * kToTarget.z < 0.0f)
                continue;
            kBlockerPos.y = 0.0f;
            ZeroVector3 kPointOnSeg;
            ZeroPointRayDistance(kBlockerPos, worldPos, kTarget, kPointOnSeg);
            const float dx = kPointOnSeg.x - kBlockerPos.x, dz = kPointOnSeg.z - kBlockerPos.z;
            if (Zero_sqrt(dx * dx + dz * dz) <= 1.0f)
                pInsertionPoint = n;
        }
        if (pInsertionPoint)
            sortedSoldiers.InsertAfter(sit->info, pInsertionPoint);
        else
            sortedSoldiers.Append(sit->info);
    }
    for (auto *n = kDefenders.GetFirst(); n; n = n->next)
        sortedSoldiers.Prepend(n->info);

    int iDefenders = 0;
    for (auto *n = sortedSoldiers.GetFirst(); n; n = n->next) {
        CAISoldier *pSoldier = n->info->GetAISoldier();
        if (pSoldier && !_Data._FireSectors[pSoldier->_FormationPos]._bActive)
            iDefenders++;
    }

    unsigned short nShooter = 0;
    CAIActionHandle prevAction;
    for (auto *it = sortedSoldiers.GetFirst(); it; it = it->next) {
        CAISoldier *pSoldier = it->info->GetAISoldier();
        const int iPos = pSoldier->_FormationPos;
        const bool bActive = _Data._FireSectors[iPos]._bActive;
        bool bSkip = false;
        for (auto *n = _Data._SkipList.GetFirst(); n && !bSkip; n = n->next)
            bSkip = n->info == it->info;
        if (bSkip)
            continue;

        ZeroVector3 failurePos = pSoldier->GetFeetPos();
        ZeroVector3 failureDir(0.0f, 0.0f, 0.0f);
        const bool bUseFormation = _Data._bUseFailureFormation;
        if (bUseFormation) {
            failurePos = _Data._FailureFormation._Offsets[iPos] + _Data._FailureFormation._Origin;
            failureDir = _Data._FailureFormation._Facings[iPos];
        }
        const bool bUseDefence = !bActive && _Data._bAutoDefenders;
        if (bUseDefence) {
            // Along a wall in single file the outer men look past the ends, everybody else away from the middle
            CAICellEdge *pEdge = pSoldier->_pCellEdge;
            ZeroVector3 kEdgeVec = pEdge ? pEdge->GetEdgeVector() : ZeroVector3(0.0f, 0.0f, 0.0f);
            if (pEdge && pTeam->IsSingleFile(kEdgeVec, bUseFormation ? &_Data._FailureFormation : nullptr) &&
                    std::fabs((0.0f - vDefence.x) * kEdgeVec.x + kEdgeVec.y * (0.0f - vDefence.y) +
                            (0.0f - vDefence.z) * kEdgeVec.z) > 0.8f) {
                const bool bOuter = iPos == 1 || iPos == 3;
                if (iDefenders == 2 && bOuter)
                    failureDir = pEdge->GetNormal() + vDefence;
                else if (iDefenders == 3 && bOuter)
                    failureDir = pEdge->GetNormal();
                else
                    failureDir = vDefence;
                const float fLengthSq =
                        failureDir.x * failureDir.x + failureDir.z * failureDir.z + failureDir.y * failureDir.y;
                const float fLength = Zero_sqrt(fLengthSq);
                const float fInv = fLength == 0.0f ? 0.0f : 1.0f / fLength;
                failureDir = ZeroVector3(fInv * failureDir.x, failureDir.y * fInv, failureDir.z * fInv);
            } else {
                failureDir = (failurePos - vCentroid).GetNormalizeXZ();
            }
        }

        ZeroVector3 *pSearchArea = _Data._bUseSearchArea ? &_Data._SearchArea : nullptr;
        CAISoldierGetLOSActionSetup losS(pSoldier, &_Data._TargetPoints[iPos],
                CAIResourceManager::Get().BuildHandleForAction(this), _pFrontShooter, float(nShooter),
                _Data._bAllowCover, &prevAction, pSearchArea, pSearchArea, _Data._bStayInCover, _Data._bForceFacing,
                bUseFormation ? &failurePos : nullptr, !bUseFormation && bActive ? nullptr : &failureDir, true,
                MOVE_TELEPORT, pSoldier->_FireSectorCone._bActive ? pSoldier->_FireSectorCone._fDotArc : -1.5f,
                _Data._bAllowMovement, _Data._bAllowMovement, _Data._bStayLow, false,
                _Data._bForceFailureDir || bUseDefence, !bActive, false);
        losS._bHaveActionData = true;
        losS._ActionData = _Data._ActionData;
        losS._bFireEnRoute = _Data._ActionData.bHotMove;
        CAIActionHandle actionH =
                CAIResourceManager::Get().AllocAction(static_cast<CAISoldierGetLOSAction *>(nullptr), &losS);
        pSoldier->QueueAction(actionH, AQT_DEFAULT, this, false);
        prevAction = actionH;
        _GetLOSActions.Append(actionH);
        if (!bActive) {
            pSoldier->_bSelfPreservationLockout = false;
            pSoldier->_bAllowSelfPreservation = true;
        }
        if (nShooter == 0)
            _pFrontShooter = pSoldier;
        nShooter++;
    }
    if (_Dependencies.GetCount() == 0)
        End(AER_COMPLETED);
    return true;
}

bool CAITeamGetLOSAction::Process(float dt) {
    if (!CAIAction::Process(dt))
        return false;
    bool bDecided = true;
    for (auto *n = _Dependencies.GetFirst(); n && bDecided; n = n->next) {
        auto *pAction = static_cast<CAISoldierGetLOSAction *>(n->info.GetPtr());
        bDecided = !pAction || pAction->_bMadeDecision;
    }
    if (bDecided && !_bBringUp) {
        if (_Data._bUseTeamAvoider && !_TeamAvoider._bReady)
            _TeamAvoider.Setup(_TeamHandle, _Data._SearchArea, _Data._FailureFormation, this, true, false);
        _bBringUp = true;
    }
    _TeamAvoider.Update(dt);
    return true;
}

bool CAITeamGetLOSAction::End(TActionEndReason reason) {
    CAIAction::End(reason);
    if (CAITeam *pTeam = GetTeam())
        pTeam->_ThreatPool._bLocked = false;
    return true;
}

CAISoldierPathAction *CAITeamGetLOSAction::GetPathAction(CAISoldier *pSoldier) {
    for (auto *n = _GetLOSActions.GetFirst(); n; n = n->next) {
        auto *pAction = static_cast<CAISoldierGetLOSAction *>(n->info.GetPtr());
        if (pAction && pAction->GetActor() == pSoldier)
            return static_cast<CAISoldierPathAction *>(pAction->_PathAction.GetPtr());
    }
    return nullptr;
}

ZeroVector3 CAITeamGetLOSAction::FindRearPosition(CAISoldier *pSoldier) {
    CAITeam *pTeam = GetTeam();
    if (!_Data._bUseSearchArea) {
        const ZeroVector3 kLeaderFeet = pTeam->GetLeader()->GetFeetPos();
        const ZeroVector3 kFeet = pSoldier->GetFeetPos();
        if (std::fabs(kFeet.x - kLeaderFeet.x) <= 5.0f && std::fabs(kFeet.y - kLeaderFeet.y) <= 5.0f &&
                std::fabs(kFeet.z - kLeaderFeet.z) <= 5.0f &&
                CRulesManager::Get().GetTotalCoverage(pSoldier, nullptr, nullptr, false) > COVERAGE_PRONE)
            return pSoldier->GetFeetPos();
    }
    CAISoldier *pFurthest = nullptr;
    float furthestDist = -1e36f;
    for (auto *n = pTeam->_Soldiers.GetFirst(); n; n = n->next) {
        CAISoldier *pOther = n->info->GetAISoldier();
        if (!pOther || pOther == pSoldier || !HavePrediction(pOther))
            continue;
        const ZeroVector3 v = GetFuturePos(pOther) - _Data._TargetPoints[0];
        const float fDist = Zero_sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        if (fDist > furthestDist) {
            furthestDist = fDist;
            pFurthest = pOther;
        }
    }
    if (!pFurthest)
        return pSoldier->GetFeetPos();
    // A metre behind the last man
    const ZeroVector3 furthestFeet = GetFuturePos(pFurthest);
    ZeroVector3 further = furthestFeet + (furthestFeet - _Data._TargetPoints[0]).GetNormalizeXZ();
    if (!CAICellmap::Get().GetCell(further, nullptr, 2.0f))
        further = furthestFeet;
    ZeroList<ZeroVector3> taken;
    GetPredictedPositionList(taken);
    return pSoldier->FindTarget(further, CAITuning::Get().FORMATION_LINEFORMATIONSPACING, false, &taken);
}

void CAITeamGetLOSAction::BringUpRear() {
    CAITeam *pTeam = GetTeam();
    for (auto *n = pTeam->_Soldiers.GetFirst(); n; n = n->next) {
        CAISoldier *pSoldier = n->info->GetAISoldier();
        if (!pSoldier || _Data._FireSectors[pSoldier->_FormationPos]._bActive)
            continue;
        CAIActionHandle thisHandle = CAIResourceManager::Get().BuildHandleForAction(this);
        ZeroVector3 target = FindRearPosition(pSoldier);
        ZeroVector3 kDir = (_Data._TargetPoints[1] - target).GetNormalizeXZ();
        CAISoldierPathActionSetup setup(*pSoldier, target, kDir, MOVE_RUN, IDLE_KNL, false, &thisHandle, nullptr,
                true, false, false, false, false, false, nullptr, 0.0f);
        CAIActionHandle actionH =
                CAIResourceManager::Get().AllocAction(static_cast<CAISoldierPathAction *>(nullptr), &setup);
        pSoldier->QueueAction(actionH, AQT_DEFAULT, this, false);
    }
}

void CAITeamGetLOSAction::GetPredictedPositionList(ZeroList<ZeroVector3> &ioList) {
    for (const CAIGetLOSPrediction &kPrediction : _Predictions) {
        if (kPrediction.bInitialized)
            ioList.Prepend(kPrediction.futurePos);
    }
}

CAIGetLOSPrediction *CAITeamGetLOSAction::FindPrediction(CAISoldier *pSoldier) {
    for (CAIGetLOSPrediction &kPrediction : _Predictions) {
        if (kPrediction.pSoldier == pSoldier)
            return &kPrediction;
    }
    return nullptr;
}

bool CAITeamGetLOSAction::CanPredict(CAISoldier *pSoldier) {
    return FindPrediction(pSoldier) != nullptr;
}

bool CAITeamGetLOSAction::HavePrediction(CAISoldier *pSoldier) {
    // The original reads through null here and below for a man of another team
    const CAIGetLOSPrediction *pPrediction = FindPrediction(pSoldier);
    return pPrediction && pPrediction->bInitialized;
}

ZeroVector3 CAITeamGetLOSAction::GetFuturePos(CAISoldier *pSoldier) {
    const CAIGetLOSPrediction *pPrediction = FindPrediction(pSoldier);
    return pPrediction ? pPrediction->futurePos : ZeroVector3(0.0f, 0.0f, 0.0f);
}

int CAITeamGetLOSAction::GetFutureHeight(CAISoldier *pSoldier) {
    const CAIGetLOSPrediction *pPrediction = FindPrediction(pSoldier);
    return pPrediction ? pPrediction->futurePostureHeight : 0;
}

ZeroVector3 CAITeamGetLOSAction::GetFutureDir(CAISoldier *pSoldier) {
    const CAIGetLOSPrediction *pPrediction = FindPrediction(pSoldier);
    return pPrediction ? pPrediction->futureDir : ZeroVector3(0.0f, 0.0f, 0.0f);
}

bool CAITeamGetLOSAction::GetFutureHaveCone(CAISoldier *pSoldier) {
    const CAIGetLOSPrediction *pPrediction = FindPrediction(pSoldier);
    return pPrediction && pPrediction->futureHaveCone;
}

void CAITeamGetLOSAction::SetPrediction(CAISoldier *pSoldier, const ZeroVector3 &kPos, int kPostureHeight,
        const ZeroVector3 &kFacing, bool bHaveCone) {
    CAIGetLOSPrediction *pPrediction = FindPrediction(pSoldier);
    if (!pPrediction)
        return;
    pPrediction->bInitialized = true;
    pPrediction->futurePos = kPos;
    pPrediction->futurePostureHeight = kPostureHeight;
    pPrediction->futureDir = kFacing;
    pPrediction->futureHaveCone = bHaveCone;
}

bool CAITeamGetLOSAction::ClearToMove(CAISoldier *pS) {
    if (!_Data._bUseTeamAvoider)
        return true;
    return _TeamAvoider._bReady && _TeamAvoider.ClearToMove(pS);
}

void CAITeamGetLOSActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    for (auto &kItem : _FireSectors)
        kItem.LoadSave(pStream, pass);
    _FailureFormation.LoadSave(pStream, pass);
    LoadSave_PtrList(_SkipList, pStream, pass);
    _ActionData.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _TargetPoints, _SearchArea, _Flags);
}

void CAIGetLOSPrediction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    LoadSave_Pointers(pStream, pass, pSoldier);
    LoadSave_Values(pStream, pass, futurePos, futureDir, futurePostureHeight, futureHaveCone, bInitialized);
}

void CAITeamGetLOSAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    for (auto &kItem : _Predictions)
        kItem.LoadSave(pStream, pass);
    _TeamAvoider.LoadSave(pStream, pass);
    LoadSave_List(_GetLOSActions, pStream, pass, pass != LSP_LINK_SAVE && pass != LSP_LINK_LOAD);
    LoadSave_Pointers(pStream, pass, _pFrontShooter);
    LoadSave_Values(pStream, pass, _FocusDot, _Flags);
}

CAITeamGetLOSAction *CAITeamGetLOSAction::GetTeamGetLOSPtr() {
    return this;
}

CAISoldier *CAITeamGetLOSAction::GetFrontShooter() {
    return _pFrontShooter;  // inlined
}

CAITeamAvoider *CAITeamGetLOSAction::GetTeamAvoider() {
    return &_TeamAvoider;  // inlined
}

CAITeamGetLOSActionSetup::CAITeamGetLOSActionSetup() {}

CAITeamGetLOSActionSetup::CAITeamGetLOSActionSetup(CAITeam &Team, CAIManager::ActionData *pActionData,
        ZeroVector3 *pTargetArray, CFireSectorCone *pFireSectors, ZeroList<CCore *> &kSkipList, bool bAllowCover,
        ZeroVector3 *pSearchArea, bool bStayInCover, CAIFormation *pFailureFormation, bool bForceFacing,
        bool bUseTeamAvoider, bool bAllowMovement, bool bStayLow, bool bLockThreatAssignments,
        bool bForceFailureDir, bool bAutoDefenders)
    : CAIActionSetup(&Team) {
    _Flags = 0;
    _bAllowCover = bAllowCover;
    _bUseSearchArea = pSearchArea != nullptr;
    _bStayInCover = bStayInCover;
    _bUseFailureFormation = pFailureFormation != nullptr;
    _bForceFacing = bForceFacing;
    _bUseTeamAvoider = bUseTeamAvoider;
    _bAllowMovement = bAllowMovement;
    _bStayLow = bStayLow;
    _bLockThreatAssignments = bLockThreatAssignments;
    _bForceFailureDir = bForceFailureDir;
    _bAutoDefenders = bAutoDefenders;
    if (pSearchArea) {
        _SearchArea = *pSearchArea;
        _SearchArea.y = Team.GetLeader()->GetWorldPos().y;
    }
    if (pFailureFormation)
        _FailureFormation = *pFailureFormation;
    for (int i = 0; i < 5; i++) {
        _TargetPoints[i] = pTargetArray[i];
        _FireSectors[i] = pFireSectors[i];
    }
    for (auto *n = kSkipList.GetFirst(); n; n = n->next)
        _SkipList.Append(n->info);
    _ActionData = *pActionData;
}

CRC CAITeamGetLOSAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAITeamGetLOSAction::GetDebugName() const {
    return "CAITeamGetLOSAction";
}

CAIAction *CAITeamGetLOSAction::CreateNewInstance() {
    return new CAITeamGetLOSAction;
}

}  // namespace fswth
