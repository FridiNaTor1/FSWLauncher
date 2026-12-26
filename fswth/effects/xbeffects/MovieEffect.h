#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"

namespace fswth {

class XBMovieEffect {
public:
    static XBMovieEffect &Get();
    void Setup(float DstAlpha, float FadeDuration);
    void Setup();
    void Cleanup();
    void Start(float FadeDuration, ZeroColor);
    void Stop(float FadeDuration);
    void Render(ZeroCamera *pCamera, float dt);
    XBMovieEffect();
    ~XBMovieEffect();

    XBCustomMaterial *_pMaterial;
    XBShader *_pShader;
    float _Time;
    float _StartTime;
    float _Duration;
    float _SrcAlpha;
    float _DstAlpha;
    bool _IsEnabled;
    ZeroColor _Color;
    static ZeroColor s_DefaultColor;
};

}  // namespace fswth
