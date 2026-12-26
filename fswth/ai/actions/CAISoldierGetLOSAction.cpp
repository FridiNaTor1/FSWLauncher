#include "fswth/ai/actions/CAISoldierGetLOSAction.h"

#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAIScanner.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actions/CAITeamGetLOSAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/threat/CAIThreat.h"
#include "fswth/ai/threat/CAIThreatTracker.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/managers/CRulesCache.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/runtime/unported.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

// Height class of a firing posture: 2 stands, 1 kneels, 0 anything else
static int HeightOfFiringPosture(TIdlePosture ePosture) {
    return ePosture == IDLE_STD_SIGHT ? 2 : ePosture == IDLE_KNL_SIGHT ? 1 : 0;
}

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAISoldierGetLOSAction::CreateNewInstance, "CAISoldierGetLOSAction");
CRC CAISoldierGetLOSAction::_TypeName;

bool CAISoldierGetLOSAction::Init(CAISoldierGetLOSActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Flags = 0;
    _Data = *pSetup;
    CAISoldier *const pSoldier = GetSoldier();
    _bTrivialPosture = false;
    _TrivialPosture = IDLE_KNL_SIGHT;
    _TrivialFacing = ZeroVector3(0.0f, 0.0f, 0.0f);
    _SyncDelay = pSoldier->CalcDesyncTime();
    _State = CLOSING;
    _bMadeDecision = false;
    if (pSoldier->GetWeapon() && pSoldier->GetWeapon()->IsMounted())
        _Data._bExternalPostureChoice = true;
    return true;
}

