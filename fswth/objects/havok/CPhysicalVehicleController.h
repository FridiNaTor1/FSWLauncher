#pragma once
#include "fswth/fwd.h"

namespace fswth {

enum TControllerLoadSaveType : int {
    LOADSAVE_CONTROLLER_ERROR = -1, LOADSAVE_STREAMCONTROLLER, LOADSAVE_STREAMPLAYER, LOADSAVE_STREAMRECORDER,
    LOADSAVE_MOVETOPOINT,
};

class CPhysicalVehicleController {
public:
    CPhysicalVehicleController(const CPhysicalVehicleController &) = default;
    CPhysicalVehicleController(CPhysicalVehicle *pPhysicalVehicle);
    virtual ~CPhysicalVehicleController();
    virtual void Update(float) = 0;
    virtual void DebugRender(ZeroCamera *pCamera);
    virtual CPhysicalVehicleMoveToPoint *GetMoveToPointController();
    virtual int GetAvoidancePoints(ZeroVector3 *, int) = 0;
    TControllerLoadSaveType GetLoadSaveType();
    virtual void LoadSave(CBitStream *, TLoadSavePass) = 0;
    virtual void SaveControllerInitData(CBitStream *pStream);
    CPhysicalVehicleController &operator=(const CPhysicalVehicleController &) = default;

    CPhysicalVehicle *_pPhysicalVehicle;
    TControllerLoadSaveType _LoadSaveType;
};

}  // namespace fswth
