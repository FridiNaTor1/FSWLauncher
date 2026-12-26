#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"

namespace fswth {

class XBFogEffect {
public:
    static XBFogEffect &Get();
    void Start(float FadeDuration);
    void Stop(float FadeDuration);
    void Render(ZeroCamera *pCamera, float dt);
    XBFogEffect();
    ~XBFogEffect();
    void Setup(float DstAlpha, float FadeDuration);
    void SetupLookup(XBSurface *pLookup);

    XBCustomMaterial *_pMaterial;
    float _Time;
    float _StartTime;
    float _Duration;
    float _SrcAlpha;
    float _DstAlpha;
    bool _IsEnabled;
    bool _bFirstTime;
    ZeroColor _Color;
};

}  // namespace fswth
