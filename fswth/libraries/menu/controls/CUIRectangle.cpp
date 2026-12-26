#include "fswth/libraries/menu/controls/CUIRectangle.h"

#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"

namespace fswth {

[[maybe_unused]] static ZeroRenderState renderStates[7] = {ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_SRCBLEND, 770), ZeroRenderState(ZERO_RENDERSTATE_DESTBLEND, 771),
        ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_LIGHTING, 0),
        ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};

CUIRectangle::CUIRectangle() : _vBottomRight(0.0f, 0.0f, 0.0f) {
    _type = 10;
    _pMaterial = ZeroVideo::GetVideo()->CreateCustomMaterial(renderStates, nullptr, nullptr, nullptr, nullptr);
    _pMaterial->AttachShader(6, 0xe);
}

CUIRectangle::~CUIRectangle() {}

void CUIRectangle::Render(ZeroCamera *pCam, ZeroMatrix &parentMatrix) {
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    const float width = _vBottomRight.x * 0.5f;
    const float height = _vBottomRight.y * 0.5f;
    const float screenWidth = static_cast<float>(pVideo->GetBackbuffer()->widthInPixels);
    const float screenHeight = static_cast<float>(pVideo->GetBackbuffer()->heightInPixels);
    ZeroMatrix centre = GetIdentityMatrix();
    centre.posit___ = ZeroVector4(width, height, 0.0f, 1.0f);
    const ZeroMatrix matrix = centre * parentMatrix;
    ZeroVector3 corners[4] = {ZeroVector3(-width, -height, 0.0f), ZeroVector3(width, -height, 0.0f),
            ZeroVector3(width, height, 0.0f), ZeroVector3(-width, height, 0.0f)};
    // From the screen into the view of the menus' camera, a bit in front of its near plane.
    for (ZeroVector3 &corner : corners) {
        const ZeroVector3 p = matrix.TransformVector(corner);
        corner = ZeroVector3(p.z * (1.0f / screenHeight), (0.0f - (p.y * (1.0f / screenHeight) - 0.5f)) * 2.0f,
                (1.0f / screenWidth * p.x - 0.5f) * (1.0f / screenHeight * screenWidth) * 2.0f);
    }
    ZeroMatrix view = GetIdentityMatrix();
    view.posit___.x = 1.58f;
    pVideo->SetMatrices(&view, 1);
    ZeroRenderDescriptor desc;
    desc.format = 0x10;
    desc._Codec = 0x50000;
    desc.primitive = ZERO_PRIMITIVE_TRIANGLEFAN;
    desc.vertexCount = 4;
    desc.indexCount = 0;
    ZeroVertexRecord rec;
    desc.Lock(1, rec);
    for (const ZeroVector3 &corner : corners)
        rec.AddVertexPos(corner);
    for (int i = 0; i < 4; i++)
        rec.AddVertexColor(_color);
    desc.Unlock();
    pVideo->Render(desc, _pMaterial);
}

void CUIRectangle::Load(ZeroFile *file, CUIControl *pParent) {
    file->Read32(&_vBottomRight, 4, 3);
    CUIControl::Load(file, pParent);
}

void CUIRectangle::DuplicateMembers(CUIControl *pControl) {
    static_cast<CUIRectangle *>(pControl)->_vBottomRight = _vBottomRight;
    CUIControl::DuplicateMembers(pControl);
}

void CUIRectangle::SetBottomRight(ZeroVector3 vBottomRight) {
    _vBottomRight = vBottomRight;
    _width = vBottomRight.x;
    _height = vBottomRight.y;
}

ZeroVector3 CUIRectangle::GetBottomRight() {
    return _vBottomRight;  // inlined
}

}  // namespace fswth
