#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hudstate/HUDStateTeam.h"

namespace fswth {

class HUDStateTeamSpectator : public HUDStateTeam {
public:
    virtual CRC GetStateName() override;
    HUDStateTeamSpectator(const HUDStateTeamSpectator &) = default;
    HUDStateTeamSpectator();
    ~HUDStateTeamSpectator();
    virtual void Enter() override;
    virtual void Update(float dt) override;
    virtual void Exit() override;
    HUDStateTeamSpectator &operator=(const HUDStateTeamSpectator &) = default;
};

}  // namespace fswth
