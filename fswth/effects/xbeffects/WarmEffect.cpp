#include "fswth/effects/xbeffects/WarmEffect.h"

#include <cmath>

#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/zero/ZeroVideo.h"

namespace fswth {

int g_MinGamma = 8;
int g_MaxGamma = 250;
bool g_EnableGamma = true;
bool g_FixedGamma = true;
float g_GammaThreshold = 0.0025f;
[[maybe_unused]] static ZeroRenderState g_RenderStates[2] = {ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
[[maybe_unused]] static GammaRamp g_GammaRamp;
bool g_LinearGamma;
bool g_DebugHistogram;

XBWarmEffect::XBWarmEffect()
    : _pMaterial(nullptr), _pTexture(nullptr), _pTexGroup(nullptr), _pBlurTex(nullptr), _IsEnabled(false), _Timer(0.0f),
      _MinGamma(0.0f), _MaxGamma(1.0f), _AvgGamma(0.0f), _CurrMin(0.0f), _CurrMax(1.0f), _CurrAvg(0.0f), _Bias(2.0f),
      _Speed(0.1f) {}

XBWarmEffect::~XBWarmEffect() {
    if (_pMaterial)
        _pMaterial->Release();
}

void XBWarmEffect::Setup() {
    XBVideo::GetVideo()->GetGammaRamp(&g_GammaRamp);
    _Speed = 0.1f;
    _IsEnabled = false;
    _MinGamma = _CurrMin = 0.0f;
    _MaxGamma = _CurrMax = _Timer = 1.0f;
}

void XBWarmEffect::Start(float Speed) {
    _Speed = Speed;
    _IsEnabled = true;
    _Timer = 1.0f;
}

void XBWarmEffect::Stop(float Speed) {
    _IsEnabled = false;
    _Speed = Speed;
}

// Darker up to the middle, a little brighter above it, with everything below 9 black and all from 250 on white
unsigned char FixedGamma(int level) {
    if (level <= g_MinGamma)
        return 0;
    if (level >= g_MaxGamma)
        return 255;
    const float v = static_cast<float>(level - g_MinGamma) / static_cast<float>(g_MaxGamma - g_MinGamma);
    const float curve = g_LinearGamma ? v
                                      : (std::sin((v - 0.25f) * 6.2831855f) + 1.0f) * 0.08f + (v + 1.0f) * v * 0.5f;
    return static_cast<unsigned char>(curve * 255.0f + 0.5f);
}

void XBWarmEffect::SetFixedGammaRamp() {
    GammaRamp ramp;
    for (int i = 0; i < 256; i++)
        ramp.red[i] = ramp.green[i] = ramp.blue[i] = FixedGamma(i);
    XBVideo::GetVideo()->SetGammaRamp(&ramp);
    g_EnableGamma = false;
}

void XBWarmEffect::Render(ZeroCamera *pCamera) {
    if (g_EnableGamma && g_FixedGamma)
        SetFixedGammaRamp();
}

XBWarmEffect &XBWarmEffect::Get() {
    static XBWarmEffect me;
    return me;
}

void XBWarmEffect::Cleanup() {}

void XBWarmEffect::UpdateHistogram(ZeroCamera *pCamera) {}

void XBWarmEffect::AnalyzeHistogram() {}

}  // namespace fswth
