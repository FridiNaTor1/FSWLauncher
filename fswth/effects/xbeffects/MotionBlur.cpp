#include "fswth/effects/xbeffects/MotionBlur.h"

#include <algorithm>

#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/unported.h"

namespace fswth {

[[maybe_unused]] static ZeroRenderState g_RenderStates[2] = {ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_END, 0)};

XBMotionBlur::XBMotionBlur()
    : _pMtl(nullptr), _pTexture(nullptr), _pTexGroup(nullptr), _pBackbuffer(nullptr), _bEnabled(false), _Timer(0.0f),
      _Duration(0.1f), _SrcAlpha(1.0f), _DstAlpha(1.0f), _Alpha(1.0f) {}

XBMotionBlur::~XBMotionBlur() {}  // nothing makes what it gave back: Init has no caller

void XBMotionBlur::Start(float FadeTime) {
    _bEnabled = true;
    _Duration = std::max(FadeTime, 0.001f);
    _Timer = 0.0f;
    _SrcAlpha = _Alpha;
    _DstAlpha = 0.5f;
}

void XBMotionBlur::Stop(float FadeTime) {
    _bEnabled = false;
    _Duration = std::max(FadeTime, 0.001f);
    _Timer = 0.0f;
    _SrcAlpha = _Alpha;
    _DstAlpha = 1.0f;
}

XBMotionBlur &XBMotionBlur::Get() {
    static XBMotionBlur me;
    return me;
}

void XBMotionBlur::Render(ZeroCamera *pCamera, float dt) {
    UNPORTED("XBMotionBlur::Render");  // no caller in the original
}

void XBMotionBlur::Init() {
    UNPORTED("XBMotionBlur::Init");  // inlined
}

}  // namespace fswth
