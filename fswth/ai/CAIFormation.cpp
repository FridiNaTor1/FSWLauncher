#include "fswth/ai/CAIFormation.h"

#include "fswth/ai/CAIFormationManager.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIRoomManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAISquad.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/libraries/zero/ZeroIntersections.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/runtime/unported.h"
#include "fswth/spawning/CAITeamHandle.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/Utility.h"

namespace fswth {

// The places in the order in which they are given out.
static const unsigned short USAGEORDER[5] = {3, 2, 1, 0, 4};

// Where the leader of the squad's other team stands.
static bool GetOtherLeaderPos(CAITeamHandle kTeamHandle, ZeroVector3 &outPos) {
    CAITeam *pTeam = kTeamHandle.GetAITeam();
    CAITeam *pOther = pTeam ? pTeam->GetOtherTeam() : nullptr;
    CAISoldier *pLeader = pOther ? pOther->GetLeader() : nullptr;
    if (!pLeader)
        return false;
    outPos = pLeader->GetFeetPos();
    return true;
}

static unsigned short FindNearestUnassigned(const bool *pAssigned, const ZeroVector3 *posArray,
        unsigned short soldierCount, const ZeroVector3 &point) {
    unsigned short nearestI = 0xffff;
    float nearestDist = 1e36f;
    for (unsigned short i = 0; i < soldierCount; ++i) {
        if (pAssigned[i])
            continue;
        const float dist = (point - posArray[i]).GetLengthSq();
        if (dist < nearestDist) {
            nearestDist = dist;
            nearestI = i;
        }
    }
    return nearestI;
}

[[maybe_unused]] static const float FACINGEPSILON = 0.001f;
[[maybe_unused]] static const float FORMATIONCACHETOLERANCE = 0.01f;
CAIFormationCache cacheFitToPoint;
CAIFormationCache cacheFitToCorner;
CAIFormationCache cacheFitToWindow;
CAIFormationCache cacheFitToTerrain;
CAIFormationCache cacheFitToBody;

uint32_t CAIFormationCache::HashState() {
    uint32_t hash = 0;
    const auto put = [&](uint32_t value) { hash = std::rotl(hash, 5) * 0x01000193 ^ value; };
    const auto place = [&](const ZeroVector3 &v) {
        for (const float f : {v.x, v.y, v.z})
            put(std::bit_cast<uint32_t>(f));
    };
    for (const CAIFormationCache *pCache : {&cacheFitToPoint, &cacheFitToCorner, &cacheFitToWindow, &cacheFitToTerrain, &cacheFitToBody}) {
        put(pCache->_bValid);
        if (!pCache->_bValid)
            continue;
        place(pCache->_LastTarget);
        place(pCache->_LastDir);
        for (const ZeroVector3 &offset : pCache->_LastResult._Offsets)
            place(offset);
    }
    return hash;
}

bool CAIFormationCache::IsCacheHit(const ZeroVector3 &target, const ZeroVector3 &dir,
        CAITeamHandle kTeamHandle, CAIFormationManager::TFormationType fType) {
    const ZeroVector3 *pLeaderPos = nullptr;
    ZeroVector3 leaderPos;
    if (GetOtherLeaderPos(kTeamHandle, leaderPos))
        pLeaderPos = &leaderPos;
    if (pLeaderPos && !pLeaderPos->NearlyEquals(_LastLeaderPos, 0.5f))
        return false;
    return _bValid && (fType == CAIFormationManager::NONE || fType == _LastResult._StandardType) &&
            _LastTeam == kTeamHandle && target.NearlyEquals(_LastTarget, FORMATIONCACHETOLERANCE) &&
            dir.NearlyEquals(_LastDir, FORMATIONCACHETOLERANCE);
}

void CAIFormationCache::SetCache(CAIFormation *pResult, const ZeroVector3 &target, const ZeroVector3 &dir,
        CAITeamHandle kTeamHandle) {
    _bValid = 1;
    _LastTarget = target;
    _LastDir = dir;
    _LastTeam = kTeamHandle;
    _LastResult = *pResult;
    GetOtherLeaderPos(kTeamHandle, _LastLeaderPos);
}

CAIFormation::CAIFormation() {
    _StandardType = CAIFormationManager::NONE;
    _TeamHandle = CAITeamHandle();
    _Flags = 0;
    _Origin = ZeroVector3(0.0f, 0.0f, 0.0f);
    for (int i = 0; i < 5; ++i) {
        _Offsets[i] = ZeroVector3(0.0f, 0.0f, 0.0f);
        _Facings[i] = ZeroVector3(0.0f, 0.0f, 0.0f);
        _Assigned[i] = false;
        _Included[i] = false;
    }
}

void CAIFormation::Setup(CAITeamHandle kTeamHandle, CAIFormationManager::TFormationType standardType,
        const ZeroVector3 &externalDir, const ZeroVector3 &internalDir, bool bVirtual, bool bFlipped) {
    _StandardType = standardType;
    _Flags = 0;
    _bFlipped = bFlipped;
    _bVirtual = bVirtual;
    _TeamHandle = kTeamHandle;
    _Origin = ZeroVector3(0.0f, 0.0f, 0.0f);
    const ZeroVector3 &reference = standardType == CAIFormationManager::VEE ? internalDir : externalDir;
    for (int i = 0; i < 5; ++i) {
        const ZeroVector3 &pattern = CAIFormationManager::Get()._offsetPatterns[_StandardType][i];
        const float x = _bFlipped ? 0.0f - pattern.x : pattern.x;
        _Offsets[i] = ZeroVector3(reference.z * x + reference.x * pattern.z, 0.0f,
                reference.z * pattern.z - reference.x * x);
        _Facings[i] = internalDir;
        _Assigned[i] = false;
        _Included[i] = true;
    }
}

void CAIFormation::Assign(const ZeroVector3 &targetPos, const ZeroVector3 &sourcePos,
        ZeroList<CCore *> &soldierList, CAISoldier *pSkipSoldier, unsigned short *pOutArray,
        CAIFormation::TReformAlgorithm reformAlgorithm) {
    ZeroVector3 posArray[5];
    unsigned short soldierCount = 0;
    for (auto *n = soldierList.GetFirst(); n; n = n->next) {
        if (CAISoldier *pSoldier = n->info->GetAISoldier())
            posArray[soldierCount++] = pSoldier->_Pos;
    }
    int i = 0;
    for (auto *n = soldierList.GetFirst(); n; n = n->next, ++i) {
        CAISoldier *pSoldier = n->info->GetAISoldier();
        if (!pSoldier)
            continue;
        if (pSoldier == pSkipSoldier) {
            _Assigned[i] = true;
            pOutArray[i] = 0;
        }
        if (CAITeam *pTeam = pSoldier->GetTeam()) {
            if (pTeam->GetSquad()->_pLeader == pSoldier) {
                _Assigned[i] = true;
                pOutArray[i] = 4;
            }
        }
    }
    switch (reformAlgorithm) {
    case REFORM_FARNEAR:
        Assign_FarNear(targetPos, sourcePos, posArray, soldierCount, pOutArray);
        break;
    case REFORM_NEARNEAR:
        Assign_NearNear(targetPos, sourcePos, posArray, soldierCount, pOutArray);
        break;
    case REFORM_ORDNEAR:
        Assign_OrdNear(targetPos, sourcePos, posArray, soldierCount, pOutArray);
        break;
    case REFORM_ROLE:
        Assign_Role(soldierList, pOutArray);
        break;
    }
}

void CAIFormation::Assign_Role(ZeroList<CCore *> &soldierList, unsigned short *pOutArray) {
    for (bool &assigned : _Assigned)
        assigned = false;
    int used = 0;
    for (int role = CAISoldier::ROLE_TEAMLEADER, i = 0; i < 4; --role, ++i) {
        CAISoldier *pSoldier = nullptr;
        for (auto *n = soldierList.GetFirst(); n; n = n->next) {
            pSoldier = n->info->GetAISoldier();
            if (pSoldier && pSoldier->_Role == role)
                break;
            pSoldier = nullptr;
        }
        if (!pSoldier)
            continue;
        int index = 0;
        for (auto *n = soldierList.GetFirst(); n; n = n->next, ++index) {
            if (n->info->GetAISoldier() == pSoldier) {
                pOutArray[index] = USAGEORDER[used];
                _Assigned[USAGEORDER[used]] = true;
                ++used;
                break;
            }
        }
    }
}

void CAIFormation::Assign_FarNear(const ZeroVector3 &targetPos, const ZeroVector3 &sourcePos, ZeroVector3 *posArray,
        unsigned short soldierCount, unsigned short *pOutArray) {
    // The place furthest from where the team comes goes to the man nearest to it.
    bool formationUsed[5] = {true, false, false, false, true};
    for (;;) {
        unsigned short furthestI = 0xffff;
        float furthestDist = -1e36f;
        ZeroVector3 furthest;
        for (unsigned short i = 0; i < soldierCount; ++i) {
            if (formationUsed[i])
                continue;
            const ZeroVector3 absForm = _Offsets[i] + targetPos;
            const float dist = (sourcePos - absForm).GetLengthSq();
            if (furthestDist < dist) {
                furthestDist = dist;
                furthest = absForm;
                furthestI = i;
            }
        }
        if (furthestI == 0xffff)
            return;
        const unsigned short nearestI = FindNearestUnassigned(_Assigned, posArray, soldierCount, furthest);
        if (nearestI == 0xffff)
            return;
        pOutArray[nearestI] = furthestI;
        _Assigned[nearestI] = true;
        formationUsed[furthestI] = true;
    }
}

void CAIFormation::Assign_NearNear(const ZeroVector3 &targetPos, const ZeroVector3 &sourcePos,
        ZeroVector3 *posArray, unsigned short soldierCount, unsigned short *pOutArray) {
    bool formationUsed[5] = {true, false, false, false, true};
    for (;;) {
        unsigned short closestI = 0xffff;
        float closestDist = 1e36f;
        ZeroVector3 closest;
        for (unsigned short i = 0; i < soldierCount; ++i) {
            if (formationUsed[i])
                continue;
            const ZeroVector3 absForm = _Offsets[i] + targetPos;
            const float dist = (targetPos - absForm).GetLengthSq();
            if (dist < closestDist) {
                closestDist = dist;
                closest = absForm;
                closestI = i;
            }
        }
        if (closestI == 0xffff)
            return;
        const unsigned short nearestI = FindNearestUnassigned(_Assigned, posArray, soldierCount, closest);
        if (nearestI == 0xffff)
            return;
        pOutArray[nearestI] = closestI;
        _Assigned[nearestI] = true;
        formationUsed[closestI] = true;
    }
}

void CAIFormation::Assign_OrdNear(const ZeroVector3 &targetPos, const ZeroVector3 &sourcePos, ZeroVector3 *posArray,
        unsigned short soldierCount, unsigned short *pOutArray) {
    for (unsigned short place = 1; place < 5; ++place) {
        const unsigned short nearestI =
                FindNearestUnassigned(_Assigned, posArray, soldierCount, _Offsets[place] + targetPos);
        if (nearestI == 0xffff)
            return;
        pOutArray[nearestI] = place;
        _Assigned[nearestI] = true;
    }
}

bool CAIFormation::OffsetOverlaps(ZeroVector3 &offset, int startIndex, int endIndex, bool bCheckLeader,
        float *pOverlapAllowed) {
    const float allowed = pOverlapAllowed ? *pOverlapAllowed : CAITuning::Get().FORMATION_LINEFORMATIONSPACING;
    for (int i = startIndex; i <= endIndex; ++i) {
        if (_Assigned[i]) {
            const ZeroVector3 d = offset - _Offsets[i];
            if (d.x * d.x + d.y * d.y + d.z * d.z < allowed * allowed - 0.001f)
                return true;
        }
    }
    return false;
}

unsigned short CAIFormation::GetRearFormationPos() {
    CAITeam *pTeam = _TeamHandle.GetAITeam();
    CAISoldier *pSquadLeader = pTeam->GetSquad()->_pLeader;
    if (pSquadLeader && pSquadLeader->GetTeam() == pTeam)
        return 4;
    int count = pTeam->_Soldiers.GetCount();
    for (CAIBuddyTeam *pBuddies : pTeam->_pBuddyTeams) {
        if (pBuddies)
            count += pBuddies->GetSoldierCount(false);
    }
    return static_cast<unsigned short>(4 - count);
}

bool CAIFormation::CalculateFacingAtEdge(ZeroVector3 &outFacing, const ZeroVector3 &inOffset,
        const ZeroVector3 &externalDir, const ZeroVector3 &internalDir, const ZeroVector3 &leaderPos,
        CAICellEdge *pEdge, unsigned short formationPos, bool bUseInternalDir) {
    const ZeroVector3 edgeNormal = pEdge->GetNormal();
    const ZeroVector3 edgeVector = (pEdge->_v2 - pEdge->_v1).GetNormalize();
    const float mag = inOffset.GetLength();
    // Where the man's place is, seen from the leader's.
    const ZeroVector3 toPlace = mag == 0.0f ? ZeroVector3(0.0f, 0.0f, 0.0f) : inOffset * (1.0f / mag);
    // Along the wall, to the side of the man's place.
    const ZeroVector3 along = edgeVector.Dot(toPlace) < 0.0f ? -edgeVector : edgeVector;
    const auto direction = [&](ZeroVector3 v) {
        const bool bAny = std::fabs(v.x) > FACINGEPSILON || std::fabs(v.y) > FACINGEPSILON ||
                std::fabs(v.z) > FACINGEPSILON;
        return bAny ? v.GetNormalize() : edgeNormal;
    };
    const auto rear = [&]() {
        CAITeam *pTeam = _TeamHandle.GetAITeam();
        return pTeam && pTeam->GetSoldierCount(false) > 1 && formationPos == GetRearFormationPos();
    };
    switch (_StandardType) {
    case CAIFormationManager::FILE_LEADERMIDDLE:
        if (bUseInternalDir || pEdge->IsLowerCover()) {
            outFacing = internalDir;
            return true;
        }
        outFacing = toPlace;
        if (formationPos == 1 || formationPos == 2)
            outFacing = direction(edgeNormal * 2.0f + along);
        else if (formationPos == 3)
            outFacing = externalDir;
        return true;
    case CAIFormationManager::FILE_LEADERFRONT: {
        if (bUseInternalDir && formationPos != 3) {
            outFacing = internalDir;
            return true;
        }
        outFacing = toPlace;
        if (formationPos == 0)
            outFacing = direction(along + edgeNormal * 2.0f);
        else if (formationPos == 1)
            outFacing = edgeNormal;
        else if (formationPos == 2)
            outFacing = direction(edgeNormal * 2.0f - along);
        else if (formationPos == 3)
            outFacing = externalDir;
        if (rear())
            outFacing = along;
        return true;
    }
    case CAIFormationManager::FILE_WINDOW: {
        if (bUseInternalDir) {
            outFacing = internalDir;
            return true;
        }
        outFacing = externalDir;
        const ZeroVector3 soldierPos = leaderPos + inOffset;
        CAICellmap &cellmap = CAICellmap::Get();
        if (cellmap.LineCellCollides(cellmap.GetCell(soldierPos, nullptr, 2.0f), &soldierPos, &leaderPos, nullptr,
                    nullptr, nullptr, false, nullptr, nullptr, nullptr, false))
            outFacing = edgeNormal;
        return true;
    }
    case CAIFormationManager::CORNERFIRE:
        switch (formationPos) {
        case 0:
            outFacing = bUseInternalDir ? internalDir : edgeNormal;
            break;
        case 1:
        case 4:
            if (bUseInternalDir) {
                outFacing = internalDir;
            } else {
                ZeroVector3 side = pEdge->GetEdgeVector();
                if (_bFlipped)
                    side = -side;
                if (formationPos == 4)
                    side = -side;
                outFacing = (side + edgeNormal).GetNormalize();
            }
            break;
        case 2:
        case 3:
            outFacing = -edgeNormal;
            break;
        }
        if (rear())
            outFacing = bUseInternalDir ? internalDir : -externalDir;
        return true;
    default:
        return false;
    }
}

float CAIFormation::CalculateLocalFitment(CAICellEdge *pEdge, ZeroVector3 CheckPos) {
    ZeroList<ZeroVector3> otherSpots;
    CAITeam *pTeam = _TeamHandle.GetAITeam();
    if (pTeam) {
        if (CAISquad *pSquad = pTeam->GetSquad())
            pSquad->GetDestinationList(otherSpots);
        CAISoldier *pLeader = static_cast<CAITeam *>(pTeam->GetRoot())->GetLeader();
        CAISquad *pOwnSquad = pLeader ? CAIManager::Get().GetSquad(pLeader->_pCore->_cFaction) : nullptr;
        CCore *cores[128];
        const int count = pOwnSquad ? pOwnSquad->GetCoreList(cores, 128) : 0;
        for (int i = 0; i < count; ++i) {
            CAISoldier *pSoldier = cores[i]->GetAISoldier();
            if (pSoldier && !pSoldier->_bStompable && pSoldier->GetTeam() != pTeam) {
                const ZeroVector3 feet = pSoldier->GetFeetPos();
                otherSpots.Prepend(feet);
            }
        }
    }
    const float clearance = CAITuning::Get().FORMATION_LINEFORMATIONSPACING - 0.05f;
    float fitment = 0.0f;
    bool bGood;
    do {
        bGood = true;
        for (auto *n = otherSpots.GetFirst(); n; n = n->next) {
            if (CAISoldier::CloseToPoint(n->info, CheckPos + pEdge->GetNormal() * fitment, clearance)) {
                fitment += 0.1f;
                bGood = false;
            }
        }
    } while (!bGood);
    return fitment;
}

bool CAIFormation::ValidEdgeFitting(CAICellEdge *pEdge, ZeroVector3 &pos, bool hiV,
        ZeroList<CAICellEdge *> &ignoreList, ZeroVector3 &lastValidPos, CAICellEdge **ppOutJumpEdge,
        bool &outSqueeze) {
    outSqueeze = false;
    *ppOutJumpEdge = nullptr;
    CAICellmap &cellmap = CAICellmap::Get();
    CAICell *pCell = cellmap.GetCell(pos, nullptr, 2.0f);
    if (!pCell) {
        ZeroVector3 pointOnEdge = pEdge->ClosestPoint(pos) + pEdge->GetNormal() * 0.05f;
        const ZeroVector3 *pFrom = &pointOnEdge;
        pCell = cellmap.GetCell(pointOnEdge, nullptr, 2.0f);
        if (!pCell) {
            pFrom = &lastValidPos;
            pCell = cellmap.GetCell(lastValidPos, nullptr, 2.0f);
        }
        if (cellmap.LineCellCollides(pCell, pFrom, &pos, nullptr, nullptr, ppOutJumpEdge, false, nullptr, nullptr,
                    nullptr, false)) {
            for (auto *n = ignoreList.GetFirst(); n; n = n->next) {
                if (n->info == *ppOutJumpEdge) {
                    *ppOutJumpEdge = cellmap.FindSharedClosedEdge(pEdge->GetParentCell(nullptr), pEdge, hiV, nullptr,
                            nullptr);
                    break;
                }
            }
        }
        return false;
    }
    CAICellEdge *pNearest = pCell->FindNearestEdge(pos, false, nullptr, nullptr, true);
    if (pNearest && pNearest != pEdge && pNearest->GetParentCell(nullptr) != pEdge->GetParentCell(nullptr)) {
        const ZeroVector3 along = pEdge->GetEdgeVector();
        const ZeroVector3 dir = hiV ? along : -along;
        if (dir.Dot(pNearest->GetNormal()) < 0.0f &&
                CAITuning::Get().FORMATION_LINEFORMATIONSPACING >
                        pNearest->Distance(hiV ? pEdge->_v2 : pEdge->_v1, nullptr)) {
            *ppOutJumpEdge = pNearest;
            return false;
        }
        outSqueeze = true;
    }
    return true;
}

bool CAIFormation::FitToEdge(CAICellEdge *pEdge, const ZeroVector3 &leaderPos, const ZeroVector3 &externalDir,
        const ZeroVector3 &internalDir, float fitmentDist, unsigned short startIndex, unsigned short endIndex,
        bool bHaveLeader, bool bUseInternalDir, bool bAllowLocalFitment) {
    CAICellmap &cellmap = CAICellmap::Get();
    const CAITuning &tuning = CAITuning::Get();
    const float spacing = tuning.FORMATION_LINEFORMATIONSPACING;
    if (!pEdge)
        return false;  // the original reads through the null pointer
    ZeroVector3 lastValidPos = leaderPos;
    _Origin = leaderPos;
    for (int i = startIndex; i <= endIndex; ++i)
        _Assigned[i] = false;
    const int offsetCount = endIndex - startIndex + 1;
    // A place of the pattern turned to the outer direction.
    const auto turned = [&](int index) {
        const ZeroVector3 &pattern = CAIFormationManager::Get()._offsetPatterns[_StandardType][index];
        return ZeroVector3(pattern.x * externalDir.z + pattern.z * externalDir.x, 0.0f,
                pattern.z * externalDir.z - pattern.x * externalDir.x);
    };
    unsigned short smallestI = 0;
    for (int j = 0; j < offsetCount; ++j) {
        float smallestD = 1e36f;
        for (unsigned short i = 0; i < offsetCount; ++i) {
            const float d = turned(startIndex + i).GetLengthXZ();
            // (without the start index: the original's slip)
            if (d < smallestD && !_Assigned[i]) {
                smallestD = d;
                smallestI = i;
            }
        }
        const unsigned short place = static_cast<unsigned short>(startIndex + smallestI);
        ZeroVector3 offset = turned(place);
        CAICellEdge *pCurEdge = pEdge;
        ZeroVector3 startPosOnEdge;
        if (!cellmap.GetEdgeDataNearPoint(leaderPos, nullptr, pCurEdge->GetParentCell(nullptr), nullptr, nullptr,
                    nullptr, nullptr, nullptr, nullptr, nullptr, &startPosOnEdge))
            return false;
        ZeroList<CAICellEdge *> edgeHistory;
        edgeHistory.Prepend(pCurEdge);
        bool toHiV = (pCurEdge->_v2 - pCurEdge->_v1).GetNormalize().Dot(offset) > 0.0f;
        const float offsetMag = offset.GetLengthXZ() * spacing;
        if (offsetMag == 0.0f) {
            // The leader himself: as near as the wall and the men already there allow.
            CAITeam *pTeam = _TeamHandle.GetAITeam();
            CAISoldier *pSoldier = pTeam ? pTeam->FindSoldierByFormationPos(place) : nullptr;
            const bool bFit = bAllowLocalFitment && !(pSoldier && pSoldier->_bForcePosition);
            const ZeroVector3 normal = pCurEdge->GetNormal();
            const float fitment =
                    bFit ? CalculateLocalFitment(pCurEdge, startPosOnEdge + normal * fitmentDist) : 0.0f;
            ZeroVector3 pos = startPosOnEdge + normal * (fitment + fitmentDist);
            pos.y = leaderPos.y;
            CAISoldier *pLeader = pTeam ? pTeam->GetLeader() : nullptr;
            if (pLeader && !pLeader->PointReachable(pos, leaderPos, false, nullptr, nullptr,
                                   tuning.FORMATION_EDGESELECTIONSNAPDISTANCE - 0.1f, false, true, false, spacing,
                                   true))
                pos = leaderPos;
            _Offsets[place] = pos - leaderPos;
            CalculateFacingAtEdge(_Facings[place], offset, externalDir, internalDir, leaderPos, pCurEdge, place,
                    bUseInternalDir);
            _Assigned[smallestI] = true;
            continue;
        }
        float shiftLevel = 0.0f, pedometer = 0.0f;
        bool bDone = false;
        for (int oloops = 1; !bDone; ++oloops) {
            if (oloops > 100)
                return false;
            // How much of this wall is left on the way, up to its next corner.
            const ZeroVector3 otherEnd = toHiV ? pCurEdge->_v2 : pCurEdge->_v1;
            const float remaining = (startPosOnEdge - otherEnd).GetLength();
            CAICellEdge *pShared = cellmap.FindSharedClosedEdge(pCurEdge->GetParentCell(nullptr), pCurEdge, toHiV,
                    nullptr, nullptr);
            if (!pShared)
                return false;  // the original reads through the null pointer
            ZeroVector3 along(pCurEdge->_v2.x - pCurEdge->_v1.x, 0.0f, pCurEdge->_v2.z - pCurEdge->_v1.z);
            ZeroVector3 sharedBack(pShared->_v1.x - pShared->_v2.x, 0.0f, pShared->_v1.z - pShared->_v2.z);
            float angle = CCWVectorAngleDiff(along, sharedBack);
            if (!toHiV)
                angle = 6.2831855f - angle;
            const float extraRoom = Zero_tan(angle * 0.5f - 1.5707964f) * fitmentDist;
            const float lengthAvail = remaining + extraRoom;
            bool bNeedDynamicJump = false;
            CAICellEdge *pDynamicJumpEdge = nullptr;
            ZeroVector3 pos;
            for (int iloops = 1;; ++iloops) {
                if (iloops > 100)
                    return false;
                if (bNeedDynamicJump) {
                    if (!pDynamicJumpEdge)
                        return false;
                    pCurEdge = pDynamicJumpEdge;
                    edgeHistory.Prepend(pCurEdge);
                    startPosOnEdge = toHiV ? pCurEdge->_v1 : pCurEdge->_v2;
                    ZeroVector3 closest;
                    ZeroPointRayDistance(ZeroVector3(pos.x, pCurEdge->_pParentCell->GetPlane(), pos.z),
                            pCurEdge->_v1, pCurEdge->_v2, closest);
                    shiftLevel = (startPosOnEdge - closest).GetLength();
                    pedometer = (pos - leaderPos).GetLength();
                    break;
                }
                if (shiftLevel > lengthAvail) {
                    // Around the corner.
                    pCurEdge = pShared;
                    edgeHistory.Prepend(pCurEdge);
                    shiftLevel = 0.0f - extraRoom;
                    pedometer += extraRoom > 0.0f ? extraRoom : 0.0f - extraRoom;
                    startPosOnEdge = otherEnd;
                    toHiV = startPosOnEdge == pCurEdge->_v1;
                    break;
                }
                const ZeroVector3 normal = pCurEdge->GetNormal();
                const ZeroVector3 forward = pCurEdge->GetEdgeVector();
                const ZeroVector3 posOnEdge = startPosOnEdge + (toHiV ? forward : -forward) * shiftLevel;
                const float fitment = bAllowLocalFitment
                        ? CalculateLocalFitment(pCurEdge, posOnEdge + normal * fitmentDist)
                        : 0.0f;
                pos = posOnEdge + normal * (fitment + fitmentDist);
                pos.y = leaderPos.y;
                offset = pos - leaderPos;
                bool bSqueezed = false;
                if (!ValidEdgeFitting(pCurEdge, pos, toHiV, edgeHistory, lastValidPos, &pDynamicJumpEdge,
                            bSqueezed)) {
                    bNeedDynamicJump = true;
                    continue;
                }
                bool bOverlaps = false;
                for (int k = startIndex; k <= endIndex && !bOverlaps; ++k) {
                    if (_Assigned[k]) {
                        const ZeroVector3 d = offset - _Offsets[k];
                        bOverlaps = spacing * spacing - 0.001f > d.x * d.x + d.z * d.z + d.y * d.y;
                    }
                }
                if (bOverlaps || offsetMag > pedometer || bSqueezed) {
                    shiftLevel += tuning.FORMATION_POSSEARCHRESOLUTION;
                    pedometer += tuning.FORMATION_POSSEARCHRESOLUTION;
                    continue;
                }
                _Offsets[place] = offset;
                CalculateFacingAtEdge(_Facings[place], offset, externalDir, internalDir, leaderPos, pCurEdge, place,
                        bUseInternalDir);
                _Assigned[smallestI] = true;
                lastValidPos = pos;
                bDone = true;
                break;
            }
        }
    }
    return true;
}

void CAIFormation::FitToLanding(CAICellEdge *pStairEdge, const ZeroVector3 &Target) {
    _Origin = Target;
    const ZeroVector3 along = Normalize(pStairEdge->_v2 - pStairEdge->_v1);
    const ZeroVector3 normal = pStairEdge->GetNormal();
    _Facings[0] = along;
    _Facings[1] = -along;
    _Facings[2] = Normalize(normal + along);
    _Facings[3] = Normalize(normal - along);
    CAICellmap &cellmap = CAICellmap::Get();
    for (int i = 0; i < 5; ++i) {
        const ZeroVector3 dest = _Offsets[i] + Target;
        const ZeroVector3 vDst = _Facings[i] + dest;
        if (cellmap.LineCellCollides(cellmap.GetCell(dest, nullptr, 2.0f), &dest, &vDst, nullptr, nullptr, nullptr,
                    false, nullptr, nullptr, nullptr, false))
            _Facings[i] = normal;
    }
}

bool CAIFormation::PositionTaken(ZeroList<ZeroVector3> &kVectors, const ZeroVector3 &vCheck, float fEpsilon) {
    for (auto *n = kVectors.GetFirst(); n; n = n->next) {
        if (std::fabs(n->info.x - vCheck.x) <= fEpsilon && std::fabs(n->info.z - vCheck.z) <= fEpsilon)
            return true;
    }
    return false;
}

void CAIFormation::FitToRoom(ZeroVector3 &Target) {
    CAIRoom *pRoom = CAIRoomManager::Get().FindRoom(CAICellmap::Get().GetCell(Target, nullptr, 2.0f));
    CAITeam *pTeam = _TeamHandle.GetAITeam();
    _Origin = Target;
    if (!pRoom)
        return;  // the original reads through the null pointer
    pRoom->FindPosition(_Origin, nullptr);
    CAISquad *pSquad = pTeam->GetSquad();
    ZeroList<CAICellEdge *> kEdges, kSorted;
    pRoom->GetWindowsAndPortals(kEdges);
    for (auto *n = kEdges.GetFirst(); n; n = n->next) {
        CAICellEdge *pEdge = n->info;
        ZeroVector3 closest;
        ZeroPointRayDistance(ZeroVector3(_Origin.x, pEdge->_pParentCell->GetPlane(), _Origin.z), pEdge->_v1,
                pEdge->_v2, closest);
        float rating = closest.DistanceXZ(_Origin);
        if (pEdge->IsWindow()) {
            rating *= 0.001f;
            const ZeroVector3 kPos = (pEdge->_v1 + pEdge->_v2) * 0.5f +
                    pEdge->GetNormal() * CAITuning::Get().FORMATION_EDGESELECTIONSNAPDISTANCE;
            if (pSquad->LocationTaken(nullptr, kPos) || pSquad->DestinationTaken(nullptr, kPos, -1.0f))
                continue;
        }
        pEdge->_Rating = rating;
        kSorted.InsertSortedFunc(pEdge, [](CAICellEdge *const &a, CAICellEdge *const &b) {
            return a->_Rating > b->_Rating;
        });
    }
    for (bool &assigned : _Assigned)
        assigned = false;
    int used = 0;
    for (auto *n = kSorted.GetFirst(); n && used != 5; n = n->next) {
        CAICellEdge *pEdge = n->info;
        CAIRoomPosition *pPosition = pRoom->FindPosition(pEdge);
        if (!pPosition)
            continue;
        for (auto *p = pPosition->_Pos.GetFirst(); p; p = p->next) {
            const ZeroVector3 kPos = p->info;
            if (pSquad->LocationTaken(nullptr, kPos) || pSquad->DestinationTaken(nullptr, kPos, -1.0f))
                continue;
            const int index = USAGEORDER[used++];
            _Assigned[index] = true;
            _Offsets[index] = kPos - _Origin;
            _Facings[index] = pEdge->IsWindow() ? -pEdge->GetNormal() : pEdge->GetNormal();
            break;
        }
    }
}

bool CAIFormation::FitToCoverZone(CAICellEdge *pEdge, CCoverZone *pZone, ZeroVector3 &Target,
        ZeroVector3 &ExternalDir, ZeroVector3 &InternalDir, bool bUseInternalDir, bool bAllowLocalFitment) {
    if (!pEdge->IsLowerCover())
        return false;
    CAICellEdge *pNearEdge = nullptr;
    if (!CAICellmap::Get().GetEdgeDataNearPoint(Target, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                &pNearEdge, nullptr, nullptr, nullptr) ||
            !pNearEdge || !pNearEdge->_pCoverZone || !pNearEdge->_pCoverZone->ContainsPoint(Target, nullptr, 0.0f))
        return false;
    _Origin = Target;
    float lineSpacing = CAITuning::Get().FORMATION_LINEFORMATIONSPACING;
    const ZeroVector3 cover = pZone->GetVector();
    const ZeroVector3 coverNormal = ZeroVector3(0.0f - cover.z, 0.0f, cover.x) * lineSpacing;
    // Too short for all of them beside each other: closer together, and all to one side.
    bool bSquish = false;
    if ((pZone->_v1 - pZone->_v2).GetLength() < lineSpacing * 3.0f) {
        _Origin -= cover * lineSpacing * 0.5f;
        bSquish = true;
    }
    float *pAllowed = bSquish ? &lineSpacing : nullptr;
    _Offsets[3] = coverNormal * (bAllowLocalFitment ? CalculateLocalFitment(pEdge, _Origin) : 0.0f);
    _Assigned[3] = true;
    Target = _Origin;
    for (int i = 4; i >= 0; --i) {
        if (i == 3)
            continue;
        const float mag = _Offsets[i].GetLength() * lineSpacing;
        const ZeroVector3 incrOffset = bSquish || _Offsets[i].Dot(cover) > 0.0f ? cover : -cover;
        ZeroVector3 tryOffset = incrOffset * mag;
        _Offsets[i] = tryOffset;
        tryOffset += coverNormal * (bAllowLocalFitment ? CalculateLocalFitment(pEdge, _Origin + tryOffset) : 0.0f);
        const auto overlaps = [&]() {
            return OffsetOverlaps(tryOffset, i + 1, 3, false, pAllowed) ||
                    OffsetOverlaps(tryOffset, 3, 3, false, pAllowed);
        };
        if (!pZone->ContainsPoint(_Origin + tryOffset, nullptr, 0.0f) || overlaps()) {
            float allowedDist = CAITuning::Get().FORMATION_LINEFORMATIONSPACING * 0.5f - 0.05f;
            float incr = 0.0f;
            bool bReachable;
            do {
                tryOffset = incrOffset * incr + coverNormal;
                const ZeroVector3 checkPos = _Origin + tryOffset;
                incr += 0.1f;
                if (incr > 3.0f)
                    return false;
                bReachable = PointReachable(_Origin, checkPos, static_cast<unsigned short>(i), false, nullptr,
                        &allowedDist);
                tryOffset += coverNormal * (bAllowLocalFitment ? CalculateLocalFitment(pEdge, checkPos) : 0.0f);
            } while (overlaps() || !bReachable);
        }
        _Offsets[i] = tryOffset * (bSquish ? 0.875f : 1.0f);
        CalculateFacingAtEdge(_Facings[i], _Offsets[i], ExternalDir, InternalDir, _Origin, pEdge,
                static_cast<unsigned short>(i), bUseInternalDir);
        _Assigned[i] = true;
    }
    return true;
}

bool CAIFormation::PointReachable(const ZeroVector3 &Point, const ZeroVector3 &Target, unsigned short curIndex,
        bool bOverlapCheck, ZeroList<ZeroVector3> *pTakenList, float *pAllowedEdgeDist) {
    CAICellmap &cellmap = CAICellmap::Get();
    const CAITuning &tuning = CAITuning::Get();
    CAICell *pCell = cellmap.GetCell(Point, nullptr, 2.0f);
    if (!pCell || pCell->IsBlocked())
        return false;
    const float distAllowed = pAllowedEdgeDist ? *pAllowedEdgeDist : tuning.FORMATION_EDGESELECTIONSNAPDISTANCE;
    float dToEdge = 0.0f;
    if (cellmap.GetEdgeDataNearPoint(Point, nullptr, pCell, nullptr, nullptr, nullptr, &dToEdge, nullptr, nullptr,
                nullptr, nullptr) &&
            distAllowed > dToEdge)
        return false;
    CAICell *pTargetCell = cellmap.GetCell(Target, nullptr, 2.0f);
    if (!pTargetCell || pTargetCell->IsIndoor() != pCell->IsIndoor())
        return false;
    CAITeam *pTeam = _TeamHandle.GetAITeam();
    CAISoldier *pLeader = pTeam ? pTeam->GetLeader() : nullptr;
    if (cellmap.LineCellCollides(pCell, &Point, &Target, nullptr, nullptr, nullptr, false, nullptr, nullptr,
                pLeader ? pLeader->_pCore : nullptr, false))
        return false;
    const float clearance = tuning.FORMATION_LINEFORMATIONSPACING - 0.05f;
    if (bOverlapCheck) {
        for (int i = 0; i < 5; ++i) {
            if (i != curIndex && Distance(Point, _Offsets[i] + Target) < clearance)
                return false;
        }
    }
    if (pTakenList) {
        for (auto *n = pTakenList->GetFirst(); n; n = n->next) {
            if (Distance(Point, n->info) < clearance)
                return false;
        }
    }
    return true;
}

void CAIFormation::SwapPositions(unsigned short a, unsigned short b) {
    std::swap(_Offsets[a], _Offsets[b]);
    std::swap(_Facings[a], _Facings[b]);
}

void CAIFormation::Refit(CAITeamHandle kTeamHandle) {
    ZeroVector3 points[5];
    int count = 0;
    CAIManager::Get()._LiveFormation.Extract(kTeamHandle, _Origin, points, count);
    for (int i = 0; i < 5; ++i) {
        _Included[i] = i < count;
        _Offsets[i] = _Included[i] ? points[i] - _Origin : ZeroVector3(0.0f, 0.0f, 0.0f);
    }
}

void CAIFormation::SetupFromTeam(CAITeamHandle kTeamHandle) {
    CAITeam *pTeam = kTeamHandle.GetAITeam();
    const ZeroVector3 dir = pTeam->_LastFormationDir;
    Setup(kTeamHandle, CAIFormationManager::CUSTOM, dir, dir, false, false);
    _Origin = pTeam->GetLeader()->GetFeetPos();
    for (unsigned short i = 0; i < 5; ++i) {
        _Offsets[i] = ZeroVector3(0.0f, 0.0f, 0.0f);
        _Facings[i] = ZeroVector3(1.0f, 0.0f, 0.0f);
        _Included[i] = false;
        if (CAISoldier *pSoldier = pTeam->FindSoldierByFormationPos(i)) {
            const ZeroVector3 feet = pSoldier->GetFeetPos();
            _Offsets[i] = feet - _Origin;
            _Facings[i] = pSoldier->GetStopFacing();
            _Included[i] = true;
        }
    }
}

CAIFormationCache *CAIFormation::SetupAndFitToPoint(CAITeamHandle kTeamHandle, ZeroVector3 *pDir,
        const ZeroVector3 &Target, CAICellmap::TPosCode *pPosCode, CAICellEdge *pEdge, bool bVirtual) {
    CAICellmap &cellmap = CAICellmap::Get();
    const float snap = CAITuning::Get().FORMATION_EDGESELECTIONSNAPDISTANCE;
    ZeroVector3 Dir;
    if (pDir) {
        Dir = *pDir;
    } else {
        // Without a wall near by the point itself stays in as the direction, as in the original.
        Dir = Target;
        ZeroVector3 *pNearestCorner = nullptr;
        CAICellEdge *pNearEdge = nullptr;
        CAICellmap::TPosCode nearCode = CAICellmap::POS_OPEN;
        CAITeam *pTeam = kTeamHandle.GetAITeam();
        if (cellmap.GetEdgeDataNearPoint(Target, nullptr, nullptr, nullptr, &pNearestCorner, nullptr, nullptr,
                    &pNearEdge, &nearCode, nullptr, nullptr))
            pTeam->CalcDirAtLoc(Dir, Dir, pNearestCorner, pNearEdge, nearCode, Target);
    }
    if (bVirtual && cacheFitToPoint.IsCacheHit(Target, Dir, kTeamHandle, CAIFormationManager::NONE)) {
        *this = cacheFitToPoint._LastResult;
        return &cacheFitToPoint;
    }
    CAICellmap::TPosCode posCode = CAICellmap::POS_OPEN;
    CAICellEdge *pDestEdge = nullptr;
    if (pPosCode) {
        posCode = *pPosCode;
    } else if (!cellmap.GetEdgeDataNearPoint(Target, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &pDestEdge,
                       &posCode, nullptr, nullptr)) {
        posCode = CAICellmap::POS_OPEN;
        pDestEdge = nullptr;
    }
    if (pEdge)
        pDestEdge = pEdge;
    Setup(kTeamHandle, CAIFormationManager::Get().ChooseFormationType(posCode), Dir, Dir, bVirtual, false);
    switch (posCode) {
    case CAICellmap::POS_WALL:
    case CAICellmap::POS_CORNER:
    case CAICellmap::POS_DOOR:
    case CAICellmap::POS_CUBBY:
        FitToEdge(pDestEdge, Target, Dir, Dir, snap, 0, 4, false, false, true);
        break;
    case CAICellmap::POS_OPEN:
        FitToTerrain(Dir, Target);
        break;
    case CAICellmap::POS_WINDOW:
        FitToWindow(pDestEdge, Target, Dir, Dir, snap, true);
        break;
    case CAICellmap::POS_STAIRS:
        FitToLanding(pDestEdge, Target);
        break;
    default:
        break;
    }
    if (bVirtual)
        cacheFitToPoint.SetCache(this, Target, Dir, kTeamHandle);
    return nullptr;
}

void CAIFormation::FitToCornerFire(CAICellEdge *pCoverEdge, ZeroVector3 &Target, ZeroVector3 &ExternalDir,
        ZeroVector3 &InternalDir, float FitmentDist, bool bUseInternalDir, bool bAllowLocalFitment) {
    const ZeroVector3 OffsetCache2 = _Offsets[2], OffsetCache3 = _Offsets[3];
    FitToEdge(pCoverEdge, Target, ExternalDir, InternalDir, FitmentDist, 0, 4, false, bUseInternalDir,
            bAllowLocalFitment);
    _Offsets[2] = OffsetCache2;
    _Offsets[3] = OffsetCache3;
    CAITeam *pTeam = _TeamHandle.GetAITeam();
    if (!pTeam)
        return;
    CAISquad *pSquad = pTeam->GetSquad();
    for (unsigned short i = 2; i < 4; ++i) {
        CAISoldier *pSoldier = pTeam->FindSoldierByFormationPos(i);
        const ZeroVector3 vMyPos = _Origin + _Offsets[i];
        if (pSquad->LocationTaken(pSoldier, vMyPos) || pSquad->DestinationTaken(pSoldier, vMyPos, -1.0f)) {
            const ZeroVector3 behind = _Offsets[i - 2] + _Facings[3].GetNormalize() * -0.8f;
            if (PointReachable(Target, _Origin + behind, i, true, nullptr, nullptr))
                _Offsets[i] = behind;
            _bCornerFireFail = 1;
        }
    }
}

CAIFormationCache *CAIFormation::FitToCorner(CAICellEdge *pCoverEdge, ZeroVector3 &Target, ZeroVector3 &ExternalDir,
        ZeroVector3 &InternalDir, float FitmentDist, bool bUseInternalDir, bool bAllowLocalFitment) {
    if (_bVirtual && cacheFitToCorner.IsCacheHit(Target, ExternalDir, _TeamHandle, _StandardType)) {
        *this = cacheFitToCorner._LastResult;
        return &cacheFitToCorner;
    }
    FitToEdge(pCoverEdge, Target, ExternalDir, InternalDir, FitmentDist, 0, 4, false, bUseInternalDir,
            bAllowLocalFitment);
    const ZeroVector3 vCheckPos = _Offsets[3] + _Origin;
    if (pCoverEdge->ClosestPoint(vCheckPos).DistanceXZ(vCheckPos) > 2.0f) {
        // He ended around the next corner: behind the second man instead.
        const ZeroVector3 behind =
                _Offsets[1] + pCoverEdge->GetNormal() * CAITuning::Get().FORMATION_LINEFORMATIONSPACING;
        if (PointReachable(Target, _Origin + behind, 3, true, nullptr, nullptr))
            _Offsets[3] = behind;
        _bCornerFireFail = 1;
    }
    if (_bVirtual)
        cacheFitToCorner.SetCache(this, Target, ExternalDir, _TeamHandle);
    return nullptr;
}

CAIFormationCache *CAIFormation::FitToWindow(CAICellEdge *pCoverEdge, const ZeroVector3 &Target,
        const ZeroVector3 &ExternalDir, const ZeroVector3 &InternalDir, float FitmentDist, bool bUseInternalDir) {
    if (_bVirtual && cacheFitToWindow.IsCacheHit(Target, ExternalDir, _TeamHandle, _StandardType)) {
        *this = cacheFitToWindow._LastResult;
        return &cacheFitToWindow;
    }
    CAICellmap &cellmap = CAICellmap::Get();
    const float snap = CAITuning::Get().FORMATION_EDGESELECTIONSNAPDISTANCE;
    // The walls on both sides of the window.
    CAICellEdge *pLow = cellmap.FindSharedClosedEdge(pCoverEdge->GetParentCell(nullptr), pCoverEdge, false, nullptr,
            nullptr);
    CAICellEdge *pHigh = cellmap.FindSharedClosedEdge(pCoverEdge->GetParentCell(nullptr), pCoverEdge, true, nullptr,
            nullptr);
    const ZeroVector3 vLowTarget = pCoverEdge->_v1 + pCoverEdge->GetNormal() * snap;
    const ZeroVector3 vHighTarget = pCoverEdge->_v2 + pCoverEdge->GetNormal() * snap;
    FitToEdge(pLow, vLowTarget, ExternalDir, InternalDir, FitmentDist, 2, 2, false, bUseInternalDir, true);
    FitToEdge(pHigh, vHighTarget, ExternalDir, InternalDir, FitmentDist, 0, 1, false, bUseInternalDir, true);
    _Offsets[3] = ZeroVector3(0.0f, 0.0f, 0.0f);
    _Facings[3] = -_Facings[3];
    _Origin = Target;
    CAITeam *pTeam = _TeamHandle.GetAITeam();
    CAISquad *pSquad = pTeam ? pTeam->GetSquad() : nullptr;
    if (CAISoldier *pSoldier = pSquad ? pTeam->FindSoldierByFormationPos(3) : nullptr) {
        for (;;) {
            const ZeroVector3 checkPos = _Offsets[3] + Target;
            if (!pSquad->LocationTaken(pSoldier, checkPos) && !pSquad->DestinationTaken(pSoldier, checkPos, -1.0f))
                break;
            _Offsets[3] -= _Facings[3] * 0.1f;
        }
    }
    _Offsets[2] = vLowTarget + _Offsets[2] - Target;
    for (int i = 0; i < 2; ++i)
        _Offsets[i] = _Offsets[i] + vHighTarget - Target;
    if (_bVirtual)
        cacheFitToWindow.SetCache(this, Target, ExternalDir, _TeamHandle);
    return nullptr;
}

CAIFormationCache *CAIFormation::FitToTerrain(ZeroVector3 &FinalDir, const ZeroVector3 &Target) {
    if (_bVirtual && cacheFitToTerrain.IsCacheHit(Target, FinalDir, _TeamHandle, _StandardType)) {
        *this = cacheFitToTerrain._LastResult;
        return &cacheFitToTerrain;
    }
    _Origin = Target;
    CAITeam *pTeam = _TeamHandle.GetAITeam();
    CAISquad *pSquad = pTeam->GetSquad();
    for (unsigned short n = 0; n < 5; ++n) {
        CAISoldier *pSoldier = pTeam->FindSoldierByRole(static_cast<CAISoldier::TRole>(n + 1), true);
        const auto isFree = [&](const ZeroVector3 &dest) {
            return PointReachable(dest, Target, n, true, nullptr, nullptr) &&
                    !pSquad->DestinationTaken(pSoldier, dest, -1.0f) && !pSquad->LocationTaken(pSoldier, dest);
        };
        if (isFree(Target + _Offsets[n]))
            continue;
        // Around the leader until there is room.
        for (float a = -0.05f; a > -6.2831855f; a -= 0.05f) {
            const ZeroVector3 &o = _Offsets[n];
            const float x = o.GetLength() < 0.1f ? CAITuning::Get().FORMATION_LINEFORMATIONSPACING + o.x : o.x;
            const float s = Zero_sin(a), c = Zero_cos(a);
            const ZeroVector3 dest = Target + ZeroVector3(s * o.z + c * x, o.y, c * o.z - s * x);
            if (isFree(dest)) {
                _Offsets[n] = dest - Target;
                break;
            }
        }
    }
    if (_bVirtual)
        cacheFitToTerrain.SetCache(this, Target, FinalDir, _TeamHandle);
    return nullptr;
}

CAIFormationCache *CAIFormation::FitToStretcher(ZeroVector3 &Target, ZeroVector3 &TravelDir,
        unsigned short carryPosA, unsigned short carryPosB) {
    return nullptr;
}

CAIFormationCache *CAIFormation::FitToBody(const ZeroVector3 &FinalDir, const ZeroVector3 &Target,
        ZeroList<ZeroVector3> *pTakenList) {
    if (_bVirtual && cacheFitToBody.IsCacheHit(Target, FinalDir, _TeamHandle, _StandardType)) {
        *this = cacheFitToBody._LastResult;
        return &cacheFitToBody;
    }
    _Origin = Target;
    float fDist = CAITuning::Get().FORMATION_EDGESELECTIONSNAPDISTANCE;
    for (unsigned short n = 0; n < 5; ++n) {
        if (!_Included[n])
            continue;
        if (!PointReachable(Target, _Offsets[n] + Target, n, true, pTakenList, &fDist)) {
            // Around the body in growing circles.
            const ZeroVector3 dir = _Offsets[n].GetNormalize();
            bool bFound = false;
            for (float d = 1.0f; !bFound && d < 5.0f; d += 0.2f) {
                const ZeroVector3 o = dir * d;
                for (float a = -0.1f; a > -6.2831855f; a -= 0.1f) {
                    const float s = Zero_sin(a), c = Zero_cos(a);
                    const ZeroVector3 dest = Target + ZeroVector3(c * o.x + s * o.z, o.y, c * o.z - s * o.x);
                    if (PointReachable(Target, dest, n, true, pTakenList, &fDist)) {
                        _Offsets[n] = dest - Target;
                        bFound = true;
                        break;
                    }
                }
            }
            CAITeam *pTeam = _TeamHandle.GetAITeam();
            if (!bFound && !_bVirtual && pTeam) {
                if (CAISoldier *pSoldier = pTeam->FindSoldierByFormationPos(n)) {
                    const ZeroVector3 feet = pSoldier->GetFeetPos();
                    _Offsets[n] = feet - Target;
                }
            }
        }
        _Facings[n] = _Offsets[n].GetNormalizeXZ();
        if (n == (_bFlipped ? 2 : 3))
            _Facings[n] = -_Facings[n];
    }
    if (_bVirtual)
        cacheFitToBody.SetCache(this, Target, FinalDir, _TeamHandle);
    return nullptr;
}

void CAIFormation::GetLinearArray(ZeroVector3 &origin, ZeroVector3 *outArray, int *outRoles, int &outCount) {
    outCount = 0;
    const ZeroVector3 trueOrigin(_Origin.x, origin.y, _Origin.z);
    for (unsigned short i = 0; i < 5; ++i) {
        if (!_Assigned[i] || !_Included[i])
            continue;
        outArray[outCount] = _Offsets[i] + trueOrigin;
        CAISoldier *pSoldier = _TeamHandle.GetAITeam()->FindSoldierByFormationPos(i);
        outRoles[outCount] = pSoldier ? pSoldier->_Role : CAISoldier::ROLE_NONE;
        ++outCount;
    }
}

bool CAIFormation::DeviateOffset(unsigned short inOffset, ZeroVector3 &formationTarget) {
    static const ZeroVector3 deviations[4] = {ZeroVector3(1.0f, 0.0f, 0.0f), ZeroVector3(-1.0f, 0.0f, 0.0f),
            ZeroVector3(0.0f, 0.0f, 1.0f), ZeroVector3(0.0f, 0.0f, -1.0f)};
    const CAITuning &tuning = CAITuning::Get();
    CAICellmap &cellmap = CAICellmap::Get();
    ZeroList<CCore *> coreList;
    CAISoldier *pLeader = static_cast<CAITeam *>(_TeamHandle.GetAITeam()->GetRoot())->GetLeader();
    if (CAISquad *pSquad = pLeader ? CAIManager::Get().GetSquad(pLeader->_pCore->_cFaction) : nullptr)
        pSquad->GetCoreList(coreList);
    ZeroList<ZeroVector3> invalidPositions;
    for (auto *n = coreList.GetFirst(); n; n = n->next) {
        if (CAISoldier *pSoldier = n->info->GetAISoldier()) {
            const ZeroVector3 feet = pSoldier->GetFeetPos();
            invalidPositions.Prepend(feet);
        }
    }
    for (unsigned short i = 0; i < 5; ++i) {
        if (i != inOffset)
            invalidPositions.Prepend(_Offsets[i] + formationTarget);
    }
    for (const ZeroVector3 &deviation : deviations) {
        const ZeroVector3 check = deviation + _Offsets[inOffset] + formationTarget;
        bool bTaken = false;
        for (auto *n = invalidPositions.GetFirst(); n && !bTaken; n = n->next)
            bTaken = CAISoldier::CloseToPoint(check, n->info, tuning.FORMATION_LINEFORMATIONSPACING - 0.1f);
        if (bTaken)
            continue;
        CAICell *pCell = cellmap.GetCell(check, nullptr, 2.0f);
        if (!pCell || pCell->_EdgeArray.GetCount() == 0)
            continue;
        float dist = 1e36f;
        if (!cellmap.GetEdgeDataNearPoint(check, nullptr, pCell, nullptr, nullptr, nullptr, &dist, nullptr, nullptr,
                    nullptr, nullptr))
            dist = 1e36f;
        if (dist >= tuning.FORMATION_EDGESELECTIONSNAPDISTANCE) {
            _Offsets[inOffset] = check - formationTarget;
            return true;
        }
    }
    return false;
}

bool CAIFormation::MakeRegrouping(float MinDistance) {
    CAITeam *pTeam = _TeamHandle.GetAITeam();
    ZeroVector3 tlPos;
    tlPos = pTeam->GetLeader()->GetFeetPos();
    _Origin = tlPos;
    ZeroVector3 regroupPos = tlPos;
    bool bNeedToMove = false;
    ZeroList<CCore *> list;
    pTeam->GetSoldiersDeep(list, false);
    for (auto *n = list.GetFirst(); n; n = n->next) {
        CAISoldier *pSoldier = n->info->GetAISoldier();
        if (!pSoldier)
            continue;
        const ZeroVector3 myPos = pSoldier->GetFeetPos();
        if (CAISoldier::CloseToPoint(myPos, tlPos, MinDistance)) {
            _Offsets[pSoldier->_FormationPos] = myPos - tlPos;
            _Facings[pSoldier->_FormationPos] = pSoldier->GetStopFacing();
        } else {
            regroupPos = pSoldier->FindTarget(regroupPos, 1.0f, false, nullptr);
            _Offsets[pSoldier->_FormationPos] = regroupPos - tlPos;
            bNeedToMove = true;
        }
    }
    return bNeedToMove;
}

void CAIFormation::ExcludeForTeamSize(int kSize) {
    for (int i = kSize > 4 ? 4 : kSize; i < 5; ++i)
        _Included[USAGEORDER[i]] = false;
}

ZeroVector3 CAIFormation::GetCentroid() const {
    ZeroVector3 vMean(0.0f, 0.0f, 0.0f);
    float count = 0.0f;
    for (int i = 0; i < 5; ++i) {
        if (_Included[i]) {
            vMean += _Offsets[i];
            count += 1.0f;
        }
    }
    if (count > 0.0f)
        vMean *= 1.0f / count;
    return _Origin + vMean;
}

void CAIFormation::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    switch (pass) {
    case LSP_LINK_SAVE:
        _TeamHandle.Save(pStream);
        break;
    case LSP_LINK_LOAD:
        _TeamHandle.Load(pStream);
        break;
    case LSP_SAVE:
        pStream->WriteI32(_StandardType);
        for (const ZeroVector3 &offset : _Offsets)
            pStream->WriteVector3(offset);
        for (const ZeroVector3 &facing : _Facings)
            pStream->WriteVector3(facing);
        for (const bool assigned : _Assigned)
            pStream->WriteBit(assigned);
        for (const bool included : _Included)
            pStream->WriteBit(included);
        pStream->WriteVector3(_Origin);
        pStream->WriteI32(static_cast<int>(_Flags));
        break;
    case LSP_LOAD:
        _StandardType = static_cast<CAIFormationManager::TFormationType>(pStream->ReadI32());
        for (ZeroVector3 &offset : _Offsets)
            offset = pStream->ReadVector3();
        for (ZeroVector3 &facing : _Facings)
            facing = pStream->ReadVector3();
        for (bool &assigned : _Assigned)
            assigned = pStream->ReadBit();
        for (bool &included : _Included)
            included = pStream->ReadBit();
        _Origin = pStream->ReadVector3();
        _Flags = static_cast<unsigned int>(pStream->ReadI32());
        break;
    default:
        break;
    }
}

