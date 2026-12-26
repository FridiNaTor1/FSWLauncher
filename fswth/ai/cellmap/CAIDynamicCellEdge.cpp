#include "fswth/ai/cellmap/CAIDynamicCellEdge.h"

#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/cellmap/CAIDynamicCell.h"

namespace fswth {

CAIDynamicCellEdge::CAIDynamicCellEdge(unsigned short typeBits, float typeParm, unsigned char indexInParent,
        CAICell *pParent)
        : CAICellEdge(typeBits, typeParm, indexInParent, pParent) {}

// The dynamic cell without a point, with one the cell below it there.
CAICell *CAIDynamicCellEdge::GetParentCell(ZeroVector3 *pPoint) {
    if (!pPoint)
        return _pParentCell;
    for (auto it = static_cast<CAIDynamicCell *>(_pParentCell)->_Footprint.GetHead(); it; it++)
        if ((*it)->ContainsPoint(pPoint, true, nullptr, false, 2.0f))
            return *it;
    return CAICellmap::Get().GetCell(*pPoint, nullptr, 2.0f);
}

bool CAIDynamicCellEdge::IsParent(CAICell *c) {
    return _ParentCells.Find(c) != nullptr;
}

bool CAIDynamicCellEdge::IsIndoor() {
    for (auto it = _ParentCells.GetHead(); it; it++)
        if ((*it)->IsIndoor())
            return true;
    return _pParentCell->IsIndoor();
}

bool CAIDynamicCellEdge::IsDynamic() {
    return true;
}

void CAIDynamicCellEdge::ClearParents() {
    _ParentCells.RemoveAll();  // inlined
}

void CAIDynamicCellEdge::AddParent(CAICell *pCell) {
    _ParentCells.Prepend(pCell);  // inlined
}

}  // namespace fswth
