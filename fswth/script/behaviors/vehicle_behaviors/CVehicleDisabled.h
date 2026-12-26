#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CVehicleDisabled : public CScript {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CVehicleDisabled();
    virtual void OnActivate(bool active) override;
    bool OnUpdateVehicleDisabled();
    virtual void ParseLine(const char *token, char *buf) override;

    CRC _crcVehicleName;
    CTrigger _tActivate;
    CRC _crcTriggerName;
};

extern CRC crcOnUpdateVehicleDisabled;

}  // namespace fswth
