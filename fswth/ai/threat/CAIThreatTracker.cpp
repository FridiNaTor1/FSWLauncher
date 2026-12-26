#include "fswth/ai/threat/CAIThreatTracker.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/threat/CAIThreatPool.h"
#include "fswth/ai/vo/CAIVOManager.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMessages.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/LoadSaveList.h"
#include "fswth/managers/CRulesCache.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

namespace {

// Somebody to shoot at: no bystander, not lost, not down
bool IsTarget(const CAIThreat &threat) {
    return !threat._bCuriosity && !threat._bLostAndGone && threat._pActor->_pActor && !threat._pActor->_pActor->IsKOd();
}

}  // namespace

void CAIThreatTracker::Setup(CAIActor *pOwner, CAIThreatPool *pPool) {
    _pPool = pPool;
    _RateByAngleRef = ZeroVector3(0.0f, 0.0f, 0.0f);
    _FavouredConeDir = ZeroVector3(0.0f, 0.0f, 0.0f);
    _pLastShooter = nullptr;
    _LastShooterTime = 0.0f;
    _pOwner = pOwner;
    _pThreatLock = nullptr;
    _ResourceID = 0;
    _Flags = 0;
    _bTargetsHumans = 1;
    _bTargetsVehicles = 1;
    if (!pOwner->GetTeamPtr() && !pOwner->GetSquadPtr())
        _ResourceID = CAIResourceManager::Get().RegisterForResource(CAIResourceManager::THREATTRACKING);
    CRulesManager &rules = CRulesManager::Get();
    _ThreatMask = rules.GetThreatMask(pOwner->_Side);
    _CuriousMask = rules.GetCuriousMask(pOwner->_Side);
    _DefFavouredArcTarget = ZeroVector3(0.0f, 0.0f, 0.0f);
    _DefFavouredConeDir = ZeroVector3(0.0f, 0.0f, 0.0f);
    _DefFavouredConeArc = 0.0f;
}

bool CAIThreatTracker::HaveThreat(CAIThreat &threat) {
    for (auto it = _Threats.GetHead(); it; it++)
        if (*it == threat)
            return true;
    return false;
}

void CAIThreatTracker::SetThreatLock(bool bLock, CCore *pCore) {
    _bUseThreatLock = bLock;
    _pThreatLock = pCore;
}

void CAIThreatTracker::GlanceFromPos(ZeroVector3 &pos, ZeroVector3 &dir) {
    _pOwner->SetVirtual(true, &pos, &dir);
    Update(0.0f, true, true);
    _pOwner->SetVirtual(false, nullptr, nullptr);
}

CAIActor *CAIThreatTracker::GetLastShooter() {
    return _pLastShooter && _LastShooterTime > 0.0f ? _pLastShooter->_pActor : nullptr;
}

