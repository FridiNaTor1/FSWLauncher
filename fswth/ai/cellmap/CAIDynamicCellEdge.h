#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

class CAIDynamicCellEdge final : public CAICellEdge {
public:
    CAIDynamicCellEdge(const CAIDynamicCellEdge &) = default;
    CAIDynamicCellEdge(unsigned short typeBits = {}, float typeParm = {}, unsigned char indexInParent = {},
            CAICell *pParent = {});
    virtual CAICell *GetParentCell(ZeroVector3 *pPoint) override;
    virtual bool IsDynamic() override;
    void ClearParents();
    void AddParent(CAICell *);
    virtual bool IsParent(CAICell *c) override;
    virtual bool IsIndoor() override;
    CAIDynamicCellEdge &operator=(const CAIDynamicCellEdge &) = default;

    ZeroList<CAICell *> _ParentCells;
};

}  // namespace fswth
