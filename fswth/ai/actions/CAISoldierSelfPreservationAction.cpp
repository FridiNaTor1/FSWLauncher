#include "fswth/ai/actions/CAISoldierSelfPreservationAction.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAIRulesHelper.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierGetLOSAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierTakeCoverAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actions/CAITeamFireAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/ai/threat/CAIThreat.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CProjectileManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CRulesCache.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/network/CNetState.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/runtime/as_original.h"

namespace fswth {

// Grenade cover: idle, way in and way out for each posture height (prone has none).
static const TIdlePosture kCoverIdles[3] = {static_cast<TIdlePosture>(-1), IDLE_KNL, IDLE_STD};
static const char *const kCustomIdles[3] = {"", "sld1_knlCov_idle", "sld1_stdCov_idle"};
static const char *const kCustomIn[3] = {"", "sld1_knl_toKnlCov", "sld1_std_toStdCov"};
static const char *const kCustomOut[3] = {"", "sld1_knlCov_toKnl", "sld1_stdCov_toStd"};

static void LeaveGrenadeCover(CAISoldier *pSoldier) {
    const int iHeight = pSoldier->GetPostureHeight();
    pSoldier->_pSoldier->QueueCustomAnim(CRC(kCustomOut[iHeight]), nullptr, static_cast<TIdlePosture>(-1),
            kCoverIdles[iHeight], false, false, nullptr);
    pSoldier->_pSoldier->SetCustomIdle(CRC(), nullptr);
}

// Not in the original: the grenade was over before he got into the pose, as something else was still playing. There the
// pose stayed queued and nothing ever ended it: he got into it later and followed no order any more.
// False: not possible yet.
static bool LeaveQueuedGrenadeCover(CHuman *pHuman) {
    for (int i = 1; i < 3; i++) {
        if (!pHuman->_CustomIdle || pHuman->_CustomIdle->_NameCRC != CRC(kCustomIdles[i]))
            continue;
        for (const CHuman::CAnim *pAnim = pHuman->_pAnim; pAnim; pAnim = pAnim->_Next)
            if (pAnim->_Mode == CHuman::MODE_CUSTOM && pAnim->_pAnim && pAnim->_pAnim->_NameCRC == CRC(kCustomIn[i])) {
                if (!pHuman->QueueCustomAnim(CRC(kCustomOut[i]), nullptr, IDLE_NONE, kCoverIdles[i], false, false, nullptr))
                    return false;
                break;
            }
        return pHuman->SetCustomIdle(CRC(), nullptr);
    }
    return true;
}

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAISoldierSelfPreservationAction::CreateNewInstance, "CAISoldierSelfPreservationAction");
CRC CAISoldierSelfPreservationAction::_TypeName;

bool CAISoldierSelfPreservationAction::Init(CAISoldierSelfPreservationActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    _Flags = 0;
    CAISoldier *const pSoldier = GetSoldier();
    if (pSoldier->_pVehicle && pSoldier->_pSoldier->_pCurrentWeapon &&
            pSoldier->_pSoldier->_pCurrentWeapon->IsMounted())
        _Data._bOpenThreatsOnly = false;
    _StartDelay = 0.0f;
    _State = STATE_INIT;
    _ExitTime = 0.0f;
    if (pSoldier->_GrenadeDetected && !CNetState::Get().IsSession())
        _bAtomic = true;
    return true;
}

bool CAISoldierSelfPreservationAction::Begin() {
    CAIAction::Begin();
    CAISoldier *const pSoldier = GetSoldier();
    if (_Data._bOpenThreatsOnly)
        pSoldier->_ThreatTracker.ChooseThreatNoCover();
    else
        pSoldier->_ThreatTracker.ChooseThreat();
    return true;
}

