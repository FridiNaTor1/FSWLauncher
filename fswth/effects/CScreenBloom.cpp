#include "fswth/effects/CScreenBloom.h"

#include "fswth/effects/FScope.h"
#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/effects/xbeffects/HeatEffect.h"
#include "fswth/effects/xbeffects/MovieEffect.h"
#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBShaderFactory.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/runtime/picture.h"
#include "fswth/runtime/unported.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace fswth {

#include "fswth/libraries/graphic/graphicxb/shaders/zero_modes.h"

ZeroRenderState g_lpBloomRSDownSample[5] = {ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
ZeroRenderState g_lpBloomRSBlur[5] = {ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
ZeroRenderState g_lpBloomRSFinal[8] = {ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_BLENDOP, 32774),
        ZeroRenderState(ZERO_RENDERSTATE_DESTBLEND, 1), ZeroRenderState(ZERO_RENDERSTATE_SRCBLEND, 770),
        ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
ZeroTextureStage g_lpBloomTSBlur[6] = {ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 3),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 3), ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
ZeroTextureStage g_lpBloomTSClampAlphaKill[8] = {ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 3),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 3), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSW, 3),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAKILL, 4),
        ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};

// The original's three programs: the copy, the blur (the picture at three places, weighted) and the sum with the
// alpha doubled. Its own weights are the start values of the pixel program.
static const VertexProgram g__vertexProgram = {GPU_SHADER_ZERO, POSITION_SCREEN, {COLOUR_NONE, COLOUR_NONE},
        {SLOT_UV + 0, SLOT_NONE, SLOT_NONE, SLOT_NONE}, 0};
static const PixelProgram g__pixelBlt = {GPU_SHADER_ZERO, PIXEL_BLOOM_COPY, 0};
static const PixelProgram g__pixelBlur = {
    GPU_SHADER_ZERO, PIXEL_BLOOM_BLUR, 0, {0x39393939, 0xa6a6a6a6, 0x24242424, 0}};
static const PixelProgram g__pixelAxis = {GPU_SHADER_ZERO, PIXEL_BLOOM_AXIS, 0};
static const PixelProgram g__pixelFinal = {GPU_SHADER_ZERO, PIXEL_BLOOM_ADD, 0};
static const PixelProgram g__pixelJoin = {GPU_SHADER_ZERO, PIXEL_BLOOM_ADD, WITH_SCENE};
static const uint32_t s__dwNumPasses = 6;

CScreenBloom &CScreenBloom::Get() {
    static CScreenBloom unique;
    return unique;
}

CScreenBloom::CScreenBloom()
    : _bEnable(false), _bIncludeFlat(false), _lpDownSampleDesc(nullptr), _lpDownSampleStates(nullptr),
      _lpDownSampleTex(nullptr), _lpBlurDesc(nullptr), _lpBlurStates(nullptr), _lpBlurTex(nullptr),
      _lpFinalDesc(nullptr),
      _lpFinalStates(nullptr), _lpFinalTex(nullptr), _lpNullTex(nullptr), _lpDownSampleShader(nullptr),
      _lpBlurShader(nullptr), _lpAxisShader(nullptr), _lpFinalShader(nullptr), _lpJoinShader(nullptr),
      _lpJoinStates(nullptr), _lpJoinTex(nullptr), _lpMtl(nullptr), _lpRTColor(nullptr), _lpRTDepth(nullptr),
      _lpPingPong(), _oldViewport() {
    initShaders();
}

CScreenBloom::~CScreenBloom() = default;

bool CScreenBloom::initAll() {
    return initDescriptors() && initMaterials();
}

template<typename T> static void Drop(T *&object) {
    if (object)
        object->Release();
    object = nullptr;
}

void CScreenBloom::Cleanup() {
    Drop(_lpDownSampleDesc);
    Drop(_lpBlurDesc);
    Drop(_lpFinalDesc);
    Drop(_lpSmallDesc);
    Drop(_lpUnreadDesc);
    Drop(_lpMtl);
    Drop(_lpPingPong[1]);
}

