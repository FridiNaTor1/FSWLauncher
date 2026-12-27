#include "fswth/runtime/late_camera.h"

#include <algorithm>
#include <cmath>

#include "fswth/camera/CameraManager.h"
#include "fswth/camera/CameraMisc.h"
#include "fswth/camera/CameraTune.h"
#include "fswth/hud/cursors/HUDCursorPrecisionFire.h"
#include "fswth/hud/cursors/TargetCursor.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_indicators/HUDRadialMenu.h"
#include "fswth/input/InputSysMouse.h"
#include "fswth/input/InputSysTouch.h"
#include "fswth/libraries/graphic/graphicxb/XBDrawState.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/input/Input.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/runtime/display.h"
#include "fswth/runtime/split_screen.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/ui/UIConfig.h"
#include "platform/pad.h"
#include "platform/window.h"
#include "render/gpu.h"

namespace fswth::late_camera {

struct Turn {
    float azimuth = 0.0f, inclination = 0.0f;
};
static bool g_bEnabled = true;
static bool g_bOn;               // the last step's camera is the mouse's
static Turn g_Now, g_Before;     // of the last step and of the one before
static int g_FreshX, g_FreshY;

// The pictures have one newer camera and one hand, for the whole display
static bool IsMouse() {
    return g_bEnabled && !split_screen::IsActive() && !mission_touch::IsActive() && g_CameraManager->IsMouseInput() &&
            !g_HUDRadialMenu->_bEnabled && !CReplayManager::Get().GetPlaybackStream();
}

static bool IsMouseCamera() {
    if (!IsMouse() || !mission_mouse::TurnsCamera())
        return false;
    const CameraMain &camera = g_CameraManager->_CameraMain;
    switch (g_CameraManager->GetViewedCameraID()) {
    case CAMERA_ID_WINDOW:
        return g_CameraManager->_CameraWindow._bProcessUpdates &&
                (!g_CameraManager->IsTargetPointValid() || CTargetCursor::Get()._bActive);
    case CAMERA_ID_VEHICLE:
        return g_CameraManager->_CameraVehicle._bProcessUpdates && g_CameraManager->_CameraVehicle._pVehicle;
    case CAMERA_ID_MAIN:
        break;
    default:
        return false;
    }
    return camera._pReference && !camera._bInertia && !camera._bPauseRestore && camera._bProcessUpdates && !CHUDCmd::Get().IsFlag(CHUDCmd::CINERACTIVE_MODE) &&
            !CScriptManager::Get()._bGameOver;
}

void SetEnabled(bool bOn) {
    g_bEnabled = bOn;
}

void SetFresh(int x, int y) {
    g_FreshX = x;
    g_FreshY = y;
}

void Turned(float azimuth, float inclination) {
    g_Now.azimuth += azimuth;
    g_Now.inclination += inclination;
}

void GetMargin(float &pan, float &tilt) {
    pan = tilt = 0.0f;
    if (!IsMouseCamera())
        return;
    pan = std::min(0.05f + 2.5f * std::fabs(g_Now.azimuth), 0.6f);
    tilt = std::min(0.05f + 2.5f * std::fabs(g_Now.inclination), 0.6f);
}

static Turn g_Shown;  // the mouse's part of what the last step's camera turned

static bool g_bHolds;    // the step has a cursor on the ground
static bool g_bFollows;  // and it lies under the pointer
static ZeroVector3 g_HeldPlace, g_HeldNormal, g_HeldBeside, g_HeldFrom;

void EndStep() {
    g_bOn = IsMouseCamera();
    // Behind the team the way round is shown a step later than up and down; the other cameras show both at once
    const bool bMain = g_CameraManager->GetViewedCameraID() == CAMERA_ID_MAIN;
    g_Shown = {bMain ? g_Before.azimuth : g_Now.azimuth, g_Now.inclination};
    g_Before = bMain ? g_Now : Turn{};
    g_Now = {};
    g_bHolds = false;
}

static void GetFresh(float &x, float &y) {
    int atX = g_FreshX, atY = g_FreshY;
    if (fsw::window::handle()) {
        const auto fresh = fsw::pad::freshMotion();
        atX += fresh[0];
        atY += fresh[1];
    }
    const float scale = mission_mouse::AxisScale(INPUT_DEVICE_MOUSE);
    x = static_cast<float>(atX) * scale;
    y = static_cast<float>(atY) * scale;
}

// At a window or behind a vehicle: `from` as the picture has it, `to` with the mouse's newest turn
template <class C>
static void PlaceBoth(C &camera, float x, float y, float left, ZeroMatrix &from, ZeroMatrix &to) {
    const float panSign = GetCamFlags() & 8 ? -1.0f : 1.0f, tiltSign = GetCamFlags() & 2 ? -1.0f : 1.0f;
    from = camera.Place(camera._Pan - left * g_Shown.azimuth, camera._Tilt - left * g_Shown.inclination);
    to = camera.Place(camera._Pan + panSign * (camera._bZoom ? s_ZoomRotSpeed * x : x) * 0.4f,
            std::clamp(camera._Tilt - tiltSign * y * mission_mouse::CameraTiltSign() * 0.4f, g_CameraTune._MinInclination,
                    g_CameraTune._MaxInclination));
}

bool GetMotion(float fraction, float moved[12]) {
    if (!g_bOn || !IsMouseCamera())
        return false;
    float x, y;
    GetFresh(x, y);
    if (fsw::gpu::Get().Shown().cut)
        fraction = 1.0f;
    const float left = 1.0f - std::clamp(fraction, 0.0f, 1.0f);
    ZeroMatrix from, to;
    if (const CameraID id = g_CameraManager->GetViewedCameraID(); id == CAMERA_ID_WINDOW) {
        PlaceBoth(g_CameraManager->_CameraWindow, x, y, left, from, to);
    } else if (id == CAMERA_ID_VEHICLE) {
        PlaceBoth(g_CameraManager->_CameraVehicle, x, y, left, from, to);
    } else {
        CameraMain &camera = g_CameraManager->_CameraMain;
        float azimuth = 0.0f, inclination = 0.0f;
        camera.GetMouseTurn(x, y, azimuth, inclination);
        // What the picture has: the last step's camera, without the part of the mouse's turn that is still to come at this moment
        const float shownAzimuth = camera._StartFrameCamInfo._Azimuth, shownInclination = camera._StartFrameCamInfo._Inclination;
        camera.GetOrbit(shownAzimuth - left * g_Shown.azimuth, shownInclination - left * g_Shown.inclination, false, from);
        const bool bTurned = g_Before.azimuth != 0.0f || azimuth != 0.0f || inclination != 0.0f;
        camera.GetOrbit(shownAzimuth + g_Before.azimuth + azimuth, camera._Inclination + inclination, bTurned, to);
    }
    // A point beside the newer camera goes to the same place beside the older one
    const ZeroVector3 axesFrom[3] = {from.front___, from.up___, from.right___}, axesTo[3] = {to.front___, to.up___, to.right___};
    const ZeroVector3 eyeFrom(from.posit___), eyeTo(to.posit___);
    bool bMoves = false;
    for (int r = 0; r < 3; r++) {
        float *row = moved + r * 4;
        for (int c = 0; c < 3; c++) {
            row[c] = 0.0f;
            for (int i = 0; i < 3; i++)
                row[c] += axesFrom[i][r] * axesTo[i][c];
        }
        row[3] = eyeFrom[r] - (row[0] * eyeTo.x + row[1] * eyeTo.y + row[2] * eyeTo.z);
        bMoves |= axesFrom[0][r] != axesTo[0][r] || eyeFrom[r] != eyeTo[r];
    }
    return bMoves;
}

void HoldCursor(const ZeroVector3 &place, const ZeroVector3 &normal) {
    // The cursors go half a metre back from what the pointer shows, and down from there
    constexpr float BACK = 0.5f, CLOSE = 0.15f, LEAP = 4.0f;
    g_bHolds = IsMouse() && mission_mouse::GetUse() == mission_mouse::POINTER;
    g_bFollows = false;
    if (!g_bHolds)
        return;
    g_HeldPlace = place;
    g_HeldNormal = normal;
    float shownAt[3];
    g_HeldFrom = place;
    if (fsw::gpu::Get().ShownCursor(shownAt))
        if (const ZeroVector3 last(shownAt[0], shownAt[1], shownAt[2]); (last - place).GetLength() < LEAP)
            g_HeldFrom = last;
    ZeroVector3 from, way;
    mission_mouse::GetPointerRay(from, way);
    const float down = way.Dot(normal);
    if (normal.y < 0.5f || std::fabs(down) < 0.01f)
        return;
    const ZeroVector3 shown = from + way * ((place - from).Dot(normal) / down);
    ZeroVector3 wanted = shown - way * BACK;
    wanted.y -= (wanted - place).Dot(normal) / normal.y;
    g_HeldBeside = place - shown;
    g_bFollows = (wanted - place).GetLength() < CLOSE;
}

HeldCursor::HeldCursor() {
    if (g_bHolds)
        XBVideo::GetVideo()->GetDrawState().SetHeld(fsw::gpu::Held::Cursor);
}

HeldCursor::~HeldCursor() {
    XBVideo::GetVideo()->GetDrawState().SetHeld(fsw::gpu::Held::None);
}

bool GetHand(float fraction, fsw::gpu::Hand &hand) {
    constexpr float REACH = 4.0f, HALF_PIXEL = 1.0625f;
    hand = {};
    if (!IsMouse())
        return false;
    const mission_mouse::Use use = mission_mouse::GetUse();
    if (use == mission_mouse::POINTER && g_bHolds) {
        float x, y;
        mission_mouse::GetFreshPointer(x, y);
        int width, height;
        display::TargetSize(width, height);
        x += static_cast<float>(g_FreshX) / static_cast<float>(std::max(width, 1));
        y += static_cast<float>(g_FreshY) / static_cast<float>(std::max(height, 1));
        hand.cursor = true;
        hand.follows = g_bFollows;
        // (all pictures of the world are half a pixel aside, XBVideo::CommitMatrices)
        hand.pointer[0] = x * 2.0f - 1.0f + HALF_PIXEL / static_cast<float>(std::max(width, 1));
        hand.pointer[1] = 1.0f - y * 2.0f - HALF_PIXEL / static_cast<float>(std::max(height, 1));
        hand.reach = REACH;
        for (int i = 0; i < 3; i++) {
            hand.place[i] = g_bFollows ? g_HeldPlace[i] : g_HeldFrom[i] + (g_HeldPlace[i] - g_HeldFrom[i]) * std::clamp(fraction, 0.0f, 1.0f);
            hand.normal[i] = g_HeldNormal[i];
            hand.beside[i] = g_HeldBeside[i];
        }
    } else if (use == mission_mouse::CAPTURED && g_CameraManager->GetViewedCameraID() == CAMERA_ID_PRECISION_FIRE) {
        float x, y;
        GetFresh(x, y);
        ZeroMatrix aim = GetIdentityMatrix();
        hand.aim = g_HUDCursorPrecisionFire->GetLateAim(x, y, aim);
        const ZeroVector4 *columns[4] = {&aim.front___, &aim.up___, &aim.right___, &aim.posit___};
        for (int c = 0; c < 4; c++) {
            hand.rows[c] = columns[c]->x;
            hand.rows[4 + c] = columns[c]->y;
            hand.rows[8 + c] = columns[c]->z;
        }
    }
    return hand.cursor || hand.aim;
}

}  // namespace fswth::late_camera
