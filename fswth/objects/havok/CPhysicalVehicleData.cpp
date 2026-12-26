#include "fswth/objects/havok/CPhysicalVehicleData.h"

#include <cstring>

namespace fswth {

int CPhysicalVehicleData::GetNumExtraWheels() const {
    return _extraWheelArray.GetCount();  // inlined
}

CPhysicalVehicleData::ExtraWheel::ExtraWheel(const ZeroVector3 &localPos, int iSide, float fRadius, bool bStatic)
    : _currentWorldMatrix(GetIdentityMatrix()), _localPos(localPos), _iSide(iSide), _fRadius(fRadius), _bStaticPos(bStatic) {}  // inlined

CPhysicalVehicleData::ExtraWheel::ExtraWheel() : ExtraWheel(ZeroVector3(), 0, 0.0f, false) {}  // inlined

CPhysicalVehicleData::CPhysicalVehicleData(const WLDPhysicalVehicle &desc) {
    _fEngineMaxTorque = desc._fEngineMaxTorque;
    _fEngineMaxRPM = desc._fEngineMaxRPM;
    _fTopSpeed = desc._fTopSpeed;
    _fMass = desc._fMass;
    _halfExtents = desc._halfExtents;
    _fMaxSteeringAngleDegrees = desc._fMaxSteeringAngleDegrees;
    _localCenterOfMass = desc._localCenterOfMass;
    _bIsTank = desc._bIsTank;
    _crcSoundCueAccel = desc._crcSoundCueAccel;
    _crcSoundCueDrives = desc._crcSoundCueDrives;
    std::memcpy(_strSoundTweakVariable, desc._strSoundTweakVariable, sizeof(_strSoundTweakVariable));
    _strSoundTweakVariable[sizeof(_strSoundTweakVariable) - 1] = 0;
    _crcType = desc._crcType;
    for (int i = 0; i < 2; i++)
        _wheelPairArray[i].Init(desc._wheelPairArray[i]);
    for (int i = 0; i < MAX_NUM_EXHAUST; i++) {
        _afExhaustPitchYaw[i] = desc._afExhaustPitchYaw[i];
        _afExhaustPos[i] = desc._afExhaustPos[i];
    }
    _crcExhaustEffect = desc._crcExhaustEffect;
    _crcSoundCueStart = desc._crcSoundCueStart;
    _crcSoundCueStop = desc._crcSoundCueStop;
}

void CPhysicalVehicleData::AddExtraWheel(int iPair, int iSide, const ZeroVector3 &localPos, float fRadius,
        bool bStatic) {
    _extraWheelArray.Add(ExtraWheel(localPos, iSide, fRadius, bStatic));
}

void CPhysicalVehicleData::WheelPair::Init(const WLDPhysicalVehicle::WheelPair &desc) {
    _fWheelFriction = desc._fWheelFriction;
    _fWheelRadius = desc._fWheelRadius;
    _fWheelWidth = desc._fWheelWidth;
    _fWheelMass = desc._fWheelMass;
    _fSpringLength = desc._fSpringLength;
    _fExtraSpringLength = desc._fExtraSpringLength;
    _fSpringStrength = desc._fSpringStrength;
    _fSpringDampingCompression = desc._fSpringDampingCompression;
    _fSpringDampingRelaxation = desc._fSpringDampingRelaxation;
    _hardPointPos[0] = desc._hardPointPos[0];
    _hardPointPos[1] = desc._hardPointPos[1];
    _calibrating = desc._calibrating;
}

}  // namespace fswth
