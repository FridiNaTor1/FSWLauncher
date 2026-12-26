#include "fswth/ai/CAIRSPManager.h"


#include "engine/once.h"
#include "engine/platform/fatal.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

// Rooms count only when both are soldiers that stand in a cell
static bool InDifferentRooms(CCore *pA, CCore *pB) {
    CAISoldier *const pSoldierA = pA->GetAISoldier(), *const pSoldierB = pB->GetAISoldier();
    return pSoldierA && pSoldierA->_pCell && pSoldierB && pSoldierB->_pCell &&
            pSoldierA->_pCell->IsIndoor() != pSoldierB->_pCell->IsIndoor();
}

CAIRSPManager::CAIRSPManager() {
    Clear();
}

void CAIRSPManager::Init() {
    Clear();
}

void CAIRSPManager::Clear() {
    _nActors = 0;
    for (CCore *&pActor : _pIndexLookup)
        pActor = nullptr;
}

void CAIRSPManager::RegisterActor(CCore *pActor) {
    // The original has no check
    if (_nActors == 256)
        fsw::fatal::quit("more than 256 cores in the distance table");
    _pIndexLookup[_nActors] = pActor;
    pActor->_RSPIndex = _nActors;
    _nActors++;
}

void CAIRSPManager::UnregisterActor(CCore *pActor) {
    const int index = pActor->_RSPIndex;
    if (index == -1)
        return;
    pActor->_RSPIndex = -1;
    if (index != _nActors - 1) {
        _pIndexLookup[index] = _pIndexLookup[_nActors - 1];
        _pIndexLookup[index]->_RSPIndex = index;
    }
    _nActors--;
}

int CAIRSPManager::FindActor(CCore *pActor) {
    for (int i = 0; i < 256; i++) {
        if (_pIndexLookup[i] == pActor)
            return i;
    }
    return -1;
}

CAITeam *CAIRSPManager::FindClosestTeam(CRC crcFaction, CCore *pActor) {
    CAISoldier *const pSoldier = pActor->GetAISoldier();
    CFaction *const pFaction = CFactionManager::Get().GetFaction(pSoldier ? pSoldier->_pCore->_cFaction : CRC());
    const bool bFaction = pFaction && pFaction->_crcFactionName == crcFaction;
    if (pSoldier && pSoldier->GetTeam() && bFaction)
        return pSoldier->GetTeam();
    // The original asks for the faction of the actor, not of the other one, and never lowers the distance:
    // the answer is the last team, not the closest
    CAITeam *pClosestTeam = nullptr;
    const int row = pActor->_RSPIndex;
    for (int i = 0; i < _nActors; i++) {
        if (i == row)
            continue;
        CAISoldier *const pOther = _pIndexLookup[i]->GetAISoldier();
        if (pOther && pOther->GetTeam() && bFaction && GetDistance(pActor, _pIndexLookup[i]) < 1e36f)
            pClosestTeam = pOther->GetTeam();
    }
    return pClosestTeam;
}

CAISoldier *CAIRSPManager::FindClosestSoldier(CRC crcFaction, CCore *pActor) {
    // As FindClosestTeam: the actor's own faction, and the last soldier instead of the closest. Nothing calls it.
    CAISoldier *const pSoldier = pActor->GetAISoldier();
    CFaction *const pFaction = CFactionManager::Get().GetFaction(pSoldier ? pSoldier->_pCore->_cFaction : CRC());
    const bool bFaction = pFaction && pFaction->_crcFactionName == crcFaction;
    CAISoldier *pClosestSoldier = nullptr;
    const int row = pActor->_RSPIndex;
    for (int i = 0; i < _nActors; i++) {
        if (i == row)
            continue;
        CAISoldier *const pOther = _pIndexLookup[i]->GetAISoldier();
        if (pOther && bFaction && GetDistance(pActor, _pIndexLookup[i]) < 1e36f)
            pClosestSoldier = pOther;
    }
    return pClosestSoldier;
}

void CAIRSPManager::FindSoldierInRadius(CCore *pActor, float radius, ZeroList<CCore *> &outList, bool bIsOut) {
    // Compared with the square of the distance as it is
    const int row = pActor->_RSPIndex;
    for (int i = 0; i < _nActors; i++) {
        CCore *const pCore = _pIndexLookup[i];
        if (i == row || !pCore)
            continue;
        CAISoldier *const pSoldier = pCore->GetAISoldier();
        if (pSoldier && pSoldier->_bActive && pSoldier->IsOut() == bIsOut && GetDistance(pActor, pCore) <= radius)
            outList.Prepend(pCore);
    }
}

bool CAIRSPManager::IsAnyEnemyWithinShortRange(CCore *pActor) {
    const int row = pActor->_RSPIndex;
    for (int i = 0; i < _nActors; i++) {
        CCore *const pCore = _pIndexLookup[i];
        if (i == row || !pCore || !pCore->GetAISoldier() || !pCore->_pActor->_bActive || pCore->_pActor->IsOut() ||
                !pCore->_pActor->IsHostileTo(*pActor->_pActor) || InDifferentRooms(pActor, pCore))
            continue;
        if (CRulesManager::Get().WithinShortRange(pActor->_pActor->GetFeetPos(), pCore->_pActor->GetFeetPos()))
            return true;
    }
    return false;
}

bool CAIRSPManager::IsAnyEnemyWithinRadius(CCore *pActor, float radius) {
    // Compared with the square of the distance as it is
    const int row = pActor->_RSPIndex;
    for (int i = 0; i < _nActors; i++) {
        CCore *const pCore = _pIndexLookup[i];
        if (i == row || !pCore || !pCore->_pActor || !pCore->_pActor->_bActive || pCore->_pActor->IsOut() ||
                !pActor->_pActor->IsHostileTo(*pCore->_pActor) || InDifferentRooms(pActor, pCore))
            continue;
        if (GetDistance(pActor, pCore) <= radius)
            return true;
    }
    return false;
}

CAIRSPManager &CAIRSPManager::Get() {
    return fsw::Once([]() -> auto & {
        static CAIRSPManager manager;
        return manager;
    });
}

CAIRSPManager::~CAIRSPManager() {

}

float CAIRSPManager::GetDistance(CCore *pA, CCore *pB) {
    // The square of the distance
    if (!pA || !pB || !pA->_pActor || !pB->_pActor || !pA->_pActor->_bActive || !pB->_pActor->_bActive)
        return 0.0f;
    const ZeroVector3 posB = pB->_pActor->GetWorldPos();
    const ZeroVector3 posA = pA->_pActor->GetWorldPos();
    const float x = posA.x - posB.x, z = posA.z - posB.z, y = posA.y - posB.y;
    return x * x + z * z + y * y;
}

}  // namespace fswth
