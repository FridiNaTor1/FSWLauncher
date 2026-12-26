#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hudstate/HUDStateVehicle.h"

namespace fswth {

class HUDStateVehicleSpectator : public HUDStateVehicle {
public:
    virtual CRC GetStateName() override;
    HUDStateVehicleSpectator(const HUDStateVehicleSpectator &) = default;
    HUDStateVehicleSpectator();
    ~HUDStateVehicleSpectator();
    virtual void Enter() override;
    virtual void Update(float dt) override;
    virtual void Exit() override;
    HUDStateVehicleSpectator &operator=(const HUDStateVehicleSpectator &) = default;
};

}  // namespace fswth
