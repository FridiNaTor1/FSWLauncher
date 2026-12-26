#include "fswth/ai/actions/CAIVehiclePointFireAction.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAITeamFireAction.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/ai/threat/CAIThreat.h"
#include "fswth/ai/threat/CAIThreatTracker.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/libraries/zero/ZeroTypes.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAIVehiclePointFireAction::CreateNewInstance, "CAIVehiclePointFireAction");
CRC CAIVehiclePointFireAction::_TypeName;

bool CAIVehiclePointFireAction::Init(CAIVehiclePointFireActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    _State = STATE_IDLE;
    _Flags = 0;
    _pLastThreat = nullptr;
    _BurstTimeLeft = _Data._fBurstTime;
    _DelayTimeLeft = 0.0f;
    return true;
}

// The rounds of a volley go out side by side, from the left end of the arc to the right.
void CAIVehiclePointFireAction::SpreadSmoke(ZeroVector3 &vTarget) {
    const float fHalfArc = CWeapon::SMOKE_ARC * DEG2RAD * 0.5f;
    CWeapon *const pWeapon = GetVehicle()->GetVehicle()->_pWeapons[WEAPON_SMOKE];
    const ZeroVector3 vMuzzle = pWeapon->GetMuzzlePos();
    const ZeroVector3 v = vTarget - vMuzzle;
    const float fAngle = fHalfArc -
            static_cast<float>(pWeapon->_CurShot * 2) * fHalfArc / static_cast<float>(pWeapon->_pParams->ShotsPerVolley - 1);
    const float s = Zero_sin(fAngle), c = Zero_cos(fAngle);
    vTarget = ZeroVector3(vMuzzle.x + (s * v.z + c * v.x), vMuzzle.y + v.y, vMuzzle.z + (c * v.z - s * v.x));
}

bool CAIVehiclePointFireAction::Begin() {
    CAIAction::Begin();
    CVehicle *const pVehicle = GetVehicle()->GetVehicle();
    // A machine gun doesn't shoot at the ground
    if (pVehicle->GetTurretPos().y > _Data._Target.y && _Data._WEAPON_TYPE == WEAPON_MACHINEGUN)
        _Data._Target.y = pVehicle->GetTurretPos().y;
    if (_Data._bInitialAim) {
        ZeroVector3 vDir = (_Data._Target - pVehicle->GetTurretPos()).GetNormalize();
        pVehicle->Aim(vDir);
    }
    return true;
}

bool CAIVehiclePointFireAction::Process(float dt) {
    if (!CAIAction::Process(dt))
        return false;
    CAIVehicle &kActor = *GetVehicle();
    CVehicle &kVehicle = *kActor.GetVehicle();
    CAIThreatTracker &kTracker = kActor.GetThreatTracker();
    CAIThreat *pThreat;
    if (_Data._bFocus) {
        ZeroVector3 vDir = Normalize(_Data._Target - kActor.GetWorldPos());
        ZeroVector3 vEye = kActor.GetEyePos(false, false);
        pThreat = kTracker.ChooseThreatInArc(_Data._fFocusDot, &vDir, &vEye, false, false);
    } else {
        pThreat = kTracker.ChooseThreat();
    }
    CAIActor *const pThreatActor = pThreat ? pThreat->_pActor->_pActor : nullptr;
    if (_pLastThreat && pThreatActor != _pLastThreat)
        _pLastThreat = pThreatActor;
    ZeroVector3 vTarget = pThreat && _Data._bUseThreatTracker ? pThreat->_LastKnownPos : _Data._Target;
    if (pThreat && pThreat->_Radius == 0.0f && !pThreat->_bTargetLost)
        kTracker.SetFavouredArc(Normalize(vTarget - kActor.GetEyePos(false, false)),
                _Data._bFocus ? _Data._fFocusDot : CRulesManager::Get().FIRING_SECTORDOT);
    else
        kTracker._bUseFavouredArc = 0;
    if (!kVehicle.IsNearDoneAiming())
        _State = STATE_AIMING;

    // Without a threat the machine gun only waits, the others fire at the place.
    const bool bShoot = pThreat || _Data._WEAPON_TYPE != WEAPON_MACHINEGUN;
    const auto Aim = [&] {
        ZeroVector3 vDir = (vTarget - kVehicle.GetTurretPos()).GetNormalize();
        kVehicle.Aim(vDir);
        return kVehicle.IsNearDoneAiming();
    };
    switch (_State) {
    case STATE_IDLE:
        if (bShoot)
            _State = STATE_BEGINFIRE;
        return true;
    case STATE_AIMING:
        if (Aim())
            _State = STATE_IDLE;
        return true;
    case STATE_BEGINFIRE:
        _State = STATE_FIRING;
        return true;
    case STATE_FIRING:
        break;
    default:
        return true;
    }
    if (!bShoot) {
        _State = STATE_IDLE;
        return true;
    }
    if (!Aim()) {
        _State = STATE_AIMING;
        return true;
    }
    ZeroRandom &kRand = CRandomManager::Get()._aiRand;
    if (_DelayTimeLeft > 0.0f) {
        _DelayTimeLeft -= dt;
        if (_DelayTimeLeft > 0.0f)
            return true;
        _BurstTimeLeft = kRand.GetRandCentered() * _Data._fBurstTimeDeltaRange + _Data._fBurstTime;
    }
    if (_Data._WEAPON_TYPE == WEAPON_MACHINEGUN && _BurstTimeLeft > 0.0f) {
        _BurstTimeLeft -= dt;
        if (_BurstTimeLeft <= 0.0f) {
            _DelayTimeLeft = kRand.GetRandCentered() * _Data._fDelayTimeDeltaRange + _Data._fDelayTime;
            return true;
        }
    }
    if (!kActor.HaveLOS(vTarget, nullptr, false, false, true)) {
        const ZeroVector3 vDir = Normalize(vTarget - kActor.GetEyePos(false, false));
        vTarget = CAITeamFireAction::GenerateTargetPointFromRay(kActor.GetEyePos(false, false), vDir, nullptr, true, false, 100.0f);
    }
    if (pThreatActor)
        pThreatActor->TweakShootPos(vTarget, &kActor);
    if (_Data._WEAPON_TYPE == WEAPON_SMOKE)
        SpreadSmoke(vTarget);
    kVehicle.Fire(_Data._WEAPON_TYPE, vTarget, pThreatActor);
    if (_Data._WEAPON_TYPE == WEAPON_CANNON) {
        _DelayTimeLeft = kRand.GetRandCentered() * _Data._fDelayTimeDeltaRange + _Data._fDelayTime;
    } else if (_Data._WEAPON_TYPE == WEAPON_SMOKE) {
        _DelayTimeLeft = CWeapon::SMOKE_DELAY;
    } else {
        // Everybody known in the arc keeps his head down
        const ZeroVector3 vScan = kVehicle.GetScanVector();
        const float fArc = kTracker._bUseFavouredArc ? kTracker._FavouredConeArc : kActor._CurFOVDot;
        ZeroList<CCore *> kVictims;
        for (auto *pNode = kTracker._Threats.first; pNode; pNode = pNode->next) {
            CAIThreat &kThreat = pNode->info;
            if (kThreat._bLostAndGone || !kThreat.IsKnown())
                continue;
            const ZeroVector3 vTo = Normalize(kThreat._LastKnownPos - kActor.GetEyePos(false, false));
            CAIActor *const pVictim = kThreat._pActor->_pActor;
            if (pVictim && fArc <= (vScan.z * vTo.z + vScan.y * vTo.y) + vScan.x * vTo.x)
                kVictims.Append(pVictim->_pCore);
        }
        CRulesManager::Get().ApplyFirepower(&kActor, _Data._bUseThreatTracker ? pThreatActor : nullptr, dt, true,
                kTracker._bUseFavouredArc, vScan, fArc, kVictims);
    }
    if (_Data._nShots > 0 && --_Data._nShots == 0)
        End(AER_COMPLETED);
    return true;
}

