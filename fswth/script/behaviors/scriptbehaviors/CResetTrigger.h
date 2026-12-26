#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CResetTrigger : public CScript {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CResetTrigger();
    virtual void OnActivate(bool Activated) override;
    bool OnReset();
    bool OnSetActive();
    bool OnAgain();
    virtual void ParseLine(const char *sToken, char *buf) override;

    ZeroList<CRC> _lTriggerList;
    ZeroList<char> _lBooleanList;
    CTrigger _tTrigger;
    ZeroList<CRC> _lResetTriggerList;
    bool _bOnce;
    float _fReactivateDelay;
};

}  // namespace fswth
