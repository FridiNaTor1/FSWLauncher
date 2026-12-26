#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CActivateBehaviors : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CActivateBehaviors();
    virtual ~CActivateBehaviors();
    virtual void OnActivate(bool Activated) override;
    virtual void ParseLine(const char *token, char *buf) override;

    ZeroList<CRC> _BehaviorList;
};

}  // namespace fswth
