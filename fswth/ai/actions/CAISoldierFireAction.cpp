#include "fswth/ai/actions/CAISoldierFireAction.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/CAIFormationManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierEndFireAction.h"
#include "fswth/ai/actions/CAISoldierGetLOSAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierMoveAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAISoldierSelfPreservationAction.h"
#include "fswth/ai/actions/CAISoldierTakeCoverAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actions/CAITeamFireAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAISquad.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/vo/CAIVOManager.h"
#include "fswth/effects/CLaserAim.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CRulesCache.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CCivilian.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/objects/special_assets/CAirstrikeChopper.h"
#include "fswth/runtime/unported.h"
#include "fswth/utility/Utility.h"

namespace fswth {

// the side and posture of the corner animations
static TCornerFire CornerSide(const CAISoldierFireActionSetup &kData) {
    if (kData._bFlipped)
        return kData._bStanding ? CORNER_FIRE2_R : CORNER_FIRE1_R;
    return kData._bStanding ? CORNER_FIRE2_L : CORNER_FIRE1_L;
}

// inlined in Begin_PointMode and Begin_CoverMode: turn to the target, or report that it cannot be done
static bool ScanTarget(CAISoldierFireAction &kAction) {
    CAISoldier *pSoldier = kAction.GetSoldier();
    ZeroVector3 dir = kAction._Data._Target - pSoldier->GetWorldPos();
    if (pSoldier->_Scanner.Scan(&dir, false, !kAction._Data._bWhileMoving && kAction._bInPosition, false,
                kAction._Data._FiringMode == FIRE_SECONDARY, true))
        return true;
    CAIManager::Get().SendVO(VOMACROEVENT_NEGATIVE, ZeroVector3(), CAITeamHandle(), kAction._pCore);
    kAction.End(AER_COMPLETED);
    return false;
}

// inlined in Process: the hit of a precision shot is decided by the rules, not by the bullet
static void PrecisionShot(CAISoldierFireAction &kAction, CAIThreat *pThreat) {
    CAIActor *pVictim = pThreat && pThreat->IsKnown() ? pThreat->_pActor->_pActor : nullptr;
    CAISoldier *pTarget = pVictim ? pVictim->GetSoldierPtr() : nullptr;
    if (!pTarget)
        return;
    CAISoldier *pSoldier = kAction.GetSoldier();
    CRulesManager &kManager = CRulesManager::Get();
    if (!kManager.PrecisionHit(pSoldier, pTarget, kAction._Data._Accuracy)) {
        CAIManager::Get().SendVO(VOMACROEVENT_PRECISIONMISS, ZeroVector3(), CAITeamHandle(), kAction._pCore);
        return;
    }
    pTarget->SetDamageState(kManager.ChooseWound(pTarget, pSoldier), pSoldier->_pCore, false,
            static_cast<DAMAGE_SCORE_TYPE>(1));
    if (CWeapon *pWeapon = pSoldier->_pSoldier->_pCurrentWeapon)
        pTarget->_pSoldier->BulletHit(pWeapon->GetMuzzlePos(), pVictim->GetWorldPos());
    CScoreManager::s_pMe->Increment(10, pSoldier, 1);
    ++kAction._pCore->_coreStats._iPrecisionShotsHit;
    CAIManager::Get().SendVO(VOMACROEVENT_PRECISIONHIT, ZeroVector3(), CAITeamHandle(), kAction._pCore);
}

[[maybe_unused]] static const float DEEPESTCOVER = 2.0f;
[[maybe_unused]] static const float READJUSTTIME = 1.0f;
[[maybe_unused]] static const float AIMDOWNTHRESH = -0.6f;
[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAISoldierFireAction::CreateNewInstance, "CAISoldierFireAction");
CRC CAISoldierFireAction::_TypeName;

bool CAISoldierFireAction::Init(CAISoldierFireActionSetup *pSetup) {
    if (!CAIAction::Init(pSetup))
        return false;
    _Flags = 0;
    _Data = *pSetup;
    CAISoldier *pSoldier = GetSoldier();
    _StartDelayLeft = 0.0f;
    _FrameStall = 0;
    _LeanTimer = pSoldier->CalcDesyncTime() * 0.25f;
    _pLastThreat = nullptr;
    _State = STATE_INIT;
    _BurstTimeLeft = 0.0f;
    _ReadjustTime = 0.0f;
    _ShotDecayTime = 0.0f;
    _StateTime = 0.0f;
    _PrevPosture = IDLE_KNL;
    _LastTargetPos = _Data._Target;
    _bInPosition = false;
    _bOhCrap = true;
    _bTargetWasKnown = false;
    _bWasUnderSuppression = false;
    _bReadyToShift = false;
    _PrevFacing = _CoverLineA = _CoverLineB = _CoverDir = _FromTargetRay = _FirePosStopFacing = ZeroVector3();
    _bLateKill = true;
    _FiringPosture = IDLE_KNL_SIGHT;
    _bWasFiringWhileMoving = _Data._bWhileMoving;
    _bRecoveryReload = false;
    _bUrgent = pSoldier->_ThreatTracker.ChooseLDRThreat() != nullptr;
    _bForceThreatUpdate = false;
    _bMadePositionDecision = _Data._bWhileMoving;
    if (_Data._FocusDot > -1.0f)
        _bFocus = true;
    if (_Data._Mode == MODE_CORNER && !_Data._bForceFlipped) {
        CAICellEdge *pEdge = nullptr;
        if (CAICellmap::Get().GetEdgeDataNearPoint(_Data._InitialPos, nullptr, nullptr, nullptr, nullptr, nullptr,
                    nullptr, &pEdge, nullptr, nullptr, nullptr)) {
            if (!pEdge)
                return false;
            _Data._bFlipped =
                    (_Data._InitialPos - pEdge->_v1).GetLengthSq() < (_Data._InitialPos - pEdge->_v2).GetLengthSq();
        }
    }
    if (_Data._FocusDot == -1.5f)
        _Data._FocusDot = CRulesManager::Get().FIRING_SECTORDOT;
    return true;
}

void CAISoldierFireAction::SetPrevData() {
    CAISoldier *pSoldier = GetSoldier();
    TIdlePosture ePosture = pSoldier->_pSoldier->_IdleReq;
    switch (ePosture) {
    case IDLE_STD:
    case IDLE_KNL:
    case IDLE_KNL_PASS_L:
    case IDLE_KNL_PASS_R:
    case IDLE_STD_PASS_L:
    case IDLE_STD_PASS_R:
        ePosture = IDLE_KNL_SIGHT;
        break;
    default:
        break;
    }
    _PrevPosture = ePosture;
    _PrevFacing = pSoldier->GetStopFacing();
}

CAISoldier *CAISoldierFireAction::GetPartner() {
    CAISoldier *pSoldier = GetSoldier();
    CAITeam *pTeam = pSoldier->GetTeam();
    if (!pTeam)
        return nullptr;
    if (!_Data._bStanding)
        return pTeam->FindSoldierByRole(CAISoldier::ROLE_AUTORIFLEMAN, false);
    return pTeam->GetLeader();
}

bool CAISoldierFireAction::CanUseCornerFireAnimation() {
    CAISoldier *pSoldier = GetSoldier();
    if (pSoldier->_pSoldier->_pAnim->_Mode != CHuman::MODE_IDLE || !_Data._bStanding || _Data._bPrecision ||
            !pSoldier->_pCellEdge)
        return false;
    const ZeroVector3 feet = pSoldier->GetFeetPos();
    const bool bGunner = pSoldier->_Role == CAISoldier::ROLE_AUTORIFLEMAN;
    float d = bGunner ? 1.3f : 0.64f;
    if (fabsf((feet - _Data._CoverCorner).GetLengthXZ() - d) > 0.01f || fabsf(pSoldier->_EdgeDistance - 0.5f) > 0.01f)
        return false;
    ZeroVector3 facing;
    pSoldier->GetCurrFacing(&facing);
    const float chk = bGunner ? 0.894f : 0.0f;
    if (fabsf(facing.Dot(pSoldier->_pCellEdge->GetNormal()) - chk) > 0.01f)
        return false;
    const ZeroVector3 toTarget = (_Data._Target - _Data._CoverCorner).GetNormalizeXZ();
    if (toTarget.Dot(-_Data._pCoverEdge->GetNormal()) < 0.9f)
        return false;
    GetPartner();
    ZeroVector3 vPeekDir = _CoverDir * 0.25f;
    ZeroVector3 vPeekPos = _Data._CoverCorner + _Data._pCoverEdge->GetNormal() * 0.25f - vPeekDir;
    vPeekPos.y = pSoldier->GetEyePos(false, false).y;
    pSoldier->_ThreatTracker.GlanceFromPos(vPeekPos, vPeekDir);
    return !pSoldier->_ThreatTracker.ChooseThreat();
}

ZeroVector3 CAISoldierFireAction::ComputeBasicPosition() {
    CAISoldier *pSoldier = GetSoldier();
    ZeroVector3 offset;
    CAIFormationManager::Get().GetStandardOffset(offset, CAIFormationManager::CORNERFIRE, 2, -_CoverDir,
            _Data._bFlipped);
    ZeroVector3 pos = _Data._CoverCorner + _Data._pCoverEdge->GetNormal() * CAITuning::Get().FORMATION_EDGESELECTIONSNAPDISTANCE;
    if (_Data._bStanding)
        pos += _CoverDir * (offset.GetLengthXZ() * CAITuning::Get().FORMATION_LINEFORMATIONSPACING);
    while (pSoldier->GetSquad()->LocationTaken(pSoldier, pos))
        pos += _Data._pCoverEdge->GetNormal() * 0.1f;
    return pos;
}

ZeroVector3 CAISoldierFireAction::ComputeHighVisibilityCornerPos(const ZeroVector3 &kCorner, CAICellEdge *pEdge) {
    const ZeroVector3 kDiff = kCorner - pEdge->_v2;
    const bool bHiV = fabsf(kDiff.x) <= 0.05f && fabsf(kDiff.y) <= 0.05f && fabsf(kDiff.z) <= 0.05f;
    ZeroVector3 kAwayFromCorner = Normalize(pEdge->_v2 - pEdge->_v1);
    if (!bHiV)
        kAwayFromCorner = -kAwayFromCorner;
    return kCorner + pEdge->GetNormal() * CAITuning::Get().FORMATION_EDGESELECTIONSNAPDISTANCE +
            kAwayFromCorner * CAITuning::Get().FORMATION_LINEFORMATIONSPACING * 0.5f;
}

void CAISoldierFireAction::MoveIntoFiringPosition() {
    CAISoldier *pSoldier = GetSoldier();
    if (CanUseCornerFireAnimation()) {
        pSoldier->_pSoldier->CornerFire(CornerSide(_Data));
        ZeroVector3 f = -pSoldier->_pCellEdge->GetNormal();
        pSoldier->_Scanner.Scan(&f, false, true, true, false, true);
        pSoldier->SetStopPosture(_Data._bStanding ? IDLE_STD_SIGHT : IDLE_KNL_SIGHT, true, true);
        _FirePosStopFacing = pSoldier->GetStopFacing();
        _bMadePositionDecision = true;
        return;
    }
    ZeroVector3 newFace;
    pSoldier->GetCurrFacing(&newFace);
    ZeroVector3 newMark;
    bool bFoundSpot = false;
    bool bHaveThreat = false;
    GetPartner();
    ZeroVector3 refVec = Normalize(_Data._Target - _Data._InitialPos);
    if (!_Data._bStanding || !_Data._bAllowReadjust) {
        newMark = ComputeBasicPosition();
        newFace = (_Data._Target - _Data._InitialPos).GetNormalizeXZ();
    } else {
        ZeroVector3 vPeekPos = _Data._CoverCorner + _Data._pCoverEdge->GetNormal() * 0.25f - _CoverDir * 0.25f;
        vPeekPos.y = pSoldier->GetEyePos(false, false).y;
        const bool bFarFromCorner = !CAISoldier::CloseToPoint(_Data._CoverCorner, pSoldier->GetFeetPos(), 2.0f);
        CAIThreatTracker &kTracker = pSoldier->_ThreatTracker;
        if (bFarFromCorner)
            kTracker.ResetPeeked();
        kTracker.GlanceFromPos(vPeekPos, refVec);
        if (const CAIThreat *pThreat = kTracker.ChooseThreat()) {
            _LastTargetPos = pThreat->_LastKnownPos;
            if (ChooseCornerPos(newMark, newFace))
                bFoundSpot = true;
            else
                newFace = refVec.GetNormalizeXZ();
            bHaveThreat = true;
        }
        if (bFarFromCorner)
            kTracker.RemovePeeked();
        if (!bFoundSpot) {
            newMark = _Data._CoverCorner + _Data._pCoverEdge->GetNormal() * 0.5f;
            if (_Data._bStanding)
                newMark += _Data._pCoverEdge->GetNormal();
            if (!pSoldier->GetSquad()->DestinationTaken(pSoldier, newMark, -1.0f) &&
                    !pSoldier->GetSquad()->LocationTaken(pSoldier, newMark))
                _Data._InitialPos = newMark;
            else
                _Data._bStopWhenDoneMoving = true;
        }
        if (!bHaveThreat)
            newFace = (_Data._Target - _Data._InitialPos).GetNormalizeXZ();
    }
    pSoldier->GetFeetPos();
    CAIManager::ActionData kActionData;
    if (_Data._bHaveActionData)
        kActionData = _Data._ActionData;
    kActionData.Target = newMark;
    kActionData.bHotMove = _Data._bAllowSidestepping;
    const TMovePosture movePosture = pSoldier->ChooseMovePosture(&kActionData);
    if (CAISoldier::CloseToPoint(newMark, pSoldier->GetFeetPos(), 0.1f) &&
            IsShiftedPosture(pSoldier->_pSoldier->_IdleReq)) {
        _FirePosStopFacing = pSoldier->GetStopFacing();
        return;
    }
    if (!_Data._bWhileMoving && pSoldier->GetSquad() && pSoldier->GetSquad()->LocationTaken(pSoldier, newMark)) {
        End(AER_COMPLETED);
        return;
    }
    _Vlist.RemoveAll();
    _Vlist.Prepend(newMark);
    CAISoldierPathActionSetup pathSetup(*pSoldier, newMark, newFace, movePosture,
            _Data._bStanding ? IDLE_STD_SIGHT : IDLE_KNL_SIGHT, false, &_Data._AvoiderAction, nullptr, true, false, false,
            false, false, false, nullptr, 0.0f);
    _FirePositionAction = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierPathAction *>(nullptr), &pathSetup);
    pSoldier->QueueAction(_FirePositionAction, AQT_DEFAULT, nullptr, false);
    pSoldier->_bMoving = true;
    _FirePosStopFacing = newFace;
    _bMadePositionDecision = true;
}

