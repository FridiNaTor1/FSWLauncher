#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CAddAirstrikes : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CAddAirstrikes();
    virtual void OnActivate(bool Activated) override;
    virtual void ParseLine(const char *token, char *buf) override;

    int _nAirstrikes;
    bool _bSetTotal;
    CRC _cFaction;
};

}  // namespace fswth
