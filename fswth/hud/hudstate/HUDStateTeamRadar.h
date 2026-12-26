#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hudstate/HUDStateTeam.h"

namespace fswth {

class HUDStateTeamRadar : public HUDStateTeam {
public:
    virtual CRC GetStateName() override;
    HUDStateTeamRadar(const HUDStateTeamRadar &) = default;
    HUDStateTeamRadar();
    ~HUDStateTeamRadar();
    virtual void Enter() override;
    virtual void Update(float dt) override;
    virtual void Exit() override;
    HUDStateTeamRadar &operator=(const HUDStateTeamRadar &) = default;

    bool _bRadarLocked : 1;
};

}  // namespace fswth
