#include "fswth/hud/hud_util/CHUDTextWordWrap.h"

#include <algorithm>

#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/hud/hud_util/HUDConfig.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/zero/ZeroArea.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/runtime/strings.h"

namespace fswth {

void CHUDTextWordWrap::Submit(ZeroColor Color) {
    if (!_pFont)
        return;
    ZeroColor shadow = HUDConfig.Color(HUD_CFG_COLOR_TEXT_SHADOW);
    Color.a = static_cast<unsigned char>(std::clamp(static_cast<float>(Color.a) * _Alpha, 0.0f, 255.0f));
    shadow.a = static_cast<unsigned char>(std::clamp(static_cast<float>(shadow.a) * _Alpha, 0.0f, 255.0f));
    if (Color.a || shadow.a)
        _pFont->DrawEx(_Buffer, static_cast<float>(_Area.p0.x), static_cast<float>(_Area.p0.y), _Area.Width(), _Area.Height(),
                Color, _FontFlags | 0x402, shadow, -1);
}

void CHUDTextWordWrap::SetPos(const ZeroPoint<int> &Pos) {
    _Pos = Pos;
    UpdateArea();
}

void CHUDTextWordWrap::SetText(const wchar *Text) {
    if (!_pFont || !Text)
        return;
    if (!*Text) {
        ClearText();
        return;
    }
    str::Copy(_Buffer, Text, BUFFER_SIZE);
    _Dims.x = _LineLen;
    _pFont->CalcArea(Text, _Dims.x, _Dims.y, _FontFlags | 0x402, -1);
    UpdateArea();
}

void CHUDTextWordWrap::ClearText() {
    _Buffer[0] = 0;
    _Dims = ZeroPoint<int>(0, 0);
    UpdateArea();
}

void CHUDTextWordWrap::UpdateArea() {
    ZeroPoint<int> corner = _Pos;
    if (_FontFlags & 0x40)
        corner.x -= _Dims.x / 2;
    else if (_FontFlags & 0x20)
        corner.x -= _Dims.x;
    if (_FontFlags & 0x100)
        corner.y -= _Dims.y / 2;
    else if (_FontFlags & 0x80)
        corner.y -= _Dims.y;
    _Area = ZeroArea<int>(corner, corner + _Dims);
}

CHUDTextWordWrap::CHUDTextWordWrap() {
    Clear();
}

void CHUDTextWordWrap::Clear() {
    _pFont = nullptr;
    _LineLen = 0;
    _Pos = _Dims = ZeroPoint<int>(0, 0);
    _FontFlags = 0;
    _Area = ZeroArea<int>();
    _Alpha = _AlphaTarget = _AlphaSpeed = 0.0f;
    _Buffer[0] = 0;
}

void CHUDTextWordWrap::SetFont(CUIFont *value) {
    _pFont = value;  // inlined
}

void CHUDTextWordWrap::SetLineLen(int value) {
    _LineLen = value;  // inlined
}

void CHUDTextWordWrap::Update(float dt) {
    HUDLinearUpdate(_Alpha, _AlphaTarget, _AlphaSpeed, dt);
}

void CHUDTextWordWrap::SetFlags(int flags) {
    _FontFlags = flags;
    UpdateArea();
}

void CHUDTextWordWrap::SetAlpha(float alpha, float time) {
    HUDLinearSetup(_Alpha, alpha, _AlphaTarget, _AlphaSpeed, time);
}

const ZeroArea<int> &CHUDTextWordWrap::GetArea() const {
    return _Area;  // inlined
}

}  // namespace fswth
