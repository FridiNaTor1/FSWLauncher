#include "fswth/fwd.h"

#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBShaderFactory.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/unported.h"

namespace fswth {

void XBDamageMaterial::Create(const ZeroMaterialDesc &Desc2) {
    _dwFlags = 4;
    ZeroMaterialDesc desc(Desc2);
    if ((desc.attrib.flags & 3) == MTL_FLAG_LIGHTING_RT)
        desc.pTextures[desc.nTextures++] = nullptr;  // the texture that normalises
    ZeroMaterial::Create(desc);
    XBMaterial::Setup(g_pDefaultStates, false, false, false);
}

void XBDamageMaterial::Render(const ZeroRenderDescriptor &Desc) {
    XBVideo::GetVideo()->Draw(Desc);
}

}  // namespace fswth