bool CAISoldierGetLOSAction::PosValid(ZeroVector3 &pos, bool bConsiderBlocking, bool bMakeItWork,
        TIdlePosture &needPosture, bool bNeedToShoot) {
    CAISoldier *const pSoldier = GetSoldier();
    needPosture = IDLE_KNL_SIGHT;
    if (_Data._pFrontShooter && Distance(pos, _Data._FrontShooterPos) > 6.0f)
        return false;

    const ZeroVector3 fakeEyePos(pos.x, pos.y + 1.5f, pos.z);
    bool bCouldSee = pSoldier->HaveLOS(_Data._Point, &fakeEyePos, true, false, !_Data._bIgnoreSmoke, false);
    if (!bCouldSee && fakeEyePos.y - _Data._Point.y > 2.0f)
        bCouldSee = true;
    CCoverZone *pZone = nullptr;
    if (CRulesManager::Get().GetCoverageByPos(pos, _Data._Point, pSoldier, &pZone, false, false) > COVERAGE_PRONE) {
        const bool bHaveMedCover = pZone->GetEdge(pos)->IsMedCover();
        if (bCouldSee && bNeedToShoot)
            needPosture = pSoldier->ChooseFiringPosture(bHaveMedCover, !bHaveMedCover, nullptr, false, FIRE_NORMAL,
                    false, false);
    }
    const ZeroVector3 fakeLowEyePos(pos.x, pos.y + 1.1f, pos.z);
    if (bNeedToShoot && needPosture == IDLE_KNL_SIGHT &&
            !pSoldier->HaveLOS(_Data._Point, &fakeLowEyePos, _Data._bFatLOS, false, !_Data._bIgnoreSmoke, false)) {
        if (!bCouldSee)
            return bMakeItWork;
        needPosture = IDLE_STD_SIGHT;
    }

    CAICell *const pCell = CAICellmap::Get().GetCell(pos, nullptr, 2.0f);
    if (!pCell)
        return false;
    float dToEdge = 0.0f;
    if (CAICellmap::Get().GetEdgeDataNearPoint(pos, nullptr, pCell, nullptr, nullptr, nullptr, &dToEdge, nullptr,
                nullptr, nullptr, nullptr) &&
            CAITuning::Get().FORMATION_EDGESELECTIONSNAPDISTANCE - 0.1f > dToEdge)
        return false;
    if (!pSoldier->_pCell || pSoldier->_pCell->IsIndoor() != pCell->IsIndoor())
        return false;

    ZeroList<CCore *> soldierList;
    if (!pSoldier->GetTeam()) {
        End(AER_COMPLETED);
        return true;
    }
    pSoldier->GetTeam()->GetRoot()->GetSoldiersDeep(soldierList, false);
    CAITeamGetLOSAction *const pTeamAction = static_cast<CAITeamGetLOSAction *>(_Data._TeamAction.GetPtr());
    const float fSpacing = CAITuning::Get().FORMATION_LINEFORMATIONSPACING - 0.15f;

    // Not on top of the others, and not behind one who stands in the line of fire
    for (auto *pNode = soldierList.GetFirst(); pNode; pNode = pNode->next) {
        CAISoldier *const pOther = pNode->info->GetAISoldier();
        if (!pOther || pOther == pSoldier)
            continue;
        const bool bPredicted = pTeamAction && pTeamAction->CanPredict(pOther);
        if (bPredicted && !pTeamAction->HavePrediction(pOther))
            continue;
        ZeroVector3 opos = bPredicted ? pTeamAction->GetFuturePos(pOther) : pOther->GetWorldPos();
        const int iHeight = bPredicted ? pTeamAction->GetFutureHeight(pOther) : pOther->GetPostureHeight();
        ZeroVector3 toOther(opos.x - pos.x, 0.0f, opos.z - pos.z);
        toOther.Normalize();
        ZeroVector3 facing(_Data._Point.x - pos.x, 0.0f, _Data._Point.z - pos.z);
        facing.Normalize();
        if (fSpacing > Distance(pos, opos))
            return bMakeItWork;
        if (!bNeedToShoot)
            continue;
        const float fDot = toOther.x * facing.x + toOther.z * facing.z + toOther.y * facing.y;
        if (fDot > CAISoldier::GetFratricideDot(pos, opos) - 0.1f && 4.5f > Distance(pos, opos)) {
            if (iHeight >= 2)
                return bMakeItWork;
            needPosture = iHeight == 1 || needPosture == IDLE_STD_SIGHT ? IDLE_STD_SIGHT : IDLE_KNL_SIGHT;
        }
    }

    // And not in the line of fire of one who has his place already
    if (bConsiderBlocking) {
        for (auto *pNode = soldierList.GetFirst(); pNode; pNode = pNode->next) {
            CAISoldier *const pOther = pNode->info->GetAISoldier();
            if (!pOther || pOther == pSoldier || !pTeamAction || !pTeamAction->CanPredict(pOther) ||
                    !pTeamAction->HavePrediction(pOther) || !pTeamAction->GetFutureHaveCone(pOther))
                continue;
            ZeroVector3 opos = pTeamAction->GetFuturePos(pOther);
            const int iHeight = pTeamAction->GetFutureHeight(pOther);
            const ZeroVector3 facing = pTeamAction->GetFutureDir(pOther);
            ZeroVector3 toUs(pos.x - opos.x, 0.0f, pos.z - opos.z);
            toUs.Normalize();
            const float fDot = toUs.x * facing.x + toUs.z * facing.z + toUs.y * facing.y;
            if (fDot > CAISoldier::GetFratricideDot(pos, opos) - 0.1f &&
                    (needPosture != IDLE_KNL_SIGHT || iHeight <= 1))
                return bMakeItWork;
        }
    }
    return true;
}

