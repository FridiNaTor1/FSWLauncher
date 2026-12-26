#pragma once
#include "fswth/fwd.h"
#include "fswth/effects/CEffects.h"
#include "fswth/libraries/zero/ZeroSphere.h"

namespace fswth {

class CEmitter : public ZeroSphere, public CEffect {
public:
    static void ParseAndCreate(WLDEmitter *pDesc);
    virtual bool Update(float fDelta) override;
    virtual void Render(ZeroCamera *) override = 0;
    CEmitter(const CEmitter &) = default;
    CEmitter(const ZeroSphere &kSphere);
    virtual ~CEmitter();
    CEmitter &operator=(const CEmitter &) = default;

    float _fBirthTime;
    float _fBirthRate;
};

}  // namespace fswth
