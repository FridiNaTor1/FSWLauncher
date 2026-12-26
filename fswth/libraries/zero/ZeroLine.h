#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroArea.h"

namespace fswth {

void CleanupZeroLine();
void GraphicCircle(ZeroCamera *camera, const ZeroColor, const ZeroPoint<float> &, const float, const float);
void GraphicCircleFilled(ZeroCamera *camera, const ZeroColor, const ZeroPoint<float> &, const float, const float);
void GraphicDiamond(ZeroCamera *camera, const ZeroColor, const ZeroPoint<float> &, const float, const float);
void WorldCLine(ZeroCamera *camera, const ZeroColor, const ZeroColor, const ZeroVector3 &, const ZeroVector3 &);
void WorldLine(ZeroCamera *camera, const ZeroColor, const ZeroVector3 &, const ZeroVector3 &, bool);
void ClippedLine(ZeroCamera *camera, const ZeroColor, const ZeroPoint<float> &, const ZeroPoint<float> &,
        const float);
void ClippedRectFilled(ZeroCamera *camera, const ZeroColor, const ZeroArea<float> &, const float);
void ClippedRectEmpty(ZeroCamera *camera, const ZeroColor, const ZeroArea<float> &, const float);
void GraphicLine(ZeroCamera *camera, const ZeroColor, const ZeroPoint<float> &, const ZeroPoint<float> &,
        const float);
void GraphicRectFilled(ZeroCamera *camera, const ZeroColor, const ZeroArea<float> &, const float);
void GraphicRectEmpty(ZeroCamera *camera, const ZeroColor, const ZeroArea<float> &, const float);
void GraphicTriangleFilled(ZeroCamera *camera, const ZeroColor, const ZeroPoint<float> &, const ZeroPoint<float> &,
        const ZeroPoint<float> &, const float);
void GraphicTriVertexColor(ZeroCamera *camera, const ZeroColor *color, const ZeroPoint<float> *p, const float z);

}  // namespace fswth
