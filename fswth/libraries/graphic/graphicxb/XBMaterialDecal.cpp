#include "fswth/fwd.h"

#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/unported.h"

namespace fswth {

static ZeroRenderState g_DecalStates_Translucent[4] = {
    ZeroRenderState(ZERO_RENDERSTATE_ALPHATESTENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_SPECULARENABLE, 1),
    ZeroRenderState(ZERO_RENDERSTATE_ZBIAS, 2), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};

void XBDecalMaterial::Create(const ZeroMaterialDesc &Desc2) {
    ZeroMaterialDesc desc(Desc2);
    desc.attrib.flags |= 0x90;
    ZeroMaterial::Create(desc);
    const bool third = (desc.attribFlags & 0xa0) == 0xa0;
    ZeroStateGroup *states = ZeroStateGroup::Create(desc.attrib.flags, g_DecalStates_Translucent,
            desc.attrib.type == MTL_TYPE_DECAL_CLAMP ? g_TexStatesClamp : g_TexStatesWrap, g_TexStatesWrap,
            third ? g_TexStatesWrap : g_TexStatesClamp, g_TexStatesClamp);
    XBMaterial::Setup(states, true, false, true);
    // The level's layer of the decal comes before all else
    XBStateSort &prio = _Prio.State;
    prio.Prio4 = prio.Prio3 & 0x3f;
    prio.Prio3 = prio.Prio2;
    prio.Prio2 = prio.Prio1;
    prio.Prio1 = _Attrib.data;
    _dwFlags |= 2;
}

}  // namespace fswth
