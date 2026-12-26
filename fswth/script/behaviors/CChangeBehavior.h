#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CNPCBehavior.h"

namespace fswth {

class CChangeBehavior : public CNPCBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CChangeBehavior(CChangeBehavior &) = default;
    CChangeBehavior();
    virtual void OnActivate(bool Activated) override;
    bool OnChange();
    virtual bool Setup() override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CNPCBehavior *FindRandomBehavior();
    CChangeBehavior &operator=(const CChangeBehavior &) = default;

    ZeroList<CRC> _lBehaviorList;
    float _fChangeDelay;
};

}  // namespace fswth
