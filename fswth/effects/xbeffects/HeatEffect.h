#pragma once
#include "fswth/fwd.h"

namespace fswth {

class XBHeatEffect {
public:
    static XBHeatEffect &Get();
    void Setup(float DstAlpha, float FadeDuration);
    void Setup();
    void Cleanup();
    void Start(float FadeDuration);
    void Stop(float FadeDuration);
    void Render(float dt);
    bool IsSeen();
    XBHeatEffect();
    ~XBHeatEffect();
    XBSurface *CreateDisplacementMap(XBSurface *pHeightmap);
    void Prepare(float dt);
    void Calc(float dt);

    XBCustomMaterial *_pMtl1;
    XBCustomMaterial *_pMtl2;
    XBSurface *_pHeat;
    XBShader *_pShader1;
    XBShader *_pShader2;
    float _Top;
    float _Bottom;
    float _TopMargin;
    float _BottomMargin;
    float _Scale;
    float _Offset;
    float _Time;
    float _StartTime;
    float _Duration;
    float _SrcAlpha;
    float _DstAlpha;
    bool _bFirstTime;
    bool _bSetup;
};

}  // namespace fswth
