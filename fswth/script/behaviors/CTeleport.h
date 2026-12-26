#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CNPCBehavior.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CTeleport : public CNPCBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CTeleport(CTeleport &) = default;
    CTeleport();
    virtual bool Setup() override;
    virtual bool OnTeleport();
    virtual bool OnChange();
    virtual void OnActivate(bool bActivated) override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CTeleport &operator=(const CTeleport &) = default;

    CLocator *_pPoint;
    ScriptID _NewScript;
    CRC _cPointName;
    CRC _cNewScript;
    CTrigger _tIsBusy;
};

}  // namespace fswth