bool CAIVehiclePointFireAction::End(TActionEndReason reason) {
    CAIAction::End(reason);
    return true;
}

void CAIVehiclePointFireActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _Target);
    if (pass == LSP_SAVE)
        pStream->WriteBits(static_cast<uint32_t>(_WEAPON_TYPE), 8);
    else if (pass == LSP_LOAD)
        _WEAPON_TYPE = static_cast<EVehicleWeapons>(pStream->ReadBits(8));
    LoadSave_Values(pStream, pass, _nShots, _fBurstTime, _fDelayTime, _fBurstTimeDeltaRange, _fDelayTimeDeltaRange,
            _fFocusDot, _bFocus, _bUseThreatTracker, _bInitialAim);
}

void CAIVehiclePointFireAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    LoadSave_Pointers(pStream, pass, _pLastThreat);
    LoadSave_Values(pStream, pass, _State, _BurstTimeLeft, _DelayTimeLeft, _Flags);
}

CAIVehiclePointFireActionSetup::CAIVehiclePointFireActionSetup() {}

CAIVehiclePointFireAction *CAIVehiclePointFireAction::GetVehicleFirePtr() {
    return this;
}

EVehicleWeapons CAIVehiclePointFireAction::GetWeapon() {
    return _Data._WEAPON_TYPE;  // inlined
}

CAIVehiclePointFireActionSetup::CAIVehiclePointFireActionSetup(CAIVehicle *pVehicle, const ZeroVector3 &Target,
        EVehicleWeapons WEAPON_TYPE, int nShots, float burstTime, float delayTime, float burstTimeDeltaRange,
        float delayTimeDeltaRange, float *pFocusDot, bool bUseThreatTracker, bool bInitialAim)
    : CAIActionSetup(pVehicle), _Target(Target), _WEAPON_TYPE(WEAPON_TYPE), _nShots(nShots), _fBurstTime(burstTime),
      _fDelayTime(delayTime), _fBurstTimeDeltaRange(burstTimeDeltaRange), _fDelayTimeDeltaRange(delayTimeDeltaRange),
      _fFocusDot(pFocusDot ? *pFocusDot : 0.0f), _bFocus(pFocusDot != nullptr), _bUseThreatTracker(bUseThreatTracker),
      _bInitialAim(bInitialAim) {}

CRC CAIVehiclePointFireAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAIVehiclePointFireAction::GetDebugName() const {
    return "CAIVehiclePointFireAction";
}

CAIAction *CAIVehiclePointFireAction::CreateNewInstance() {
    return new CAIVehiclePointFireAction;
}

}  // namespace fswth
