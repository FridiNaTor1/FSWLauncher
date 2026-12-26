#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CTriggerDuration : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CTriggerDuration();
    bool OnIncrement();
    bool OnReset();
    virtual void OnActivate(bool bActivated) override;
    virtual bool Setup() override;

    CRC _cWatchTrigger;
    CTrigger _tWatchTrigger;
    CRC _cSetTrigger;
    bool _bIsTrue;
    float _fDuration;
    float _fStartTime;
    bool _bCurr;
    bool _bUpdate;
};

}  // namespace fswth