bool CAISoldierGetLOSAction::FindPos(ZeroVector3 &outP, TIdlePosture &needPosture) {
    const float dToTeam = _Data._pFrontShooter ? (_Data._SearchArea - _Data._FrontShooterPos).GetLength() : 0.0f;
    ZeroVector3 searchRoot = _Data._SearchArea;
    CAISoldier *const pSoldier = GetSoldier();
    if (_Data._bUseSearchArea && !_Data._bAllowMovement) {
        if (!_Data._bUseFailurePos)
            return false;
        PosValid(_Data._FailurePos, false, true, needPosture, !_Data._bClearOut);
        outP = _Data._FailurePos;
        return true;
    }
    if (dToTeam > 6.0f) {
        const ZeroVector3 vDir = (_Data._FrontShooterPos - _Data._Point).GetNormalizeXZ();
        searchRoot = _Data._FrontShooterPos + vDir * _Data._FrontShooterDistance;
    }
    const float dToP = (searchRoot - _Data._Point).GetLength();
    if (1.0f > dToP)
        return false;
    const float fInverse = 1.0f / dToP;
    const float angleCheckInc = Zero_asin(CAITuning::Get().FORMATION_LINEFORMATIONSPACING * 0.25f * fInverse);
    const float maxHalfArc = Zero_atan2(fInverse * 7.0f, 1.0f);
    CAIManager &kManager = CAIManager::Get();
    if (pSoldier == kManager._pTrackSoldier)
        kManager._ExtraPoints.RemoveAll();

    // Along the arc around the target, to both sides in turn
    float checkAngle = angleCheckInc;
    do {
        for (int i = 0; i < 2; ++i) {
            const float fSin = Zero_sin(checkAngle), fCos = Zero_cos(checkAngle);
            const float dx = searchRoot.x - _Data._Point.x, dz = searchRoot.z - _Data._Point.z;
            ZeroVector3 checkPos(fCos * dx + fSin * dz + _Data._Point.x,
                    (searchRoot.y - _Data._Point.y) + _Data._Point.y, fCos * dz - fSin * dx + _Data._Point.z);
            if (pSoldier == kManager._pTrackSoldier)
                kManager._ExtraPoints.Prepend(checkPos);
            needPosture = IDLE_NONE;
            if (PosValid(checkPos, true, false, needPosture, !_Data._bClearOut)) {
                outP = checkPos;
                return true;
            }
            checkAngle = 0.0f - checkAngle;
        }
        checkAngle += angleCheckInc;
    } while (checkAngle <= maxHalfArc);
    return false;
}

