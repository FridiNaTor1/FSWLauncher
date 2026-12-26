#include "fswth/script/debugmenu/CFrame.h"

#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroVector2.h"
#include "fswth/libraries/zero/ZeroVideo.h"

namespace fswth {

[[maybe_unused]] static const float STANDARD_TV_WIDTH = 640.0f;
[[maybe_unused]] static const float STANDARD_TV_HEIGHT = 480.0f;
[[maybe_unused]] static ZeroRenderState renderStates[7] = {ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_SRCBLEND, 770), ZeroRenderState(ZERO_RENDERSTATE_DESTBLEND, 771),
        ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_LIGHTING, 0),
        ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
[[maybe_unused]] static const float STANDARD_TV_RATIO = 1.3333334f;

CFrame::CFrame()
    : _pMaterial(nullptr), _borderColor(0, 0, 0, 100), _iSelectionIndex(0), _vPosition(0.0f, 0.0f), _vSize(0.0f, 0.0f),
      _bPosAtUpperLeft(false) {}

CFrame::~CFrame() {
    if (_pMaterial)
        _pMaterial->Release();
}

void CFrame::Render(ZeroCamera *pCamera, const ZeroMatrix &mParentMatrix) {
    if (!pCamera)
        return;
    if (!_pMaterial) {
        _pMaterial = ZeroVideo::GetVideo()->CreateCustomMaterial(renderStates, nullptr, nullptr, nullptr, nullptr);
        _pMaterial->AttachShader(0x1f, 0xe);
    }
    const ZeroVector2 vCenter = GetCenter();
    ZeroMatrix mCenter = GetIdentityMatrix();
    mCenter.posit___ = ZeroVector4(vCenter.x, vCenter.y, 0.0f, 1.0f);
    const float fHeight = GetHeight();
    RenderRectangle(pCamera, mCenter * mParentMatrix, GetWidth(), fHeight, _backgroundTopColor,
            _backgroundBottomColor);
}

void CFrame::RenderRectangle(ZeroCamera *pCamera, const ZeroMatrix &mTransform, float fWidth, float fHeight,
        const ZeroColor &upperColor, const ZeroColor &lowerColor) {
    if (!pCamera || !_pMaterial)
        return;
    const float x = fWidth * 0.5f, y = fHeight * 0.5f;
    ZeroRenderDescriptor desc;
    desc.primitive = ZERO_PRIMITIVE_TRIANGLEFAN;
    desc.format = 0x10;
    desc._Codec = 0x50000;
    desc.vertexCount = 4;
    desc.indexCount = 0;
    ZeroVertexRecord rec;
    desc.Lock(1, rec);
    rec.AddVertexPos(mTransform.TransformVector(ZeroVector3(-x, -y, 0.0f)));
    rec.AddVertexPos(mTransform.TransformVector(ZeroVector3(x, -y, 0.0f)));
    rec.AddVertexPos(mTransform.TransformVector(ZeroVector3(x, y, 0.0f)));
    rec.AddVertexPos(mTransform.TransformVector(ZeroVector3(-x, y, 0.0f)));
    rec.AddVertexColor(upperColor);
    rec.AddVertexColor(upperColor);
    rec.AddVertexColor(lowerColor);
    rec.AddVertexColor(lowerColor);
    desc.Unlock();
    ZeroVideo::GetVideo()->Render(desc, _pMaterial);
}

void CFrame::Update(float fElapsedTime) {}

void CFrame::RenderLine(ZeroCamera *pCamera, const ZeroVector3 &vStart, const ZeroVector3 &vEnd,
        const ZeroColor &color) {
    if (!pCamera || !_pMaterial)
        return;
    ZeroRenderDescriptor desc;
    desc.primitive = ZERO_PRIMITIVE_LINELIST;
    desc.format = 0x10;
    desc._Codec = 0x50000;
    desc.vertexCount = 2;
    desc.indexCount = 0;
    ZeroVertexRecord rec;
    desc.Lock(1, rec);
    rec.AddVertexPos(vStart);
    rec.AddVertexPos(vEnd);
    rec.AddVertexColor(color);
    rec.AddVertexColor(color);
    desc.Unlock();
    ZeroVideo::GetVideo()->Render(desc, _pMaterial);
}

void CFrame::HandleKeyEvent(InputKeyEvent &Event) {}

void CFrame::SetPositionAtUpperLeft(bool bPosAtUpperLeft) {
    _bPosAtUpperLeft = bPosAtUpperLeft;
}

void CFrame::SetAbsolutePosition(const ZeroVector2 &vAbsPos) {
    _vPosition = ConvertAbsToScreen(vAbsPos);
}

