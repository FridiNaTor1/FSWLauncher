#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

class CGateManager {
public:
    void Setup();
    void Cleanup();
    void RegisterGate(CAnimGate *);
    CAnimGate *FindGate(const ZeroVector3 &vPos);
    CAnimGate *FindGateNotClear(CCore *pCore);
    bool TrackGates(CCore *pCore);
    static CGateManager &Get();

    ZeroList<CAnimGate *> _Gates;
};

}  // namespace fswth