void CAISoldierGetLOSAction::GetLOS() {
    CAISoldier *const pSoldier = GetSoldier();
    CRulesManager &kRules = CRulesManager::Get();
    if (!_Data._bUseSearchArea) {
        _Data._SearchArea = pSoldier->GetFeetPos();
        _Data._FrontShooterPos =
                _Data._pFrontShooter ? _Data._pFrontShooter->GetWorldPos() : ZeroVector3(0.0f, 0.0f, 0.0f);
    }
    ZeroVector3 refVec = Normalize(_Data._Point - pSoldier->GetWorldPos());
    if (const CAIThreat *const pThreat = pSoldier->_ThreatTracker.ChooseThreatInArc(_Data._FocusDot, &refVec,
                &_Data._SearchArea, false, false))
        _Data._Point = pThreat->_LastKnownPos;

    ZeroVector3 foundPos = _Data._SearchArea;
    bool bInCover = false;
    if (_Data._bStayInCover) {
        // Stay where he is only if he is behind something low enough to shoot over
        CCoverZone *pZone = nullptr;
        const bool bTotalCover = kRules.GetTotalCoverage(pSoldier, nullptr, nullptr, false) == COVERAGE_FULL;
        if (!bTotalCover && kRules.GetCoverageByPos(pSoldier->GetWorldPos(), _Data._Point, pSoldier, &pZone, false,
                                    false) <= COVERAGE_PRONE) {
            _Data._bStayInCover = false;
        } else {
            bool bInCoverFromSomethingElse = false;
            ZeroList<CCoverZone *> coverZones;
            kRules.GetOccupiedCover(pSoldier, &coverZones, false);
            for (auto *pNode = coverZones.GetFirst(); pNode; pNode = pNode->next) {
                CAICellEdge *const pEdge = pNode->info->GetEdge(pSoldier->GetWorldPos());
                if (pEdge && (pEdge->IsLowCover() || pEdge->IsMedCover()) &&
                        kRules.HaveCoverFrom(pSoldier->GetWorldPos(), _Data._Point, pNode->info, pSoldier, false) !=
                                COVERAGE_UNKNOWN) {
                    bInCoverFromSomethingElse = true;
                    break;
                }
            }
            CAICellEdge *const pEdge = pZone ? pZone->GetEdge(pSoldier->GetWorldPos()) : nullptr;
            if (!bTotalCover &&
                    ((!pEdge->IsLowCover() && !pEdge->IsMedCover() && !pEdge->IsWindow() &&
                             !bInCoverFromSomethingElse) ||
                            kRules.HaveCoverFrom(pSoldier->GetWorldPos(), _Data._Point, pZone, pSoldier, false) ==
                                    COVERAGE_UNKNOWN)) {
                _Data._bStayInCover = false;
            } else {
                foundPos = pSoldier->GetFeetPos();
                bInCover = true;
            }
        }
    }

    TIdlePosture needPosture = IDLE_NONE;
    if (!_Data._bUseSearchArea) {
        if (PosValid(foundPos, true, _Data._bStayInCover && bInCover, needPosture, !_Data._bClearOut)) {
            // Good where he is: only the posture and the facing are left
            const ZeroVector3 finalDir = (_Data._Point - pSoldier->GetFeetPos()).GetNormalize();
            _bTrivialPosture = true;
            _TrivialPosture = _Data._bExternalPostureChoice ? pSoldier->_pSoldier->_IdleReq : needPosture;
            _TrivialFacing = _Data._bForceFailureDir ? _Data._FailureDir : finalDir;
            if (auto *const pTeamAction = static_cast<CAITeamGetLOSAction *>(_Data._TeamAction.GetPtr()))
                pTeamAction->SetPrediction(pSoldier, foundPos, HeightOfFiringPosture(needPosture), _TrivialFacing,
                        !_Data._bClearOut);
            _bMadeDecision = true;
            return;
        }
        if (!_Data._bAllowMovement) {
            End(AER_COMPLETED);
            return;
        }
    }

    auto *const pTeamAction = static_cast<CAITeamGetLOSAction *>(_Data._TeamAction.GetPtr());
    needPosture = IDLE_NONE;
    if (FindPos(foundPos, needPosture)) {
        ZeroVector3 dir(_Data._Point.x - foundPos.x, 0.0f, _Data._Point.z - foundPos.z);
        dir.Normalize();
        if (!_Data._bAllowMovement && _Data._bUseFailureDir && _Data._bForceFailureDir)
            dir = _Data._FailureDir;
        CAISoldierPathActionSetup moveS(*pSoldier, foundPos, dir, _Data._MovePosture, needPosture, false,
                &_Data._TeamAction, nullptr, true, false, false, false, false, false, nullptr,
                pSoldier->CalcDesyncTime());
        moveS._bHaveActionData = true;
        moveS._ActionData = _Data._ActionData;
        _PathAction = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierPathAction *>(nullptr), &moveS);
        pSoldier->QueueAction(_PathAction, AQT_DEFAULT, this, false);
        if (pTeamAction)
            pTeamAction->SetPrediction(pSoldier, foundPos, HeightOfFiringPosture(needPosture), dir,
                    !_Data._bClearOut);
    } else {
        ZeroVector3 feet = pSoldier->GetFeetPos();
        ZeroVector3 dir = pSoldier->GetStopFacing();
        if (!BringUpRear(feet, dir))
            End(AER_COMPLETED);
        if (pTeamAction)
            pTeamAction->SetPrediction(pSoldier, feet, pSoldier->GetPostureHeight(), dir, !_Data._bClearOut);
    }
    _bMadeDecision = true;

    if (_Data._bUseSearchArea && !_bFinished && _Data._bFireEnRoute) {
        const ZeroVector3 vToPoint = (foundPos - pSoldier->GetFeetPos()).GetNormalizeXZ();
        const ZeroVector3 vFakeTarget(vToPoint.x + foundPos.x, pSoldier->GetWorldPos().y, vToPoint.z + foundPos.z);
        CAISoldierFireActionSetup kSetup(pSoldier, vFakeTarget, MODE_POINT, foundPos, false, nullptr, 0.0f, nullptr,
                true, true, false, false, nullptr, -1.5f, nullptr, BT_ANY, false, false, false, false, false, false,
                WEAPON_NONE, false, -1, FIRE_NORMAL, false, false, true, false, false, false, false, 1.0f, true,
                false, 0.0f, nullptr, true, nullptr, nullptr, nullptr);
        kSetup._bCheckInitialPos = false;
        kSetup._bWhileMoving = true;
        kSetup._bStopWhenDoneMoving = true;
        kSetup._bHaveActionData = true;
        kSetup._FocusDot = kRules.FIRING_SECTORDOT;
        kSetup._ActionData = _Data._ActionData;
        CAISoldierFireAction *const pFire = pSoldier->GetSoldierFireActionPtr();
        const TAIActionQueueType eQueue = pFire ? pSoldier->FindAction(pFire) : AQT_DEFAULT;
        CAIActionHandle actionH =
                CAIResourceManager::Get().AllocAction(static_cast<CAISoldierFireAction *>(nullptr), &kSetup);
        pSoldier->QueueAction(actionH, eQueue, this, pFire != nullptr);
    }
}

