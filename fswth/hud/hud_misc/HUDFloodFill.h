#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

class HUDFloodFill {
public:
    HUDFloodFill(const HUDFloodFill &) = default;
    HUDFloodFill();
    ~HUDFloodFill() = default;
    void PrepareForFill(CAICell *pInitialCell, const ZeroVector3 &Origin, float Radius, bool bPointer);
    void Reset();
    void ProcessNextCell();
    bool IsDone() const;
    void ClearCellCursorFlags();
    void Push(CAICell *pCell);
    void Pop();
    bool IsCellCloseEnough(CAICell *pCell) const;
    static bool DoesCellTouchGate(CAICell *pAICell);
    HUDFloodFill &operator=(const HUDFloodFill &) = default;

    CAICell *_pCell[64];
    unsigned int _Begin;
    unsigned int _Count;
    ZeroVector3 _Origin;
    float _RadiusSq;
    // As the PC version has it for its mouse, which goes straight to a place instead of walking there: the first cell's
    // neighbours count however far they are, stairs may be pointed at, and gates only matter where _bGates says so
    CAICell *_pInitialCell;
    bool _bPointer;
    bool _bGates;
};

extern local_players::PerPlayer<HUDFloodFill> g_HUDFloodFill;

}  // namespace fswth
