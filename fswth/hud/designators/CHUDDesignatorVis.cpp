#include "fswth/hud/designators/CHUDDesignatorVis.h"

#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/hud/hud_util/HUDIconManager.h"
#include "fswth/hud/hud_util/HUDStandardIcon.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/zero/ZeroLine.h"
#include "fswth/ui/UIConfig.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

// By direction: how many heights of the arrow, gaps and halves of its own size the text or icon stands off the point
struct Offset {
    int arrowX, gapX, halfX, arrowY, gapY, halfY;
};
static const Offset iconOffsets[HUD_DESIGNATOR_COUNT] = {
    {0, 0, 0, 1, 1, 0}, {-1, -1, 0, 0, 0, 0}, {0, 0, 0, -1, -1, 0}, {1, 1, 0, 0, 0, 0}};
static const Offset textOffsets[HUD_DESIGNATOR_COUNT] = {
    {0, 0, -1, 1, 1, 0}, {-1, -1, -2, 0, 0, -1}, {0, 0, -1, -1, -1, -2}, {1, 1, 0, 0, 0, -1}};

static ZeroPoint<int> Stand(const ZeroPoint<int> &pos, const Offset &offset, int arrow, int width, int height) {
    return ZeroPoint<int>(offset.halfX * width / 2 + offset.gapX * s_RISeparation + offset.arrowX * arrow + pos.x,
            offset.halfY * height / 2 + offset.gapY * s_RISeparation + offset.arrowY * arrow + pos.y);
}

CHUDDesignatorVis::CHUDDesignatorVis()
    : _DesignatorIcon(nullptr), _ScreenPos(0, 0), _TextColor(0xff, 0xff, 0xff, 0xff), _bUseFlashColor(false),
      _bUseIcon(false), _Direction(HUD_DESIGNATOR_DOWN) {}

void CHUDDesignatorVis::SetDirection(THUDDesignatorDirection value) {
    _Direction = value;  // inlined
}

THUDDesignatorDirection CHUDDesignatorVis::GetDirection() {
    return _Direction;  // inlined
}

void CHUDDesignatorVis::SetTextKey(CRC value) {
    _TextKey = value;  // inlined
}

void CHUDDesignatorVis::Submit(ZeroCamera *pCam) {
    const HUDUtil::PlaceMark mark(_bPlace ? &_Place : nullptr);
    SubmitArrow(pCam);
    SubmitText(pCam);
    if (_bUseIcon)
        SubmitIcon(pCam);
}

void CHUDDesignatorVis::SubmitArrow(ZeroCamera *pCam) {
    if ((_TextKey == CRC() && !_bUseIcon) || _TextColor.a == 0)
        return;
    static const ZeroPoint<float> fronts[HUD_DESIGNATOR_COUNT] = {
        ZeroPoint<float>(0.0f, -1.0f), ZeroPoint<float>(1.0f, 0.0f), ZeroPoint<float>(0.0f, 1.0f),
        ZeroPoint<float>(-1.0f, 0.0f)};
    const ZeroPoint<float> &front = fronts[_Direction];
    const float height = static_cast<float>(s_RITriHeight), half = static_cast<float>(s_RITriHalfWidth);
    const ZeroPoint<float> tip(static_cast<float>(_ScreenPos.x), static_cast<float>(_ScreenPos.y));
    const ZeroPoint<float> back(tip.x - height * front.x, tip.y - height * front.y);
    const ZeroPoint<float> a(back.x - front.y * half, back.y + front.x * half);
    const ZeroPoint<float> b(back.x + front.y * half, back.y - front.x * half);
    const ZeroPoint<float> shadow(2.0f, 2.0f);
    GraphicTriangleFilled(pCam, ZeroColor(0x00, 0x00, 0x00, _ArrowColor.a), tip + shadow, a + shadow, b + shadow, -1.0f);
    GraphicTriangleFilled(pCam, _ArrowColor, tip, a, b, -1.0f);
}

void CHUDDesignatorVis::SubmitText(ZeroCamera *pCam) {
    if (_TextKey == CRC() || _TextColor.a == 0)
        return;
    CUIFont *pFont = CUIFont::GetFont(CRC("CONSOLE"));
    const wchar *text = pFont ? LocationGetString(_TextKey) : nullptr;
    if (!text || !*text)
        return;
    const ZeroPoint<int> pos = Stand(_ScreenPos, textOffsets[_Direction], s_RITriHeight,
            pFont->GetWidth(text, true, -1), pFont->GetHeight(true));
    ZeroColor color = _bUseFlashColor ? _FlashColor : _TextColor;
    color.a = _TextColor.a;
    pFont->Draw(text, static_cast<float>(pos.x), static_cast<float>(pos.y), color, CUIFont::FONT_SHADOW,
            ZeroColor(0x00, 0x00, 0x00, _TextColor.a), -1);
}

void CHUDDesignatorVis::SubmitIcon(ZeroCamera *pCam) {
    if (!_DesignatorIcon)
        return;
    const int size = s_RITriHeight * 2;
    const ZeroPoint<int> pos = Stand(_ScreenPos, iconOffsets[_Direction], size, size, size);
    HUDIcon &icon = _DesignatorIcon->_Icon;
    icon._bVisible = 1;
    icon._HUDJustifyFlags = 0x22;
    icon._Dims = ZeroPoint<float>(static_cast<float>(size), static_cast<float>(size));
    icon._Pos = ZeroPoint<float>(static_cast<float>(pos.x), static_cast<float>(pos.y));
    icon._Place = _Place;
    icon._bPlace = _bPlace;
    icon._bShadow = 1;
    _DesignatorIcon->SetManagedIcon(false);
    icon._Color = _ArrowColor;
    _DesignatorIcon->Submit();
}

}  // namespace fswth
