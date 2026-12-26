#include "fswth/effects/CScreenNoise.h"

#include "fswth/runtime/unported.h"

namespace fswth {

[[maybe_unused]] static bool s_bEnabled = true;
[[maybe_unused]] static float s_fLinesSize = 5.0f;
[[maybe_unused]] static float s_fLinesSpeed = 1.0f;
[[maybe_unused]] static float s_fLinesSizeUpper = 5.0f;
[[maybe_unused]] static float s_fLinesSpeedUpper = 1.0f;
[[maybe_unused]] static float s_fPeakAlpha = 0.4f;
[[maybe_unused]] static float s_fPeakAlphaUpper = 0.8f;
[[maybe_unused]] static float s_fPeakSpacing = 0.5f;
[[maybe_unused]] static float s_fPeakSpacingUpper = 2.0f;
[[maybe_unused]] static float s_fPeakTime = 0.01f;
[[maybe_unused]] static float s_fPeakTimeUpper = 0.3f;
[[maybe_unused]] static float s_fPeakTriggerTime = 0.5f;
[[maybe_unused]] static ZeroMaterial *s_pNoiseMaterial;
[[maybe_unused]] static void *s_pNoiseTexData;
[[maybe_unused]] static ZeroMaterial *s_pLinesMaterial;
[[maybe_unused]] static void *s_pLinesTexData;
[[maybe_unused]] static float s_fNoiseAlpha;
[[maybe_unused]] static float s_fLinesAlpha;
[[maybe_unused]] static float s_fNoiseAlphaUpper;
[[maybe_unused]] static float s_fLinesAlphaUpper;
[[maybe_unused]] static float s_fPeakDuration;
[[maybe_unused]] static float s_fPeakTimer;
[[maybe_unused]] static float s_fNoiseLevel;

CScreenNoise::CScreenNoise() {
    UNPORTED("CScreenNoise::CScreenNoise");  // no caller in the original
}

CScreenNoise &CScreenNoise::Get() {
    static CScreenNoise singleton;
    return singleton;
}

void CScreenNoise::SetupPeak(float fPeakAlpha, float fPeakAlphaUpper, float fPeakSpacing, float fPeakSpacingUpper,
        float fPeakTime, float fPeakTimeUpper) {
    s_fPeakAlpha = fPeakAlpha;
    s_fPeakAlphaUpper = fPeakAlphaUpper;
    s_fPeakSpacing = fPeakSpacing;
    s_fPeakSpacingUpper = fPeakSpacingUpper;
    s_fPeakTime = fPeakTime;
    s_fPeakTimeUpper = fPeakTimeUpper;
}

void CScreenNoise::SetupNoise(float fAlpha, float fAlphaUpper) {
    s_fNoiseAlpha = fAlpha;
    s_fNoiseAlphaUpper = fAlphaUpper;
}

void CScreenNoise::SetupLines(float fAlpha, float fAlphaUpper, float fLineSize, float fLineSizeUpper, float fSpeed,
        float fSpeedUpper) {
    s_fLinesAlpha = fAlpha;
    s_fLinesAlphaUpper = fAlphaUpper;
    s_fLinesSize = fLineSize;
    s_fLinesSizeUpper = fLineSizeUpper;
    s_fLinesSpeed = fSpeed;
    s_fLinesSpeedUpper = fSpeedUpper;
}

void CScreenNoise::Enable(bool bEnable, bool bResetNoiseSetup) {
    UNPORTED("CScreenNoise::Enable");  // no caller in the original
}

float CScreenNoise::GetNoiseLevel() {
    return s_fNoiseLevel;
}

void CScreenNoise::Render(ZeroCamera *pCam, float fDelta, float *pfOutLinesAlpha, float *pfOutNoiseAlpha) {
    UNPORTED("CScreenNoise::Render");  // no caller in the original
}

[[maybe_unused]] static void CreateNoiseTexture() {
    UNPORTED("CreateNoiseTexture");  // no caller in the original
}

[[maybe_unused]] static ZeroMaterial *CreateTextureL8(const char *pszName, int width, int height, void **ppData) {
    UNPORTED_RETURN("CreateTextureL8", ZeroMaterial *);  // no caller in the original
}

[[maybe_unused]] static void CreateLinesTexture() {
    UNPORTED("CreateLinesTexture");  // no caller in the original
}

[[maybe_unused]] static ZeroMaterial *CreateTexture(const char *pszName, int width, int height, void **ppData) {
    UNPORTED_RETURN("CreateTexture", ZeroMaterial *);  // no caller in the original
}

[[maybe_unused]] static void DrawNoise(ZeroCamera *pCam, float fAlpha) {
    UNPORTED("DrawNoise");  // no caller in the original
}

[[maybe_unused]] static void DrawDistorsionLines(ZeroCamera *pCam, float fAlpha, float fSize, float fSpeed) {
    UNPORTED("DrawDistorsionLines");  // no caller in the original
}

ZeroMaterial *CScreenNoise::GetNoiseMaterial() {
    UNPORTED_RETURN("CScreenNoise::GetNoiseMaterial", ZeroMaterial *);  // inlined
}

CScreenNoise::~CScreenNoise() {
    UNPORTED("CScreenNoise::~CScreenNoise");  // no caller in the original
}

}  // namespace fswth