bool CAISoldierFireAction::Begin_PointMode() {
    CAISoldier *pSoldier = GetSoldier();
    if (_Data._bFindCover) {
        const CAITakeCoverSearchShape kShape(3.0f);
        CAISoldierTakeCoverActionSetup setup(pSoldier, kShape, false, nullptr, nullptr, COVER_EITHER, false, false, false,
                nullptr, nullptr, false, true, &_Data._Target, SEARCH_NEUTRAL, false, 0.0f, 0);
        _GetPositionAction =
                CAIResourceManager::Get().AllocAction(static_cast<CAISoldierTakeCoverAction *>(nullptr), &setup);
        pSoldier->QueueAction(_GetPositionAction, AQT_DEFAULT, nullptr, false);
        _Data._bGetLOS = false;
    }
    if (_Data._bGetLOS) {
        CAISoldierGetLOSActionSetup setup(pSoldier, &_Data._Target, CAIActionHandle(), nullptr, 0.0f, true, nullptr,
                nullptr, nullptr, false, _Data._bForceInitialFacing, nullptr, nullptr, false, MOVE_RSH_SIGHT,
                _bFocus ? _Data._FocusDot : -1.5f, _Data._bAllowGetLOSMovement, true, false, true, false, false, false);
        setup._bExternalPostureChoice = _Data._bPrecision;
        _GetLOSAction = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierGetLOSAction *>(nullptr), &setup);
        pSoldier->QueueAction(_GetLOSAction, AQT_DEFAULT, nullptr, false);
    }
    return ScanTarget(*this);
}

bool CAISoldierFireAction::Begin_CoverMode() {
    return ScanTarget(*this);
}

bool CAISoldierFireAction::Begin_CornerMode() {
    CAISoldier *pSoldier = GetSoldier();
    ZeroVector3 *pVert = nullptr;
    if (!_Data._pCoverEdge) {
        CAICellmap::TPosCode ePosCode;
        CAICellmap &kCellmap = CAICellmap::Get();
        if (!kCellmap.GetEdgeDataNearPoint(_Data._InitialPos, nullptr, nullptr, nullptr, &pVert, nullptr, nullptr,
                    &_Data._pCoverEdge, &ePosCode, nullptr, nullptr)) {
            End(AER_ABORTED);
            return true;
        }
        if (ePosCode != CAICellmap::POS_CORNER) {
            CAICellEdge *pEdge = _Data._pCoverEdge;
            pEdge = kCellmap.FindSharedClosedEdge(pEdge->GetParentCell(nullptr), pEdge, false, nullptr, nullptr);
            const ZeroVector3 vCheckPoint = pEdge->_v1 + pEdge->GetNormal() * 0.1f + pEdge->GetEdgeVector() * 0.1f;
            if (kCellmap.GetEdgeDataNearPoint(vCheckPoint, nullptr, nullptr, nullptr, &pVert, nullptr, nullptr, nullptr,
                        &ePosCode, nullptr, nullptr)) {
                if (ePosCode == CAICellmap::POS_CORNER && Distance(_Data._InitialPos, vCheckPoint) <= 2.0f) {
                    _Data._pCoverEdge = pEdge;
                } else {
                    pEdge = _Data._pCoverEdge;
                    pEdge = kCellmap.FindSharedClosedEdge(pEdge->GetParentCell(nullptr), pEdge, true, nullptr, nullptr);
                    _Data._pCoverEdge = pEdge;
                    pVert = &pEdge->_v2;
                }
            }
        }
    } else {
        CAICellEdge *pEdge = _Data._pCoverEdge;
        const float fDist1 = (_Data._InitialPos - pEdge->_v1).GetLength();
        const float fDist2 = (_Data._InitialPos - pEdge->_v2).GetLength();
        pVert = fDist2 > fDist1 ? &pEdge->_v1 : &pEdge->_v2;
    }
    CAICellEdge *pEdge = _Data._pCoverEdge;
    bool bHiV;
    if (!_Data._bHaveCorner) {
        _Data._CoverCorner = *pVert;
        const ZeroVector3 kDiff = _Data._CoverCorner - pEdge->_v2;
        bHiV = fabsf(kDiff.x) <= 0.1f && fabsf(kDiff.z) <= 0.1f;
    } else {
        const ZeroVector3 kDiff = _Data._CoverCorner - pEdge->_v2;
        bHiV = fabsf(kDiff.x) <= 0.01f && fabsf(kDiff.y) <= 0.01f && fabsf(kDiff.z) <= 0.01f;
    }
    _CoverDir = Normalize(pEdge->_v2 - pEdge->_v1);
    _CoverDir.y = 0.0f;
    if (bHiV)
        _CoverDir = -_CoverDir;
    ZeroVector3 negNormal = -pEdge->GetNormal();
    if (_Data._bStanding)
        pSoldier->_ThreatTracker.SetRateByAngle(true, &negNormal);
    _CoverLineA = _Data._InitialPos;
    const ZeroVector3 coverRailDir = Normalize(_CoverDir - pEdge->GetNormal()) * 2.0f;
    _CoverLineB = _CoverLineA + coverRailDir;
    _CoverLineA = _CoverLineA - coverRailDir;
    if (!_Data._bPrecision)
        MoveIntoFiringPosition();
    if (!_Data._bStanding)
        pSoldier->_pSoldier->SetTransitionBlend(
                (1.0f - _FirePosStopFacing.Dot(-_Data._pCoverEdge->GetNormal())) * 2.0f);
    return true;
}

bool CAISoldierFireAction::Begin_Target() {
    CAISoldier *pSoldier = GetSoldier();
    SetPrevData();
    if (_Data._bExternalPostureChoice)
        _FiringPosture = pSoldier->_pSoldier->_IdleReq;
    CWeapon *pWeapon = pSoldier->_pSoldier->_pCurrentWeapon;
    pWeapon->_FiringMode = _Data._FiringMode == FIRE_SECONDARY ? FIRING_PROJECTILE
            : _Data._bSuppression                              ? FIRING_SUPPRESSION
            : _Data._bPrecision                                ? FIRING_PRECISION
                                                               : FIRING_POINT;
    if (pWeapon->IsProjectileWeapon())
        pWeapon->_FiringMode = FIRING_PROJECTILE;
    if (_Data._Mode == MODE_CORNER) {
        pSoldier->_RulesHelper.CancelBonusZone();
        pSoldier->_CoverBonus = CRulesManager::Get().COVER_PROTECTION_DEPTH * 2.0f;
    }
    if (_Data._pThreatLock)
        pSoldier->_ThreatTracker.SetThreatLock(true, _Data._pThreatLock->_pCore);
    switch (_Data._Mode) {
    case MODE_POINT:
        if (!Begin_PointMode())
            return true;
        break;
    case MODE_CORNER:
        if (!Begin_CornerMode())
            return true;
        break;
    case MODE_COVER:
        if (!Begin_CoverMode())
            return true;
        break;
    }
    pSoldier->_Scanner._LScanAngle = CAITuning::Get().SCANNING_MAXSCANANGLE * 0.5f;
    pSoldier->_Scanner._RScanAngle = 6.2831855f - pSoldier->_Scanner._LScanAngle;
    if (_Data._FocusDot > pSoldier->_CurFOVDot) {
        ZeroVector3 vDir = Normalize(_Data._Target - pSoldier->GetEyePos(false, false));
        if (_Data._Mode == MODE_CORNER && pSoldier->IsStanding() && _Data._pCoverEdge)
            vDir = -_Data._pCoverEdge->GetNormal();
        pSoldier->_ThreatTracker.SetFavouredArc(vDir, _Data._FocusDot);
        pSoldier->_ThreatTracker.SetDefFavouredArc(_Data._Target, _Data._FocusDot);
    }
    return true;
}

