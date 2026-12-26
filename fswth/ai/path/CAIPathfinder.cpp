#include "fswth/ai/path/CAIPathfinder.h"

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/path/CAIAStar.hpp"
#include "fswth/ai/path/CAILocalNodeGraph.h"
#include "fswth/ai/path/CAIPathGraph.hpp"
#include "fswth/libraries/zero/ZeroIntersections.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/loadsave/LoadSaveList.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

namespace {

constexpr float kFarAway = 9.9999996e+35f;

CAILocalNode *LocalOfGraphNode(unsigned short node) {
    CAIResourceManager &resources = CAIResourceManager::Get();
    return resources.GetBlock(AIPOOL_LOCALNODE, resources.GetBlock(AIPOOL_GRAPHNODE, node)->_NodeData);
}

float Length(const ZeroVector3 &v) {
    return v.GetLength();
}

// A path to a point on a road's segment doesn't go back to the segment's end first.
bool RoadNodeBehind(const ZeroVector3 &from, const ZeroVector3 &first, const ZeroVector3 &second, float threshold) {
    return (from - first).GetNormalizeXZ().Dot((second - first).GetNormalizeXZ()) >= threshold;
}

}  // namespace

CAIFinalPathNode::CAIFinalPathNode(unsigned short node) : _Flags(PATHNODE_NONE) {
    const CAILocalNode *local = LocalOfGraphNode(node);
    _Point = local->_Point;
    if (local->_pEdge && local->_pEdge->GetParentCell(nullptr)->IsDoorSill())
        _Flags |= PATHNODE_SACRED;
}

void CAIPath::BuildFromVectorList(CAISoldier *pSoldier, ZeroList<ZeroVector3> *pVList) {
    _Path.RemoveAll();
    for (auto it = pVList->GetHead(); it; it++)
        _Path.Append(CAIFinalPathNode(*it, CAIFinalPathNode::PATHNODE_NONE));
    ZeroVector3 feetPos = pSoldier->GetFeetPos();
    _Path.Prepend(CAIFinalPathNode(feetPos, CAIFinalPathNode::PATHNODE_NONE));
}

void CAIPath::GetPointPath(ZeroList<ZeroVector3> &outPath) {
    for (auto it = _Path.GetHead(); it; it++)
        outPath.Append((*it)._Point);
}

void CAIPath::Append(CAIPath *pOther) {
    auto it = pOther->_Path.GetHead();
    if (!_Path.GetCount() && it)
        _Start._Point = (*it)._Point;
    for (; it; it++)
        _Path.Append(*it);
    _End = pOther->_End;
}

// Leaves the points out that only one of the paths has: the loose path and the one before avoiding stay as they are.
CAIPath &CAIPath::operator=(const CAIPath &rvalue) {
    if (this != &rvalue) {
        _Start = rvalue._Start;
        _End = rvalue._End;
        _Path = rvalue._Path;
    }
    return *this;
}

bool CAIPath::TraversesStairs(ZeroList<CAICellEdge *> &outEdges) {
    outEdges.RemoveAll();
    CAICellmap &cellmap = CAICellmap::Get();
    CAICellEdge *pPrevEdge = nullptr;
    for (auto it = _Path.GetHead(); it; it++) {
        const ZeroVector3 &point = (*it)._Point;
        CAICell *cell = cellmap.GetCell(point, nullptr, 2.0f);
        const bool stairs = cell && cell->IsStairs();
        CAICellEdge *pEdge = nullptr;
        cellmap.GetEdgeDataNearPoint(point, nullptr, cell, nullptr, nullptr, nullptr, nullptr, &pEdge, nullptr,
                nullptr, nullptr);
        if (stairs && pPrevEdge)
            outEdges.Append(pPrevEdge);
        pPrevEdge = pEdge;
    }
    return outEdges.GetCount() > 0;
}

