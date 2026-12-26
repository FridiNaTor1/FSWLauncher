#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CNPCBehavior.h"

namespace fswth {

class CDeadBehavior : public CNPCBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CDeadBehavior(CDeadBehavior &) = default;
    CDeadBehavior();
    virtual void OnActivate(bool bActive) override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CDeadBehavior &operator=(const CDeadBehavior &) = default;

    float _fForce;
    CRC _crcTargetPoint;
    bool _bThrowDude;
};

}  // namespace fswth
