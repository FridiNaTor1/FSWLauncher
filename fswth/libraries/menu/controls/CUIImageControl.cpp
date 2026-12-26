#include "fswth/libraries/menu/controls/CUIImageControl.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/libraries/zero/ZeroVideo.h"

namespace fswth {

CUIImageControl::CUIImageControl()
    : _bValidImage(false), _filename("none"), _bFullScreen(false), _bUseDimensions(false), _nNumHorizontal(1),
      _nNumVertical(1), _tileType(eNoTile) {
    _type = 2;
}

CUIImageControl::~CUIImageControl() {}

void CUIImageControl::SetTexture(CRC filename) {
    _bValidImage = _image.Load(filename);
    _filename = filename;
    if (!_bUseDimensions) {
        SetWidth(_image._width);
        SetHeight(_image._height);
    }
}

void CUIImageControl::SetTileType(TTileType ttype) {
    _tileType = ttype;
    if (_bValidImage)
        _image.SetTileType(ttype);
}

void CUIImageControl::SetFullScreen(bool flag) {
    _bFullScreen = flag;
}

void CUIImageControl::SetUseDimensions(bool flag) {
    _bUseDimensions = flag;
}

void CUIImageControl::SetColor(ZeroColor &color) {
    _color = color;
    _image._color = color;
}

void CUIImageControl::SetAlpha(unsigned char alpha) {
    _color.a = alpha;
    _image._color = _color;
}

void CUIImageControl::SetUV(float u0, float v0, float u1, float v1) {
    _image._u0 = u0;
    _image._v0 = v0;
    _image._u1 = u1;
    _image._v1 = v1;
}

void CUIImageControl::GetUV(float &u0, float &v0, float &u1, float &v1) {
    u0 = _image._u0;
    v0 = _image._v0;
    u1 = _image._u1;
    v1 = _image._v1;
}

void CUIImageControl::Render(ZeroCamera *pCam, ZeroMatrix &parentMatrix) {
    if (!pCam || !_bValidImage)
        return;
    ZeroMatrix matrix = parentMatrix;
    if (_bFullScreen) {
        const float x = static_cast<float>(ZeroVideo::GetVideo()->GetWidth()) / _image._width;
        const float y = static_cast<float>(ZeroVideo::GetVideo()->GetHeight()) / _image._height;
        matrix.front___.x *= x;
        matrix.front___.y *= x;
        matrix.front___.z *= x;
        matrix.up___.x *= y;
        matrix.up___.y *= y;
        matrix.up___.z *= y;
    }
    if (_bUseDimensions) {
        _image._width = _width;
        _image._height = _height;
    }
    _image._color = _color;
    _image.Submit(pCam, matrix);
}

void CUIImageControl::Load(ZeroFile *file, CUIControl *pParent) {
    _filename = ReadUIName(file);
    file->Read8(&_bFullScreen, 1, 1);
    file->Read8(&_bUseDimensions, 1, 1);
    file->Read32(&_tileType, 4, 1);
    CUIControl::Load(file, pParent);
    SetTexture(_filename);
    SetTileType(_tileType);
    ZeroColor color = _color;
    SetColor(color);
}

void CUIImageControl::DuplicateMembers(CUIControl *pControl) {
    CUIControl::DuplicateMembers(pControl);
    auto *pImage = static_cast<CUIImageControl *>(pControl);
    pImage->_bValidImage = _bValidImage;
    pImage->_filename = _filename;
    pImage->_bFullScreen = _bFullScreen;
    pImage->_bUseDimensions = _bUseDimensions;
    pImage->SetTexture(_filename);
    pImage->SetTileType(_tileType);
    ZeroColor color = _color;
    pImage->SetColor(color);
}

void CUIImageControl::SetNumHorizontal(int value) {
    _nNumHorizontal = value;  // inlined
}

void CUIImageControl::SetNumVertical(int value) {
    _nNumVertical = value;  // inlined
}

CRC CUIImageControl::GetTextureCRC() {
    return _filename;
}

int CUIImageControl::GetNumHorizontal() {
    return _nNumHorizontal;  // inlined
}

int CUIImageControl::GetNumVertical() {
    return _nNumVertical;  // inlined
}

bool CUIImageControl::GetUseDimensions() {
    return _bUseDimensions;  // inlined
}

bool CUIImageControl::GetFullScreen() {
    return _bFullScreen;  // inlined
}

CUIImage &CUIImageControl::GetImage() {
    return _image;  // inlined
}

}  // namespace fswth
