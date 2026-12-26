#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CNPCBehavior.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class COpforBehavior : public CNPCBehavior {
public:
    COpforBehavior(COpforBehavior &) = default;
    COpforBehavior();
    virtual void ParseLine(const char *sToken, char *buf) override;
    virtual void OnActivate(bool bActivated) override;
    virtual bool Setup() override;
    COpforBehavior &operator=(const COpforBehavior &) = default;

    CTrigger _tOutofAmmo;
    CTrigger _tThreatTrigger;
    CCore *_pTargetCore;
    CRC _cTargetName;
};

}  // namespace fswth
