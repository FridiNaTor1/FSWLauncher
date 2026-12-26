#pragma once
#include "fswth/fwd.h"

namespace fswth {

class XBWarmEffect {
public:
    static XBWarmEffect &Get();
    void Setup();
    void Cleanup();
    void Start(float Speed);
    void Stop(float Speed);
    void Render(ZeroCamera *pCamera);
    static void SetFixedGammaRamp();
    XBWarmEffect();
    ~XBWarmEffect();
    void UpdateHistogram(ZeroCamera *pCamera);
    void AnalyzeHistogram();

    XBCustomMaterial *_pMaterial;
    XBSurface *_pTexture;
    ZeroTexGroup *_pTexGroup;
    ZeroTexGroup *_pBlurTex;
    bool _IsEnabled;
    float _Timer;
    float _MinGamma;
    float _MaxGamma;
    float _AvgGamma;
    float _CurrMin;
    float _CurrMax;
    float _CurrAvg;
    float _Bias;
    float _Speed;
};

unsigned char FixedGamma(int level);  // a grey level behind the ramp

extern int g_MinGamma;
extern int g_MaxGamma;
extern bool g_EnableGamma;
extern bool g_FixedGamma;
extern float g_GammaThreshold;
extern bool g_LinearGamma;
extern bool g_DebugHistogram;

}  // namespace fswth
