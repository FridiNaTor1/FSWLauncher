#include "fswth/effects/xbeffects/MovieEffect.h"

#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBShaderFactory.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroVideo.h"

namespace fswth {

#include "fswth/libraries/graphic/graphicxb/shaders/zero_modes.h"

ZeroColor XBMovieEffect::s_DefaultColor = ZeroColor(0xffb49650);
static ZeroRenderState g_RenderStates[2] = {ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_END, 0)};

static const VertexProgram VSH_MovieEffect = {GPU_SHADER_ZERO, POSITION_SCREEN, {COLOUR_DIFFUSE, COLOUR_NONE},
        {SLOT_UV + 0, SLOT_NONE, SLOT_NONE, SLOT_NONE}, 0};
static const PixelProgram PSH_MovieEffect = {GPU_SHADER_ZERO, PIXEL_SEPIA, 0, {0xff73e526, 0, 0, 0}};

XBMovieEffect::XBMovieEffect()
    : _pMaterial(nullptr), _Time(0.0f), _StartTime(0.0f), _Duration(1.0f), _SrcAlpha(0.0f), _DstAlpha(255.0f),
      _IsEnabled(false), _Color(s_DefaultColor.r, s_DefaultColor.g, s_DefaultColor.b, 0) {
    _pShader = XBShaderFactory::Get().CreateShader(VSH_CUSTOM, PSH_CUSTOM, new XBVertexShader(&VSH_MovieEffect, 0x111),
            &PSH_MovieEffect, 0x60000000);
}

void XBMovieEffect::Setup() {
    XBVideo *video = XBVideo::GetVideo();
    _pMaterial = static_cast<XBCustomMaterial *>(
            video->CreateMaterial(ZeroMaterialDesc(CalcLowerCRC("MovieMtl"), AttribData(0x12f0), 0, nullptr, 0)));
    _pMaterial->SetShader(_pShader, GFXMODE_NORMAL, 0);
    _pMaterial->SetStateGroup(
            ZeroStateGroup::Create(0xf0, g_RenderStates, g_TexStatesClamp, g_TexStatesClamp, nullptr, nullptr));
    _pMaterial->SetTexGroup(video->GetTexGroup(XBVIDEO_TEX_BLURTEX));
    _Color = ZeroColor(s_DefaultColor.r, s_DefaultColor.g, s_DefaultColor.b, 0);
    _Time = _StartTime = _SrcAlpha = 0.0f;
    _Duration = 1.0f;
    _DstAlpha = 255.0f;
    _IsEnabled = false;
}

void XBMovieEffect::Cleanup() {
    if (_pMaterial)
        _pMaterial->Release();
    _pMaterial = nullptr;
}

XBMovieEffect::~XBMovieEffect() = default;

void XBMovieEffect::Start(float FadeDuration, ZeroColor Color) {
    _Color = ZeroColor(Color.r, Color.g, Color.b, _Color.a);
    Setup(static_cast<float>(Color.a), FadeDuration);
}

void XBMovieEffect::Stop(float FadeDuration) {
    if (FadeDuration == 0.0f)
        _IsEnabled = false;
    if (!_IsEnabled)
        return;
    Setup(0.0f, FadeDuration);
}

void XBMovieEffect::Setup(float DstAlpha, float FadeDuration) {
    _Time = _StartTime = 0.0f;
    _Duration = FadeDuration;
    _SrcAlpha = static_cast<float>(_Color.a);
    _DstAlpha = DstAlpha;
    _IsEnabled = true;
}

void XBMovieEffect::Render(ZeroCamera *, float dt) {
    if (_Color.a == 0 && _DstAlpha <= 1e-4f)
        _IsEnabled = false;
    if (!_IsEnabled || !_pMaterial)
        return;
    _Time += dt;
    float t = (_Time - _StartTime) / _Duration;
    if (!(t < 1.0f)) {
        t = 1.0f;
        _IsEnabled = _DstAlpha > 0.001f;
    }
    _Color.a = static_cast<unsigned char>(static_cast<int>((1.0f - t) * _SrcAlpha + t * _DstAlpha));
    ZeroVideo *video = ZeroVideo::GetVideo();
    const ZeroSurface *picture = XBVideo::GetVideo()->GetBlurTexture();
    const auto width = static_cast<float>(video->GetWidth()), height = static_cast<float>(video->GetHeight());
    const auto u = static_cast<float>(picture->GetWidth()), v = static_cast<float>(picture->GetHeight());
    ZeroRenderDescriptor desc;
    desc.format = 0x111;
    desc.primitive = ZERO_PRIMITIVE_TRIANGLEFAN;
    desc.vertexCount = 4;
    desc.indexCount = 0;
    ZeroVertexRecord rec;
    desc.Lock(9, rec);
    for (int i = 0; i < 4; i++) {
        const float x = i & 2 ? 1.0f : 0.0f, y = i == 1 || i == 2 ? 1.0f : 0.0f;
        rec.AddVertexPos(x * width, y * height, 1.0f, 1.0f);
        rec.AddVertexColor(_Color);
        rec.AddVertexUV(0, x * u, y * v);
    }
    desc.Unlock();
    video->Render(desc, _pMaterial);
}

XBMovieEffect &XBMovieEffect::Get() {
    static XBMovieEffect me;
    return me;
}

}  // namespace fswth
