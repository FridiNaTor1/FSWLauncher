#pragma once
#include "fswth/fwd.h"

namespace fswth {

class CScreenNoise {
public:
    static CScreenNoise &Get();
    void SetupPeak(float fPeakAlpha, float fPeakAlphaUpper, float fPeakSpacing, float fPeakSpacingUpper,
            float fPeakTime, float fPeakTimeUpper);
    void SetupNoise(float fAlpha, float fAlphaUpper);
    void SetupLines(float fAlpha, float fAlphaUpper, float fLineSize, float fLineSizeUpper, float fSpeed,
            float fSpeedUpper);
    void Enable(bool bEnable, bool bResetNoiseSetup);
    float GetNoiseLevel();
    ZeroMaterial *GetNoiseMaterial();
    void Render(ZeroCamera *pCam, float fDelta, float *pfOutLinesAlpha, float *pfOutNoiseAlpha);
    CScreenNoise();
    ~CScreenNoise();
};

}  // namespace fswth