void CScreenBloom::enable(bool bEnable) {
    _bEnable = bEnable;
}

// without: the share of the lines that it leaves out at the top, and as many at the bottom
static void FillQuad(ZeroRenderDescriptor *pDesc, float w, float h, float du, float dv, float without = 0.0f) {
    ZeroVertexRecord rec;
    pDesc->Lock(9, rec);
    for (int i = 0; i < 4; i++) {
        const float u = i == 1 || i == 2 ? 1.0f : 0.0f, v = i & 2 ? 1.0f - without : without;
        rec.AddVertexPos(u * w, v * h, 0.0f, 1.0f);
        rec.AddVertexUV(0, u * du, v * dv);
    }
    pDesc->Unlock();
}

// The screen can have another size in each frame
bool CScreenBloom::updateDescriptors() {
    const auto w = static_cast<float>(_lpPingPong[0]->GetWidth()), h = static_cast<float>(_lpPingPong[0]->GetHeight());
    // The screen's copy is addressed in pixels, the small pictures are not
    FillQuad(_lpDownSampleDesc, w, h, static_cast<float>(_lpRTColor->GetWidth()),
            static_cast<float>(_lpRTColor->GetHeight()));
    FillQuad(_lpBlurDesc, w, h, 1.0f, 1.0f);
    const ZeroVideo &video = *ZeroVideo::GetVideo();
    FillQuad(_lpFinalDesc, static_cast<float>(video._Width), static_cast<float>(video._Height), 1.0f, 1.0f);
    const ZeroSurface *small = video.GetTempbuffer();
    FillQuad(_lpSmallDesc, static_cast<float>(small->GetWidth()), static_cast<float>(small->GetHeight()), 1.0f, 1.0f);
    return true;
}

// PerMissionInit calls this and initMaterials, not initAll: the pictures must be there by then
bool CScreenBloom::initDescriptors() {
    if (!initSurfaces())
        return false;
    for (ZeroRenderDescriptor **desc : {&_lpDownSampleDesc, &_lpBlurDesc, &_lpFinalDesc, &_lpSmallDesc}) {
        if (!*desc)
            *desc = new ZeroRenderDescriptor;
        (*desc)->primitive = ZERO_PRIMITIVE_TRIANGLEFAN;
        (*desc)->format = 0x101;
        (*desc)->vertexCount = 4;
        (*desc)->indexCount = 0;
    }
    return true;
}

bool CScreenBloom::initMaterials() {
    Drop(_lpMtl);
    _lpMtl = static_cast<XBMaterial *>(ZeroVideo::GetVideo()->CreateMaterial(
            ZeroMaterialDesc(CRC("ScreenBloomMtl"), AttribData(0x1208u), 0, nullptr, 0)));
    if (!_lpMtl)
        return false;
    _lpDownSampleStates = ZeroStateGroup::Create(0x8, g_lpBloomRSDownSample, g_lpBloomTSClampAlphaKill, nullptr,
            nullptr, nullptr);
    _lpBlurStates = ZeroStateGroup::Create(0x8, g_lpBloomRSBlur, g_lpBloomTSBlur, g_lpBloomTSBlur, g_lpBloomTSBlur,
            g_lpBloomTSBlur);
    _lpFinalStates = ZeroStateGroup::Create(0x8, g_lpBloomRSFinal, g_lpBloomTSClampAlphaKill, nullptr, nullptr,
            nullptr);
    _lpDownSampleTex = ZeroTexGroup::Create(&_lpRTColor, 1);
    _lpBlurTex = ZeroTexGroup::Create(&_lpPingPong[1], 1);
    _lpFinalTex = ZeroTexGroup::Create(&_lpPingPong[0], 1);
    const OwnGroups beside;
    _lpJoinStates = ZeroStateGroup::Create(0x8, g_lpBloomRSDownSample, g_lpBloomTSBlur, g_TexStatesClamp, nullptr, nullptr);
    _lpJoinTex = ZeroTexGroup::Create(_lpPingPong[0], _lpRTColor, nullptr, nullptr);
    return true;
}

