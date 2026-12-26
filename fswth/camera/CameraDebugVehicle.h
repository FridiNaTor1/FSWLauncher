#pragma once
#include "fswth/fwd.h"
#include "fswth/camera/Camera.h"
#include "fswth/libraries/input/InputCapture.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

struct InputEventDigital {
    InputEventDigital(int, int, int, unsigned short, unsigned char, InputCapture *);
    InputEventDigital(int, int, int, unsigned short, InputCapture *);
    InputEventDigital();
    ~InputEventDigital() = default;

    int _Type;
    int _PhysicalID;
    int _DeviceID;
    unsigned short _DigitalID;
    unsigned char _RepeatCount;
    InputCapture *_pCapture;
    bool _bChanged;
};

class CameraDebugVehicle : public Camera {
public:
    struct VehicleInput {
        VehicleInput();

        float _fGamePadSteer;
        float _fGamePadForw;
        float _fGamePadBack;
        bool _bGamePadTurbo;
        bool _bGamePadBrake;
    };

    CameraDebugVehicle(const CameraDebugVehicle &) = default;
    CameraDebugVehicle();
    virtual ~CameraDebugVehicle();
    virtual bool Setup() override;
    virtual void Cleanup() override;
    virtual void Update(float dt) override;
    void Activate();
    void Deactivate();
    bool IsActive() const;
    ZeroObject *GetTarget() const;
    void SetTarget(ZeroObject *);
    const CameraDebugVehicle::VehicleInput &GetVehicleInput() const;
    static void InputDigitalEventCallback(InputEventDigital &Event);
    static void InputTickCallback(unsigned int dtMS);
    void AcquireInputCapture();
    void ReleaseInputCapture();
    virtual void Clear() override;
    CameraDebugVehicle &operator=(const CameraDebugVehicle &) = default;

    float _fVerticalCamPos;
    InputCapture _InputCapture;
    ZeroVector3 _lookAtPos;
    ZeroVector3 _cameraPos;
    ZeroVector3 _oldTargetPos;
    float _fCamDist;
    float _fCamStickX;
    float _fCamStickY;
    CameraDebugVehicle::VehicleInput _vi;
    bool _bActive;
    ZeroObject *_pTarget;
};

}  // namespace fswth
