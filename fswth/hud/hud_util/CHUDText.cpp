#include "fswth/hud/hud_util/CHUDText.h"

#include <algorithm>

#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/hud/hud_util/HUDConfig.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/zero/ZeroArea.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/runtime/strings.h"

namespace fswth {

void CHUDText::Submit(ZeroCamera *pCam, CUIFont *pFont, ZeroColor Color) {
    if (!pFont)
        return;
    ZeroColor shadow = HUDConfig.Color(HUD_CFG_COLOR_TEXT_SHADOW);
    Color.a = static_cast<unsigned char>(std::clamp(static_cast<float>(Color.a) * _Alpha, 0.0f, 255.0f));
    shadow.a = static_cast<unsigned char>(std::clamp(static_cast<float>(shadow.a) * _Alpha, 0.0f, 255.0f));
    if ((Color.a || shadow.a) && _Text[0])
        pFont->Draw(_Text, static_cast<float>(_Pos.x), static_cast<float>(_Pos.y), Color, 2, shadow, -1);
}

CHUDText::CHUDText() {
    Clear();
}

void CHUDText::Clear() {
    _Pos = ZeroPoint<int>(0, 0);
    _Alpha = _AlphaTarget = _AlphaSpeed = 0.0f;
    _Text[0] = 0;
}

void CHUDText::Update(float dt) {
    HUDLinearUpdate(_Alpha, _AlphaTarget, _AlphaSpeed, dt);
}

void CHUDText::SetPos(ZeroPoint<int> value) {
    _Pos = value;  // inlined
}

void CHUDText::SetAlpha(float value) {
    _Alpha = value;  // inlined
}

void CHUDText::SetAlpha(float alpha, float time) {
    HUDLinearSetup(_Alpha, alpha, _AlphaTarget, _AlphaSpeed, time);
}

float CHUDText::GetAlpha() {
    return _Alpha;  // inlined
}

void CHUDText::SetText(const wchar *text) {
    str::Copy(_Text, text, MAX_TEXT_LEN + 1);
}

const wchar *CHUDText::GetText() {
    return _Text;
}

}  // namespace fswth