void CAIFinalPathNode::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_SAVE) {
        pStream->WriteVector3(_Point);
        pStream->WriteBits(_Flags, 32);
    } else if (pass == LSP_LOAD) {
        _Point = pStream->ReadVector3();
        _Flags = static_cast<unsigned short>(pStream->ReadBits(32));
    }
}

void CAIPath::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    LoadSave_List(_Path, pStream, pass, pass != LSP_LINK_SAVE && pass != LSP_LINK_LOAD);
    if (pass == LSP_SAVE) {
        _Start.WriteToStream(pStream);
        _End.WriteToStream(pStream);
    } else if (pass == LSP_LOAD) {
        _Start.ReadFromStream(pStream);
        _End.ReadFromStream(pStream);
    }
}

void CAIObstacle::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_LINK_SAVE) {
        CLoadSave::SavePtr(pStream, _pSourceCore);
    } else if (pass == LSP_LINK_LOAD) {
        _pSourceCore = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
    } else if (pass == LSP_SAVE) {
        pStream->WriteBits(_Type, 32);
        pStream->WriteVector3(_Pos);
        pStream->WriteVector3(_Dir);
        pStream->WriteF32(_Radius);
        pStream->WriteF32(_t);
        pStream->WriteF32(_t2);
    } else if (pass == LSP_LOAD) {
        _Type = static_cast<TType>(pStream->ReadBits(32));
        _Pos = pStream->ReadVector3();
        _Dir = pStream->ReadVector3();
        _Radius = pStream->ReadF32();
        _t = pStream->ReadF32();
        _t2 = pStream->ReadF32();
    }
}

CAIPathfinder::CAIPathfinder() {}

CAIPathfinder &CAIPathfinder::Get() {
    static CAIPathfinder Pathfinder;
    return Pathfinder;
}

// Can the way from pBase to pCheck leave out prevPoint: straight, wide enough, not from a building into the open, and
// (with pDotTighten) only where the path turns by enough
bool CAIPathfinder::CanShort(CAICell *pSourceCell, CAICell *pDestCell, ZeroVector3 *pBase, ZeroVector3 *pCheck,
        ZeroVector3 &prevPoint, float *pDotTighten) {
    if (pDestCell && pSourceCell->IsIndoor() != pDestCell->IsIndoor())
        return false;
    if (Zero_abs(pCheck->y - pBase->y) > 2.0f)
        return false;
    if (pDotTighten) {
        const ZeroVector3 v1 = (*pBase - prevPoint).GetNormalize(), v2 = (*pCheck - prevPoint).GetNormalize();
        if (v2.Dot(v1) < *pDotTighten)
            return false;
    }
    CAICellmap &cellmap = CAICellmap::Get();
    const float width = _Rules._MinPathWidth;
    if (width > 0.0f && (cellmap.FatLineCellCollides(pSourceCell, pBase, pCheck, width, nullptr, nullptr) ||
                                cellmap.FatLineCellCollides(pSourceCell, pBase, pCheck, width * 0.5f, nullptr, nullptr)))
        return false;
    return !cellmap.LineCellCollides(pSourceCell, pBase, pCheck, nullptr, nullptr, nullptr, false, nullptr, nullptr,
            _Rules._pCore, false);
}

// Takes points out of the path, always the one with the sharpest turn that can go
void CAIPathfinder::Tighten(CAIPath *piPath, CAIPath *poPath, bool bAllowTightening, float *pDotTighten) {
    for (auto cit = piPath->_Path.GetHead(); cit; cit++)
        poPath->_Path.Append(*cit);
    if (!bAllowTightening)
        return;
    typedef ZeroList<CAIFinalPathNode>::Node Node;
    float limit = kFarAway;
    for (;;) {
        Node *prev = poPath->_Path.GetFirst();
        if (!prev)
            return;
        Node *base = nullptr, *worst = nullptr, *worstNext = nullptr;
        float worstDot = 0.0f - kFarAway;
        for (Node *node = prev->next; node && node->next; prev = node, node = node->next) {
            if (node->info.IsSacred())
                continue;
            const ZeroVector3 &point = node->info._Point;
            const float dot = (node->next->info._Point - point).GetNormalizeXZ().DotXZ(
                    (prev->info._Point - point).GetNormalizeXZ());
            if (dot < limit && worstDot < dot) {
                base = prev;
                worst = node;
                worstNext = node->next;
                worstDot = dot;
            }
        }
        if (!worst)
            return;
        CAICell *cell = CAICellmap::Get().GetCell(base->info._Point, nullptr, 2.0f);
        if (CanShort(cell, nullptr, &base->info._Point, &worstNext->info._Point, worst->info._Point, pDotTighten)) {
            poPath->_Path.Remove(worst);
            limit = kFarAway;
        } else {
            limit = worstDot;
        }
    }
}

