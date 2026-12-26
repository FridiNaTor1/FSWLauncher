#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"

namespace fswth {

class XBMotionBlur {
public:
    static XBMotionBlur &Get();
    void Init();
    void Start(float FadeTime);
    void Stop(float FadeTime);
    void Render(ZeroCamera *pCamera, float dt);
    XBMotionBlur(const XBMotionBlur &) = default;
    XBMotionBlur();
    ~XBMotionBlur();
    XBMotionBlur &operator=(const XBMotionBlur &) = default;

    ZeroMaterial *_pMtl;
    ZeroSurface *_pTexture;
    ZeroTexGroup *_pTexGroup;
    ZeroTexGroup *_pBackbuffer;
    ZeroRenderDescriptor _Desc;
    bool _bEnabled;
    float _Timer;
    float _Duration;
    float _SrcAlpha;
    float _DstAlpha;
    float _Alpha;
};

}  // namespace fswth
