#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/script/CNPCScript.h"

namespace fswth {

class QuinnTest : public CNPCScript {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    QuinnTest();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void OnActivate(bool Activated) override;
    virtual void OnTick(unsigned int MilliSec);

    ZeroVector3 _PosPatrol[2];
    int _IndexPatrol;
};

}  // namespace fswth
