#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hudstate/HUDStateVehicle.h"

namespace fswth {

class HUDStateVehiclePrecision : public HUDStateVehicle {
public:
    virtual CRC GetStateName() override;
    HUDStateVehiclePrecision(const HUDStateVehiclePrecision &) = default;
    HUDStateVehiclePrecision();
    ~HUDStateVehiclePrecision();
    virtual void Enter() override;
    virtual void Update(float dt) override;
    virtual void Exit() override;
    HUDStateVehiclePrecision &operator=(const HUDStateVehiclePrecision &) = default;
};

}  // namespace fswth