ZeroVector3 &CAIFormation::GetOrigin() {
    return _Origin;  // inlined
}

void CAIFormation::SetOrigin(const ZeroVector3 &value) {
    _Origin = value;  // inlined
}

void CAIFormation::GetOffset(ZeroVector3 &outOffset, unsigned short index) {
    outOffset = _Offsets[index];  // inlined
}

ZeroVector3 CAIFormation::GetPos(unsigned short index) const {
    return _Origin + _Offsets[index];  // inlined
}

void CAIFormation::GetFacing(ZeroVector3 &outFacing, unsigned short index) {
    outFacing = _Facings[index];  // inlined
}

void CAIFormation::SetOffset(const ZeroVector3 &offset, unsigned short index) {
    _Offsets[index] = offset;  // inlined
}

void CAIFormation::SetFacing(const ZeroVector3 &facing, unsigned short index) {
    _Facings[index] = facing;  // inlined
}

void CAIFormation::SetTeam(CAITeamHandle kTeamHandle) {
    _TeamHandle = kTeamHandle;  // inlined
}

void CAIFormation::Exclude(unsigned short index) {
    _Included[index] = false;  // inlined
}

void CAIFormation::Include(unsigned short index) {
    _Included[index] = true;  // inlined
}

bool CAIFormation::IsIncluded(unsigned short index) {
    return _Included[index];  // inlined
}

