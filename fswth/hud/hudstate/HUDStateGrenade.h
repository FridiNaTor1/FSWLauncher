#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hudstate/HUDState.h"

namespace fswth {

class HUDStateGrenade : public HUDState {
public:
    HUDStateGrenade(const HUDStateGrenade &) = default;
    HUDStateGrenade();
    ~HUDStateGrenade();
    virtual CRC GetStateName() override;
    virtual HUDSuperstate GetSuperstate() const override;
    virtual void EnterSuperstate() override;
    virtual void ExitSuperstate() override;
    virtual void Enter() override;
    virtual void Update(float dt) override;
    virtual void Exit() override;
    HUDStateGrenade &operator=(const HUDStateGrenade &) = default;

    bool _bLineDrive : 1;
    bool _bStickHasBeenInCenter : 1;
};

}  // namespace fswth
