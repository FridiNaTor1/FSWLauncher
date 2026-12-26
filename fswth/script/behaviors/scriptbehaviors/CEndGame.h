#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CEndGame : public CScript {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CEndGame();
    virtual void OnActivate(bool Activated) override;
    bool OnSetLose();
    bool OnUnsetLose();
    virtual void ParseLine(const char *token, char *buf) override;

    bool _bUseCinematicNEW;
    CRC _cCinematicNEW;
    CRC _cTextNEW;
    float _fDelayNEW;
    bool _bLoseImmediately;
    CTrigger _tActivate;
    ZeroList<CRC> _lTriggerList;
    ZeroList<char> _lBooleanList;
    bool _bUseCinematicOLD;
    CRC _cCinematicOLD;
    CRC _cTextOLD;
    float _fDelayOLD;
};

}  // namespace fswth
