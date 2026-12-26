#include "fswth/ui/video/BinkTextures.h"

#include <cstring>

#include "fswth/libraries/graphic/graphicxb/XBShaderFactory.h"
#include "fswth/libraries/graphic/graphicxb/XBSurface.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroVideo.h"

namespace fswth {

static ZeroRenderState movieRS[6] = {ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroTextureStage movieTS[8] = {ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAOP, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG1, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 3),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 3), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSW, 3),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
ZeroMaterial *BinkTextureSet::s_pMovieMtl;

BinkTextureSet::BinkTextureSet() : _pSurface(nullptr), _TexGroup() {}

BinkTextureSet::~BinkTextureSet() {
    Release();
}

bool BinkTextureSet::Init() {
    if (!s_pMovieMtl) {
        s_pMovieMtl = ZeroVideo::GetVideo()->CreateCustomMaterial(movieRS, movieTS, nullptr, nullptr, nullptr);
        s_pMovieMtl->AttachShader(VSH2D_T1, PSH_T1);
    }
    return true;
}

bool BinkTextureSet::Create(uint32_t width, uint32_t height) {
    Release();
    _pSurface = new XBSurface(CRC("MovieSurface"), static_cast<int>(width), static_cast<int>(height), 1,
            D3DFMT_LIN_A8R8G8B8);
    _TexGroup.Init(_pSurface, nullptr, nullptr, nullptr);
    return true;
}

void BinkTextureSet::Release() {
    // A group that is set again must not be taken for the one that is set.
    if (ZeroVideo *pVideo = ZeroVideo::GetVideo(); pVideo && pVideo->_pCurrTex == &_TexGroup)
        pVideo->SetTexGroup(g_pDefaultTexGroup);
    if (_pSurface)
        _pSurface->Release();
    _pSurface = nullptr;
    _TexGroup.Init(nullptr, nullptr, nullptr, nullptr);
}

void BinkTextureSet::SetPicture(const uint32_t *pixels) {
    // red in the lowest byte there, blue here
    auto *row = static_cast<unsigned char *>(_pSurface->Lock(0));
    for (int y = 0; y < _pSurface->heightInPixels; y++, row += _pSurface->GetPitch())
        for (int x = 0; x < _pSurface->widthInPixels; x++) {
            const uint32_t c = *pixels++;
            const unsigned char texel[4] = {static_cast<unsigned char>(c >> 16), static_cast<unsigned char>(c >> 8),
                    static_cast<unsigned char>(c), 0xff};
            std::memcpy(row + x * 4, texel, 4);
        }
    _pSurface->Unlock(0);
}

void BinkTextureSet::SetPlanes(const uint8_t *planes) {
    _pSurface->SetFilm(planes);
}

void BinkTextureSet::DrawTextures(uint32_t width, uint32_t height, float x_offset, float y_offset, float x_scale,
        float y_scale) {
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    s_pMovieMtl->SetTexGroup(&_TexGroup);
    pVideo->SetLightMask(0);
    const float right = x_offset + static_cast<float>(width) * x_scale;
    const float bottom = y_offset + static_cast<float>(height) * y_scale;
    // One that covers the whole width is drawn over all of a wider display (XBDrawState::UpdateScreen). A film that goes
    // beyond the 4:3 in the middle and shall keep its shape comes in two halves.
    const int parts = x_offset < 0.0f ? 2 : 1;
    for (int part = 0; part < parts; part++) {
        ZeroRenderDescriptor desc;
        desc.format = 0x111;
        desc.primitive = ZERO_PRIMITIVE_TRIANGLESTRIP;
        desc.vertexCount = 4;
        desc.indexCount = 0;
        ZeroVertexRecord rec;
        desc.Lock(1, rec);
        const float from = static_cast<float>(part) / static_cast<float>(parts), to = static_cast<float>(part + 1) / static_cast<float>(parts);
        for (const float x : {from, to})
            for (const float y : {y_offset, bottom})
                rec.AddVertexPos(x_offset + (right - x_offset) * x, y, 0.0f, 1.0f);
        for (int i = 0; i < 4; i++) {
            rec.AddVertexColor(ZeroColor(0xffffffff));
            rec.AddVertexUV(0, (i & 2 ? to : from) * static_cast<float>(_pSurface->widthInPixels),
                    i & 1 ? static_cast<float>(_pSurface->heightInPixels) : 0.0f);
        }
        desc.Unlock();
        pVideo->Render(desc, s_pMovieMtl);
    }
}

}  // namespace fswth