bool CAISoldierFireAction::Begin() {
    CAIAction::Begin();
    CAISoldier *pSoldier = GetSoldier();
    if (_Data._bUseReturnData) {
        _ReturnPos = _Data._ReturnPos;
        _ReturnDir = _Data._ReturnDir;
        _ReturnPosture = _Data._ReturnPosture;
    } else {
        _ReturnPos = pSoldier->GetFeetPos();
        _ReturnDir = pSoldier->GetStopFacing();
        _ReturnPosture = pSoldier->_pSoldier->_IdleReq;
    }
    _bPrevRateByAngle = pSoldier->_ThreatTracker.RateByAngle();
    _ShotsFired = 0;
    _SectorTime = 0.0f;
    bool bAvoiderReady = true;
    if (CAITeam *pTeam = pSoldier->GetTeam()) {
        pTeam->GetTeamAvoider(bAvoiderReady);
        if (!bAvoiderReady)
            return false;
    }
    if (!_Data._bWhileMoving && _Data._Mode == MODE_CORNER) {
        const CAISoldierPathAction *pPath = pSoldier->GetPathActionPtr();
        if (pPath && !pPath->_bFinished) {
            End(AER_COMPLETED);
            return true;
        }
    }
    if (_Data._bPrecision && CAirstrikeChopper::Get().GetNumAirstrikes(pSoldier->_pCore->_cFaction) > 0 &&
            pSoldier->GetWeapon()->_pLaserAim)
        pSoldier->GetWeapon()->_pLaserAim->Enable(true);
    _bOldWeaponsFree = pSoldier->_bWeaponsFree;
    if (!_Data._bHoldFire || _Data._bPrecision)
        pSoldier->_bWeaponsFree = true;
    return Begin_Target();
}

void CAISoldierFireAction::SetNewTarget(const ZeroVector3 &kTarget, float fDotArc) {
    CAISoldier *pSoldier = GetSoldier();
    _Data._Target = kTarget;
    CAIAction *pGetLOS = _GetLOSAction.GetPtr();
    if (pGetLOS && !pGetLOS->_bFinished)
        pGetLOS->End(AER_COMPLETED);
    if (pSoldier->_bMoving || pSoldier->_pSoldier->IsMoving()) {
        if (CAISoldierPathAction *pPath = pSoldier->GetPathActionPtr())
            pPath->End(AER_ABORTED);
    }
    _bForceThreatUpdate = true;
    _Data._FocusDot = fDotArc;
    _State = STATE_INIT;
    Begin_Target();
}

void CAISoldierFireAction::SetTargetShift() {
    CAISoldier *pSoldier = GetSoldier();
    ZeroVector3 shift;
    if (_Data._Mode == MODE_CORNER) {
        ZeroVector3 fakeTarget = _CoverDir * -0.5f +
                ZeroVector3(_Data._CoverCorner.x, pSoldier->GetEyePos(false, false).y, _Data._CoverCorner.z);
        fakeTarget = _Data._pCoverEdge->GetNormal() * 0.1f + fakeTarget;
        shift = fakeTarget - pSoldier->GetEyePos(false, false);
    } else if (_Data._Mode == MODE_COVER && pSoldier->_PositionCode == CAICellmap::POS_WINDOW &&
            (CSettings::Get()._currentLevel != CRC("levels.hb") || _Data._pCoverEdge->IsIndoor())) {
        shift = (_Data._Target - pSoldier->GetEyePos(false, false)).GetNormalizeXZ();
    }
    pSoldier->_TargetShift = shift;
}

void CAISoldierFireAction::Resume() {
    CAIAction::Resume();
    if (!_bFinished)
        GetSoldier()->_bWeaponsFree = _Data._bHoldFire;
}

bool CAISoldierFireAction::End(TActionEndReason reason) {
    CAISoldier *pSoldier = GetSoldier();
    const TIdlePosture eLastPosture = pSoldier->_pSoldier->_IdleReq;
    if (_Data._bPrecision) {
        CWeapon *pWeapon = pSoldier->GetWeapon();
        if (pWeapon && pWeapon->_pLaserAim && pWeapon->_pLaserAim->_bEnabled) {
            pWeapon->_pLaserAim->Enable(false);
            if (CAirstrikeChopper::Get()._State == STATE_OFF)
                CCinematicManager::Get().StartIncidentalCinematic(new CIncidentalCinematicSetup(pSoldier->_pCore,
                        CRC("AIRSTRIKE_TargetNotRegistered"), false, false, false, false, false, false, false, false, false,
                        false, false, -1.0f, false, 0, false));
        }
    }
    const bool bOtherFire = pSoldier->GetFirePtr(false) != nullptr;
    CAIThreatTracker &kTracker = pSoldier->_ThreatTracker;
    static_cast<CSoldier *>(pSoldier->_pSoldier)->_ReloadType = RELOAD_NORMAL;
    pSoldier->_TargetShift = ZeroVector3();
    kTracker._bRateByAngle = _bPrevRateByAngle;
    pSoldier->_Scanner._LScanAngle = CAITuning::Get().SCANNING_MAXSCANANGLE;
    pSoldier->_Scanner._RScanAngle = 6.2831855f - CAITuning::Get().SCANNING_MAXSCANANGLE;
    kTracker._bXRayThreats = false;
    pSoldier->_bCanFaceWall = false;
    pSoldier->_bFireZoneActive = false;
    pSoldier->_CellCheckOffset = ZeroVector3();
    kTracker.SetThreatLock(false, nullptr);
    if (_Data._bSuppression || _Data._bLoseCover)
        pSoldier->_ForcedCoverage = 0;
    if (_Data._bPrecision)
        pSoldier->GetRulesHelperRoot().BalanceShields();
    if (reason != AER_COMPLETED)
        kTracker.ClearFavouredArc();
    if (!bOtherFire) {
        kTracker.ClearFavouredArc();
        pSoldier->_RulesHelper.SetBonusZone(pSoldier->GetFeetPos(), 1.5f);
        pSoldier->_CornerCoverDot = 0.0f;
    }
    if (_Data._bPrecision || _Data._bStopIfShotLost) {
        pSoldier->_bSelfPreservationLockout = false;
        pSoldier->_bAllowSelfPreservation = true;
    }
    if (_Data._bPrecision && reason == AER_COMPLETED) {
        const CWeapon *pWeapon = pSoldier->_pSoldier->_pCurrentWeapon;
        if (pWeapon && pWeapon->_BurstTime > pWeapon->_BurstDelay)
            return false;
    }
    if (_Data._bPrecision && _Data._Mode == MODE_CORNER &&
            pSoldier->_ActionQueues[pSoldier->FindAction(this)].GetCount() == 1)
        pSoldier->SetStopPosture(_Data._bFlipped ? IDLE_KNL_SIGHT_OC_L : IDLE_KNL_SIGHT_OC_R, true, true);
    if (reason != AER_COMPLETED)
        pSoldier->_pSoldier->FireAbort();
    if (_Data._pThreatLock)
        kTracker.SetThreatLock(false, nullptr);
    if (pSoldier->_bBipodDeployed && !pSoldier->_bWeaponsFree)
        pSoldier->SetStopPosture(IDLE_KNL, true, true);
    if (eLastPosture == IDLE_RECOVER)
        pSoldier->SetStopPosture(IDLE_KNL, true, true);
    pSoldier->_bWeaponsFree = _Data._bWhileMoving;
    if (!pSoldier->GetPathActionPtr())
        pSoldier->_bMoving = false;
    if (reason == AER_ABORTED_CANCEL && _Data._bReturnWhenFinished && _bInPosition) {
        CAISoldierEndFireActionSetup setup(pSoldier);
        CAIActionHandle actionH =
                CAIResourceManager::Get().AllocAction(static_cast<CAISoldierEndFireAction *>(nullptr), &setup);
        const TAIActionQueueType eQueue = pSoldier->FindAction(this);
        CAIAction::End(reason);
        pSoldier->QueueAction(actionH, eQueue, this, true);
        actionH.GetPtr()->_bAtomic = true;
        return true;
    }
    if (pSoldier->IsReloading())
        return false;
    const CAISoldierPathAction *pPath = pSoldier->GetPathActionPtr();
    if (pPath && !pPath->_bFinished && !_bLateKillDoomed)
        return false;
    if (_Data._bPrecision)
        pSoldier->SetStopFacing(_PrevFacing);
    CAIAction::End(reason);
    return true;
}

bool CAISoldierFireAction::ChooseCornerPos(ZeroVector3 &outPos, ZeroVector3 &outFacing) {
    CAISoldier *pSoldier = GetSoldier();
    CAISoldier *pPartner = GetPartner();
    ZeroVector3 refVec = Normalize(_Data._Target - _Data._InitialPos);
    const CAIThreat *pThreat = pSoldier->_ThreatTracker.ChooseThreatInArcWithPartner(pPartner, pSoldier->_CurFOVDot,
            &refVec, &_Data._InitialPos, false);
    if (!pThreat)
        return false;
    ZeroVector3 threatPos(pThreat->_LastKnownPos.x, 0.0f, pThreat->_LastKnownPos.z);
    _FromTargetRay = Normalize(ZeroVector3(_Data._CoverCorner.x - threatPos.x, _Data._CoverCorner.y,
            _Data._CoverCorner.z - threatPos.z));
    const ZeroVector3 feet = pSoldier->GetFeetPos();
    outFacing = (threatPos - _Data._InitialPos).GetNormalizeXZ();
    outPos = _Data._InitialPos;
    if (_Data._bStanding) {
        float t;
        if (!TestRayLine2D(threatPos, _FromTargetRay, _CoverLineA, _CoverLineB, t))
            return false;
        outPos = _FromTargetRay * t + threatPos;
        outPos.y = feet.y;
        const ZeroVector3 vDefaultTight =
                _Data._CoverCorner + _Data._pCoverEdge->GetNormal() * 0.5f + _CoverDir * 1.2f;
        if (!pSoldier->PointReachable(outPos, vDefaultTight, false, pPartner, nullptr, 0.45f, false, true, false,
                    CAITuning::Get().FORMATION_LINEFORMATIONSPACING, true))
            outPos = vDefaultTight;
        _Data._InitialPos = outPos;
    }
    return true;
}

