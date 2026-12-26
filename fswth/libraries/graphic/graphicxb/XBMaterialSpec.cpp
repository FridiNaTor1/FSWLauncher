#include "fswth/libraries/graphic/graphicxb/XBMaterialSpec.h"

#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/unported.h"

namespace fswth {

static ZeroRenderState g__specularRStates[2] = {ZeroRenderState(ZERO_RENDERSTATE_SPECULARENABLE,
        1), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
ZeroStateGroup *g__lpDefaultSpecStates;

void XBSpecMaterial::Create(const ZeroMaterialDesc &Desc) {
    ZeroMaterialDesc desc(Desc);
    const uint32_t attribs = desc.attribFlags;
    const int lighting = desc.attrib.flags & 3;
    const bool blend = (attribs & 8) != 0, detail = (attribs & 0x20) != 0, bump = (attribs & 0x80) != 0;
    // The original sets 2, the shine, here; every such material has it, but for those of the PS2's levels, which do not shine
    ZeroMaterial::Create(desc);
    ZeroSurface *lightmap = nullptr;
    if (lighting == MTL_FLAG_LIGHTING_TEXTURE)
        lightmap = _pTextures[_NumTextures - 1];
    else if (lighting == MTL_FLAG_LIGHTING_VCOLOR && s_pLightmap)
        lightmap = s_pLightmap->_pTextures[0];
    // The base textures with the lightmap behind them
    int next = 1 + (blend ? 1 : 0) + (detail ? 1 : 0);
    ZeroSurface *t[4] = {};
    for (int i = 0; i < next; i++)
        t[i] = _pTextures[i];
    t[next] = lightmap;
    SetTexGroup(ZeroTexGroup::Create(t[0], t[1], t[2], t[3]));
    ZeroSurface *shineMap = nullptr;
    if (attribs & 0x8000)
        shineMap = _pTextures[next++];
    else if (attribs & 0x6000)
        shineMap = _pTextures[0], next++;
    _pTexGroups[2] = ZeroTexGroup::Create(shineMap, bump ? _pTextures[next] : nullptr, nullptr, lightmap);
    XBMaterial::Setup(ZeroStateGroup::Create(_Attrib.flags, g__specularRStates, g_TexStatesWrap, g_TexStatesWrap,
                              g_TexStatesClamp, g_TexStatesClamp), false, false, false);
    if (bump)
        _dwFlags |= 1;
    _Caps[GFXMODE_NORMAL] |= 2;
}

}  // namespace fswth
