#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hudstate/HUDState.h"

namespace fswth {

class HUDStatePrecision : public HUDState {
public:
    HUDStatePrecision(const HUDStatePrecision &) = default;
    HUDStatePrecision();
    ~HUDStatePrecision();
    virtual CRC GetStateName() override;
    virtual HUDSuperstate GetSuperstate() const override;
    virtual void EnterSuperstate() override;
    virtual void ExitSuperstate() override;
    virtual void Enter() override;
    virtual void Update(float dt) override;
    virtual void Exit() override;
    HUDStatePrecision &operator=(const HUDStatePrecision &) = default;

    bool _bHumanTransparencies : 1;
    bool _bEarlyBailOut : 1;
};

}  // namespace fswth
