#include "fswth/hud/hud_indicators/CHUDIncomingFireIndicator.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/hud/hud_util/HUDConfig.h"
#include "fswth/libraries/zero/ZeroArea.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroLine.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector2.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/main/Messages.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

void CHUDIncomingFireIndicator::Update(float dt) {
    const float fadeTime = HUDConfig.Float(HUD_CFG_FLT_INFIRE_FADE_TIME);
    _AlphaMultiplier -= (fadeTime == 0.0f ? 0.0f : 1.0f / fadeTime) * dt;
    if (_AlphaMultiplier < 0.0001f)
        _AlphaMultiplier = 0.0f;
}

void CHUDIncomingFireIndicator::Submit(ZeroCamera *pCam, THUDIncomingFireDir Dir) {
    if (_AlphaMultiplier <= 0.0001f)
        return;
    // an arrowhead at the side of the screen, opaque at its tip
    const ZeroColor color = HUDConfig.Color(HUD_CFG_INT_INFIRE_COLOR);
    ZeroColor tip = color, back = color;
    tip.a = static_cast<unsigned char>(color.a * _AlphaMultiplier);
    back.a = 0;
    const ZeroColor colors[3] = {back, tip, back};
    const float side = Dir == HUD_INCOMING_FIRE_DIR_RIGHT ? 1.0f : -1.0f;
    const float x = HUDConfig.Float(HUD_CFG_FLT_INFIRE_SIDE_OFFSET) * side +
                    static_cast<float>(ZeroVideo::GetVideo()->_Width) * 0.5f;
    const float y = HUDConfig.Float(HUD_CFG_FLT_INFIRE_YPOS);
    const float backX = x - HUDConfig.Float(HUD_CFG_FLT_INFIRE_WIDTH) * side;
    const float half = HUDConfig.Float(HUD_CFG_FLT_INFIRE_HEIGHT) * 0.5f;
    const ZeroPoint<float> points[3] = {
            ZeroPoint<float>(backX, y - half), ZeroPoint<float>(x, y), ZeroPoint<float>(backX, y + half)};
    GraphicTriVertexColor(pCam, colors, points, -1.0f);
}

CHUDIncomingFireIndMgr &CHUDIncomingFireIndMgr::Get() {
    static local_players::PerPlayer<CHUDIncomingFireIndMgr> singleton;
    return *singleton;
}

void CHUDIncomingFireIndMgr::IncomingFire(MBulletDetected &Msg) {
    if (!Msg._pShooter)
        return;
    const ZeroVideo *pVideo = ZeroVideo::GetVideo();
    const ZeroMatrix &camera = pVideo->_pCamera->_WorldMtx;
    const ZeroVector3 position = camera.posit___, front = camera.front___, right = camera.right___;
    const ZeroVector3 toShooter = Msg._pShooter->GetWorldPos() - position;
    const float depth = front.Dot(toShooter), side = right.Dot(toShooter);
    // someone on the screen needs no arrow
    if (depth < 0.1f || Zero_abs(pVideo->_mProjMatrix.right___.x / depth * side) > 1.0f)
        _Indicator[side > 0.0f ? HUD_INCOMING_FIRE_DIR_RIGHT : HUD_INCOMING_FIRE_DIR_LEFT]._AlphaMultiplier = 1.0f;
}

CHUDIncomingFireIndicator::~CHUDIncomingFireIndicator() {}

bool CHUDIncomingFireIndicator::Setup() {
    _AlphaMultiplier = 0.0f;  // inlined
    return true;
}

void CHUDIncomingFireIndicator::Cleanup() {
    _AlphaMultiplier = 0.0f;  // inlined
}

void CHUDIncomingFireIndicator::SetAlphaMultiplier(float value) {
    _AlphaMultiplier = value;  // inlined
}

CHUDIncomingFireIndMgr::CHUDIncomingFireIndMgr() {}

void CHUDIncomingFireIndMgr::Setup() {
    for (CHUDIncomingFireIndicator &indicator : _Indicator)
        indicator.Setup();  // inlined
}

void CHUDIncomingFireIndMgr::Cleanup() {
    for (CHUDIncomingFireIndicator &indicator : _Indicator)
        indicator.Cleanup();  // inlined
}

void CHUDIncomingFireIndMgr::Update(float dt) {
    for (CHUDIncomingFireIndicator &indicator : _Indicator)
        indicator.Update(dt);  // inlined
}

void CHUDIncomingFireIndMgr::Submit(ZeroCamera *pCam) {
    for (int i = 0; i < HUD_INCOMING_FIRE_DIR_COUNT; i++)
        _Indicator[i].Submit(pCam, static_cast<THUDIncomingFireDir>(i));  // inlined
}

CHUDIncomingFireIndicator::CHUDIncomingFireIndicator() {
    _AlphaMultiplier = 0.0f;
}

CHUDIncomingFireIndMgr::~CHUDIncomingFireIndMgr() {}

}  // namespace fswth
