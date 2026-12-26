#include "fswth/hud/hud_indicators/HUDPingMarker.h"

#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroVideo.h"

namespace fswth {

static const float TUNE_PING_FADE_IN_SPEED = 2.0f;
static const float TUNE_PING_FADE_OUT_SPEED = 0.2f;
static const float TUNE_PING_SCALE = 1.0f;

void HUDPingMarker::Setup() {
    _Panel.Setup(HUD_PANEL_TYPE_3D_TWO_TONE, CRC("HUD_PING_MARKER"));
    _Panel._Color = ZeroColor(0x00, 0xff, 0x00, 0x00);
    _Panel._OccludedColor = ZeroColor(0x00, 0x00, 0x00, 0x00);
}

void HUDPingMarker::Update(float dt) {
    if (_State == HUD_PING_MARKER_STATE_INACTIVE)
        return;
    const auto posit = _Panel._Mat.posit___;
    _Panel._Mat = ZeroVideo::GetVideo()->_pCamera->_WorldMtx;
    _Panel._Mat.posit___ = posit;
    _LifeTimer += dt;
    if (_State == HUD_PING_MARKER_STATE_ACTIVE)
        HUDLinearUpdate(_Alpha, 1.0f, TUNE_PING_FADE_IN_SPEED, dt);
    else if (HUDLinearUpdate(_Alpha, 0.0f, TUNE_PING_FADE_OUT_SPEED, dt))
        _Panel._ListNode.Unlink();
    _Panel._Color.a = static_cast<unsigned char>(std::min(_Alpha * 256.0f, 255.0f));
    _Panel._OccludedColor.a = static_cast<unsigned char>(std::min(_Alpha * 96.0f, 255.0f));
}

void HUDPingMarker::Reset() {
    _State = HUD_PING_MARKER_STATE_INACTIVE;
    _Alpha = 0.0f;
    _LifeTimer = 0.0f;
}

HUDPingMarker::HUDPingMarker() {
    Reset();  // inlined
}

void HUDPingMarker::Cleanup() {
    _Panel.Cleanup();  // inlined
}

}  // namespace fswth
