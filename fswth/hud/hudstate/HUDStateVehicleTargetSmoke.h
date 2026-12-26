#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hudstate/HUDStateVehicle.h"

namespace fswth {

class HUDStateVehicleTargetSmoke : public HUDStateVehicle {
public:
    virtual CRC GetStateName() override;
    HUDStateVehicleTargetSmoke(const HUDStateVehicleTargetSmoke &) = default;
    HUDStateVehicleTargetSmoke();
    ~HUDStateVehicleTargetSmoke();
    virtual void Enter() override;
    virtual void Update(float dt) override;
    virtual void Exit() override;
    HUDStateVehicleTargetSmoke &operator=(const HUDStateVehicleTargetSmoke &) = default;
};

}  // namespace fswth
