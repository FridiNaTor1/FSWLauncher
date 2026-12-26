#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hudstate/HUDStateTeam.h"

namespace fswth {

class HUDStateTeamTargetSector : public HUDStateTeam {
public:
    virtual CRC GetStateName() override;
    HUDStateTeamTargetSector(const HUDStateTeamTargetSector &) = default;
    HUDStateTeamTargetSector();
    ~HUDStateTeamTargetSector();
    virtual void Enter() override;
    virtual void Update(float dt) override;
    virtual void Exit() override;
    HUDStateTeamTargetSector &operator=(const HUDStateTeamTargetSector &) = default;

    bool _bStickHasBeenInCenter : 1;
};

}  // namespace fswth
