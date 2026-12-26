#include "fswth/fwd.h"

#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroVector4.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/unported.h"

namespace fswth {


void XBAnimatedMaterial::Create(const ZeroMaterialDesc &Desc2) {
    _dwFlags = 4;
    ZeroMaterialDesc desc(Desc2);
    const bool alpha = (desc.attrib.flags & MTL_FLAG_TRANSLUCENT) != 0;
    const bool decal = desc.attrib.type == MTL_TYPE_ANIMATED_DECAL;
    ZeroStateGroup *states = nullptr;
    if (decal || desc.attrib.type == MTL_TYPE_ANIMATED) {
        desc.attrib.flags = static_cast<unsigned char>(
                alpha ? desc.attrib.flags | MTL_FLAG_DISABLEZWRITE : desc.attrib.flags & ~MTL_FLAG_DISABLEZWRITE);
        states = decal ? (alpha ? s_pAlphaDecal : s_pSolidDecal) : (alpha ? s_pAlpha : s_pSolid);
    }
    ZeroMaterial::Create(desc);
    // The four groups are never made in the original: no level has a material of these types
    XBMaterial::Setup(states ? states : g_pDefaultStates, alpha, false, decal);
}

// The pictures of the animation are side by side in the texture, "arg" of them
void XBAnimatedMaterial::Render(const ZeroRenderDescriptor &Desc) {
    XBVideo *video = XBVideo::GetVideo();
    const uint32_t speed = static_cast<uint32_t>(_Attrib.data) * _Attrib.data, frames = _Attrib.arg;
    const uint32_t frame = static_cast<uint32_t>(static_cast<float>(speed) * video->GetPictureTime() * 0.003921569f) % frames;
    video->SetScroll(0, ZeroVector4(static_cast<float>(frame) / static_cast<float>(frames), 0.0f, 0.0f, 0.0f));
    video->_State.SetStepped(true);
    video->Draw(Desc);
    video->_State.SetStepped(false);
}

}  // namespace fswth
