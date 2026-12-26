#include "fswth/fwd.h"

#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroVector4.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/unported.h"

namespace fswth {

static ZeroRenderState g__rs1[2] = {ZeroRenderState(ZERO_RENDERSTATE_SPECULARENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroRenderState g__rs2[4] = {ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_ALPHATESTENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_ALPHAREF, 200),
        ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroRenderState g__rs3[4] = {ZeroRenderState(ZERO_RENDERSTATE_ALPHATESTENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_ALPHAFUNC, 516), ZeroRenderState(ZERO_RENDERSTATE_ALPHAREF, 10),
        ZeroRenderState(ZERO_RENDERSTATE_END, 0)};

void XBSkinMaterial::Create(const ZeroMaterialDesc &Desc2) {
    ZeroMaterialDesc desc(Desc2);
    const bool test = (desc.attribFlags & 0x200) != 0, blend = !test && (desc.attribFlags & 0x100);
    if (test || blend)
        desc.attrib.flags |= MTL_FLAG_TRANSLUCENT;
    ZeroStateGroup *states = ZeroStateGroup::Create(desc.attrib.flags, test ? g__rs2 : blend ? g__rs3 : g__rs1,
            g_TexStatesWrap, g_TexStatesWrap, g_TexStatesWrap, g_TexStatesClamp);
    desc.attribFlags |= 0x2000000;
    ZeroMaterial::Create(desc);
    _dwFlags |= 1;
    XBMaterial::Setup(states, blend, test, false);
}

}  // namespace fswth
