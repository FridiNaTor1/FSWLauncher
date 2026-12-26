#include "fswth/libraries/menu/controls/CUILineControl.h"

#include "fswth/libraries/menu/controls/CUIImage.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"

namespace fswth {

CUILineControl::CUILineControl() : _vEndPoint(0.0f, 0.0f, 0.0f), _vStartPoint(0.0f, 0.0f, 0.0f), _pMaterial(nullptr) {
    _type = 9;
}

CUILineControl::~CUILineControl() {
    if (_pMaterial)
        _pMaterial->Release();
}

void CUILineControl::Render(ZeroCamera *pCam, ZeroMatrix &parentMatrix) {
    ZeroMatrix matrix = parentMatrix;
    CUIImage::KeepShape(matrix, _vStartPoint.x, _vEndPoint.x);
    ZeroVideo::GetVideo()->SetMatrices(&matrix, 1);
    ZeroVector3 start = _vStartPoint, end = _vEndPoint;
    ZeroColor color = _color;
    if (_bSelected)
        color.a = 0xff;
    DrawMyLine(pCam, color, start, end, _bSelected ? 2 : 1);
}

void CUILineControl::DrawMyLine(ZeroCamera *pCam, ZeroColor color, ZeroVector3 &p0, ZeroVector3 &p1, uint32_t h) {
    if (!_pMaterial) {
        _pMaterial = CUIControl::GetLineZDisableMaterial();
        _pMaterial->AddRef();
    }
    ZeroRenderDescriptor desc;
    desc.primitive = ZERO_PRIMITIVE_LINELIST;
    desc.format = 0x10;
    desc._Codec = 0x50000;
    desc.vertexCount = h * 2;
    desc.indexCount = 0;
    ZeroVertexRecord rec;
    desc.Lock(1, rec);
    rec.AddVertexPos(p0);
    rec.AddVertexPos(p1);
    if (h == 2) {
        rec.AddVertexPos(p0.x, p0.y + 2.0f - 1.0f, p0.z);
        rec.AddVertexPos(p1.x, p1.y + 2.0f - 1.0f, p1.z);
    }
    for (uint32_t i = 0; i < h * 2; i++)
        rec.AddVertexColor(color);
    desc.Unlock();
    ZeroVideo::GetVideo()->Render(desc, _pMaterial);
}

void CUILineControl::Load(ZeroFile *file, CUIControl *pParent) {
    file->Read32(&_vEndPoint, 4, 3);
    file->Read32(&_vStartPoint, 4, 3);
    CUIControl::Load(file, pParent);
}

void CUILineControl::DuplicateMembers(CUIControl *pControl) {
    auto *pLine = static_cast<CUILineControl *>(pControl);
    pLine->_vEndPoint = _vEndPoint;
    pLine->_vStartPoint = _vStartPoint;
    CUIControl::DuplicateMembers(pControl);
}

void CUILineControl::SetEndPoint(ZeroVector3 value) {
    _vEndPoint = value;  // inlined
}

void CUILineControl::SetStartPoint(ZeroVector3 value) {
    _vStartPoint = value;  // inlined
}

ZeroVector3 CUILineControl::GetStartPoint() {
    return _vStartPoint;  // inlined
}

ZeroVector3 CUILineControl::GetEndPoint() {
    return _vEndPoint;  // inlined
}

}  // namespace fswth
