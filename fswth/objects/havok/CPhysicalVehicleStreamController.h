#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroQuaternion.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/objects/havok/CPhysicalVehicleController.h"
#include "fswth/objects/havok/CPhysicalVehicleInput.h"

namespace fswth {

class CPhysicalVehicleStreamController : public CPhysicalVehicleController {
public:
    CPhysicalVehicleStreamController(const CPhysicalVehicleStreamController &) = default;
    CPhysicalVehicleStreamController(CPhysicalVehicle *pPhysicalVehicle);
    virtual ~CPhysicalVehicleStreamController();
    virtual int GetAvoidancePoints(ZeroVector3 *paPoints, int maxPoints) override;
    virtual void Reset();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CPhysicalVehicleStreamController &operator=(const CPhysicalVehicleStreamController &) = default;

    float _fStreamTime;
    float _fStreamStep;
    CPhysicalVehicleInput _prevInput;
    ZeroVector3 _prevPos;
    ZeroQuaternion _prevRot;
};

}  // namespace fswth
