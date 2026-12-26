#include "fswth/fwd.h"

#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBShaderFactory.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/unported.h"

namespace fswth {

static ZeroRenderState g_BlurStates[6] = {ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_LIGHTING, 0), ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroStateGroup *g_pStates;

void XBBlurMaterial::Create(const ZeroMaterialDesc &Desc) {
    XBCustomMaterial::Create(Desc);  // inlined
    _Power = 1.0f;
    AttachShader(s_pShader[_dwFlags & 1], 0);
    _dwFlags |= static_cast<uint32_t>(Desc.attrib.data) << 8 | 4;
    SetStateGroup(g_pStates);
}

ZeroUnknown *XBBlurMaterial::CreateClone() {
    return new XBBlurMaterial(*this);
}

void XBBlurMaterial::Render(const ZeroRenderDescriptor &Desc) {
    XBVideo *video = XBVideo::GetVideo();
    if (_dwFlags & 0x100) {
        const float grey = _Power * 0.33333334f;
        const ZeroVector4 scale(grey, grey, grey, 1.0f);
        video->SetPixelConstant(2, &scale, 1);
    } else {
        const ZeroVector4 mask1(0.0f, 0.0f, 0.79f, 1.0f), mask2(0.0f, 0.0f, 0.45f, 0.0f);
        video->SetPixelConstant(0, &mask1, 1);
        video->SetPixelConstant(1, &mask2, 1);
    }
    video->Draw(Desc);
}

bool XBBlurMaterial::ValidateFormat(unsigned int nZeroFormat) {
    return nZeroFormat == 0;
}

void XBBlurMaterial::InitAll() {
    XBShaderFactory &factory = XBShaderFactory::Get();
    s_pShader[0] = factory.CreateShader(VSH_BLUR, PSH_BLUR, 0x60000000);
    s_pShader[1] = factory.CreateShader(VSH_POLYBLUR, PSH_POLYBLUR, 0x60000000);
    g_pStates = ZeroStateGroup::Create(8, g_BlurStates, g_TexStatesClamp, g_TexStatesClamp, g_TexStatesClamp,
            g_TexStatesClamp);
}

}  // namespace fswth
