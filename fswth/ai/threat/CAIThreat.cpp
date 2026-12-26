#include "fswth/ai/threat/CAIThreat.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/ai/vo/CAIVOManager.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMessages.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/managers/CRulesCache.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/managers/PhysicsManager.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/objects/havok/CPhysicalVehicle.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

namespace {

CAISoldier *Soldier(CAIActor *pActor) {
    return pActor ? pActor->GetSoldierPtr() : nullptr;
}

CAIVehicle *Vehicle(CAIActor *pActor) {
    return pActor ? pActor->GetVehiclePtr() : nullptr;
}

ZeroVector3 Direction(const ZeroVector3 &from, const ZeroVector3 &to) {
    return Normalize(to - from);
}

float DotZYX(const ZeroVector3 &a, const ZeroVector3 &b) {
    return a.z * b.z + a.y * b.y + a.x * b.x;
}

}  // namespace

[[maybe_unused]] static const float VISCACHETIME = 2.0f;

CAIThreat::CAIThreat(CCore *pActor, CCore *pOwner, ZeroVector3 *pPos) {
    _pOwner = pOwner;
    _pActor = pActor;
    if (pActor && pActor->_pActor) {
        ZeroVector3 ourPos = pOwner->_pActor->GetWorldPos();
        _Pos = _pActor->_pActor->GetTargetPos(&ourPos);
        _LastKnownPos = _Pos;
        _LastVisiblePos = _Pos;
    }
    _Radius = 0.0f;
    _Rating = 0.0f;
    _TimeLeft = 0.0f;
    _t = 0.0f;
    _s = 0.0f;
    _Flags = 0;
    _PosCache = ZeroVector3(3.4028235e+38f, 3.4028235e+38f, 3.4028235e+38f);
    _OwnerEyeCache = _PosCache;
    _bVisibleFromPosCache = false;
    _CacheTimeLeft = VISCACHETIME;
    _RefCount = 0;
}

bool CAIThreat::Update(float dt) {
    _TimeLeft -= dt;
    if (_TimeLeft <= 0.0f)
        _TimeLeft = 0.0f;
    _CacheTimeLeft -= dt;
    if (_CacheTimeLeft <= 0.0f)
        _CacheTimeLeft = 0.0f;
    if (!_pActor || !_pActor->_pActor)
        return false;
    ZeroVector3 ourPos = _pOwner->_pActor->GetWorldPos();
    _Pos = _pActor->_pActor->GetTargetPos(&ourPos);
    _bCuriosity = _pActor->_pActor->IsCuriousTo(*_pOwner->_pActor);
    if ((ourPos - _LastKnownPos).GetLength() < 5.0f || _bCuriosity)
        _LastKnownPos = _Pos;
    Evaluate(false, _pOwner->_pActor->_ThreatTracker._bEqualUnknowns);
    return _Rating != 0.0f;
}

bool CAIThreat::VisibleFromPos(const ZeroVector3 &pos, bool bActualPos) {
    if (!_pOwner || !_pOwner->_pActor)
        return false;
    return !CPhysicsManager::IsBlocked(bActualPos ? _Pos : _LastKnownPos, pos, true);
}

bool CAIThreat::CanSeeUs() {
    if (!_pOwner || !_pOwner->_pActor || !_pActor || !_pActor->_pActor)
        return false;
    ZeroVector3 sourcePos = _pActor->_pActor->GetEyePos(false, false);
    const ZeroVector3 destPos = _pOwner->_pActor->GetTargetPos(&sourcePos);
    if ((sourcePos - destPos).GetLength() > _pActor->_pActor->GetFOVDistance())
        return false;
    return !CPhysicsManager::IsBlocked(sourcePos, destPos, true);
}

