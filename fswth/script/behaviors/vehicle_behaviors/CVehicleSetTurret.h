#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CBehaviorVehicle.h"

namespace fswth {

class CVehicleSetTurret : public CBehaviorVehicle {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CVehicleSetTurret(CVehicleSetTurret &) = default;
    CVehicleSetTurret();
    virtual void OnActivate(bool Activated) override;
    virtual bool Setup() override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CVehicleSetTurret &operator=(const CVehicleSetTurret &) = default;

    float _fTurretRotation;
};

}  // namespace fswth