bool CAISoldierFireAction::InFiringPosition() {
    CAISoldier *pSoldier = GetSoldier();
    if (!_Data._bCheckInitialPos || _Data._bWhileMoving) {
        _bInPosition = true;
        _bReadyToShift = true;
        return true;
    }
    if (_Data._Mode == MODE_POINT) {
        if (const CAIAction *pGetPosition = _GetPositionAction.GetPtr()) {
            if (!pGetPosition->_bFinished)
                return false;
            _Data._bStanding = pSoldier->IsStanding();
        }
        if (!_bInPosition && pSoldier->_pSoldier->_pAnim->_Mode == CHuman::MODE_IDLE &&
                CAISoldier::CloseToPoint(_Data._InitialPos, pSoldier->GetFeetPos(), 2.0f))
            _bInPosition = true;
        return _bInPosition;
    }
    if (_Data._Mode != MODE_CORNER && _Data._Mode != MODE_COVER)
        return true;
    if (_bInPosition && _bReadyToShift)
        return true;
    const ZeroVector3 myPos = pSoldier->GetFeetPos();
    const float fTheta = _Data._Mode == MODE_CORNER ? 2.0f : 0.9f;
    if (CAISoldier::CloseToPoint(_Data._InitialPos, myPos, fTheta) &&
            pSoldier->_pSoldier->_pAnim->_Mode == CHuman::MODE_IDLE && !pSoldier->_bMoving) {
        _bInPosition = true;
        _bReadyToShift = true;
        if (_Data._Mode != MODE_COVER)
            return true;
        _Data._pCoverEdge = pSoldier->_pCellEdge;
        if (_Data._pCoverEdge && _Data._pCoverEdge->IsLowerCoverOrWindow())
            return true;
        const ZeroVector3 feetPos = pSoldier->GetFeetPos();
        if (CAICell *pCell = CAICellmap::Get().GetCell(feetPos, nullptr, 2.0f)) {
            CAICellEdge *pEdge = pCell->FindNearestEdge(feetPos, false, nullptr, _Data._pCoverEdge, true);
            if (pEdge && pEdge->IsLowerCoverOrWindow()) {
                _Data._pCoverEdge = pEdge;
                return true;
            }
        }
        _bInPosition = false;
        return false;
    }
    return !_Data._bCheckInitialPos;
}

bool CAISoldierFireAction::NeedDownwardAim(ZeroVector3 &lastKnownPos) {
    CAISoldier *pSoldier = GetSoldier();
    const ZeroVector3 vAim = Normalize(lastKnownPos - pSoldier->GetWorldPos());
    return pSoldier->IsStanding() && vAim.y < -0.6f;
}

TIdlePosture CAISoldierFireAction::ChooseOutPosture(ZeroVector3 &lastKnownPos) {
    CAISoldier *pSoldier = GetSoldier();
    const bool bGentle = NeedDownwardAim(lastKnownPos);
    WEAPON_TYPE *pDesiredWeapon = _Data._bUseDesiredWeapon ? &_Data._DesiredWeapon : nullptr;
    switch (_Data._Mode) {
    case MODE_POINT:
        return pSoldier->ChooseFiringPosture(false, false, nullptr, bGentle, FIRE_NORMAL, false, false);
    case MODE_COVER: {
        TIdlePosture kStop;
        if (_Data._pCoverEdge && _Data._pCoverEdge->IsLowCover()) {
            const ZeroVector3 feetPos = pSoldier->GetFeetPos();
            const ZeroVector3 fakeEyePos(feetPos.x, feetPos.y + 1.0f - 0.025f, feetPos.z);
            bool bCouldSee = pSoldier->HaveLOS(lastKnownPos, &fakeEyePos, false, false, true, false);
            if (bCouldSee) {
                kStop = IDLE_KNL_SIGHT;
                bCouldSee = pSoldier->HaveSafeShotAt(lastKnownPos, nullptr, true, &kStop);
            }
            kStop = pSoldier->ChooseFiringPosture(!bCouldSee, bCouldSee, pDesiredWeapon, bGentle, FIRE_NORMAL, false,
                    false);
        } else {
            kStop = pSoldier->ChooseFiringPosture(true, false, pDesiredWeapon, bGentle, FIRE_NORMAL, false, false);
        }
        if (((pSoldier->IsStanding() && kStop == IDLE_STD_SIGHT) || (pSoldier->IsKneeling() && kStop == IDLE_KNL_SIGHT)) &&
                pSoldier->FacingIntoWall())
            return kStop == IDLE_STD_SIGHT ? IDLE_STD : IDLE_KNL;
        return kStop;
    }
    case MODE_CORNER: {
        const ZeroVector3 feetPos = pSoldier->GetFeetPos();
        ZeroVector3 fakeEyePos(feetPos.x, feetPos.y + 1.4f, feetPos.z);
        if (_Data._pCoverEdge)
            fakeEyePos = _Data._pCoverEdge->GetEdgeVector() * (_Data._bFlipped ? 0.2f : -0.2f) + fakeEyePos;
        if (pSoldier->HaveLOS(lastKnownPos, &fakeEyePos, false, false, true, false))
            return _Data._bStanding ? IDLE_STD_SIGHT : IDLE_KNL_SIGHT;
        if (_Data._bFlipped)
            return _Data._bStanding ? IDLE_STD_SIGHT_SHIFT_L : IDLE_KNL_SIGHT_SHIFT_L;
        return _Data._bStanding ? IDLE_STD_SIGHT_SHIFT_R : IDLE_KNL_SIGHT;
    }
    }
    return IDLE_STD_SIGHT;
}

TIdlePosture CAISoldierFireAction::ChooseInPosture(bool bUnderSuppression, bool bNeedRecovery, bool bAllowPotShots) {
    CAISoldier *pSoldier = GetSoldier();
    switch (_Data._Mode) {
    case MODE_COVER: {
        CAICellEdge *pEdge = _Data._pCoverEdge;
        if (!pEdge)
            return IDLE_KNL_SIGHT_OC;
        bool bMedCover = pEdge->IsMedCover();
        const ZeroVector3 feet = pSoldier->GetFeetPos();
        const ZeroVector3 pointOnEdge = pEdge->ClosestPoint(feet);
        const float fHalfSpacing = CAITuning::Get().FORMATION_LINEFORMATIONSPACING * 0.5f;
        const bool bNearLow = (pointOnEdge - pEdge->_v1).GetLength() < fHalfSpacing;
        if (bNearLow || (pointOnEdge - pEdge->_v2).GetLength() < fHalfSpacing) {
            CAICellEdge *pNext = CAICellmap::Get().FindSharedClosedEdge(pEdge->GetParentCell(nullptr), pEdge, !bNearLow,
                    nullptr, nullptr);
            if (pNext && pNext->_pCoverZone == _Data._pCoverEdge->_pCoverZone && pNext->IsLowCover())
                bMedCover = false;
        }
        return pSoldier->ChooseDuckingPosture(bMedCover);
    }
    case MODE_CORNER: {
        const CAIRulesHelper &kRules = pSoldier->GetRulesHelperRoot();
        if (kRules._State == CAIRulesHelper::STATE_SUPPRESSED || (!bAllowPotShots && kRules._bPotShot) || bNeedRecovery)
            return IDLE_RECOVER;
        if (_Data._bFlipped)
            return _Data._bStanding ? IDLE_STD_SIGHT_OC_L : IDLE_KNL_SIGHT_OC_L;
        return _Data._bStanding ? IDLE_STD_SIGHT_OC_R : IDLE_KNL_SIGHT_OC_R;
    }
    default:
        return IDLE_KNL_SIGHT;
    }
}

// The original asks the actor for his soldier (CAIActor::GetSoldierPtr) and drops the answer.
void CAISoldierFireAction::UpdateSector(float dt) {}