bool CAISoldierSelfPreservationAction::Process(float dt) {
    if (!CAIAction::Process(dt))
        return false;
    CAISoldier *const pSoldier = GetSoldier();
    CHuman *const pHuman = pSoldier->_pSoldier;
    CAIThreat *pThreat = _Data._bOpenThreatsOnly ? pSoldier->_ThreatTracker.ChooseThreatNoCover()
                                                 : pSoldier->_ThreatTracker.ChooseThreat();
    if (pThreat)
        if (CAIVehicle *pVehicle = pThreat->_pActor->_pActor->GetVehiclePtr())
            if (!pVehicle->GetVehicle()->_pTurret)
                pThreat = nullptr;
    if (!InGrenadeState() && !pThreat && _Data._bStopWhenNoThreats && !pSoldier->GetRulesHelperRoot().IsUnderFire()) {
        End(AER_COMPLETED);
        return true;
    }
    _StartDelay -= dt;
    if (_StartDelay > 0.0f)
        return true;
    const bool bTheySeeUs = pThreat && pThreat->_pActor->_pActor->_ThreatTracker.FindThreatByActor(pSoldier);
    const bool bInVehicle = pSoldier->_pVehicle && pHuman->_pCurrentWeapon && pHuman->_pCurrentWeapon->IsMounted();
    bool bHaveCover = true;
    if (pThreat && pThreat->_pActor->_pActor)
        bHaveCover = CRulesManager::Get().GetCoverage(pSoldier, pThreat->_pActor->_pActor, nullptr, false, false) ==
                COVERAGE_FULL;
    if (_bGutsy && bTheySeeUs) {
        End(AER_COMPLETED);
        return true;
    }
    if (IsDefensiveSuppression())
        CAIManager::Get().SendVO(VOMACROEVENT_DEFENSIVESUPPRESSION, ZeroVector3(), CAITeamHandle(), _pCore);

    CAITeam *const pTeam = pSoldier->GetTeam();
    if (!InGrenadeState() && pThreat && pTeam && pTeam->IsSelfPreservingDeep() && !pTeam->IsHoldingFireDeep() &&
            !pTeam->IsBusyAtomic(true)) {
        pTeam->KillActions(true, nullptr, true, false, AER_ABORTED);
        CFireSectorCone kCones[5];
        for (auto *n = pTeam->_Soldiers.GetFirst(); n; n = n->next) {
            CAISoldier *const pMember = n->info->GetAISoldier();
            if (!pMember)
                continue;
            CFireSectorCone &kCone = kCones[pMember->_FormationPos];
            kCone = pMember->_FireSectorCone;
            kCone._CenterV = (pThreat->_LastKnownPos - pMember->GetWorldPos()).GetNormalize();
            kCone._bActive = true;
            kCone._fDotArc = CRulesManager::Get().FIRING_SECTORDOT;
        }
        CAIManager::ActionData kActionData;
        kActionData.Target = pTeam->GetLeader()->GetFeetPos();
        kActionData.pEdge = pTeam->GetLeader()->_pCellEdge;
        CAITeamFireActionSetup setup(*pTeam, &kActionData, false, kCones, false, nullptr, nullptr, nullptr, false,
                false, false, false, false, nullptr, BT_ANY, true, false, false, false, true, false, false, nullptr,
                false, true);
        setup._bWhileThreatsOnly = true;
        CAIActionHandle actionH =
                CAIResourceManager::Get().AllocAction(static_cast<CAITeamFireAction *>(nullptr), &setup);
        pTeam->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
    }
    if (!pThreat && !InGrenadeState())
        _State = STATE_INIT;
    if (!_bBeganDefensive &&
            (!_Data._bUseFromPoint ||
                    (!pHuman->IsMoving() &&
                            CAISoldier::CloseToPoint(_Data._FromPoint, pSoldier->GetFeetPos(), 2.0f)))) {
        pSoldier->_DefensiveSuppressionDelay = CRulesManager::Get().FIRING_DEFENSIVESUPPRESSIONTIME;
        _bBeganDefensive = true;
    }
    const bool bCanPlay = !pSoldier->IsCarrying() && !pSoldier->_pVehicle && !pHuman->IsRidingInVehicle() &&
            !pHuman->IsEnteringVehicle() && !pHuman->IsExitingVehicle() && !pHuman->IsCinematicIdle() &&
            !pHuman->IsCustomIdle() && !pHuman->IsModeCustom();
    const TState kAfterCover = _Data._bAttemptGetLOS ? STATE_GETLOS : STATE_BEGINFIRE;

    switch (_State) {
    case STATE_INIT:
        if (pSoldier->_GrenadeDetected && !CNetState::Get().IsSession()) {
            _State = STATE_BEGINGRENADECOVER;
        } else if (pThreat) {
            _State = bInVehicle || bHaveCover ? STATE_BEGINFIRE : STATE_TAKECOVER;
        } else if (pSoldier->GetRulesHelperRoot().IsUnderFire() && pHuman->_pAnim->_Mode == CHuman::MODE_IDLE &&
                pHuman->_IdleReq != IDLE_KNL_SIGHT_OC && !pSoldier->GetFirePtr(false)) {
            pSoldier->SetStopPosture(IDLE_KNL_SIGHT_OC, true, true);
        }
        break;

    case STATE_TAKECOVER: {
        if (_bGutsy || (pTeam && pTeam->_bStandGround)) {
            _State = kAfterCover;
            break;
        }
        CAISoldierTakeCoverActionSetup coverS(pSoldier, CAITakeCoverSearchShape(0.0f), false, nullptr, nullptr,
                COVER_EITHER, true, false, true, nullptr, nullptr, false, false, nullptr, SEARCH_NEUTRAL, false, 0.0f,
                0);
        if (pSoldier->_bWeaponsFree)
            coverS._bProneAllowed = false;
        _CoverH = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierTakeCoverAction *>(nullptr), &coverS);
        pSoldier->QueueAction(_CoverH, AQT_DEFAULT, nullptr, false);
        CAIManager::Get().SendVO(VOMACROEVENT_GETDOWN, ZeroVector3(), CAITeamHandle(), _pCore);
        _State = STATE_TAKINGCOVER;
        break;
    }

    case STATE_TAKINGCOVER: {
        CAIAction *const pCover = _CoverH.GetPtr();
        if (!pCover || pCover->_bFinished)
            _State = kAfterCover;
        break;
    }

    case STATE_GETLOS: {
        const auto *const pCover = static_cast<CAISoldierTakeCoverAction *>(_CoverH.GetPtr());
        if (pCover && pCover->_bFoundCover) {
            _State = STATE_BEGINFIRE;
            break;
        }
        ZeroVector3 target = pThreat->_LastKnownPos;
        CAISoldierGetLOSActionSetup setup(pSoldier, &target, CAIActionHandle(), pSoldier, 0.0f, true, nullptr,
                nullptr, nullptr, false, false, nullptr, nullptr, false, MOVE_RSH_SIGHT, -1.5f, true, true, false,
                false, false, false, false);
        setup._bAllowMovement = false;
        _GetLOSActionH =
                CAIResourceManager::Get().AllocAction(static_cast<CAISoldierGetLOSAction *>(nullptr), &setup);
        pSoldier->QueueAction(_GetLOSActionH, AQT_DEFAULT, nullptr, false);
        _State = STATE_GETTINGLOS;
        break;
    }

    case STATE_GETTINGLOS: {
        CAIAction *const pGetLOS = _GetLOSActionH.GetPtr();
        if (!pGetLOS || pGetLOS->_bFinished)
            _State = STATE_BEGINFIRE;
        break;
    }

    case STATE_REACT:
        if (pSoldier->HaveSafeShotAt(pThreat->_LastKnownPos, nullptr, false, nullptr))
            _State = STATE_BEGINFIRE;
        else if (pHuman->_IdleReq != IDLE_KNL_SIGHT_PIN)
            pSoldier->SetStopPosture(IDLE_KNL_SIGHT_PIN, true, true);
        break;

    case STATE_BEGINFIRE: {
        if (pSoldier->GetFirePtr(false) || pHuman->IsMoving()) {
            _State = STATE_INIT;
            break;
        }
        CAIThreat *const pClose = pSoldier->_ThreatTracker.ChooseLDRThreat();
        if (pTeam && pTeam->GetSoldierCount(true) == 1 && pClose) {
            ZeroVector3 vEnemyPosition = pClose->_pActor->_pActor->GetWorldPos();
            ZeroVector3 vMyPosition = pSoldier->GetFeetPos();
            CAISoldierTakeCoverActionSetup setup(pSoldier, CAITakeCoverSearchShape(20.0f), false, &vMyPosition,
                    nullptr, COVER_EITHER, false, false, false, nullptr, nullptr, false, false, &vEnemyPosition,
                    SEARCH_RETREAT, true, 5.0f, 0);
            CAIActionHandle hAction =
                    CAIResourceManager::Get().AllocAction(static_cast<CAISoldierTakeCoverAction *>(nullptr), &setup);
            if (hAction.GetPtr())
                pSoldier->QueueAction(hAction, AQT_DEFAULT, nullptr, false);
            _State = STATE_RUNNINGAWAY;
            break;
        }
        if (!pSoldier->ShouldEngage())
            break;
        pSoldier->UpdateCaches(true);
        const ZeroVector3 pos = pThreat->_LastKnownPos, myPos = pSoldier->GetFeetPos();
        const bool bHoldFire = bInVehicle ||
                (pSoldier->_pCellEdge &&
                        CRulesManager::Get().GetCoverage(pSoldier, pThreat->_pActor->_pActor, nullptr, false,
                                false) >= COVERAGE_PARTIAL &&
                        !pSoldier->_bWeaponsFree);
        const bool bCanSuppress = pSoldier->GetWeapon() && pSoldier->GetWeapon()->_pParams->bCanSuppress;
        if (bHoldFire) {
            const float fDot = bInVehicle ? -1.5f : CRulesManager::Get().FIRING_SECTORDOT;
            CAISoldierFireActionSetup setup(pSoldier, pos, bInVehicle ? MODE_POINT : MODE_COVER, myPos, false,
                    nullptr, 0.0f, nullptr, true, false, false, false, nullptr, fDot, nullptr, BT_ANY, false, false,
                    false, false, false, false, WEAPON_NONE, true, -1, FIRE_NORMAL, false, true, false, false, false,
                    false, false, 1.0f, true, false, 0.0f, nullptr, true, nullptr, nullptr, nullptr);
            _ShootActionH =
                    CAIResourceManager::Get().AllocAction(static_cast<CAISoldierFireAction *>(nullptr), &setup);
        } else {
            if (!pSoldier->HaveSafeShotAt(pos, nullptr, false, nullptr) &&
                    CRulesManager::Get().GetTotalCoverage(pSoldier, nullptr, nullptr, false) == COVERAGE_NONE) {
                if (_Data._bAttemptGetLOS)
                    _State = STATE_REACT;
                break;
            }
            CAISoldierFireActionSetup setup(pSoldier, pos, MODE_POINT, myPos, false, nullptr, 0.0f, nullptr, true,
                    false, false, bCanSuppress, nullptr, CRulesManager::Get().FIRING_SECTORDOT, nullptr, BT_ANY,
                    false, false, false, false, false, false, WEAPON_NONE, true, -1, FIRE_NORMAL, false, false, false,
                    false, false, false, false, 1.0f, true, false, 0.0f, nullptr, true, nullptr, nullptr, nullptr);
            setup._bLoseCover = false;
            setup._bSuppression = _Data._bOpenThreatsOnly && pSoldier->CanDefensiveSuppress() &&
                    _Data._bAllowDefensiveSuppression;
            _ShootActionH =
                    CAIResourceManager::Get().AllocAction(static_cast<CAISoldierFireAction *>(nullptr), &setup);
        }
        pSoldier->QueueAction(_ShootActionH, AQT_DEFAULT, nullptr, false);
        _State = STATE_FIRING;
        break;
    }

    case STATE_FIRING: {
        const ZeroVector3 pos = pThreat->_LastKnownPos;
        const TCoverage kCoverage =
                CRulesManager::Get().GetCoverage(pSoldier, pThreat->_pActor->_pActor, nullptr, false, false);
        if (!pSoldier->HaveSafeShotAt(pos, nullptr, false, nullptr) && kCoverage == COVERAGE_NONE) {
            if (CAIAction *pShoot = _ShootActionH.GetPtr())
                pShoot->End(AER_ABORTED);
            _State = _Data._bAttemptGetLOS ? STATE_REACT : STATE_BEGINFIRE;
        }
        break;
    }

    case STATE_BEGINGRENADECOVER:
        _bDidCower = false;
        if (bCanPlay && !CCinematicManager::Get().IsInAnyNowPlayingCinematics(_pCore)) {
            const int iHeight = pSoldier->GetPostureHeight();
            pHuman->SetCustomIdle(CRC(kCustomIdles[iHeight]), nullptr);
            pHuman->QueueCustomAnim(CRC(kCustomIn[iHeight]), nullptr, kCoverIdles[iHeight],
                    static_cast<TIdlePosture>(-1), false, false, nullptr);
            _bDidCower = true;
        }
        _State = STATE_GRENADECOVER;
        break;

    case STATE_GRENADECOVER: {
        CProjectile *const pGrenade = CProjectileManager::Get().FindByID(pSoldier->_GrenadeDetected);
        if (pGrenade && !pGrenade->_bHasDetonated)
            return true;
        if (_ExitTime == 0.0f) {
            _ExitTime = CRandomManager::Get()._aiRand.GetRandCentered() + 1.0f;
            pSoldier->_GrenadeDetected = 0;
        }
        _ExitTime -= dt;
        if (_ExitTime > 0.0f)
            return true;
        if (_bDidCower && pHuman->IsCustomIdle())
            LeaveGrenadeCover(pSoldier);
        else if (_bDidCower && !AsOriginal() && !LeaveQueuedGrenadeCover(pHuman))
            return true;
        _State = STATE_ENDGRENADECOVER;
        [[fallthrough]];
    }

    case STATE_ENDGRENADECOVER:
        if (pHuman->_pAnim->_Mode == CHuman::MODE_IDLE) {
            if (_Data._bStopWhenNoThreats)
                End(AER_COMPLETED);
            else
                _State = STATE_INIT;
        }
        [[fallthrough]];

    case STATE_RUNNINGAWAY:
        if (!pSoldier->_bMoving)
            End(AER_COMPLETED);
        break;
    }
    return true;
}

