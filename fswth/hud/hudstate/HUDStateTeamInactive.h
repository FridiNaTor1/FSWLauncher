#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hudstate/HUDStateTeam.h"

namespace fswth {

class HUDStateTeamInactive : public HUDStateTeam {
public:
    virtual CRC GetStateName() override;
    HUDStateTeamInactive(const HUDStateTeamInactive &) = default;
    HUDStateTeamInactive();
    ~HUDStateTeamInactive();
    virtual void Enter() override;
    virtual void Update(float dt) override;
    virtual void Exit() override;
    HUDStateTeamInactive &operator=(const HUDStateTeamInactive &) = default;

    bool _bStickHasBeenInCenter : 1;
};

}  // namespace fswth
