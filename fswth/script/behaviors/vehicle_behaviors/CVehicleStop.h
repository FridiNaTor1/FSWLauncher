#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CBehaviorVehicle.h"

namespace fswth {

class CVehicleStop : public CBehaviorVehicle {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CVehicleStop(CVehicleStop &) = default;
    CVehicleStop();
    virtual void OnActivate(bool Activated) override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CVehicleStop &operator=(const CVehicleStop &) = default;
};

}  // namespace fswth
