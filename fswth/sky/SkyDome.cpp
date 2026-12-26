#include "fswth/sky/SkyDome.h"

#include "fswth/effects/FScope.h"
#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBShaderFactory.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroMesh.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroTypes.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/runtime/as_original.h"
#include "fswth/runtime/picture.h"
#include "fswth/runtime/unported.h"
#include "fswth/sky/ProcessConfig.h"
#include "fswth/sky/SkyInfo.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/sound/CSoundSource.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace fswth {

#include "fswth/libraries/graphic/graphicxb/shaders/zero_modes.h"

static const float SKY_DOME__QUADRANT_UBASE[4] = {0.0f, 0.25f, 0.5f, 0.75f};
static const float SKY_DOME__QUADRANT_USCALE = 0.25f;
// The corners of the three faces of an eighth of the dome, and its middle
static const ZeroVector3 g__refPoints[8] = {ZeroVector3(0.0f, 0.70710677f, 0.70710677f), ZeroVector3(0.0f, 1.0f, 0.0f),
        ZeroVector3(0.70710677f, 0.70710677f, 0.0f), ZeroVector3(1.0f, 0.0f, 0.0f),
                ZeroVector3(0.70710677f, 0.0f, 0.70710677f),
        ZeroVector3(0.0f, 0.0f, 1.0f), ZeroVector3(0.0f, 0.70710677f, 0.70710677f),
                ZeroVector3(0.57735026f, 0.57735026f, 0.57735026f)};
static ZeroRenderState g__renderStates[9] = {ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_SRCBLEND, 1), ZeroRenderState(ZERO_RENDERSTATE_DESTBLEND, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0), ZeroRenderState(ZERO_RENDERSTATE_LIGHTING, 0),
        ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroTextureStage g__surfaceStages0[8] = {
    ZeroTextureStage(ZERO_TEXTURESTAGE_TEXTURETRANSFORMFLAGS, 0),
    ZeroTextureStage(ZERO_TEXTURESTAGE_TEXCOORDINDEX, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 1),
    ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2),
    ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 0),
    ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
