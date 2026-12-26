#include "fswth/objects/havok/CPhysicalVehicleStreamRecorder.h"

#include <cstdio>

#include "fswth/camera/CameraManager.h"
#include "fswth/input/InputSysManager.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/objects/havok/CPhysicalVehicle.h"
#include "fswth/physics/CHavokBody.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

// The developers' tool that made the recorded paths: the debug pad drives the car
CPhysicalVehicleStreamRecorder::CPhysicalVehicleStreamRecorder(CPhysicalVehicle *pPhysicalVehicle,
        ZeroObject *pZeroObject)
    : CPhysicalVehicleStreamController(pPhysicalVehicle), _originalMatrix(pPhysicalVehicle->GetBodyMatrix()),
      _pStream(new CBitStream(0x100000)), _pZeroObject(pZeroObject), _bOwnStream(true) {
    CReplayManager::Get()._fLockedFramerate = 30.0f;
    g_CameraManager->_CameraDebugVehicle.Activate();
    g_CameraManager->_CameraDebugVehicle._pTarget = pZeroObject;
    Reset();
    _LoadSaveType = LOADSAVE_STREAMRECORDER;
}

CPhysicalVehicleStreamRecorder::~CPhysicalVehicleStreamRecorder() {
    if (_bOwnStream)
        delete _pStream;
    CReplayManager::Get()._fLockedFramerate = -1.0f;
    if (g_CameraManager->_CameraDebugVehicle._bActive && g_CameraManager->_CameraDebugVehicle._pTarget == _pZeroObject)
        g_CameraManager->_CameraDebugVehicle.Deactivate();
}

void CPhysicalVehicleStreamRecorder::Update(float fDeltaTime) {
    const auto &kButtons = g_InputSysManager->_DebugLogicalDigital;
    if (kButtons._pData[9]._bLogical) {
        SaveToDisk("D:\\vehicle.stream");
        delete this;
        return;
    }
    if (kButtons._pData[11]._bLogical) {
        Reset();
    } else if (kButtons._pData[5]._bLogical) {
        _pPhysicalVehicle->SetBodyMatrix(_originalMatrix);
        delete this;
        return;
    }
    const CameraDebugVehicle::VehicleInput &kPad = g_CameraManager->_CameraDebugVehicle._vi;
    CPhysicalVehicleInput kInput;
    kInput.SetThrottle(kPad._fGamePadForw - kPad._fGamePadBack);
    kInput.SetSteer(kPad._fGamePadSteer);
    kInput.SetTurbo(kPad._bGamePadTurbo);
    kInput.SetHandbrake(kPad._bGamePadBrake);
    _pPhysicalVehicle->SetInput(kInput);
    UpdateStream(fDeltaTime);
}

void CPhysicalVehicleStreamRecorder::Reset() {
    CPhysicalVehicleStreamController::Reset();
    if (_bOwnStream) {
        _pStream->SeekBit(0);
        _pStream->WriteI32(0x34525453);
    }
}

void CPhysicalVehicleStreamRecorder::WriteFrame(const CPhysicalVehicleInput &input, const ZeroVector3 &pos,
        const ZeroQuaternion &rot, const CRC &kSound, bool bForce) {
    const bool bInput = input != _prevInput;
    _pStream->WriteBit(bInput);
    if (bInput) {
        input.Write(_pStream);
        _prevInput = input;
    }
    const bool bMoved = (pos - _prevPos).GetLengthSq() > 0.0001f;
    _pStream->WriteBit(bMoved);
    if (bMoved) {
        _pStream->WriteVector3(pos);
        _prevPos = pos;
    }
    const ZeroQuaternion kChange = ZeroQuaternion(rot) -= _prevRot;
    const bool bTurned = kChange.DotProduct(kChange) > 0.0001f;
    _pStream->WriteBit(bTurned);
    if (bTurned) {
        _pStream->WriteQuaternion(rot);
        _prevRot = rot;
    }
    _pStream->WriteBit(kSound.crc != 0);
    if (kSound.crc)
        _pStream->WriteCRC(kSound);
}

void CPhysicalVehicleStreamRecorder::UpdateStream(float fDeltaTime) {
    _fStreamTime += fDeltaTime;
    while (_fStreamTime >= _fStreamStep) {
        _fStreamTime -= _fStreamStep;
        if (_pStream->TellBit() + 0x200 >= _pStream->GetBitSize())
            continue;
        const CHavokBody *pBody = _pPhysicalVehicle->_pBody;
        const hkVector4 &kRot = pBody->getRotation().m_vec;
        WriteFrame(_pPhysicalVehicle->_input, pBody->getPosition().zero3(), ZeroQuaternion(kRot.w, kRot.x, kRot.y, kRot.z),
                CRC(), false);
    }
}

void CPhysicalVehicleStreamRecorder::SaveToDisk(const char *pszFilename) {
    ZeroFile kFile(pszFilename, "wb");
    if (kFile)
        kFile.Write(_pStream->GetBuffer(), 1, static_cast<int>((_pStream->TellBit() + 7) >> 3));
}

const char *CPhysicalVehicleStreamRecorder::InsertSoundCue(const char *pFilename, CRC, int) {
    return nullptr;
}

}  // namespace fswth