void CFrame::SetAbsoluteSize(const ZeroVector2 &vAbsSize) {
    _vSize = ConvertAbsToScreen(vAbsSize);
}

void CFrame::SetAbsoluteXPos(float fAbsXPos) {
    _vPosition.x = ConvertAbsXToScreen(fAbsXPos);
}

void CFrame::SetAbsoluteYPos(float fAbsYPos) {
    _vPosition.y = ConvertAbsYToScreen(fAbsYPos);
}

void CFrame::SetAbsoluteXSize(float fAbsXSize) {
    _vSize.x = ConvertAbsXToScreen(fAbsXSize);
}

void CFrame::SetAbsoluteYSize(float fAbsYSize) {
    _vSize.y = ConvertAbsYToScreen(fAbsYSize);
}

void CFrame::SetRelativePosition(const ZeroVector2 &vRelPos) {
    _vPosition = ConvertRelToScreen(vRelPos);
}

void CFrame::SetRelativeSize(const ZeroVector2 &vRelSize) {
    _vSize = ConvertRelToScreen(vRelSize);
}

void CFrame::SetRelativeXPos(float fRelXPos) {
    _vPosition.x = ConvertRelXToScreen(fRelXPos);
}

void CFrame::SetRelativeYPos(float fRelYPos) {
    _vPosition.y = ConvertRelYToScreen(fRelYPos);
}

void CFrame::SetRelativeXSize(float fRelXSize) {
    _vSize.x = ConvertRelXToScreen(fRelXSize);
}

void CFrame::SetRelativeYSize(float fRelYSize) {
    _vSize.y = ConvertRelYToScreen(fRelYSize);
}

ZeroVector2 CFrame::GetCenter() {
    if (!_bPosAtUpperLeft)
        return _vPosition;
    return ZeroVector2(GetWidth() * 0.5f + _vPosition.x, GetHeight() * 0.5f + _vPosition.y);
}

float CFrame::GetWidth() {
    return _vSize.x;
}

float CFrame::GetHeight() {
    return _vSize.y;
}

float CFrame::GetScreenHeight() {
    return static_cast<float>(ZeroVideo::GetVideo()->_Height);
}

float CFrame::GetScreenWidth() {
    return static_cast<float>(ZeroVideo::GetVideo()->_Width);
}

float CFrame::GetScreenAspectRatio() {
    return GetScreenWidth() / GetScreenHeight();
}

float CFrame::ConvertAbsXToScreen(float fXValue) {
    const float fRatio = GetScreenAspectRatio();
    return fRatio > STANDARD_TV_RATIO ? STANDARD_TV_RATIO / fRatio * fXValue : fXValue;
}

float CFrame::ConvertAbsYToScreen(float fYValue) {
    const float fRatio = GetScreenAspectRatio();
    return STANDARD_TV_RATIO > fRatio ? STANDARD_TV_RATIO / fRatio * fYValue : fYValue;
}

ZeroVector2 CFrame::ConvertAbsToScreen(const ZeroVector2 &vAbsPosition) {
    return ZeroVector2(ConvertAbsXToScreen(vAbsPosition.x), ConvertAbsYToScreen(vAbsPosition.y));
}

float CFrame::ConvertRelXToScreen(float fXValue) {
    if (fXValue > 0.0f)
        return fXValue * STANDARD_TV_WIDTH;
    return fXValue < 0.0f ? STANDARD_TV_WIDTH - fXValue * STANDARD_TV_WIDTH : fXValue;
}

float CFrame::ConvertRelYToScreen(float fYValue) {
    if (fYValue > 0.0f)
        return fYValue * STANDARD_TV_HEIGHT;
    return fYValue < 0.0f ? STANDARD_TV_HEIGHT - fYValue * STANDARD_TV_HEIGHT : fYValue;
}

ZeroVector2 CFrame::ConvertRelToScreen(const ZeroVector2 &vRelPosition) {
    return ZeroVector2(ConvertRelXToScreen(vRelPosition.x), ConvertRelYToScreen(vRelPosition.y));
}

void CFrame::SetBorderColor(const ZeroColor &borderColor) {
    _borderColor = borderColor;
}

void CFrame::SetBackgroundTopColor(const ZeroColor &backgroundTopColor) {
    _backgroundTopColor = backgroundTopColor;
}

void CFrame::SetBackgroundBottomColor(const ZeroColor &backgroundBottomColor) {
    _backgroundBottomColor = backgroundBottomColor;
}

}  // namespace fswth
