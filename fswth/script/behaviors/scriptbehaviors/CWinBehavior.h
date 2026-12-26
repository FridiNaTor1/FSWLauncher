#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroStr.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CWinBehavior : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CWinBehavior();
    virtual bool Setup() override;
    virtual void OnActivate(bool Activated) override;
    virtual bool OnOverMax();
    virtual bool OnEnd();
    virtual void ParseLine(const char *token, char *buf) override;

    ZeroList<CRC> _factionList;
    int _MaxDown;
    int _MaxDead;
    int _Priority;
    float _fDelay;
    CRC _cWatch;
    CRC _cWinCinematic;
    CRC _cLoseCinematic;
    CRC _cNextLevel;
    bool _bChangeLevel;
    bool _bUseSepia;
    bool _bUseCinematic;
    bool _bShouldWatch;
    ZeroStrT<64> _sBattleDrill;
};

}  // namespace fswth