bool CAIThreat::IsPossible(CCore &Owner, CCore &Actor) {
    CAIActor &owner = *Owner._pActor, &actor = *Actor._pActor;
    const bool bHostile = actor.IsHostileTo(owner), bCurious = actor.IsCuriousTo(owner);
    if ((!bHostile && !bCurious) || (bCurious && Owner._eType == CCore::CT_CIVILIAN))
        return false;
    CAISoldier *pTarget = Soldier(&actor);
    CAIThreatTracker &tracker = owner._ThreatTracker;
    return actor._bActive && !actor.IsDead() && !actor.IsKOd() && !actor.IsSurrendered() && !owner.IsSurrendered() &&
           !(pTarget && pTarget->_pVehicle && !pTarget->IsVehicleGunner()) &&
           !(tracker._bUseThreatLock && tracker.GetThreatLock() != &actor);
}

void CAIThreat::Evaluate(bool bFirstTime, bool bEqualUnknowns) {
    if (!_pOwner || !_pOwner->_pActor || !_pActor || !_pActor->_pActor) {
        _Rating = 0.0f;
        return;
    }
    CAIActor *pOwner = _pOwner->_pActor, *pActor = _pActor->_pActor;
    CAIThreatTracker &tracker = pOwner->_ThreatTracker;
    CAISoldier *pTarget = Soldier(pActor);
    if (!IsPossible(*_pOwner, *_pActor) || !pActor->Threat(*this)) {
        _Rating = 0.0f;
        return;
    }
    _bMoving = pTarget && pTarget->_pSoldier->IsMoving();
    if (_bTargetLost && _TimeLeft == 0.0f) {
        _Rating = 0.0f;
        return;
    }
    const bool bLastShooter = tracker.GetLastShooter() == pActor;
    const ZeroVector3 ownerEyePos = pOwner->GetEyePos(true, false);
    const bool bLook = !ownerEyePos.NearlyEquals(_OwnerEyeCache, 0.001f) || !_PosCache.NearlyEquals(_Pos, 0.001f) || _CacheTimeLeft <= 0.0f;
    if (bLook) {
        _OwnerEyeCache = ownerEyePos;
        _PosCache = _Pos;
        _CacheTimeLeft = VISCACHETIME;
    }
    CAISoldier *pOwnerSoldier = Soldier(pOwner);
    const bool bInVehicle = pOwnerSoldier && pOwnerSoldier->_pVehicle;
    const float distance = Distance(_Pos, ownerEyePos);
    const bool bForward = bLastShooter || pOwner->PointIsForward(_Pos, pOwner->_CurFOVDot, !bInVehicle, false, nullptr);
    const bool bInRange = distance <= pOwner->GetFOVDistance();
    CRulesManager &rules = CRulesManager::Get();
    const bool bClose = !bInVehicle && rules.RANGE_LDR > distance && rules.WithinShortRange(ownerEyePos, _Pos);
    // From up close he sees him in any case, and whom he wouldn't notice he needn't look for. The original looks first and asks
    // afterwards, which costs a ray for each man within sight whenever somebody works out his threats anew
    if (bClose) {
        _bVisibleFromPosCache = true;
    } else if (bLook) {
        if (bFirstTime && !bLastShooter && !(bInRange && bForward)) {
            _Rating = 0.0f;
            return;
        }
        _bVisibleFromPosCache = VisibleFromPos(ownerEyePos, true);
    }
    if (bClose || (bInRange && bForward && _bVisibleFromPosCache)) {
        _bTargetLost = 0;
        _bLostAndGone = 0;
        _LastKnownPos = _Pos;
        _TimeLeft = 0.0f;
    } else if (bFirstTime && !bLastShooter) {
        _Rating = 0.0f;
        return;
    } else if (!_bTargetLost) {
        if (tracker._bXRayThreats) {
            _LastKnownPos = _Pos;
        } else {
            _bTargetLost = 1;
            _LastKnownPos = _LastVisiblePos;
            _TimeLeft = CAITuning::Get().THREAT_TIMETOTRACKLOSTTARGET;
            if (pOwner->_Label.crc == CalcLowerCRC("VH_Technical_01", 0))
                _TimeLeft = 2.0f;
        }
    } else {
        // Does the place where it was last known show that it is gone?
        bool bGone;
        if (!_bPeeked)
            bGone = !(bLook && _LastKnownPos.NearlyEquals(_Pos, 0.0001f) ? _bVisibleFromPosCache
                                                                               : VisibleFromPos(ownerEyePos, false));
        else
            bGone = pTarget && rules.GetCoverage(pTarget, pOwner, nullptr, false, false) == COVERAGE_NONE;
        if (bGone) {
            _bLostAndGone = 1;
            _Rating = 1e+20f;
            return;
        }
        if (_bPeeked)
            _bLostAndGone = 0;
    }
    if (!_bTargetLost)
        _LastVisiblePos = _Pos;
    const ZeroVector3 vForwardVec = tracker._bRateByAngle ? tracker._RateByAngleRef : tracker._FavouredConeDir;
    const ZeroVector3 vToThreat = Direction(pOwner->GetEyePos(true, false), _LastKnownPos);
    const float dot = DotZYX(vToThreat, vForwardVec);
    bool bAtCorner = false;
    if (tracker._bRateByAngle) {
        _Rating = dot;
        CAISoldierFireAction *pFire = pOwnerSoldier->GetFirePtr(false);
        bAtCorner = pFire && pFire->_Data._Mode == MODE_CORNER && pFire->_Data._bStanding;
    } else {
        _Rating = std::floor(Distance(_Pos, ownerEyePos));
    }
    CAIVehicle *pOwnerVehicle = Vehicle(pOwner), *pTargetVehicle = Vehicle(pActor);
    if (pOwnerVehicle && !pTargetVehicle && _Rating < 6.0f) {
        _Rating = 0.0f;
        return;
    }
    if (pActor->IsCuriousTo(*pOwner)) {
        _Rating = (_Pos - pOwner->GetEyePos(false, false)).GetLengthSq();
        _bCuriosity = 1;
        _Rating *= 100000.0f;
        return;
    }
    if (tracker._bUseFavouredArc) {
        if (dot >= tracker._FavouredConeArc) {
            if (!bAtCorner)
                _Rating *= 0.0001f;
            _bInFavouredArc = 1;
        } else {
            _bInFavouredArc = 0;
            if (DotZYX(tracker._DefFavouredConeDir, vToThreat) >= tracker._DefFavouredConeArc && !bAtCorner)
                _Rating *= 0.0001f;
            if (pOwnerSoldier && pOwnerSoldier->IsVehicleGunner() && !pOwnerSoldier->_pVehicle->_pTurret) {
                _Rating = 0.0f;
                return;
            }
        }
    }
    if (!bEqualUnknowns && !_bVisibleFromPosCache)
        _Rating *= 100.0f;
    if (pOwnerSoldier && pTarget) {
        if (rules.GetCoverage(pOwnerSoldier, pTarget, nullptr, false, false) == COVERAGE_NONE)
            _Rating *= 0.1f;
        if (!bAtCorner) {
            switch (rules.GetCoverage(pTarget, pOwner, nullptr, false, false)) {
            case COVERAGE_NONE:
                _Rating *= 0.0001f;
                break;
            case COVERAGE_PRONE:
                _Rating *= 2.0f;
                break;
            case COVERAGE_PARTIAL:
                _Rating *= 0.001f;
                break;
            case COVERAGE_FULL:
                _Rating *= 8.0f;
                break;
            default:
                break;
            }
            if (pTarget->_bJuicyTarget)
                _Rating *= 0.01f;
        }
        if (bClose)
            _Rating *= 0.0001f;
        if (!bAtCorner) {
            if (pTarget->IsOhCrap())
                _Rating *= 10.0f;
            if (pActor->_RulesHelper._bDeathNeeded)
                _Rating *= 0.01f;
        }
    }
    if (pOwnerVehicle && !pTargetVehicle && pActor->GetWeapon() && pActor->GetWeapon()->IsProjectileWeapon())
        _Rating *= 1e-05f;
    if (!pTargetVehicle)
        return;
    if (!pOwnerVehicle && pOwner->GetWeapon() && pOwner->GetWeapon()->IsProjectileWeapon())
        _Rating *= 1e-05f;
    else
        _Rating = 3.4028235e+38f;
}

