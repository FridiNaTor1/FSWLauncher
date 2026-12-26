#include "fswth/ui/UIIcon.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/ui/UIIconImage.h"

namespace fswth {

[[maybe_unused]] static const float g_HDTVARRatio = 0.75f;
bool CUIIcon::_bHDTVCorrectAR;

CUIIcon::CUIIcon() : CUIIcon(CRC("none")) {}

CUIIcon::CUIIcon(CRC BitmapFilename)
    : _x(0.0f), _y(0.0f), _Width(0.1f), _Height(0.1f), _Color(0xffffffffu), _Flags(NO_UICFLG), _u0(0.0f), _u1(1.0f),
      _v0(0.0f), _v1(1.0f), _pUIIconImage(nullptr) {
    Load(BitmapFilename);
}

void CUIIcon::Load(CRC BitmapFilename) {
    if (BitmapFilename != CRC("none"))
        _pUIIconImage = CUIIconImage::CreateUIIconImage(BitmapFilename);
}

void CUIIcon::Cleanup() {
    if (_pUIIconImage)
        _pUIIconImage->Release();
    _pUIIconImage = nullptr;
}

CUIIcon::~CUIIcon() {
    Cleanup();
}

void CUIIcon::CopyFrom(const CUIIcon &x) {
    if (x._pUIIconImage)
        x._pUIIconImage->AddRef();
    Cleanup();
    _x = x._x;
    _y = x._y;
    _Width = x._Width;
    _Height = x._Height;
    _Color = x._Color;
    _Flags = x._Flags;
    _u0 = x._u0;
    _u1 = x._u1;
    _v0 = x._v0;
    _v1 = x._v1;
    _pUIIconImage = x._pUIIconImage;
}

// Position and size are parts of the picture.
void CUIIcon::Submit(ZeroCamera *) {
    if (!_pUIIconImage || _Width < 0.0f || _Height < 0.0f || _x > 1.0f || _y > 1.0f || !_pUIIconImage->_pMaterial2D)
        return;
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    const float screenWidth = static_cast<float>(pVideo->_Width);
    const float screenHeight = static_cast<float>(pVideo->_Height);
    float x = std::floor(screenWidth * _x);
    float y = std::floor(screenHeight * _y);
    const bool bActualSize = IsSet(DISPLAY_ACTUAL_SIZE_UICFLG);
    const float width = bActualSize ? static_cast<float>(_pUIIconImage->_Width) : screenWidth * _Width;
    const float height = bActualSize ? static_cast<float>(_pUIIconImage->_Height) : screenHeight * _Height;
    if (IsSet(CENTER_HORIZ_UICFLG))
        x -= width * 0.5f;
    if (IsSet(CENTER_VERT_UICFLG))
        y -= height * 0.5f;
    float right = x + width;
    if (_bHDTVCorrectAR) {
        const float centre = (right + x) * 0.5f;
        x = centre - width * 0.5f * g_HDTVARRatio;
        right = centre + width * 0.5f * g_HDTVARRatio;
    }
    ZeroRenderDescriptor desc;
    desc.primitive = ZERO_PRIMITIVE_TRIANGLEFAN;
    desc.format = 0x1000111;
    desc._Codec = 0x50001;
    desc.vertexCount = 4;
    desc.indexCount = 0;
    ZeroVertexRecord rec;
    desc.Lock(1, rec);
    rec.AddVertexPos(x, y, 0.0f, 1.0f);
    rec.AddVertexPos(right, y, 0.0f, 1.0f);
    rec.AddVertexPos(right, y + height, 0.0f, 1.0f);
    rec.AddVertexPos(x, y + height, 0.0f, 1.0f);
    for (int i = 0; i < 4; i++)
        rec.AddVertexColor(_Color);
    const bool bSwap = IsSet(CORNER_SWAP);
    rec.AddVertexUVCompressed(0, _u0, _v0);
    rec.AddVertexUVCompressed(0, bSwap ? _u0 : _u1, bSwap ? _v1 : _v0);
    rec.AddVertexUVCompressed(0, _u1, _v1);
    rec.AddVertexUVCompressed(0, bSwap ? _u1 : _u0, bSwap ? _v0 : _v1);
    desc.Unlock();
    pVideo->Render(desc, _pUIIconImage->_pMaterial2D);
}

void CUIIcon::Submit(ZeroCamera *pCam, float u0, float u1, float v0, float v1, bool cornerSwap) {
    _u0 = u0;
    _u1 = u1;
    _v0 = v0;
    _v1 = v1;
    if (cornerSwap)
        SetFlags(CORNER_SWAP);
    else
        ClearFlags(CORNER_SWAP);
    Submit(pCam);
}

float CUIIcon::GetImagePixWidth() {
    return _pUIIconImage ? static_cast<float>(_pUIIconImage->_Width) : 0.0f;
}

float CUIIcon::GetImagePixHeight() {
    return _pUIIconImage ? static_cast<float>(_pUIIconImage->_Height) : 0.0f;
}

bool CUIIcon::IsValid() const {
    return _pUIIconImage != nullptr;  // inlined
}

void CUIIcon::SetPos(float x, float y) {
    _x = x;  // inlined
    _y = y;
}

void CUIIcon::SetDimensions(float width, float height) {
    _Width = width;  // inlined
    _Height = height;
}

void CUIIcon::SetColor(ZeroColor value) {
    _Color = value;  // inlined
}

void CUIIcon::SetFlags(int value) {
    _Flags |= value;  // inlined
}

void CUIIcon::ClearFlags(int value) {
    _Flags &= ~value;  // inlined
}

bool CUIIcon::IsSet(CUIIcon::TFlags flag) const {
    return (_Flags & flag) != 0;  // inlined
}

void CUIIcon::SetAlpha(unsigned char value) {
    _Color.a = value;  // inlined
}

float CUIIcon::GetXPos() {
    return _x;  // inlined
}

float CUIIcon::GetYPos() {
    return _y;  // inlined
}

float CUIIcon::GetWidth() {
    return _Width;  // inlined
}

float CUIIcon::GetHeight() {
    return _Height;  // inlined
}

void CUIIcon::SetHDTVCorrectAR(bool value) {
    _bHDTVCorrectAR = value;  // inlined
}

bool CUIIcon::IsHDTVCorrectAR() {
    return _bHDTVCorrectAR;  // inlined
}

}  // namespace fswth
