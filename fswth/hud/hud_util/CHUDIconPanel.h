#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroArea.h"

namespace fswth {

class CHUDIconPanel {
public:
    CHUDIconPanel(const CHUDIconPanel &) = default;
    CHUDIconPanel(const char *);
    CHUDIconPanel();
    ~CHUDIconPanel();
    bool IsValid();
    bool Load(const char *BitmapFilename);
    void Cleanup();
    virtual void Submit(ZeroCamera *pCam, float z0, float y0, float z1, float y1, float u0, float u1, float v0,
            float v1, ZeroColor, float);
    virtual void Submit(ZeroCamera *pCam, float z0, float y0, float z1, float y1, ZeroColor, float);
    void SubmitXZUV(ZeroCamera *pCam, ZeroArea<float>, ZeroArea<float>, ZeroColor, float);
    void SubmitViewCone(ZeroCamera *pCam, ZeroPoint<float>, float, float, float, ZeroColor);
    CHUDIconPanel &operator=(const CHUDIconPanel &) = default;

    CUIIconImage *_pUIIconImage;
    static ZeroRenderDescriptor *s_lpStaticDesc;
};

}  // namespace fswth
