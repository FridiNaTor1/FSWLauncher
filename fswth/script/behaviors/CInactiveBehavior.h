#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CNPCBehavior.h"

namespace fswth {

class CInactiveBehavior : public CNPCBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual void OnActivate(bool Activated) override;
    bool OnChange();
    virtual bool Setup() override;
};

}  // namespace fswth
