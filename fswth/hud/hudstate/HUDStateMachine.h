#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hudstate/HUDStateDummy.h"
#include "fswth/hud/hudstate/HUDStateGPS.h"
#include "fswth/hud/hudstate/HUDStateGrenade.h"
#include "fswth/hud/hudstate/HUDStatePrecision.h"
#include "fswth/hud/hudstate/HUDStateReplayControls.h"
#include "fswth/hud/hudstate/HUDStateTeamInactive.h"
#include "fswth/hud/hudstate/HUDStateTeamMovementCursor.h"
#include "fswth/hud/hudstate/HUDStateTeamRadar.h"
#include "fswth/hud/hudstate/HUDStateTeamSpectator.h"
#include "fswth/hud/hudstate/HUDStateTeamTargetSector.h"
#include "fswth/hud/hudstate/HUDStateVehicleInactive.h"
#include "fswth/hud/hudstate/HUDStateVehicleMove.h"
#include "fswth/hud/hudstate/HUDStateVehiclePrecision.h"
#include "fswth/hud/hudstate/HUDStateVehicleRadar.h"
#include "fswth/hud/hudstate/HUDStateVehicleSpectator.h"
#include "fswth/hud/hudstate/HUDStateVehicleTarget.h"
#include "fswth/hud/hudstate/HUDStateVehicleTargetSmoke.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

class HUDStateMachine {
public:
    HUDStateMachine(const HUDStateMachine &) = default;
    HUDStateMachine();
    ~HUDStateMachine();
    void Cleanup();
    void SetState(HUDState *pState, bool ignoreSameState);
    void SetState(CRC, bool);
    void SetStateRadial(CRC);
    void SetSystemLocked(bool);
    HUDState *GetState(CRC);
    HUDState *GetState();
    CRC GetStateRadial();
    HUDSuperstate GetSuperstate() const;
    void Update(float);
    void SetDefaultState();
    void SetDefaultTeamState();
    void SetDefaultVehicleState();
    HUDStateMachine &operator=(const HUDStateMachine &) = default;

    HUDStateDummy _HUDStateDummy;
    HUDStateGPS _HUDStateGPS;
    HUDStateGrenade _HUDStateGrenade;
    HUDStatePrecision _HUDStatePrecision;
    HUDStateTeamSpectator _HUDStateTeamSpectator;
    HUDStateTeamInactive _HUDStateTeamInactive;
    HUDStateTeamMovementCursor _HUDStateTeamMovementCursor;
    HUDStateTeamRadar _HUDStateTeamRadar;
    HUDStateVehicleRadar _HUDStateVehicleRadar;
    HUDStateTeamTargetSector _HUDStateTeamTargetSector;
    HUDStateVehicleSpectator _HUDStateVehicleSpectator;
    HUDStateVehicleInactive _HUDStateVehicleInactive;
    HUDStateVehicleMove _HUDStateVehicleMove;
    HUDStateVehicleTarget _HUDStateVehicleTarget;
    HUDStateVehicleTargetSmoke _HUDStateVehicleTargetSmoke;
    HUDStateVehiclePrecision _HUDStateVehiclePrecision;
    HUDStateReplayControls _HUDStateReplayControls;
    ZeroList<HUDState *> _HUDStateList;
    HUDState *_pState;
    CRC _InputMapName;
    bool _bSystemLocked;
};

extern local_players::PerPlayer<HUDStateMachine> g_HUDStateMachine;

}  // namespace fswth
