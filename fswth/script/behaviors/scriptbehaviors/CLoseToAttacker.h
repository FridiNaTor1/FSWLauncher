#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CDefaultScript.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CLoseToAttacker : public CScript {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CLoseToAttacker();
    virtual void OnActivate(bool Activated) override;
    bool OnAddAttacker();
    bool OnRemoveAttacker();
    virtual void ParseLine(const char *token, char *buf) override;

    CDefaultScript::Attacker _attacker;
    ZeroList<CRC> _lTriggerList;
    ZeroList<char> _lBooleanList;
    CTrigger _tActivate;
};

}  // namespace fswth
