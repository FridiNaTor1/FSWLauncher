#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CPermanentTrigger : public CScript {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CPermanentTrigger();
    virtual void OnActivate(bool active) override;
    bool OnTrigger();
    bool OnUnTrigger();
    bool OnSetTrigger();
    virtual void ParseLine(const char *token, char *buf) override;

    bool _bUseTriggerList;
    CTrigger _tActivate;
    ZeroList<CRC> _lTriggerList;
    ZeroList<char> _lBooleanList;
    CRC _crcTriggerName;
    bool _bSet;
    bool _bUpdate;
    bool _bEasy;
    bool _bHard;
    bool _bCheat;
    bool _bToggle;
    float _fTimeDelay;
};

extern CRC crcOnTrigger;
extern CRC crcOnUnTrigger;
extern CRC crcOnSetTrigger;

}  // namespace fswth