bool CScreenBloom::initShaders() {
    const auto create = [](const PixelProgram &pixel) {
        return XBShaderFactory::Get().CreateShader(VSH_CUSTOM, PSH_CUSTOM, new XBVertexShader(&g__vertexProgram, 0x101),
                &pixel,
                0x60000000);
    };
    _lpDownSampleShader = create(g__pixelBlt);
    _lpBlurShader = create(g__pixelBlur);
    _lpAxisShader = create(g__pixelAxis);
    _lpFinalShader = create(g__pixelFinal);
    _lpJoinShader = create(g__pixelJoin);
    return _lpDownSampleShader && _lpBlurShader && _lpAxisShader && _lpFinalShader && _lpJoinShader;
}

// The original reads the screen itself and blurs the small picture in place; a picture that is drawn into cannot be
// read here: the screen's copy, and two small ones in turns.
bool CScreenBloom::initSurfaces() {
    XBVideo *video = XBVideo::GetVideo();
    _lpRTColor = video->GetScreenCopy();
    _lpRTDepth = nullptr;
    _lpPingPong[0] = video->GetTempbuffer2();
    if (!_lpPingPong[1]) {
        const int size = _lpPingPong[0]->GetWidth();
        _lpPingPong[1] = XBSurface::CreateTarget(CRC("ScreenBloomBlur"), size, size, D3DFMT_A8R8G8B8, size, size);
    }
    return _lpRTColor && _lpPingPong[0] && _lpPingPong[1];
}

// Four times along the diagonals. An even number of passes: the last one ends in the first picture.
void CScreenBloom::blur(uint32_t dwNumPasses) {
    static const float directions[4][2] = {{-1.0f, -1.0f}, {1.0f, 1.0f}, {1.0f, -1.0f}, {-1.0f, 1.0f}};
    XBVideo *video = XBVideo::GetVideo();
    const float du = 1.0f / static_cast<float>(_lpPingPong[0]->GetWidth()),
            dv = 1.0f / static_cast<float>(_lpPingPong[0]->GetHeight());
    _lpMtl->SetStateGroup(_lpBlurStates);
    _lpMtl->_ShaderGroup.setShader(_lpBlurShader, GFXMODE_NORMAL, 0);
    int into = 1;
    for (const float (&way)[2] : directions) {
        video->SetCustom(BLOOM_OFFSETS, ZeroVector4(way[0] * du, way[1] * dv, way[0] * du * 1.5f, way[1] * dv * 1.5f));
        for (uint32_t i = 0; i < dwNumPasses; i++, into ^= 1) {
            video->SetRenderTarget(_lpPingPong[into], nullptr);
            _lpMtl->SetTexGroup(into ? _lpFinalTex : _lpBlurTex);
            video->Update(*_lpBlurDesc, _lpMtl, 0);
            _lpMtl->Render(*_lpBlurDesc);
        }
    }
}

// All of its steps in two pictures (picture.h: `shortBloom`)
void CScreenBloom::blurAxes() {
    XBVideo *video = XBVideo::GetVideo();
    const float du = 1.0f / static_cast<float>(_lpPingPong[0]->GetWidth()),
            dv = 1.0f / static_cast<float>(_lpPingPong[0]->GetHeight());
    _lpMtl->SetStateGroup(_lpBlurStates);
    _lpMtl->_ShaderGroup.setShader(_lpAxisShader, GFXMODE_NORMAL, 0);
    for (const int into : {1, 0}) {
        video->SetCustom(BLOOM_OFFSETS, ZeroVector4(into ? du : 0.0f, into ? 0.0f : dv, 0.0f, 0.0f));
        video->SetRenderTarget(_lpPingPong[into], nullptr);
        _lpMtl->SetTexGroup(into ? _lpFinalTex : _lpBlurTex);
        video->Update(*_lpBlurDesc, _lpMtl, 0);
        _lpMtl->Render(*_lpBlurDesc);
    }
}

