#include "fswth/libraries/graphic/graphicxb/XBWaterManager.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

#include "engine/once.h"
#include "fswth/effects/particles/CParticleEffect.h"
#include "fswth/libraries/graphic/graphicxb/WorldTriangles.h"
#include "fswth/libraries/graphic/graphicxb/XBMaterialWater.h"
#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBRenderCooky.h"
#include "fswth/libraries/graphic/graphicxb/XBShaderFactory.h"
#include "fswth/libraries/graphic/graphicxb/XBVertexBuffer.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/graphic/graphicxb/shaders/zero_modes.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroVector4.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/managers/occlusion.h"
#include "fswth/runtime/unported.h"

namespace fswth {

static ZeroRenderState g__waterRStates[2] = {ZeroRenderState(ZERO_RENDERSTATE_SPECULARENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
ZeroVector4 g__sFreq;
ZeroVector4 g__tFreq;
ZeroVector4 g__waveSpeed;
ZeroVector4 g__misc;
ZeroVector4 g__sinCoeff;
ZeroVector4 g__waveHeight;

XBWaterManager::XBWaterManager() : _lpRecentElement(nullptr) {
    reset();
}

XBWaterManager &XBWaterManager::Get() {
    return fsw::Once([]() -> auto & {
        static XBWaterManager unique;
        return unique;
    });
}

void XBWaterManager::reset() {
    _dwNumElements = 0;
    for (XBWaterElement &element : _elements)
        element = XBWaterElement();
    _c_clip.Set(2.0f, 0.0f, 0.0f, 1.0f);
    _c_misc.Set(0.0f, 0.0f, 6.28319f, 0.0f);
    // the series for the cosine and the sine; the programs have both as functions here
    _c_cosCoeff.Set(-0.5f, 0.041666668f, -0.0013888889f, 2.4801588e-05f);
    _c_sinCoeff.Set(-0.16666667f, 0.008333334f, -0.0001984127f, 2.7557319e-06f);
    _clipHeight = 0.0f;
    g__lpDefaultWaterStates = nullptr;
    _bEnableReflections = true;
    _specularMask = 0.9f;
    _dwNumReflections = 0;
    _surfaces.clear();
}

void XBWaterManager::addMaterial(XBMaterial *lpMaterial) {
    if (_dwNumElements == 31)
        return;
    XBWaterElement &element = _elements[_dwNumElements++];
    element.lpMtl = lpMaterial;
    XBWaterParms &p = element.parms;
    p.distortionAmt = 24.0f;
    p.dwFlags = 3;
    p.sFreq.Set(1.0f, 0.33f, -2.14f, 3.33f);
    p.tFreq.Set(0.54f, -0.75f, -2.14f, -1.17f);
    p.specularColor.Set(1.0f, 1.0f, 1.0f, 0.5f);
    p.waterColors[0].Set(0.23529412f, 0.23529412f, 0.25882354f, 0.75f);
    p.waterColors[1].Set(0.23137255f, 0.25490198f, 0.23137255f, 0.25f);
    p.waveHeight.Set(0.0937f, 0.0715f, 0.0581f, 0.0375f);
    p.waveSpeed.Set(0.2f, 0.3f, 0.28f, -0.33f);
    p.uvscroll.Set(0.04f, 0.04f, 0.04f, -0.04f);
}

XBWaterElement *XBWaterManager::findElement(CRC materialName) {
    for (uint32_t i = 0; i < _dwNumElements; i++)
        if (_elements[i].lpMtl->id == materialName)
            return &_elements[i];
    return nullptr;
}

XBWaterElement *XBWaterManager::findElement(const XBMaterial *lpMaterial) {
    for (uint32_t i = 0; i < _dwNumElements; i++)
        if (_elements[i].lpMtl == lpMaterial)
            return &_elements[i];
    return nullptr;
}

// Translucent, and the scene's picture is moved by the waves
static bool ShowsBehind(const XBWaterParms &parms) {
    return (parms.dwFlags & 0x14) == 0x14;
}

bool XBWaterManager::showsBehind() const {
    return std::any_of(_elements, _elements + _dwNumElements, [](const XBWaterElement &element) { return ShowsBehind(element.parms); });
}

void XBWaterManager::update() {
    _c_misc.w = ZeroTime::GetVisTime().GetTime();
}

void XBWaterManager::dirtyElements() {
    for (uint32_t i = 0; i < _dwNumElements; i++)
        _elements[i].bDirty = true;
}

void XBWaterManager::cleanElements() {
    for (uint32_t i = 0; i < _dwNumElements; i++)
        _elements[i].bDirty = false;
}

void XBWaterManager::uninitElements() {
    for (uint32_t i = 0; i < _dwNumElements; i++)
        _elements[i].bInit = false;
}

// Each time: the original only does it for the first draw of a frame, and one water then has another's constants when
// their draws alternate.
void XBWaterManager::commitElement(XBWaterElement *lpElement) {
    if (!lpElement)
        return;
    XBVideo *video = XBVideo::GetVideo();
    const XBWaterParms &p = lpElement->parms;
    const float time = ZeroTime::GetVisTime().GetTime();
    _c_misc.x = p.distortionAmt;
    video->SetCustom(WATER_FREQUENCY_S, p.sFreq);
    video->SetCustom(WATER_FREQUENCY_T, p.tFreq);
    video->SetCustom(WATER_MISC, _c_misc);
    video->SetCustom(WATER_SPEED, p.waveSpeed);
    video->SetCustom(WATER_HEIGHT, p.waveHeight);
    video->SetCustom(WATER_SCROLL, ZeroVector4(p.uvscroll.x * time, p.uvscroll.y * time, p.uvscroll.z * time,
            p.uvscroll.w * time));
    if (ShowsBehind(p)) {
        // The screen's copy is addressed by parts of its size here, not by texels
        const float s = 1.0f / static_cast<float>(video->_Width), t = 1.0f / static_cast<float>(video->_Height);
        video->SetCustom(WATER_REFRACT, ZeroVector4(s, t, -s * _c_misc.x, -t * _c_misc.x));
    }
    video->SetPixelConstant(5, &p.specularColor, 1);
    video->SetPixelConstant(6, p.waterColors, 2);
    lpElement->bDirty = false;
}

// The height of the waves at a place, as the vertex program moves the water
void XBWaterManager::animatePosition(const ZeroVector3 *lpPosIn, ZeroVector3 *lpPosOut) {
    const float x = lpPosIn->x, z = lpPosIn->z;
    *lpPosOut = *lpPosIn;
    if (!_dwNumElements)
        return;
    // In the original these six are globals without a value: nothing ever writes them, and the result is 0
    const float *s = &g__sFreq.x, *t = &g__tFreq.x, *speed = &g__waveSpeed.x, *height = &g__waveHeight.x,
            *c = &g__sinCoeff.x;
    float sum = 0.0f;
    for (int i = 3; i >= 0; i--) {
        const float phase = speed[i] * g__misc.w + t[i] * z + s[i] * x;
        const float a = (phase - std::floor(phase) - 0.5f) * 6.2831855f, a2 = a * a;
        sum += height[i] * a * (1.0f + a2 * (c[0] + a2 * (c[1] + a2 * (c[2] + a2 * c[3]))));
    }
    lpPosOut->y += sum;
}

// The program and the textures of each water, once the level's file has told how it looks
void XBWaterManager::patchElements() {
    XBVideo *video = XBVideo::GetVideo();
    for (uint32_t i = 0; i < _dwNumElements; i++) {
        XBWaterElement &element = _elements[i];
        const uint32_t flags = element.parms.dwFlags;
        const uint32_t alpha = flags & 4 ? 0x40u : 0u, reflect = _bEnableReflections && (flags & 2) ? 2u : 0u;
        XBMaterial *mtl = element.lpMtl;
        XBShader *shader = XBShaderFactory::Get().FindShader(0x4000000 | alpha | reflect);
        ZeroSurface *base = mtl->_pTextures[3], *first = flags & 8 ? mtl->_pTextures[0] : base;
        ZeroSurface *mirror = mtl->_pTextures[2];
        if (reflect) {
            mirror = video->UseReflection();
        }
        ZeroSurface *behind = ShowsBehind(element.parms) ? video->GetTempbuffer2() : nullptr;
        mtl->_ShaderGroup.setShader(shader, GFXMODE_NORMAL, 0);
        mtl->SetTexGroup(ZeroTexGroup::Create(first, behind, base, mirror));
        mtl->SetStateGroup(ZeroStateGroup::Create(8, g__waterRStates, g_TexStatesWrap, g_TexStatesClamp,
                g_TexStatesWrap,
                g_TexStatesClamp));
    }
}

void XBWaterManager::measure(Surface &surface, const ZeroObject &object) {
    static constexpr float NOWHERE = std::numeric_limits<float>::max();
    static constexpr int ACROSS = 8;
    surface.parts.clear();
    WorldTriangles water;
    if (!water.Read(*surface.desc, object._WorldMtx)) {
        occlusion::Bounds bounds;
        const bool bKnown = occlusion::GetBounds(object, bounds);
        surface.top = bKnown ? bounds.centre.y + bounds.half.y : NOWHERE;
        if (bKnown)
            surface.parts.push_back(bounds);
        return;
    }
    // (An object's box may be far higher than its water)
    struct Box {
        ZeroVector3 low{NOWHERE, NOWHERE, NOWHERE}, high{-NOWHERE, -NOWHERE, -NOWHERE};
        void Add(const ZeroVector3 &p) {
            low.Set(std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z));
            high.Set(std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z));
        }
    };
    Box whole, parts[ACROSS][ACROSS];
    for (uint16_t n : water.corners)
        whole.Add(water.places[n]);
    surface.top = whole.high.y;
    const auto place = [](float at, float low, float high) {
        return std::clamp(static_cast<int>((at - low) / std::max(high - low, 0.001f) * ACROSS), 0, ACROSS - 1);
    };
    for (size_t i = 0; i < water.corners.size(); i += 3) {
        const ZeroVector3 &a = water.places[water.corners[i]], &b = water.places[water.corners[i + 1]], &c = water.places[water.corners[i + 2]];
        Box &part = parts[place((a.x + b.x + c.x) / 3.0f, whole.low.x, whole.high.x)][place((a.z + b.z + c.z) / 3.0f, whole.low.z, whole.high.z)];
        part.Add(a), part.Add(b), part.Add(c);
    }
    for (const auto &row : parts)
        for (const Box &part : row)
            if (part.low.x <= part.high.x)
                surface.parts.push_back({(part.low + part.high) * 0.5f, (part.high - part.low) * 0.5f});
}

const XBWaterManager::Surface &XBWaterManager::getSurface(const ZeroRenderItem &Item) {
    const ZeroObject &object = *Item._pObject;
    auto known = std::ranges::find(_surfaces, Item._pDesc, &Surface::desc);
    if (known == _surfaces.end())
        known = _surfaces.insert(_surfaces.end(), Surface{});
    else if (known->cookie == Item._pDesc->cookie && !std::memcmp(&known->world, &object._WorldMtx, sizeof known->world))
        return *known;
    known->desc = Item._pDesc;
    known->cookie = Item._pDesc->cookie;
    known->world = object._WorldMtx;
    measure(*known, object);
    return *known;
}

void XBWaterManager::findWater() {
    occlusion::BeginWater(_clipHeight);
    _bLeftOut = false;
    ZeroBucket &bucket = XBVideo::GetVideo()->_Buckets[9];
    for (short i = 0; i < bucket.GetCount(); i++) {
        const ZeroRenderItem &item = bucket[i];
        const XBWaterElement *element = findElement(item._pMaterial);
        if (!element || !item._pDesc) {
            if (_bEnableReflections)
                occlusion::AddUnknownWater();
            continue;
        }
        const ZeroVector4 &heights = element->parms.waveHeight;
        const float waves = std::fabs(heights.x) + std::fabs(heights.y) + std::fabs(heights.z) + std::fabs(heights.w);
        const Surface &surface = getSurface(item);
        const bool mirrors = _bEnableReflections && element->parms.dwFlags & 2;
        if (surface.parts.empty()) {
            if (mirrors)
                occlusion::AddUnknownWater();
        } else if (!(mirrors ? occlusion::AddWater(surface.parts, waves, surface.top + waves, std::fabs(element->parms.distortionAmt) / 256.0f)
                             : std::ranges::any_of(surface.parts, [&](const auto &part) { return occlusion::IsSeen(part, waves); }))) {
            bucket.Remove(i--);
            _bLeftOut = true;
        }
    }
    occlusion::EndWater();
}

// How much what is above the water shines in its mirror: the alpha of all that is drawn into it
void XBWaterManager::patchShaders() {
    // CSceneManager sets it with the clip height: XBVideo::RenderReflectItem
}

XBWaterManager::~XBWaterManager() = default;

uint32_t XBWaterManager::getNumElements() {
    return _dwNumElements;  // inlined
}

void XBWaterManager::setClipHeight(float value) {
    _clipHeight = value;  // inlined
}

float XBWaterManager::getClipHeight() {
    return _clipHeight;  // inlined
}

void XBWaterManager::enableReflections(bool value) {
    _bEnableReflections = value;  // inlined
}

bool XBWaterManager::reflectionsEnabled() {
    return _bEnableReflections;  // inlined
}

void XBWaterManager::setSpecularMask(float value) {
    _specularMask = value;  // inlined
}

float XBWaterManager::getSpecularMask() {
    return _specularMask;  // inlined
}

const XBWaterElement *XBWaterManager::getElements() {
    return _elements;  // inlined
}

void XBWaterManager::addReflection() {
    _dwNumReflections++;  // inlined
}

uint32_t XBWaterManager::getNumReflections() {
    return _dwNumReflections;  // inlined
}

}  // namespace fswth