bool CAISoldierFireAction::Process(float dt) {
    CAISoldier *pSoldier = GetSoldier();
    if (!CAIAction::Process(dt))
        return false;
    CHuman *pHuman = pSoldier->_pSoldier;
    CAIThreatTracker &kTracker = pSoldier->_ThreatTracker;
    if (_Data._bSuppression && pHuman->IsOutOfAmmo()) {
        End(AER_COMPLETED);
        return true;
    }
    if (_Data._bStopWhenShotsFired && _ShotsFired > 0 && _State != STATE_AIRSTRIKE) {
        End(AER_COMPLETED);
        return true;
    }
    if (_FrameStall-- > 0)
        return true;
    if (!pHuman->IsMoving() && _ReadjustTime > 0.0f)
        _ReadjustTime -= dt;
    if (!InFiringPosition() && !_Data._bWhileMoving)
        return true;
    if (_Data._bPrecision && _Data._bHoldFire)
        CAIManager::Get().SendVO(
                pSoldier->_RulesHelper._Shield <= 0.25f ? VOMACROEVENT_PRECISIONDYING : VOMACROEVENT_PRECISIONAIMING,
                ZeroVector3(), CAITeamHandle(), _pCore);
    if (_Data._Mode == MODE_CORNER) {
        CAISoldier *pPartner = GetPartner();
        kTracker.Update(dt, true, false);
        if (pPartner)
            pPartner->_ThreatTracker.Update(dt, true, false);
    }
    if (_bReadyToShift)
        SetTargetShift();
    const bool bNewThreatLock = _Data._bThreatLock && !kTracker._bUseThreatLock;
    if (bNewThreatLock || _bForceThreatUpdate) {
        kTracker.Update(0.0f, true, false);
        _bForceThreatUpdate = false;
    }
    ZeroVector3 vFutureEyes(_Data._InitialPos.x, _Data._InitialPos.y + 1.9f, _Data._InitialPos.z);
    ZeroVector3 vRefVec = Normalize(_Data._Target - vFutureEyes);
    const float fArc = _Data._bPrecision ? _Data._FocusDot : pSoldier->_CurFOVDot;
    if (_Data._bWhileMoving && pHuman->IsMoving()) {
        vFutureEyes = pSoldier->GetEyePos(false, false);
        pSoldier->GetCurrFacing(&vRefVec);
    }
    CAIThreat *pThreat = kTracker.ChooseThreatInArcWithPartner(GetPartner(), fArc, &vRefVec,
            _Data._bWhileMoving ? nullptr : &_Data._InitialPos, _Data._bPrecision && _Data._FiringMode == FIRE_NORMAL);
    if (pSoldier->GetWeapon()->IsMounted() && !pSoldier->IsVehicleGunner()) {
        ZeroVector3 facing = pSoldier->GetStopFacing();
        pThreat = kTracker.ChooseThreatInArc(0.96f, &facing, nullptr, false, false);
    }
    if (kTracker._bUseFavouredArc && !pHuman->_pCurrentWeapon->IsMounted() && !_Data._bPrecision) {
        if (!pThreat)
            _Data._Target = kTracker._DefFavouredArcTarget;
        else if (!pThreat->_bInFavouredArc)
            _Data._Target = pThreat->_pActor->_pActor->GetTargetPos(nullptr);
        vRefVec = Normalize(_Data._Target - vFutureEyes);
    }
    const bool bFiringWhileMoving = _Data._bWhileMoving && pHuman->IsMoving();
    const bool bFiringWhileMovingFallingEdge = !bFiringWhileMoving && _bWasFiringWhileMoving;
    _bWasFiringWhileMoving = bFiringWhileMoving;
    if (!pThreat && bFiringWhileMoving)
        pSoldier->GetCurrFacing(&vRefVec);
    pSoldier->SetFireSectorCone(_Data._FocusDot, vRefVec, true);
    if (kTracker._bUseFavouredArc)
        kTracker.SetFavouredArc(vRefVec, _Data._FocusDot);
    CAIActor *pTarget = pThreat ? pThreat->_pActor->_pActor : nullptr;
    ZeroVector3 lastKnownPos = _Data._Target;
    if ((!_Data._bSuppression || _Data._bPrecision) && pThreat && !_Data._bFireAtPointOnly)
        lastKnownPos = pThreat->_LastKnownPos;
    if (_Data._Mode == MODE_CORNER) {
        if (!pThreat && !_Data._bPrecision)
            lastKnownPos = _LastTargetPos;
        pSoldier->_CornerCoverDot = 0.0f;
        if (pThreat) {
            const ZeroVector3 aim = (lastKnownPos - pSoldier->GetEyePos(true, false)).GetNormalizeXZ();
            pSoldier->_CornerCoverDot = aim.Dot(-_Data._pCoverEdge->GetNormal()) - 0.04f;
        }
    }
    CRulesManager &kManager = CRulesManager::Get();
    CAISoldier *pTargetSoldier = pTarget ? pTarget->GetSoldierPtr() : nullptr;
    const bool bTargetDucked = pTargetSoldier && pTargetSoldier->IsOhCrap() &&
            kManager.GetCoverage(pTargetSoldier, pSoldier, nullptr, false, false) > COVERAGE_NONE;
    if (pTarget && bNewThreatLock)
        kTracker.SetThreatLock(true, pTarget->_pCore);

    CAIRulesHelper &kRules = pSoldier->GetRulesHelperRoot();
    const bool bIsLeader = pSoldier->IsLeader();
    const bool bNeedPotShot = kRules._bPotShot && bIsLeader;
    const bool bShouldDuck =
            kRules._State == CAIRulesHelper::STATE_SUPPRESSED || (!bIsLeader && kRules._bPotShot);
    const bool bWasUnderSuppression = _bWasUnderSuppression;
    _bWasUnderSuppression = bShouldDuck;
    bool bCovered = true;
    if (pThreat) {
        const TCoverage eCoverage = kManager.GetCoverage(pSoldier, pTarget, nullptr, false, false);
        bCovered = eCoverage != COVERAGE_NONE && eCoverage != COVERAGE_PRONE;
    }
    bool bShouldShoot = true;
    if (!_Data._bPrecision) {
        if (!(_Data._bSuppression && pSoldier->_pCell && pSoldier->_pCell->IsStairs()) && !pThreat &&
                !_Data._bFireAtPointOnly)
            bShouldShoot = false;
        else
            bShouldShoot = !pSoldier->HasProjectileWeapon() || !pSoldier->IsPlayable();
    }

    if (_Data._Mode == MODE_CORNER && _State != STATE_INIT && _State != STATE_MOVINGINTOPOS && _Data._bAllowReadjust &&
            _Data._bStanding && pThreat && _ReadjustTime <= 0.0f && pSoldier->IsIdle(_FiringPosture) &&
            !pSoldier->_bMoving && !pHuman->GetWaypointIT().ptr) {
        ZeroVector3 threatPos = pThreat->_LastKnownPos;
        if (!_LastTargetPos.NearlyEquals(threatPos, 0.5f) && !pSoldier->IsFiring() && pHuman->_IdleReq != IDLE_RECOVER &&
                !kRules.IsSuppressed(!bIsLeader)) {
            _LastTargetPos = threatPos;
            ZeroVector3 newMark, newFace;
            if (ChooseCornerPos(newMark, newFace)) {
                if (!_Data._bStanding) {
                    pSoldier->SetStopFacing(newFace);
                } else if ((newMark - pSoldier->GetFeetPos()).GetLengthXZ() > 0.06f) {
                    _Vlist.RemoveAll();
                    _Vlist.Prepend(newMark);
                    CAISoldierMoveActionSetup moveSetup(*pSoldier, _Vlist, newFace, MOVE_RSH_SIGHT, pHuman->_IdleReq, nullptr,
                            false);
                    CAIActionHandle moveAction =
                            CAIResourceManager::Get().AllocAction(static_cast<CAISoldierMoveAction *>(nullptr), &moveSetup);
                    pSoldier->QueueAction(moveAction, AQT_DEFAULT, nullptr, false);
                }
            }
            _ReadjustTime = 1.0f;
        }
    }
    if (!_Data._bHoldFire && !pHuman->IsOutOfAmmo() && _State != STATE_FRIENDLYFIRE && _State != STATE_BEGINFRIENDLYFIRE &&
            _State != STATE_POSTSUPPRESSION && kRules._State != CAIRulesHelper::STATE_SUPPRESSED)
        ApplyOurFirepower(dt, vRefVec, fArc, pThreat);

    const bool bArrived = !_Data._bWhileMoving ||
            (CAISoldier::CloseToPoint(_Data._InitialPos, pSoldier->GetFeetPos(), 2.0f) && !pHuman->IsMoving());
    if (_Data._bStopWhenDoneMoving && _bInPosition && !pSoldier->_bMoving && bArrived) {
        End(AER_COMPLETED);
        return true;
    }
    if (_Data._bLoseCover && pSoldier->CanStartPrecisionFireZoom() && _State != STATE_AIRSTRIKE)
        pSoldier->_ForcedCoverage = 3;
    if (_Data._bPrecision)
        _LeanTimer = 0.0f;

    switch (_State) {
    case STATE_INIT:
        if (!_bInPosition && !_Data._bWhileMoving && _Data._bCheckInitialPos)
            break;
        _LeanTimer -= dt;
        if (_LeanTimer <= 0.0f)
            _State = STATE_BEGINFIRE;
        break;

    case STATE_IDLE: {
        CAIScanner &kScanner = pSoldier->_Scanner;
        kScanner._bDisable = false;
        if (bShouldShoot) {
            _StartDelayLeft = _bUrgent ? 0.0f : pSoldier->CalcDesyncTime();
            _State = STATE_BEGINFIRE;
            kScanner.Disable();
        } else {
            if (!_Data._bWhileMoving) {
                _FiringPosture = pSoldier->ChooseFiringPosture(_Data._bStanding, false,
                        _Data._bUseDesiredWeapon ? &_Data._DesiredWeapon : nullptr, _Data._bExternalPostureChoice, FIRE_NORMAL,
                        false, false);
                if (pHuman->_IdleReq != _FiringPosture)
                    pSoldier->SetStopPosture(_FiringPosture, true, true);
            }
            if (!_bFocus && pThreat)
                break;
            if (!pThreat && pSoldier->IsSpecialRushing()) {
                kScanner.Scan(nullptr, true, false, false, false, true);
                break;
            }
        }
        ZeroVector3 dir = _Data._Target - pSoldier->GetWorldPos();
        kScanner.Scan(&dir, false, _bInPosition, false, false, true);
        break;
    }

    case STATE_INCOVER: {
        _bRecoveryReload = false;
        _StateTime -= dt;
        if (_Data._Mode == MODE_COVER && !bCovered && !bFiringWhileMoving && !pSoldier->HasProjectileWeapon()) {
            _StateTime = 0.0f;
            _Data._bHoldFire = false;
        }
        if (pHuman->IsOutOfAmmo()) {
            if (kRules.IsSuppressed(true) && pHuman->_IdleReq != IDLE_RECOVER)
                pSoldier->SetStopPosture(IDLE_RECOVER, true, true);
            break;
        }
        if (bShouldDuck && !bWasUnderSuppression) {
            _State = STATE_BEGINLEANIN;
            break;
        }
        if (_StateTime <= 0.0f && pHuman->_pAnim->_Mode == CHuman::MODE_IDLE && !bShouldDuck) {
            if (bWasUnderSuppression) {
                _State = STATE_BEGINPOSTSUPPRESSIONLEANIN;
                break;
            }
            if (pSoldier->_bCoward && kRules.IsUnderFire()) {
                _State = STATE_BEGINLEANIN;
                break;
            }
            if (!_Data._bHoldFire) {
                _State = STATE_BEGINLEANOUT;
                break;
            }
        }
        const TIdlePosture ePosture = ChooseInPosture(bShouldDuck, false, bIsLeader);
        if (pHuman->_IdleReq != IDLE_RECOVER && pHuman->_IdleReq != ePosture)
            _State = STATE_BEGINLEANIN;
        break;
    }

    case STATE_BEGINLEANOUT:
        _LeanTimer = pSoldier->CalcDesyncTime();
        _StateTime = kManager.GetAttackTime(pSoldier);
        _ShotDecayTime = 0.0f;
        _bTargetWasKnown = false;
        _State = STATE_LEANOUT;
        break;

    case STATE_LEANOUT:
        _LeanTimer -= dt;
        if (_LeanTimer > 0.0f)
            break;
        _FiringPosture = ChooseOutPosture(lastKnownPos);
        if (!bNeedPotShot && (pHuman->IsOutOfAmmo() || bShouldDuck || (_Data._bHoldFire && !_Data._bPrecision)))
            _State = STATE_BEGINLEANIN;
        if (pHuman->_IdleReq != _FiringPosture)
            pSoldier->SetStopPosture(_FiringPosture, true, true);
        else if (pHuman->ReadyToShoot())
            _State = STATE_BEGINFIRE;
        break;

    case STATE_BEGINCORNERPOTSHOTALIGNMENT:
        MoveIntoFiringPosition();
        _bInPosition = false;
        _State = STATE_CORNERPOTSHOTALIGNMENT;
        break;

    case STATE_CORNERPOTSHOTALIGNMENT:
        if (_bInPosition && pHuman->_pAnim->_Mode == CHuman::MODE_IDLE)
            _State = STATE_BEGINLEANOUT;
        break;

    case STATE_BEGINPOSTSUPPRESSIONLEANIN:
        if (_Data._Mode == MODE_CORNER && !bNeedPotShot && _Data._bStanding) {
            End(AER_COMPLETED);
            break;
        }
        _LeanTimer = pSoldier->CalcDesyncTime();
        _StateTime = kManager.SUPPRESSED_RECOVERYTIME;
        _ShotDecayTime = 0.0f;
        _State = STATE_POSTSUPPRESSION;
        break;

    case STATE_POSTSUPPRESSION:
        _StateTime -= dt;
        if (_StateTime <= 0.0f)
            _State = STATE_INCOVER;
        break;

    case STATE_BEGINPOSTRECOVERYLEANIN:
        if (_Data._Mode == MODE_CORNER && !bNeedPotShot && _Data._bStanding) {
            End(AER_COMPLETED);
            break;
        }
        _LeanTimer = pSoldier->CalcDesyncTime();
        _StateTime = bNeedPotShot ? 0.0f : 1.0f;
        _ShotDecayTime = 0.0f;
        _State = STATE_LEANIN;
        _Data._bHoldFire = pSoldier->IsPlayable() && !pSoldier->HasProjectileWeapon();
        break;

    case STATE_BEGINLEANIN:
        if (pSoldier->IsFiring())
            break;
        if (_Data._Mode == MODE_CORNER && pSoldier->_pCell && pSoldier->_pCell->IsIndoor() && !bShouldDuck) {
            _State = STATE_BEGINLEANOUT;
            break;
        }
        _LeanTimer = pSoldier->CalcDesyncTime();
        _StateTime = kManager.GetDuckTime(pSoldier);
        _ShotDecayTime = 0.0f;
        _State = STATE_LEANIN;
        break;

    case STATE_LEANIN: {
        CAIManager::Get().SendVO(VOMACROEVENT_DUCKBACK, ZeroVector3(), pSoldier->GetTeamHandle(), _pCore);
        const TIdlePosture ePosture = ChooseInPosture(bShouldDuck, false, bIsLeader);
        if (bNeedPotShot) {
            _State = _Data._Mode == MODE_CORNER ? STATE_BEGINCORNERPOTSHOTALIGNMENT : STATE_BEGINLEANOUT;
            break;
        }
        const bool bIdle = pHuman->_pAnim->_Mode == CHuman::MODE_IDLE;
        if (pHuman->_IdleReq != ePosture && bIdle && !pHuman->GetSoldier()->_bPathing) {
            if (_Data._Mode == MODE_CORNER && ePosture == IDLE_RECOVER) {
                _bRecoveryReload =
                        CRandomManager::Get()._aiRand.GetRandFloat() < CAITuning::Get().RECOVERY_RELOADCHANCE;
                CornerRecovery();
            } else {
                pSoldier->SetStopPosture(ePosture, true, true);
            }
        } else if (bIdle) {
            _State = STATE_INCOVER;
        }
        break;
    }

    case STATE_BEGINFRIENDLYFIRE:
        _FriendlyFireAnimTime = pSoldier->CalcDesyncTime() + 5.0f;
        _State = STATE_FRIENDLYFIRE;
        if (!pSoldier->_bMoving && !pHuman->IsMoving() && pHuman->IsSighted()) {
            TIdlePosture ePosture;
            const CRC anim = pSoldier->ChooseWaveOffAnimation(ePosture);
            if (anim != CRC())
                pHuman->QueueCustomAnim(anim, nullptr, ePosture, ePosture, false, false, nullptr);
        }
        break;

    case STATE_FRIENDLYFIRE:
        _FriendlyFireAnimTime -= dt;
        if (_FriendlyFireAnimTime <= 0.0f) {
            _State = STATE_BEGINFRIENDLYFIRE;
            break;
        }
        UpdateFriendlyFire();
        if (!_FriendlyFireList.GetCount())
            _State = STATE_BEGINFIRE;
        else
            CAIManager::Get().SendVO(VOMACROEVENT_FRIENDLYFIRESEND, ZeroVector3(), CAITeamHandle(), pSoldier->_pCore);
        break;

    case STATE_BEGINFIRE:
        if (_Data._Mode == MODE_POINT && !_Data._bWhileMoving && !pHuman->IsMoving()) {
            _FiringPosture = pSoldier->ChooseFiringPosture(_Data._bStanding, false,
                    _Data._bUseDesiredWeapon ? &_Data._DesiredWeapon : nullptr, _Data._bExternalPostureChoice, FIRE_NORMAL,
                    false, _Data._bPrecision);
            if (pHuman->_IdleReq != _FiringPosture)
                pSoldier->SetStopPosture(_FiringPosture, true, true);
        }
        _LeanTimer = pSoldier->CalcDesyncTime();
        _StateTime = kManager.GetAttackTime(pSoldier);
        _BurstTimeLeft = _Data._MinBurstTime;
        _State = STATE_FIRE;
        _bTargetWasKnown = false;
        pSoldier->_bCanFaceWall = true;
        if (_Data._Mode == MODE_CORNER) {
            const ZeroVector3 offset = _Data._pCoverEdge->GetEdgeVector() * -0.5f;
            pSoldier->_CellCheckOffset = _Data._bFlipped ? -offset : offset;
        }
        break;

    case STATE_FIRE: {
        _LeanTimer -= dt;
        if (_LeanTimer > 0.0f)
            break;
        _StateTime -= dt;
        if (!pSoldier->_bFireZoneActive && !pHuman->IsMoving() && !pSoldier->_bMoving && !_Data._bWhileMoving &&
                (pHuman->_pAnim->_Mode == CHuman::MODE_IDLE || IsShiftedPosture(pHuman->_IdleReq) || pSoldier->IsFiring())) {
            ZeroVector3 dir = _Data._Target - pSoldier->GetWorldPos();
            pSoldier->SetFireZone(dir);
        }
        if (bFiringWhileMovingFallingEdge && !_Data._bStopWhenDoneMoving) {
            _Data._bWhileMoving = false;
            _State = STATE_BEGINLEANOUT;
            break;
        }
        if ((_Data._Mode == MODE_COVER && _Data._bHoldFire && !bFiringWhileMoving && !_Data._bPrecision && !bNeedPotShot) ||
                (pSoldier->_bCoward && kRules.IsUnderFire())) {
            _State = STATE_BEGINLEANIN;
            break;
        }
        if (_Data._Mode != MODE_POINT && !bFiringWhileMoving) {
            if (pHuman->IsOutOfAmmo() || bShouldDuck) {
                _State = STATE_BEGINLEANIN;
                break;
            }
            if (bCovered && !_Data._bPrecision && _StateTime <= 0.0f && kTracker.GetLastShooter() &&
                    (kRules.IsEngaged() || kRules._State == CAIRulesHelper::STATE_SUPPRESSED)) {
                _State = STATE_BEGINLEANIN;
                break;
            }
        }
        if (_Data._Mode == MODE_COVER && !bFiringWhileMoving && _Data._pCoverEdge) {
            CAICellEdge *pEdge = _Data._pCoverEdge;
            if (pEdge->IsMedCover() && !pSoldier->IsStanding()) {
                _State = STATE_BEGINLEANOUT;
                break;
            }
            if (pEdge->IsLowCover()) {
                const ZeroVector3 feetPos = pSoldier->GetFeetPos();
                const ZeroVector3 eyePos = pSoldier->IsKneeling()
                        ? ZeroVector3(feetPos.x, feetPos.y + 1.0f - 0.025f, feetPos.z)
                        : pSoldier->GetEyePos(false, false);
                if (!pSoldier->HaveLOS(lastKnownPos, &eyePos, false, false, true, false) ||
                        !pSoldier->HaveSafeShotAt(lastKnownPos, nullptr, true, nullptr)) {
                    _State = STATE_BEGINLEANOUT;
                    break;
                }
            }
        }
        if (_BurstTimeLeft > 0.0f) {
            _BurstTimeLeft -= dt;
            if (_BurstTimeLeft <= 0.0f)
                End(AER_COMPLETED);
        }
        if (pSoldier->FratricideRisk(false) || (_Data._Mode != MODE_CORNER && pSoldier->FacingIntoWall())) {
            if (_Data._bStopIfShotLost)
                End(AER_COMPLETED);
            break;
        }
        const TIdlePosture eIdle = pHuman->_IdleReq;
        const bool bShifted = eIdle == IDLE_STD_SIGHT_SHIFT_L || eIdle == IDLE_STD_SIGHT_SHIFT_R ||
                eIdle == IDLE_KNL_SIGHT_SHIFT_L || eIdle == IDLE_KNL_SIGHT_SHIFT_R;
        if (_Data._Mode == MODE_CORNER && !bShifted)
            _FiringPosture = pSoldier->IsStanding() ? IDLE_STD_SIGHT : IDLE_KNL_SIGHT;
        if (!bFiringWhileMoving && eIdle != _FiringPosture) {
            _State = _Data._Mode == MODE_POINT ? STATE_BEGINFIRE : STATE_BEGINLEANOUT;
            break;
        }
        if (pSoldier->IsPinned() && !bFiringWhileMoving) {
            _Data._bExternalPostureChoice = false;
            _State = STATE_BEGINFIRE;
            break;
        }
        if (!pThreat && pSoldier->IsSpecialRushing()) {
            pSoldier->_Scanner.Scan(nullptr, true, false, false, false, true);
        } else if (pThreat || !pSoldier->_bScanPermission) {
            ZeroVector3 toTarget = Normalize(lastKnownPos - pSoldier->GetWorldPos());
            const bool bAllowTurn = _Data._Mode != MODE_CORNER && _bInPosition && !bFiringWhileMoving &&
                    !_Data._bStopWhenDoneMoving;
            pSoldier->_Scanner.Scan(&toTarget, false, bAllowTurn, false, false, true);
        }
        if (_StartDelayLeft > 0.0f) {
            _StartDelayLeft -= dt;
            if (_StartDelayLeft < 0.0f)
                _StartDelayLeft = 0.0f;
            break;
        }
        static_cast<CSoldier *>(pHuman)->_ReloadType = pSoldier->ChooseReloadType(
                _Data._Mode == MODE_COVER || _Data._bPrecision, _Data._Mode == MODE_CORNER, _Data._bFlipped);
        CWeapon *pWeapon = pHuman->_pCurrentWeapon;
        if (pWeapon && !pWeapon->_Ammo[pWeapon->_FiringMode == FIRING_PROJECTILE] &&
                pHuman->_pAnim->_Mode == CHuman::MODE_IDLE) {
            if (CWeapon *pGun = pSoldier->GetWeapon()) {
                const bool bProjectile = pGun->_FiringMode == FIRING_PROJECTILE;
                if (pGun->_Ammo[bProjectile]) {
                    pSoldier->_ReloadTime = CAITuning::Get().TACTICALRELOADTIME;
                } else {
                    const AMMO_TYPE type = bProjectile ? pGun->_pParams->projectileType : pGun->_pParams->bulletType;
                    const CAITeam *pTeam = pSoldier->GetTeam();
                    if ((!pTeam || pTeam->_pInventory->GetCount(type)) && pGun->_BurstTime <= 0.0f) {
                        pSoldier->_ReloadTime = CAITuning::Get().TACTICALRELOADTIME;
                        if (pHuman->ReloadGun()) {
                            if (_Data._bStopWhenClipDone)
                                End(AER_COMPLETED);
                            break;
                        }
                    }
                }
            }
        }
        UpdateFriendlyFire();
        if (!_Data._bPrecision && _FriendlyFireList.GetCount() > 0) {
            _State = STATE_BEGINFRIENDLYFIRE;
            break;
        }
        if (!pSoldier->IsAtEase() && _bInPosition && (!_Data._bHoldFire || bNeedPotShot) && bShouldShoot && pWeapon) {
            const bool bPrecisionShot = _Data._bPrecision && !_Data._bSuppression;
            const ZeroVector3 muzzlePos = pWeapon->GetMuzzlePos();
            bool bClear = true;
            if (_Data._FiringMode == FIRE_NORMAL) {
                const bool bBlind = _Data._bPrecision && !pThreat;
                if (bBlind || _Data._bSuppression || _Data._bFireAtPointOnly || _Data._BulletType == BT_SUPPRESS) {
                    const bool bHaveLOS = pSoldier->HaveLOS(lastKnownPos, &muzzlePos, false, false, true, false);
                    bClear = bHaveLOS || bBlind;
                } else {
                    bClear = pThreat && pThreat->VisibleFromPos(muzzlePos, false);
                }
            }
            if (bClear && pHuman->ReadyToShoot()) {
                if (_Data._FiringMode != FIRE_SECONDARY &&
                        pHuman->GetCurTweakDirection().Dot(pSoldier->_Scanner._CurVisualScanVector) < 0.97f)
                    break;
                if (pTarget)
                    pTarget->TweakShootPos(lastKnownPos, pSoldier);
                const CRC cFaction = pSoldier->_pCore->_cFaction;
                if (bPrecisionShot && _Data._FiringMode == FIRE_NORMAL) {
                    if (CAirstrikeChopper::Get().GetNumAirstrikes(cFaction) > 0 && pSoldier->GetWeapon()->_pParams->bAirStrike) {
                        if (_Data._Accuracy == 1.0f) {
                            if (CAirstrikeChopper::Get().StartAirstrike(_Data._Target, pSoldier->_pCore)) {
                                _StateTime = 5.0f;
                                _State = STATE_AIRSTRIKE;
                                pSoldier->_ForcedCoverage = 0;
                                break;
                            }
                            End(AER_COMPLETED);
                        }
                    } else {
                        if (kTracker._bUseFavouredArc)
                            kTracker.SetFavouredArc(vRefVec, fArc);
                        kTracker.Update(0.0f, true, false);
                        // the update can drop threats: the original keeps the old pointer
                        pThreat = pTarget ? kTracker.FindThreatByActor(pTarget) : nullptr;
                        PrecisionShot(*this, kTracker.ChooseThreatInArc(fArc, &vRefVec, &vFutureEyes, false, true));
                    }
                }
                if (!bPrecisionShot || CAirstrikeChopper::Get().GetNumAirstrikes(cFaction) <= 0 ||
                        !pSoldier->GetWeapon()->_pParams->bAirStrike) {
                    if (_Data._bPrecision && _Data._FiringMode == FIRE_SECONDARY)
                        pWeapon->_NextBendForce = (1.0f - _Data._Accuracy) * 10.0f;
                    const bool bFired = pHuman->FireGun(lastKnownPos, pTarget);
                    if (bPrecisionShot) {
                        CScoreManager::s_pMe->Increment(9, pSoldier, 1);
                        ++_pCore->_coreStats._iPrecisionShotsAttempted;
                    }
                    if (pTargetSoldier &&
                            kManager.GetCoverage(pTargetSoldier, pSoldier, nullptr, false, false) == COVERAGE_FULL)
                        CAIManager::Get().SendVO(VOMACROEVENT_ENEMYIMMUNE, ZeroVector3(), CAITeamHandle(), pSoldier->_pCore);
                    if (bFired) {
                        ++_ShotsFired;
                        kRules.RecordBullet();
                        if (bPrecisionShot)
                            _Data._bHoldFire = true;
                        if ((_Data._FiringMode == FIRE_SECONDARY && !_Data._bPrecision) ||
                                (_Data._nShots > 0 && --_Data._nShots == 0)) {
                            End(AER_COMPLETED);
                            break;
                        }
                    }
                }
            } else if (_Data._Mode == MODE_CORNER && !bShifted && !bFiringWhileMoving) {
                _State = STATE_BEGINLEANOUT;
                break;
            }
        }
        if (_bTargetWasKnown && pThreat && (!pThreat->IsKnown() || bTargetDucked)) {
            _ShotDecayTime = pSoldier->ChooseShotDecayTime();
            _bTargetWasKnown = false;
        }
        if (_ShotDecayTime > 0.0f)
            _ShotDecayTime -= dt;
        if (pThreat && pThreat->IsKnown() && !bTargetDucked)
            _bTargetWasKnown = true;
        if (_Data._Mode != MODE_CORNER || bFiringWhileMoving)
            break;
        if (pThreat && pSoldier->HaveLOS(ZeroVector3(pThreat->_LastKnownPos), nullptr, false, false, true, false))
            break;
        if (!bShifted)
            _State = STATE_BEGINLEANOUT;
        break;
    }

    case STATE_AIRSTRIKE:
        _StateTime -= dt;
        if (_StateTime <= 0.0f)
            End(AER_COMPLETED);
        break;

    default:
        break;
    }
    return true;
}