void CAIThreatTracker::Update(float dt, bool bForce, bool bPeeking) {
    if (!g_AIAllowThreatTracking || _pOwner->GetTeamPtr() || _pOwner->GetSquadPtr() ||
            (_pOwner->GetVehiclePtr() && !_pOwner->GetWeapon()))
        return;
    _LastShooterTime -= dt;
    if (bForce || CAIResourceManager::Get().RequestResource(_ResourceID, CAIResourceManager::THREATTRACKING)) {
        ZeroList<CCore *> Actors;
        CAIManager::Get().GetHumanTargetList(Actors);
        CAIManager::Get().GetVehicleTargetList(Actors);
        for (auto it = Actors.GetHead(); it; it++) {
            if (!(*it)->_pActor)
                continue;
            CCore *const pCore = (*it)->_pActor->_pCore;
            const CCore::CoreType type = pCore->_pActor->_pCore->_eType;
            const bool bTargeted = type == CCore::CT_VEHICLE ? _bTargetsVehicles
                                                             : (type != CCore::CT_SOLDIER && type != CCore::CT_CIVILIAN) || _bTargetsHumans;
            // His own men, and who is down. The original goes about these as about the others, up to the rating
            if (!bTargeted || !CAIThreat::IsPossible(*_pOwner->_pCore, *pCore)) {
                ZeroVector3 ourPos = _pOwner->GetWorldPos();
                pCore->_pActor->SkipTargetPos(&ourPos);
                continue;
            }
            CAIThreat potentialThreat(pCore, _pOwner->_pCore);
            potentialThreat._bPeeked = bPeeking;
            potentialThreat.Evaluate(true, _bEqualUnknowns);
            if (potentialThreat._Rating == 0.0f || HaveThreat(potentialThreat))
                continue;
            AddThreat(potentialThreat, true);
            if (potentialThreat._bPeeked || !_pOwner->GetTeam() || ShareThreat(potentialThreat))
                potentialThreat.Spot();
        }
    }
    _bHaveMovingThreat = 0;
    for (auto it = _Threats.GetHead(); it;) {
        CAIThreat &threat = *it;
        const float rating = threat._Rating;
        const unsigned int flags = threat._Flags;
        if (threat.Update(dt)) {
            if (threat._bMoving)
                _bHaveMovingThreat = 1;
            if (_pPool && (threat._Rating != rating || threat._Flags != flags))
                _pPool->UpdateThreatRating(threat);
            it++;
            continue;
        }
        if (threat._pActor == _pLastShooter)
            _pLastShooter = nullptr;
        const bool bOut = !threat._pActor->_pActor || threat._pActor->_pActor->IsOut(), bCuriosity = threat._bCuriosity;
        ThreatRemoved(threat);
        it = _Threats.Remove(it);
        if (!bOut && !bCuriosity && !_Threats.GetCount()) {
            MVOMacroEvent vo;
            vo._pSoldier = _pOwner->_pCore;
            vo._Type = VOMACROEVENT_ENEMYUNKNOWN;
            vo._TeamHandle = _pOwner->GetTeamHandle();
            SendMsg(vo, CAIVOManager::Get().GetID(), CAIManager::Get().GetID());
        }
    }
    // Sorted again when one is better than the first
    if (auto it = _Threats.GetHead()) {
        const float first = (*it)._Rating;
        for (it++; it && first <= (*it)._Rating;)
            it++;
        if (it) {
            ZeroList<CAIThreat> temp;
            for (it = _Threats.GetHead(); it; it++)
                temp.Prepend(*it);
            _Threats.RemoveAll();
            for (it = temp.GetHead(); it; it++)
                _Threats.InsertSorted(*it);
        }
    }
    if (ChooseThreat() && _pOwner->GetSoldierPtr())
        _pOwner->GetSoldierPtr()->_Orator.Attacked();
}

ZeroVector3 CAIThreatTracker::GetSumThreatVector() {
    ZeroVector3 sum(0.0f, 0.0f, 0.0f);
    for (auto it = _Threats.GetHead(); it; it++) {
        const CAIThreat &threat = *it;
        const bool bOwner = threat._pOwner && threat._pOwner->_pActor;
        sum = sum + (bOwner ? (threat._Pos - threat._pOwner->_pActor->GetEyePos(false, false)).GetNormalize() : threat._Pos);
    }
    const float length = Zero_sqrt(sum.z * sum.z + sum.x * sum.x + sum.y * sum.y);
    return sum.GetScale(length == 0.0f ? 0.0f : 1.0f / length);
}

bool CAIThreatTracker::ThreatsSuppressed() {
    for (auto it = _Threats.GetHead(); it; it++) {
        if ((*it)._bLostAndGone || (*it)._bCuriosity)
            continue;
        CAIRulesHelper *pHelper = &(*it)._pActor->_pActor->_RulesHelper;
        if (CAITeam *pTeam = pHelper->_pParent->GetTeam())
            pHelper = &pTeam->_RulesHelper;
        if (pHelper->_State != CAIRulesHelper::STATE_SUPPRESSED)
            return false;
    }
    return true;
}

CAIThreat *CAIThreatTracker::ChooseThreatFromPool() {
    if (CAIThreat *pThreat = ChooseLDRThreat())
        return pThreat;
    CAIThreat *pAssigned = _pPool ? _pPool->GetAssignedThreat(_pOwner) : nullptr;
    if (!pAssigned || !pAssigned->_pActor->_pActor || pAssigned->_pActor->_pActor->IsKOd())
        return ChooseThreat();
    CAIThreat *pOwn = FindThreatByActor(pAssigned->_pActor->_pActor);
    return pOwn ? pOwn : pAssigned;
}

