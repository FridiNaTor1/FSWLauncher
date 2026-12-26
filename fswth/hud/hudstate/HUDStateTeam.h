#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hudstate/HUDState.h"

namespace fswth {

class HUDStateTeam : public HUDState {
public:
    virtual HUDSuperstate GetSuperstate() const override;
    virtual void EnterSuperstate() override;
    virtual void ExitSuperstate() override;
    virtual void Enter() override = 0;
    virtual void Update(float) override = 0;
    virtual void Exit() override = 0;
    HUDStateTeam(const HUDStateTeam &) = default;
    HUDStateTeam();
    ~HUDStateTeam() = default;
    HUDStateTeam &operator=(const HUDStateTeam &) = default;
};

// The buddy team of the viewed soldier while the team is split up and its halves stand apart.
BuddyTeam GetViewedBuddyTeam();

}  // namespace fswth
