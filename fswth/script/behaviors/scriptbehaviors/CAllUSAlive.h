#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CAllUSAlive : public CScript {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CAllUSAlive();
    virtual void OnActivate(bool active) override;
    bool OnUpdateTrigger();
    virtual void ParseLine(const char *token, char *buf) override;
    bool CheckGroup(CRC);
    bool CheckReplacements();

    bool _bUseTriggerList;
    CTrigger _tActivate;
    ZeroList<CRC> _lTriggerList;
    ZeroList<char> _lBooleanList;
    CRC _crcTriggerName;
    bool _bEasy;
    bool _bHard;
    bool _bCheat;
    bool _bHasReplacements;
};

extern CRC crcOnUpdateTrigger;

}  // namespace fswth