CAIThreat *CAIThreatTracker::ForceChooseThreat() {
    auto it = _Threats.GetHead();
    while (it && (*it)._pActor->_pActor && (*it)._pActor->_pActor->IsKOd())
        it = _Threats.Remove(it);
    return it && !(*it)._bCuriosity && (*it)._pActor->_pActor ? &*it : nullptr;
}

CAIThreat *CAIThreatTracker::ChooseThreat() {
    auto it = _Threats.GetHead();
    while (it && (*it)._pActor->_pActor && (*it)._pActor->_pActor->IsKOd())
        it = _Threats.Remove(it);
    return it && IsTarget(*it) ? &*it : nullptr;
}

CAIThreat *CAIThreatTracker::ChooseThreatNoCover() {
    CAISoldier *pSoldier = _pOwner->GetSoldierPtr();
    if (!pSoldier)
        return nullptr;
    for (auto it = _pOwner->_ThreatTracker._Threats.GetHead(); it; it++) {
        if (!IsTarget(*it))
            continue;
        const TCoverage coverage = CRulesManager::Get().GetCoverage(pSoldier, (*it)._pActor->_pActor, nullptr, false, false);
        if (coverage != COVERAGE_FULL && coverage != COVERAGE_UNKNOWN)
            return &*it;
    }
    return nullptr;
}

CAIThreat *CAIThreatTracker::ChooseThreatNoPeeking() {
    for (auto it = _pOwner->_ThreatTracker._Threats.GetHead(); it; it++)
        if (!(*it)._bPeeked && IsTarget(*it))
            return &*it;
    return nullptr;
}

CAIThreat *CAIThreatTracker::ChooseThreatSymetricalNoPeeking() {
    for (auto it = _pOwner->_ThreatTracker._Threats.GetHead(); it; it++)
        if (!(*it)._bPeeked && IsTarget(*it) && _pOwner->IsHostileTo(*(*it)._pActor->_pActor))
            return &*it;
    return nullptr;
}

CAIThreat *CAIThreatTracker::ChooseThreatWithPartner(CAISoldier *pPartner) {
    CAIThreat *pThreat = ChooseThreat();
    return !pThreat && pPartner ? pPartner->_ThreatTracker.ChooseThreat() : pThreat;
}

CAIThreat *CAIThreatTracker::ChooseThreatInArcWithPartner(CAISoldier *pPartner, float dotArc,
        ZeroVector3 *pRefVector, ZeroVector3 *pSearchArea, bool bTryHard) {
    CAIThreat *pOurThreat = ChooseThreatInArc(dotArc, pRefVector, pSearchArea, false, bTryHard);
    if (!pPartner)
        return pOurThreat;
    CAIThreat *pTheirThreat = pPartner->_ThreatTracker.ChooseThreatInArc(dotArc, pRefVector, pSearchArea, false, bTryHard);
    // Ratings by angle and by distance can't be compared.
    if (pPartner->_ThreatTracker._bRateByAngle != _bRateByAngle || !pTheirThreat)
        return pOurThreat;
    return pOurThreat && pTheirThreat->_Rating > pOurThreat->_Rating ? pOurThreat : pTheirThreat;
}

CAIThreat *CAIThreatTracker::ChooseLDRThreat() {
    CAIThreat *pThreat = ChooseThreat();
    if (pThreat && CRulesManager::Get().WithinShortRange(pThreat->_LastKnownPos, _pOwner->GetEyePos(false, false)))
        return pThreat;
    return nullptr;
}

