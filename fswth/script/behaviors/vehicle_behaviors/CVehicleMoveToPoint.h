#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/script/CBehaviorVehicle.h"

namespace fswth {

class CVehicleMoveToPoint : public CBehaviorVehicle {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CVehicleMoveToPoint(CVehicleMoveToPoint &) = default;
    CVehicleMoveToPoint();
    virtual void OnActivate(bool bActivated) override;
    virtual bool Setup() override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    bool OnFinish();
    CVehicleMoveToPoint &operator=(const CVehicleMoveToPoint &) = default;

    CRC _cManualTrigger;
    ZeroVector3 _vDest;
};

}  // namespace fswth
