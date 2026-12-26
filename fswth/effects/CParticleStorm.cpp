#include "fswth/effects/CParticleStorm.h"

#include <cmath>

#include "fswth/effects/FScope.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/unported.h"

namespace fswth {

[[maybe_unused]] static ZeroRenderState g__rs[5] = {ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0), ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
[[maybe_unused]] static ZeroTextureStage g__tsVol[6] = {ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 1),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSW, 1),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
[[maybe_unused]] static ZeroTextureStage g__tsBB[5] = {ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 3),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 3), ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 1),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
[[maybe_unused]] static float *g__perlin;
[[maybe_unused]] static Sphere_t *g__spheres;

[[maybe_unused]] static uint32_t PS__GETQUAD(ZeroVector3 &vec) {
    UNPORTED_RETURN("PS__GETQUAD", uint32_t);  // no caller in the original
}

CParticleStorm &CParticleStorm::Get() {
    static CParticleStorm unique;
    return unique;
}

CParticleStorm::CParticleStorm() {
    preInit();
}

CParticleStorm::~CParticleStorm() = default;

void CParticleStorm::preInit() {
    _tick = 0.0f;
    _bEnable = _bOnce = false;
    _lastPos = _lastDir = _volPos = ZeroVector3(0.0f, 0.0f, 0.0f);
    _lastTheta = 0.0f;
    _dwLastQuad = 0;
    _lpNoiseMap = nullptr;
    _lpDesc = nullptr;
    _lpShaders[0] = nullptr;
    _pMtl = nullptr;
    _lpRTDepth = _lpRTBackBuffer = nullptr;
    setDefaults();
}

void CParticleStorm::setDefaults() {
    _depthScale = ZeroColorValue(0.0f, 0.6f, 0.8f, 1.0f);
    _defaultDepthShift = 0.12f;
    _defaultDensityScale = 0.25f;
    _color[0] = ZeroColorValue(0.5382353f, 0.32352942f, 0.11176471f, 1.0f);
    _color[1] = ZeroColorValue(0.0f, 0.0f, 0.19607843f, 1.0f);
    _verticalShift = 48;
    setVelocity(0.45f, -0.15f, 0.09f);
    _minDepthShift = 0.1f;
    _maxDepthShift = 0.65f;
    _minDensityScale = 0.2f;
    _maxDensityScale = 0.4f;
    _depthAnimPeriod = 20.0f;
    _shiftAnimPeriod = 16.0f;
    _bAnimDepth = _bAnimDensity = false;
}

// All levels of the shipped game have enable(0) in their sky file: the storm's noise and its drawing are not ported.
void CParticleStorm::enable(bool bEnable) {
    _bEnable = bEnable && init();
}

bool CParticleStorm::init() {
    UNPORTED_RETURN("CParticleStorm::init", bool);  // no level switches the storm on
}

bool CParticleStorm::initShaders() {
    UNPORTED_RETURN("CParticleStorm::initShaders", bool);  // no level switches the storm on
}

bool CParticleStorm::initSurfaces() {
    UNPORTED_RETURN("CParticleStorm::initSurfaces", bool);  // no caller in the original
}

bool CParticleStorm::initMaterials() {
    UNPORTED_RETURN("CParticleStorm::initMaterials", bool);  // no level switches the storm on
}

Sphere_t *CParticleStorm::getSphere(uint32_t dwIndex) {
    UNPORTED_RETURN("CParticleStorm::getSphere", Sphere_t *);  // no caller in the original
}

void CParticleStorm::destroySpheres() {
    UNPORTED("CParticleStorm::destroySpheres");  // no caller in the original
}

void CParticleStorm::buildSpheres() {
    UNPORTED("CParticleStorm::buildSpheres");  // no level switches the storm on
}

void CParticleStorm::destroyPerlin() {
    UNPORTED("CParticleStorm::destroyPerlin");  // no caller in the original
}

void CParticleStorm::buildPerlin() {
    UNPORTED("CParticleStorm::buildPerlin");  // no level switches the storm on
}

float CParticleStorm::scurve(float x) {
    UNPORTED_RETURN("CParticleStorm::scurve", float);  // no caller in the original
}

float CParticleStorm::weight(float s, int i) {
    UNPORTED_RETURN("CParticleStorm::weight", float);  // no level switches the storm on
}

float CParticleStorm::hash3d(int x, int y, int z) {
    UNPORTED_RETURN("CParticleStorm::hash3d", float);  // no caller in the original
}

float CParticleStorm::noise(float x, float y, float z) {
    UNPORTED_RETURN("CParticleStorm::noise", float);  // no level switches the storm on
}

