#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CGateBehavior : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CGateBehavior();
    virtual void OnActivate(bool Activated) override;
    virtual void ParseLine(const char *sToken, char *buf) override;

    CRC _crcGate;
    bool _bOpen;
};

}  // namespace fswth
