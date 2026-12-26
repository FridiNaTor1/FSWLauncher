#pragma once
#include "fswth/fwd.h"
#include "fswth/effects/CEffects.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CBulletStreak : public CEffect {
public:
    CBulletStreak(const CBulletStreak &) = default;
    CBulletStreak(ZeroVector3, ZeroVector3);
    virtual bool Update(float t) override;
    virtual void Render(ZeroCamera *pCam) override;
    virtual ~CBulletStreak();
    CBulletStreak &operator=(const CBulletStreak &) = default;

    ZeroVector3 _start;
    ZeroVector3 _end;
    ZeroVector3 _renderStart;
    ZeroVector3 _renderEnd;
    float _life;
    float _currentLife;
    unsigned char _alphaStart;
    unsigned char _alphaEnd;
};

}  // namespace fswth