CAIThreat *CAIThreatTracker::ChooseThreatInArcFromPool(float dotArc, ZeroVector3 *pRefVector,
        ZeroVector3 *pSearchArea, bool bFallThrough) {
    if (CAIThreat *pThreat = ChooseLDRThreat())
        return pThreat;
    if (CAISoldier *pSoldier = _pOwner->GetSoldierPtr())
        if (pSoldier->GetTeam() && pSoldier->GetTeam()->_Soldiers.GetCount() < 2)
            bFallThrough = true;
    CAIThreat *pAssigned = _pPool ? _pPool->GetAssignedThreat(_pOwner) : nullptr;
    if (!pAssigned || !pAssigned->_pActor->_pActor || pAssigned->_pActor->_pActor->IsKOd())
        return bFallThrough ? ChooseThreatInArc(dotArc, pRefVector, pSearchArea, false, false) : nullptr;
    CAIThreat *pOwn = FindThreatByActor(pAssigned->_pActor->_pActor);
    return pOwn ? pOwn : pAssigned;
}

CAIThreat *CAIThreatTracker::ChooseThreatInArcWithTeam(CAITeam *pTeam, float dotArc, ZeroVector3 *pRefVector,
        ZeroVector3 *pSearchArea) {
    if (CAIThreat *pThreat = ChooseThreatInArc(dotArc, pRefVector, pSearchArea, false, false))
        return pThreat;
    if (!pTeam)
        return nullptr;
    if (pTeam->GetRoot() != pTeam)
        pTeam = pTeam->GetParent();
    for (CAITeam *pMembers : {pTeam, static_cast<CAITeam *>(pTeam->_pBuddyTeams[0]), static_cast<CAITeam *>(pTeam->_pBuddyTeams[1])})
        if (CAIThreat *pThreat = ChooseThreatInArcWithTeam_Recurse(pMembers, dotArc, pRefVector, pSearchArea))
            return pThreat;
    return nullptr;
}

CAIThreat *CAIThreatTracker::ChooseThreatInArcWithTeam_Recurse(CAITeam *pTeam, float dotArc,
        ZeroVector3 *pRefVector, ZeroVector3 *pSearchArea) {
    if (!pTeam)
        return nullptr;
    for (auto it = pTeam->_Soldiers.GetHead(); it; it++) {
        CAISoldier *pSoldier = (*it)->_pActor ? (*it)->_pActor->GetSoldierPtr() : nullptr;
        if (!pSoldier || pSoldier == _pOwner)
            continue;
        if (CAIThreat *pThreat = pSoldier->_ThreatTracker.ChooseThreatInArc(dotArc, pRefVector, pSearchArea, false, false))
            return pThreat;
    }
    return nullptr;
}

CAIThreat *CAIThreatTracker::ChooseThreatInArc(float dotArc, ZeroVector3 *pRefVector, ZeroVector3 *pSearchArea,
        bool bSymetricOnly, bool bTryHard) {
    for (auto it = _pOwner->_ThreatTracker._Threats.GetHead(); it; it++) {
        if (!IsTarget(*it) || (bSymetricOnly && !_pOwner->IsHostileTo(*(*it)._pActor->_pActor)))
            continue;
        ZeroVector3 threatPos = (*it)._Pos;
        const ZeroVector3 worldPos = pSearchArea ? *pSearchArea : _pOwner->GetWorldPos();
        if (!pRefVector) {
            if (_pOwner->PointIsForward(threatPos, dotArc, false, false, nullptr) ||
                    CRulesManager::Get().WithinShortRange(worldPos, threatPos))
                return &*it;
            continue;
        }
        const auto dot = [&] {
            const ZeroVector3 toThreat = Normalize(threatPos - worldPos);
            return pRefVector->x * toThreat.x + pRefVector->y * toThreat.y + pRefVector->z * toThreat.z;
        };
        if (dot() > dotArc)
            return &*it;
        if (!bTryHard)
            continue;
        // Its chest, its legs
        threatPos.y -= 0.5f;
        if (dot() > dotArc)
            return &*it;
        threatPos.y -= 0.55f;
        if (dot() > dotArc * 0.99f)
            return &*it;
    }
    return nullptr;
}

