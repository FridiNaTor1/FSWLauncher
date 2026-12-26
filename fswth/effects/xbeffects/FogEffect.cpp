#include "fswth/effects/xbeffects/FogEffect.h"

#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/unported.h"

namespace fswth {

[[maybe_unused]] static ZeroRenderState g_RenderStates[2] = {ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_END, 0)};

XBFogEffect::XBFogEffect() {
    UNPORTED("XBFogEffect::XBFogEffect");  // no caller in the original
}

XBFogEffect::~XBFogEffect() {
    UNPORTED("XBFogEffect::~XBFogEffect");  // no caller in the original
}

void XBFogEffect::SetupLookup(XBSurface *pLookup) {
    UNPORTED("XBFogEffect::SetupLookup");  // no caller in the original
}

void XBFogEffect::Start(float FadeDuration) {
    UNPORTED("XBFogEffect::Start");  // nothing calls it, the class has no object
}

void XBFogEffect::Stop(float FadeDuration) {
    UNPORTED("XBFogEffect::Stop");  // no caller in the original
}

void XBFogEffect::Setup(float DstAlpha, float FadeDuration) {
    UNPORTED("XBFogEffect::Setup");  // no caller in the original
}

void XBFogEffect::Render(ZeroCamera *pCamera, float dt) {
    UNPORTED("XBFogEffect::Render");  // no caller in the original
}

XBFogEffect &XBFogEffect::Get() {
    static XBFogEffect me;
    return me;
}

}  // namespace fswth
