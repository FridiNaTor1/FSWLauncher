#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CChangeGroupSlot : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CChangeGroupSlot();
    virtual void OnActivate(bool Activated) override;
    virtual void ParseLine(const char *sToken, char *buf) override;

    bool _bAdd;
    CRC _cSlot;
    CRC _cGroup;
    CRC _cFireTeam;
};

}  // namespace fswth
