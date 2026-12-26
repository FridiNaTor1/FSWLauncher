#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CActivateCellEdge : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CActivateCellEdge();
    void SetEdgeStates();
    bool IsBlocking();
    virtual void OnActivate(bool Activated) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    static void Cleanup();
    virtual void ParseLine(const char *token, char *buf) override;

    CRC _crcCell;
    int _Edge;
    CRC _crcGroup;
    bool _bGhost;
    bool _bHumans;
    static ZeroList<CActivateCellEdge *> _ActiveBlocks;
};

}  // namespace fswth
