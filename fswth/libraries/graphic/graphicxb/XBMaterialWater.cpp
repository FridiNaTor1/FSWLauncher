#include "fswth/libraries/graphic/graphicxb/XBMaterialWater.h"

#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBShaderFactory.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/graphic/graphicxb/XBWaterManager.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/unported.h"

namespace fswth {

static ZeroRenderState g__waterRStates[2] = {ZeroRenderState(ZERO_RENDERSTATE_SPECULARENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
ZeroStateGroup *g__lpDefaultWaterStates;

XBWaterEnvironment::XBWaterEnvironment() {
    UNPORTED("XBWaterEnvironment::XBWaterEnvironment");  // no caller in the original
}

XBWaterEnvironment &XBWaterEnvironment::Get() {
    static XBWaterEnvironment unique;
    return unique;
}

void XBWaterEnvironment::update() {
    UNPORTED("XBWaterEnvironment::update");  // no caller in the original
}

void XBWaterEnvironment::init() {
    UNPORTED("XBWaterEnvironment::init");  // no caller in the original
}

void XBWaterEnvironment::commit() {
    UNPORTED("XBWaterEnvironment::commit");  // no caller in the original
}

void XBWaterMaterial::Create(const ZeroMaterialDesc &Desc) {
    ZeroMaterial::Create(Desc);
    if (!g__lpDefaultWaterStates)
        g__lpDefaultWaterStates = ZeroStateGroup::Create(8, g__waterRStates, g_TexStatesWrap, g_TexStatesClamp,
                g_TexStatesWrap, g_TexStatesClamp);
    // XBWaterManager::patchElements gives it its textures
    SetTexGroup(ZeroTexGroup::Create(nullptr, nullptr, nullptr, nullptr));
    XBMaterial::Setup(g__lpDefaultWaterStates, false, false, false);
    _dwFlags = 4;
    XBWaterManager::Get().addMaterial(this);
}

void XBWaterMaterial::Render(const ZeroRenderDescriptor &Desc) {
    XBVideo *video = XBVideo::GetVideo();
    XBWaterManager &manager = XBWaterManager::Get();
    XBWaterElement *element = manager.findElement(this);
    manager.commitElement(element);
    const uint32_t flags = element->parms.dwFlags;
    const bool solid = (flags & 1) != 0, blend = !solid && (flags & 0x14) == 4;
    if (!solid)
        video->OverrideState(ZERO_RENDERSTATE_COLORWRITEENABLE, 0x10101);
    if (solid || blend)
        video->OverrideState(ZERO_RENDERSTATE_ALPHABLENDENABLE, blend ? 1 : 0);
    video->Draw(Desc);
    if (solid || blend)
        video->ClearOverride(ZERO_RENDERSTATE_ALPHABLENDENABLE);
    if (!solid)
        video->ClearOverride(ZERO_RENDERSTATE_COLORWRITEENABLE);
}

XBWaterEnvironment::~XBWaterEnvironment() {
    UNPORTED("XBWaterEnvironment::~XBWaterEnvironment");  // no caller in the original
}

}  // namespace fswth
