#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CDamageProp : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CDamageProp();
    bool OnStart();
    virtual void OnActivate(bool bActivated) override;

    CRC _crcPropName;
    int _lDamage;
};

}  // namespace fswth
