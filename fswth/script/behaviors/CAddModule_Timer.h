#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CBehavior.h"
#include "fswth/script/gameplayobjects/CGameplayTimer.h"

namespace fswth {

class CAddModule_Timer : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CAddModule_Timer();
    virtual bool Setup() override;

    CGameplayTimerData _data;
};

}  // namespace fswth
