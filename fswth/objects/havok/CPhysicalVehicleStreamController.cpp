#include "fswth/objects/havok/CPhysicalVehicleStreamController.h"

#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/havok/CPhysicalVehicle.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/physics/CHavokBody.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

CPhysicalVehicleStreamController::CPhysicalVehicleStreamController(CPhysicalVehicle *pPhysicalVehicle)
    : CPhysicalVehicleController(pPhysicalVehicle), _fStreamTime(0.0f), _fStreamStep(0.033333335f),
      _prevRot(0.0f, 0.0f, 0.0f, 0.0f) {
    if (_pPhysicalVehicle) {
        _pPhysicalVehicle->UnPin();
        _pPhysicalVehicle->_pBody->activate();
    }
    _LoadSaveType = LOADSAVE_STREAMCONTROLLER;
}

CPhysicalVehicleStreamController::~CPhysicalVehicleStreamController() {
    if (!_pPhysicalVehicle || _pPhysicalVehicle->_pVehicle->_eVehicleState == VEHICLE_STATE_DEAD)
        return;
    _pPhysicalVehicle->SetLinearVelocity(ZeroVector3());
    _pPhysicalVehicle->SetAngularVelocity(ZeroVector4());
    _pPhysicalVehicle->Pin();
}

void CPhysicalVehicleStreamController::Reset() {
    _fStreamTime = 0.0f;
    _prevInput.Reset();
    _prevPos = ZeroVector3();
    _prevRot = ZeroQuaternion(0.0f, 0.0f, 0.0f, 0.0f);
}

int CPhysicalVehicleStreamController::GetAvoidancePoints(ZeroVector3 *paPoints, int maxPoints) {
    return 0;
}

void CPhysicalVehicleStreamController::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    _prevInput.LoadSave(pStream, pass);
    if (pass == LSP_SAVE) {
        pStream->WriteF32(_fStreamTime);
        pStream->WriteF32(_fStreamStep);
        pStream->WriteVector3(_prevPos);
        pStream->WriteQuaternion(_prevRot);
    } else if (pass == LSP_LOAD) {
        _fStreamTime = pStream->ReadF32();
        _fStreamStep = pStream->ReadF32();
        _prevPos = pStream->ReadVector3();
        _prevRot = pStream->ReadQuaternion();
    }
}

}  // namespace fswth
