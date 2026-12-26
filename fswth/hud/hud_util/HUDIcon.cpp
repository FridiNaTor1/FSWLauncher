#include "fswth/hud/hud_util/HUDIcon.h"

#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

bool HUDIcon::Setup(CRC TextureCRC, bool bCleanUp) {
    if (_pTexGroup && bCleanUp)
        Clear();
    ZeroTexGroup *pTexGroup = HUDUtil::CreateTexGroup(TextureCRC);
    if (!pTexGroup)
        return false;
    _pTexGroup = pTexGroup;
    return true;
}

bool HUDIcon::Setup(ZeroTexGroup *pTexGroup) {
    if (_pTexGroup)
        Clear();
    _pTexGroup = pTexGroup;
    return true;
}

void HUDIcon::Cleanup() {
    Clear();
}

void HUDIcon::Clear() {
    _ListNode.Unlink();
    _ListNode.SetObject(this);
    _Pos = ZeroPoint<float>(0.0f, 0.0f);
    _Dims = ZeroPoint<float>(32.0f, 32.0f);
    _UVs[0] = _UVs[2] = ZeroPoint<float>(0.0f, 0.0f);
    _UVs[1] = _UVs[3] = ZeroPoint<float>(1.0f, 1.0f);
    _Orientation = 0.0f;
    _HUDJustifyFlags = 0x22;
    _Color = ZeroColor(0xff, 0xff, 0xff, 0xff);
    _bSquareUVs = 1;
    _bVisible = 1;
    _bOffScreen = 0;
    _bUseTextLabel = 0;
    _bManaged = 1;
    _bBorder = 0;
    _bShadow = 0;
    _nShadowDist = 2;
    _RenderOrder = 0;
    _pTextLabel = nullptr;
    _crcTextFont = CRC();
    _pTexGroup = nullptr;
    _bPlace = false;
}

int HUDIcon::GetTextWidth() {
    CUIFont *pFont = CUIFont::GetFont(_crcTextFont);
    return pFont && _pTextLabel ? pFont->GetWidth(_pTextLabel, true, -1) : 0;
}

bool HUDIcon::IsValid() const {
    return _pTexGroup != nullptr;
}

bool HUDIcon::IsVisible() {
    return _bVisible != 0;  // inlined
}

void HUDIcon::SetTexGroup(ZeroTexGroup *value) {
    _pTexGroup = value;  // inlined
}

ZeroTexGroup *HUDIcon::GetTexGroup() const {
    return _pTexGroup;  // inlined
}

HUDIcon::HUDIcon() {
    _bUnused = 0;
    Clear();
}

HUDIcon::~HUDIcon() {
    Clear();
}

}  // namespace fswth
