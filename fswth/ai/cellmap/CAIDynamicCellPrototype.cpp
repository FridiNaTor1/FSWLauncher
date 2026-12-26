#include "fswth/ai/cellmap/CAIDynamicCellPrototype.h"

#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

CAIDynamicCellPrototype *CAIDynamicCellPrototype::_kPrototypes;
int CAIDynamicCellPrototype::_nPrototypes;

CAIDynamicCellPrototype *CAIDynamicCellPrototype::GetPrototypeByCRC(CRC crcCell) {
    for (int i = 0; i < _nPrototypes; i++)
        if (_kPrototypes[i]._crcName == crcCell)
            return &_kPrototypes[i];
    return nullptr;
}

void CAIDynamicCellPrototype::Setup(CAIDynamicCellPrototype *prototypes, int count) {
    _kPrototypes = prototypes;
    _nPrototypes = count;
}

CAIDynamicCellPrototype *CAIDynamicCellPrototype::GetPrototypeByIndex(int index) {
    return index >= 0 && index < _nPrototypes ? &_kPrototypes[index] : nullptr;  // inlined
}

CRC CAIDynamicCellPrototype::GetNameCRC() const {
    return _crcName;  // inlined
}

int CAIDynamicCellPrototype::GetEdgeCount() const {
    return _nEdges;  // inlined
}

const CAIDynamicCellPrototype::CEdge *CAIDynamicCellPrototype::GetEdgeByIndex(int index) const {
    return index >= 0 && index < _nEdges && _pEdges ? &_pEdges[index] : nullptr;  // inlined
}

CAIDynamicCellPrototype::CAIDynamicCellPrototype() : _nEdges(0), _pEdges(nullptr) {}  // inlined

}  // namespace fswth