bool CAISoldierGetLOSAction::BringUpRear(ZeroVector3 &outPos, ZeroVector3 &outDir) {
    CAISoldier *const pSoldier = GetSoldier();
    const ZeroVector3 myPos = pSoldier->GetFeetPos();
    CAISoldier *pLeader = _Data._pFrontShooter;
    if (!pLeader && pSoldier->GetTeam()->_pLeaderAI)
        pLeader = pSoldier->GetTeam()->_pLeaderAI->GetAISoldier();
    const float fDistance = _Data._pFrontShooter ? _Data._FrontShooterDistance : 6.0f;
    ZeroVector3 leaderPos = _Data._bUseSearchArea ? _Data._SearchArea : pLeader->GetFeetPos();
    if (!_Data._bUseFailurePos && CAISoldier::CloseToPoint(myPos, leaderPos, fDistance)) {
        outPos = myPos;
        outDir = pSoldier->GetStopFacing();
        return true;
    }

    ZeroList<ZeroVector3> taken;
    if (auto *const pTeamAction = static_cast<CAITeamGetLOSAction *>(_Data._TeamAction.GetPtr()))
        pTeamAction->GetPredictedPositionList(taken);
    ZeroVector3 target = _Data._bUseFailurePos ? _Data._FailurePos
                                               : pSoldier->FindTarget(leaderPos, fDistance, false, &taken);
    const TIdlePosture eFinalPosture = pSoldier->ChooseStopPosture(CAIFormationManager::VEE, nullptr, target);
    const ZeroVector3 finalDir = _Data._bUseFailureDir
            ? _Data._FailureDir
            : (_Data._Point - pSoldier->GetWorldPos()).GetNormalizeXZ();
    CAISoldierPathActionSetup closingS(*pSoldier, target, finalDir, _Data._bClearOut ? MOVE_RUN : _Data._MovePosture,
            eFinalPosture, false, &_Data._TeamAction, nullptr, true, false, false, false, false, false, nullptr, 0.0f);
    closingS._bHaveActionData = true;
    closingS._ActionData = _Data._ActionData;
    _ClosingPathAction = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierPathAction *>(nullptr), &closingS);
    pSoldier->QueueAction(_ClosingPathAction, AQT_DEFAULT, this, false);
    outPos = target;
    outDir = finalDir;
    return true;
}

bool CAISoldierGetLOSAction::Process(float dt) {
    CAISoldier *const pSoldier = GetSoldier();
    if (!CAIAction::Process(dt))
        return false;
    if (_State == CLOSING) {
        const CAIAction *const pClosing = _ClosingPathAction.GetPtr();
        if (!pClosing || pClosing->_bFinished) {
            const auto *const pWait = static_cast<CAISoldierGetLOSAction *>(_Data._WaitForGetLOSAction.GetPtr());
            if (!pWait || pWait->_bMadeDecision) {
                _State = RUNNING;
                GetLOS();
            }
        }
    } else if (_State == RUNNING && _bTrivialPosture) {
        _SyncDelay -= dt;
        if (_SyncDelay > 0.0f || pSoldier->_pSoldier->_pAnim->_Mode != CHuman::MODE_IDLE)
            return true;
        if (!pSoldier->_bBipodDeployed && !_Data._bExternalPostureChoice)
            pSoldier->SetStopPosture(_TrivialPosture, true, true);
        pSoldier->_Scanner.Scan(&_TrivialFacing, false, true, false, false, false);
        End(AER_COMPLETED);
    }
    return true;
}

