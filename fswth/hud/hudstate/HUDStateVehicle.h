#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hudstate/HUDState.h"

namespace fswth {

class HUDStateVehicle : public HUDState {
public:
    virtual HUDSuperstate GetSuperstate() const override;
    virtual void EnterSuperstate() override;
    virtual void ExitSuperstate() override;
    virtual void Enter() override = 0;
    virtual void Update(float) override = 0;
    virtual void Exit() override = 0;
    HUDStateVehicle(const HUDStateVehicle &) = default;
    HUDStateVehicle();
    ~HUDStateVehicle() = default;
    HUDStateVehicle &operator=(const HUDStateVehicle &) = default;
};

}  // namespace fswth
