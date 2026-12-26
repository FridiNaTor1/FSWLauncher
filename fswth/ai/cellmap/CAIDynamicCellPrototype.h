#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAIDynamicCellPrototype {
public:
    struct CEdge {
        ZeroVector3 _akNodes[2];
        float _fHeight;
        AICellEdge::TFlags _eFlags;
        CRC _kName;
    };

    static CAIDynamicCellPrototype *GetPrototypeByCRC(CRC);
    static CAIDynamicCellPrototype *GetPrototypeByIndex(int);
    static void Setup(CAIDynamicCellPrototype *prototypes, int count);
    CRC GetNameCRC() const;
    int GetEdgeCount() const;
    const CAIDynamicCellPrototype::CEdge *GetEdgeByIndex(int) const;
    CAIDynamicCellPrototype(const CAIDynamicCellPrototype &) = default;
    CAIDynamicCellPrototype();
    CAIDynamicCellPrototype &operator=(const CAIDynamicCellPrototype &) = default;

    CRC _crcName;
    int _nEdges;
    CAIDynamicCellPrototype::CEdge *_pEdges;
    static int _nPrototypes;
    static CAIDynamicCellPrototype *_kPrototypes;
};

}  // namespace fswth
