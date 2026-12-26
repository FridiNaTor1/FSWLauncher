#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CEndgameAutoHeal : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CEndgameAutoHeal();
    virtual void OnActivate(bool bActivated) override;
};

}  // namespace fswth
