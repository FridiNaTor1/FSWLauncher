#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CChangeCounter : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CChangeCounter();
    virtual void OnActivate(bool bActivated) override;
    virtual bool Setup() override;

    CRC _cManualTrigger;
    CRC _cTargetCounter;
    bool _bSet;
    int _iValue;
};

}  // namespace fswth
