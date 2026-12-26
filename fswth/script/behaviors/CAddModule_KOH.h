#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CAddModule_KOH : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CAddModule_KOH();
    virtual bool Setup() override;
};

}  // namespace fswth