void CAISoldierFireAction::ApplyOurFirepower(float dt, const ZeroVector3 &vRefVec, float fArc, CAIThreat *pThreat) {
    CAISoldier *pSoldier = GetSoldier();
    CAIThreatTracker &kTracker = pSoldier->_ThreatTracker;
    ZeroList<CCore *> kVictims;
    for (auto *pNode = kTracker._Threats.GetFirst(); pNode; pNode = pNode->next) {
        CAIThreat &kThreat = pNode->info;
        if (kThreat._bLostAndGone || kThreat._Radius != 0.0f || kThreat._bTargetLost)
            continue;
        const ZeroVector3 v = Normalize(kThreat._LastKnownPos - pSoldier->GetEyePos(false, false));
        const bool bFavoured = kTracker._bUseFavouredArc;
        const ZeroVector3 vForward = bFavoured ? kTracker._FavouredConeDir
                : pSoldier->_Scanner._bDoingGunScan ? pSoldier->_Scanner._CurScanVector
                                                    : pSoldier->_Scanner._pParent->GetStopFacing();
        const float fConeArc = bFavoured ? kTracker._FavouredConeArc : pSoldier->_CurFOVDot;
        const CAIActor *pActor = kThreat._pActor->_pActor;
        if (pActor && vForward.Dot(v) >= fConeArc)
            kVictims.Append(pActor->_pCore);
    }
    bool bReallySuppression = _Data._bSuppression && !pSoldier->GetRulesHelperRoot().IsSuppressed(true);
    if (pSoldier->GetWeapon()->IsMounted() ||
            (pSoldier->_pVehicle && pSoldier->_pSoldier->_pCurrentWeapon && pSoldier->_pSoldier->_pCurrentWeapon->IsMounted()))
        bReallySuppression |= kTracker.ChooseThreat() != nullptr;
    if (const CAISoldierSelfPreservationAction *pSelf = pSoldier->GetSelfPreservationPtr())
        bReallySuppression |= pSelf->_Data._bOpenThreatsOnly &&
                pSelf->_State == CAISoldierSelfPreservationAction::STATE_FIRING && pSelf->_Data._bAllowDefensiveSuppression;
    bReallySuppression |= g_AIAllSuppress;
    CAIActor *pTarget = pThreat && pThreat->_Radius == 0.0f && !pThreat->_bTargetLost ? pThreat->_pActor->_pActor : nullptr;
    CRulesManager::Get().ApplyFirepower(pSoldier, pTarget, dt, bReallySuppression, kTracker._bUseFavouredArc, vRefVec,
            fArc, kVictims);
}

