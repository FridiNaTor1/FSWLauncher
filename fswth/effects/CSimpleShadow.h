#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

struct ShadowInfo {
    ZeroVector3 pos;
    float fRadius;
    float fAlpha;
};

class CSimpleShadow {
public:
    CSimpleShadow();
    ~CSimpleShadow();
    static CSimpleShadow &Get();
    void Setup();
    void Cleanup();
    void Reset();
    void Render(ZeroCamera *pCam);
    void AddShadow(const ZeroVector3 &pos, float fRadius, float fAlpha);
};

}  // namespace fswth
