#include "fswth/input/InputSysDefs.h"

#include "fswth/input/InputCallbackManager.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

LogicalIDMap g_LogicalDigitalIDMap[87] = {
    {"MENU_ACTION", 0, nullptr},
    {"MENU_UP", 1, nullptr},
    {"MENU_DOWN", 2, nullptr},
    {"MENU_LEFT", 3, nullptr},
    {"MENU_RIGHT", 4, nullptr},
    {"MENU_BACK", 5, nullptr},
    {"MENU_START", 6, nullptr},
    {"MENU_DELETE", 7, nullptr},
    {"MENU_WHITE", 8, nullptr},
    {"MENU_BLACK", 9, nullptr},
    {"MENU_YBUTTON", 10, nullptr},
    {"MENU_BBUTTON", 11, nullptr},
    {"MENU_LEFTTRIGGER", 12, nullptr},
    {"MENU_RIGHTTRIGGER", 13, nullptr},
    {"MENU_LTHUMB", 14, nullptr},
    {"MENU_RTHUMB", 15, nullptr},
    {"MENU_KEYBOARD", 16, nullptr},
    {"MENU_MOUSECLICK", 17, nullptr},
    {"MENU_MOUSEDOUBLECLICK", 18, nullptr},
    {"MENU_MOUSELDOWN", 19, nullptr},
    {"MENU_DMOUSEMOVE", 20, nullptr},
    {"MENU_REFRESH", 21, nullptr},
    {"START_00", 22, nullptr},
    {"START_01", 23, nullptr},
    {"START_02", 24, nullptr},
    {"START_03", 25, nullptr},
    {"SKIP_VIDEO", 26, nullptr},
    {"REPLAY_PLAY_PAUSE", 27, InputActionReplayPlayPause},
    {"REPLAY_CAMERA", 28, InputActionReplayCamera},
    {"REPLAY_CHANGE_SPEED", 29, InputActionReplayChangeSpeed},
    {"REPLAY_OPEN_MENU", 30, InputActionReplayOpenMenu},
    {"REPLAY_VIEW_NEXT_SOLDIER", 31, InputActionReplayViewNextSoldier},
    {"REPLAY_TOGGLE_FULLSCREEN", 32, InputActionReplayToggleFullscreen},
    {"REPLAY_PLAY", 33, InputActionReplayPlay},
    {"REPLAY_PAUSE", 34, InputActionReplayPause},
    {"REPLAY_RESTART", 35, InputActionReplayRestart},
    {"REPLAY_ZOOM", 36, InputActionReplayZoom},
    {"REPLAY_JUMPTIME_OFF", 37, InputActionReplayJumpTimeOff},
    {"REPLAY_JUMPTIME_ON", 38, InputActionReplayJumpTimeOn},
    {"REPLAY_QUIT", 39, InputActionReplayQuit},
    {"REPLAY_OPEN_RADAR", 40, InputActionReplayOpenRadar},
    {"REPLAY_CLOSE_RADAR", 41, InputActionReplayCloseRadar},
    {"REPLAY_RADAR_SELECT", 42, InputActionReplayRadarSelect},
    {"GPS_REQUEST_RECON", 43, InputActionRequestRecon},
    {"RADIAL_MENU", 44, InputActionRadialMenu},
    {"RADIAL_DIRECTION", 45, InputActionRadialSelectDirection},
    {"RADIAL_SELECT", 46, InputActionRadialSelect},
    {"RADIAL_TOGGLE", 47, InputActionRadialToggle},
    {"RADIAL_CANCEL", 48, InputActionRadialCancel},
    {"RADIAL_HELD_BUTTON", 49, nullptr},
    {"RADAR_CHANGE_MODE", 50, InputActionRadarChangeMode},
    {"RADAR_CHANGE_FACTION", 51, InputActionRadarChangeFaction},
    {"RADAR_SELECT", 52, InputActionRadarSelect},
    {"RADAR_SELECT_CHARACTER", 53, InputActionRadarSelectCharacter},
    {"RADAR_ZOOM", 54, InputActionRadarZoom},
    {"VEHICLE_MOVE_ORDER", 55, InputActionVehicleMoveOrder},
    {"VEHICLE_FIRE_ORDER", 56, InputActionVehicleFireOrder},
    {"SEND_PING", 57, InputActionSendPing},
    {"SELECT_GRENADE", 58, InputActionSelectGrenadeType},
    {"GRENADE_LINE_DRIVE", 59, nullptr},
    {"GRENADE_TOGGLE_AXIS", 60, InputActionGrenadeCursorToggleAxis},
    {"GRENADE_THROW", 61, InputActionThrowGrenade},
    {"PRECISION_TAKE_SHOT", 62, InputActionPrecisionFireShot},
    {"SWITCH_TEAM", 63, InputActionSelectTeam},
    {"FIRE_SECTOR", 64, InputActionTeamFireOrder},
    {"SELECT_SOLDIER", 65, InputActionSelectDPadDirection},
    {"ZOOM", 66, InputActionCameraZoom},
    {"CANCEL_ORDER", 67, InputActionCancelOrder},
    {"TAKE_COVER", 68, InputActionTakeCover},
    {"SET_FALLBACK", 69, InputActionSetFallBackPos},
    {"FALLBACK", 70, InputActionFallBack},
    {"MOVE_ORDER", 71, InputActionTeamMoveOrder},
    {"SWITCH_MOVE_TEAM", 72, InputActionSelectTeamForMove},
    {"FIRE_ORDER", 73, InputActionTeamFireOrder},
    {"STATE_CHANGE", 74, InputActionSetHUDState},
    {"SET_INPUT_MAP", 75, InputActionSetInputMap},
    {"FACE_DIRECTION", 76, InputActionFaceDirection},
    {"RELOAD", 77, InputActionForceReload},
    {"OPEN_CURSOR_AT_SOLDIER", 78, InputActionOpenCursorAtSoldier},
    {"SPLIT_TEAM", 79, InputActionSplitTeam},
    {"REGROUP_TEAM", 80, InputActionRegroupTeam},
    {"TOGGLE_IN_GROUP", 81, InputActionToggleInGroup},
    {"TOGGLE_POSSE_ORDER", 82, InputActionTogglePosseOrder},
    {"CLEAR_BUTTON_STATUS", 83, InputActionClearButtonStatus},
    {"COMMON_PAUSE_MENU", 84, nullptr},
    {"COMMON_REPORTING_MENU", 85, nullptr},
    {"COMMON_CHAT", 86, nullptr},
};