float CParticleStorm::sample(unsigned char *lpBits, float x, float y, float z) {
    UNPORTED_RETURN("CParticleStorm::sample", float);  // no caller in the original
}

void CParticleStorm::smooth(unsigned char *lpBase, uint32_t dwNumPasses) {
    UNPORTED("CParticleStorm::smooth");  // no level switches the storm on
}

void CParticleStorm::clearNoiseMap(unsigned char val) {
    UNPORTED("CParticleStorm::clearNoiseMap");  // no caller in the original
}

bool CParticleStorm::buildNoiseMap() {
    UNPORTED_RETURN("CParticleStorm::buildNoiseMap", bool);  // no level switches the storm on
}

bool CParticleStorm::Update(float t) {
    _tick = t;
    updateDensity();
    updateDepth();
    return true;
}

// Between the least and the middle, up and down
static bool Swing(float &fTime, float fPeriod, float fMin, float fMax, float &fValue) {
    if (fPeriod < 0.0001f)
        return false;
    if (fTime > fPeriod)
        fTime -= fPeriod;
    fValue = (fMax - fMin) * 0.5f * std::sin(fTime / fPeriod * 6.283192f) + fMin;
    return true;
}

void CParticleStorm::updateDensity() {
    static float t;
    float value = _defaultDensityScale;
    if (_bAnimDensity) {
        t += _tick;
        if (!Swing(t, _shiftAnimPeriod, _minDensityScale, _maxDensityScale, value))
            return;
    }
    _shiftScale.a = value;
}

void CParticleStorm::updateDepth() {
    static float t;
    if (_bAnimDepth) {
        t += _tick;
        if (!Swing(t, _depthAnimPeriod, _minDepthShift, _maxDepthShift, _defaultDepthShift))
            return;
    }
    _shiftScale.b = _defaultDepthShift;
}

void CParticleStorm::Render(ZeroCamera *lpCamera) {
    if (!_bEnable)
        return;
    UNPORTED("CParticleStorm::Render");  // no level switches the storm on
}

void ProcessParticleStormInfo(FScope *fScope) {
    CParticleStorm &storm = CParticleStorm::Get();
    const auto number = [fScope] { return fScope->NextArgFloat(); };
    const auto colour = [fScope] {
        float c[4];
        for (float &value : c)
            value = static_cast<float>(fScope->NextArgInteger()) / 255.0f;
        return ZeroColorValue(c[0], c[1], c[2], c[3]);
    };
    const auto bounds = [&number](float &least, float &most) {
        const float a = number(), b = number();
        if (a <= b)
            least = a, most = b;
    };
    switch (fScope->nameCrc.crc) {
    case CRC("enable").crc: storm.enable(fScope->NextArgInteger() != 0); break;
    case CRC("depthScale").crc: {
        const float r = number(), g = number(), b = number();
        storm._depthScale = ZeroColorValue(r, g, b, number());
        break;
    }
    case CRC("depthShift").crc: storm._defaultDepthShift = number(); break;
    case CRC("densityScale").crc: storm._defaultDensityScale = number(); break;
    case CRC("verticalShift").crc: storm._verticalShift = static_cast<unsigned char>(fScope->NextArgInteger()); break;
    case CRC("color0").crc: storm._color[0] = colour(); break;
    case CRC("color1").crc: storm._color[1] = colour(); break;
    case CRC("velocity").crc: {
        const float x = number(), y = number();
        storm.setVelocity(x, y, number());
        break;
    }
    case CRC("depthBounds").crc: bounds(storm._minDepthShift, storm._maxDepthShift); break;
    case CRC("densityBounds").crc: bounds(storm._minDensityScale, storm._maxDensityScale); break;
    case CRC("depthAnimPeriod").crc: storm._depthAnimPeriod = number(); break;
    case CRC("densityAnimPeriod").crc: storm._shiftAnimPeriod = number(); break;
    case CRC("animDepth").crc: storm._bAnimDepth = fScope->NextArgInteger() != 0; break;
    case CRC("animDensity").crc: storm._bAnimDensity = fScope->NextArgInteger() != 0; break;
    }
}

void SaveParticleStormInfo(ZeroFile &file) {
    UNPORTED("SaveParticleStormInfo");  // no caller in the original
}

bool CParticleStorm::isEnabled() {
    return _bEnable;  // inlined
}

void CParticleStorm::setColor0(float r, float g, float b, float a) {
    _color[0] = ZeroColorValue(r, g, b, a);  // inlined
}

