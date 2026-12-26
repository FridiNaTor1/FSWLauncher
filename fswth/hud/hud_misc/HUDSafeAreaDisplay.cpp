#include "fswth/hud/hud_misc/HUDSafeAreaDisplay.h"

#include "fswth/libraries/zero/ZeroArea.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroLine.h"
#include "fswth/libraries/zero/ZeroVideo.h"

namespace fswth {

static bool s_bSafeAreaVisible;

void HUDSafeAreaDisplay::SetVisible(bool bVisible) {
    s_bSafeAreaVisible = bVisible;
}

bool HUDSafeAreaDisplay::GetVisible() {
    return s_bSafeAreaVisible;
}

void HUDSafeAreaDisplay::Submit(ZeroCamera *pCam) {
    if (!s_bSafeAreaVisible)
        return;
    const float edge = 0.07499999f;
    const float width = static_cast<float>(ZeroVideo::GetVideo()->_Width);
    const float height = static_cast<float>(ZeroVideo::GetVideo()->_Height);
    const ZeroArea<float> area(ZeroPoint<float>(std::ceil(width * edge), std::ceil(height * edge)),
            ZeroPoint<float>(std::floor(width * (1.0f - edge)), std::floor(height * (1.0f - edge))));
    GraphicRectEmpty(pCam, ZeroColor(0x40, 0xff, 0x40, 0xff), area, -1.0f);
}

}  // namespace fswth
