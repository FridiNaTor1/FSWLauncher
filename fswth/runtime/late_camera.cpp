#include "fswth/runtime/late_camera.h"

#include <algorithm>
#include <cmath>

#include "fswth/camera/CameraManager.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_indicators/HUDRadialMenu.h"
#include "fswth/input/InputSysMouse.h"
#include "fswth/libraries/input/Input.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/runtime/split_screen.h"
#include "fswth/script/CScriptManager.h"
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

static bool IsMouseCamera() {
    const CameraMain &camera = g_CameraManager->_CameraMain;
    // The pictures have one newer camera, for the whole display
    return g_bEnabled && !split_screen::IsActive() && g_CameraManager->GetViewedCameraID() == CAMERA_ID_MAIN && mission_mouse::TurnsCamera() &&
            camera._pReference && !camera._bInertia && !camera._bPauseRestore && camera._bProcessUpdates &&
            !g_HUDRadialMenu->_bEnabled && !CHUDCmd::Get().IsFlag(CHUDCmd::CINERACTIVE_MODE) &&
            !CScriptManager::Get()._bGameOver && !CReplayManager::Get().GetPlaybackStream();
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

void EndStep() {
    g_bOn = IsMouseCamera();
    // The way round is shown a step later than up and down
    g_Shown = {g_Before.azimuth, g_Now.inclination};
    g_Before = g_Now;
    g_Now = {};
}

bool GetMotion(float fraction, float moved[12]) {
    if (!g_bOn || !IsMouseCamera())
        return false;
    int x = g_FreshX, y = g_FreshY;
    if (fsw::window::handle()) {
        const auto fresh = fsw::pad::freshMotion();
        x += fresh[0];
        y += fresh[1];
    }
    if (fsw::gpu::Get().Shown().cut)
        fraction = 1.0f;
    CameraMain &camera = g_CameraManager->_CameraMain;
    float azimuth = 0.0f, inclination = 0.0f;
    const float scale = mission_mouse::AxisScale(INPUT_DEVICE_MOUSE);
    camera.GetMouseTurn(static_cast<float>(x) * scale, static_cast<float>(y) * scale, azimuth, inclination);
    const float left = 1.0f - std::clamp(fraction, 0.0f, 1.0f);
    // What the picture has: the last step's camera, without the part of the mouse's turn that is still to come at this moment
    const float shownAzimuth = camera._StartFrameCamInfo._Azimuth, shownInclination = camera._StartFrameCamInfo._Inclination;
    ZeroMatrix from, to;
    camera.GetOrbit(shownAzimuth - left * g_Shown.azimuth, shownInclination - left * g_Shown.inclination, false, from);
    const bool bTurned = g_Before.azimuth != 0.0f || azimuth != 0.0f || inclination != 0.0f;
    camera.GetOrbit(shownAzimuth + g_Before.azimuth + azimuth, camera._Inclination + inclination, bTurned, to);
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

}  // namespace fswth::late_camera
