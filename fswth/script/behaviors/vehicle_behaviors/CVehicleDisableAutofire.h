#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CBehaviorVehicle.h"

namespace fswth {

class CVehicleDisableAutofire : public CBehaviorVehicle {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CVehicleDisableAutofire(CVehicleDisableAutofire &) = default;
    CVehicleDisableAutofire();
    virtual void OnActivate(bool Activated) override;
    virtual bool Setup() override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CVehicleDisableAutofire &operator=(const CVehicleDisableAutofire &) = default;

    bool _bDisable;
};

}  // namespace fswth