LogicalIDMap g_DebugLogicalDigitalIDMap[24] = {
    {"DEBUG_UP", 0, nullptr},
    {"DEBUG_DOWN", 1, nullptr},
    {"DEBUG_LEFT", 2, nullptr},
    {"DEBUG_RIGHT", 3, nullptr},
    {"DEBUG_START", 4, nullptr},
    {"DEBUG_BACK", 5, nullptr},
    {"DEBUG_LTHUMB", 6, nullptr},
    {"DEBUG_RTHUMB", 7, nullptr},
    {"DEBUG_A", 8, nullptr},
    {"DEBUG_B", 9, nullptr},
    {"DEBUG_X", 10, nullptr},
    {"DEBUG_Y", 11, nullptr},
    {"DEBUG_BLACK", 12, nullptr},
    {"DEBUG_WHITE", 13, nullptr},
    {"DEBUG_STICK2_LEFT", 14, nullptr},
    {"DEBUG_STICK2_RIGHT", 15, nullptr},
    {"DEBUG_STICK2_UP", 16, nullptr},
    {"DEBUG_STICK2_DOWN", 17, nullptr},
    {"DEBUG_CONTROLS_COMBO_0", 18, nullptr},
    {"DEBUG_CONTROLS_COMBO_1", 19, nullptr},
    {"DEBUG_CONTROLS_DEBUG_CAMERA", 20, nullptr},
    {"DEBUG_CONTROLS_DEBUG_DISPLAY", 21, nullptr},
    {"DEBUG_DISPLAY_FOCUS", 22, nullptr},
    {"DEBUG_CONTROLS_GOD_MODE", 23, nullptr},
};

LogicalIDMap g_LogicalAnalogIDMap[19] = {
    {"CAMERA", 0, InputActionCameraAxis},
    {"CAMERA_ZOOM_ANALOG", 1, InputActionCameraZoomAnalog},
    {"GPS_ZOOM", 2, InputActionGPSZoom},
    {"GPS_PAN", 3, InputActionGPSPan},
    {"MENU_X", 4, nullptr},
    {"MENU_Y", 5, nullptr},
    {"MENU_Z", 6, nullptr},
    {"RADAR_AXIS", 7, InputActionRadarAxis},
    {"TARGET_CURSOR_AXIS", 8, InputActionTargetCursorAxis},
    {"MOVE_CURSOR_AXIS", 9, InputActionMoveCursorAxis},
    {"GRENADE_CURSOR_AXIS", 10, InputActionGrenadeCursorAxis},
    {"GRENADE_CURSOR_SECONDARY_AXIS", 11, InputActionGrenadeCursorSecondaryAxis},
    {"PRECISION_CURSOR_AXIS", 12, InputActionPrecisionCursorAxis},
    {"VEHICLE_MOVE_CURSOR_AXIS", 13, InputActionVehicleMoveCursorAxis},
    {"MENU_MOUSEMOVE", 14, nullptr},
    {"MOUSE_X", 15, nullptr},
    {"MOUSE_Y", 16, nullptr},
    {"MOUSE_WHEEL", 17, nullptr},
    {"RADAR_ZOOM_ANALOG", 18, InputActionRadarZoomAnalog},  // of the PC version
};

