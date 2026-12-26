#include "fswth/camera/CameraFreeFlight.h"

#include <algorithm>

#include "fswth/camera/CameraMisc.h"
#include "fswth/camera/CameraTune.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/input/InputSysManager.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroTypes.h"
#include "fswth/objects/soldiers/CHuman.h"

namespace fswth {

[[maybe_unused]] static const float TURN_BASE_RATE = 3.0f;
[[maybe_unused]] static const float MOVE_BASE_RATE = 10.0f;
[[maybe_unused]] static CameraFreeFlight *s_pCurrentDebugCamera;

void CameraFreeFlight::SetWorldMatrix(const ZeroMatrix &Mat) {
    Camera::SetWorldMatrix(Mat);
    CameraMisc::CalcAnglesFromLookat(ZeroVector3(0.0f, 0.0f, 0.0f), _WorldMat.front___, _Pan, _Tilt);
}

void CameraFreeFlight::Update(float dt) {}

void CameraFreeFlight::AcquireInputCapture() {
    s_pCurrentDebugCamera = this;
    _bLocked = true;
    g_InputSysManager->SetupDebugCapture(_InputCapture, CRC("DEBUG_COMMON"), InputDigitalEventCallback,
            InputTickCallback);
    g_InputSysManager->BlockPrimaryCaptureQueue();
    g_InputSysManager->_DebugCaptureQueue.SetFocus(&_InputCapture);
    CHUDCmd::Get().SetFlag(CHUDCmd::HIDE_DPAD_GUIDES, true);
    *CHuman::_bNoTransparencies = true;
}

void CameraFreeFlight::ReleaseInputCapture() {
    *CHuman::_bNoTransparencies = false;
    CHUDCmd::Get().ClearFlag(CHUDCmd::HIDE_DPAD_GUIDES);
    g_InputSysManager->_DebugCaptureQueue.ReleaseFocus(&_InputCapture);
    g_InputSysManager->UnblockPrimaryCaptureQueue();
    s_pCurrentDebugCamera = nullptr;
}

void CameraFreeFlight::InputTickCallback(unsigned int dtMS) {
    CameraFreeFlight &camera = *s_pCurrentDebugCamera;
    const float dt = static_cast<float>(dtMS) * 0.001f;
    const auto Raw = [](const int axis) {
        return static_cast<float>(g_InputSysManager->_DebugLogicalAnalog._pData[axis]._Value);
    };
    // a stick's or trigger's way outside its dead zone
    const auto Axis = [&](const int axis) { return CameraMisc::OutsideDeadZone(Raw(axis) * 3.051851e-05f); };
    camera._Pan += Raw(6) * 0.003f;
    camera._Tilt -= Raw(7) * 0.003f;
    if (const float turn = Axis(2)) {
        camera._Pan += turn * dt * TURN_BASE_RATE;
        CameraMisc::RenormAng(camera._Pan);
    }
    if (const float turn = Axis(3)) {
        camera._Tilt += (GetCamFlags() & 4 ? -1.0f : 1.0f) * turn * dt * TURN_BASE_RATE;
        camera._Tilt = std::clamp(camera._Tilt, 0.0f - (PIBY2 - 0.01f), PIBY2 - 0.01f);
    }
    ZeroVector3 posit = camera._WorldMat.posit___;
    float speed = MOVE_BASE_RATE;
    if (g_CameraTune._bDebugFreeCamAltitudeScaleEnable) {
        // the higher, the faster
        const float scale = std::max(g_CameraTune._DebugFreeCamSpeedTypical /
                std::max(g_CameraTune._DebugFreeCamAltitudeTypical, 0.01f), 0.01f);
        const ZeroVector3 below = posit - ZeroVector3(0.0f,
                std::min(g_CameraTune._DebugFreeCamSpeedMax / scale, 10000.0f), 0.0f);
        ZeroVector3 ground;
        const float altitude = CameraMisc::TraceLine(posit, below, &ground, nullptr, CAMERA_TRACELINE_TYPE_COLLISION,
                false, false) ? (ground - posit).GetLength() : posit.y - g_CameraTune._DebugFreeCamSeaLevel;
        if (altitude > 0.0f)
            speed = altitude * scale;
    }
    speed = std::clamp(speed, g_CameraTune._DebugFreeCamSpeedMin, g_CameraTune._DebugFreeCamSpeedMax);
    posit += ZeroVector3(camera._WorldMat.right___) * (speed * Axis(0) * dt);
    posit += ZeroVector3(camera._WorldMat.front___) * (speed * Axis(1) * dt);
    // the triggers lift only after both have been let go once: one of them started the camera
    const float down = Axis(4), up = Axis(5);
    if (!camera._bLocked)
        posit += ZeroVector3(camera._WorldMat.up___) * (speed * (up - down) * dt);
    if (down == 0.0f && up == 0.0f)
        camera._bLocked = false;
    camera._WorldMat.posit___ = ZeroVector4(posit, camera._WorldMat.posit___.w);
    CameraMisc::CalcOrient(camera._Pan, camera._Tilt, camera._WorldMat);
}

void CameraFreeFlight::Clear() {
    ClearBaseClass();
    _bUseAfterEffects = false;
    _Pan = 0.0f;
    _Tilt = 0.0f;
    _bLocked = false;
}

bool CameraFreeFlight::IsInputCaptureActive() const {
    return s_pCurrentDebugCamera == this;
}

void CameraFreeFlight::InputDigitalEventCallback(InputEventDigital &Event) {}

CameraFreeFlight::CameraFreeFlight() {
    Clear();
}

CameraFreeFlight::~CameraFreeFlight() {}

}  // namespace fswth
