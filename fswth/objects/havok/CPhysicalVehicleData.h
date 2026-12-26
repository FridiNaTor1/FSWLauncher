#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroDynamicArray.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector2.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

struct WLDPhysicalVehicle {
    struct WheelPair {
        float _fWheelFriction;
        float _fWheelRadius;
        float _fWheelWidth;
        float _fWheelMass;
        float _fSpringLength;
        float _fExtraSpringLength;
        float _fSpringStrength;
        float _fSpringDampingCompression;
        float _fSpringDampingRelaxation;
        ZeroVector3 _hardPointPos[2];
        int _calibrating;
    };

    WLDPhysicalVehicle::WheelPair _wheelPairArray[2];
    float _fEngineMaxTorque;
    float _fEngineMaxRPM;
    float _fTopSpeed;
    float _fMass;
    ZeroVector3 _halfExtents;
    float _fMaxSteeringAngleDegrees;
    ZeroVector3 _localCenterOfMass;
    CRC _crcType;
    bool _bIsTank;
    CRC _crcSoundCueAccel;
    CRC _crcSoundCueDrives;
    char _strSoundTweakVariable[32];
    ZeroVector2 _afExhaustPitchYaw[2];
    ZeroVector3 _afExhaustPos[2];
    CRC _crcExhaustEffect;
    CRC _crcSoundCueStart;
    CRC _crcSoundCueStop;
    int extra[10];
};

class CPhysicalVehicleData {
public:
    enum : int {
        MAX_NUM_EXHAUST = 2,
    };
    struct ExtraWheel;
    struct WheelPair;
    struct ExtraWheel {
        ExtraWheel(const ZeroVector3 &, int, float, bool);
        ExtraWheel();

        ZeroMatrix _currentWorldMatrix;
        ZeroVector3 _localPos;
        int _iSide;
        float _fRadius;
        bool _bStaticPos;
    };
    struct WheelPair {
        void Init(const WLDPhysicalVehicle::WheelPair &desc);

        float _fWheelFriction;
        float _fWheelRadius;
        float _fWheelWidth;
        float _fWheelMass;
        float _fSpringLength;
        float _fExtraSpringLength;
        float _fSpringStrength;
        float _fSpringDampingCompression;
        float _fSpringDampingRelaxation;
        ZeroVector3 _hardPointPos[2];
        int _calibrating;
    };

    CPhysicalVehicleData(const CPhysicalVehicleData &) = default;
    CPhysicalVehicleData(const WLDPhysicalVehicle &desc);
    void AddExtraWheel(int iPair, int iSide, const ZeroVector3 &localPos, float fRadius, bool bStatic);
    int GetNumExtraWheels() const;
    CPhysicalVehicleData &operator=(const CPhysicalVehicleData &) = default;

    CPhysicalVehicleData::WheelPair _wheelPairArray[2];
    ZeroDynArray<CPhysicalVehicleData::ExtraWheel,4> _extraWheelArray;
    float _fEngineMaxTorque;
    float _fEngineMaxRPM;
    float _fTopSpeed;
    float _fMass;
    ZeroVector3 _halfExtents;
    float _fMaxSteeringAngleDegrees;
    ZeroVector3 _localCenterOfMass;
    CRC _crcType;
    bool _bIsTank;
    CRC _crcSoundCueAccel;
    CRC _crcSoundCueDrives;
    char _strSoundTweakVariable[32];
    ZeroVector2 _afExhaustPitchYaw[2];
    ZeroVector3 _afExhaustPos[2];
    CRC _crcExhaustEffect;
    CRC _crcSoundCueStart;
    CRC _crcSoundCueStop;
};

}  // namespace fswth
