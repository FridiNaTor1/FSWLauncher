#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hudstate/HUDState.h"

namespace fswth {

enum THUDButtonEvent : int {
    HUD_BUTTON_DOWN, HUD_BUTTON_TAP, HUD_BUTTON_HOLD, HUD_BUTTON_RELEASE_HOLD,
};

class HUDStateDummy : public HUDState {
public:
    HUDStateDummy(const HUDStateDummy &) = default;
    HUDStateDummy();
    ~HUDStateDummy();
    virtual CRC GetStateName() override;
    virtual HUDSuperstate GetSuperstate() const override;
    virtual void EnterSuperstate() override;
    virtual void ExitSuperstate() override;
    virtual void Enter() override;
    virtual void Update(float dt) override;
    virtual void Exit() override;
    virtual void HandleButton(THUDButtonEvent Event, int ButtonID);
    virtual void HandleInputTick(unsigned int dtMS);
    HUDStateDummy &operator=(const HUDStateDummy &) = default;
};

}  // namespace fswth