void CAISoldierFireAction::ForceRecovery() {
    _State = STATE_BEGINLEANIN;
}

bool CAISoldierFireAction::ComputeAroundCornerTarget(CAICellEdge *pCornerEdge, bool bHiV, ZeroVector3 &outTarget,
        ZeroVector3 &outOrigin, float fMaxLookAhead) {
    ZeroVector3 kOrigin = bHiV ? pCornerEdge->_v2 : pCornerEdge->_v1;
    kOrigin.y += 1.4f;
    ZeroVector3 kToCorner = Normalize(pCornerEdge->_v2 - pCornerEdge->_v1);
    if (!bHiV)
        kToCorner = -kToCorner;
    kOrigin = kToCorner * 1.7f + kOrigin;
    ZeroVector3 dir = -pCornerEdge->GetNormal();
    CAICellEdge *pNext = CAICellmap::Get().FindSharedClosedEdge(pCornerEdge->GetParentCell(nullptr), pCornerEdge, bHiV,
            nullptr, nullptr);
    if (pNext && pNext->IsStairs()) {
        // the far side of the stairs tells whether they go up or down
        CAICellEdge *pFar = pNext->_pOtherCell->GetEdge((pNext->_OtherEdgeIndex + 2) % 4);
        const float fHere = pNext->_pParentCell->GetPlane();
        dir.y += pFar->_pParentCell->GetPlane() > fHere ? 0.707f : -0.707f;
        dir.Normalize();
    }
    bool bSuccess = false;
    outTarget = CAITeamFireAction::GenerateTargetPointFromRay(kOrigin, dir, &bSuccess, true, false, fMaxLookAhead);
    outOrigin = kOrigin;
    return bSuccess;
}

