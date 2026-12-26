#include "fswth/libraries/menu/controls/CUIImage.h"

#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/menu/controls/CUITexture.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroVideo.h"

namespace fswth {

CUIImage::CUIImage()
    : _pTexture(nullptr), _filename("none"), _width(0.0f), _height(0.0f), _u0(0.0f), _v0(0.0f), _u1(1.0f), _v1(1.0f),
      _color(0xffffffffu), _flags(0), _mipIndex(0), _mipmapLODBias(0.0f) {}

CUIImage::~CUIImage() {}

void CUIImage::CopyFrom(const CUIImage &x) {
    _filename = x._filename;
    _width = x._width;
    _height = x._height;
    _color = x._color;
    _flags = x._flags;
    _u0 = x._u0;
    _u1 = x._u1;
    _v0 = x._v0;
    _v1 = x._v1;
    _mipmapLODBias = x._mipmapLODBias;
    _pTexture = x._pTexture;
}

bool CUIImage::Load(CRC filename) {
    _pTexture = nullptr;
    _filename = filename;
    if (filename == CRC("none"))
        return false;
    _pTexture = CUITexture::CreateTexture(filename);
    if (!_pTexture)
        return false;
    _width = static_cast<float>(_pTexture->_width);
    _height = static_cast<float>(_pTexture->_height);
    return true;
}

void CUIImage::SetDimensions(float width, float height) {
    _width = width;
    _height = height;
}

void CUIImage::SetUV(float u0, float v0, float u1, float v1) {
    _u0 = u0;
    _v0 = v0;
    _u1 = u1;
    _v1 = v1;
}

void CUIImage::SetColor(ZeroColor &color) {
    _color = color;
}

void CUIImage::SetMipMapLODBias(float bias) {
    _mipmapLODBias = bias;
}

void CUIImage::SetTileType(TTileType ttype) {
    if (_pTexture)
        _pTexture->SetTileType(ttype);
}

CRC CUIImage::GetFilename() {
    return _filename;
}

float CUIImage::GetWidth() {
    return _width;
}

float CUIImage::GetHeight() {
    return _height;
}

CUITexture *CUIImage::GetTexture() {
    return _pTexture;
}

float CUIImage::GetMipMapLODBias() {
    return _mipmapLODBias;
}

void CUIImage::GetUV(float &u0, float &v0, float &u1, float &v1) {
    u0 = _u0;
    v0 = _v0;
    u1 = _u1;
    v1 = _v1;
}

// The menus' space is as wide as the display, its texts keep their shape in the 4:3 in the middle (CUIFont::Draw). Pictures
// do the same, but for an edge that lies on the display's: a background goes on to there.
void CUIImage::KeepShape(ZeroMatrix &mat, float x0, float x1) {
    const auto *pVideo = static_cast<XBVideo *>(ZeroVideo::GetVideo());
    const float wide = pVideo->GetWide(), end = static_cast<float>(pVideo->GetWidth());
    if (wide <= 1.0f || x0 == x1)
        return;
    const auto place = [&](float x) {
        const float at = x * mat.front___.x + mat.posit___.x;
        return at <= 0.0f || at >= end - 1.0f ? at : (at - end * 0.5f) / wide + end * 0.5f;
    };
    const float left = place(x0), scale = (place(x1) - left) / (x1 - x0);
    mat.front___.x = scale;
    mat.posit___.x = left - x0 * scale;
}

void CUIImage::Submit(ZeroCamera *pCam, ZeroMatrix &parentMatrix) {
    if (!pCam)
        return;
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    ZeroMatrix mat = parentMatrix;
    KeepShape(mat, 0.0f, _width);
    pVideo->SetMatrices(&mat, 1);
    ZeroRenderDescriptor desc;
    desc.primitive = ZERO_PRIMITIVE_TRIANGLEFAN;
    desc.format = 0x1000110;
    desc._Codec = 0x50001;
    desc.vertexCount = 4;
    desc.indexCount = 0;
    ZeroVertexRecord rec;
    desc.Lock(1, rec);
    rec.AddVertexPos(0.0f, 0.0f, 0.0f);
    rec.AddVertexPos(_width, 0.0f, 0.0f);
    rec.AddVertexPos(_width, _height, 0.0f);
    rec.AddVertexPos(0.0f, _height, 0.0f);
    rec.AddVertexUVCompressed(_u0, _v0);
    rec.AddVertexUVCompressed(_u1, _v0);
    rec.AddVertexUVCompressed(_u1, _v1);
    rec.AddVertexUVCompressed(_u0, _v1);
    for (int i = 0; i < 4; i++)
        rec.AddVertexColor(_color);
    desc.Unlock();
    _pTexture->SaveMipMapLODBias();
    _pTexture->SetMipMapLODBias(_mipmapLODBias);
    pVideo->OverrideState(ZERO_RENDERSTATE_ZENABLE, 0);
    pVideo->Render(desc, _pTexture->_pMaterial3D);
    pVideo->ClearOverride(ZERO_RENDERSTATE_ZENABLE);
    _pTexture->RestoreMipMapLODBias();
}

void CUIImage::SetFlags(int value) {
    _flags = value;  // inlined
}

void CUIImage::ClearFlags(int flags) {
    _flags &= ~flags;
}

bool CUIImage::IsSet(CUIImage::TFlags flag) const {
    return (_flags & flag) != 0;
}

ZeroColor CUIImage::GetColor() const {
    return _color;  // inlined
}

}  // namespace fswth