// Of a larger screen the first step takes four places that cover together what one covers of the original's 480 lines: how far they are
// from the middle, and the first and the last line for them. Where lines are covered and empty, the next to them that isn't shines in
// their place
ZeroVector4 CScreenBloom::FindPlaces() const {
    const XBVideo &video = *XBVideo::GetVideo();
    const auto w = static_cast<float>(_lpRTColor->GetWidth()), h = static_cast<float>(_lpRTColor->GetHeight());
    const float lines = std::max(0.5f / 480.0f - 0.5f / h, 0.0f);
    const int covered = video.CountCovered();
    const float none = covered ? (static_cast<float>(covered) + 0.5f) / static_cast<float>(video.GetPictureHeight()) : 0.0f;
    return ZeroVector4(lines * h / w, lines, none, 1.0f - none);
}

// The runs of texels that none of the `nSteps` places in a row of `nCount` reads. A little more than the filter takes stays, for each chip
// has its own way to round
static std::vector<std::pair<int, int>> FindUnread(int nCount, int nSteps, float offset, float least) {
    std::vector<bool> read(static_cast<size_t>(nCount) + 1);
    read.back() = true;
    for (int i = 0; i < nSteps; i++) {
        for (const float way : {-offset, offset}) {
            const float place = std::clamp((static_cast<float>(i) + 0.5f) / static_cast<float>(nSteps) + way, least, 1.0f - least);
            const float at = place * static_cast<float>(nCount) - 0.5f;
            const int last = std::min(static_cast<int>(std::floor(at + 0.05f)) + 1, nCount - 1);
            for (int n = std::max(static_cast<int>(std::floor(at - 0.05f)), 0); n <= last; n++)
                read[static_cast<size_t>(n)] = true;
        }
    }
    std::vector<std::pair<int, int>> runs;
    for (int n = 0, from = 0; n <= nCount; n++) {
        if (!read[static_cast<size_t>(n)])
            continue;
        if (n > from)
            runs.emplace_back(from, n);
        from = n + 1;
    }
    return runs;
}

ZeroRenderDescriptor &CScreenBloom::GetUnread() {
    const XBVideo &video = *XBVideo::GetVideo();
    const ZeroVector4 places = FindPlaces();
    const int size[2] = {video.GetPictureWidth(), video.GetPictureHeight()};
    const std::array<float, 5> made = {static_cast<float>(size[0]), static_cast<float>(size[1]), places.x, places.y, places.z};
    if (_lpUnreadDesc && _unread == made)
        return *_lpUnreadDesc;
    _unread = made;
    const auto columns = FindUnread(size[0], _lpPingPong[0]->GetWidth(), places.x, 0.0f);
    const auto lines = FindUnread(size[1], _lpPingPong[0]->GetHeight(), places.y, places.z);
    Drop(_lpUnreadDesc);
    _lpUnreadDesc = new ZeroRenderDescriptor;
    _lpUnreadDesc->primitive = ZERO_PRIMITIVE_QUADLIST;
    _lpUnreadDesc->format = 0x101;
    _lpUnreadDesc->vertexCount = static_cast<unsigned int>(4 * (columns.size() + lines.size())) & 0x1ffff;
    _lpUnreadDesc->indexCount = 0;
    ZeroVertexRecord rec;
    _lpUnreadDesc->Lock(0, rec);
    const auto w = static_cast<float>(video._Width), h = static_cast<float>(video._Height);
    const auto add = [&](float left, float top, float right, float bottom) {
        for (int i = 0; i < 4; i++) {
            rec.AddVertexPos(i == 1 || i == 2 ? right : left, i & 2 ? bottom : top, 0.0f, 1.0f);
            rec.AddVertexUV(0, 0.0f, 0.0f);
        }
    };
    const float dx = w / made[0], dy = h / made[1];
    for (const auto &[from, to] : lines)
        add(0.0f, static_cast<float>(from) * dy, w, static_cast<float>(to) * dy);
    for (const auto &[from, to] : columns)
        add(static_cast<float>(from) * dx, 0.0f, static_cast<float>(to) * dx, h);
    _lpUnreadDesc->Unlock();
    return *_lpUnreadDesc;
}

