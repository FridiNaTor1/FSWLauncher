#include "fswth/effects/xbeffects/HeatEffect.h"

#include <algorithm>
#include <cmath>

#include "fswth/camera/Camera.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBShaderFactory.h"
#include "fswth/libraries/graphic/graphicxb/XBSurface.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/runtime/unported.h"
#include "fswth/sky/SkyInfo.h"

namespace fswth {

#include "fswth/libraries/graphic/graphicxb/shaders/zero_modes.h"

static ZeroRenderState g_RenderStates1[1] = {ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroRenderState g_RenderStates2[1] = {ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static float g_nTexTiles = 14.137167f;

static const VertexProgram VSH_Heat = {GPU_SHADER_ZERO, POSITION_SCREEN, {COLOUR_NONE, COLOUR_NONE},
        {SLOT_UV + 0, SLOT_UV + 1, SLOT_NONE, SLOT_NONE}, 0};
static const VertexProgram VSH_Heat2 = {GPU_SHADER_ZERO, POSITION_SCREEN, {COLOUR_DIFFUSE, COLOUR_NONE},
        {SLOT_UV + 0, SLOT_UV + 1, SLOT_UV + 2, SLOT_NONE}, 0};
static const PixelProgram PSH_Heat = {GPU_SHADER_ZERO, PIXEL_HEAT_MAP, 0, {0, 0x008080ff, 0, 0}};
static const PixelProgram PSH_Heat2 = {GPU_SHADER_ZERO, PIXEL_HEAT, 0, {0, 0x00ffff00, 0, 0}};

XBHeatEffect &XBHeatEffect::Get() {
    static XBHeatEffect me;
    return me;
}

XBHeatEffect::XBHeatEffect()
    : _pMtl1(nullptr), _pMtl2(nullptr), _pHeat(nullptr), _Top(0.0f), _Bottom(0.0f), _TopMargin(0.0f),
      _BottomMargin(0.0f), _Scale(0.0f), _Offset(0.0f), _Time(0.0f), _StartTime(0.0f), _Duration(0.0f),
      _SrcAlpha(0.0f), _DstAlpha(skyInfo.heatDistort), _bFirstTime(true), _bSetup(false) {
    XBShaderFactory &factory = XBShaderFactory::Get();
    _pShader1 = factory.CreateShader(VSH_CUSTOM, PSH_CUSTOM, new XBVertexShader(&VSH_Heat, 0x201), &PSH_Heat,
            0x60000000);
    _pShader2 = factory.CreateShader(VSH_CUSTOM, PSH_CUSTOM, new XBVertexShader(&VSH_Heat2, 0x311), &PSH_Heat2,
            0x60000000);
}

void XBHeatEffect::Setup() {
    XBVideo *video = XBVideo::GetVideo();
    const auto create = [video](const char *name, XBShader *shader) {
        auto *material = static_cast<XBCustomMaterial *>(
                video->CreateMaterial(ZeroMaterialDesc(CalcLowerCRC(name), AttribData(0x12d0), 0, nullptr, 0)));
        material->SetShader(shader, GFXMODE_NORMAL, 0);
        return material;
    };
    _pMtl1 = create("HeatMtl1", _pShader1);
    _pHeat = XBSurface::CreateTarget(CalcLowerCRC("XBHeatEffect"), 256, 64, D3DFMT_LIN_A8R8G8B8, 256, 64);
    _pMtl1->SetStateGroup(ZeroStateGroup::Create(0xd0, g_RenderStates1, g_TexStatesWrap, g_TexStatesClamp, nullptr,
            nullptr));
    ZeroSurface *pattern[2] = {video->UseSurface(CalcLowerCRC("heatpattern2")), video->GetDepthBuffer()};
    _pMtl1->SetTexGroup(ZeroTexGroup::Create(pattern, 2));
    if (pattern[0])
        pattern[0]->Release();
    _pMtl2 = create("HeatMtl2", _pShader2);
    _pMtl2->SetStateGroup(ZeroStateGroup::Create(0xd0, g_RenderStates2, g_TexStatesClamp, nullptr, g_TexStatesClamp,
            nullptr));
    ZeroSurface *screen[3] = {_pHeat, nullptr, video->GetBlurTexture()};
    _pMtl2->SetTexGroup(ZeroTexGroup::Create(screen, 3));
    _bSetup = true;
}

void XBHeatEffect::Cleanup() {
    for (XBCustomMaterial **material : {&_pMtl1, &_pMtl2}) {
        if (*material)
            (*material)->Release();
        *material = nullptr;
    }
    if (_pHeat)
        _pHeat->Release();
    _pHeat = nullptr;
    _bSetup = false;
}

void XBHeatEffect::Start(float FadeDuration) {
    UNPORTED("XBHeatEffect::Start");  // no caller in the original
}

void XBHeatEffect::Stop(float FadeDuration) {
    UNPORTED("XBHeatEffect::Stop");  // nothing starts or stops the shimmer; the sky file does (Prepare)
}

void XBHeatEffect::Setup(float DstAlpha, float FadeDuration) {
    UNPORTED("XBHeatEffect::Setup");  // nothing starts or stops the shimmer; the sky file does (Prepare)
}

// The heights of the band over the ground at the distance of the shimmer, on the screen from 0 to 1
void XBHeatEffect::Calc(float) {
    ZeroVideo *video = ZeroVideo::GetVideo();
    const ZeroMatrix &eye = video->GetCamera()->_WorldMtx;
    const ZeroVector3 front = ZeroVector3(eye.front___.x, 0.0f, eye.front___.z).GetNormalize() * skyInfo.heatDist;
    const auto place = [&](float height) {
        const ZeroVector3 point(eye.posit___.x + front.x, height, eye.posit___.z + front.z);
        return video->CalcWorldToScreen(point).y / static_cast<float>(video->GetHeight());
    };
    _BottomMargin = place(skyInfo.heatHeights[0]);
    _Bottom = place(skyInfo.heatHeights[1]);
    _Top = place(skyInfo.heatHeights[2]);
    _TopMargin = place(skyInfo.heatHeights[3]);
}

// The pattern moves up with the time and turns with the camera
void XBHeatEffect::Prepare(float dt) {
    Calc(dt);
    _Offset += skyInfo.heatSpeed * dt;
    _Scale = skyInfo.heatDistort;
    ZeroVideo *video = ZeroVideo::GetVideo();
    const ZeroSurface *pattern = _pMtl1->GetTexGroup()->_pTextures[0], *depth = _pMtl1->GetTexGroup()->_pTextures[1];
    const auto width = static_cast<float>(_pHeat->GetWidth()), height = static_cast<float>(_pHeat->GetHeight());
    // The original's screen is 480 lines high
    const float screen = 480.0f * static_cast<float>(video->GetWidth()) / static_cast<float>(video->GetHeight());
    const float us = screen * skyInfo.heatUScale / static_cast<float>(pattern->GetWidth());
    const float vs = 480.0f * skyInfo.heatVScale / static_cast<float>(pattern->GetHeight());
    const ZeroVector4 &front = video->GetCamera()->_WorldMtx.front___;
    const float turn = -std::atan2(front.x, front.z) * 0.15915494f * g_nTexTiles * us;
    ZeroRenderDescriptor desc;
    desc.format = 0x201;
    desc.primitive = ZERO_PRIMITIVE_TRIANGLEFAN;
    desc.vertexCount = 4;
    desc.indexCount = 0;
    ZeroVertexRecord rec;
    desc.Lock(9, rec);
    for (int i = 0; i < 4; i++) {
        const float x = i & 2 ? 1.0f : 0.0f;
        const bool bottom = i == 1 || i == 2;
        const float y = bottom ? _BottomMargin : _TopMargin;
        rec.AddVertexPos(x * width, bottom ? height : 0.0f, 0.0f, 1.0f);
        rec.AddVertexUV(0, turn + x * us, y * vs + _Offset);
        rec.AddVertexUV(1, x * static_cast<float>(depth->GetWidth()), y * static_cast<float>(depth->GetHeight()));
    }
    desc.Unlock();
    video->SaveRenderTarget();
    video->SetRenderTarget(_pHeat, nullptr);
    video->Render(desc, _pMtl1);
    video->RestoreRenderTarget();
}

// Of the port: the band lies beside the picture when the camera looks down at something near, or under the borders of a film scene
bool XBHeatEffect::IsSeen() {
    if (!skyInfo.heatShimmer)
        return false;
    Calc(0.0f);
    const float border = CCinematicManager::Get().GetBorderShare();
    const auto [top, bottom] = std::minmax({_TopMargin, _Top, _Bottom, _BottomMargin});
    return !(bottom <= border || top >= 1.0f - border);
}

void XBHeatEffect::Render(float dt) {
    if (!skyInfo.heatShimmer)
        return;
    if (!_bSetup)
        Setup();
    if (!IsSeen()) {
        _Offset += skyInfo.heatSpeed * dt;  // it goes on
        return;
    }
    Prepare(dt);
    ZeroVideo *video = ZeroVideo::GetVideo();
    const Camera *camera = g_CameraManager->_pCamera[g_CameraManager->_CameraStack[g_CameraManager->_StackIndex]];
    const float zoom = camera ? camera->_Zoom : 1.0f;
    const auto width = static_cast<float>(video->GetWidth()), height = static_cast<float>(video->GetHeight());
    const auto mapWidth = static_cast<float>(_pHeat->GetWidth()), mapHeight = static_cast<float>(_pHeat->GetHeight());
    const ZeroSurface *picture = XBVideo::GetVideo()->GetBlurTexture();
    const auto u = static_cast<float>(picture->GetWidth()), v = static_cast<float>(picture->GetHeight());
    ZeroRenderDescriptor desc;
    desc.format = 0x311;
    desc.primitive = ZERO_PRIMITIVE_TRIANGLESTRIP;
    desc.vertexCount = 8;
    desc.indexCount = 0;
    ZeroVertexRecord rec;
    desc.Lock(9, rec);
    const float rows[4] = {_TopMargin, _Top, _Bottom, _BottomMargin};
    for (int i = 0; i < 8; i++) {
        const float x = i & 1 ? 0.0f : 1.0f, y = rows[i >> 1];
        const float strength = i >= 2 && i < 6 ? _Scale * zoom : 0.0f;  // none at the band's edges
        rec.AddVertexPos(x * width, y * height, 16711680.0f, 1.0f);  // behind all that is nearer than 25.6 m
        rec.AddVertexColor(ZeroColor::WHITE);
        rec.AddVertexUV(0, x * mapWidth, (y - _TopMargin) / (_BottomMargin - _TopMargin) * mapHeight);
        rec.AddVertexUV(1, strength, strength);
        rec.AddVertexUV(2, x * u, y * v);
    }
    desc.Unlock();
    video->Render(desc, _pMtl2);
}

XBSurface *XBHeatEffect::CreateDisplacementMap(XBSurface *pHeightmap) {
    UNPORTED_RETURN("XBHeatEffect::CreateDisplacementMap", XBSurface *);  // no caller in the original
}

XBHeatEffect::~XBHeatEffect() = default;

}  // namespace fswth