CAIThreat *CAIThreatTracker::ChooseThreatInArcWithSector(float dotArc, ZeroVector3 *pRefVector,
        ZeroVector3 *pSearchArea) {
    for (auto it = _pOwner->_ThreatTracker._Threats.GetHead(); it; it++) {
        if (!IsTarget(*it))
            continue;
        const ZeroVector3 threatPos = (*it)._Pos, worldPos = _pOwner->GetWorldPos();
        if (!pRefVector || !pSearchArea) {
            if (_pOwner->PointIsForward(threatPos, dotArc, false, false, nullptr) ||
                    CRulesManager::Get().WithinShortRange(worldPos, threatPos))
                return &*it;
        } else {
            const ZeroVector3 toThreat = Normalize(threatPos - *pSearchArea);
            if (pRefVector->y * toThreat.y + pRefVector->z * toThreat.z + pRefVector->x * toThreat.x > dotArc)
                return &*it;
        }
    }
    return nullptr;
}

CAIThreat *CAIThreatTracker::ChooseThreatOnSide(CAICellEdge *pEdge, bool bLeftSide) {
    for (auto it = _pOwner->_ThreatTracker._Threats.GetHead(); it; it++) {
        if (!IsTarget(*it))
            continue;
        ZeroVector3 threatPos = (*it)._Pos;
        if (pEdge->LeftSide(threatPos) == bLeftSide)
            return &*it;
    }
    return nullptr;
}

CAIThreat *CAIThreatTracker::ChooseThreatByAngle(const ZeroVector3 &forwardVec) {
    float smallestDot = 9.9999996e+35f;
    CAIThreat *pChosen = nullptr;
    for (auto it = _pOwner->_ThreatTracker._Threats.GetHead(); it; it++) {
        if (!IsTarget(*it))
            continue;
        const ZeroVector3 toThreat = ((*it)._Pos - _pOwner->GetEyePos(true, false)).GetNormalizeXZ();
        const float dot = forwardVec.y * toThreat.y + forwardVec.z * toThreat.z + forwardVec.x * toThreat.x;
        if (dot < smallestDot) {
            smallestDot = dot;
            pChosen = &*it;
        }
    }
    return pChosen;
}

CAIThreat *CAIThreatTracker::ChooseThreatByAngleWithPartner(CAISoldier *pPartner, const ZeroVector3 &forwardVec) {
    CAIThreat *pThreat = ChooseThreatByAngle(forwardVec);
    return !pThreat && pPartner ? pPartner->_ThreatTracker.ChooseThreatByAngle(forwardVec) : pThreat;
}

CAIThreat *CAIThreatTracker::ChooseCuriosity() {
    if (ChooseThreat())
        return nullptr;
    auto it = _Threats.GetHead();
    return it && (*it)._bCuriosity ? &*it : nullptr;
}

CAIThreat *CAIThreatTracker::FindThreatByActor(CAIActor *pActor) {
    for (auto it = _pOwner->_ThreatTracker._Threats.GetHead(); it; it++)
        if ((*it)._pActor->_pActor == pActor)
            return &*it;
    return nullptr;
}

bool CAIThreatTracker::ShareThreat(CAIThreat &threat) {
    bool bVeryNewThreat = true;
    for (auto it = _pOwner->GetTeam()->_Soldiers.GetHead(); it; it++) {
        CAISoldier *pSoldier = (*it)->_pActor ? (*it)->_pActor->GetSoldierPtr() : nullptr;
        if (!pSoldier || pSoldier == _pOwner)
            continue;
        CAIThreat newThreat(threat._pActor, pSoldier->_pCore);
        if (pSoldier->_ThreatTracker.HaveThreat(newThreat)) {
            bVeryNewThreat = false;
        } else if (g_AIThreatSharing) {
            newThreat.Evaluate(false, _bEqualUnknowns);
            newThreat._bShared = 1;
            pSoldier->_ThreatTracker.AddThreat(newThreat, true);
        }
    }
    return bVeryNewThreat;
}

bool CAIThreatTracker::GiveThreat(CAIActor *pSoldier, CAIThreat &threat) {
    if (pSoldier == _pOwner)
        return true;
    CAIThreat newThreat(threat._pActor, pSoldier->_pCore);
    if (pSoldier->_ThreatTracker.HaveThreat(newThreat))
        return false;
    newThreat.Evaluate(false, _bEqualUnknowns);
    pSoldier->_ThreatTracker.AddThreat(newThreat, true);
    return true;
}

