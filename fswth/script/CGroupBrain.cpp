#include "fswth/script/CGroupBrain.h"

#include <cmath>

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/script/CStrategicData.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

namespace {

// Z first, as the original's sums of squares
float GetDistance(const ZeroVector3 &a, const ZeroVector3 &b) {
    const ZeroVector3 v = a - b;
    return std::sqrt(v.z * v.z + v.y * v.y + v.x * v.x);
}

}  // namespace

static ZeroVector3 SORT_FROM_POS = ZeroVector3(0.0f, 0.0f, 0.0f);

bool AttackPosSort(const CAttackPosition &a, const CAttackPosition &b) {
    const float az = SORT_FROM_POS.z - a._vPosition.z, bz = SORT_FROM_POS.z - b._vPosition.z;
    const float ax = SORT_FROM_POS.x - a._vPosition.x, bx = SORT_FROM_POS.x - b._vPosition.x;
    return bz * bz + bx * bx < az * az + ax * ax;
}

CGroupBrain::CGroupBrain() {
    _pStrategicEncounter = nullptr;
}

CGroupBrain::~CGroupBrain() {}

void CGroupBrain::SetStrategicEncounter(CRC cEncounter) {
    _pStrategicEncounter = CGroupManager::Get()._strategicData.FindEncounter(cEncounter);
}

CStrategicEncounter *CGroupBrain::GetStrategicEncounter() {
    return _pStrategicEncounter;
}

void CGroupBrain::Update(float fElapsedTime, CGroup *pGroup, unsigned char iSide) {
    if (!_pStrategicEncounter || !pGroup) {
        _attackPositions.RemoveAll();
        return;
    }
    UpdateAttackPosList(iSide);
    if (_attackPositions.GetCount() == 0)
        return;

    ZeroList<CCore *> activeMembers;
    for (auto iter = pGroup->_memberList.GetHead(); iter; ++iter) {
        CCore *pCore = *iter;
        if (pCore->_coreState != CCore::CSTATE_ACTIVE || !pCore->_pActor)
            continue;
        CAISoldier *pSoldier = pCore->_pActor->GetSoldierPtr();
        if (!pSoldier || pSoldier->IsOut())
            continue;
        CHumanScript *pScript = pCore->GetHumanScript();
        if (!pScript || pScript->_eController == CEntityScript::CONTROLLER_HUMAN)
            continue;
        activeMembers.Append(pCore);
        if (ZeroList<ZeroVector3> *pPath = pScript->GetStrategicPath())
            pPath->RemoveAll();
    }

    // As many places as members, evenly over the positions
    for (int iLeft = activeMembers.GetCount(); iLeft > 0;) {
        for (auto attackIter = _attackPositions.GetHead(); attackIter && iLeft > 0; ++attackIter, iLeft--)
            (*attackIter)._iAttackSlots++;
    }
    // Members who stand on an attack node have their place
    for (auto iter = activeMembers.GetHead(); iter;) {
        const auto deleteIter = iter;
        CStrategicNode *pNode = _pStrategicEncounter->GetNode(*iter);
        ++iter;
        if (!pNode)
            continue;
        for (auto attackIter = _attackPositions.GetHead(); attackIter; ++attackIter) {
            if ((*attackIter)._iNodeID != pNode->_iID)
                continue;
            if ((*attackIter)._iAttackSlots > 0) {
                (*attackIter)._iAttackSlots--;
                activeMembers.Remove(deleteIter.ptr);
            }
            break;
        }
    }
    for (auto iter = activeMembers.GetHead(); iter; ++iter) {
        CCore *pCore = *iter;
        CAttackPosition *pPosition = FindClosestAttackPosition(pCore);
        CStrategicNode *pNode = pPosition ? _pStrategicEncounter->GetNode(pCore) : nullptr;
        if (!pNode)
            continue;
        const unsigned short iStart = pNode->_iID;
        while (pPosition && !_pStrategicEncounter->FindPath(iStart, pPosition->_iNodeID,
                                    static_cast<unsigned char>(pCore->GetSide()),
                                    *pCore->GetHumanScript()->GetStrategicPath()))
            pPosition = FindNextClosestAttackPosition(pCore, pPosition);
        if (pPosition) {
            pCore->GetHumanScript()->SetStrategicAttackDestination(pPosition->_vAttackDestination);
            pPosition->_iAttackSlots--;
        }
    }
}

CAttackPosition *CGroupBrain::FindClosestAttackPosition(CCore *pCore) {
    if (!pCore || !pCore->_pActor)
        return nullptr;
    const ZeroVector3 vCorePos = pCore->_pActor->GetWorldPos();
    CAttackPosition *pClosest = nullptr;
    float fClosestDistance = -1.0f;
    for (auto *pNode = _attackPositions.GetFirst(); pNode; pNode = pNode->next) {
        if (pNode->info._iAttackSlots == 0)
            continue;
        const float fDistance = GetDistance(pNode->info._vPosition, vCorePos);
        if (fDistance < fClosestDistance || !pClosest) {
            pClosest = &pNode->info;
            fClosestDistance = fDistance;
        }
    }
    return pClosest;
}

CAttackPosition *CGroupBrain::FindNextClosestAttackPosition(CCore *pCore, CAttackPosition *pLastPosition) {
    if (!pCore || !pCore->_pActor || !pLastPosition)
        return nullptr;
    const ZeroVector3 vCorePos = pCore->_pActor->GetWorldPos();
    const float fMinDistance = GetDistance(vCorePos, pLastPosition->_vPosition);
    CAttackPosition *pClosest = nullptr;
    float fClosestDistance = -1.0f;
    for (auto *pNode = _attackPositions.GetFirst(); pNode; pNode = pNode->next) {
        if (pNode->info._iAttackSlots == 0)
            continue;
        const float fDistance = GetDistance(pNode->info._vPosition, vCorePos);
        if (fDistance > fMinDistance && (fDistance < fClosestDistance || !pClosest)) {
            pClosest = &pNode->info;
            fClosestDistance = fDistance;
        }
    }
    return pClosest;
}

void CGroupBrain::UpdateAttackPosList(unsigned char iSide) {
    if (!_pStrategicEncounter)
        return;
    _attackPositions.RemoveAll();
    ZeroList<CStrategicNode *> nodeList;
    _pStrategicEncounter->GetAttackNodes(nodeList, iSide);
    for (auto *pNode = nodeList.GetFirst(); pNode; pNode = pNode->next) {
        CAttackPosition attackPos;
        attackPos._iNodeID = pNode->info->_iID;
        attackPos._vPosition = pNode->info->_vPosition;
        attackPos._vAttackDestination = pNode->info->GetHostileNeighbor(iSide)->_vPosition;
        _attackPositions.Append(attackPos);
    }
}

CAttackPosition::CAttackPosition() {
    _iNodeID = 0;
    _iAttackSlots = 0;
}

}  // namespace fswth
