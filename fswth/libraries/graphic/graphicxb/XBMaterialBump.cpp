#include "fswth/fwd.h"

#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/unported.h"

namespace fswth {

static ZeroRenderState g_RenderStates[2] = {ZeroRenderState(ZERO_RENDERSTATE_SPECULARENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroStateGroup *g_pStates;

// The normal map goes behind the textures: the levels name it second
void XBBumpMaterial::Create(const ZeroMaterialDesc &Desc2) {
    if (!g_pStates)
        g_pStates = ZeroStateGroup::Create(0, g_RenderStates, g_TexStatesWrap, g_TexStatesWrap, g_TexStatesWrap,
                g_TexStatesWrap);
    ZeroMaterialDesc desc(Desc2);
    ZeroSurface *second = desc.pTextures[1], *fourth = desc.pTextures[3];
    if (!(desc.attribFlags & 0x20)) {
        if (desc.pTextures[2])
            desc.pTextures[1] = desc.pTextures[2];
        desc.pTextures[3] = second;
    } else {
        desc.pTextures[3] = desc.pTextures[2];
        desc.pTextures[2] = second;
        if (fourth)
            desc.pTextures[1] = fourth;
    }
    ZeroMaterial::Create(desc);
    XBMaterial::Setup(g_pStates, false, false, false);
}

}  // namespace fswth
