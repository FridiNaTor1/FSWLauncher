#include "fswth/input/InputSysMouse.h"

#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <vector>

#include "fswth/camera/CameraManager.h"
#include "fswth/camera/CameraMisc.h"
#include "fswth/camera/CameraTune.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/cursors/HUDCursorVehicleMove.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/hud_indicators/HUDRadar.h"
#include "fswth/hud/hud_indicators/HUDRadialMenu.h"
#include "fswth/hud/hud_misc/ReplayDisplay.h"
#include "fswth/input/InputSysBindings.h"
#include "fswth/input/InputSysDefs.h"
#include "fswth/input/InputSysManager.h"
#include "fswth/input/InputSysMapDescription.h"
#include "fswth/input/InputSysTouch.h"
#include "fswth/libraries/input/Input.h"
#include "fswth/libraries/input/InputDevice.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/display.h"
#include "fswth/runtime/player_devices.h"
#include "fswth/runtime/split_screen.h"
#include "platform/input_frame.h"
#include "platform/pad.h"
#include "platform/window.h"

namespace fswth::mission_mouse {

Settings g_Settings;

using namespace bindings;

// The commands are buttons of the two devices too, behind the keys and the three buttons they have
constexpr int KEYS = SDL_NUM_SCANCODES, MOUSE_BUTTONS = 3;
static_assert(KEYS + COMMAND_COUNT <= InputSysManager::KEYBOARD_SIZE && MOUSE_BUTTONS + COMMAND_COUNT <= InputSysManager::MOUSE_SIZE);

// Inputs of the table below: what the player gives a key, a key that stays, or one of these
enum MouseInput : int { LMB, RMB, MMB, MOVE_X = 0x100, MOVE_Y, WHEEL };
struct Source {
    Source(Command command) : command(command) {}
    Source(SDL_Scancode key) : key(key) {}
    Source(MouseInput mouse) : mouse(mouse) {}
    int command = -1, key = -1, mouse = -1;
};

struct Step {
    const char *test, *event, *id, *param;
};
struct Line {
    const char *map;
    std::vector<Source> inputs;
    const char *tag;  // the name the action has for other assignments
    std::vector<Step> steps;
};

static std::vector<Line> GetLines() {
    const Step CLOSE{"Action", "DOWN", "STATE_CHANGE", "Default"}, DONE{"Action", "HOLD", "CLEAR_BUTTON_STATUS", "0"};
    const Step CURRENT{"Action", "DOWN", "SWITCH_MOVE_TEAM", "Current_Buddy"};
    std::vector<Line> lines = {
        {"COMMON", {PAUSE}, "ePause", {{"ActionNoBlock", "DOWN", "COMMON_PAUSE_MENU", "0"}}},
        {"COMMON", {REPORTS}, "eReports", {{"Action", "DOWN", "COMMON_REPORTING_MENU", "0"}}},

        {"GAMEPLAY_COMMON", {SOLDIER_UP}, "eTLSelect", {{"UnitActionNoBlock", "DOWN", "SELECT_SOLDIER", "up"}}},
        {"GAMEPLAY_COMMON", {SOLDIER_DOWN}, "eRSelect", {{"UnitActionNoBlock", "DOWN", "SELECT_SOLDIER", "down"}}},
        {"GAMEPLAY_COMMON", {SOLDIER_LEFT}, "eGSelect", {{"UnitActionNoBlock", "DOWN", "SELECT_SOLDIER", "left"}}},
        {"GAMEPLAY_COMMON", {SOLDIER_RIGHT}, "eARSelect", {{"UnitActionNoBlock", "DOWN", "SELECT_SOLDIER", "right"}}},
        {"GAMEPLAY_COMMON", {ZOOM}, "eZoom",
                {{"Action", "DOWN", "ZOOM", "in"}, {"Action", "UP", "ZOOM", "out"}}},

        {"TEAM_COMMON", {SWITCH_TEAMS}, "eSwitchTeams",
                {{"ActionNoBlock", "HOLD", "STATE_CHANGE", "HUDStateTeamRadar"}, DONE}},
        {"TEAM_COMMON", {AIM}, "ePrecisionFire",
                {{"UnitAction", "HOLD", "STATE_CHANGE", "HUDStatePrecision"},
                        {"UnitAction", "HOLD", "CLEAR_BUTTON_STATUS", "0"}}},
        {"TEAM_COMMON", {FRAG}, "eFragGrenade", {{"FragGrenadeAction", "DOWN", "SELECT_GRENADE", "frag"},
                {"FragGrenadeAction", "DOWN", "STATE_CHANGE", "HUDStateGrenade"}}},
        {"TEAM_COMMON", {SMOKE}, "eSmokeGrenade", {{"SmokeGrenadeAction", "DOWN", "SELECT_GRENADE", "smoke"},
                {"SmokeGrenadeAction", "DOWN", "STATE_CHANGE", "HUDStateGrenade"}}},

        {"HUDStateTeamInactive", {FIRE_MENU}, "eFireSector",
                {{"UnitAction", "DOWN", "RADIAL_MENU", "TeamPickTargeting"}}},
        {"HUDStateTeamInactive", {MOVE_CURSOR}, "eMoveCursor",
                {{"UnitCursorAction", "DOWN", "STATE_CHANGE", "HUDStateTeamMovementCursor"}}},
        {"HUDStateTeamInactive", {RELOAD_MENU}, "eReloadMenu", {{"TeamAction", "DOWN", "RADIAL_MENU", "TeamNoMove"}}},
        {"HUDStateTeamInactive", {COVER_MENU}, "eCancel",
                {{"UnitCursorAction", "DOWN", "RADIAL_MENU", "TeamPickCover"}}},

        {"HUDStateTeamTargetSector", {CONFIRM}, "eFireCursor",
                {{"Action", "DOWN", "RADIAL_MENU", "TeamPickFireOrder"}, CLOSE}},
        {"HUDStateTeamTargetSector", {MOVE_CURSOR}, "eMoveCursor",
                {{"UnitCursorAction", "DOWN", "STATE_CHANGE", "HUDStateTeamMovementCursor"}}},
        {"HUDStateTeamTargetSector", {CANCEL}, "eCancel", {CLOSE}},
        {"HUDStateTeamTargetSector", {TEAM1}, "eAction2", {{"SquadAction", "DOWN", "FIRE_ORDER", "buddyteam1"},
                {"SquadAction", "DOWN", "STATE_CHANGE", "Default"}, {"OpForAction", "DOWN", "TOGGLE_IN_GROUP", "0"}}},
        {"HUDStateTeamTargetSector", {TEAM2}, "eAction3", {{"SquadAction", "DOWN", "FIRE_ORDER", "buddyteam2"},
                {"SquadAction", "DOWN", "STATE_CHANGE", "Default"}, {"OpForAction", "DOWN", "TOGGLE_POSSE_ORDER", "0"}}},

        {"HUDStateTeamMovementCursor", {CONFIRM}, "eFireCursor",
                {CURRENT, {"SquadAction", "DOWN", "RADIAL_MENU", "TeamPickMove"},
                        {"OpForAction", "DOWN", "RADIAL_MENU", "OpforTeamPickMove"}, CLOSE}},
        {"HUDStateTeamMovementCursor", {ORDER_TYPE}, "eTeamSelect",
                {{"SquadAction", "DOWN", "RADIAL_MENU", "TeamPickMoveFireTeams"},
                        {"OpForAction", "DOWN", "RADIAL_MENU", "TeamPickMoveOpFor"}}},
        {"HUDStateTeamMovementCursor", {CANCEL}, "eCancel", {CLOSE}},
        {"HUDStateTeamMovementCursor", {HOT_MOVE}, "eHotMove",
                {CURRENT, {"Action", "DOWN", "MOVE_ORDER", "hot"}, CLOSE}},

        {"HUDStateGrenade", {CONFIRM}, "eFireCursor",
                {{"Action", "DOWN", "RADIAL_MENU", "GrenadePickTypeThrow"}}},
        {"HUDStateGrenade", {CANCEL, LEAVE}, "eCancel", {CLOSE}},
        {"HUDStateGrenade", {GRENADE_AXIS}, "eGrenadeAxis", {{"Action", "DOWN", "GRENADE_TOGGLE_AXIS", "0"}}},
        {"HUDStateGrenade", {FRAG}, "eFragGrenade", {{"FragGrenadeAction", "DOWN", "SELECT_GRENADE", "frag"}}},
        {"HUDStateGrenade", {SMOKE}, "eSmokeGrenade",
                {{"SmokeGrenadeAction", "DOWN", "SELECT_GRENADE", "smoke"}}},
        {"HUDStateGrenade", {MOVE_X}, "", {{"CursorAction", "ANALOG", "GRENADE_CURSOR_AXIS", "XMOUSE"}}},
        {"HUDStateGrenade", {MOVE_Y}, "", {{"CursorAction", "ANALOG", "GRENADE_CURSOR_AXIS", "YMOUSE"}}},
        {"HUDStateGrenade", {WHEEL}, "", {{"CursorAction", "ANALOG", "GRENADE_CURSOR_SECONDARY_AXIS", "WMOUSE"}}},

        {"HUDStatePrecision", {CONFIRM}, "eFireCursor",
                {{"Action", "DOWN", "PRECISION_TAKE_SHOT", "0"}}},
        {"HUDStatePrecision", {CANCEL}, "eCancel", {CLOSE}},

        {"VEHICLE_COMMON", {SWITCH_TEAMS}, "eSwitchTeams",
                {{"ActionNoBlock", "HOLD", "STATE_CHANGE", "HUDStateVehicleRadar"}, DONE}},
        {"VEHICLE_COMMON", {AIM}, "ePrecisionFire",
                {{"UnitAction", "HOLD", "STATE_CHANGE", "HUDStateVehiclePrecision"},
                        {"UnitAction", "HOLD", "CLEAR_BUTTON_STATUS", "0"}}},
        {"VEHICLE_COMMON", {SMOKE}, "eSmokeGrenade",
                {{"UnitAction", "DOWN", "STATE_CHANGE", "HUDStateVehicleTargetSmoke"}}},
        {"HUDStateVehicleInactive", {FIRE_MENU}, "eFireCursor",
                {{"UnitAction", "DOWN", "RADIAL_MENU", "VehiclePickTargeting"}}},
        {"HUDStateVehicleInactive", {MOVE_CURSOR}, "eMoveCursor",
                {{"UnitCursorAction", "DOWN", "STATE_CHANGE", "HUDStateVehicleMove"}}},
        {"HUDStateVehicleInactive", {STOP_VEHICLE}, "eCancel", {{"Action", "DOWN", "CANCEL_ORDER", "0"}}},
        {"HUDStateVehicleMove", {CONFIRM}, "eFireCursor",
                {{"Action", "DOWN", "VEHICLE_MOVE_ORDER", "0"}, CLOSE}},
        {"HUDStateVehicleMove", {CANCEL, LEAVE}, "eCancel", {CLOSE}},
        {"HUDStateVehiclePrecision", {CONFIRM}, "eFireCursor",
                {{"Action", "DOWN", "VEHICLE_FIRE_ORDER", "precision"}}},
        {"HUDStateVehiclePrecision", {CANCEL}, "eCancel", {CLOSE}},
        {"HUDStateVehicleTarget", {CONFIRM}, "eFireCursor",
                {{"Action", "DOWN", "VEHICLE_FIRE_ORDER", "sector"}, CLOSE}},
        {"HUDStateVehicleTarget", {CANCEL, LEAVE}, "eCancel", {CLOSE}},
        {"HUDStateVehicleTargetSmoke", {CONFIRM}, "eFireCursor",
                {{"Action", "DOWN", "VEHICLE_FIRE_ORDER", "smoke"}, CLOSE}},
        {"HUDStateVehicleTargetSmoke", {CANCEL, LEAVE}, "eCancel", {CLOSE}},

        {"HUDStateGPS", {SDL_SCANCODE_X}, "", {{"Action", "DOWN", "GPS_REQUEST_RECON", "0"}}},
        {"HUDStateGPS", {SDL_SCANCODE_BACKSPACE, CANCEL}, "eCancel", {CLOSE}},
        {"HUDStateGPS", {WHEEL}, "", {{"Action", "ANALOG", "GPS_ZOOM", "Y_AXIS"}}},
        {"HUDStateGPS", {MOVE_X}, "", {{"Action", "ANALOG", "GPS_PAN", "X_AXIS"}}},
        {"HUDStateGPS", {MOVE_Y}, "", {{"Action", "ANALOG", "GPS_PAN", "Y_AXIS"}}},

        {"RADAR_COMMON", {SWITCH_TEAMS}, "eSwitchTeams", {{"ActionNoBlock", "UP", "RADAR_SELECT", "0"}}},
        {"RADAR_COMMON", {CONFIRM}, "", {{"ActionNoBlock", "DOWN", "RADAR_SELECT", "click"}}},
        {"RADAR_COMMON", {ORDER_TYPE}, "eTeamSelect", {{"OpForAction", "DOWN", "RADAR_CHANGE_MODE", "0"},
                {"PermanentSpectatorAction", "DOWN", "RADAR_CHANGE_FACTION", "0"}}},
        {"RADAR_COMMON", {SDL_SCANCODE_ESCAPE, CANCEL}, "",
                {{"ActionNoBlock", "DOWN", "STATE_CHANGE", "Default"}}},
        {"SPAWN_COMMON", {SWITCH_TEAMS}, "eSwitchTeams", {{"Action", "DOWN", "RADAR_CHANGE_MODE", "0"}, DONE}},
        {"SPAWN_COMMON", {CONFIRM}, "", {{"ActionNoBlock", "DOWN", "RADAR_SELECT", "click"}}},
        {"SPAWN_COMMON", {SDL_SCANCODE_ESCAPE, CANCEL}, "",
                {{"ActionNoBlock", "DOWN", "STATE_CHANGE", "Default"}}},
        {"SPAWN_COMMON", {SOLDIER_LEFT}, "", {{"Action", "HOLD", "RADAR_SELECT_CHARACTER", "left"}}},
        {"SPAWN_COMMON", {SOLDIER_RIGHT}, "", {{"Action", "HOLD", "RADAR_SELECT_CHARACTER", "right"}}},

        {"RADIAL_MENU", {CONFIRM}, "", {{"Action", "DOWN", "RADIAL_SELECT", "Select"}}},
        {"RADIAL_MENU", {CANCEL, LEAVE}, "eCancel", {{"Action", "DOWN", "RADIAL_CANCEL", "0"}}},
        {"RADIAL_MENU", {TEAM1}, "eAction2", {{"Action", "DOWN", "RADIAL_SELECT", "Alt1"}}},
        {"RADIAL_MENU", {TEAM2}, "eAction3", {{"Action", "DOWN", "RADIAL_SELECT", "Alt2"}}},

        {"REPLAY_DISPLAY", {SDL_SCANCODE_P, SDL_SCANCODE_SPACE}, "", {{"CineractiveAction", "DOWN", "REPLAY_PAUSE", "0"}}},
        {"REPLAY_DISPLAY", {SDL_SCANCODE_Q, SDL_SCANCODE_ESCAPE}, "", {{"CineractiveAction", "DOWN", "REPLAY_QUIT", "0"}}},
        {"REPLAY_DISPLAY", {SDL_SCANCODE_TAB}, "", {{"Action", "DOWN", "REPLAY_VIEW_NEXT_SOLDIER", "0"}}},
        {"REPLAY_DISPLAY", {SDL_SCANCODE_F}, "", {{"CineractiveAction", "DOWN", "REPLAY_TOGGLE_FULLSCREEN", "0"}}},
        {"REPLAY_DISPLAY", {SDL_SCANCODE_J}, "", {{"CineractiveAction", "DOWN", "REPLAY_JUMPTIME_ON", "0"},
                {"CineractiveAction", "UP", "REPLAY_JUMPTIME_OFF", "0"}}},
        {"REPLAY_DISPLAY", {SDL_SCANCODE_E}, "", {{"CineractiveAction", "DOWN", "REPLAY_PLAY", "0"}}},
        {"REPLAY_DISPLAY", {SDL_SCANCODE_R}, "", {{"CineractiveAction", "DOWN", "REPLAY_RESTART", "0"}}},
        {"REPLAY_DISPLAY", {SDL_SCANCODE_Z, ZOOM}, "eZoom",
                {{"Action", "DOWN", "REPLAY_ZOOM", "in"}, {"Action", "UP", "REPLAY_ZOOM", "out"}}},
        {"REPLAY_RADAR", {SDL_SCANCODE_RETURN}, "", {{"ActionNoBlock", "DOWN", "REPLAY_RADAR_SELECT", "0"}}},
        {"REPLAY_RADAR", {LMB}, "", {{"ActionNoBlock", "DOWN", "REPLAY_RADAR_SELECT", "click"}}},
        {"REPLAY_RADAR", {SDL_SCANCODE_ESCAPE, SDL_SCANCODE_SPACE, RMB}, "",
                {{"ActionNoBlock", "DOWN", "REPLAY_CLOSE_RADAR", "0"}}},
    };
    // The orders that need no cursor
    const std::vector<Step> interact = {CURRENT, {"Action", "DOWN", "MOVE_ORDER", "special"}, CLOSE};
    const std::vector<Step> cover = {{"TeamAction", "DOWN", "TAKE_COVER", "0"}, CLOSE};
    const std::vector<Step> setFallback = {{"TeamAction", "DOWN", "SET_FALLBACK", "0"}};
    const std::vector<Step> fallback = {{"TeamAction", "DOWN", "FALLBACK", "0"}, CLOSE};
    for (const char *map : {"TEAM_COMMON", "HUDStateGrenade"}) {
        lines.push_back({map, {INTERACT}, "eInteract", interact});
        lines.push_back({map, {TAKE_COVER}, "eTakeCover", cover});
        lines.push_back({map, {SET_FALLBACK}, "eSetFallback", setFallback});
        lines.push_back({map, {FALLBACK}, "eFallback", fallback});
    }
    for (const Command team : {TEAM1, TEAM2})
        lines.push_back({"HUDStateTeamMovementCursor", {team}, team == TEAM1 ? "eAction2" : "eAction3",
                {{"SquadAction", "DOWN", "SWITCH_MOVE_TEAM", "Current"},
                        {"SquadAction", "DOWN", "SWITCH_MOVE_TEAM", team == TEAM1 ? "BuddyTeam1" : "BuddyTeam2"},
                        {"SquadAction", "DOWN", "RADIAL_MENU", "TeamPickMove"},
                        {"OpForAction", "DOWN", "MOVE_ORDER", team == TEAM1 ? "group" : "posse"}, CLOSE}});
    for (const char *map : {"HUDStateTeamInactive", "HUDStateVehicleInactive", "HUDStateGrenade"}) {
        lines.push_back({map, {TEAM1}, "eAction2", {{"OpForAction", "DOWN", "TOGGLE_IN_GROUP", "0"}}});
        lines.push_back({map, {TEAM2}, "eAction3", {{"OpForAction", "DOWN", "TOGGLE_POSSE_ORDER", "0"}}});
    }
    // The aim is up when its button goes up
    for (const char *map : {"HUDStatePrecision", "HUDStateVehiclePrecision"}) {
        lines.push_back({map, {AIM}, "ePrecisionFire", {{"Action", "UP", "STATE_CHANGE", "Default"}}});
        lines.push_back({map, {MOVE_X}, "", {{"CursorAction", "ANALOG", "PRECISION_CURSOR_AXIS", "XMOUSE"}}});
        lines.push_back({map, {MOVE_Y}, "", {{"CursorAction", "ANALOG", "PRECISION_CURSOR_AXIS", "YMOUSE"}}});
    }
    // Where no cursor takes the mouse it turns the camera
    for (const char *map : {"HUDStateTeamInactive", "HUDStateTeamTargetSector", "HUDStateTeamSpectator",
                 "HUDStateVehicleInactive", "HUDStateVehicleTarget", "HUDStateVehicleTargetSmoke",
                 "HUDStateVehicleSpectator", "REPLAY_DISPLAY"}) {
        lines.push_back({map, {MOVE_X}, "", {{"CineractiveAction", "ANALOG", "CAMERA", "XMOUSE"}}});
        lines.push_back({map, {MOVE_Y}, "", {{"CineractiveAction", "ANALOG", "CAMERA", "YMOUSE"}}});
    }
    for (const char *map : {"HUDStateTeamInactive", "HUDStateTeamTargetSector", "HUDStateTeamMovementCursor",
                 "HUDStateVehicleInactive", "HUDStateVehicleMove", "HUDStateVehicleTarget", "HUDStateVehicleTargetSmoke"})
        lines.push_back({map, {WHEEL}, "", {{"Action", "ANALOG", "CAMERA_ZOOM_ANALOG", "0"}}});
    for (const char *map : {"RADAR_BASE", "SPAWN_COMMON"}) {
        lines.push_back({map, {WHEEL}, "", {{"ActionNoBlock", "ANALOG", "RADAR_ZOOM_ANALOG", "Y_AXIS"}}});
        lines.push_back({map, {ZOOM}, "eZoom",
                {{"ActionNoBlock", "DOWN", "RADAR_ZOOM", "in"}, {"Action", "UP", "RADAR_ZOOM", "out"}}});
    }
    static constexpr struct { Command command; SDL_Scancode arrow; const char *way; } WAYS[] = {
        {SOLDIER_UP, SDL_SCANCODE_UP, "up"}, {SOLDIER_DOWN, SDL_SCANCODE_DOWN, "down"},
        {SOLDIER_LEFT, SDL_SCANCODE_LEFT, "left"}, {SOLDIER_RIGHT, SDL_SCANCODE_RIGHT, "right"}};
    for (const auto &way : WAYS)
        lines.push_back({"RADIAL_MENU", {way.command, way.arrow}, "", {{"Action", "DOWN", "RADIAL_DIRECTION", way.way}}});
    return lines;
}

void AddInputMaps() {
    for (const Line &line : GetLines()) {
        InputMapData *pMap = nullptr;
        for (auto *node = g_InputMapDataList.GetFirst(); node; node = node->next)
            if (node->info._MapName == CRC(line.map))
                pMap = &node->info;
        if (!pMap)
            continue;
        for (const Source &input : line.inputs)
            for (const Step &step : line.steps) {
                const auto add = [&](unsigned char device, int id, const char *param) {
                    AddInput(pMap, device, static_cast<unsigned short>(id), CRC(step.id), CRC(step.event), CRC(step.test),
                            CRC(param), CRC(line.tag));
                };
                if (input.command >= 0) {
                    add(INPUT_DEVICE_KEYBOARD, KEYS + input.command, std::strcmp(step.param, "click") ? step.param : "0");
                    add(INPUT_DEVICE_MOUSE, MOUSE_BUTTONS + input.command, step.param);
                } else if (input.key >= 0) {
                    add(INPUT_DEVICE_KEYBOARD, input.key, step.param);
                } else {
                    add(INPUT_DEVICE_MOUSE, input.mouse & 0xff, step.param);
                }
            }
    }
}

static fsw::input::KbmState g_Keys;
static int g_WayX, g_WayY, g_Wheel;     // since the last step
static int g_LastX, g_LastY, g_LastWheel;
static bool g_bHasPlace;
static bool g_bInMission, g_bPointer;
static float g_PointerX = 0.5f, g_PointerY = 0.5f;
static bool g_bPick;
static bool g_bOwnPointer;  // as SetState was told
static int g_FlickX, g_FlickY;

static bool HasMouseLines(const InputCapture *pCapture) {
    for (const InputMap *pMap = pCapture ? pCapture->_pInputMap : nullptr; pMap; pMap = pMap->_pNextMap) {
        if (pMap->_MapName == CRC("COMMON"))  // the menus have it too
            return false;
        for (unsigned int i = 0; i < pMap->_DigitalMap.GetSize(); i++)
            if (pMap->_DigitalMap[i]._DeviceIndex == INPUT_DEVICE_KEYBOARD)
                return true;
    }
    return false;
}

// Whose hands are on the keyboard and the mouse; nobody's: false
class Turn : local_players::Scope {
public:
    Turn() : Scope(std::max(player_devices::GetKeyboardPlayer(), 0)) {}
    explicit operator bool() const { return player_devices::GetKeyboardPlayer() >= 0; }
};

bool IsInMission() {
    const Turn turn;
    return turn && HasMouseLines(g_InputSysManager->_PrimaryCaptureQueue.GetFocus());
}

bool TurnsCamera() {
    const Turn turn;
    if (GetUse() != CAPTURED)
        return false;
    bool bDebug;
    static const int CAMERA = GetLogicalID(CRC("CAMERA"), &bDebug);
    const InputCapture *pCapture = g_InputSysManager->_PrimaryCaptureQueue.GetFocus();
    for (const InputMap *pMap = pCapture ? pCapture->_pInputMap : nullptr; pMap; pMap = pMap->_pNextMap)
        for (unsigned int i = 0; i < pMap->_AnalogMap.GetSize(); i++)
            if (const InputMapAnalogItem &item = pMap->_AnalogMap[i];
                    item._DeviceIndex == INPUT_DEVICE_MOUSE && item._PhysicalID == 0)
                return item._LogicalID == CAMERA;
    return false;
}

static void GetPictureSize(int &width, int &height) {
    width = height = 0;
    if (SDL_Window *pWindow = fsw::window::handle())
        SDL_GetWindowSize(pWindow, &width, &height);
    if (width <= 0 || height <= 0)
        display::TargetSize(width, height);
}

// The player's part of the picture, 0..1
struct Part {
    float x, y, width, height;
};
static Part GetPart() {
    int width, height;
    display::TargetSize(width, height);
    const split_screen::Window w = split_screen::GetWindow(local_players::Current());
    const float across = static_cast<float>(width), down = static_cast<float>(height);
    return {static_cast<float>(w.x) / across, static_cast<float>(w.y) / down, static_cast<float>(w.width) / across,
            static_cast<float>(w.height) / down};
}

// A cursor on the ground, or the map: the pointer's
static bool HasCursor() {
    return g_HUDRadar->_bVisible || MovementCursor()._State != CMovementCursor::INACTIVE_ACTST ||
            g_HUDCursorVehicleMove->_State != HUDCursorVehicleMove::INACTIVE_ACTST;
}

// The finger is the pointer; without a cursor the touch screen is a controller. The one key beside it is Android's back button.
static void SetTouchState(bool bBack) {
    const bool bWasPointer = g_bPointer;
    g_Keys = {};
    g_Keys.setKey(SDL_SCANCODE_ESCAPE, bBack);
    g_WayX = g_WayY = g_Wheel = 0;
    g_bPointer = HasCursor();
    g_CameraManager->SetMouseInput(g_bPointer);
    if (g_bPointer && !bWasPointer) {
        g_PointerX = g_PointerY = 0.5f;
        g_bPick = true;
    }
    const mission_touch::Pointer &touch = mission_touch::GetPointer();
    if (!g_bPointer || !touch.finger || g_HUDRadialMenu->_bEnabled)
        return;
    g_bPick |= touch.x != g_PointerX || touch.y != g_PointerY;
    g_PointerX = std::clamp(touch.x, 0.0f, 1.0f);
    g_PointerY = std::clamp(touch.y, 0.0f, 1.0f);
}

void SetState(const fsw::input::KbmState &keys, bool bPadUsed, bool bOwnPointer) {
    const Turn turn;
    g_bOwnPointer = bOwnPointer;
    const bool bPlace = keys.hasMousePosition;
    g_WayX = bPlace && g_bHasPlace ? keys.mouseX - g_LastX : 0;
    g_WayY = bPlace && g_bHasPlace ? keys.mouseY - g_LastY : 0;
    g_Wheel = keys.wheel - g_LastWheel;
    g_LastX = keys.mouseX;
    g_LastY = keys.mouseY;
    g_LastWheel = keys.wheel;
    g_bHasPlace = bPlace;
    g_bInMission = IsInMission();
    if (!g_bInMission) {
        g_Keys = {};
        g_WayX = g_WayY = g_Wheel = 0;
        g_bPointer = false;
        return;
    }
    if (mission_touch::IsActive()) {
        SetTouchState(keys.key(SDL_SCANCODE_ESCAPE));
        return;
    }
    const bool bKeys = std::any_of(std::begin(keys.keys), std::end(keys.keys), [](uint8_t bits) { return bits != 0; });
    g_Keys = keys;
    if (bPadUsed)
        g_CameraManager->SetMouseInput(false);
    else if (bKeys || keys.mouseButtons || g_Wheel || std::abs(g_WayX) + std::abs(g_WayY) > 2)
        g_CameraManager->SetMouseInput(true);

    const bool bWasPointer = g_bPointer;
    g_bPointer = g_CameraManager->IsMouseInput() && HasCursor();
    if (!g_bPointer)
        return;
    int width, height;
    GetPictureSize(width, height);
    const Part part = GetPart();
    float left = 0.0f, top = 0.0f, right = 1.0f, bottom = 1.0f;  // of the picture, in the window
    display::ToWindow(left, top);
    display::ToWindow(right, bottom);
    const float across = static_cast<float>(width) * (right - left) * part.width, down = static_cast<float>(height) * (bottom - top) * part.height;
    float atX = static_cast<float>(keys.mouseX) / static_cast<float>(width), atY = static_cast<float>(keys.mouseY) / static_cast<float>(height);
    display::ToPicture(atX, atY);
    if (!bWasPointer) {
        // the original opens a cursor in the middle of the picture
        g_PointerX = g_PointerY = 0.5f;
        g_bPick = true;
    }
    if (g_HUDRadialMenu->_bEnabled || width <= 0 || height <= 0)
        return;
    const float x = bOwnPointer && bWasPointer ? (atX - part.x) / part.width
                                               : g_PointerX + static_cast<float>(g_WayX) / across;
    const float y = bOwnPointer && bWasPointer ? (atY - part.y) / part.height
                                               : g_PointerY + static_cast<float>(g_WayY) / down;
    if (g_WayX || g_WayY) {
        g_PointerX = std::clamp(x, 0.0f, 1.0f);
        g_PointerY = std::clamp(y, 0.0f, 1.0f);
        g_bPick = true;
    }
}

void ForgetPlace() {
    g_bHasPlace = false;
}

Use GetUse() {
    const Turn turn;
    if (!g_bInMission || !g_CameraManager->IsMouseInput())
        return NONE;
    return g_bPointer && !g_HUDRadialMenu->_bEnabled ? POINTER : CAPTURED;
}

void GetPointer(float &x, float &y) {
    x = g_PointerX;
    y = g_PointerY;
}

void GetFreshPointer(float &x, float &y) {
    const Turn turn;
    GetPointer(x, y);
    int inWindowX, inWindowY, width, height;
    if (!g_bOwnPointer || !fsw::pad::freshPointer(inWindowX, inWindowY))
        return;
    GetPictureSize(width, height);
    if (width <= 0 || height <= 0)
        return;
    const Part part = GetPart();
    float atX = static_cast<float>(inWindowX) / static_cast<float>(width), atY = static_cast<float>(inWindowY) / static_cast<float>(height);
    display::ToPicture(atX, atY);
    x = std::clamp((atX - part.x) / part.width, 0.0f, 1.0f);
    y = std::clamp((atY - part.y) / part.height, 0.0f, 1.0f);
}

void GetPlace(float &x, float &y) {
    const Turn turn;
    const Part part = GetPart();
    x = part.x + g_PointerX * part.width;
    y = part.y + g_PointerY * part.height;
}

void ReadDevices(InputArray<InputDevice> &Devices) {
    static const fsw::input::KbmState s_None;
    const bool bOwn = local_players::Current() == player_devices::GetKeyboardPlayer();
    const fsw::input::KbmState &keys = bOwn ? g_Keys : s_None;
    InputDevice &keyboard = Devices[INPUT_DEVICE_KEYBOARD], &mouse = Devices[INPUT_DEVICE_MOUSE];
    for (int i = 0; i < KEYS; i++)
        keyboard._DigitalValue[static_cast<unsigned int>(i)] = keys.key(i) ? 0x80 : 0;
    static constexpr int BUTTONS[MOUSE_BUTTONS] = {SDL_BUTTON_LEFT, SDL_BUTTON_RIGHT, SDL_BUTTON_MIDDLE};
    for (int i = 0; i < MOUSE_BUTTONS; i++)
        mouse._DigitalValue[static_cast<unsigned int>(i)] = keys.mouseButtons >> BUTTONS[i] & 1 ? 0x80 : 0;
    for (int i = 0; i < COMMAND_COUNT; i++) {
        keyboard._DigitalValue[static_cast<unsigned int>(KEYS + i)] = IsDown(i, keys, false) ? 0x80 : 0;
        mouse._DigitalValue[static_cast<unsigned int>(MOUSE_BUTTONS + i)] = IsDown(i, keys, true) ? 0x80 : 0;
    }
    if (bOwn && mission_touch::IsMoveDown())
        keyboard._DigitalValue[static_cast<unsigned int>(KEYS + MOVE_CURSOR)] = 0x80;
    if (bOwn && mission_touch::IsClickDown())
        mouse._DigitalValue[static_cast<unsigned int>(MOUSE_BUTTONS + CONFIRM)] = 0x80;
    mouse._AnalogValue[0] = bOwn ? g_WayX : 0;
    mouse._AnalogValue[1] = bOwn ? g_WayY : 0;
    mouse._AnalogValue[2] = bOwn ? g_Wheel * 120 : 0;  // as Windows counts it
}

float AxisScale(int DeviceID) {
    if (DeviceID != INPUT_DEVICE_MOUSE)
        return 3.051851e-05f;  // the sticks go to 32767
    return 0.008f * static_cast<float>(64 + 192 * g_Settings.camera / 256) / 208.0f;
}

float CameraTiltSign() {
    return g_Settings.invertY < 0 || (g_Settings.invertY != 0) == ((GetCamFlags() & 2) != 0) ? 1.0f : -1.0f;
}

void ScrollAtEdges(float dt) {
    constexpr float BAND = 0.1f, PAN_SPEED = 1.5f, TILT_SPEED = 1.0f, SPEED = 0.7f, ZOOMED = 0.35f;
    if (g_HUDRadialMenu->_bEnabled || (mission_touch::IsActive() && !mission_touch::GetPointer().finger))
        return;
    // How far into the band, below 0 at the left and at the top
    const auto depth = [](float at) {
        return at < BAND ? (at - BAND) / BAND : at > 1.0f - BAND ? (at - 1.0f + BAND) / BAND : 0.0f;
    };
    const float speed = SPEED * (g_CameraManager->_CameraMain._bZoom ? ZOOMED : 1.0f) * dt;
    const float pan = depth(g_PointerX) * PAN_SPEED * speed, tilt = -depth(g_PointerY) * TILT_SPEED * speed;
    if (pan == 0.0f && tilt == 0.0f)
        return;
    CameraMain &main = g_CameraManager->_CameraMain;
    CameraWindow &window = g_CameraManager->_CameraWindow;
    CameraVehicle &vehicle = g_CameraManager->_CameraVehicle;
    main._Azimuth += pan;
    CameraMisc::RenormAng(main._Azimuth);
    main._Inclination = std::clamp(main._Inclination + tilt, g_CameraTune._MinInclination, g_CameraTune._MaxInclination);
    window._Pan += pan;
    CameraMisc::RenormAng(window._Pan);
    window._PanTarget = window._Pan;
    window._Tilt = std::clamp(window._Tilt + tilt, g_CameraTune._WindowTiltMin, g_CameraTune._WindowTiltMax);
    window._TiltTarget = window._Tilt;
    vehicle._Pan += pan;
    CameraMisc::RenormAng(vehicle._Pan);
    vehicle._PanTarget = vehicle._Pan;
    vehicle._Tilt = std::clamp(vehicle._Tilt + tilt, g_CameraTune._VehicleTiltMin, g_CameraTune._VehicleTiltMax);
    vehicle._TiltTarget = vehicle._Tilt;
    g_bPick = true;
}

void GetPointerRay(ZeroVector3 &from, ZeroVector3 &way) {
    ZeroCamera *pCamera = ZeroVideo::GetVideo()->_pCamera;
    const ZeroMatrix &world = pCamera->_WorldMtx, projection = pCamera->GetProjMatrix();
    from = ZeroVector3(world.posit___);
    way = (ZeroVector3(world.front___) +
            ZeroVector3(world.right___) * ((g_PointerX * 2.0f - 1.0f) / projection.right___.x) +
            ZeroVector3(world.up___) * ((1.0f - g_PointerY * 2.0f) / projection.up___.y)).GetNormalize();
}

bool HasPointerMoved() {
    const bool bPick = g_bPick;
    g_bPick = false;
    return bPick;
}

void PickAgain() {
    g_bPick = true;
}

void UpdateRadial() {
    if (local_players::Current() != player_devices::GetKeyboardPlayer())
        return;
    constexpr int WAY = 24;  // counts
    if (!g_HUDRadialMenu->_bEnabled || g_HUDRadialMenu->_TimeSinceEnabled == 0.0f)
        g_FlickX = g_FlickY = 0;
    g_FlickX += g_WayX;
    g_FlickY += g_WayY;
    if (std::max(std::abs(g_FlickX), std::abs(g_FlickY)) < WAY)
        return;
    const bool bAcross = std::abs(g_FlickX) > std::abs(g_FlickY);
    g_HUDRadialMenu->UserSelectDir(bAcross ? g_FlickX > 0 ? HUDRadialMenu::DIR_RIGHT : HUDRadialMenu::DIR_LEFT
                                          : g_FlickY > 0 ? HUDRadialMenu::DIR_DOWN : HUDRadialMenu::DIR_UP);
    g_FlickX = g_FlickY = 0;
}

}  // namespace fswth::mission_mouse
