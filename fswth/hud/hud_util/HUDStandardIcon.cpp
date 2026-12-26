#include "fswth/hud/hud_util/HUDStandardIcon.h"

#include <algorithm>

#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/hud_util/CHUDTexGroups.h"
#include "fswth/hud/designators/CHUDDesignator.h"
#include "fswth/hud/hud_util/HUDIconManager.h"
#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/libraries/zero/ZeroArea.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/strings.h"

namespace fswth {

HUDStandardIcon::HUDStandardIcon() : _ScreenOffset(0.0f, 0.0f), _bClampToScreen(false), _pTextBuffer(nullptr), _textBufferSize(0) {}

HUDStandardIcon::~HUDStandardIcon() {
    Cleanup();
}

bool HUDStandardIcon::Setup(CRC texCRC, bool bManaged) {
    if (!_Icon.Setup(texCRC, false))
        return false;
    SetManagedIcon(bManaged);
    return true;
}

bool HUDStandardIcon::Setup(TIconDisplayType icon, bool bManaged) {
    _Icon.Setup(CHUDTexGroups::Get().GetTexGroup(icon));
    SetManagedIcon(bManaged);
    return true;
}

void HUDStandardIcon::Submit() {
    g_HUDIconManager->Add(&_Icon);
}

void HUDStandardIcon::Cleanup() {
    delete[] _pTextBuffer;
    _pTextBuffer = nullptr;
    _textBufferSize = 0;
    _Icon.Clear();
}

void HUDStandardIcon::SetDisplayType(TIconDisplayType icon) {
    _Icon._pTexGroup = CHUDTexGroups::Get().GetTexGroup(icon);
}

void HUDStandardIcon::SetWorldPos(ZeroVector3 pos) {
    ZeroCamera *pCam = ZeroVideo::GetVideo()->_pCamera;
    ZeroPoint<float> point;
    _Icon._bOffScreen = 0;
    _Icon._Place = pos;
    _Icon._bPlace = true;
    if (_bClampToScreen) {
        _Icon._bPlace = ProjectToScreen(pCam, pos, point) == WITHIN_BOUNDARIES_SE;
    } else if (!::fswth::GetScreenPos(pCam, pos, point)) {
        _Icon._bOffScreen = 1;
        return;
    }
    _Icon._Pos = _ScreenOffset + point;
}

void HUDStandardIcon::MirrorUVsHorizontally() {
    _Icon._UVs[0] = ZeroPoint<float>(1.0f, 0.0f);
    _Icon._UVs[1] = ZeroPoint<float>(0.0f, 1.0f);
}

void HUDStandardIcon::SetTextLabel(const char *pLabel, CRC font) {
    if (!pLabel)
        return;
    wchar buffer[128] = {};
    for (int i = 0; i < 127 && pLabel[i]; i++)
        buffer[i] = static_cast<unsigned char>(pLabel[i]);
    SetTextLabel(buffer, font);
}

void HUDStandardIcon::SetTextLabel(const wchar *pLabel, CRC font) {
    if (!pLabel)
        return;
    const unsigned int length = static_cast<unsigned int>(str::Len(pLabel));
    if (!_pTextBuffer || _textBufferSize < length) {
        delete[] _pTextBuffer;
        _textBufferSize = length;
        _pTextBuffer = new wchar[length + 1];
    }
    std::copy_n(pLabel, length + 1, _pTextBuffer);
    _Icon._pTextLabel = _pTextBuffer;
    _Icon._crcTextFont = font;
}

void HUDStandardIcon::SetManagedIcon(bool bManaged) {
    _Icon._bManaged = bManaged;
    if (bManaged)
        g_HUDIconManager->Add(&_Icon);
    else
        g_HUDIconManager->Remove(&_Icon);
}

void HUDStandardIcon::SetUVs(ZeroPoint<float> *uvs, bool bSquare) {
    _Icon._bSquareUVs = bSquare;
    std::copy_n(uvs, 4, _Icon._UVs);
}

void HUDStandardIcon::SetScreenOffset(ZeroPoint<float> value) {
    _ScreenOffset = value;  // inlined
}

void HUDStandardIcon::SetClampIconToScreen(bool bClamp) {
    _bClampToScreen = bClamp;
}

void HUDStandardIcon::SetScreenPos(ZeroPoint<float> pos) {
    _Icon._Pos = pos;
    _Icon._bPlace = false;
}

void HUDStandardIcon::SetScreenDims(ZeroPoint<float> dims) {
    _Icon._Dims = dims;
}

void HUDStandardIcon::SetOrientation(float orientation) {
    _Icon._Orientation = orientation;
}

void HUDStandardIcon::SetJustifyFlags(int flags) {
    _Icon._HUDJustifyFlags = flags;
}

void HUDStandardIcon::SetVisible(bool bVisible) {
    _Icon._bVisible = bVisible;
}

void HUDStandardIcon::SetOffScreen(bool bOffScreen) {
    _Icon._bOffScreen = bOffScreen;
}

void HUDStandardIcon::SetRenderOrder(unsigned char order) {
    _Icon._RenderOrder = order;
}

void HUDStandardIcon::SetUseTextLabel(bool bUse) {
    _Icon._bUseTextLabel = bUse;
}

void HUDStandardIcon::SetBorder(bool bBorder) {
    _Icon._bBorder = bBorder;
}

void HUDStandardIcon::SetShadow(bool bShadow) {
    _Icon._bShadow = bShadow;
}

void HUDStandardIcon::SetShadowDist(int distance) {
    _Icon._nShadowDist = static_cast<unsigned int>(distance) & 0xf;
}

const ZeroPoint<float> &HUDStandardIcon::GetScreenPos() {
    return _Icon._Pos;
}

const ZeroPoint<float> &HUDStandardIcon::GetScreenDims() {
    return _Icon._Dims;
}

ZeroColor &HUDStandardIcon::GetColor() {
    return _Icon._Color;
}

void HUDStandardIcon::SetColor(ZeroColor color, bool bNoAlpha) {
    const unsigned char alpha = _Icon._Color.a;
    _Icon._Color = color;
    if (bNoAlpha)
        _Icon._Color.a = alpha;
}

void HUDStandardIcon::SetAlpha(float fAlpha) {
    _Icon._Color.a = static_cast<unsigned char>(std::clamp(fAlpha, 0.0f, 1.0f) * 255.0f);
}

int HUDStandardIcon::GetTextWidth() {
    return _Icon.GetTextWidth();
}

}  // namespace fswth