void CAISoldierFireAction::UpdateFriendlyFire() {
    CAISoldier *pSoldier = GetSoldier();
    _FriendlyFireList.RemoveAll();
    if (_Data._bHoldFire)
        return;
    const unsigned int uSide = pSoldier->_Side;
    if (uSide >= 32 || CRulesManager::Get()._RuleTypes[uSide])
        return;
    CAITeamHandle hTeams[64];
    const int nTeams = CAIManager::Get().GetTeamList(hTeams, 64);
    for (int i = 0; i < nTeams; ++i) {
        CAITeam *pTeam = hTeams[i].GetAITeam();
        if (!pTeam || !pTeam->GetLeader())
            continue;
        for (auto *pNode = pTeam->_Soldiers.GetFirst(); pNode; pNode = pNode->next) {
            CAIActor *pActor = pNode->info->_pActor;
            CAISoldier *pOther = pActor ? pActor->GetSoldierPtr() : nullptr;
            if (!pOther || pOther == pSoldier || pOther->_pSoldier->IsMoving() || pOther->IsHostileTo(*pSoldier) ||
                    pOther->IsCuriousTo(*pSoldier))
                continue;
            const CFireSectorCone &kCone = pSoldier->_FireSectorCone;
            const ZeroVector3 toUs = Normalize(pOther->GetWorldPos() - kCone._Origin);
            if (kCone._CenterV.Dot(toUs) < kCone._fDotArc)
                continue;
            if (Distance(pSoldier->GetEyePos(false, false), pOther->GetEyePos(false, false)) >=
                    CRulesManager::Get().FIRING_FRIENDLYRANGE)
                continue;
            if (!pSoldier->HaveLOS(pOther->GetEyePos(true, false), nullptr, false, true, true, false))
                continue;
            const CAITeam *pOurRoot = pSoldier->GetTeam()->GetRoot();
            if (pOther->GetTeam()->GetRoot() != pOurRoot || pOurRoot->_bBuddiesMoved) {
                _FriendlyFireList.Append(pNode->info);
                CAIManager::Get().SendVO(VOMACROEVENT_FRIENDLYFIRERECV, ZeroVector3(), CAITeamHandle(), pNode->info);
            }
        }
    }
}

ZeroVector3 CAISoldierFireAction::ComputeStandingCornerRecoveryPos() {
    ZeroVector3 offset;
    CAIFormationManager::Get().GetStandardOffset(offset, CAIFormationManager::FILE_LEADERFRONT, 2, -_CoverDir,
            _Data._bFlipped);
    CAICellEdge *pEdge = _Data._pCoverEdge;
    ZeroVector3 vFudge = Normalize(pEdge->_v2 - pEdge->_v1);
    if (!_Data._bFlipped)
        vFudge = vFudge * -1.0f;
    ZeroVector3 vRecoveryPos = _Data._InitialPos + vFudge * 0.5f;
    vRecoveryPos = vRecoveryPos - pEdge->GetNormal() * 0.5f;
    CAIManager::Get().SnapPoint(vRecoveryPos, _Data._InitialPos);
    return offset * CAITuning::Get().FORMATION_LINEFORMATIONSPACING + vRecoveryPos;
}

void CAISoldierFireAction::CornerRecovery() {
    CAISoldier *pSoldier = GetSoldier();
    ZeroVector3 vRecoveryPos;
    if (_Data._bStanding)
        vRecoveryPos = ComputeStandingCornerRecoveryPos();
    pSoldier->_pSoldier->CornerRecover(CornerSide(_Data), vRecoveryPos, -_Data._pCoverEdge->GetNormal());
}

void CAISoldierFireActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    _ActionData.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _AvoiderAction);
    LoadSave_Pointers(pStream, pass, _pThreatLock);
    LoadSave_Values(pStream, pass, _MinBurstTime, _Target, _InitialPos, _pCoverEdge, _CoverCorner, _FocusDot, _BulletType,
            _RushFacing, _Mode, _DesiredWeapon, _nShots, _FiringMode, _Accuracy, _MaxPrecisionTime, _ReturnPos,
            _ReturnDir, _ReturnPosture, _Flags);
}

void CAISoldierFireAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    LoadSave_VectorList(_Vlist, pStream, pass);
    LoadSave_CoreList(_FriendlyFireList, pStream, pass);
    LoadSave_Values(pStream, pass, _PointFireEnRoute, _GetPositionAction, _GetLOSAction, _FirePositionAction, _FrameStall,
            _LeanTimer, _StartDelayLeft, _BurstTimeLeft, _ReadjustTime, _PrevPosture, _PrevFacing, _CoverDir,
            _LastTargetPos, _CoverLineA, _CoverLineB, _FromTargetRay, _FirePosStopFacing, _State, _StateTime,
            _ShotDecayTime, _ReturnPos, _ReturnDir, _ReturnPosture, _FiringPosture, _ShotsFired, _SectorTime,
            _FriendlyFireAnimTime, _Flags);
}

TAIActionQueueType CAISoldierFireAction::GetDefaultQueue() {
    return AQT_ANYFIRE;
}

CAISoldierFireAction *CAISoldierFireAction::GetSoldierFirePtr() {
    return this;
}

CAISoldierPathAction *CAISoldierFireAction::GetPathAction() {
    return static_cast<CAISoldierPathAction *>(_FirePositionAction.GetPtr());  // inlined
}

bool CAISoldierFireAction::MadePositionDecision() {
    return _bMadePositionDecision;  // inlined
}

bool CAISoldierFireAction::IsHolding() {
    return _Data._bHoldFire;  // inlined
}

bool CAISoldierFireAction::IsFriendlyHolding() {
    return _State == STATE_BEGINFRIENDLYFIRE || _State == STATE_FRIENDLYFIRE;  // inlined
}

bool CAISoldierFireAction::IsSuppressing() {
    return _Data._bSuppression;  // inlined
}

void CAISoldierFireAction::SetAccuracy(float fAccuracy) {
    _Data._Accuracy = fAccuracy;  // inlined
}

int CAISoldierFireAction::GetShotsFired() {
    return _ShotsFired;  // inlined
}

bool CAISoldierFireAction::IsCorner() {
    return _Data._Mode == MODE_CORNER;  // inlined
}

bool CAISoldierFireAction::IsStanding() {
    return _Data._bStanding;  // inlined
}

bool CAISoldierFireAction::IsFlipped() {
    return _Data._bFlipped;  // inlined
}

void CAISoldierFireAction::SetFiringMode(TFiring FiringMode) {
    _Data._FiringMode = FiringMode;  // inlined
}

void CAISoldierFireAction::ForceDuck() {
    UNPORTED("CAISoldierFireAction::ForceDuck");  // inlined
}

CAICellEdge *CAISoldierFireAction::GetCoverEdge() {
    return _Data._pCoverEdge;  // inlined
}

ZeroVector3 CAISoldierFireAction::GetCoverDir() {
    return _CoverDir;  // inlined
}

void CAISoldierFireAction::SetAvoiderAction(const CAIActionHandle &handle) {
    _Data._AvoiderAction = handle;  // inlined
}

bool CAISoldierFireAction::IsPrecision() {
    return _Data._bPrecision;  // inlined
}

CAISoldierFireActionSetup::CAISoldierFireActionSetup() {}

CAISoldierFireActionSetup::CAISoldierFireActionSetup(CAISoldier *pSoldier, const ZeroVector3 &Target, TMode Mode,
        const ZeroVector3 &InitialFiringPosition, bool bStanding, bool *pbFlipped, float MinBurstTime,
        ZeroVector3 *pCorner, bool bCheckInitialPos, bool bAllowReadjust, bool bFullAuto, bool bSuppression,
        CAICellEdge *pCoverEdge, float focusDot, ZeroVector3 *pRushFacing, TBulletType bulletType, bool bFindCover,
        bool bGetLOS, bool bWhileMoving, bool bReturnWhenFinished, bool bStopIfShotLost, bool bFireAtPointOnly,
        WEAPON_TYPE DesiredWeapon, bool bExternalPostureChoice, int nShots, TFiring FiringMode,
        bool bForceInitialFacing, bool bHoldFire, bool bUsePool, bool bThreatLock, bool bStopWhenDoneMoving,
        bool bLoseCover, bool bPrecision, float Accuracy, bool bAllowGetLOSMovement, bool bStopWhenShotsFired,
        float fMaxPrecisionTime, CAIActor *pThreatLock, bool bAllowSidestepping, ZeroVector3 *pReturnPos,
        ZeroVector3 *pReturnDir, TIdlePosture *pReturnPosture)
    : CAIActionSetup(pSoldier) {
    _Target = Target;
    _bStanding = bStanding;
    _InitialPos = InitialFiringPosition;
    _pCoverEdge = pCoverEdge;
    _BulletType = bulletType;
    _Mode = Mode;
    _nShots = nShots;
    _FiringMode = FiringMode;
    _pThreatLock = pThreatLock;
    _MinBurstTime = MinBurstTime;
    _FocusDot = focusDot;
    _Accuracy = Accuracy;
    _bCheckInitialPos = bCheckInitialPos;
    _bAllowReadjust = bAllowReadjust;
    _bFullAuto = bFullAuto;
    _bSuppression = bSuppression;
    _bFindCover = bFindCover;
    _bGetLOS = bGetLOS;
    _bWhileMoving = bWhileMoving;
    _bReturnWhenFinished = bReturnWhenFinished;
    _bStopIfShotLost = bStopIfShotLost;
    _bFireAtPointOnly = bFireAtPointOnly;
    _bExternalPostureChoice = bExternalPostureChoice;
    _bForceInitialFacing = bForceInitialFacing;
    _bHoldFire = bHoldFire;
    _bUsePool = bUsePool;
    _bThreatLock = bThreatLock;
    _bStopWhenDoneMoving = bStopWhenDoneMoving;
    _bLoseCover = bLoseCover;
    _bPrecision = bPrecision;
    _bAllowGetLOSMovement = bAllowGetLOSMovement;
    _bStopWhenShotsFired = bStopWhenShotsFired;
    _bAllowSidestepping = bAllowSidestepping;
    if (pbFlipped) {
        _bFlipped = *pbFlipped;
        _bForceFlipped = true;
    }
    if (pCorner) {
        _CoverCorner = *pCorner;
        _bHaveCorner = true;
    }
    if (pRushFacing) {
        _RushFacing = *pRushFacing;
        _bUseRushFacing = true;
    }
    _ReturnPosture = IDLE_KNL;
    if (pReturnPos) {
        _ReturnPos = *pReturnPos;
        _ReturnDir = *pReturnDir;
        _ReturnPosture = *pReturnPosture;
        _bUseReturnData = true;
    }
    _DesiredWeapon = DesiredWeapon;
    _MaxPrecisionTime = fMaxPrecisionTime;
    _bUseDesiredWeapon = DesiredWeapon != WEAPON_NONE;
}

CRC CAISoldierFireAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAISoldierFireAction::GetDebugName() const {
    return "CAISoldierFireAction";
}

CAIAction *CAISoldierFireAction::CreateNewInstance() {
    return new CAISoldierFireAction;
}

bool CAISoldierFireAction::InPosition() {
    return _State != STATE_INIT && _State != STATE_MOVINGINTOPOS;
}

void CAISoldierFireAction::SetHolding(bool b) {
    _Data._bHoldFire = b;
}

void CAISoldierFireAction::SetSuppression(bool b) {
    _Data._bSuppression = b;
}

void CAISoldierFireAction::SetStopWhenClipDone(bool b) {
    _Data._bStopWhenClipDone = b;
}

void CAISoldierFireAction::SetStopWhenShotsFired(bool b) {
    _Data._bStopWhenShotsFired = b;
}

bool CAISoldierFireAction::PlanningToMove() {
    return _Data._bWhileMoving;
}

}  // namespace fswth