void CAIThreatTracker::AddThreat(CAIThreat &threat, bool bNew) {
    _Threats.InsertSorted(threat);
    if (bNew && _pOwner->GetTeam())
        _pOwner->GetTeam()->AddThreatRefDeep(threat);
}

void CAIThreatTracker::DeleteThreatByActor(CAIActor *pActor) {
    if (CAIThreat *pThreat = FindThreatByActor(pActor))
        pThreat->ForceExpiration();
}

void CAIThreatTracker::ThreatRemoved(CAIThreat &threat) {
    if (_pPool)
        _pPool->RemoveThreatRef(threat);
}

void CAIThreatTracker::Die() {
    if (_pPool)
        for (auto it = _Threats.GetHead(); it; it++)
            _pPool->RemoveThreatRef(*it);
    _Threats.RemoveAll();
    _pPool = nullptr;
}

void CAIThreatTracker::SetFavouredArc(const ZeroVector3 &vDir, float fArc) {
    CAISoldier *pSoldier = _pOwner->GetSoldierPtr();
    if (pSoldier && pSoldier->GetWeapon() && pSoldier->GetWeapon()->IsMounted()) {
        pSoldier->GetCurrFacing(&_FavouredConeDir);
        _FavouredConeArc = 0.96f;
    } else {
        _FavouredConeDir = vDir;
        _FavouredConeArc = fArc;
    }
    _bUseFavouredArc = 1;
}

void CAIThreatTracker::SetDefFavouredArc(const ZeroVector3 &vTarget, float fArc) {
    _DefFavouredArcTarget = vTarget;
    _DefFavouredConeArc = fArc;
    _DefFavouredConeDir = Normalize(vTarget - _pOwner->GetEyePos(false, false));
}

void CAIThreatTracker::ResetPeeked() {
    for (auto it = _Threats.GetHead(); it; it++)
        (*it)._bPeeked = 0;
}

void CAIThreatTracker::RemovePeeked() {
    for (auto it = _Threats.GetHead(); it;) {
        if ((*it)._bPeeked)
            it = _Threats.Remove(it);
        else
            it++;
    }
}

void CAIThreatTracker::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    LoadSave_List(_Threats, pStream, pass, pass != LSP_LINK_SAVE && pass != LSP_LINK_LOAD);
    switch (pass) {
    case LSP_LINK_SAVE:
        CLoadSave::SavePtr(pStream, _pOwner);
        CLoadSave::SavePtr(pStream, _pLastShooter);
        CLoadSave::SavePtr(pStream, _pThreatLock);
        break;
    case LSP_LINK_LOAD:
        _pOwner = static_cast<CAIActor *>(CLoadSave::LoadPtr(pStream));
        _pLastShooter = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
        _pThreatLock = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
        break;
    case LSP_SAVE:
        pStream->WriteI32(_ResourceID);
        pStream->WriteF32(_LastShooterTime);
        pStream->WriteI32(static_cast<uint32_t>(_ThreatMask));
        pStream->WriteI32(static_cast<uint32_t>(_CuriousMask));
        pStream->WriteVector3(_RateByAngleRef);
        pStream->WriteVector3(_FavouredConeDir);
        pStream->WriteF32(_FavouredConeArc);
        pStream->WriteVector3(_DefFavouredArcTarget);
        pStream->WriteVector3(_DefFavouredConeDir);
        pStream->WriteF32(_DefFavouredConeArc);
        pStream->WriteI32(_Flags);
        break;
    case LSP_LOAD:
        _ResourceID = pStream->ReadI32();
        _LastShooterTime = pStream->ReadF32();
        _ThreatMask = static_cast<int>(pStream->ReadI32());
        _CuriousMask = static_cast<int>(pStream->ReadI32());
        _RateByAngleRef = pStream->ReadVector3();
        _FavouredConeDir = pStream->ReadVector3();
        _FavouredConeArc = pStream->ReadF32();
        _DefFavouredArcTarget = pStream->ReadVector3();
        _DefFavouredConeDir = pStream->ReadVector3();
        _DefFavouredConeArc = pStream->ReadF32();
        _Flags = pStream->ReadI32();
        break;
    default:
        break;
    }
}