[[maybe_unused]] static ZeroTextureStage g__surfaceStages1[4] = {ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
[[maybe_unused]] static ZeroTextureStage g__defaultSurfaceStages[3] = {
    ZeroTextureStage(ZERO_TEXTURESTAGE_TEXCOORDINDEX, 0),
    ZeroTextureStage(ZERO_TEXTURESTAGE_TEXTURETRANSFORMFLAGS, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
[[maybe_unused]] static ZeroTextureStage g__texStatesBorderVol[8] = {ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU,
        4), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 4), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSW, 4),
        ZeroTextureStage(ZERO_TEXTURESTAGE_BORDERCOLOR, 8355711), ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
int domeLightIndex;
static const ZeroMatrix g__quadMatrix[4] = {
        ZeroMatrix(ZeroVector4(1.0f, 0.0f, 0.0f, 0.0f), ZeroVector4(0.0f, 1.0f, 0.0f, 0.0f),
                ZeroVector4(0.0f, 0.0f, 1.0f, 0.0f), ZeroVector4(0.0f, 0.0f, 0.0f, 1.0f)),
        ZeroMatrix(ZeroVector4(0.0f, 0.0f, 1.0f, 0.0f), ZeroVector4(0.0f, 1.0f, 0.0f, 0.0f),
                ZeroVector4(-1.0f, 0.0f, 0.0f, 0.0f), ZeroVector4(0.0f, 0.0f, 0.0f, 1.0f)),
        ZeroMatrix(ZeroVector4(-1.0f, 0.0f, 0.0f, 0.0f), ZeroVector4(0.0f, 1.0f, 0.0f, 0.0f),
                ZeroVector4(0.0f, 0.0f, -1.0f, 0.0f), ZeroVector4(0.0f, 0.0f, 0.0f, 1.0f)),
        ZeroMatrix(ZeroVector4(0.0f, 0.0f, -1.0f, 0.0f), ZeroVector4(0.0f, 1.0f, 0.0f, 0.0f),
                ZeroVector4(1.0f, 0.0f, 0.0f, 0.0f), ZeroVector4(0.0f, 0.0f, 0.0f, 1.0f))};

static const VertexProgram g__vertexProgram = {GPU_SHADER_ZERO, POSITION_OBJECT, {COLOUR_DIFFUSE, COLOUR_SCATTER},
        {SLOT_UV + 0, SLOT_RANGE + 0, SLOT_RANGE + 1, SLOT_RANGE + 2}, 3};
static const PixelProgram g__pixelProgram = {GPU_SHADER_ZERO, PIXEL_SKY_DOME, 0};

// The same with only so many of the three flashes, and for the alpha alone. Most of the time none of them is there
static const VertexProgram g__domePrograms[2][4] = {
        {{GPU_SHADER_ZERO, POSITION_OBJECT, {COLOUR_DIFFUSE, COLOUR_SCATTER}, {SLOT_UV + 0}, 0},
                {GPU_SHADER_ZERO, POSITION_OBJECT, {COLOUR_DIFFUSE, COLOUR_SCATTER}, {SLOT_UV + 0, SLOT_RANGE + 0}, 1},
                {GPU_SHADER_ZERO, POSITION_OBJECT, {COLOUR_DIFFUSE, COLOUR_SCATTER},
                        {SLOT_UV + 0, SLOT_RANGE + 0, SLOT_RANGE + 1}, 2}},
        {{GPU_SHADER_ZERO, POSITION_OBJECT, {COLOUR_NONE, COLOUR_NONE}, {SLOT_UV + 0}, 0},
                {GPU_SHADER_ZERO, POSITION_OBJECT, {COLOUR_NONE, COLOUR_NONE}, {SLOT_UV + 0, SLOT_RANGE + 0}, 1},
                {GPU_SHADER_ZERO, POSITION_OBJECT, {COLOUR_NONE, COLOUR_NONE},
                        {SLOT_UV + 0, SLOT_RANGE + 0, SLOT_RANGE + 1}, 2},
                {GPU_SHADER_ZERO, POSITION_OBJECT, {COLOUR_NONE, COLOUR_NONE},
                        {SLOT_UV + 0, SLOT_RANGE + 0, SLOT_RANGE + 1, SLOT_RANGE + 2}, 3}}};
static const PixelProgram g__domePixels[2] = {{GPU_SHADER_ZERO, PIXEL_SKY_DOME, 0}, {GPU_SHADER_ZERO, PIXEL_SKY_DOME, WITH_GLOW}};

// For the objects behind much air. The third point light is the second again: a slip in the original's programs
static constexpr uint8_t SCATTER_LIGHTS = 3 | LIGHTS_FROM_TWO;
static const VertexProgram g__sunScatterProgram = {GPU_SHADER_ZERO, POSITION_OBJECT, {COLOUR_NONE, COLOUR_SCATTER},
        {SLOT_UV + 0, SLOT_SCREEN, SLOT_NONE, SLOT_NONE}, 0};
static const VertexProgram g__bakedScatterProgram = {GPU_SHADER_ZERO, POSITION_OBJECT, {COLOUR_NONE, COLOUR_SCATTER},
        {SLOT_UV + 0, SLOT_LIGHT, SLOT_POINT_LIGHTS, SLOT_NONE}, SCATTER_LIGHTS};
static const VertexProgram g__lightmapScatterProgram = {GPU_SHADER_ZERO, POSITION_OBJECT, {COLOUR_NONE, COLOUR_SCATTER},
        {SLOT_UV + 0, SLOT_UV + 1, SLOT_POINT_LIGHTS, SLOT_NONE}, SCATTER_LIGHTS};
static const VertexProgram g__screenScatterProgram = {GPU_SHADER_ZERO, POSITION_OBJECT, {COLOUR_NONE, COLOUR_SCATTER},
        {SLOT_UV + 0, SLOT_SCREEN, SLOT_POINT_LIGHTS, SLOT_NONE}, SCATTER_LIGHTS};
static const PixelProgram g__sunScatterPixels = {GPU_SHADER_ZERO, PIXEL_SCATTERED, WITH_SUN};
static const PixelProgram g__bakedScatterPixels = {GPU_SHADER_ZERO, PIXEL_SCATTERED, WITH_BAKED};
static const PixelProgram g__scatterPixels = {GPU_SHADER_ZERO, PIXEL_SCATTERED, 0};
static const PixelProgram g__bakedOwnPixels = {GPU_SHADER_ZERO, PIXEL_SCATTERED, WITH_BAKED | WITH_AMBIENT};
static const PixelProgram g__lightmapOwnPixels = {GPU_SHADER_ZERO, PIXEL_SCATTERED, WITH_AMBIENT};

CSkyDomeEnvironment::CSkyDomeEnvironment()
    : _domeSize(4), _lpszTextureName(), _domeU(0.0f), _intensityScale(1.5f), _ambient{0.2f, 0.2f, 0.2f}, _lightInfo(),
      _lpObj(nullptr), _lpMesh(nullptr), _lpDesc(nullptr), _lpVertexShader(nullptr), _lpShader(nullptr),
      _lpMaterial(nullptr), _lpATM_T1_Sun(nullptr), _lpATM_T1_TL(nullptr), _lpATM_T1_VL(nullptr),
      _lpATM_T1_Sun_AT(nullptr), _lpATM_T1_TL_AT(nullptr), _lpATM_T1_VL_AT(nullptr), _lpATM_T1_VL_Own(nullptr),
      _lpATM_T1_TL_Own(nullptr), _lpDome(), _bFixedFunction(false),
      _scatterObjects(), _dwNumScatters(0), _mulRal(-20.0f), _mulMie(10.0f), _g(0.8f), _extScale(1.0f), _inScale(0.4f),
      _sunIntensity(0.55f), _sunColor(0.8154f, 0.12669f, 0.01512f, 1.0f), _sounds(), _dynLightsPool(),
      _realtimeLightsPool(), _currDynSet(), _dynLighting(), _dwDynLightsFlags(0), _dwLightsInPool(0),
      _dwRealtimeLightsInPool(0), _dynLightDelay(2.0f), _nLighting(0), _bDynLighting(false), _bBloomLights(true),
      _nLit(3) {
    cleanup();
    init();
}

CSkyDomeEnvironment::~CSkyDomeEnvironment() {
    cleanup();
}

void CSkyDomeEnvironment::cleanup() {
    if (_lpObj)
        _lpObj->Release();
    _lpObj = nullptr;
    std::fill(std::begin(_currDynSet), std::end(_currDynSet), _SkyDynLight_t());
    std::fill(std::begin(_dynLightsPool), std::end(_dynLightsPool), _SkyDynLight_t());
    std::fill(std::begin(_realtimeLightsPool), std::end(_realtimeLightsPool), _SkyDynLight_t());
    std::fill(std::begin(_scatterObjects), std::end(_scatterObjects), nullptr);
    _dwNumScatters = _dwLightsInPool = _dwRealtimeLightsInPool = 0;
    _lightInfo = _SkyLightInfo_t();
    for (_SkyLightSound_t &sound : _sounds)
        sound.delay = -1.0f;
    for (int i = 0; i < 3; i++) {
        _currDynSet[i].light._Pos.w = 1.0f;
        _dynLighting[i] = &_currDynSet[i].light;
    }
    _dynLighting[3] = nullptr;
    _bDynLighting = false;
    _dynLightDelay = 2.0f;
    _bBloomLights = true;
}

CSkyDomeEnvironment &CSkyDomeEnvironment::Get() {
    static CSkyDomeEnvironment unique;
    return unique;
}

void CSkyDomeEnvironment::init() {
    const auto create = [](const VertexProgram &vertex, const PixelProgram &pixel, uint32_t list = 0x60000000) {
        return XBShaderFactory::Get().CreateShader(VSH_CUSTOM, PSH_CUSTOM, new XBVertexShader(&vertex, 0), &pixel, list);
    };
    _lpATM_T1_Sun = create(g__sunScatterProgram, g__sunScatterPixels);
    _lpATM_T1_VL = create(g__bakedScatterProgram, g__bakedScatterPixels);
    _lpATM_T1_TL = create(g__lightmapScatterProgram, g__scatterPixels);
    _lpATM_T1_Sun_AT = create(g__sunScatterProgram, g__sunScatterPixels);
    _lpATM_T1_VL_AT = create(g__screenScatterProgram, g__scatterPixels);
    _lpATM_T1_TL_AT = create(g__screenScatterProgram, g__scatterPixels);
    _lpATM_T1_VL_Own = create(g__bakedScatterProgram, g__bakedOwnPixels, PORT_SHADERS);
    _lpATM_T1_TL_Own = create(g__lightmapScatterProgram, g__lightmapOwnPixels, PORT_SHADERS);
    for (int glow = 0; glow < 2; glow++)
        for (int lit = 0; lit < 4 - !glow; lit++)
            _lpDome[glow][lit] = create(g__domePrograms[glow][lit], g__domePixels[glow], PORT_SHADERS);
    updateScatterConstants();
}

int CSkyDomeEnvironment::getVertexCount() {
    return 12 * (_domeSize + 1) * (_domeSize + 1);
}

int CSkyDomeEnvironment::getIndexCount() {
    return 72 * _domeSize * _domeSize;
}

void CSkyDomeEnvironment::setTextureName(const char *lpszName) {
    const char *dot = std::strchr(lpszName, '.');
    std::snprintf(_lpszTextureName, sizeof(_lpszTextureName), "%.*s",
            static_cast<int>(dot ? dot - lpszName : std::strlen(lpszName)), lpszName);
}

void CSkyDomeEnvironment::addScatterObject(ZeroObject *lpObject) {
    if (_dwNumScatters != 0x80)
        _scatterObjects[_dwNumScatters++] = lpObject;
}

void CSkyDomeEnvironment::patchScatterObjects() {
    for (unsigned int i = 0; i < _dwNumScatters; i++)
        patchScatterObject(_scatterObjects[i]);
    updateScatterConstants();
}

void CSkyDomeEnvironment::patchScatterObject(ZeroObject *lpObject) {
    if (lpObject->GetMesh())
        patchScatterMesh(lpObject->GetMesh());
    for (ZeroObject *child = lpObject->GetChild(); child; child = child->GetSibling())
        patchScatterObject(child);
}

// The simple materials of a far away object are drawn later, with the scattered light, in the pass over the screen's
// copy
void CSkyDomeEnvironment::patchScatterMesh(ZeroMesh *lpMesh) {
    static constexpr uint32_t NOT_SIMPLE = 0x20 | 0x10000 | 0x80 | 0x6000 | 0x8000 | 8;
    ZeroMaterial *last = nullptr;
    for (short i = 0; i < lpMesh->_paMaterials.GetCount(); i++) {
        auto *material = static_cast<XBMaterial *>(lpMesh->_paMaterials[i]);
        if (!material || material == last)
            continue;
        const uint32_t bucket = material->GetBucket(), light = material->_Attrib.value & 3;
        const bool alphaTest = material->_AttribFlags & 0x200 || bucket == 5;
        // The rest of the mesh stays as it is, too
        if (material->_AttribFlags & NOT_SIMPLE || material->_Attrib.arg || (bucket != 0 && bucket != 1 && bucket != 5))
            return;
        material->OverrideBucket(bucket == 1 ? 0xd : 0xe);
        if (bucket == 0 && light == 3) {
            std::fill(std::begin(material->_pStateGroups), std::end(material->_pStateGroups),
                    material->_pStateGroups[0]);
            std::fill(std::begin(material->_pTexGroups), std::end(material->_pTexGroups), material->_pTexGroups[0]);
        }
        XBShader *shader = light == 2 ? (alphaTest ? _lpATM_T1_VL_AT : _lpATM_T1_VL)
                         : light == 3 ? (alphaTest ? _lpATM_T1_TL_AT : _lpATM_T1_TL)
                                      : (alphaTest ? _lpATM_T1_Sun_AT : _lpATM_T1_Sun);
        material->_ShaderGroup.setShaders(shader, shader, shader, shader, shader, GFXMODE_COLOR_FB);
        XBShader *own = !alphaTest || light < 2 ? shader : light == 2 ? _lpATM_T1_VL_Own : _lpATM_T1_TL_Own;
        material->_ShaderGroup.setShaders(own, own, own, own, own, GFXMODE_WHOLE);
        material->_pStateGroups[8] = material->_pStateGroups[0];
        material->_pTexGroups[8] = material->_pTexGroups[0];
        last = material;
    }
}

void CSkyDomeEnvironment::setSunIntensity(float intensity) {
    _sunIntensity = intensity;
    updateScatterConstants();
}

void CSkyDomeEnvironment::setSunColor(float r, float g, float b) {
    _sunColor.r = r;
    _sunColor.g = g;
    _sunColor.b = b;
    updateScatterConstants();
}

void CSkyDomeEnvironment::setRayleighMultiplier(float mul) {
    _mulRal = mul;
    updateScatterConstants();
}

void CSkyDomeEnvironment::setMieMultiplier(float mul) {
    _mulMie = mul;
    updateScatterConstants();
}

void CSkyDomeEnvironment::setGValue(float g) {
    _g = g;
    updateScatterConstants();
}

void CSkyDomeEnvironment::setExtinctionScale(float scale) {
    _extScale = scale;
    updateScatterConstants();
}

void CSkyDomeEnvironment::setInScatterScale(float scale) {
    _inScale = scale;
    updateScatterConstants();
}

void CSkyDomeEnvironment::updateScatterConstants() {
    // How much of red, green and blue a metre of air (Rayleigh) and dust (Mie) scatters, and into one direction
    static const ZeroVector4 rayleigh(0.00069713895f, 0.0011788902f, 0.002444547f, 0.0f);
    static const ZeroVector4 mie(0.005740598f, 0.007399687f, 0.010514312f, 0.0f);
    static const ZeroVector4 rayleighDash(4.1607414e-05f, 7.0359834e-05f, 0.00014589814f, 0.0f);
    static const ZeroVector4 mieDash(0.0013337876f, 0.0017344576f, 0.002497619f, 0.0f);
    for (int i = 0; i < 3; i++) {
        _betaRal[i] = rayleigh[i] * _mulRal;
        _betaRalDash[i] = rayleighDash[i] * _mulRal;
        _betaMie[i] = mie[i] * _mulMie;
        _betaMieDash[i] = mieDash[i] * _mulMie;
        _betaRM[i] = _betaRal[i] + _betaMie[i];
        _invBetaRM[i] = 1.0f / _betaRM[i];
    }
    _betaRal.w = _betaRalDash.w = _betaMie.w = _betaMieDash.w = _betaRM.w = _invBetaRM.w = 1.0f;
    _hg.Set(1.0f - _g * _g, _g + 1.0f, _g * 2.0f, 1.0f);
    _muls.Set(_extScale, _inScale, 0.0f, 1.0f);
    _sunValues.Set(_sunColor.r, _sunColor.g, _sunColor.b, _sunIntensity);
}

bool CSkyDomeEnvironment::reserveDynLight(ZeroColorValue &color, float range, float theta_degs, float phi_degs,
        float age, CRC soundCrc, float soundDelay) {
    if (_dwLightsInPool >= 32)
        return false;
    _SkyDynLight_t &light = _dynLightsPool[_dwLightsInPool++];
    light.bInUse = false;
    light.age = age;
    light.time = -0.01f;
    light.range = range;
    light.color = color;
    light.pos = ZeroVector3(std::sin(theta_degs * DEG2RAD), std::sin(phi_degs * DEG2RAD),
            std::cos(theta_degs * DEG2RAD));
    light.pos.Normalize();
    light.pos = light.pos * 1500.0f;
    light.soundCrc = soundCrc;
    light.soundDelay = soundDelay;
    return true;
}

bool CSkyDomeEnvironment::reserveRealtimeLight(ZeroColorValue &color, ZeroVector3 &pos, float range, float age,
        CRC soundCrc, float soundDelay) {
    if (_dwRealtimeLightsInPool >= 32)
        return false;
    _SkyDynLight_t &light = _realtimeLightsPool[_dwRealtimeLightsInPool++];
    light.bInUse = false;
    light.age = age;
    light.time = -0.01f;
    light.range = range;
    light.color = color;
    light.pos = pos;
    light.soundCrc = soundCrc;
    light.soundDelay = soundDelay;
    return true;
}

void CSkyDomeEnvironment::addSound(ZeroVector3 *lpPosition, float delay, CRC soundCRC) {
    if (delay < 0.0f)
        return;
    for (_SkyLightSound_t &sound : _sounds)
        if (sound.delay < 0.0f) {
            sound.delay = delay;
            sound.soundCRC = soundCRC;
            sound.position = *lpPosition;
            return;
        }
}

void CSkyDomeEnvironment::updateSounds() {
    const float step = picture::g_fStep;
    _SkyLightSound_t *due = nullptr;
    for (_SkyLightSound_t &sound : _sounds) {
        if (sound.delay < 0.0f)
            continue;
        sound.delay -= step;
        if (sound.delay < 0.0f) {
            due = &sound;
            break;
        }
    }
    if (!due)
        return;
    CSoundSource *source = CSoundEngine::_pInstance->GetTemp3DSource(due->position, SOUNDSOURCEPRIORITY_MEDIUM);
    if (due->soundCRC.NotEmpty()) {
        if (source->IsIdle())
            source->Update(0.0f);
        CSoundEngine::_pInstance->InternalPlay(source, due->soundCRC);
    }
    due->delay = -1.0f;
    for (_SkyLightSound_t &sound : _sounds)  // never two at once
        if (sound.delay >= 0.0f && sound.delay < 0.5f)
            sound.delay += 0.5f;
}

void CSkyDomeEnvironment::selectLights() {
    static float timer = 0.0f;
    timer -= picture::g_fStep;
    if (timer >= 0.0f)
        return;
    ZeroRandom &random = CRandomManager::Get().GetEffectsRand();
    for (int i = 0; i < 3; i++) {
        const uint32_t n = random.GetRand(_dwLightsInPool);
        const float wait = random.GetRandFloat();
        if (_currDynSet[i].bInUse)
            continue;
        _currDynSet[i] = _dynLightsPool[n];
        _currDynSet[i].bInUse = true;
        _currDynSet[i].time = -(wait + wait);
    }
    timer = _dynLightDelay * 0.25f * random.GetRandCentered() + _dynLightDelay;
    if (!_dwRealtimeLightsInPool)
        return;
    const float chance = random.GetRandFloat();
    uint32_t n[3];
    for (uint32_t &one : n)
        one = random.GetRand(_dwRealtimeLightsInPool);
    static const float chances[3] = {2.0f, 0.8f, 0.4f};
    for (uint32_t i = 0; i < 3; i++) {
        _SkyDynLight_t &light = _realtimeLightsPool[n[i]];
        if (_dwRealtimeLightsInPool <= i || chance >= chances[i] || light.bInUse)
            continue;
        CSceneLight *sceneLight = CSceneManager::Get().CreateLight(light.color, nullptr, light.pos, light.range,
                light.age);
        sceneLight->AffectDynamic(true);
        sceneLight->AffectStatic(true);
        // The place of the sound is that of the light on the dome, which these have not: the middle of the world
        ZeroVector3 place(light.light._Pos.x, light.light._Pos.y, light.light._Pos.z);
        if (light.soundCrc.NotEmpty())
            addSound(&place, light.soundDelay, light.soundCrc);
        light.bInUse = true;
    }
    for (uint32_t one : n)
        _realtimeLightsPool[one].bInUse = false;
}

void CSkyDomeEnvironment::updateLights() {
    ZeroVideo *video = ZeroVideo::GetVideo();
    const ZeroVector4 eye = video->GetCamera()->GetWorldMatrixFast().posit___;
    const float step = picture::g_fStep;
    const ZeroColorValue none(0.0f, 0.0f, 0.0f, 0.0f);
    if (!_bDynLighting) {
        for (int i = 0; i < 3; i++)
            _currDynSet[i].light._Color = none;
    } else {
        selectLights();
        for (int i = 0; i < 3; i++) {
            _SkyDynLight_t &set = _currDynSet[i];
            if (!set.bInUse)
                continue;
            const bool starts = set.time <= 0.0f && set.time + step > 0.0f;
            set.time += step;
            if (set.time > set.age) {
                set.bInUse = false;
                set.color = none;
                set.light._Color = none;
            } else if (set.time < 0.0f) {
                set.light._Color = none;
            } else {
                const float strength = std::cos(set.time / set.age * 1.5707964f);
                set.light._Pos = ZeroVector4(eye.x + set.pos.x, eye.y + set.pos.y, eye.z + set.pos.z,
                        strength * set.range);
                set.light._Color = set.color;
                set.light._Color.a = strength * (_bBloomLights ? 1.0f : 0.0f) * set.color.a;
                ZeroVector3 place(set.light._Pos.x, set.light._Pos.y, set.light._Pos.z);
                if (starts && set.soundCrc.NotEmpty())
                    addSound(&place, set.soundDelay, set.soundCrc);
            }
        }
        updateSounds();
    }
    // Those that are lit first: SkyDome::Submit has a program for so many
    const auto isLit = [](const _SkyDynLight_t &set) {
        const ZeroColorValue &c = set.light._Color;
        return c.r != 0.0f || c.g != 0.0f || c.b != 0.0f || c.a != 0.0f;
    };
    int n = 0;
    for (bool lit : {true, false}) {
        for (int i = 0; i < 3; i++)
            if (isLit(_currDynSet[i]) == lit)
                _dynLighting[n++] = &_currDynSet[i].light;
        if (lit)
            _nLit = n;
    }
    video->SubmitLighting(_dynLighting);
    _nLighting = video->_nLighting;
}

void CSkyDomeEnvironment::commitLights() {
    ZeroVideo::GetVideo()->SetLighting(_nLighting);
}

void CSkyDomeEnvironment::commitScatterConstants() {
    XBVideo *video = XBVideo::GetVideo();
    video->SetCustom(SCATTER_SUN, _sunValues);
    video->SetCustom(SCATTER_RAYLEIGH_DASH, _betaRalDash);
    video->SetCustom(SCATTER_MIE_DASH, _betaMieDash);
    video->SetCustom(SCATTER_SUM, _betaRM);
    video->SetCustom(SCATTER_INVERSE_SUM, _invBetaRM);
    video->SetCustom(SCATTER_PHASE, _hg);
    video->SetCustom(SCATTER_SCALE, _muls);
}

void SkyDome::Init() {
    CSkyDomeEnvironment::Get();
}

// The colour the dome's own lights give to a point of it; the alpha says how much of the texture they cover
static ZeroColor DomeColor(CSkyDomeEnvironment &sky, const ZeroVector3 &position) {
    const _SkyLightInfo_t &info = *sky.getLightInfo();
    ZeroVector3 sum(sky.getAmbient()[0], sky.getAmbient()[1], sky.getAmbient()[2]);
    for (const _SkyLight_t &light : info.lights) {
        const ZeroVector3 way = position - light.position;
        const float distance = std::sqrt(way.x * way.x + way.y * way.y + way.z * way.z);
        if (light.range <= 0.0f || distance >= light.range)
            continue;
        const float strength = std::pow(1.0f - distance / light.range, light.att1);
        sum = sum + ZeroVector3(light.color.r * strength, light.color.g * strength, light.color.b * strength);
    }
    const float alpha = (sum.x * 0.29f + sum.y * 0.65f + sum.z * 0.036f) * sky.getIntensityScale();
    const auto limit = [](float v) { return std::clamp(v, 0.0f, 1.0f); };
    return ZeroColor(ZeroColorValue(limit(sum.x), limit(sum.y), limit(sum.z), limit(alpha)));
}

static void FillDome(CSkyDomeEnvironment &sky) {
    ZeroVertexRecord record;
    if (!sky.getDescriptor()->Lock(0, record))
        return;
    const int size = sky.getDomeSize();
    const float step = 1.0f / static_cast<float>(size);
    const ZeroMatrix turn = YawMatrix(-sky.getDomeU() * 6.2831855f);
    unsigned short *index = record.indexArray;
    int base = 0;
    for (int quadrant = 0; quadrant < 4; quadrant++) {
        const ZeroMatrix matrix = g__quadMatrix[quadrant] * turn;
        for (int face = 0; face < 3; face++) {
            const ZeroVector3 *corner = &g__refPoints[2 * face], &middle = g__refPoints[7];
            for (int i = 0; i <= size; i++)
                for (int j = 0; j <= size; j++) {
                    ZeroVector3 v = j > i ? corner[0] * static_cast<float>(j - i) + corner[1] * static_cast<float>(i)
                            + middle * static_cast<float>(size - j)
                                          : corner[1] * static_cast<float>(j) + corner[2] * static_cast<float>(i - j)
                                                  + middle * static_cast<float>(size - i);
                    v = v * step;
                    const float around = std::atan2(v.z, v.x) / 1.5707964f, up = std::atan2(v.y,
                            std::sqrt(v.x * v.x + v.z * v.z)) / 1.5707964f;
                    const float texU = around * SKY_DOME__QUADRANT_USCALE + SKY_DOME__QUADRANT_UBASE[quadrant];
                    ZeroVector3 position = matrix.RotateVector(v);
                    position.Normalize();
                    record.AddVertexPosPreCompressed(static_cast<short>(position.x * 32767.0f),
                            static_cast<short>(position.y * 32767.0f), static_cast<short>(position.z * 32767.0f));
                    record.AddVertexColor(DomeColor(sky, position));
                    record.AddVertexUVCompressed(texU, 1.0f - up);
                }
            for (int i = 0; i < size; i++) {
                const int a = base + (i + 1) * (size + 1), b = base + i * (size + 1);
                for (int j = 0; j < size; j++)
                    for (int one : {a + j, b + j, a + 1 + j, a + 1 + j, b + j, b + 1 + j})
                        *index++ = static_cast<unsigned short>(one);
            }
            base += (size + 1) * (size + 1);
        }
    }
    sky.getDescriptor()->Unlock();
}

int SkyDome::Build() {
    CSkyDomeEnvironment &sky = CSkyDomeEnvironment::Get();
    ZeroVideo *video = ZeroVideo::GetVideo();
    ZeroSurface *texture = video->UseSurface(CRC(sky.getTextureName()));
    // The original has a volume with the fall-off of a light in the other three stages; the shader computes it
    auto *material = static_cast<XBCustomMaterial *>(
            video->CreateMaterial(ZeroMaterialDesc(CRC("dome"), AttribData(0x1208u), 0, &texture, 1)));
    if (texture)
        texture->Release();
    material->AttachShader(&g__vertexProgram, &g__pixelProgram, 0x1040010);
    material->SetStateGroup(ZeroStateGroup::Create(0x8, g__renderStates, g__surfaceStages0, nullptr, nullptr, nullptr));
    sky.setMaterial(material);
    sky._lpDome[0][3] = material->_ShaderGroup.getShader(GFXMODE_NORMAL, 0);
    auto *object = new ZeroObject;
    auto *mesh = new ZeroMesh;
    auto *desc = new ZeroRenderDescriptor;
    desc->format = 0x40010 | 0x1000100;
    desc->_Codec = 0x50001;
    desc->primitive = ZERO_PRIMITIVE_TRIANGLELIST;
    desc->vertexCount = static_cast<unsigned int>(sky.getVertexCount());
    desc->indexCount = sky.getIndexCount();
    sky.setDescriptor(desc);
    FillDome(sky);
    mesh->AttachPrimitive(material, desc);
    object->AttachMesh(mesh);
    material->Release();
    desc->Release();
    mesh->Release();
    sky.setMesh(mesh);
    if (sky.getObject())
        sky.getObject()->Release();
    sky.setObject(object);
    return 1;
}

void SkyDome::Close() {
    CSkyDomeEnvironment::Get().cleanup();
}

void SkyDome::Submit(ZeroCamera *lpCamera, bool bOnlyGlow) {
    CSkyDomeEnvironment &sky = CSkyDomeEnvironment::Get();
    XBVideo *video = XBVideo::GetVideo();
    ZeroMatrix local = GetIdentityMatrix();
    for (int i = 0; i < 3; i++)
        local[i][i] = skyInfo.visibilityRange;
    const ZeroVector4 &eye = lpCamera->GetWorldMatrixFast().posit___;
    local.posit___ = ZeroVector4(eye.x, eye.y, eye.z, 1.0f);
    if (skyInfo.skyFlags & 0x1000)  // the mirror of the water
        local.up___.y = -local.up___.y;
    sky.getObject()->SetLocalMatrix(local);
    sky.getObject()->UpdateWorldMatrix(true);
    sky.commitScatterConstants();
    sky.commitLights();
    if (picture::g_Options.shortPrograms)
        sky.getMaterial()->AttachShader(sky._lpDome[bOnlyGlow][sky._nLit], 0);
    video->OverrideState(ZERO_RENDERSTATE_SPECULARENABLE, 1);
    video->SetLightMask(6);
    sky.getObject()->Render(4);
    // (in the original what comes after the sky in its pass, the flags above all, has the light of whatever was lit last)
    video->SetLightMask(AsOriginal() ? 0 : XBVideo::LIGHTS[video->_GfxMode]);
    video->ClearOverride(ZERO_RENDERSTATE_SPECULARENABLE);
}

void ProcessScatterInfo(FScope *fScope) {
    CSkyDomeEnvironment &sky = CSkyDomeEnvironment::Get();
    switch (fScope->nameCrc.crc) {
    case CRC("Rayleigh").crc: sky.setRayleighMultiplier(fScope->NextArgFloat()); break;
    case CRC("Mie").crc: sky.setMieMultiplier(fScope->NextArgFloat()); break;
    case CRC("HG").crc: sky.setGValue(fScope->NextArgFloat()); break;
    case CRC("Extinction").crc: sky.setExtinctionScale(fScope->NextArgFloat()); break;
    case CRC("InScattering").crc: sky.setInScatterScale(fScope->NextArgFloat()); break;
    case CRC("SunIntensity").crc: sky.setSunIntensity(fScope->NextArgFloat()); break;
    case CRC("SunColor").crc: {
        const float r = fScope->NextArgFloat(), g = fScope->NextArgFloat(), b = fScope->NextArgFloat();
        sky.setSunColor(r, g, b);
        break;
    }
    }
}

void SaveScatterInfo(ZeroFile &file) {
    UNPORTED("SaveScatterInfo");  // no caller in the original
}

static ZeroColorValue NextColor(FScope *fScope) {
    const float r = fScope->NextArgFloat(), g = fScope->NextArgFloat(), b = fScope->NextArgFloat();
    return ZeroColorValue(r * 0.003921569f, g * 0.003921569f, b * 0.003921569f, 1.0f);
}

static CRC NextSound(FScope *fScope) {
    const char *name = fScope->NextArgString();
    return name ? CRC(name) : CRC();
}

static void ProcessDomeLight(FScope *fScope, _SkyLight_t &light) {
    switch (fScope->nameCrc.crc) {
    case CRC("SunRelative").crc: light.bSunRelative = fScope->NextArgInteger() != 0; break;
    case CRC("Position").crc: {
        light.azim = fScope->NextArgFloat() * DEG2RAD;
        light.elev = fScope->NextArgFloat() * DEG2RAD;
        const float down = 1.5707964f - light.elev;
        light.position = ZeroVector3(std::cos(light.azim) * std::sin(down), std::cos(down),
                std::sin(light.azim) * std::sin(down));
        break;
    }
    case CRC("Attenuation").crc: light.att1 = fScope->NextArgFloat(); break;
    case CRC("Color").crc: {
        const float alpha = light.color.a;
        light.color = NextColor(fScope);
        light.color.a = alpha;
        break;
    }
    case CRC("Range").crc: light.range = fScope->NextArgFloat(); break;
    }
}

void ProcessDomeInfo(FScope *fScope) {
    CSkyDomeEnvironment &sky = CSkyDomeEnvironment::Get();
    switch (fScope->nameCrc.crc) {
    case CRC("Texture").crc:
        if (const char *name = fScope->NextArgString())
            sky.setTextureName(name);
        break;
    case CRC("DynLightEnable").crc: sky.enableDynLights(fScope->NextArgInteger() != 0); break;
    case CRC("DynLightDelay").crc: sky.setDynLightDelay(fScope->NextArgFloat()); break;
    case CRC("BloomLights").crc: sky.bloomLights(fScope->NextArgInteger() != 0); break;
    case CRC("IntensityScale").crc: sky.setIntensityScale(fScope->NextArgFloat()); break;
    case CRC("Angle").crc: sky.setDomeU(fScope->NextArgFloat() * 0.0027777778f); break;
    case CRC("DomeSize").crc: sky.setDomeSize(fScope->NextArgInteger()); break;
    case CRC("Ambient").crc: {
        const ZeroColorValue color = NextColor(fScope);
        sky.setAmbient(color.r, color.g, color.b);
        break;
    }
    case CRC("RealtimeLight").crc: {
        const unsigned int count = fScope->GetArgCount();
        ZeroColorValue color = NextColor(fScope);
        const float x = fScope->NextArgFloat(), y = fScope->NextArgFloat(), z = fScope->NextArgFloat();
        const float range = fScope->NextArgFloat(), age = fScope->NextArgFloat();
        ZeroVector3 place(x, y, z);
        const CRC sound = count > 8 ? NextSound(fScope) : CRC();
        const float delay = count > 9 ? fScope->NextArgFloat() : 0.0f;
        sky.reserveRealtimeLight(color, place, range, age, sound, delay);
        break;
    }
    case CRC("DynLight").crc: {
        const unsigned int count = fScope->GetArgCount();
        ZeroColorValue color = NextColor(fScope);
        const float range = fScope->NextArgFloat(), theta = fScope->NextArgFloat(), phi = fScope->NextArgFloat();
        const float age = fScope->NextArgFloat();
        const CRC sound = count > 7 ? NextSound(fScope) : CRC();
        const float delay = count > 8 ? fScope->NextArgFloat() : 0.0f;
        sky.reserveDynLight(color, range, theta, phi, age, sound, delay);
        break;
    }
    case CRC("Light").crc: {
        const int n = fScope->NextArgInteger();
        if (n < 0 || n >= 32)
            break;
        sky.getLightInfo()->numLights++;
        while (FScope *function = fScope->NextFunction())
            ProcessDomeLight(function, sky.getLightInfo()->lights[n]);
        break;
    }
    }
}

void SaveDomeInfo(ZeroFile &file) {
    UNPORTED("SaveDomeInfo");  // no caller in the original
}

int CSkyDomeEnvironment::getNumPolys() {
    return getIndexCount() / 3;  // inlined
}

int CSkyDomeEnvironment::getDomeSize() {
    return _domeSize;  // inlined
}

float CSkyDomeEnvironment::getDomeU() {
    return _domeU;  // inlined
}

const char *CSkyDomeEnvironment::getTextureName() {
    return _lpszTextureName;  // inlined
}

float CSkyDomeEnvironment::getIntensityScale() {
    return _intensityScale;  // inlined
}

float *CSkyDomeEnvironment::getAmbient() {
    return _ambient;  // inlined
}

_SkyLightInfo_t *CSkyDomeEnvironment::getLightInfo() {
    return &_lightInfo;  // inlined
}

ZeroObject *CSkyDomeEnvironment::getObject() {
    return _lpObj;  // inlined
}

void CSkyDomeEnvironment::setObject(ZeroObject *value) {
    _lpObj = value;  // inlined
}

ZeroMesh *CSkyDomeEnvironment::getMesh() {
    return _lpMesh;  // inlined
}

void CSkyDomeEnvironment::setMesh(ZeroMesh *value) {
    _lpMesh = value;  // inlined
}

ZeroRenderDescriptor *CSkyDomeEnvironment::getDescriptor() {
    return _lpDesc;  // inlined
}

void CSkyDomeEnvironment::setDescriptor(ZeroRenderDescriptor *value) {
    _lpDesc = value;  // inlined
}

XBVertexShader *CSkyDomeEnvironment::getVertexShader() {
    return _lpVertexShader;  // inlined
}

void CSkyDomeEnvironment::setVertexShader(XBVertexShader *value) {
    _lpVertexShader = value;  // inlined
}

XBShader *CSkyDomeEnvironment::getShader() {
    return _lpShader;  // inlined
}

void CSkyDomeEnvironment::setShader(XBShader *value) {
    _lpShader = value;  // inlined
}

XBCustomMaterial *CSkyDomeEnvironment::getMaterial() {
    return _lpMaterial;  // inlined
}

void CSkyDomeEnvironment::setMaterial(XBCustomMaterial *value) {
    _lpMaterial = value;  // inlined
}

void CSkyDomeEnvironment::setDomeSize(int value) {
    _domeSize = value;  // inlined
}

void CSkyDomeEnvironment::setDomeU(float value) {
    _domeU = value;  // inlined
}

void CSkyDomeEnvironment::setIntensityScale(float value) {
    _intensityScale = value;  // inlined
}

void CSkyDomeEnvironment::setDynLightDelay(float value) {
    _dynLightDelay = value;  // inlined
}

void CSkyDomeEnvironment::setFixedFunction(bool value) {
    _bFixedFunction = value;  // inlined
}

float CSkyDomeEnvironment::getSunIntensity() {
    return _sunIntensity;  // inlined
}

float CSkyDomeEnvironment::getRayleighMultiplier() {
    return _mulRal;  // inlined
}

float CSkyDomeEnvironment::getMieMultiplier() {
    return _mulMie;  // inlined
}

float CSkyDomeEnvironment::getGValue() {
    return _g;  // inlined
}

float CSkyDomeEnvironment::getExtinctionScale() {
    return _extScale;  // inlined
}

float CSkyDomeEnvironment::getInScatterScale() {
    return _inScale;  // inlined
}

float CSkyDomeEnvironment::getDynLightDelay() {
    return _dynLightDelay;  // inlined
}

bool CSkyDomeEnvironment::useFixedFunction() {
    return _bFixedFunction;  // inlined
}

void CSkyDomeEnvironment::setAmbient(float r, float g, float b) {
    _ambient[0] = r;  // inlined
    _ambient[1] = g;
    _ambient[2] = b;
}

const ZeroColorValue *CSkyDomeEnvironment::getSunColor() {
    return &_sunColor;  // inlined
}

bool CSkyDomeEnvironment::enableDynLights() {
    return _bDynLighting;  // inlined
}

void CSkyDomeEnvironment::enableDynLights(bool value) {
    _bDynLighting = value;  // inlined
}

void CSkyDomeEnvironment::bloomLights(bool value) {
    _bBloomLights = value;  // inlined
}

bool CSkyDomeEnvironment::bloomLights() {
    return _bBloomLights;  // inlined
}

}  // namespace fswth