void CAIFormation::IncludeAll() {
    for (bool &included : _Included)  // inlined
        included = true;
}

void CAIFormation::ExcludeAll() {
    for (bool &included : _Included)  // inlined
        included = false;
}

CAIFormationManager::TFormationType CAIFormation::GetType() {
    return _StandardType;  // inlined
}

bool CAIFormation::CornerFireFailed() const {
    return _bCornerFireFail;  // inlined
}

void CAIFormation::FindRoomCorners(ZeroVector3 *, int *, ZeroVector3 *, CAICell *, CAICellEdge *) {
    UNPORTED("CAIFormation::FindRoomCorners");  // inlined
}

const CAIFormation &CAIFormationCache::GetLastResult() {
    return _LastResult;  // inlined
}

ZeroVector3 CAIFormationCache::GetCachedCursor() {
    return _CursorPos;  // inlined
}

void CAIFormationCache::Reset() {
    _LastTarget = _LastDir = _LastLeaderPos = ZeroVector3(0.0f, 0.0f, 0.0f);  // inlined
    _bValid = 0;
}

CAIFormationCache::CAIFormationCache() {
    _LastTarget = _LastDir = _LastLeaderPos = _CursorPos = ZeroVector3(0.0f, 0.0f, 0.0f);
    _bValid = 0;
}

}  // namespace fswth
