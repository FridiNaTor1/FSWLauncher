#include "fswth/fwd.h"

#include <cstring>

#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroVector4.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/unported.h"

namespace fswth {

static ZeroRenderState g__normalSpecEnable[2] = {ZeroRenderState(ZERO_RENDERSTATE_SPECULARENABLE,
        1), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroRenderState g__alphaBlend_RenderStates[4] = {
    ZeroRenderState(ZERO_RENDERSTATE_ALPHATESTENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_ALPHAFUNC, 516),
    ZeroRenderState(ZERO_RENDERSTATE_ALPHAREF, 10), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroRenderState g__alphaTrueBlend_RenderStates[4] = {
    ZeroRenderState(ZERO_RENDERSTATE_ALPHATESTENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_ALPHAFUNC, 516),
    ZeroRenderState(ZERO_RENDERSTATE_ALPHAREF, 0), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroRenderState g__alphaTest_RenderStates[4] = {
    ZeroRenderState(ZERO_RENDERSTATE_ALPHATESTENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_ALPHAFUNC, 516),
    ZeroRenderState(ZERO_RENDERSTATE_ALPHAREF, 200), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroRenderState g__alphaKill_RenderStates[4] = {
    ZeroRenderState(ZERO_RENDERSTATE_ALPHATESTENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_ALPHAFUNC, 516),
    ZeroRenderState(ZERO_RENDERSTATE_ALPHAREF, 0), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroRenderState g__alphaAdditive_RenderStates[4] = {
    ZeroRenderState(ZERO_RENDERSTATE_ALPHATESTENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_SRCBLEND, 770),
    ZeroRenderState(ZERO_RENDERSTATE_DESTBLEND, 1), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroTextureStage g__alphaKillStage[2] = {ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAKILL, 4),
        ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
static ZeroStateGroup *g__lpStates1[2];
static ZeroStateGroup *g__lpStates2[2];
static ZeroStateGroup *g__lpStates1DiffBlend[2];
static ZeroStateGroup *g__lpStates2DiffBlend[2];
static ZeroStateGroup *g__lpBlend[2];
static ZeroStateGroup *g__lpTrueBlend[2];
static ZeroStateGroup *g__lpTest[2];
static ZeroStateGroup *g__lpKill[2];
static ZeroStateGroup *g__lpAdd[2];
static ZeroRenderState g__normalStates[1] = {ZeroRenderState(ZERO_RENDERSTATE_END, 0)};

void XBScrollingMaterial::InitAll() {
    ZeroTextureStage *kill = g__alphaKillStage, *wrap = g_TexStatesWrap, *clamp = g_TexStatesClamp;
    for (int i = 0; i < 2; i++) {
        ZeroTextureStage *first = i ? clamp : wrap;
        g__lpStates1[i] = ZeroStateGroup::Create(8, g__normalStates, first, wrap, wrap, clamp);
        g__lpStates2[i] = ZeroStateGroup::Create(8, g__normalStates, first, wrap, clamp, clamp);
        g__lpStates1DiffBlend[i] = ZeroStateGroup::Create(8, g__normalSpecEnable, first, wrap, wrap, clamp);
        g__lpStates2DiffBlend[i] = ZeroStateGroup::Create(8, g__normalSpecEnable, first, wrap, clamp, clamp);
        g__lpBlend[i] = ZeroStateGroup::Create(0x90, g__alphaBlend_RenderStates, kill, first, clamp, clamp);
        g__lpTrueBlend[i] = ZeroStateGroup::Create(0x90, g__alphaTrueBlend_RenderStates, kill, first, clamp, clamp);
        g__lpTest[i] = ZeroStateGroup::Create(0, g__alphaTest_RenderStates, kill, first, clamp, clamp);
        g__lpKill[i] = ZeroStateGroup::Create(0, g__alphaKill_RenderStates, kill, first, clamp, clamp);
        g__lpAdd[i] = ZeroStateGroup::Create(0x90, g__alphaAdditive_RenderStates, kill, first, clamp, clamp);
    }
}

void XBScrollingMaterial::Create(const ZeroMaterialDesc &Desc2) {
    ZeroMaterialDesc desc(Desc2);
    const uint32_t attribs = desc.attribFlags;
    const int lighting = desc.attrib.flags & 3;
    const bool blend = (attribs & 8) != 0, detail = (attribs & 0x20) != 0, bump = (attribs & 0x80) != 0;
    const bool shine = (attribs & 2) != 0, other = (attribs & 0x10000) != 0, specular = (attribs & 0xe000) != 0;
    const bool translucent = (attribs & 0x100) != 0, test = (attribs & 0x200) != 0;
    if ((_dwScrollFlags & 0xffff) && (_dwScrollDiffuse_Detail || _dwScrollSpec_Bump))
        _dwFlags |= 4;
    desc.attribFlags |= 0x20000000;
    ZeroStateGroup *states = nullptr;
    if (translucent) {
        desc.attrib.flags |= 0x90;
    } else if (!test) {
        const bool two = !desc.pTextures[3] && lighting != MTL_FLAG_LIGHTING_RT && lighting != MTL_FLAG_LIGHTING_VCOLOR;
        // with the flags the last Create left, none yet
        states = ZeroStateGroup::Create(_Attrib.flags, two ? (blend ? g__lpStates2DiffBlend : g__lpStates2)[0]
                                                           : (blend ? g__lpStates1DiffBlend : g__lpStates1)[0]);
    }
    int clamped = 0;
    if (!desc.pTextures[0]) {
        desc.nTextures = 0;
    } else if (lighting == MTL_FLAG_LIGHTING_RT) {  // as XBAlphaMaterial::Create
        clamped = desc.pTextures[1] ? 0 : 1;
        desc.pTextures[2] = desc.pTextures[3] = nullptr;
        desc.nTextures = 4;
    }
    ZeroMaterial::Create(desc);
    int next = 1 + (blend ? 1 : 0) + (detail ? 1 : 0);
    if (shine) {
        const int lightmap = next + (other ? 1 : 0) + (specular ? 1 : 0) + (bump ? 1 : 0);
        ZeroSurface *t[4] = {};
        for (int i = 0; i < next; i++)
            t[i] = _pTextures[i];
        t[next] = lighting == MTL_FLAG_LIGHTING_TEXTURE ? _pTextures[lightmap] : nullptr;
        SetTexGroup(ZeroTexGroup::Create(t[0], t[1], t[2], t[3]));
    }
    if (!_NumTextures)
        next--;
    if (other && !shine)
        next++;
    ZeroSurface *shineMap = specular ? _pTextures[next++] : nullptr;
    ZeroSurface *normals = nullptr;
    if (bump) {
        normals = _pTextures[next];
        next += 2;
    }
    _pTexGroups[2] = ZeroTexGroup::Create(shineMap, normals, nullptr,
            lighting == MTL_FLAG_LIGHTING_TEXTURE ? _pTextures[next] : nullptr);
    if (translucent || test)
        XBMaterial::Setup((translucent ? g__lpTrueBlend : g__lpTest)[clamped], translucent, test,
                (attribs & 0x400000) != 0);
    else
        XBMaterial::Setup(states, false, false, (attribs & 0x400000) != 0);
}

// Eight speeds, a byte each: -4..4 textures a second. Two bits of the flags for each: 0 stands still.
void XBScrollingMaterial::GetScroll(float fScale, float (&Ways)[4][4]) const {
    const float time = XBVideo::GetVideo()->GetPictureTime();
    std::memset(Ways, 0, sizeof Ways);
    for (int n = 0; n < 8; n++) {
        const uint32_t speeds = n < 4 ? _dwScrollDiffuse_Detail : _dwScrollSpec_Bump;
        const float speed = (static_cast<float>(speeds >> (24 - 8 * (n & 3)) & 0xff) * 0.003921569f - 0.5f) * 8.0f;
        Ways[n / 2][n % 2] = _dwScrollFlags >> (2 * n) & 3 ? speed * time * fScale : 0.0f;
    }
}

void XBScrollingMaterial::Render(const ZeroRenderDescriptor &Desc) {
    XBVideo *video = XBVideo::GetVideo();
    float ways[4][4];
    GetScroll(video->GetScrollScale(video->_scrollingOverride), ways);
    for (int n = 0; n < 4; n++)
        video->_State.SetScroll(n, ways[n]);
    video->Draw(Desc);
}

}  // namespace fswth
