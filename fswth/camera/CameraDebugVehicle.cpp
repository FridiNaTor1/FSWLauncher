#include "fswth/camera/CameraDebugVehicle.h"

#include <algorithm>

#include "fswth/camera/CameraFlyby.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/camera/CameraMisc.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/input/InputSysManager.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroObject.h"

namespace fswth {

void CameraDebugVehicle::InputDigitalEventCallback(InputEventDigital &Event) {
    CameraDebugVehicle &camera = g_CameraManager->_CameraDebugVehicle;
    if (Event._Type & 1) {
        if (Event._DigitalID == 8)
            camera._vi._bGamePadTurbo = true;
        else if (Event._DigitalID == 10)
            camera._vi._bGamePadBrake = true;
        else if (Event._DigitalID == 13)
            camera.Deactivate();
    } else if (Event._Type & 0x10) {
        if (Event._DigitalID == 8)
            camera._vi._bGamePadTurbo = false;
        else if (Event._DigitalID == 10)
            camera._vi._bGamePadBrake = false;
    }
}

void CameraDebugVehicle::InputTickCallback(unsigned int dtMS) {
    CameraDebugVehicle &camera = g_CameraManager->_CameraDebugVehicle;
    if (!camera._bActive)
        return;
    const auto Axis = [](const int axis) {
        return CameraMisc::OutsideDeadZone(
                static_cast<float>(g_InputSysManager->_DebugLogicalAnalog._pData[axis]._Value) * 3.051851e-05f);
    };
    camera._vi._fGamePadSteer = Axis(0);
    camera._fCamStickX = Axis(2);
    camera._fCamStickY = Axis(3);
    camera._vi._fGamePadForw = Axis(4);
    camera._vi._fGamePadBack = Axis(5);
}

void CameraDebugVehicle::Update(float dt) {
    if (!_bActive)
        return;
    if (!_pTarget) {
        // turns over the middle of the level
        static float t = 0.0f;
        t += dt;
        _WorldMat = YawMatrix(t);
        _WorldMat.posit___ = ZeroVector4(0.0f, 20.0f, 0.0f, 1.0f);
        return;
    }
    if (Zero_abs(_fCamStickY) > 0.3f)
        _fVerticalCamPos = std::clamp((_fCamStickY - 0.3f) * dt * 0.71428573f + _fVerticalCamPos, 0.0f, 1.0f);
    if (Zero_abs(_fCamStickX) > 0.3f)
        _fCamDist = std::clamp((_fCamStickX - 0.3f) * dt * 2.142857f + _fCamDist, 0.5f, 4.0f);
    const float above = _fVerticalCamPos * 25.0f + 2.5f;
    const float along = _fCamDist * (_fVerticalCamPos * 5.0f - 6.0f);
    const ZeroMatrix &target = _pTarget->_WorldMtx;
    const ZeroVector3 posit = target.posit___;
    const ZeroVector3 lookAt = posit +
            target.RotateVector(std::clamp(_fVerticalCamPos * 20.0f, 0.0f, 5.0f) + 1.0f, 0.7f, 0.0f);
    const ZeroVector3 behind = posit + target.RotateVector(along, above, 0.0f);
    const ZeroVector3 lookAtWay = lookAt - _lookAtPos, cameraWay = behind - _cameraPos;
    // the faster it comes towards the camera, the faster the camera
    const ZeroVector3 velocity = (posit - _oldTargetPos) * (dt == 0.0f ? 0.0f : 1.0f / dt);
    const float towards = std::clamp(0.0f - velocity.Dot(_WorldMat.front___), 0.0f, 1000.0f);
    _lookAtPos += lookAtWay * std::clamp(dt * 15.0f, 0.0f, 1.0f);
    _cameraPos += cameraWay * std::clamp((towards + 1.0f) * dt * 0.79999995f, 0.0f, 1.0f);
    if (lookAtWay.GetLength() > 35.0f)
        _lookAtPos = lookAt;
    if (cameraWay.GetLength() > 55.0f)
        _cameraPos = behind;
    _cameraPos = posit + (_cameraPos - posit).GetNormalizeXZ() * Zero_abs(along);
    _cameraPos.y = posit.y + above;
    _WorldMat.posit___ = ZeroVector4(_cameraPos, 1.0f);
    CameraMisc::CalcOrientFromLookat(_cameraPos, _lookAtPos, _WorldMat);
    _oldTargetPos = posit;
}

void CameraDebugVehicle::Activate() {
    g_CameraManager->_CameraDebugVehicle._WorldMat = g_CameraManager->GetViewedCamera()->_WorldMat;
    g_CameraManager->SetCamera(CAMERA_STACK_INDEX_DEBUG, CAMERA_ID_DEBUG_VEHICLE);
    AcquireInputCapture();
    CHUDCmd::Get().SetFlag(CHUDCmd::HIDE_DPAD_GUIDES, true);
    _bActive = true;
}

void CameraDebugVehicle::Deactivate() {
    CHUDCmd::Get().ClearFlag(CHUDCmd::HIDE_DPAD_GUIDES);
    ReleaseInputCapture();
    g_CameraManager->SetCamera(CAMERA_STACK_INDEX_DEBUG, CAMERA_ID_NONE);
    _bActive = false;
}

void CameraDebugVehicle::AcquireInputCapture() {
    g_InputSysManager->SetupDebugCapture(_InputCapture, CRC("DEBUG_COMMON"), InputDigitalEventCallback,
            InputTickCallback);
    g_InputSysManager->BlockPrimaryCaptureQueue();
    g_InputSysManager->_DebugCaptureQueue.SetFocus(&_InputCapture);
}

void CameraDebugVehicle::ReleaseInputCapture() {
    g_InputSysManager->_DebugCaptureQueue.ReleaseFocus(&_InputCapture);
    g_InputSysManager->UnblockPrimaryCaptureQueue();
}

void CameraDebugVehicle::Clear() {
    _WorldMat = GetIdentityMatrix();
    _bActive = false;
    _pTarget = nullptr;
    _lookAtPos.Set(0.0f, 0.0f, 0.0f);
    _cameraPos.Set(0.0f, 0.0f, 0.0f);
    _oldTargetPos.Set(0.0f, 0.0f, 0.0f);
    _fCamStickX = 0.0f;
    _fCamStickY = 0.0f;
    _fVerticalCamPos = 0.0f;
    _fCamDist = 1.0f;
}

void CameraDebugVehicle::Cleanup() {
    Clear();
}

bool CameraDebugVehicle::IsActive() const {
    return _bActive;  // inlined
}

ZeroObject *CameraDebugVehicle::GetTarget() const {
    return _pTarget;  // inlined
}

void CameraDebugVehicle::SetTarget(ZeroObject *value) {
    _pTarget = value;  // inlined
}

const CameraDebugVehicle::VehicleInput &CameraDebugVehicle::GetVehicleInput() const {
    return _vi;
}

CameraDebugVehicle::VehicleInput::VehicleInput() :
    _fGamePadSteer(0.0f), _fGamePadForw(0.0f), _fGamePadBack(0.0f), _bGamePadTurbo(false), _bGamePadBrake(false) {}

InputEventDigital::InputEventDigital(int type, int physicalID, int deviceID, unsigned short digitalID,
        unsigned char repeatCount, InputCapture *capture) :
    _Type(type), _PhysicalID(physicalID), _DeviceID(deviceID), _DigitalID(digitalID), _RepeatCount(repeatCount),
    _pCapture(capture), _bChanged(false) {}

InputEventDigital::InputEventDigital(int type, int physicalID, int deviceID, unsigned short digitalID,
        InputCapture *capture) :
    InputEventDigital(type, physicalID, deviceID, digitalID, 0, capture) {}

InputEventDigital::InputEventDigital() : InputEventDigital(0, 0, 0, 0, nullptr) {}

CameraDebugVehicle::CameraDebugVehicle() {
    Clear();
}

CameraDebugVehicle::~CameraDebugVehicle() {}

bool CameraDebugVehicle::Setup() {
    Clear();
    return true;
}

}  // namespace fswth