void CAIThreat::Spot() {
    CAIActor *pActor = _pActor->_pActor;
    CAISoldier *pTarget = Soldier(pActor);
    CAIVehicle *pTargetVehicle = Vehicle(pActor);
    if (Soldier(_pOwner->_pActor)) {
        MVOMacroEvent vo;
        vo._Type = VOMACROEVENT_NONE;
        if (pTarget && pTarget->GetWeapon() && pTarget->GetWeapon()->IsMounted())
            vo._Type = VOMACROEVENT_ALERTSPOTHEAVYWEAPON;
        else if (pTargetVehicle && pTargetVehicle->GetWeapon())
            vo._Type = pTargetVehicle->GetVehicle()->_pPhysicalVehicle->_pData->_crcType.crc == CalcLowerCRC("tank_bradley", 0)
                               ? VOMACROEVENT_ALERTBRADLEYSPOTTED
                               : VOMACROEVENT_ALERTTANKSPOTTED;
        else if (const unsigned short side = _pActor->GetSide(); !_bCuriosity && !pTargetVehicle)
            vo._Type = side < 32 && !CRulesManager::Get()._RuleTypes[side] ? VOMACROEVENT_USSIGHTED : VOMACROEVENT_ENEMYSIGHTED;
        if (vo._Type != VOMACROEVENT_NONE) {
            vo._Point = _LastKnownPos;
            vo._pSoldier = _pOwner;
            vo._TeamHandle = _pOwner->GetAISoldier()->GetTeamHandle();
            SendMsg(vo, CAIVOManager::Get().GetID(), CAIManager::Get().GetID());
        }
    }
    if (pTarget)
        pTarget->_pSoldier->_bDetected = true;
    else if (pTargetVehicle)
        pTargetVehicle->GetVehicle()->_bDetected = 1;
}

