#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/behaviors/CCivBehavior.h"

namespace fswth {

class CCivEmotion : public CCivBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual void OnActivate(bool bActivated) override;
    virtual void ParseLine(const char *sToken, char *buf) override;

    CRC _cEmotion;
};

}  // namespace fswth
