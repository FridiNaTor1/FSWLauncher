#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CCASEVACed : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CCASEVACed();
    virtual bool Setup() override;
    virtual void OnActivate(bool Activated) override;
    bool OnCarried();
    bool OnNotCarried();
    bool OnCASEVACed();
    virtual void ParseLine(const char *token, char *buf) override;

    CRC _cCore;
    CRC _cSetTrigger;
    CRC _cCarriedTrigger;
    CCore *_pCore;
};

}  // namespace fswth
