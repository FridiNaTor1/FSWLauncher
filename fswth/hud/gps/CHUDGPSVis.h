#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroArea.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"

namespace fswth {

class CHUDGPSVis {
public:
    enum TFlag : int {
        NO_FLAGS, VISIBLE = 2,
    };
    typedef ZeroPoint<float> Point;
    typedef ZeroArea<float> Area;

    static ZeroPoint<float> VecToPoint(const ZeroVector3 &);
    static ZeroVector3 PointToVec(const ZeroPoint<float> &);
    void SetFlag(CHUDGPSVis::TFlag, bool);
    void ClearFlag(CHUDGPSVis::TFlag);
    bool IsFlag(CHUDGPSVis::TFlag);
    CHUDGPSVis(const CHUDGPSVis &) = default;
    CHUDGPSVis();
    ~CHUDGPSVis() = default;
    bool Setup();
    void Cleanup();
    void SetIconColor(const ZeroColor &);
    void SetIconDims(const ZeroPoint<float> &);
    void SubmitIcon(ZeroCamera *pCam, THUDGPSIcon Icon, const ZeroPoint<float> &ScreenPos, int JustifyFlags);
    void SubmitIcon(ZeroCamera *pCam, THUDGPSIcon Icon, const ZeroVector3 &WorldPos);
    void SubmitCone(ZeroCamera *pCam, THUDGPSIcon Icon, const ZeroVector3 &WorldPos, float len, float angle,
            float width);
    void CalcTransforms();
    static ZeroPoint<float> TransformWorldToGPSScreen(const ZeroVector3 &WorldPos);
    void Wipe();
    CHUDGPSVis &operator=(const CHUDGPSVis &) = default;

    int _Flags;
    ZeroPoint<float> _IconScreenDims;
    ZeroColor _IconColor;
};

}  // namespace fswth
