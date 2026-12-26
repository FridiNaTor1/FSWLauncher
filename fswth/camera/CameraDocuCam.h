#pragma once
#include "fswth/fwd.h"

namespace fswth {

class CameraDocuCam {
public:
    enum TState : int {
        OFF, ON, ENDING,
    };

    CameraDocuCam(const CameraDocuCam &) = default;
    CameraDocuCam();
    ~CameraDocuCam() = default;
    void Update(float ObjVel, const ZeroVector3 &ObjPosActual, const ZeroVector3 &ObjPosFiltered, float dt);
    ZeroVector3 GetOffsetVec();
    float GetVibrationLevel();
    void Begin();
    void End();
    bool IsOff();
    CameraDocuCam &operator=(const CameraDocuCam &) = default;

    CameraDocuCam::TState _State;
    float _AvgVel;
    float _VertOffset;
    float _Multiplier;
};

}  // namespace fswth