uint32_t CAIThreatTracker::HashState() {
    uint32_t hash = 0;
    for (auto it = _Threats.GetHead(); it; it++)
        hash ^= (*it).HashState();
    return hash ^ _Flags ^ static_cast<uint32_t>(_CuriousMask) ^ static_cast<uint32_t>(_ThreatMask) ^ _pOwner->_Label.crc ^ _ResourceID ^
           (_pLastShooter ? _pLastShooter->_cCoreName.crc : 0) ^ FloatBits(_LastShooterTime) ^
           (_pThreatLock ? _pThreatLock->_cCoreName.crc : 0) ^ FloatBits(_RateByAngleRef.z + _RateByAngleRef.y + _RateByAngleRef.x);
}

ZeroList<CAIThreat> *CAIThreatTracker::GetThreatList() {
    return &_Threats;  // inlined
}

int CAIThreatTracker::GetThreatMask() {
    return _ThreatMask;  // inlined
}

void CAIThreatTracker::SetThreatMask(int value) {
    _ThreatMask = value;  // inlined
}

int CAIThreatTracker::GetCuriousMask() {
    return _CuriousMask;  // inlined
}

void CAIThreatTracker::SetCuriousMask(int value) {
    _CuriousMask = value;  // inlined
}

bool CAIThreatTracker::HaveThreatLock() {
    return _bUseThreatLock != 0;  // inlined
}

void CAIThreatTracker::SetLastShooter(CCore *value) {
    _pLastShooter = value;  // inlined
}

uint32_t CAIThreatTracker::GetResourceID() {
    return _ResourceID;  // inlined
}

void CAIThreatTracker::SetPool(CAIThreatPool *value) {
    _pPool = value;  // inlined
}

void CAIThreatTracker::SetEqualUnknowns(bool value) {
    _bEqualUnknowns = value;  // inlined
}

bool CAIThreatTracker::HaveEqualUnknowns() {
    return _bEqualUnknowns != 0;  // inlined
}

void CAIThreatTracker::SetRateByAngle(bool bRate, ZeroVector3 *pRef) {
    _bRateByAngle = bRate;  // inlined
    if (pRef)
        _RateByAngleRef = *pRef;
}

bool CAIThreatTracker::RateByAngle() {
    return _bRateByAngle != 0;  // inlined
}

ZeroVector3 CAIThreatTracker::GetRateByAngleRef() {
    return _RateByAngleRef;  // inlined
}

ZeroVector3 CAIThreatTracker::GetDefFavouredArcTarget() {
    return _DefFavouredArcTarget;  // inlined
}

ZeroVector3 CAIThreatTracker::GetDefFavouredConeDir() {
    return _DefFavouredConeDir;  // inlined
}

float CAIThreatTracker::GetDefFavouredConeArc() {
    return _DefFavouredConeArc;  // inlined
}

void CAIThreatTracker::ClearFavouredArc() {
    _bUseFavouredArc = 0;  // inlined
}

bool CAIThreatTracker::HaveFavouredArc() {
    return _bUseFavouredArc != 0;  // inlined
}

ZeroVector3 CAIThreatTracker::GetFavouredArcDir() {
    return _FavouredConeDir;  // inlined
}

float CAIThreatTracker::GetFavouredArc() {
    return _FavouredConeArc;  // inlined
}

bool CAIThreatTracker::HaveMovingThreat() {
    return _bHaveMovingThreat != 0;  // inlined
}

void CAIThreatTracker::SetTargetsHumans(bool value) {
    _bTargetsHumans = value;  // inlined
}

void CAIThreatTracker::SetTargetsVehicles(bool value) {
    _bTargetsVehicles = value;  // inlined
}

bool CAIThreatTracker::HaveXRayThreats() {
    return _bXRayThreats != 0;  // inlined
}

void CAIThreatTracker::XRayThreats() {
    _bXRayThreats = 1;  // inlined
}

void CAIThreatTracker::NoXRayThreats() {
    _bXRayThreats = 0;  // inlined
}

CAIActor *CAIThreatTracker::GetThreatLock() {
    return _pThreatLock ? _pThreatLock->_pActor : nullptr;
}

}  // namespace fswth
