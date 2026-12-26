#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hudstate/HUDStateVehicle.h"

namespace fswth {

class HUDStateVehicleMove : public HUDStateVehicle {
public:
    virtual CRC GetStateName() override;
    HUDStateVehicleMove(const HUDStateVehicleMove &) = default;
    HUDStateVehicleMove();
    ~HUDStateVehicleMove();
    virtual void Enter() override;
    virtual void Update(float dt) override;
    virtual void Exit() override;
    HUDStateVehicleMove &operator=(const HUDStateVehicleMove &) = default;
};

}  // namespace fswth
