#pragma once
#include "fswth/fwd.h"

namespace fswth {

enum HUDSuperstate : int {
    HUD_SUPERSTATE_NONE, HUD_SUPERSTATE_TEAM, HUD_SUPERSTATE_SOLDIER, HUD_SUPERSTATE_POINT_FIRE, HUD_SUPERSTATE_GPS,
    HUD_SUPERSTATE_RESPAWN, HUD_SUPERSTATE_PRECISION, HUD_SUPERSTATE_GRENADE, HUD_SUPERSTATE_GRENADE_PICK_TYPE,
    HUD_SUPERSTATE_VEHICLE, HUD_SUPERSTATE_REPLAY,
};

class HUDState {
public:
    virtual void Cleanup();
    virtual CRC GetStateName() = 0;
    virtual HUDSuperstate GetSuperstate() const = 0;
    virtual void EnterSuperstate() = 0;
    virtual void ExitSuperstate() = 0;
    virtual void Enter() = 0;
    virtual void Update(float) = 0;
    virtual void Exit() = 0;
    virtual void SetInputMap();
    virtual void ReleaseInputMap();
    virtual void SetStateLocked(bool bLocked);
    virtual bool IsStateLocked();
    HUDState(const HUDState &) = default;
    HUDState();
    ~HUDState() = default;
    HUDState &operator=(const HUDState &) = default;

    bool _bStateLocked;
};

}  // namespace fswth