void CParticleStorm::setColor1(float r, float g, float b, float a) {
    _color[1] = ZeroColorValue(r, g, b, a);  // inlined
}

void CParticleStorm::setDepthScale(float r, float g, float b, float a) {
    _depthScale = ZeroColorValue(r, g, b, a);  // inlined
}

void CParticleStorm::setDepthShift(float value) {
    _defaultDepthShift = value;  // inlined
}

void CParticleStorm::setMinDepthShift(float value) {
    _minDepthShift = value;  // inlined
}

void CParticleStorm::setMaxDepthShift(float value) {
    _maxDepthShift = value;  // inlined
}

void CParticleStorm::setDefaultDepthShift(float value) {
    _defaultDepthShift = value;  // inlined
}

void CParticleStorm::setDepthAnimPeriod(float value) {
    _depthAnimPeriod = value;  // inlined
}

void CParticleStorm::setDensityScale(float value) {
    _defaultDensityScale = value;  // inlined
}

void CParticleStorm::setDefaultDensityScale(float value) {
    _defaultDensityScale = value;  // inlined
}

void CParticleStorm::setMinDensityScale(float value) {
    _minDensityScale = value;  // inlined
}

void CParticleStorm::setMaxDensityScale(float value) {
    _maxDensityScale = value;  // inlined
}

void CParticleStorm::setDensityAnimPeriod(float value) {
    _shiftAnimPeriod = value;  // inlined
}

void CParticleStorm::setVerticalShift(unsigned char value) {
    _verticalShift = value;  // inlined
}

void CParticleStorm::enableDepthAnim(bool value) {
    _bAnimDepth = value;  // inlined
}

void CParticleStorm::enableDensityAnim(bool value) {
    _bAnimDensity = value;  // inlined
}

float CParticleStorm::getVelocityX() {
    return _velocity.x;  // inlined
}

float CParticleStorm::getVelocityY() {
    return _velocity.y;  // inlined
}

float CParticleStorm::getVelocityZ() {
    return _velocity.z;  // inlined
}

ZeroColorValue *CParticleStorm::getColor0() {
    return &_color[0];  // inlined
}

ZeroColorValue *CParticleStorm::getColor1() {
    return &_color[1];  // inlined
}

ZeroColorValue *CParticleStorm::getDepthScale() {
    return &_depthScale;  // inlined
}

float CParticleStorm::getDepthShift() {
    return _defaultDepthShift;  // inlined
}

float CParticleStorm::getMinDepthShift() {
    return _minDepthShift;  // inlined
}

float CParticleStorm::getMaxDepthShift() {
    return _maxDepthShift;  // inlined
}

float CParticleStorm::getDefaultDepthShift() {
    return _defaultDepthShift;  // inlined
}

float CParticleStorm::getDepthAnimPeriod() {
    return _depthAnimPeriod;  // inlined
}

float CParticleStorm::getDensityScale() {
    return _defaultDensityScale;  // inlined
}

float CParticleStorm::getMinDensityScale() {
    return _minDensityScale;  // inlined
}

float CParticleStorm::getMaxDensityScale() {
    return _maxDensityScale;  // inlined
}

float CParticleStorm::getDefaultDensityScale() {
    return _defaultDensityScale;  // inlined
}

float CParticleStorm::getDensityAnimPeriod() {
    return _shiftAnimPeriod;  // inlined
}

unsigned char CParticleStorm::getVerticalShift() {
    return _verticalShift;  // inlined
}

bool CParticleStorm::isDepthAnimEnabled() {
    return _bAnimDepth;  // inlined
}

bool CParticleStorm::isDensityAnimEnabled() {
    return _bAnimDensity;  // inlined
}

void CParticleStorm::shade(unsigned char *lpBase) {}

ZeroColorValue *CParticleStorm::getShiftScale() {
    return &_shiftScale;  // inlined
}

void CParticleStorm::setNoiseMap(ZeroSurface *) {
    UNPORTED("CParticleStorm::setNoiseMap");  // inlined
}

Sphere_t::Sphere_t(float *, float) {
    UNPORTED("Sphere_t::Sphere_t");  // inlined
}

Sphere_t::Sphere_t(float, float, float, float) {
    UNPORTED("Sphere_t::Sphere_t");  // inlined
}

Sphere_t::Sphere_t() {
    UNPORTED("Sphere_t::Sphere_t");  // no level switches the storm on
}

void CParticleStorm::setVelocity(float x, float y, float z) {
    _velocity.Set(x, y, z);
    _normVelocity = _velocity;
    _normVelocity.Normalize();
}

}  // namespace fswth
