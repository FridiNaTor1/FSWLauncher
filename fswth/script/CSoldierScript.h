#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CHumanScript.h"

namespace fswth {

class CSoldierScript : public CHumanScript {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CSoldierScript();
    virtual void OnCreate() override;
};

}  // namespace fswth
