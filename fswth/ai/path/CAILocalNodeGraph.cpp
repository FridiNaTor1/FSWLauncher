#include "fswth/ai/path/CAILocalNodeGraph.h"

#include <bit>
#include <vector>

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/cellmap/CAIDynamicCell.h"
#include "fswth/ai/path/CAIAStar.hpp"
#include "fswth/ai/path/CAIPathGraph.hpp"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/Utility.h"

namespace fswth {

template class CAIGraphNodeLink<unsigned short>;
template class CAIGraphNode<unsigned short>;
template class CAIPathGraph<unsigned short>;
template class CAIAStar<unsigned short>;

static const float NODEEDGESPACING = 0.7f;

namespace {

CAIGraphNode<unsigned short> *GraphNode(unsigned short node) {
    return CAIResourceManager::Get().GetBlock(AIPOOL_GRAPHNODE, node);
}

CAIGraphNodeLink<unsigned short> *GraphLink(unsigned short link) {
    return CAIResourceManager::Get().GetBlock(AIPOOL_GRAPHLINK, link);
}

CAILocalNode *LocalNode(unsigned short node) {
    return CAIResourceManager::Get().GetBlock(AIPOOL_LOCALNODE, node);
}

// A link each way, twins of each other
void LinkNodes(unsigned short a, unsigned short b) {
    CAIResourceManager &resources = CAIResourceManager::Get();
    const unsigned short toB = resources.AllocObject(AIPOOL_GRAPHLINK, b);
    GraphNode(a)->_Neighbours.Prepend(toB);
    const unsigned short toA = resources.AllocObject(AIPOOL_GRAPHLINK, a);
    GraphNode(b)->_Neighbours.Prepend(toA);
    GraphLink(toB)->_pTwin = toA;
    GraphLink(toA)->_pTwin = toB;
}

ZeroVector3 Negated(const ZeroVector3 &v) {
    return ZeroVector3(0.0f - v.x, 0.0f - v.y, 0.0f - v.z);
}

}  // namespace

bool CAILocalNode::Visible(const CAILocalNode *pOtherNode) {
    CAICellmap &cellmap = CAICellmap::Get();
    CAICell *cell = _pEdge ? _pEdge->GetParentCell(nullptr) : cellmap.GetCell(_Point, nullptr, 2.0f);
    CAICell *other = pOtherNode->_pEdge ? pOtherNode->_pEdge->GetParentCell(nullptr)
                                        : cellmap.GetCell(pOtherNode->_Point, nullptr, 2.0f);
    if (cell->IsDoorSill() || other->IsDoorSill())
        return true;
    if (!cellmap.GetCell(_Point, nullptr, 2.0f))
        return false;
    if (_pEdge)
        cell = _pEdge->GetParentCell(&_Point);
    return !cellmap.LineCellCollides(cell, &_Point, &pOtherNode->_Point, nullptr, nullptr, nullptr, true, nullptr,
            nullptr, nullptr, false);
}

CAILocalNodeGraph::CAILocalNodeGraph() {}

CAILocalNodeGraph::~CAILocalNodeGraph() {
    CAIResourceManager::Get().DeleteAll(AIPOOL_LOCALNODE, _NodeList);
}

CAIGraphNode<unsigned short> *CAILocalNodeGraph::SetStartNode(CAILocalNode *, CAICell *) {
    return nullptr;
}

CAIGraphNode<unsigned short> *CAILocalNodeGraph::SetEndNode(CAILocalNode *, CAICell *) {
    return nullptr;
}

void CAILocalNodeGraph::UpdateNeighbourVisibility(CAICell *pCell) {
    for (auto it = pCell->GetNodeList()->GetHead(); it; it++) {
        CAIGraphNode<unsigned short> *node = GraphNode(*it);
        CAILocalNode *local = LocalNode(node->_NodeData);
        for (auto lit = node->_Neighbours.GetHead(); lit; lit++) {
            const CAILocalNode *other = LocalNode(GraphNode(GraphLink(*lit)->_pNode)->_NodeData);
            node->BlockNeighbour(*lit, !local->Visible(other));
        }
    }
}

void CAILocalNodeGraph::FindNeighbours(unsigned short node, CAICell *pCell) {
    CAILocalNode *local = LocalNode(GraphNode(node)->_NodeData);
    for (auto it = pCell->GetFullNodeList()->GetHead(); it; it++) {
        const unsigned short other = *it;
        if (other != node && local->Visible(LocalNode(GraphNode(other)->_NodeData)))
            LinkNodes(node, other);
    }
}

// Is a node for the edge in its own cell and not behind another edge
bool CAILocalNodeGraph::SanityCheckNode(CAICellEdge *pSourceEdge, CAICellEdge *pAdjEdge, ZeroVector3 &newVertex) {
    CAICellmap &cellmap = CAICellmap::Get();
    CAICell *cell = pSourceEdge->GetParentCell(nullptr);
    if (cell->IsDoorSill())
        return true;
    if (!pSourceEdge->IsDynamic() && cellmap.GetCell(newVertex, nullptr, 2.0f) != cell)
        return false;
    CAICell *there = pSourceEdge->GetParentCell(&newVertex);
    if (!there)
        return false;
    if (cell->IsDynamic())
        return cellmap.GetCell(newVertex, nullptr, 2.0f) != nullptr;
    CAICellEdge *nearest = there->FindNearestEdge(newVertex, true, nullptr, nullptr, true);
    return nearest && (nearest == pSourceEdge || (pAdjEdge && nearest == pAdjEdge));
}

unsigned short CAILocalNodeGraph::StoreGraphNode(ZeroVector3 &pos, unsigned short index,
        ZeroList<unsigned short *> &nodeList) {
    for (auto it = nodeList.GetHead(); it; it++)
        if ((*it)[0] == index)
            return (*it)[1];
    CAIResourceManager &resources = CAIResourceManager::Get();
    const unsigned short local = resources.AllocObject(AIPOOL_LOCALNODE, &pos, static_cast<CAICellEdge *>(nullptr));
    const unsigned short node = resources.AllocObject(AIPOOL_GRAPHNODE, local);
    _NodeList.Prepend(local);
    _PathGraph._NodeList.Append(node);
    nodeList.Append(new unsigned short[2]{index, node});
    return node;
}

void CAILocalNodeGraph::BuildFromPathNode(CMultiPath *pPath) {
    ZeroList<unsigned short *> nodeList;
    for (int index = 0; index < pPath->_kLocatorList.GetCount(); index++) {
        ZeroVector3 a = pPath->GetLocator(index)->_position;
        const unsigned short nodeA = StoreGraphNode(a, static_cast<unsigned short>(index), nodeList);
        for (int counter = 0; counter < pPath->NextNode_GetNodeCount(index); counter++) {
            const int next = pPath->NextNode_GetNodeID(index, counter);
            if (next == index)
                continue;
            ZeroVector3 b = pPath->GetLocator(next)->_position;
            LinkNodes(nodeA, StoreGraphNode(b, static_cast<unsigned short>(next), nodeList));
        }
    }
    for (auto it = nodeList.GetHead(); it; it++)
        delete[] *it;
}

void CAILocalNodeGraph::BuildFromFile(char *pName) {
    if (!pName)
        return;
    if (CPath *path = CScriptManager::Get().GetPath(CRC(pName)))
        BuildFromPathNode(static_cast<CMultiPath *>(path));
}

// The nodes of a cell stand before its openings to other cells: one before a short opening, three before a long one,
// its corners and the middle between. Each is the twin of the nearest one on the other side.
void CAILocalNodeGraph::Build(CAICell *pCell) {
    CAICellmap &cellmap = CAICellmap::Get();
    CAIResourceManager &resources = CAIResourceManager::Get();
    const float spacing = CAITuning::Get().FORMATION_LINEFORMATIONSPACING;
    for (int e = 0; e < pCell->_EdgeArray.GetCount(); e++) {
        CAICellEdge *edge = pCell->_EdgeArray[e];
        ZeroVector3 inset;
        if (!pCell->IsDoorSill())
            inset = edge->GetNormal().GetScale(spacing);
        CAICell *other = edge->_pOtherCell;
        if (!other)
            continue;
        const ZeroVector3 along = edge->_v2 - edge->_v1;
        const bool corners = along.GetLength() >= spacing * 3.0f && !edge->GetParentCell(nullptr)->IsStairs() &&
                             !other->IsStairs();
        for (int i = 0; i < (corners ? 3 : 1); i++) {
            CAICellEdge *adjEdge = nullptr;
            ZeroVector3 vertex;
            if (!corners) {
                vertex = (edge->_v2 + edge->_v1).GetScale(0.5f) + inset;
            } else if (i < 2) {
                vertex = i == 0 ? edge->_v1 : edge->_v2;
                adjEdge = pCell->GetEdgeSharingVertex(edge, vertex);
                const float half = cellmap.MeasureAngle(edge, adjEdge, i != 0) * 0.5f;
                if (Zero_abs(half) < 0.001f)
                    return;
                const float hyp = NODEEDGESPACING / Zero_sin(half);
                const ZeroVector3 a = i == 0 ? along.GetNormalize() : Negated(along.GetNormalize());
                const ZeroVector3 adjacent = (adjEdge->_v2 - adjEdge->_v1).GetNormalize();
                ZeroVector3 hypV = ((i == 0 ? Negated(adjacent) : adjacent) + a).GetScale(0.5f);
                if (hypV.GetLengthSq() < 0.05f)
                    hypV = edge->GetNormal();
                else
                    hypV.Normalize();
                vertex += hypV.GetScale(hyp);
            } else {
                auto nit = _NodeList.GetHead();
                const ZeroVector3 b = LocalNode(*nit)->_Point;
                nit++;
                vertex = (b + LocalNode(*nit)->_Point).GetScale(0.5f);
            }
            if (!SanityCheckNode(edge, adjEdge, vertex))
                vertex = edge->GetParentCell(nullptr)->GetPos();
            const unsigned short local = resources.AllocObject(AIPOOL_LOCALNODE, &vertex, edge);
            const unsigned short node = resources.AllocObject(AIPOOL_GRAPHNODE, local);
            _NodeList.Prepend(local);
            _PathGraph._NodeList.Append(node);
            pCell->AddNode(node);
            if (other->IsGraphDirty())
                continue;
            float closestD = 9.9999996e+35f;
            CAILocalNode *closest = nullptr;
            unsigned short closestNode = 0xffff;
            for (auto it = other->GetNodeList()->GetHead(); it; it++) {
                const unsigned short candidate = GraphNode(*it)->_NodeData;
                CAILocalNode *there = LocalNode(candidate);
                if (there->_pEdge->_pOtherCell != pCell || there->_Twin != 0xffff)
                    continue;
                const float d = (there->_Point - vertex).GetLength();
                if (d < closestD) {
                    closest = there;
                    closestNode = candidate;
                    closestD = d;
                }
            }
            if (!closest)
                continue;
            ZeroList<CAICell *> cellList;
            if (!pCell->IsDoorSill() && cellmap.LineCellCollides(pCell, &vertex, &closest->_Point, nullptr, nullptr,
                                                nullptr, true, &cellList, nullptr, nullptr, false))
                continue;
            if (cellList.GetCount() < 3) {
                LocalNode(local)->_Twin = closestNode;
                closest->_Twin = local;
            }
        }
    }
}

void CAILocalNode::ReadFromStream(CBitStream *pStream) {
    _Point.x = std::bit_cast<float>(pStream->ReadBits(32));
    _Point.y = std::bit_cast<float>(pStream->ReadBits(32));
    _Point.z = std::bit_cast<float>(pStream->ReadBits(32));
    _pEdge = CAICellmap::Get().FindEdgeByName(pStream->ReadCRC());
    _Twin = static_cast<unsigned short>(pStream->ReadBits(16));
}

void CAILocalNode::WriteToStream(CBitStream *pStream) {
    pStream->WriteF32(_Point.x);
    pStream->WriteF32(_Point.y);
    pStream->WriteF32(_Point.z);
    pStream->WriteCRC(_pEdge ? _pEdge->_Name : CRC());
    pStream->WriteBits(_Twin, 16);
}

// The pools whole, a free block as 0xffff. Nothing calls these two.
void CAILocalNodeGraph::WriteToStream(CBitStream *pStream) {
    CAIResourceManager &resources = CAIResourceManager::Get();
    const auto write = [&](auto &pool, auto writeBlock) {
        pStream->WriteBits(static_cast<uint32_t>(pool._NumBlocks) & 0xffff, 16);
        for (int i = 0; i < pool._NumBlocks; i++) {
            auto *block = pool.GetBlock(static_cast<unsigned short>(i));
            pStream->WriteBits(block ? static_cast<uint32_t>(i) : 0xffff, 16);
            if (block)
                writeBlock(*block);
        }
    };
    write(resources._LocalNodePool, [&](CAILocalNode &node) { node.WriteToStream(pStream); });
    write(resources._GraphLinkPool, [&](CAIGraphNodeLink<unsigned short> &link) {
        pStream->WriteBits(link._pTwin, 16);
        pStream->WriteBit(link._bBlocked);
    });
    write(resources._GraphNodePool, [&](CAIGraphNode<unsigned short> &node) {
        node.WriteToStream(pStream);
        pStream->WriteBits(node._NodeData, 16);
        for (auto it = node._Neighbours.GetHead(); it; it++)
            pStream->WriteBits(GraphLink(*it)->_pNode, 16);
    });
}

void CAILocalNodeGraph::ReadFromStream(CBitStream *pStream) {
    CAIResourceManager &resources = CAIResourceManager::Get();
    const auto read = [&](auto &pool, auto readBlock) {
        for (uint32_t count = pStream->ReadBits(16); count; count--) {
            const auto i = static_cast<unsigned short>(pStream->ReadBits(16));
            if (i == 0xffff)
                continue;
            pool._pAllocated[i] = true;
            readBlock(pool._pData[i], i);
        }
    };
    read(resources._LocalNodePool, [&](CAILocalNode &node, unsigned short) { node.ReadFromStream(pStream); });
    read(resources._GraphLinkPool, [&](CAIGraphNodeLink<unsigned short> &link, unsigned short) {
        link._pTwin = static_cast<unsigned short>(pStream->ReadBits(16));
        link._bBlocked = pStream->ReadBit();
    });
    read(resources._GraphNodePool, [&](CAIGraphNode<unsigned short> &node, unsigned short i) {
        node.ReadFromStream(pStream);
        node._NodeData = static_cast<unsigned short>(pStream->ReadBits(16));
        for (auto it = node._Neighbours.GetHead(); it; it++)
            GraphLink(*it)->_pNode = static_cast<unsigned short>(pStream->ReadBits(16));
        _PathGraph._NodeList.Append(i);
        CAICell *cell = LocalNode(node._NodeData)->_pEdge->GetParentCell(nullptr);
        cell->AddNode(i);
        cell->Clean();
    });
    for (auto it = CAICellmap::Get()._DynamicCellList.GetHead(); it; it++)
        (*it)->CalcFootprint(false);
}

void CAILocalNodeGraph::BuildNeighbours() {
    std::vector<unsigned short> localGraphNodeLookup(0x10000, 0xffff);
    for (auto it = _PathGraph._NodeList.GetHead(); it; it++)
        localGraphNodeLookup[GraphNode(*it)->_NodeData] = *it;
    // Both twins get here, so a pair is linked twice.
    for (auto it = _PathGraph._NodeList.GetHead(); it; it++)
        if (const unsigned short twin = LocalNode(GraphNode(*it)->_NodeData)->_Twin; twin != 0xffff)
            LinkNodes(*it, localGraphNodeLookup[twin]);
    for (auto it = _PathGraph._NodeList.GetHead(); it; it++) {
        const unsigned short node = *it;
        CAILocalNode *local = LocalNode(GraphNode(node)->_NodeData);
        for (auto kit = local->_pEdge->GetParentCell(nullptr)->GetFullNodeList()->GetHead(); kit; kit++)
            if (node < *kit && local->Visible(LocalNode(GraphNode(*kit)->_NodeData)))
                LinkNodes(node, *kit);
    }
}

ZeroList<unsigned short> &CAILocalNodeGraph::GetNodeList() {
    return _NodeList;  // inlined
}

CAIPathGraph<unsigned short> &CAILocalNodeGraph::GetPathGraph() {
    return _PathGraph;  // inlined
}

CAILocalNode::CAILocalNode() : _pEdge(nullptr), _Twin(0xffff) {}  // inlined

CAILocalNode::CAILocalNode(CAILocalNode *pNode) : CAILocalNode(*pNode) {}  // inlined

CAILocalNode::CAILocalNode(ZeroVector3 *pPoint, CAICellEdge *pEdge)
        : _Point(*pPoint), _pEdge(pEdge), _Twin(0xffff) {}  // inlined

CAICellEdge *CAILocalNode::GetEdge() {
    return _pEdge;  // inlined
}

ZeroVector3 &CAILocalNode::GetPos() {
    return _Point;  // inlined
}

unsigned short CAILocalNode::GetTwin() {
    return _Twin;  // inlined
}

void CAILocalNode::SetTwin(unsigned short value) {
    _Twin = value;  // inlined
}

void CAILocalNode::SetPos(ZeroVector3 &pos) {
    _Point = pos;  // inlined
}

void CAILocalNode::SetEdge(CAICellEdge *value) {
    _pEdge = value;  // inlined
}

}  // namespace fswth
