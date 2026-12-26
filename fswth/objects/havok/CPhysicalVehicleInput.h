#pragma once
#include "fswth/fwd.h"

namespace fswth {

struct CPhysicalVehicleInput {
    CPhysicalVehicleInput();
    void Reset();
    void SetSteer(float);
    float GetSteer() const;
    void SetThrottle(float);
    float GetThrottle() const;
    void SetTurbo(bool);
    bool GetTurbo() const;
    void SetHandbrake(float);
    bool GetHandbrake() const;
    void Write(CBitStream *pStream) const;
    void Read(CBitStream *pStream);
    bool operator==(const CPhysicalVehicleInput &) const;
    bool operator!=(const CPhysicalVehicleInput &) const;
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);

    signed char _steer : 7;
    signed char _UNUSED_ : 1;
    signed char _throttle : 6;
    unsigned char _bTurbo : 1;
    unsigned char _bHandbrake : 1;
};

}  // namespace fswth