bool CAISoldierSelfPreservationAction::IsDefensiveSuppression() {
    return _Data._bOpenThreatsOnly && _State == STATE_FIRING && _Data._bAllowDefensiveSuppression;
}

bool CAISoldierSelfPreservationAction::End(TActionEndReason reason) {
    CAISoldier *const pSoldier = GetSoldier();
    CAIAction::End(reason);
    if (_State == STATE_GRENADECOVER) {
        LeaveGrenadeCover(pSoldier);
        _State = STATE_ENDGRENADECOVER;
    }
    const TIdlePosture idle = pSoldier->_pSoldier->_IdleReq;
    if ((idle == IDLE_KNL_SIGHT_PIN || idle == IDLE_STD_SIGHT_PIN || idle == IDLE_STD_SIGHT_PIN_L ||
                idle == IDLE_STD_SIGHT_PIN_R) &&
            !pSoldier->_ThreatTracker.ChooseThreat())
        pSoldier->SetStopPosture(IDLE_KNL, true, true);
    return true;
}

CAISoldierSelfPreservationAction *CAISoldierSelfPreservationAction::GetSelfPreservationPtr() {
    // On his way into cover he still counts as doing what he was told.
    return _Data._bOpenThreatsOnly || _State > STATE_TAKINGCOVER ? this : nullptr;
}

