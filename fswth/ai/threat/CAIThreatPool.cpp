#include "fswth/ai/threat/CAIThreatPool.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/spawning/CAITeamHandle.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

CAIThreatPool::~CAIThreatPool() {

}

void CAIThreatPool::Setup(CAITeamHandle kTeamHandle) {
    _bAssignmentsDirty = 1;
    _bLocked = 0;
    _bUseArc = 0;
    _ArcSearchArea = ZeroVector3(0.0f, 0.0f, 0.0f);
    _ArcRefVec = ZeroVector3(0.0f, 0.0f, 0.0f);
    _ArcDot = 0.0f;
    _Parent = kTeamHandle;
}

void CAIThreatPool::Update(float dt) {
    if (_bAssignmentsDirty && !_bLocked) {
        AssignThreats(true);
        _bAssignmentsDirty = 0;
    }
}

void CAIThreatPool::SetArc(bool bUseArc, float arcDot, ZeroVector3 *pRefVec, ZeroVector3 *pSearchArea,
        bool bAllowUnseen) {
    _bUseArc = bUseArc;
    _ArcDot = arcDot;
    if (bUseArc) {
        _ArcRefVec = *pRefVec;
        _ArcSearchArea = *pSearchArea;
    }
}

void CAIThreatPool::Resync() {
    _Threats.RemoveAll();
    for (auto *attacker = _ThreatMap.Minimum(); attacker; attacker = attacker->Next()) {
        CAISoldier *pSoldier = _Parent->FindSoldierByRole(static_cast<CAISoldier::TRole>(attacker->key), false);
        if (!pSoldier)
            continue;
        for (auto tit = pSoldier->_ThreatTracker._Threats.GetHead(); tit; tit++)
            AddThreatRef(*tit);
    }
}

void CAIThreatPool::AddThreatRef(CAIThreat &threat) {
    CAIThreat *pThreat = MatchThreat(threat);
    if (!pThreat) {
        _Threats.InsertSorted(threat);
        pThreat = MatchThreat(threat);
    }
    pThreat->_RefCount++;
    _bAssignmentsDirty = 1;
}

void CAIThreatPool::UpdateThreatRating(CAIThreat &threat) {
    CAIThreat *pThreat = MatchThreat(threat);
    if (!pThreat)
        return;
    pThreat->_LastKnownPos = threat._LastKnownPos;
    pThreat->_Flags = threat._Flags;
    if (threat._Rating < pThreat->_Rating) {
        pThreat->_Rating = threat._Rating;
        _bAssignmentsDirty = 1;
    }
}

void CAIThreatPool::RemoveThreatRef(CAIThreat &threat) {
    CAIThreat *pThreat = MatchThreat(threat);
    if (pThreat && --pThreat->_RefCount < 1) {
        _Threats.Remove(*pThreat);
        for (auto *assigned = _ThreatMap.Minimum(); assigned; assigned = assigned->Next())
            if (assigned->info == pThreat)
                assigned->info = nullptr;
    }
    _bAssignmentsDirty = 1;
}

CAIThreat *CAIThreatPool::MatchThreat(CAIThreat &threat) {
    for (auto it = _Threats.GetHead(); it; it++)
        if (*it == threat)
            return &*it;
    return nullptr;
}

bool CAIThreatPool::ThreatInArc(CAIThreat *pThreat, CAIActor *pAttacker) {
    if (!_bUseArc)
        return true;
    ZeroVector3 searchArea = _ArcSearchArea;
    if (pAttacker && pAttacker->GetSoldierPtr() && pAttacker->GetSoldierPtr()->_pSoldier->IsMoving())
        searchArea = pAttacker->GetWorldPos();
    const ZeroVector3 toThreat = Normalize(pThreat->_LastKnownPos - searchArea);
    return _ArcRefVec.y * toThreat.y + _ArcRefVec.z * toThreat.z + _ArcRefVec.x * toThreat.x > _ArcDot;
}

void CAIThreatPool::RegisterAttacker(CAIActor *pAttacker) {
    _ThreatMap.Insert(nullptr, pAttacker->GetSoldierPtr()->_Role);
}

void CAIThreatPool::UnregisterAttacker(CAIActor *pAttacker) {
    _ThreatMap.Remove(int(pAttacker->GetSoldierPtr()->_Role));
}

CAIThreat *CAIThreatPool::GetAssignedThreat(CAIActor *pAttacker) {
    auto *assigned = _ThreatMap.Find(pAttacker->GetSoldierPtr()->_Role);
    return assigned ? assigned->info : nullptr;
}

bool CAIThreatPool::HaveKnownThreats() {
    for (auto it = _Threats.GetHead(); it; it++)
        if ((*it).IsKnown())
            return true;
    return false;
}

void CAIThreatPool::LockAssignments(bool bLock) {
    _bLocked = bLock;  // inlined
}

void CAIThreatPool::SetArcSearchArea(ZeroVector3 value) {
    _ArcSearchArea = value;  // inlined
}

ZeroList<CAIThreat> *CAIThreatPool::GetThreatList() {
    return &_Threats;  // inlined
}

void CAIThreatPool::AssignThreats(bool bAllowUnseen) {}

void CAIThreatPool::Dirty() {
    _bAssignmentsDirty = 1;  // inlined
}

}  // namespace fswth