// The distance; the original also looks a threat up here and does nothing with it. Nothing calls this.
float CoverCostToNode(CAIGraphNode<unsigned short> *pA, CAIGraphNode<unsigned short> *pB, void *) {
    CAIResourceManager &resources = CAIResourceManager::Get();
    return resources.GetBlock(AIPOOL_LOCALNODE, pA->_NodeData)
            ->_Point.Distance(resources.GetBlock(AIPOOL_LOCALNODE, pB->_NodeData)->_Point);
}

bool NodeToNodeValid(unsigned short pA, unsigned short pB, unsigned short pL, void *pUserData) {
    CAIResourceManager &resources = CAIResourceManager::Get();
    if (resources.GetBlock(AIPOOL_GRAPHLINK, pL)->_bBlocked)
        return false;
    if (!pUserData)
        return true;
    const auto *rules = static_cast<const CAIPathfindingRules *>(pUserData);
    const CAILocalNode *a = LocalOfGraphNode(pA), *b = LocalOfGraphNode(pB);
    // (The twin is a local node, pA a graph node: the original compares them as they are.)
    if (b->_Twin == pA && CGroupManager::Get().GroupDefContainsCore(rules->_pCore, b->_pEdge->_BlockedGroup))
        return false;
    return rules->_bThresholdCrossingAllowed || !a->_pEdge || !b->_pEdge ||
           a->_pEdge->IsIndoor() == b->_pEdge->IsIndoor();
}

bool Completed(unsigned short pCheck, unsigned short pDest, void *) {
    return LocalOfGraphNode(pCheck)->_pEdge->GetParentCell(nullptr) ==
           LocalOfGraphNode(pDest)->_pEdge->GetParentCell(nullptr);
}

// The node of the cell nearest to the straight way (without a source: to the destination)
unsigned short CAIPathfinder::ChooseNodeByCell(ZeroVector3 *pSource, CAICell *pCell, ZeroVector3 *pDest) {
    unsigned short chosen = 0xffff;
    float closest = kFarAway;
    for (auto it = pCell->GetFullNodeList()->GetHead(); it; it++) {
        if (!CAIResourceManager::Get().GetBlock(AIPOOL_GRAPHNODE, *it)->HaveUnblockedNeighbour())
            continue;
        const ZeroVector3 point = LocalOfGraphNode(*it)->_Point;
        ZeroVector3 ip = *pDest;
        if (pSource) {
            if (CAICellmap::Get().LineCellCollides(pCell, pSource, &point, nullptr, nullptr, nullptr, false, nullptr,
                        nullptr, nullptr, false))
                continue;
            ZeroPointRayDistance(point, *pSource, *pDest, ip);
        }
        const float d = (point - ip).GetLengthSq();
        if (d < closest) {
            closest = d;
            chosen = *it;
        }
    }
    return chosen;
}

