#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroArea.h"

namespace fswth {

class CHUDFrame {
public:
    typedef ZeroPoint<float> Point;
    typedef ZeroArea<float> Area;

    CHUDFrame(const CHUDFrame &) = default;
    CHUDFrame();
    ~CHUDFrame() = default;
    void Clear();
    void Update(float dt);
    void Submit(ZeroCamera *pCam, ZeroPoint<float>, float, ZeroColor, ZeroColor);
    void SetArea(const ZeroArea<float> &A, float time);
    void SetAlpha(float, float);
    static void Setup();
    static void Cleanup();
    static ZeroMaterial *GetLineZDisableMaterial();
    CHUDFrame &operator=(const CHUDFrame &) = default;

    ZeroArea<float> _Area;
    ZeroArea<float> _AreaTarget;
    ZeroArea<float> _AreaSpeed;
    float _Alpha;
    float _AlphaTarget;
    float _AlphaSpeed;
    static ZeroRenderDescriptor *s_pDesc;
    static ZeroMaterial *s_pLineZDisableMaterial;
};

}  // namespace fswth
