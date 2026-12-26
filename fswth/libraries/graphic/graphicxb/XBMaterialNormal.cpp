#include "fswth/fwd.h"

#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/unported.h"

namespace fswth {

static ZeroRenderState g_NormalSpecEnable[2] = {ZeroRenderState(ZERO_RENDERSTATE_SPECULARENABLE,
        1), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroStateGroup *g_pStates1[2];
static ZeroStateGroup *g_pStates2[2];
static ZeroStateGroup *g_pStates3;
static ZeroStateGroup *g_pStates1DiffBlend[2];
static ZeroStateGroup *g_pStates2DiffBlend[2];
static ZeroRenderState g_NormalStates[1] = {ZeroRenderState(ZERO_RENDERSTATE_END, 0)};

void XBNormalMaterial::InitAll() {
    ZeroTextureStage *wrap = g_TexStatesWrap, *clamp = g_TexStatesClamp;
    for (int i = 0; i < 2; i++) {
        ZeroTextureStage *first = i ? clamp : wrap;
        g_pStates1[i] = ZeroStateGroup::Create(8, g_NormalStates, first, wrap, wrap, clamp);
        g_pStates2[i] = ZeroStateGroup::Create(8, g_NormalStates, first, wrap, clamp, clamp);
        g_pStates1DiffBlend[i] = ZeroStateGroup::Create(8, g_NormalSpecEnable, first, wrap, wrap, clamp);
        g_pStates2DiffBlend[i] = ZeroStateGroup::Create(8, g_NormalSpecEnable, first, wrap, clamp, clamp);
    }
    g_pStates3 = ZeroStateGroup::Create(8, g_NormalStates, clamp, nullptr, nullptr, nullptr);
}

void XBNormalMaterial::Create(const ZeroMaterialDesc &Desc2) {
    ZeroMaterialDesc desc(Desc2);
    const int lighting = desc.attrib.flags & 3;
    const bool bump = (desc.attribFlags & 0x80) != 0, blend = (desc.attribFlags & 8) != 0;
    const int clamped = desc.attribFlags >> 17 & 1;
    ZeroMaterial::Create(desc);
    ZeroStateGroup *states = g_pStates3;
    if (desc.attrib.type != MTL_TYPE_HEAT) {
        const bool two = !desc.pTextures[3] && lighting != MTL_FLAG_LIGHTING_RT && lighting != MTL_FLAG_LIGHTING_VCOLOR;
        states = two ? (blend ? g_pStates2DiffBlend : g_pStates2)[clamped] : (blend
                ? g_pStates1DiffBlend : g_pStates1)[clamped];
    }
    states = ZeroStateGroup::Create(_Attrib.flags, states);
    // Behind the base textures: the normal map and the lightmap
    int next = (_NumTextures ? 1 : 0) + (blend ? 1 : 0) + (desc.attribFlags >> 5 & 1);
    ZeroSurface *normals = bump ? _pTextures[next++] : nullptr;
    _pTexGroups[2] = ZeroTexGroup::Create(nullptr, normals, nullptr,
            lighting == MTL_FLAG_LIGHTING_TEXTURE ? _pTextures[next] : nullptr);
    XBMaterial::Setup(states, false, false, false);
}

}  // namespace fswth
