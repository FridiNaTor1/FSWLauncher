#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hudstate/HUDStateVehicle.h"

namespace fswth {

class HUDStateVehicleInactive : public HUDStateVehicle {
public:
    virtual CRC GetStateName() override;
    HUDStateVehicleInactive(const HUDStateVehicleInactive &) = default;
    HUDStateVehicleInactive();
    ~HUDStateVehicleInactive();
    virtual void Enter() override;
    virtual void Update(float dt) override;
    virtual void Exit() override;
    HUDStateVehicleInactive &operator=(const HUDStateVehicleInactive &) = default;

    bool _bStickHasBeenInCenter : 1;
};

}  // namespace fswth
