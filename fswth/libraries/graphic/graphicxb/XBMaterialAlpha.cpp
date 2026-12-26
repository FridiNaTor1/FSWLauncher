#include "fswth/libraries/graphic/graphicxb/XBMaterialAlpha.h"

#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/unported.h"

namespace fswth {

static ZeroRenderState g_AlphaBlend_RenderStates[4] = {
    ZeroRenderState(ZERO_RENDERSTATE_ALPHATESTENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_ALPHAFUNC, 516),
    ZeroRenderState(ZERO_RENDERSTATE_ALPHAREF, 10), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroRenderState g_AlphaTrueBlend_RenderStates[4] = {
    ZeroRenderState(ZERO_RENDERSTATE_ALPHATESTENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_ALPHAFUNC, 516),
    ZeroRenderState(ZERO_RENDERSTATE_ALPHAREF, 0), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroRenderState g_Refract_RenderStates[2] = {
    ZeroRenderState(ZERO_RENDERSTATE_SPECULARENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroRenderState g_AlphaTest_RenderStates[4] = {
    ZeroRenderState(ZERO_RENDERSTATE_ALPHATESTENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_ALPHAFUNC, 516),
    ZeroRenderState(ZERO_RENDERSTATE_ALPHAREF, 200), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroRenderState g_AlphaKill_RenderStates[4] = {
    ZeroRenderState(ZERO_RENDERSTATE_ALPHATESTENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_ALPHAFUNC, 516),
    ZeroRenderState(ZERO_RENDERSTATE_ALPHAREF, 0), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroRenderState g_AlphaAdditive_RenderStates[4] = {
    ZeroRenderState(ZERO_RENDERSTATE_ALPHATESTENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_SRCBLEND, 770),
    ZeroRenderState(ZERO_RENDERSTATE_DESTBLEND, 1), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroTextureStage g_AlphaKillStage[2] = {ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAKILL, 4),
        ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
ZeroTextureStage g_RefractTexStatesWrap[8] = {ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 1),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSW, 1),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_TEXTURETRANSFORMFLAGS,
        259), ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
ZeroTextureStage g_RefractTexStatesClamp[12] = {ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 3),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 3), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSW, 3),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_TEXTURETRANSFORMFLAGS,
        259), ZeroTextureStage(ZERO_TEXTURESTAGE_BUMPENVMAT00, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_BUMPENVMAT10,
        0), ZeroTextureStage(ZERO_TEXTURESTAGE_BUMPENVMAT01, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_BUMPENVMAT11,
        0), ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
static ZeroStateGroup *g_pBlend[2];
static ZeroStateGroup *g_pTrueBlend[2];
static ZeroStateGroup *g_pTest[2];
static ZeroStateGroup *g_pKill[2];
static ZeroStateGroup *g_pAdd[2];
static ZeroStateGroup *g_pRefractStates;

void XBAlphaMaterial::InitAll() {
    ZeroTextureStage *kill = g_AlphaKillStage, *wrap = g_TexStatesWrap, *clamp = g_TexStatesClamp;
    for (int i = 0; i < 2; i++) {
        ZeroTextureStage *first = i ? clamp : wrap;
        g_pBlend[i] = ZeroStateGroup::Create(0x90, g_AlphaBlend_RenderStates, kill, first, clamp, clamp);
        g_pTrueBlend[i] = ZeroStateGroup::Create(0x90, g_AlphaTrueBlend_RenderStates, kill, first, clamp, clamp);
        g_pTest[i] = ZeroStateGroup::Create(0, g_AlphaTest_RenderStates, kill, first, clamp, clamp);
        g_pKill[i] = ZeroStateGroup::Create(0, g_AlphaKill_RenderStates, kill, first, clamp, clamp);
        g_pAdd[i] = ZeroStateGroup::Create(0x90, g_AlphaAdditive_RenderStates, kill, first, clamp, clamp);
    }
    g_pRefractStates = ZeroStateGroup::Create(0x90, g_Refract_RenderStates, wrap, wrap, g_RefractTexStatesClamp,
            g_RefractTexStatesClamp);
}

void XBAlphaMaterial::Create(const ZeroMaterialDesc &Desc2) {
    ZeroMaterialDesc desc(Desc2);
    const uint8_t flags = desc.attrib.flags | 0x90;
    desc.attribFlags &= ~0x40u;
    // Lit by the sun: the texture that normalises vectors takes the other stages, all empty here
    bool single = false;
    if (!desc.pTextures[0]) {
        desc.nTextures = 0;
    } else if ((flags & 3) == MTL_FLAG_LIGHTING_RT) {
        single = !desc.pTextures[1];
        desc.pTextures[2] = desc.pTextures[3] = nullptr;
        desc.nTextures = 4;
    }
    ZeroTextureStage *first = single ? g_TexStatesClamp : g_TexStatesWrap;
    bool blend = false, test = false;
    ZeroRenderState *render = nullptr;
    desc.attrib.flags = flags;
    switch (desc.attrib.type) {
    case MTL_TYPE_ALPHABLEND:
        desc.attribFlags |= 0x100;
        blend = true;
        render = desc.attrib.data == MTL_DATA_TRUEALPHABLEND ? g_AlphaTrueBlend_RenderStates
                : g_AlphaBlend_RenderStates;
        break;
    case MTL_TYPE_ALPHATEST:
        desc.attrib.flags = Desc2.attrib.flags & 0x6f;
        desc.attribFlags |= 0x200;
        test = true;
        render = g_AlphaTest_RenderStates;
        break;
    case MTL_TYPE_ALPHAKILL:
        desc.attrib.flags = flags & 0x7f;
        blend = test = true;
        render = g_AlphaKill_RenderStates;
        break;
    case MTL_TYPE_ALPHAADD:
        blend = true;
        render = g_AlphaAdditive_RenderStates;
        break;
    default: break;
    }
    ZeroStateGroup *states = render ? ZeroStateGroup::Create(desc.attrib.flags, render, g_AlphaKillStage, first,
                                              g_TexStatesClamp, g_TexStatesClamp)
                                    : g_pBlend[single];
    // The original also makes the textures of the shine here, but of the material's textures before it has them, and
    // the next line puts the base textures into every pass.
    ZeroMaterial::Create(desc);
    XBMaterial::Setup(states, blend, test, false);
}

}  // namespace fswth
