#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hudstate/HUDState.h"

namespace fswth {

class HUDStateReplayControls : public HUDState {
public:
    virtual CRC GetStateName() override;
    virtual HUDSuperstate GetSuperstate() const override;
    virtual void EnterSuperstate() override;
    virtual void ExitSuperstate() override;
    HUDStateReplayControls(const HUDStateReplayControls &) = default;
    HUDStateReplayControls();
    ~HUDStateReplayControls();
    virtual void Enter() override;
    virtual void Update(float dt) override;
    virtual void Exit() override;
    HUDStateReplayControls &operator=(const HUDStateReplayControls &) = default;
};

}  // namespace fswth
