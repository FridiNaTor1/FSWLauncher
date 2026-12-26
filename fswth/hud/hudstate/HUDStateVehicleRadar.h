#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hudstate/HUDStateVehicle.h"

namespace fswth {

class HUDStateVehicleRadar : public HUDStateVehicle {
public:
    virtual CRC GetStateName() override;
    HUDStateVehicleRadar(const HUDStateVehicleRadar &) = default;
    HUDStateVehicleRadar();
    ~HUDStateVehicleRadar();
    virtual void Enter() override;
    virtual void Update(float dt) override;
    virtual void Exit() override;
    HUDStateVehicleRadar &operator=(const HUDStateVehicleRadar &) = default;

    bool _bRadarLocked : 1;
};

}  // namespace fswth
