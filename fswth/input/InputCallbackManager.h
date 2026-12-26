#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

enum InputCallbackType : int {
    eInputCallbackTestActionCB, eInputCallbackInputActionCB,
};

class InputCallback {
public:
    bool (*GetTestActionCB())();

    InputCallbackType _eType;
    CRC _Name;
    void *_pPtr;
};

class InputCallbackManager {
public:
    InputCallbackManager(const InputCallbackManager &) = default;
    InputCallbackManager();
    ~InputCallbackManager();
    static InputCallbackManager &Get();
    bool (*GetTestActionCB(CRC))();
    void AddCallback(InputCallback &callback);
    InputCallback *GetCallback(CRC);
    InputCallbackManager &operator=(const InputCallbackManager &) = default;

    ZeroList<InputCallback> _CallbackList;
};

class RegisterInputCallback {
public:
    RegisterInputCallback(InputCallbackType etype, CRC, void *);
    RegisterInputCallback();
};

bool ActionCallback();
bool ActionNoBlockCallback();
bool CineractiveActionCallback();
bool CursorActionCallback();
bool UnitCursorActionCallback();
bool UnitActionCallback();
bool UnitActionNoBlockCallback();
bool TeamActionCallback();
bool FragGrenadeActionCallback();
bool SmokeGrenadeActionCallback();
bool VehicleActionCallback();
bool SquadActionCallback();
bool OpForActionCallback();
bool MultiplayerActionCallback();
bool SoloActionCallback();
bool PermanentSpectatorActionCallback();
bool InputActionThrowGrenade(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionSetFallBackPos(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionFallBack(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionTeamMoveOrder(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionSelectTeamForMove(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionTeamFireOrder(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionSelectTeam(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionSelectBuddyTeam(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionSetInputMap(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionSetHUDState(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionReplayPlayPause(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionReplayCamera(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionReplayChangeSpeed(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionReplayOpenMenu(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionReplayViewNextSoldier(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionReplayToggleFullscreen(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionReplayPlay(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionReplayPause(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionReplayRestart(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionReplayZoom(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionReplayJumpTimeOn(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionReplayJumpTimeOff(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionReplayQuit(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionReplayOpenRadar(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionReplayCloseRadar(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionRadialMenu(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionRequestRecon(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionGPSZoom(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionGPSPan(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionGrenadeThrow(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionPrecisionFireShot(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionSwitchTeam(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionFaceDirection(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionRadarChangeMode(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionRadarChangeFaction(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionReplayRadarSelect(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionRadarSelect(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionRadarSelectCharacter(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionRadarZoom(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionRadarZoomAnalog(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionCameraAxis(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionRadarAxis(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionTargetCursorAxis(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionMoveCursorAxis(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionGrenadeCursorAxis(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionGrenadeCursorSecondaryAxis(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionGrenadeCursorToggleAxis(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionPrecisionCursorAxis(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionVehicleMoveCursorAxis(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionRadarSwitchTeam(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionCancelOrder(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionTakeCover(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionSelectDPadDirection(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionSelectGrenadeType(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionCameraZoom(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionCameraZoomAnalog(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionVehicleMoveOrder(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionSendPing(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionVehicleFireOrder(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionRadialSelect(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionRadialCancel(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionRadialToggle(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionRadialSelectDirection(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionClearButtonStatus(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionSplitTeam(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionRegroupTeam(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionForceReload(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionOpenCursorAtSoldier(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionToggleInGroup(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);
bool InputActionTogglePosseOrder(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float);

}  // namespace fswth
