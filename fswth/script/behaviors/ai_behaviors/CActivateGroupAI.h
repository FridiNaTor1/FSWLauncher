#pragma once
#include "fswth/fwd.h"
#include "fswth/script/behaviors/COpforBehavior.h"

namespace fswth {

class CActivateGroupAI : public COpforBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CActivateGroupAI(CActivateGroupAI &) = default;
    CActivateGroupAI();
    bool OnStart();
    virtual void OnActivate(bool bActivated) override;
    virtual bool Setup() override;
    CActivateGroupAI &operator=(const CActivateGroupAI &) = default;
};

}  // namespace fswth