bool CAISoldierGetLOSAction::End(TActionEndReason reason) {
    CAIAction::End(reason);
    _bMadeDecision = true;
    return true;
}

void CAISoldierGetLOSActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _TeamAction, _WaitForGetLOSAction);
    LoadSave_Pointers(pStream, pass, _pFrontShooter);
    LoadSave_Values(pStream, pass, _Point, _SearchArea, _FrontShooterDistance, _FrontShooterPos, _FailurePos, _FailureDir,
            _MovePosture, _FocusDot, _Flags);
}

void CAISoldierGetLOSAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _ClosingPathAction, _PathAction, _TrivialPosture, _TrivialFacing, _SyncDelay, _State,
            _Flags);
}

TAIActionQueueType CAISoldierGetLOSAction::GetDefaultQueue() {
    return AQT_ANYMISC;
}

bool CAISoldierGetLOSAction::MadeDecision() {
    UNPORTED_RETURN("CAISoldierGetLOSAction::MadeDecision", bool);  // inlined
}

CAISoldierPathAction *CAISoldierGetLOSAction::GetPathAction() {
    UNPORTED_RETURN("CAISoldierGetLOSAction::GetPathAction", CAISoldierPathAction *);  // inlined
}

CAISoldierGetLOSActionSetup::CAISoldierGetLOSActionSetup() {}

CAISoldierGetLOSActionSetup::CAISoldierGetLOSActionSetup(CAISoldier *pSoldier, ZeroVector3 *pPoint, CAIActionHandle TeamGetLOSAction, CAISoldier *pFrontShooter, float frontShooterDistance, bool bAllowCover, CAIActionHandle *pWaitForGetLOSAction, ZeroVector3 *pSearchArea, ZeroVector3 *pFrontShooterPos, bool bStayInCover, bool bForceInitialFacing, ZeroVector3 *pFailurePos, ZeroVector3 *pFailureDir, bool bUsePool, TMovePosture movePosture, float focusDot, bool bAllowMovement, bool bFatLOS, bool bStayLow, bool bIgnoreSmoke, bool bForceFailureDir, bool bClearOut, bool bExternalPostureChoice)
    : CAIActionSetup(pSoldier) {
    _Flags = 0;
    _Point = *pPoint;
    _TeamAction = TeamGetLOSAction;
    _pFrontShooter = pFrontShooter;
    _FrontShooterDistance = pFrontShooter ? frontShooterDistance : 0.0f;
    _MovePosture = movePosture;
    _FocusDot = focusDot;
    _bAllowCover = bAllowCover;
    _bStayInCover = bStayInCover;
    _bForceInitialFacing = bForceInitialFacing;
    _bUsePool = bUsePool;
    _bAllowMovement = bAllowMovement;
    _bFatLOS = bFatLOS;
    _bStayLow = bStayLow;
    _bIgnoreSmoke = bIgnoreSmoke;
    _bForceFailureDir = bForceFailureDir;
    _bClearOut = bClearOut;
    _bExternalPostureChoice = bExternalPostureChoice;
    if (pWaitForGetLOSAction)
        _WaitForGetLOSAction = *pWaitForGetLOSAction;
    if (pSearchArea) {
        _bUseSearchArea = true;
        _SearchArea = *pSearchArea;
        _FrontShooterPos = *pFrontShooterPos;
    }
    if (pFailurePos) {
        _bUseFailurePos = true;
        _FailurePos = *pFailurePos;
    }
    if (pFailureDir) {
        _bUseFailureDir = true;
        _FailureDir = *pFailureDir;
    }
}

CRC CAISoldierGetLOSAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAISoldierGetLOSAction::GetDebugName() const {
    return "CAISoldierGetLOSAction";
}

CAIAction *CAISoldierGetLOSAction::CreateNewInstance() {
    return new CAISoldierGetLOSAction;
}

}  // namespace fswth
