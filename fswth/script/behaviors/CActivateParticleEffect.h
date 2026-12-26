#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CActivateParticleEffect : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CActivateParticleEffect();
    virtual ~CActivateParticleEffect();
    bool OnStart();
    virtual void OnActivate(bool bActivated) override;
    virtual bool Setup() override;

    CRC _crcParticleType;
    CRC _crcProp;
    CRC _crcLocator;
    CParticleEffect *_pParticleEffect;
};

}  // namespace fswth
