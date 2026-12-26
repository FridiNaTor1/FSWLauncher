#include "fswth/ai/cellmap/CAIDynamicCell.h"

#include <algorithm>
#include <cmath>

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/path/CAILocalNodeGraph.h"
#include "fswth/libraries/physics/Shapes.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/physics/CHavokBody.h"

namespace fswth {

static const float NODECORNERSPACING = 0.5f;
unsigned int gFootprintCounter;
float gDebugZPos;

namespace {

// The compiled code of the two functions adds in its own order: footprints are the same to the last bit only this way.
ZeroVector3 Place(const ZeroMatrix &m, const ZeroVector3 &v, bool fast) {
    const auto row = [&](float right, float front, float up) { return (v.z * right + v.x * front) + v.y * up; };
    const float x = fast ? (v.z * m.right___.x + v.y * m.up___.x) + v.x * m.front___.x
                         : row(m.right___.x, m.front___.x, m.up___.x);
    return ZeroVector3(x + m.posit___.x, row(m.right___.y, m.front___.y, m.up___.y) + m.posit___.y,
            row(m.right___.z, m.front___.z, m.up___.z) + m.posit___.z);
}

// The edges stand where the matrix puts the local ones; all of them lie in the plane of the last.
void PlaceEdges(CAIDynamicCell &cell, const ZeroMatrix &matrix, bool fast) {
    for (int i = 0; i < cell._EdgeArray.GetCount(); i++) {
        CAICellEdge *edge = cell._EdgeArray[i];
        edge->_v1 = Place(matrix, cell._LocalEdgeArray[i]._v1, fast);
        edge->_v2 = Place(matrix, cell._LocalEdgeArray[i]._v2, fast);
        cell._Plane = edge->_v2.y;
    }
    for (int i = 0; i < cell._EdgeArray.GetCount(); i++) {
        cell._EdgeArray[i]->_v1.y = cell._Plane;
        cell._EdgeArray[i]->_v2.y = cell._Plane;
    }
}

}  // namespace

CAIDynamicCell::CAIDynamicCell(AICell::TFlags flags, unsigned short group, float plane)
        : CAICell(flags, group, plane), _pObject(nullptr), _bActive(true) {}

CAIDynamicCell::~CAIDynamicCell() {}

bool CAIDynamicCell::IsDynamic() {
    return true;
}

bool CAIDynamicCell::IsActive() {
    return _bActive;
}

void CAIDynamicCell::SetActive(bool b) {
    if (_bActive != b)
        Dirty();
    _bActive = b;
}

void CAIDynamicCell::SetPos(ZeroVector3 &pos) {
    ZeroMatrix mat = GetIdentityMatrix();
    mat.posit___ = ZeroVector4(pos, 1.0f);
    SetMatrix(mat, nullptr);
}

// A prop that has tipped over gets its edges from the rigid body.
void CAIDynamicCell::SetMatrix(const ZeroMatrix &mat, CProp *pProp) {
    ZeroMatrix matrix = mat;
    if (!pProp || mat.up___.y >= 0.8f || BuildFromHavok(pProp->_pRigidBody, &matrix))
        PlaceEdges(*this, matrix, false);
    Dirty();
}

void CAIDynamicCell::SetMatrixFast(const ZeroMatrix &mat) {
    PlaceEdges(*this, mat, true);
}

void CAIDynamicCell::AddEdge(CAICellEdge *pEdge) {
    const short index = _EdgeArray.Add(pEdge);
    pEdge->_Index = static_cast<unsigned char>(index);
    _FullEdgeList.Prepend(pEdge);
    static_cast<CAICellEdge &>(_LocalEdgeArray[_LocalEdgeArray.AddEmpty()]) = *pEdge;
}

void CAIDynamicCell::ClearFootprint() {
    for (auto it = _Footprint.GetHead(); it; it++)
        (*it)->RemoveDynamicCell(this);
    _Footprint.RemoveAll();
    for (int i = 0; i < _EdgeArray.GetCount(); i++)
        static_cast<CAIDynamicCellEdge *>(_EdgeArray[i])->_ParentCells.RemoveAll();
}

void CAIDynamicCell::ClearGraphNodes() {
    auto &nodes = CAICellmap::Get()._pPeopleNodeGraph->_PathGraph._NodeList;
    for (auto it = _pNodeList->GetHead(); it; it++)
        nodes.Remove(*it);
    // The original keeps the points of these nodes for good. After an hour or two with a vehicle on the move none are left
    // for new nodes, and it crashes; only the nodes know the points, so nothing else changes when they go with them.
    CAIResourceManager &resources = CAIResourceManager::Get();
    for (auto it = _pFullNodeList->GetHead(); it; it++)
        if (const CAIGraphNode<unsigned short> *pNode = resources.GetBlock(AIPOOL_GRAPHNODE, *it))
            if (resources._LocalNodePool.IsAllocated(pNode->_NodeData))
                resources._LocalNodePool.DeleteBlock(pNode->_NodeData);
    resources.DeleteAll(AIPOOL_GRAPHNODE, *_pFullNodeList);
    _pNodeList->RemoveAll();
}

// A node in front of each corner
void CAIDynamicCell::CalcGraphNodes() {
    ClearGraphNodes();
    if (!IsActive())
        return;
    CAIResourceManager &resources = CAIResourceManager::Get();
    for (int i = 0; i < _EdgeArray.GetCount(); i++) {
        CAICellEdge *edge = _EdgeArray[i];
        ZeroVector3 corner = edge->_v1;
        CAICellEdge *other = GetEdgeSharingVertex(edge, corner);
        if (!other) {
            SetActive(false);
            return;
        }
        ZeroVector3 shiftNormal = (edge->GetNormal() + other->GetNormal()).GetScale(0.5f);
        if (shiftNormal.GetLength() < 0.1f) {
            const ZeroVector3 along = (edge->_v2 - edge->_v1).GetNormalize();
            shiftNormal = ZeroVector3(0.0f - along.x, 0.0f - along.y, 0.0f - along.z);
        } else {
            shiftNormal.Normalize();
        }
        ZeroVector3 newNode = corner + shiftNormal.GetScale(NODECORNERSPACING);
        if (!CAILocalNodeGraph::SanityCheckNode(edge, other, newNode))
            continue;
        const unsigned short local = resources.AllocObject(AIPOOL_LOCALNODE, &newNode, edge);
        const unsigned short node = resources.AllocObject(AIPOOL_GRAPHNODE, local);
        AddNode(node);
        CAICellmap::Get()._pPeopleNodeGraph->_PathGraph._NodeList.Append(node);
        for (auto it = _Footprint.GetHead(); it; it++) {
            const CAILocalNode *pLocal = resources.GetBlock(AIPOOL_LOCALNODE, local);
            if (pLocal && (*it)->ContainsPoint(&pLocal->_Point, true, nullptr, false, 2.0f))
                (*it)->AddDynamicPathNode(node);
        }
        CAILocalNodeGraph::FindNeighbours(node, this);
        CAILocalNodeGraph::FindNeighbours(node, edge->GetParentCell(&newNode));
    }
}

// The cells below: those each edge runs through
void CAIDynamicCell::CalcFootprint(bool bCalcGraphNodes) {
    gFootprintCounter++;
    ClearFootprint();
    if (IsActive()) {
        CAICellmap &cellmap = CAICellmap::Get();
        for (int i = 0; i < _EdgeArray.GetCount(); i++) {
            auto *edge = static_cast<CAIDynamicCellEdge *>(_EdgeArray[i]);
            ZeroList<CAICell *> footPrintList;
            CAICell *cell = cellmap.GetCell(edge->_v1, this, 2.0f);
            if (!cell || cellmap.LineCellCollides(cell, &edge->_v1, &edge->_v2, nullptr, nullptr, nullptr, true,
                                 &footPrintList, this, nullptr, true)) {
                cell = cellmap.GetCell(edge->_v2, this, 2.0f);
                if (cell)
                    cellmap.LineCellCollides(cell, &edge->_v2, &edge->_v1, nullptr, nullptr, nullptr, true,
                            &footPrintList, this, nullptr, true);
            }
            for (auto it = footPrintList.GetHead(); it; it++) {
                cell = *it;
                edge->_ParentCells.Prepend(cell);
                cell->AddDynamicCellEdge(edge);
                if (cell->_FootprintCounter < gFootprintCounter) {
                    cell->_FootprintCounter = gFootprintCounter;
                    _Footprint.Prepend(cell);
                    cell->AddDynamicCell(this);
                }
            }
        }
    }
    if (bCalcGraphNodes)
        CalcGraphNodes();
}

bool CAIDynamicCell::Update(float) {
    if (IsGraphDirty())
        CalcFootprint(true);
    return IsGraphDirty();
}

bool CAIDynamicCell::ContainsPoint(const ZeroVector3 *pVec, bool, CAICell *, bool bAllowInactive) {
    if ((!_bActive && !bAllowInactive) || (CAICellmap::Get()._bHideWeakCells && IsWeak()))
        return false;
    for (int i = 0; i < _EdgeArray.GetCount(); i++) {
        const CAICellEdge *edge = _EdgeArray[i];
        if ((pVec->z - edge->_v1.z) * (edge->_v1.x - edge->_v2.x) +
                        (pVec->x - edge->_v1.x) * (0.0f - (edge->_v1.z - edge->_v2.z)) <
                0.0f)
            return false;
    }
    return true;
}

// The matrix becomes one that only turns around the vertical: about the longer of the two sides the body lies on.
bool CAIDynamicCell::BuildFromHavok(CHavokBody *pRigidBody, ZeroMatrix *pMatrix) {
    const hkShape *pShape = pRigidBody->getCollidable()->m_shape;
    if (pShape->getType() != HK_SHAPE_LIST)
        return false;
    // Half of the largest box in each direction, whatever its place in the body
    float x = 0.0f, y = 0.0f, z = 0.0f;
    for (const hkListShape::ChildInfo &kChild : static_cast<const hkListShape *>(pShape)->m_childInfo) {
        if (kChild.m_shape->getType() != HK_SHAPE_TRANSFORM)
            continue;
        const hkShape *pChild = static_cast<const hkTransformShape *>(kChild.m_shape)->m_childShape;
        if (pChild->getType() != HK_SHAPE_BOX)  // the original reads the same place of any shape
            continue;
        const hkVector4 &kHalf = static_cast<const hkBoxShape *>(pChild)->m_halfExtents;
        if (std::fabs(x) < std::fabs(kHalf.x))
            x = kHalf.x;
        if (std::fabs(y) < std::fabs(kHalf.y))
            y = kHalf.y;
        if (std::fabs(z) < std::fabs(kHalf.z))
            z = kHalf.z;
    }
    const ZeroMatrix &m = *pMatrix;
    const auto Turn = [&](float a, float b, float c) {
        return ZeroVector3((m.front___.x * a + m.right___.x * c) + m.up___.x * b,
                (m.right___.y * c + m.up___.y * b) + m.front___.y * a, (m.right___.z * c + m.up___.z * b) + m.front___.z * a);
    };
    const auto Length = [](const ZeroVector3 &v) { return Zero_sqrt((v.x * v.x + v.z * v.z) + v.y * v.y); };
    const ZeroVector3 kPos(m.posit___.x, m.posit___.y, m.posit___.z);
    const ZeroVector3 kFront = Turn(x, 0.0f, 0.0f), kRight = Turn(0.0f, 0.0f, z);
    // The middle of the six sides
    const ZeroVector3 kSum = ((((Turn(0.0f, y, 0.0f) + kPos) + (kFront + kPos)) + (kRight + kPos)) +
            (Turn(0.0f - x, 0.0f, 0.0f) + kPos)) + (Turn(0.0f, 0.0f - y, 0.0f) + kPos) + (Turn(0.0f, 0.0f, 0.0f - z) + kPos);
    const bool bRight = Length(kRight) > Length(kFront);
    ZeroVector3 kSide = bRight ? kRight : kFront;
    const float fLength = Zero_sqrt((kSide.z * kSide.z + kSide.y * kSide.y) + kSide.x * kSide.x);
    kSide = kSide.GetScale(fLength == 0.0f ? 0.0f : 1.0f / fLength);
    const float fYaw = Zero_acos(std::clamp(bRight ? kSide.z : kSide.x, -1.0f, 1.0f));
    *pMatrix = YawMatrix(fYaw);
    pMatrix->posit___.Set(kSum.x * 0.16666667f, kSum.y * 0.16666667f, kSum.z * 0.16666667f, 1.0f);
    return true;
}

ZeroList<CAICell *> &CAIDynamicCell::GetFootprint() {
    return _Footprint;  // inlined
}

ZeroObject *CAIDynamicCell::GetObject() {
    return _pObject;  // inlined
}

void CAIDynamicCell::SetObject(ZeroObject *pObject) {
    _pObject = pObject;  // inlined
}

ZeroDynArray<CAIDynamicCellEdge, 1> *CAIDynamicCell::GetLocalEdgeArray() {
    return &_LocalEdgeArray;  // inlined
}

}  // namespace fswth
