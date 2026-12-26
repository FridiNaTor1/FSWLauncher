#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CSetHUD : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CSetHUD();
    virtual bool Setup() override;

    CRC _cAlpha;
    CRC _cBravo;
    CRC _cCharlie;
    CRC _cDelta;
    CRC _cFaction;
};

}  // namespace fswth
