#include "fswth/effects/CFogOfWar.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/libraries/zero/ZeroVideo.h"

namespace fswth {

[[maybe_unused]] static ZeroRenderState g_lpFOWRSVolumeBF[13] = {ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_ZFUNC, 515),
        ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 2305),
        ZeroRenderState(ZERO_RENDERSTATE_STENCILENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_STENCILFUNC, 519),
        ZeroRenderState(ZERO_RENDERSTATE_STENCILREF, 0), ZeroRenderState(ZERO_RENDERSTATE_STENCILPASS, 7680),
        ZeroRenderState(ZERO_RENDERSTATE_STENCILFAIL, 7680), ZeroRenderState(ZERO_RENDERSTATE_STENCILZFAIL, 7682),
        ZeroRenderState(ZERO_RENDERSTATE_COLORWRITEENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
[[maybe_unused]] static ZeroRenderState g_lpFOWRSVolumeFF[13] = {ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_ZFUNC, 515),
        ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 2304),
        ZeroRenderState(ZERO_RENDERSTATE_STENCILENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_STENCILFUNC, 519),
        ZeroRenderState(ZERO_RENDERSTATE_STENCILREF, 0), ZeroRenderState(ZERO_RENDERSTATE_STENCILPASS, 7680),
        ZeroRenderState(ZERO_RENDERSTATE_STENCILFAIL, 7680), ZeroRenderState(ZERO_RENDERSTATE_STENCILZFAIL, 7683),
        ZeroRenderState(ZERO_RENDERSTATE_COLORWRITEENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
ZeroRenderState g_lpFOWRSEnemyBoundsBF[4] = {ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 2304),
        ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
ZeroRenderState g_lpFOWRSEnemyBoundsFF[4] = {ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 2305),
        ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
ZeroRenderState g_lpFOWRSOverlayColorPass[5] = {ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
ZeroRenderState g_lpFOWRSOverlayFillPass[5] = {ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
ZeroRenderState g_lpFOWRSOverlayBlurPass[9] = {ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_SRCBLEND, 1),
        ZeroRenderState(ZERO_RENDERSTATE_DESTBLEND, 32769), ZeroRenderState(ZERO_RENDERSTATE_BLENDOP, 32774),
        ZeroRenderState(ZERO_RENDERSTATE_BLENDCOLOR, 2139062143), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
ZeroRenderState g_lpFOWRSOverlayFinalPass[13] = {ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_SRCBLEND, 770),
        ZeroRenderState(ZERO_RENDERSTATE_DESTBLEND, 771), ZeroRenderState(ZERO_RENDERSTATE_STENCILENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_STENCILFUNC, 514), ZeroRenderState(ZERO_RENDERSTATE_STENCILREF, 0),
        ZeroRenderState(ZERO_RENDERSTATE_STENCILPASS, 7680), ZeroRenderState(ZERO_RENDERSTATE_STENCILFAIL, 7680),
        ZeroRenderState(ZERO_RENDERSTATE_STENCILZFAIL, 7680), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
ZeroTextureStage g_lpFOWTSBlur[5] = {ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 3),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 3), ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};

CFogOfWar &CFogOfWar::Get() {
    static CFogOfWar fow;
    return fow;
}

// The original leaves everything as the zeros of a static object
CFogOfWar::CFogOfWar()
    : _bEnable(false), _bOkToRun(false), _bRenderLine(false), _fInputIdle(0.0f), _dwMode(0), _scale(0.0f),
            _lpScratchColor(nullptr), _tick(0.0f),
      _pCurrCore(nullptr), _dwBlurAmount(0), _dwOverrides(0) {}

CFogOfWar::~CFogOfWar() = default;

bool CFogOfWar::initAll() {
    _bOkToRun = false;
    return false;
}

bool CFogOfWar::canRun() {
    return _bEnable && _bOkToRun && g_bAIFogOfWar;
}

void CFogOfWar::setCore(CCore *pCore) {
    _pCurrCore = pCore;
}

bool CFogOfWar::initShaders() {
    return true;
}

bool CFogOfWar::initDescriptors() {
    return true;
}

bool CFogOfWar::initMaterials() {
    return true;
}

bool CFogOfWar::initSurfaces() {
    return true;
}

bool CFogOfWar::updateVolumes() {
    return true;
}

bool CFogOfWar::Update(float t) {
    _tick = t;
    _fInputIdle += t;
    return true;
}

void CFogOfWar::Render(ZeroCamera *lpCamera) {}

bool CFogOfWar::renderVolumes() {
    return false;
}

bool CFogOfWar::scaleLight(const ZeroVector3 &PosIn, const ZeroColorValue &ColorIn, ZeroColorValue &ColorOut) {
    ColorOut.r = ColorIn.r;
    ColorOut.g = ColorIn.g;
    ColorOut.b = ColorIn.b;
    ColorOut.a = ColorIn.a;
    return true;
}

void CFogOfWar::setEffectColor(const ZeroColorValue &color) {
    _effectColor.r = color.r;
    _effectColor.g = color.g;
    _effectColor.b = color.b;
    _effectColor.a = color.a;
}

void CFogOfWar::setBlurAmount(unsigned int dwBlurAmount) {
    _dwBlurAmount = dwBlurAmount;
}

void CFogOfWar::setAlphaTweak(float alpha) {
    _effectColor.a = alpha;
}

unsigned int CFogOfWar::calcBlurAmount(float cer) {
    static const unsigned int blurs[11] = {4, 4, 3, 3, 2, 2, 1, 1, 0, 0, 0};
    return _dwBlurAmount = blurs[static_cast<int>(cer * 10.0f)];
}

void CFogOfWar::enable(bool bEnable) {}

void CFogOfWar::renderLine(bool bLine) {
    _bRenderLine = bLine;  // inlined
}

ZeroSurface *CFogOfWar::getScratchColor() {
    return _lpScratchColor;  // inlined
}

float CFogOfWar::getFOWScale() {
    return _scale;  // inlined
}

void CFogOfWar::resetInputIdle() {
    _fInputIdle = 0.0f;  // inlined
}

void CFogOfWar::setOverride(unsigned int dwFlags) {
    _dwOverrides |= dwFlags;  // inlined
}

void CFogOfWar::clearOverride(unsigned int dwFlags) {
    _dwOverrides &= ~dwFlags;  // inlined
}

bool CFogOfWar::checkOverride(unsigned int dwFlags) {
    return (_dwOverrides & dwFlags) != 0;  // inlined
}

unsigned int CFogOfWar::getBlurAmount() {
    return _dwBlurAmount;  // inlined
}

ZeroColorValue *CFogOfWar::getEffectColor() {
    return &_effectColor;  // inlined
}

float CFogOfWar::getAlphaTweak() {
    return _effectColor.a;  // inlined
}

void CFogOfWar::Cleanup() {}

void CFogOfWar::renderOverlay() {}

void CFogOfWar::blur(uint32_t dwNumPasses) {}

void CFogOfWar::updateDescriptors() {}

void CFogOfWar::buildPlayerView() {}

void CFogOfWar::buildPlayerBounds() {}

}  // namespace fswth
