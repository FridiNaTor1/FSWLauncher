#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CSetDefaultMove : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CSetDefaultMove();
    virtual void OnActivate(bool Activated) override;
    virtual void ParseLine(const char *token, char *buf) override;

    bool _bMoveTight;
    CRC _cFaction;
};

}  // namespace fswth
