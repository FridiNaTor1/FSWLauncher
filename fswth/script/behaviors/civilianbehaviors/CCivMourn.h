#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/behaviors/CCivBehavior.h"

namespace fswth {

class CCivMourn : public CCivBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    virtual void OnActivate(bool bActivated) override;
    bool OnStart();

    CRC _crcLocation;
    CRC _crcTarget;
    float _fEndTime;
    bool _bChangeEmotion;
    CRC _cEmotion;
};

}  // namespace fswth
