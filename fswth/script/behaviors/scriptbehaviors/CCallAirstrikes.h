#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CCallAirstrike : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CCallAirstrike();
    virtual void OnActivate(bool Activated) override;
    virtual void ParseLine(const char *token, char *buf) override;

    CRC _cCaller;
    CRC _cLocator;
};

}  // namespace fswth
