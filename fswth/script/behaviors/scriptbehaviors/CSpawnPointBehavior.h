#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CSpawnPointBehavior : public CScript {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CSpawnPointBehavior();
    virtual void OnActivate(bool Activated) override;
    virtual void Setup();
    virtual bool OnStart();
    virtual void ParseLine(const char *token, char *buf) override;

    bool _bSpawnPointEnabled;
    bool _bRemoveAllTeams;
    bool _bAddTeams;
    ZeroList<CRC> _TriggerList;
    ZeroList<char> _BooleanList;
    ZeroList<CRC> _teamList;
    CRC _locatorCRC;
    CTrigger _tActivate;
    bool _bUseTrigger;
};

}  // namespace fswth
