#include "fswth/libraries/graphic/graphicxb/XBMaterialEnv.h"

#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/unported.h"

namespace fswth {

ZeroRenderState g__lpSolidRS[2] = {ZeroRenderState(ZERO_RENDERSTATE_SPECULARENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
ZeroRenderState g__lpAlphaRS[6] = {ZeroRenderState(ZERO_RENDERSTATE_SPECULARENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_ALPHAFUNC, 516), ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_COLORWRITEENABLE, 65793),
        ZeroRenderState(ZERO_RENDERSTATE_TWOSIDEDLIGHTING, 1), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
ZeroStateGroup *g__lpSolidRTStates;
ZeroStateGroup *g__lpSolidLMStates;
ZeroStateGroup *g__lpAlphaRTStates;
ZeroStateGroup *g__lpAlphaLMStates;

void XBEnvMaterial::InitAll() {
    const auto states = [](ZeroRenderState *render, ZeroTextureStage *third) {
        return ZeroStateGroup::Create(8, render, g_TexStatesWrap, g_TexStatesWrap, third, g_TexStatesClamp);
    };
    g__lpSolidRTStates = states(g__lpSolidRS, g_TexStatesClamp);
    g__lpSolidLMStates = states(g__lpSolidRS, g_TexStatesWrap);
    g__lpAlphaRTStates = states(g__lpAlphaRS, g_TexStatesClamp);
    g__lpAlphaLMStates = states(g__lpAlphaRS, g_TexStatesWrap);
}

void XBEnvMaterial::Create(const ZeroMaterialDesc &Desc2) {
    ZeroMaterialDesc desc(Desc2);
    const int lighting = desc.attrib.flags & 3;
    // behind the textures the one that normalises, for the sun and the eye
    for (int i = lighting == MTL_FLAG_LIGHTING_RT ? 2 : lighting ? 1 : 0; i > 0; i--)
        desc.pTextures[desc.nTextures++] = nullptr;
    ZeroMaterial::Create(desc);
    ZeroStateGroup *states;
    const bool alpha = (desc.attribFlags & 0x100) || (desc.attrib.flags & MTL_FLAG_TRANSLUCENT);
    if (alpha)
        states = ZeroStateGroup::Create(desc.attrib.flags | 0x90,
                lighting == MTL_FLAG_LIGHTING_TEXTURE ? g__lpAlphaLMStates : g__lpAlphaRTStates);
    else
        states = ZeroStateGroup::Create(_Attrib.flags,
                lighting == MTL_FLAG_LIGHTING_TEXTURE || lighting == MTL_FLAG_LIGHTING_VCOLOR
                        ? g__lpSolidLMStates : g__lpSolidRTStates);
    SetStateGroup(states);
    XBMaterial::Setup(states, alpha, false, false);
}

}  // namespace fswth
