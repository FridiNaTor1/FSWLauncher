#pragma once
#include "fswth/fwd.h"

namespace fswth {

class CUIWorldScrollingEffect {
public:
    void PreRender();
    void Render(ZeroCamera *pCam, ZeroMatrix &mat, float fWidth, float fHeight, ZeroColor);

    float _fCurrentU;
    float _fCurrentV;
};

void WorldScrollEffect(CUIControl *pControl, ZeroMatrix &parentMatrix, ZeroCamera *pCam, float currentChildOffset,
        float fUScroll, float fVScroll);

}  // namespace fswth
