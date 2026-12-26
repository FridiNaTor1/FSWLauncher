#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hudstate/HUDStateVehicle.h"

namespace fswth {

class HUDStateVehicleTarget : public HUDStateVehicle {
public:
    virtual CRC GetStateName() override;
    HUDStateVehicleTarget(const HUDStateVehicleTarget &) = default;
    HUDStateVehicleTarget();
    ~HUDStateVehicleTarget();
    virtual void Enter() override;
    virtual void Update(float dt) override;
    virtual void Exit() override;
    HUDStateVehicleTarget &operator=(const HUDStateVehicleTarget &) = default;
};

}  // namespace fswth