unsigned short CAIPathfinder::ChooseNodeBySegment(ZeroVector3 *pPoint, ZeroVector3 *pDest,
        CAIPathGraph<unsigned short> *pPathGraph, ZeroVector3 &outSegmentPoint,
        CAIGraphSegment<unsigned short> **ppOutSegment) {
    CAIGraphSegment<unsigned short> *chosen = nullptr;
    float closest = kFarAway;
    for (auto it = pPathGraph->_SegmentList.GetHead(); it; it++) {
        ZeroVector3 ip;
        ZeroPointRayDistance(*pPoint, LocalOfGraphNode((*it)._pA)->_Point, LocalOfGraphNode((*it)._pB)->_Point, ip);
        const float d = (*pPoint - ip).GetLengthSq();
        if (d < closest) {
            outSegmentPoint = ip;
            chosen = &*it;
            closest = d;
        }
    }
    *ppOutSegment = chosen;
    if (!chosen)
        return 0xffff;
    return (*pDest - LocalOfGraphNode(chosen->_pA)->_Point).GetLengthSq() <
                           (*pDest - LocalOfGraphNode(chosen->_pB)->_Point).GetLengthSq()
                   ? chosen->_pA
                   : chosen->_pB;
}

CAIAStar<unsigned short>::TSearchResult CAIPathfinder::Pathfind(ZeroVector3 *pSource, ZeroVector3 *pDest,
        CAIPath *pOutPath, CCore *pCore, bool bAllowShorting, bool bAllowThresholdCross,
        float (*pNodeCostFunc)(unsigned short, unsigned short, unsigned short, void *),
        bool (*pNodeValidFunc)(unsigned short, unsigned short, unsigned short, void *), ZeroVector3 *pThreatPos,
        float MinPathWidth, TGraphType Graph, bool bAllowTightening, CRC *pPortalLock) {
    typedef CAIAStar<unsigned short> AStar;
    CAICellmap &cellmap = CAICellmap::Get();
    CAICell *sourceCell = cellmap.GetCell(*pSource, nullptr, 2.0f);
    if (!sourceCell)
        return AStar::SEARCH_FAILURE;
    CAICell *destCell = cellmap.GetCell(*pDest, nullptr, 2.0f);
    if (!destCell)
        return AStar::SEARCH_FAILURE;
    CAILocalNodeGraph *graph = Graph == GRAPH_PEOPLE ? cellmap._pPeopleNodeGraph : cellmap._pVehicleNodeGraph;
    _Rules._bThresholdCrossingAllowed = bAllowThresholdCross;
    _Rules._pCore = pCore;
    if (pThreatPos)
        _Rules._ThreatPosition = *pThreatPos;
    _Rules._MinPathWidth = MinPathWidth;
    _Rules._PortalLock = pPortalLock ? *pPortalLock : CRC();
    pOutPath->_Start._Point = *pSource;
    pOutPath->_End._Point = *pDest;
    pOutPath->_Path.RemoveAll();
    if (bAllowShorting && CanShort(sourceCell, destCell, pSource, pDest, *pSource, nullptr)) {
        pOutPath->_Path.Prepend(CAIFinalPathNode(*pDest, CAIFinalPathNode::PATHNODE_NONE));
        pOutPath->_Path.Prepend(CAIFinalPathNode(*pSource, CAIFinalPathNode::PATHNODE_NONE));
        return AStar::SEARCH_TRIVIAL;
    }
    CAIPath loosePath;
    loosePath._Start._Point = *pSource;
    loosePath._End._Point = *pDest;
    ZeroVector3 segmentStart, segmentEnd;
    CAIGraphSegment<unsigned short> *pStartSeg = nullptr, *pEndSeg = nullptr;
    unsigned short startNode, endNode;
    if (Graph == GRAPH_PEOPLE) {
        startNode = ChooseNodeByCell(pSource, sourceCell, pDest);
        endNode = ChooseNodeByCell(pDest, destCell, pSource);
    } else if (Graph == GRAPH_VEHICLES) {
        startNode = ChooseNodeBySegment(pSource, pDest, &graph->_PathGraph, segmentStart, &pStartSeg);
        endNode = ChooseNodeBySegment(pDest, pDest, &graph->_PathGraph, segmentEnd, &pEndSeg);
    } else {
        return AStar::SEARCH_FAILURE;
    }
    if (startNode == 0xffff || endNode == 0xffff)
        return AStar::SEARCH_FAILURE;
    AStar aStar;
    ZeroList<unsigned short> nodeList;
    aStar.ResetNode(startNode);
    aStar.ResetNode(endNode);
    aStar._pUserData = &_Rules;
    // From the destination to the source
    if (aStar.Search(&graph->_PathGraph, endNode, startNode, &nodeList, pNodeCostFunc,
                pNodeValidFunc ? pNodeValidFunc : &NodeToNodeValid) != AStar::SEARCH_SUCCESS)
        return AStar::SEARCH_FAILURE;
    if (Graph == GRAPH_VEHICLES) {
        auto nit = nodeList.GetHead();
        if (nodeList.GetCount() > 1 ? RoadNodeBehind(segmentEnd, LocalOfGraphNode(*nit)->_Point,
                                              LocalOfGraphNode(nit.ptr->next->info)->_Point, 0.1f)
                                    : pStartSeg == pEndSeg)
            nodeList.RemoveFirst();
    }
    for (auto nit = nodeList.GetHead(); nit; nit++)
        loosePath._Path.Prepend(CAIFinalPathNode(*nit));
    if (Graph == GRAPH_VEHICLES) {
        if (auto it = loosePath._Path.GetHead();
                it && (loosePath._Path.GetCount() > 1 ? RoadNodeBehind(segmentStart, (*it)._Point,
                                                                it.ptr->next->info._Point, 0.9f)
                                                      : pStartSeg == pEndSeg))
            loosePath._Path.RemoveFirst();
        loosePath._Path.Prepend(CAIFinalPathNode(segmentStart, CAIFinalPathNode::PATHNODE_NONE));
        loosePath._Path.Append(CAIFinalPathNode(segmentEnd, CAIFinalPathNode::PATHNODE_NONE));
    }
    loosePath._Path.Prepend(CAIFinalPathNode(loosePath._Start._Point, CAIFinalPathNode::PATHNODE_NONE));
    loosePath._Path.Append(CAIFinalPathNode(loosePath._End._Point, CAIFinalPathNode::PATHNODE_NONE));
    pOutPath->_LoosePath.RemoveAll();
    Tighten(&loosePath, pOutPath, bAllowTightening, nullptr);
    return AStar::SEARCH_SUCCESS;
}