// The alpha the colour passes left in the picture says how much a place shines
void CScreenBloom::Render() {
    if (!_bEnable)
        return;
    XBVideo *video = XBVideo::GetVideo();
    updateDescriptors();
    const bool turned = video->TurnPicture();
    if (!turned)
        video->CopyScreen(false);
    video->SaveRenderTarget();
    video->SetRenderTarget(_lpPingPong[0], nullptr);
    video->BlitFill(ZeroColor(0u));
    video->SetCustom(BLOOM_OFFSETS, FindPlaces());
    _lpMtl->SetStateGroup(_lpDownSampleStates);
    _lpMtl->SetTexGroup(_lpDownSampleTex);
    _lpMtl->_ShaderGroup.setShader(_lpDownSampleShader, GFXMODE_NORMAL, 0);
    video->Update(*_lpDownSampleDesc, _lpMtl, 0);
    _lpMtl->Render(*_lpDownSampleDesc);
    if (picture::g_Options.shortBloom)
        blurAxes();
    else
        blur(s__dwNumPasses);
    _lpMtl->SetStateGroup(turned ? _lpJoinStates : _lpFinalStates);
    _lpMtl->SetTexGroup(turned ? _lpJoinTex : _lpFinalTex);
    _lpMtl->_ShaderGroup.setShader(turned ? _lpJoinShader : _lpFinalShader, GFXMODE_NORMAL, 0);
    const bool small = turned && IsSmallWanted();
    if (small) {
        video->SetRenderTarget(video->GetTempbuffer(), nullptr);
        video->Update(*_lpSmallDesc, _lpMtl, 0);
        _lpMtl->Render(*_lpSmallDesc);
    }
    video->RestoreRenderTarget();
    if (turned) {
        video->BlitFill(ZeroColor(0u));
        // Whole lines under the black borders of a film scene stay as they are
        const auto lines = static_cast<float>(video->GetPictureHeight());
        const float border = std::floor(CCinematicManager::Get().GetBorderShare() * lines) / lines;
        FillQuad(_lpFinalDesc, static_cast<float>(video->_Width), static_cast<float>(video->_Height), 1.0f, 1.0f, border);
    }
    video->Update(*_lpFinalDesc, _lpMtl, 0);
    _lpMtl->Render(*_lpFinalDesc);
    _nSmall = small ? fsw::gpu::Get().CountDraws() : 0;
    _nSmallPicture = fsw::gpu::Get().FrameNumber();
}

bool CScreenBloom::IsSmallWanted() {
    return CParticleManager::Get().CountPostRender() || XBHeatEffect::Get().IsSeen() || XBMovieEffect::Get()._IsEnabled;
}

bool CScreenBloom::TakeSmall() {
    const fsw::gpu::Device &device = fsw::gpu::Get();
    return _nSmall && std::exchange(_nSmall, 0) == device.CountDraws() && _nSmallPicture == device.FrameNumber();
}

void ProcessBloomInfo(FScope *fScope) {
    CScreenBloom &bloom = CScreenBloom::Get();
    switch (fScope->nameCrc.crc) {
    case CRC("Enable").crc: bloom.enable(fScope->NextArgInteger() != 0); break;
    case CRC("IncludeFlat").crc: bloom.includeFlat(fScope->NextArgInteger() != 0); break;
    }
}

// Dead in the shipped game: the editor's
void SaveBloomInfo(ZeroFile &file) {
    UNPORTED("SaveBloomInfo");  // no caller in the original
}

bool CScreenBloom::Update(float t) {
    return true;
}

bool CScreenBloom::isEnabled() {
    return _bEnable;  // inlined
}

bool CScreenBloom::includeFlat() {
    return _bIncludeFlat;  // inlined
}

void CScreenBloom::includeFlat(bool bInclude) {
    _bIncludeFlat = bInclude;  // inlined
}

}  // namespace fswth