bool CAISoldierSelfPreservationAction::InGrenadeState() {
    return (GetSoldier()->_GrenadeDetected && _State == STATE_INIT) || _State == STATE_BEGINGRENADECOVER ||
            _State == STATE_GRENADECOVER || _State == STATE_ENDGRENADECOVER;
}

void CAISoldierSelfPreservationActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _Flags, _FromPoint);
}

void CAISoldierSelfPreservationAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _CoverH, _GetLOSActionH, _ShootActionH, _StartDelay, _State, _ExitTime, _Flags);
}

CAISoldierSelfPreservationActionSetup::CAISoldierSelfPreservationActionSetup() {}

bool CAISoldierSelfPreservationAction::IsPartOfTeamFire() {
    return _Data._bPartOfTeamFire;  // inlined
}

CAISoldierSelfPreservationActionSetup::CAISoldierSelfPreservationActionSetup(CAISoldier *pSoldier,
        bool bOpenThreatsOnly, bool bStopWhenNoThreats, bool bAttemptGetLOS, ZeroVector3 *pFromPoint,
        bool bAllowDefensiveSuppression)
    : CAIActionSetup(pSoldier) {
    _bOpenThreatsOnly = bOpenThreatsOnly;
    _bStopWhenNoThreats = bStopWhenNoThreats;
    _bAttemptGetLOS = bAttemptGetLOS;
    _bAllowDefensiveSuppression = bAllowDefensiveSuppression;
    _bUseFromPoint = pFromPoint != nullptr;
    if (pFromPoint)
        _FromPoint = *pFromPoint;
}

CRC CAISoldierSelfPreservationAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAISoldierSelfPreservationAction::GetDebugName() const {
    return "CAISoldierSelfPreservationAction";
}

CAIAction *CAISoldierSelfPreservationAction::CreateNewInstance() {
    return new CAISoldierSelfPreservationAction;
}

TAIActionQueueType CAISoldierSelfPreservationAction::GetDefaultQueue() {
    return AQT_ANYMISC;
}

}  // namespace fswth