void CAIPathfinder::AdjustPathForObstacles(CAIPath &ioPath, ZeroList<CAIObstacle> &Obstacles) {
    bool bAllowDeathZones = true;
    for (auto it = Obstacles.GetHead(); it; it++) {
        CAIObstacle &ob = *it;
        if (PointInObstacle(ioPath._End._Point, ob) || PointInObstacle(ioPath._Start._Point, ob)) {
            ob._bUsedUp = 1;
            if (ob._Type == CAIObstacle::DEATHZONE)
                bAllowDeathZones = false;
        }
    }
    ZeroList<CAIFinalPathNode>::Iterator prev(ioPath._Path, nullptr), curr = ioPath._Path.GetHead();
    if (!curr)
        return;
    for (ZeroList<CAIFinalPathNode>::Iterator next(ioPath._Path, curr.ptr->next); next; next++) {
        if (Length((*curr)._Point - (*next)._Point) > 0.5f)
            AdjustSegmentForObstacles(ioPath._Path, curr, next, prev, Obstacles, !next.ExistNext(), bAllowDeathZones);
        prev = curr;
        curr = next;
    }
    CAIPath workingPath;
    float dot = -0.2f;
    Tighten(&ioPath, &workingPath, true, &dot);
    ioPath = workingPath;
}

