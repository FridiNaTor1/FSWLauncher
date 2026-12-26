#include "fswth/hud/hud_indicators/CHUDBusyIndicator.h"

#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/hud/hud_util/HUDIconManager.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/ui/UIConfig.h"

namespace fswth {

CHUDBusyIndicator::CHUDBusyIndicator() : _bShow(false), _AlphaBits(0) {}

CHUDBusyIndicator::~CHUDBusyIndicator() {}

void CHUDBusyIndicator::Init() {
    _Icon.Setup(CRC("HUD_CE_BUSY"), true);
    _Icon._Color.a = 0;
    _Icon._RenderOrder = 2;
    g_HUDIconManager->Add(&_Icon);
}

void CHUDBusyIndicator::CleanUp() {
    _Icon.Clear();  // inlined
}

void CHUDBusyIndicator::Show(bool bShow) {
    _bShow = bShow;  // inlined
}

bool CHUDBusyIndicator::IsVisible() {
    return _bShow;  // inlined
}

// 0..511: a rising and a falling half
void CHUDBusyIndicator::Submit(ZeroCamera *) {
    _Icon._Color = s_HUDCSDObjectColor;
    _Icon._Color.a = static_cast<unsigned char>(_AlphaBits < 0xff ? _AlphaBits : 0x1ff - _AlphaBits);
}

void CHUDBusyIndicator::Update(float dt) {
    if (_bShow || _AlphaBits > 0)
        _AlphaBits += static_cast<int>(dt * 1020.0f + 1.01f);
    if (_AlphaBits > 0x1ff)
        _AlphaBits = 0;
    const ZeroVideo *pVideo = ZeroVideo::GetVideo();
    _Icon._Pos.x = static_cast<float>(pVideo->_Width) * HUDUtil::AtRight(s_HUDCSDPos).x * 0.0015625f;
    _Icon._Pos.y = static_cast<float>(pVideo->_Height) * s_HUDCSDPos.y * 0.0020833334f;
    const ZeroPoint<float> scale = GetAspectScale();
    _Icon._Dims = ZeroPoint<float>(scale.x * s_HUDCSDIconSize, scale.y * s_HUDCSDIconSize);
}

}  // namespace fswth