LogicalIDMap g_DebugLogicalAnalogIDMap[9] = {
    {"DEBUG_LSTICK_X", 0, nullptr},
    {"DEBUG_LSTICK_Y", 1, nullptr},
    {"DEBUG_RSTICK_X", 2, nullptr},
    {"DEBUG_RSTICK_Y", 3, nullptr},
    {"DEBUG_LTRIG", 4, nullptr},
    {"DEBUG_RTRIG", 5, nullptr},
    {"DEBUG_MOUSE_X", 6, nullptr},
    {"DEBUG_MOUSE_Y", 7, nullptr},
    {"DEBUG_MOUSE_WHEEL", 8, nullptr},
};

InputIDDef s_InputIDDef[38] = {
    {"up", {0}, 10, false},
    {"down", {1}, 10, false},
    {"left", {2}, 10, false},
    {"right", {3}, 10, false},
    {"START", {4}, 10, false},
    {"BACK", {5}, 10, false},
    {"Action", {8}, 10, false},
    {"Cancel", {9}, 10, false},
    {"X", {10}, 10, false},
    {"y", {11}, 10, false},
    {"LTRIG", {14}, 10, false},
    {"RTRIG", {15}, 10, false},
    {"XTRA0", {12}, 10, false},
    {"XTRA1", {13}, 10, false},
    {"LTHUMB", {6}, 10, false},
    {"RTHUMB", {7}, 10, false},
    {"LSTICK_LEFT", {16}, 10, false},
    {"LSTICK_RIGHT", {17}, 10, false},
    {"LSTICK_UP", {18}, 10, false},
    {"LSTICK_DOWN", {19}, 10, false},
    {"RSTICK_LEFT", {20}, 10, false},
    {"RSTICK_RIGHT", {21}, 10, false},
    {"RSTICK_UP", {22}, 10, false},
    {"RSTICK_DOWN", {23}, 10, false},
    {"START_00", {4}, 0, false},
    {"START_01", {4}, 1, false},
    {"START_02", {4}, 2, false},
    {"START_03", {4}, 3, false},
    {"ACTION_00", {8}, 0, false},
    {"ACTION_01", {8}, 1, false},
    {"ACTION_02", {8}, 2, false},
    {"ACTION_03", {8}, 3, false},
    {"LSTICK_X", {8}, 10, true},
    {"LSTICK_Y", {9}, 10, true},
    {"RSTICK_X", {10}, 10, true},
    {"RSTICK_Y", {11}, 10, true},
    {"LTRIG_A", {6}, 10, true},
    {"RTRIG_A", {7}, 10, true},
};

InputIDDef *GetInputIDDef(CRC nameCRC) {
    for (InputIDDef &def : s_InputIDDef)
        if (def._NameCRC == nameCRC)
            return &def;
    return nullptr;
}

InputIDDef *GetInputIDDefDigital(unsigned char devideID, unsigned short digID) {
    for (InputIDDef &def : s_InputIDDef)
        if (!def._bAnalog && def._DeviceID == devideID && def._DigitalID == digID)
            return &def;
    return nullptr;
}

LogicalIDMap *GetLogicalIDMapItem(LogicalIDMap *IDMap, int size, CRC name) {
    for (int i = 0; i < size; i++)
        if (IDMap[i]._Name == name)
            return &IDMap[i];
    return nullptr;
}

template <int N>
static LogicalIDMap *FindItem(LogicalIDMap (&IDMap)[N], CRC name) {
    return GetLogicalIDMapItem(IDMap, N, name);
}

int GetLogicalID(CRC name, bool *pDebug) {
    LogicalIDMap *pItem = FindItem(g_LogicalDigitalIDMap, name);
    if (!pItem)
        pItem = FindItem(g_LogicalAnalogIDMap, name);
    if (pItem)
        return pItem->_id;
    pItem = FindItem(g_DebugLogicalDigitalIDMap, name);
    if (!pItem)
        pItem = FindItem(g_DebugLogicalAnalogIDMap, name);
    if (pDebug)
        *pDebug = pItem != nullptr;
    return pItem ? pItem->_id : -1;
}

bool (*GetInputCallback(CRC name))(int, int, int, CRC, bool, float) {
    LogicalIDMap *pItem = FindItem(g_LogicalDigitalIDMap, name);
    if (!pItem)
        pItem = FindItem(g_DebugLogicalDigitalIDMap, name);
    if (!pItem)
        pItem = FindItem(g_LogicalAnalogIDMap, name);
    if (!pItem)
        pItem = FindItem(g_DebugLogicalAnalogIDMap, name);
    return pItem ? pItem->_fn : nullptr;
}

bool (*GetInputCallback(int id, bool analog, bool debug))(int, int, int, CRC, bool, float) {
    if (analog)
        return (debug ? g_DebugLogicalAnalogIDMap : g_LogicalAnalogIDMap)[id]._fn;
    return (debug ? g_DebugLogicalDigitalIDMap : g_LogicalDigitalIDMap)[id]._fn;
}

}  // namespace fswth