ZeroVector3 CAIThreat::GetVector() {
    if (_pOwner && _pOwner->_pActor)
        return Normalize(_Pos - _pOwner->_pActor->GetEyePos(false, false));
    return _Pos;
}

bool CAIThreat::operator==(const CAIThreat &rvalue) const {
    if (_pActor)
        return rvalue._pActor && _pActor == rvalue._pActor;
    return rvalue._pActor && _Pos.NearlyEquals(rvalue._Pos, 0.001f);
}

bool CAIThreat::IsVehicle() {
    return _pActor && Vehicle(_pActor->_pActor);
}

void CAIThreat::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    switch (pass) {
    case LSP_LINK_SAVE:
        CLoadSave::SavePtr(pStream, _pOwner);
        CLoadSave::SavePtr(pStream, _pActor);
        break;
    case LSP_LINK_LOAD:
        _pOwner = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
        _pActor = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
        break;
    case LSP_SAVE:
        pStream->WriteVector3(_Pos);
        pStream->WriteVector3(_LastVisiblePos);
        pStream->WriteVector3(_LastKnownPos);
        pStream->WriteVector3(_OwnerEyeCache);
        pStream->WriteVector3(_PosCache);
        pStream->WriteBit(_bVisibleFromPosCache);
        pStream->WriteF32(_Radius);
        pStream->WriteF32(_TimeLeft);
        pStream->WriteF32(_Rating);
        pStream->WriteF32(_t);
        pStream->WriteF32(_s);
        pStream->WriteI8(static_cast<unsigned char>(_RefCount));
        pStream->WriteI32(_Flags);
        break;
    case LSP_LOAD:
        _Pos = pStream->ReadVector3();
        _LastVisiblePos = pStream->ReadVector3();
        _LastKnownPos = pStream->ReadVector3();
        _OwnerEyeCache = pStream->ReadVector3();
        _PosCache = pStream->ReadVector3();
        _bVisibleFromPosCache = pStream->ReadBit();
        _Radius = pStream->ReadF32();
        _TimeLeft = pStream->ReadF32();
        _Rating = pStream->ReadF32();
        _t = pStream->ReadF32();
        _s = pStream->ReadF32();
        _RefCount = pStream->ReadI8();
        _Flags = pStream->ReadI32();
        break;
    default:
        break;
    }
}

