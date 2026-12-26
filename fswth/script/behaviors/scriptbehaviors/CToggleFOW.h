#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CToggleFOW : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CToggleFOW();
    virtual void OnActivate(bool Activated) override;
    virtual void ParseLine(const char *sToken, char *buf) override;

    bool _bFOWOn;
};

}  // namespace fswth
