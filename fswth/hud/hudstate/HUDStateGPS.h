#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hudstate/HUDState.h"

namespace fswth {

class HUDStateGPS : public HUDState {
public:
    HUDStateGPS(const HUDStateGPS &) = default;
    HUDStateGPS();
    ~HUDStateGPS();
    virtual CRC GetStateName() override;
    virtual HUDSuperstate GetSuperstate() const override;
    virtual void EnterSuperstate() override;
    virtual void ExitSuperstate() override;
    virtual void Enter() override;
    virtual void Update(float dt) override;
    virtual void Exit() override;
    virtual void SetInputMap() override;
    virtual void ReleaseInputMap() override;
    virtual void HandleButton(THUDButtonEvent Event, int ButtonID);
    virtual void HandleInputTick(unsigned int dtMS);
    HUDStateGPS &operator=(const HUDStateGPS &) = default;
};

}  // namespace fswth
