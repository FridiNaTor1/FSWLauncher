#include "fswth/ai/cellmap/CAICell.h"

#include "fswth/ai/cellmap/CAIDynamicCell.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/path/CAIPathGraph.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/runtime/unported.h"

namespace fswth {

CAICell::CAICell(AICell::TFlags flags, unsigned short group, float plane) {
    _pNodeList = new ZeroList<unsigned short>;
    _pFullNodeList = new ZeroList<unsigned short>;
    _pOneNode = nullptr;
    Init(flags, group, plane);
}

void CAICell::Init(AICell::TFlags flags, unsigned short group, float plane) {
    _Flags = flags;
    Dirty();
    _DirtyCounter = 0;
    _FootprintCounter = 0;
    _Plane = plane;
    _Group = group;
}

CAICell::~CAICell() {
    delete _pNodeList;
    delete _pFullNodeList;
}

void CAICell::Link(CAICell *pOtherCell, CAICellEdge *pWithEdge) {
    for (int i = 0; i < pOtherCell->_EdgeArray.GetCount(); i++) {
        CAICellEdge *pEdge = pOtherCell->_EdgeArray[i];
        if (pEdge->_v1.x != pWithEdge->_v2.x || pEdge->_v1.z != pWithEdge->_v2.z || pEdge->_v2.x != pWithEdge->_v1.x ||
                pEdge->_v2.z != pWithEdge->_v1.z)
            continue;
        pWithEdge->_pOtherCell = pOtherCell;
        pEdge->_pOtherCell = this;
        pWithEdge->_OtherEdgeIndex = static_cast<unsigned char>(i);
        pEdge->_OtherEdgeIndex = pWithEdge->_Index;
        return;
    }
}

ZeroVector3 CAICell::GetPos() {
    float x = 0.0f, z = 0.0f, n = 0.0f;
    for (int i = 0; i < _EdgeArray.GetCount(); i++) {
        x = _EdgeArray[i]->_v1.x + x;
        z = _EdgeArray[i]->_v1.z + z;
        n += 1.0f;
    }
    return ZeroVector3(x * (1.0f / n), _Plane, z * (1.0f / n));
}

void CAICell::GetBounds(ZeroVector3 &outTL, ZeroVector3 &outBR) {
    outTL = ZeroVector3(1e36f, 0.0f, 1e36f);
    outBR = ZeroVector3(-1e36f, 0.0f, -1e36f);
    for (int i = 0; i < _EdgeArray.GetCount(); i++) {
        const ZeroVector3 &v = _EdgeArray[i]->_v1;
        outTL.x = v.x < outTL.x ? v.x : outTL.x;
        outBR.x = v.x > outBR.x ? v.x : outBR.x;
        outTL.z = v.z < outTL.z ? v.z : outTL.z;
        outBR.z = v.z > outBR.z ? v.z : outBR.z;
    }
}

bool CAICell::ConnectedTo(CAICell *pOtherCell) {
    for (int i = 0; i < _EdgeArray.GetCount(); i++)
        if (_EdgeArray[i]->_pOtherCell == pOtherCell)
            return true;
    return false;
}

void CAICell::AddDynamicCell(CAIDynamicCell *pDynamic) {
    _DynamicCellList.Prepend(pDynamic);
    Dirty();
}

void CAICell::AddDynamicCellEdge(CAIDynamicCellEdge *pDynamic) {
    _FullEdgeList.Prepend(pDynamic);
    Dirty();
}

void CAICell::AddDynamicPathNode(unsigned short dynamic) {
    _pFullNodeList->Prepend(dynamic);
    Dirty();
}

void CAICell::Dirty() {
    _Flags |= AICell::GRAPHDIRTY;
    _bMarked = true;
}

void CAICell::RemoveDynamicCell(CAIDynamicCell *pDynamic) {
    _DynamicCellList.Remove(pDynamic);
    for (int i = 0; i < pDynamic->GetEdgeCount(); i++)
        _FullEdgeList.Remove(pDynamic->GetEdge(static_cast<unsigned char>(i)));
    for (auto it = pDynamic->GetNodeList()->GetHead(); it; ++it)
        _pFullNodeList->Remove(*it);
    Dirty();
}

bool CAICell::ContainsPoint(const ZeroVector3 *pVec, bool bIncludeDynamic, CAICell *pSkip, bool bAllowInactive,
        float fHeightThresh) {
    const float height = Zero_abs(pVec->y - GetPlane());
    if (height > (IsStairs() ? fHeightThresh + fHeightThresh : fHeightThresh))
        return false;
    for (int i = 0; i < _EdgeArray.GetCount(); i++) {
        const CAICellEdge *e = _EdgeArray[i];
        if ((pVec->z - e->_v1.z) * (e->_v2.x - e->_v1.x) + (pVec->x - e->_v1.x) * (0.0f - (e->_v2.z - e->_v1.z)) < 0.0f)
            return false;
    }
    if (bIncludeDynamic) {
        for (auto it = _DynamicCellList.GetHead(); it; ++it) {
            CAIDynamicCell *pDynamic = *it;
            if (pDynamic == pSkip || (pDynamic->IsWeak() && CAICellmap::Get()._bHideWeakCells))
                continue;
            if (pDynamic->ContainsPoint(pVec, true, nullptr, false))
                return false;
        }
    }
    return true;
}

void CAICell::AddEdge(CAICellEdge *pEdge) {
    _EdgeArray.SetCount(_EdgeArray.GetCount() + 1, true);
    _EdgeArray[_EdgeArray.GetCount() - 1] = pEdge;
    pEdge->_Index = static_cast<unsigned char>(_EdgeArray.GetCount() - 1);
    _FullEdgeList.Prepend(pEdge);
}

bool CAICell::IntersectLine(ZeroVector3 *lS, ZeroVector3 *lE) {
    if (ContainsPoint(lS, false, nullptr, false, 2.0f) || ContainsPoint(lE, false, nullptr, false, 2.0f))
        return true;
    // the side of the line a-b a point is on
    const auto side = [](const ZeroVector3 &p, const ZeroVector3 &a, const ZeroVector3 &b) {
        return (p.z - a.z) * (b.x - a.x) + (p.x - a.x) * (0.0f - (b.z - a.z)) < 0.0f;
    };
    for (int i = 0; i < _EdgeArray.GetCount(); i++) {
        const ZeroVector3 v1 = _EdgeArray[i]->_v1, v2 = _EdgeArray[i]->_v2;
        if (side(*lS, v1, v2) != side(*lE, v1, v2) && side(v1, *lS, *lE) != side(v2, *lS, *lE))
            return true;
    }
    return false;
}

CAICellEdge *CAICell::FindNearestEdge(const ZeroVector3 &point, bool bAllowOpen, CAICell *pIgnoreStaticParent,
        CAICellEdge *pIgnoreEdge, bool bAllowClosed) {
    const ZeroVector3 testP(point.x, 0.0f, point.z);
    CAICellEdge *pClosest = nullptr;
    float closestD = 1e36f;
    for (auto it = _FullEdgeList.GetHead(); it; ++it) {
        CAICellEdge *pEdge = *it;
        if (pEdge == pIgnoreEdge || (!bAllowOpen && !pEdge->IsClosed()) || (!bAllowClosed && pEdge->IsClosed()) ||
                pEdge->GetParentCell(nullptr) == pIgnoreStaticParent)
            continue;
        const float d = pEdge->ClosestPoint(testP).DistanceSq(testP);
        if (d < closestD) {
            pClosest = pEdge;
            closestD = d;
        }
    }
    return pClosest;
}

CAICellEdge *CAICell::GetEdgeSharingVertex(CAICellEdge *pEdge, ZeroVector3 &vertex) {
    for (int i = 0; i < _EdgeArray.GetCount(); i++) {
        CAICellEdge *e = _EdgeArray[i];
        if (e != pEdge && (e->_v1 == vertex || e->_v2 == vertex))
            return e;
    }
    return nullptr;
}

ZeroList<unsigned short> *CAICell::GetFullNodeList() {
    return _pFullNodeList;
}

bool CAICell::IsActive() {
    return true;
}

const char *CAICell::GetNameDebug() {
    UNPORTED_RETURN("CAICell::GetNameDebug", const char *);  // inlined
}

void CAICell::SetCursorOK() {
    _Flags |= AICell::CURSOROK;  // inlined
}

void CAICell::ClearCursorOK() {
    _Flags &= ~AICell::CURSOROK;  // inlined
}

bool CAICell::IsCursorOK() const {
    return (_Flags & AICell::CURSOROK) != 0;  // inlined
}

void CAICell::SetPlane(float value) {
    _Plane = value;  // inlined
}

bool CAICell::IsDynamic() {
    return false;
}

unsigned int CAICell::GetFootprintCounter() {
    return _FootprintCounter;  // inlined
}

bool CAICell::IsCubbySpawn() {
    return (_Flags & AICell::CUBBYSPAWN) != 0;  // inlined
}

void CAICell::SetCubbySpawn(bool b) {
    _Flags = b ? _Flags | AICell::CUBBYSPAWN : _Flags & ~AICell::CUBBYSPAWN;  // inlined
}

void CAICell::SetFootprintCounter(unsigned int value) {
    _FootprintCounter = value;  // inlined
}

void CAICell::AddNode(unsigned short n) {
    _pNodeList->Append(n);
    _pFullNodeList->Append(n);
}

ZeroList<unsigned short> *CAICell::GetNodeList() {
    return _pNodeList;
}

void CAICell::SetOneNode(CAIGraphNode<unsigned short> *pN) {
    _pOneNode = pN;
}

CAIGraphNode<unsigned short> *CAICell::GetOneNode() {
    return _pOneNode;
}

unsigned short CAICell::GetGroup() {
    return _Group;
}

bool CAICell::IsGraphDirty() {
    return (_Flags & AICell::GRAPHDIRTY) != 0;
}

void CAICell::Clean() {
    _Flags &= ~AICell::GRAPHDIRTY;
}

bool CAICell::IsIndoor() {
    return (_Flags & AICell::INDOOR) != 0;
}

bool CAICell::IsDoorSill() {
    return (_Flags & AICell::DOORSILL) != 0;
}

bool CAICell::IsStairs() {
    return (_Flags & AICell::STAIRS) != 0;
}

bool CAICell::IsPortal() {
    return IsStairs() || IsDoorSill();
}

bool CAICell::IsBlocked() {
    return (_Flags & AICell::BLOCKED) != 0;
}

void CAICell::Block() {
    _Flags |= AICell::BLOCKED;
    Dirty();
}

void CAICell::UnBlock() {
    _Flags &= ~AICell::BLOCKED;
    Dirty();
}

bool CAICell::IsWeak() {
    return (_Flags & AICell::WEAK) != 0;
}

void CAICell::MakeWeak() {
    _Flags |= AICell::WEAK;
}

void CAICell::MakeUnWeak() {
    _Flags &= ~AICell::WEAK;
}

void CAICell::SetName(CRC kName) {
    _Name = kName;
}

CRC CAICell::GetName() {
    return _Name;
}

void CAICell::Visit() {
    _Flags |= AICell::VISITED;
}

bool CAICell::IsVisited() {
    return (_Flags & AICell::VISITED) != 0;
}

float CAICell::GetPlane() {
    return _Plane;
}

CAICellEdge *CAICell::GetEdge(unsigned char i) {
    return _EdgeArray[i];
}

int CAICell::GetEdgeCount() {
    return _EdgeArray.GetCount();
}

unsigned int CAICell::GetDirtyCounter() {
    return _DirtyCounter;
}

ZeroList<CAIDynamicCell *> &CAICell::GetDynamicCellList() {
    return _DynamicCellList;
}

ZeroList<CAICellEdge *> &CAICell::GetFullEdgeList() {
    return _FullEdgeList;
}

void CAICell::SetDirtyCounter(unsigned int d) {
    _DirtyCounter = d;
}

}  // namespace fswth
