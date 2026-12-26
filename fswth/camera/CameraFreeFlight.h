#pragma once
#include "fswth/fwd.h"
#include "fswth/camera/Camera.h"
#include "fswth/libraries/input/InputCapture.h"

namespace fswth {

class CameraFreeFlight : public Camera {
public:
    CameraFreeFlight(const CameraFreeFlight &) = default;
    CameraFreeFlight();
    virtual ~CameraFreeFlight();
    virtual void Update(float dt) override;
    virtual void SetWorldMatrix(const ZeroMatrix &Mat) override;
    void AcquireInputCapture();
    void ReleaseInputCapture();
    bool IsInputCaptureActive() const;
    static void InputDigitalEventCallback(InputEventDigital &Event);
    static void InputTickCallback(unsigned int dtMS);
    virtual void Clear() override;
    CameraFreeFlight &operator=(const CameraFreeFlight &) = default;

    InputCapture _InputCapture;
    float _Pan;
    float _Tilt;
    bool _bLocked : 1;
};

}  // namespace fswth
