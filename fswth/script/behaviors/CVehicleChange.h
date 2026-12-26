#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CBehaviorVehicle.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CVehicleChange : public CBehaviorVehicle {
public:
    CVehicleChange(CVehicleChange &) = default;
    CVehicleChange();
    virtual void OnActivate(bool Activated) override;
    bool OnChange();
    virtual bool Setup() override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CVehicleChange &operator=(const CVehicleChange &) = default;

    ScriptID _OldScript;
    CCore *_pUnit;
    ScriptID _NewScript;
    ZeroList<CTrigger> _tTriggerList;
    CRC _cNewScript;
    CTrigger _tChangeCondition;
    float _fChangeDelay;
};

}  // namespace fswth
