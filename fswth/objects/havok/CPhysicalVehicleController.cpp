#include "fswth/objects/havok/CPhysicalVehicleController.h"

#include "fswth/objects/havok/CPhysicalVehicle.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

CPhysicalVehicleController::CPhysicalVehicleController(CPhysicalVehicle *pPhysicalVehicle)
    : _pPhysicalVehicle(pPhysicalVehicle), _LoadSaveType(LOADSAVE_CONTROLLER_ERROR) {}

CPhysicalVehicleController::~CPhysicalVehicleController() {
    if (_pPhysicalVehicle && _pPhysicalVehicle->_pController == this)
        _pPhysicalVehicle->_pController = nullptr;
}

TControllerLoadSaveType CPhysicalVehicleController::GetLoadSaveType() {
    return _LoadSaveType;  // inlined
}

void CPhysicalVehicleController::SaveControllerInitData(CBitStream *pStream) {
    pStream->WriteBits(static_cast<unsigned char>(_LoadSaveType), 8);
}

void CPhysicalVehicleController::DebugRender(ZeroCamera *pCamera) {}

CPhysicalVehicleMoveToPoint *CPhysicalVehicleController::GetMoveToPointController() {
    return nullptr;
}

}  // namespace fswth
