#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class QuinnTest2 : public CScript {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual void OnActivate(bool bActive) override;

    CTrigger _tCASEVAC;
};

}  // namespace fswth
