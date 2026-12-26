#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hudstate/HUDStateTeam.h"
#include "fswth/spawning/CAITeamHandle.h"

namespace fswth {

class HUDStateTeamMovementCursor : public HUDStateTeam {
public:
    virtual CRC GetStateName() override;
    HUDStateTeamMovementCursor(const HUDStateTeamMovementCursor &) = default;
    HUDStateTeamMovementCursor();
    ~HUDStateTeamMovementCursor();
    virtual void Enter() override;
    virtual void Update(float dt) override;
    virtual void Exit() override;
    void SetActive(bool);
    bool IsActive();
    void SetTeamSelection(CAITeamHandle);
    CAITeamHandle GetTeamSelection();
    void SetBuddyTeamSelection(BuddyTeam);
    BuddyTeam GetBuddyTeamSelection();
    HUDStateTeamMovementCursor &operator=(const HUDStateTeamMovementCursor &) = default;

    bool _bLeaveCursorOpen : 1;
    CAITeamHandle _TeamSel;
    BuddyTeam _BuddyTeamSel;
    bool _bStateActive : 1;
};

extern float TUNE_PING_VERT_OFFSET;

}  // namespace fswth
