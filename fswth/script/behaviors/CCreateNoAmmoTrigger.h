#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CCreateNoAmmoTrigger : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CCreateNoAmmoTrigger();
    virtual void OnActivate(bool bActivated) override;
    virtual bool Setup() override;
    bool Update();

    CRC _cManualTrigger;
    CRC _cTargetName;
    CCore *_pTargetCore;
    AMMO_TYPE _ammoType;
    static CRC _cOnUpdate;
};

}  // namespace fswth