void CAIPathfinder::AdjustSegmentForObstacles(ZeroList<CAIFinalPathNode> &ioPoints,
        ZeroList<CAIFinalPathNode>::Iterator &ioA, ZeroList<CAIFinalPathNode>::Iterator &inB,
        ZeroList<CAIFinalPathNode>::Iterator &prevW, ZeroList<CAIObstacle> &Obstacles, bool bFinalNode,
        bool bAllowDeathZones) {
    const ZeroVector3 a = (*ioA)._Point, b = (*inB)._Point;
    const float invLength = 1.0f / Length(a - b);
    ZeroList<CAIObstacle *> sortedObstacles;
    for (auto it = Obstacles.GetHead(); it; it++) {
        CAIObstacle *ob = &*it;
        ZeroVector3 pOnSeg;
        ZeroPointRayDistance(ob->_Pos, a, b, pOnSeg);
        ob->_t2 = Length(ob->_Pos - pOnSeg);
        ob->_t = Length(a - pOnSeg) * invLength;
        sortedObstacles.InsertSortedPtr(ob);
    }
    for (auto it = sortedObstacles.GetHead(); it; it++) {
        CAIObstacle *ob = *it;
        if (AdjustSegmentForObstacle(ioPoints, ioA, inB, prevW, *ob, bFinalNode, bAllowDeathZones) && ob->_pSibling)
            ob->_pSibling->_bUsedUp = 1;
    }
}

bool CAIPathfinder::AdjustSegmentForObstacle(ZeroList<CAIFinalPathNode> &ioPoints,
        ZeroList<CAIFinalPathNode>::Iterator &ioA, ZeroList<CAIFinalPathNode>::Iterator &inB,
        ZeroList<CAIFinalPathNode>::Iterator &prevW, CAIObstacle &ob, bool bFinalNode, bool bAllowDeathZones) {
    if (ob._Type == CAIObstacle::CIRCLE)
        return AdjustSegmentForObstacle_Circle(ioPoints, ioA, inB, prevW, ob, bFinalNode);
    if (ob._Type == CAIObstacle::DEATHZONE && bAllowDeathZones)
        return AdjustSegmentForObstacle_DeathZone(ioPoints, ioA, inB, prevW, ob, bFinalNode);
    return false;
}

// A death zone is a strip in front of its source, as wide as its radius both ways.
bool CAIPathfinder::PointInObstacle(ZeroVector3 &point, CAIObstacle &ob) {
    if (ob._Type == CAIObstacle::CIRCLE)
        return Length(ob._Pos - point) < ob._Radius;
    if (ob._Type != CAIObstacle::DEATHZONE || ob._Dir.GetLengthSq() == 0.0f)
        return false;
    ZeroVector3 ip;
    ZeroPointRayDistance(point, ob._Pos + ob._Dir, ob._Pos - ob._Dir.GetNormalizeXZ().GetScale(ob._Radius), ip);
    return Length(point - ip) < ob._Radius;
}