uint32_t CAIThreat::HashState() {
    const auto sum = [](const ZeroVector3 &v) { return FloatBits(v.z + v.y + v.x); };
    // An owner or actor that is missing counts as the word before it, as in the original's register.
    uint32_t hh = FloatBits(_TimeLeft);
    uint32_t hash = _bVisibleFromPosCache ^ sum(_Pos) ^ sum(_LastVisiblePos) ^ sum(_LastKnownPos) ^ sum(_OwnerEyeCache) ^
                    sum(_PosCache) ^ FloatBits(_Radius) ^ hh;
    if (_pOwner && _pOwner->_pActor)
        hh = _pOwner->_pActor->_Label.crc;
    hash ^= hh;
    if (_pActor && _pActor->_pActor)
        hh = _pActor->_pActor->_Label.crc;
    return _Flags ^ hash ^ hh;
}

ZeroVector3 CAIThreat::GetPos() {
    return _Pos;  // inlined
}

ZeroVector3 CAIThreat::GetLastKnownPos() {
    return _LastKnownPos;  // inlined
}

float CAIThreat::GetRadius() {
    return _Radius;  // inlined
}

float CAIThreat::GetRating() {
    return _Rating;  // inlined
}

CAIActor *CAIThreat::GetActor() {
    return _pActor ? _pActor->_pActor : nullptr;  // inlined
}

CCore *CAIThreat::GetCore() {
    return _pActor;  // inlined
}

bool CAIThreat::IsGone() {
    return _bLostAndGone != 0;  // inlined
}

bool CAIThreat::CalledOut() {
    return _bCalledOut != 0;  // inlined
}

void CAIThreat::CallOut() {
    _bCalledOut = 1;  // inlined
}

bool CAIThreat::IsCuriosity() {
    return _bCuriosity != 0;  // inlined
}

void CAIThreat::SetPeeked(bool value) {
    _bPeeked = value;  // inlined
}

bool CAIThreat::IsPeeked() {
    return _bPeeked != 0;  // inlined
}

void CAIThreat::SetShared(bool value) {
    _bShared = value;  // inlined
}

bool CAIThreat::IsShared() {
    return _bShared != 0;  // inlined
}

bool CAIThreat::IsFiredOn() {
    return _bFiredOn != 0;  // inlined
}

void CAIThreat::SetFiredOn(bool value) {
    _bFiredOn = value;  // inlined
}

void CAIThreat::SetT(float value) {
    _t = value;  // inlined
}

void CAIThreat::SetTSorting(bool value) {
    _bTSort = value;  // inlined
}

void CAIThreat::SetS(float value) {
    _s = value;  // inlined
}

float CAIThreat::GetS() {
    return _s;  // inlined
}

void CAIThreat::ForceExpiration() {
    _bTargetLost = 1;  // inlined
    _bLostAndGone = 1;
    _TimeLeft = 0.0f;
}

unsigned int CAIThreat::GetFlags() {
    return _Flags;  // inlined
}

bool CAIThreat::IsMoving() {
    return _bMoving != 0;  // inlined
}

bool CAIThreat::InFavouredArc() {
    return _bInFavouredArc != 0;  // inlined
}

bool CAIThreat::operator>(const CAIThreat &other) const {
    return _bTSort ? _t > other._t : _Rating > other._Rating;  // inlined
}

float floorf(float _X) {
    return std::floor(_X);
}

bool CAIThreat::IsKnown() {
    return _Radius == 0.0f && !_bTargetLost;
}

}  // namespace fswth
