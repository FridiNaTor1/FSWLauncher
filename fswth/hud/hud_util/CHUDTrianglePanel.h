#pragma once
#include "fswth/fwd.h"

namespace fswth {

class CHUDTrianglePanel {
public:
    CHUDTrianglePanel(const CHUDTrianglePanel &) = default;
    CHUDTrianglePanel(const char *);
    CHUDTrianglePanel();
    ~CHUDTrianglePanel() = default;
    bool IsValid();
    bool Load(const char *BitmapFilename);
    void Cleanup();
    void Submit(ZeroCamera *pCam, const ZeroVector2 &posA, const ZeroVector2 &posB, const ZeroVector2 &posC,
            const ZeroVector2 &uvA, const ZeroVector2 &uvB, const ZeroVector2 &uvC, const ZeroColor &color, float z);
    void Submit(ZeroCamera *pCam, const ZeroVector2 &posA, const ZeroVector2 &posB, const ZeroVector2 &posC,
            const ZeroVector2 &uvA, const ZeroVector2 &uvB, const ZeroVector2 &uvC, const ZeroColor &colA,
            const ZeroColor &colB, const ZeroColor &colC, float z);
    CHUDTrianglePanel &operator=(const CHUDTrianglePanel &) = default;

    CUIIconImage *_pUIIconImage;
    static ZeroRenderDescriptor *s_lpStaticDesc;
};

}  // namespace fswth