// Around a round obstacle: the point beside it, on the side it looks to if that is free, else on the other
bool CAIPathfinder::AdjustSegmentForObstacle_Circle(ZeroList<CAIFinalPathNode> &ioPoints,
        ZeroList<CAIFinalPathNode>::Iterator &ioA, ZeroList<CAIFinalPathNode>::Iterator &inB,
        ZeroList<CAIFinalPathNode>::Iterator &prevW, CAIObstacle &ob, bool) {
    CAIFinalPathNode &a = *ioA, &b = *inB;
    if (Length(a._Point - b._Point) < 0.25f)
        return false;
    const bool aInside = PointInObstacle(a._Point, ob);
    ZeroVector3 pOnSeg;
    ZeroPointRayDistance(ob._Pos, a._Point, b._Point, pOnSeg);
    if (Length(ob._Pos - pOnSeg) > ob._Radius || a.IsSacred() || b.IsSacred() || ob._bUsedUp)
        return false;
    const bool bInside = !aInside && PointInObstacle(b._Point, ob);
    const ZeroVector3 pathVector =
            ZeroVector3(b._Point.x - a._Point.x, 0.0f, b._Point.z - a._Point.z).GetNormalize();
    const float size = 0.0f - (ob._Radius + 0.01f);
    ZeroVector3 pathNormal(size * (0.0f - pathVector.z), size * 0.0f, size * pathVector.x);
    if (ob._Dir.y * pathNormal.y + ob._Dir.z * pathNormal.z + ob._Dir.x * pathNormal.x < 0.0f)
        pathNormal = ZeroVector3(0.0f - pathNormal.x, 0.0f - pathNormal.y, 0.0f - pathNormal.z);
    CAICellmap &cellmap = CAICellmap::Get();
    const auto isFree = [&](const ZeroVector3 &point) {
        CAICell *cell = cellmap.GetCell(point, nullptr, 2.0f);
        float dToE = 0.0f;
        return cell &&
               cellmap.GetEdgeDataNearPoint(point, nullptr, cell, nullptr, nullptr, nullptr, &dToE, nullptr, nullptr,
                       nullptr, nullptr) &&
               !cell->IsDoorSill() &&
               !cellmap.LineCellCollides(cell, &point, &pOnSeg, nullptr, nullptr, nullptr, false, nullptr, nullptr,
                       _Rules._pCore, false) &&
               dToE >= CAITuning::Get().FORMATION_EDGESELECTIONSNAPDISTANCE;
    };
    ZeroVector3 newWay = ob._Pos + pathNormal;
    if (!isFree(newWay)) {
        newWay = ob._Pos + ZeroVector3(0.0f - pathNormal.x, 0.0f - pathNormal.y, 0.0f - pathNormal.z);
        if (!isFree(newWay))
            return false;
    }
    if (!aInside && !bInside && prevW) {
        const ZeroVector3 on = (newWay - a._Point).GetNormalizeXZ();
        const ZeroVector3 back = ((*prevW)._Point - a._Point).GetNormalizeXZ();
        if (back.Dot(on) > 0.0f)
            return false;
    }
    ob._bUsedUp = 1;
    if (bInside) {
        b._Point = newWay;
    } else if (aInside) {
        a._Point = newWay;
    } else {
        ioPoints.InsertAfter(CAIFinalPathNode(newWay, CAIFinalPathNode::PATHNODE_NONE), ioA);
        ioA++;
        if (prevW)
            prevW++;
    }
    return true;
}

// Around a death zone: behind its source
bool CAIPathfinder::AdjustSegmentForObstacle_DeathZone(ZeroList<CAIFinalPathNode> &ioPoints,
        ZeroList<CAIFinalPathNode>::Iterator &ioA, ZeroList<CAIFinalPathNode>::Iterator &inB,
        ZeroList<CAIFinalPathNode>::Iterator &, CAIObstacle &ob, bool bFinalNode) {
    CAIFinalPathNode &a = *ioA, &b = *inB;
    const ZeroVector3 zoneA = ob._Pos + ob._Dir;
    ZeroVector3 newWay = ob._Pos - ob._Dir.GetNormalizeXZ().GetScale(ob._Radius);
    if (Length(a._Point - b._Point) < 0.25f)
        return false;
    const bool aInside = PointInObstacle(a._Point, ob);
    ZeroVector3 pOnZone, pOnSeg;
    ZeroRayRayDistance(zoneA, newWay, a._Point, b._Point, pOnZone, pOnSeg);
    if (Length(pOnSeg - pOnZone) > ob._Radius || ob._bUsedUp)
        return false;
    const bool bInside = !aInside && PointInObstacle(b._Point, ob);
    if (bInside && bFinalNode)
        return false;
    CAICellmap &cellmap = CAICellmap::Get();
    CAICell *cell = cellmap.GetCell(newWay, nullptr, 2.0f);
    float dToE = 0.0f;
    if (!cell || !cellmap.GetEdgeDataNearPoint(newWay, nullptr, cell, nullptr, nullptr, nullptr, &dToE, nullptr,
                         nullptr, nullptr, nullptr) ||
            cell->IsDoorSill())
        return false;
    // The source's own cover may stand between it and the zone.
    CAICellEdge *hit = nullptr;
    if (cellmap.LineCellCollides(cell, &newWay, &pOnZone, nullptr, nullptr, &hit, false, nullptr, nullptr,
                _Rules._pCore, false) &&
            !(hit && hit->IsDynamic() && hit->_pCoverZone &&
                    hit->_pCoverZone->ContainsPoint(ob._Pos, nullptr, 0.0f)))
        return false;
    if (dToE < CAITuning::Get().FORMATION_EDGESELECTIONSNAPDISTANCE ||
            cellmap.LineCellCollides(cell, &newWay, &a._Point, nullptr, nullptr, nullptr, false, nullptr, nullptr,
                    nullptr, false) ||
            cellmap.LineCellCollides(cell, &newWay, &b._Point, nullptr, nullptr, nullptr, false, nullptr, nullptr,
                    nullptr, false))
        return false;
    ob._bUsedUp = 1;
    if (bInside) {
        b._Point = newWay;
        b.Sacred();
    } else if (aInside) {
        a._Point = newWay;
        a.Sacred();
    } else {
        ioPoints.InsertAfter(CAIFinalPathNode(newWay, CAIFinalPathNode::PATHNODE_SACRED), ioA);
        ioA++;
    }
    return true;
}

