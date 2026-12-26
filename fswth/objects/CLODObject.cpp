#include "fswth/objects/CLODObject.h"

#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/sky/SkyDome.h"

#include <algorithm>
#include <initializer_list>

namespace fswth {

const float CLODObject::_fLODRange = 10.0f;
const float CLODObject::_fDefaultLODDistance = 45.0f;
std::vector<CLODObject *> CLODObject::_kLODObjects;
const ZeroRttiInfo CLODObject::rtti("CLODObject");

void CLODObject::Cleanup() {
    _kLODObjects.clear();
}

CLODObject::CLODObject() : _lLODDistance(static_cast<short>(_fDefaultLODDistance)), _pLODObject(nullptr) {
    Setup();
    _bPostSetup = 1;
}

// Of a level's file, which has the distance and the object to fade to
CLODObject::CLODObject(CLoadData *) : CLODObject() {}

CLODObject::~CLODObject() {
    if (_pLODObject) {
        CSceneManager::Get().RemoveObject(_pLODObject);
        _pLODObject->Release();
        _pLODObject = nullptr;
    }
    if (const auto it = std::ranges::find(_kLODObjects, this); it != _kLODObjects.end())
        _kLODObjects.erase(it);
}

void CLODObject::Setup() {
    _bFade = 1;
    _bInheritCulling = 0;
    _bPostSetup = 0;
    _bDetach = 1;
    _lLODAlpha = 0xff;
    _kLODObjects.push_back(this);
    if (_Flags & FLAG_SCATTER)
        CSkyDomeEnvironment::Get().addScatterObject(this);
}

// The first time it is drawn, when its place among the objects is known
void CLODObject::PostSetup() {
    CSceneManager &scene = CSceneManager::Get();
    if (_pLODObject) {
        if (_Flags & FLAG_REFLECT) {
            SetFlagsRecursive(FLAG_REFLECT, 0);
            _pLODObject->SetFlagsRecursive(FLAG_REFLECT, FLAG_REFLECT);
        }
        if (_Flags & 0x100000)
            _pLODObject->SetFlagsRecursive(0x100000, 0x100000);
        _pLODObject->_Flags |= FLAG_SKIPPED;
        scene.AddSceneObject(_pLODObject, 0x10);
    }
    for (uint32_t flag : {FLAG_REFLECT, 0x100000u})
        if (_Flags & flag)
            SetFlagsRecursive(flag, flag);
    if (!(_Flags & 0x400) && !IsTypeID(CProp::rtti.typeId) && !_pLODObject)
        _bFade = 0;
    // Part of another object that fades: drawn, and culled, by itself
    const bool part = parent && parent->IsTypeID(rtti.typeId);
    if (!part || !_bFade)
        _bDetach = 0;
    if (part)
        _bInheritCulling = 1;
    if (_bDetach) {
        _Flags |= FLAG_SKIPPED;
        scene.AddSceneObject(this, _bInheritCulling ? 0x14 : 6);
        _bDetach = 0;
    }
    _bPostSetup = 0;
}

void CLODObject::UpdateAll(bool bPreRender) {
    if (!bPreRender) {
        for (CLODObject *object : _kLODObjects)
            object->_Flags &= ~FLAG_LOD_CULLED;
        return;
    }
    // Hundreds of objects that lie far apart: the data of those to come is fetched while one is worked out
    constexpr size_t AHEAD = 4;
    bool removed = false;
    for (size_t i = _kLODObjects.size(); i-- > 0;) {
        if (i >= AHEAD) {
            const CLODObject *next = _kLODObjects[i - AHEAD];
            for (const void *p : {static_cast<const void *>(&next->_Flags), static_cast<const void *>(&next->_Centre),
                         static_cast<const void *>(&next->_lLODDistance)})
                __builtin_prefetch(p);
        }
        if (!_kLODObjects[i]->Update()) {
            _kLODObjects[i] = nullptr;
            removed = true;
        }
    }
    if (removed)
        std::erase(_kLODObjects, nullptr);
}

// Over the last ten metres of the distance the object fades out; the farther one takes over at once
bool CLODObject::Update() {
    if (_bPostSetup)
        PostSetup();
    if (!_bFade)
        return false;
    if (_Flags & FLAG_HIDDEN)
        return true;
    const ZeroCamera &camera = *ZeroVideo::GetVideo()->_pCamera;
    const ZeroVector4 &centre = GetCentre();
    const ZeroVector3 way = ZeroVector3(centre.x, centre.y, centre.z) - camera._WorldMtx.posit___;
    const float radius = centre.w;
    const float depth = camera._WorldMtx.front___.Dot(way);
    const float beyond = depth / camera.viewport.zoomFactor - radius - static_cast<float>(_lLODDistance);
    float alpha = 0.0f;
    if (beyond - _fLODRange <= 0.0f && depth >= 0.0f - radius)
        alpha = beyond <= 0.0f ? 1.0f : 1.0f - beyond * 0.1f;
    const bool culled = beyond - _fLODRange > 0.0f || depth < 0.0f - radius;
    // (Each write is a line of the cache that has to go back to memory: most of them have what they had)
    const auto lod = static_cast<unsigned short>(static_cast<unsigned short>(alpha * 255.0f) & 0xff);
    if (_lLODAlpha != lod)
        _lLODAlpha = lod;
    if (lod && lod != 0xff)
        Moved();  // for StandingScene: seen through it isn't what it was
    if (parent && _bInheritCulling)
        SetGPUCulled((GetParent()->_Flags & FLAG_GPU_CULLED) != 0);
    if (_pLODObject) {
        const bool near = !culled && beyond <= 0.0f;
        const uint32_t flags = (_pLODObject->_Flags & ~(FLAG_LOD_CULLED | FLAG_GPU_CULLED)) |
                (near ? FLAG_LOD_CULLED : 0) | (_Flags & FLAG_GPU_CULLED);
        if (_pLODObject->_Flags != flags)
            _pLODObject->_Flags = flags;
    }
    if (((_Flags & FLAG_LOD_CULLED) != 0) != culled)
        _Flags ^= FLAG_LOD_CULLED;
    return true;
}

void CLODObject::Render(uint32_t nFlags) {
    if (!(nFlags & 0x10) && (_Flags & FLAGS_INVISIBLE))
        return;
    if (!_bFade || !_lLODAlpha) {
        ZeroObject::Render(nFlags);
        return;
    }
    // The original multiplies by 255 twice where it means to divide; the low byte is right all the same
    ZeroVideo &video = *ZeroVideo::GetVideo();
    const ZeroColor tweak = video._TweakColor;
    video._TweakColor.a = static_cast<unsigned char>(_lLODAlpha);
    ZeroObject::Render(nFlags);
    video._TweakColor = tweak;
}

CRC CLODObject::GetRttiTypeID() {
    return rtti.GetTypeID();  // inlined
}

CLODObject::CLODObject(const ZeroObjectData &data) : CLODObject() {
    id = data.nameCRC;  // inlined
}

float CLODObject::GetFadeRange() {
    return _fLODRange;  // inlined
}

float CLODObject::GetFadeDistance() const {
    return static_cast<float>(_lLODDistance);  // inlined
}

void CLODObject::SetFadeDistance(float distance) {
    _lLODDistance = static_cast<short>(distance);  // inlined
}

ZeroObject *CLODObject::GetLODObject() const {
    return _pLODObject;  // inlined
}

bool CLODObject::IsTypeID(CRC idcrc) const {
    return rtti.IsTypeID(idcrc) || CGameObject::IsTypeID(idcrc);
}

CRC CLODObject::GetTypeID() const {
    return rtti.GetTypeID();
}

}  // namespace fswth