CAIPath::CAIPath() {}

CAIPath::~CAIPath() {}

CAIObstacle::CAIObstacle(CAIObstacle::TType obType, ZeroVector3 &p, float r, const ZeroVector3 &dir, CCore *pSource)
        : _Type(obType), _Pos(p), _Dir(dir), _Radius(r), _t(0.0f), _t2(0.0f), _pSourceCore(pSource),
          _pSibling(nullptr), _Flags(0) {}

uint32_t CAIObstacle::HashState() {
    return _Flags ^ static_cast<uint32_t>(_Type) ^ FloatBits(_Pos.z + _Pos.y + _Pos.x) ^
           FloatBits(_Dir.z + _Dir.y + _Dir.x) ^ FloatBits(_Radius) ^ FloatBits(_t) ^ FloatBits(_t2);
}

CAIObstacle::CAIObstacle()
        : _Type(CIRCLE), _Radius(0.0f), _t(0.0f), _t2(0.0f), _pSourceCore(nullptr), _pSibling(nullptr), _Flags(0) {}

CAIPathfinder::~CAIPathfinder() {}

void CAIPathfinder::Update(float) {}

void CAIPathfinder::Setup() {}

void CAIPathfinder::Cleanup() {}

CAIFinalPathNode::CAIFinalPathNode(ZeroVector3 &point, unsigned short flags) : _Point(point), _Flags(flags) {}

CAIFinalPathNode::CAIFinalPathNode() : _Flags(PATHNODE_NONE) {}

bool CAIFinalPathNode::IsSacred() {
    return _Flags & PATHNODE_SACRED;  // inlined
}

void CAIFinalPathNode::Sacred() {
    _Flags |= PATHNODE_SACRED;  // inlined
}

bool CAIFinalPathNode::CanSkip() {
    return _Flags & PATHNODE_SKIP;  // inlined
}

void CAIFinalPathNode::Skip() {
    _Flags |= PATHNODE_SKIP;  // inlined
}

CAIPathfindingRules::CAIPathfindingRules()
        : _pCore(nullptr), _MinPathWidth(0.0f), _bThresholdCrossingAllowed(1) {}

// By the way along the segment; a death zone comes before a circle at the same place
bool CAIObstacle::operator>(const CAIObstacle &rvalue) const {
    if (Zero_abs(_t - rvalue._t) < 0.01f) {
        if (_Type == CIRCLE && rvalue._Type == DEATHZONE)
            return true;
        if (_Type == DEATHZONE && rvalue._Type == CIRCLE)
            return false;
        if (_Type == CIRCLE && rvalue._Type == CIRCLE)
            return _t2 > rvalue._t2;
    }
    return _t > rvalue._t;
}

}  // namespace fswth
