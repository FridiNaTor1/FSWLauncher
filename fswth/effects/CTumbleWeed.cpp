#include "fswth/effects/CTumbleWeed.h"

#include <algorithm>
#include <cmath>

#include "fswth/effects/CLeaves.h"
#include "fswth/effects/CSimpleShadow.h"
#include "fswth/effects/particles/CParticleEmitter.h"
#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/effects/particles/CParticleWind.h"
#include "fswth/libraries/graphic/graphicxb/XBRenderCooky.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/split_screen.h"

namespace fswth {

int CTumbleWeedEmitter::s_nEmitters;
ZeroMaterial *CTumbleWeedEmitter::s_pMaterial;
float CTumbleWeedEmitter::s_AmbientWindAngle;

static ZeroRandom &Random() {
    return CRandomManager::Get()._effectsRand;
}

static bool InShadow(const ZeroVector3 &kPos) {
    return CHavokUtils::CastRay(kPos, kPos + ZeroVideo::GetVideo()->_SunDir * -40.0f, HK_LAYER_RAYCAST_STATICONLY, 0);
}

void CTumbleWeedEmitter::AddEmitter(CTumbleWeedEmitter *pEmitter) {
    s_nEmitters++;
    if (s_pMaterial)
        return;
    ZeroVideo *video = ZeroVideo::GetVideo();
    const CRC kName("FX_tumbleweed_01");
    ZeroSurface *surface = video->UseSurface(kName);
    if (!surface) {
        s_pMaterial = video->CreateMaterial(
                ZeroMaterialDesc(CalcLowerCRC(" tumble weed material", kName.crc), AttribData(0xf0), 0, nullptr, 0));
        return;
    }
    s_pMaterial = video->CreateMaterial(
            ZeroMaterialDesc(CalcLowerCRC("TumbleWeedMaterial"), AttribData(0x10ab4), 0, &surface, 1));
    surface->Release();
}

void CTumbleWeedEmitter::RemoveEmitter(CTumbleWeedEmitter *pEmitter) {
    if (--s_nEmitters < 1 && s_pMaterial) {
        s_pMaterial->Release();
        s_pMaterial = nullptr;
    }
}

CTumbleWeedEmitter::CTumbleWeedEmitter() : _fTime(0.0f), _fDelay(0.0f), _nMax(0) {}

// They roll along the longer side of the box, the way that is more with the wind
CTumbleWeedEmitter::CTumbleWeedEmitter(WLDEmitter &Desc)
    : _kExtents(Desc.extents), _kMatrix(Desc.matrix), _fTime(0.0f), _fDelay(Desc.spawnDelay), _nMax(Desc.maxItems),
      _fMaxSpeed(4.5f) {
    AddEmitter(this);
    const ZeroVector3 kWind(std::cos(s_AmbientWindAngle), 0.0f, std::sin(s_AmbientWindAngle));
    const ZeroVector3 kWay(_kExtents.z <= _kExtents.x ? _kMatrix.front___ : _kMatrix.right___);
    _kVelocity = kWay * ((kWay ^ kWind) >= 0.0f ? 4.5f : -4.5f);
}

CTumbleWeedEmitter::~CTumbleWeedEmitter() {
    RemoveEmitter(this);
    _TumbleWeedList.DeleteAll();
}

// The original moves a weed's speed towards the wind's, and lets it fall, by the same step in every picture. Its
// pictures are 1/30 second long; here the steps go by the time.
bool CTumbleWeedEmitter::Update(float dt) {
    _fTime += dt;
    UpdateWind(dt);
    const ZeroVector3 kCentre(_kMatrix.posit___);
    const local_players::Scope nearest(split_screen::GetNearest(kCentre));
    const ZeroMatrix &kCamera = ZeroVideo::GetVideo()->_pCamera->_WorldMtx;
    const float distance = (ZeroVector3(kCamera.posit___) - kCentre).GetLength();
    if (dt > 0.0001f && distance > 15.0f && distance < 90.0f
            && Random().GetRandFloat() + 1.0f <= (dt + _fTime) / _fDelay && _TumbleWeedList.GetCount() < _nMax) {
        const ZeroVector3 kWind = GetWind(kCentre);
        const float radius = Random().GetRandFloat() * 0.4f + 0.3f;
        // From where the wind comes, at the edge of the box
        ZeroVector3 kFrom = -kWind * 50.0f;
        const float turn = Random().GetRandFloat();
        kFrom.RotateY((turn + turn - 1.0f) * 0.94247794f);
        float x = kFrom ^ _kMatrix.front___, z = kFrom ^ _kMatrix.right___;
        if (std::fabs(x) > _kExtents.x) {
            z *= _kExtents.x / std::fabs(x);
            x = std::copysign(_kExtents.x, x);
        }
        if (std::fabs(z) > _kExtents.z) {
            x *= _kExtents.z / std::fabs(z);
            z = std::copysign(_kExtents.z, z);
        }
        const ZeroVector3 kPos = kCentre + ZeroVector3(0.0f, radius, 0.0f) + ZeroVector3(_kMatrix.front___) * x
                + ZeroVector3(_kMatrix.right___) * z;
        const bool bShadow = InShadow(kPos);
        _TumbleWeedList.Append(
                new TumbleWeed{kPos, kWind, 0.0f, 0.0f, radius, bShadow ? 1.0f : 0.0f, bShadow, 0});
        _fTime = 0.0f;
    }
    if (dt <= 0.0001f)
        return true;
    const float steps = dt * 30.0f;
    for (auto it = _TumbleWeedList.GetHead(); it;) {
        TumbleWeed &weed = **it++;
        if (++weed._Frames > 8)
            weed._Frames = 0;
        if (!weed._Frames)
            weed._bShadow = InShadow(weed._kPos);
        weed._fShadow = std::clamp(weed._fShadow + (weed._bShadow ? dt : -dt) * 2.0f, 0.0f, 1.0f);
        const float r = weed._fRadius, speed = weed._kVel.GetLength();
        ZeroVector3 v = weed._kVel;
        v.y -= ((r - 0.3f) * 0.025f + 0.10665035f) * steps;
        const float follow = r * 9.0f == 0.0f ? 0.0f : 1.0f / (r * 9.0f);
        v += (GetWind(weed._kPos) - v) * (1.0f - std::pow(1.0f - std::fmin(follow, 1.0f), steps));
        float ground = r * 0.63f + kCentre.y;
        if (weed._kPos.y - ground > 1.0f && Random().GetRandFloat() < speed * dt * 8.0f)
            ground += (r * 0.09f + 0.09f) * Random().GetRandFloat() * speed * 0.25f;
        const ZeroVector3 kOld = weed._kPos;
        weed._kPos += v * dt;
        weed._kPos.y = std::fmax(weed._kPos.y, ground);
        weed._kVel = (weed._kPos - kOld) * (1.0f / dt);
        // It rolls by the way that it makes across the picture
        weed._fAngle += (weed._kVel ^ kCamera.right___) / (r * 3.1415927f) * dt * 3.1415927f;
        weed._fAngle -= std::floor(weed._fAngle * 0.15915494f) * 6.2831855f;
        const ZeroVector3 kAway = weed._kPos - kCentre;
        if (std::fabs(kAway ^ _kMatrix.front___) > _kExtents.x || std::fabs(kAway ^ _kMatrix.right___) > _kExtents.z)
            weed._fAlpha -= dt * 0.5f;
        else
            weed._fAlpha = std::fmin(weed._fAlpha + dt, 1.0f);
        if (weed._fAlpha < 0.0f) {
            _TumbleWeedList.Remove(&weed);
            delete &weed;
            continue;
        }
        const float near = std::clamp((1.0f - (kAway.y - r) * 0.8f) * 0.45f, 0.0f, 1.0f);
        CSimpleShadow::Get().AddShadow(ZeroVector3(weed._kPos.x, kCentre.y, weed._kPos.z), r * 1.8f,
                (1.0f - weed._fShadow * 0.45f) * weed._fAlpha * near);
    }
    return true;
}

static ZeroColor GetShadowColor(float fShadow, float intensity, float alpha) {
    const ZeroColorValue &sun = ZeroVideo::GetVideo()->_SunColor, &ambient = ZeroVideo::GetVideo()->_AmbientColor;
    const float light = (1.0f - fShadow) * intensity;
    const auto mix = [light](float a, float b) { return std::clamp(a + (b - a) * light, 0.0f, 1.0f); };
    return ZeroColorValue(mix(ambient.r, sun.r), mix(ambient.g, sun.g), mix(ambient.b, sun.b),
            std::clamp(alpha, 0.0f, 1.0f));
}

void CTumbleWeedEmitter::Render(ZeroCamera *pCam) {
    ZeroVideo *video = ZeroVideo::GetVideo();
    if (!s_pMaterial || !video || !_TumbleWeedList.GetCount())
        return;
    ZeroRenderDescriptor desc;
    desc.primitive = ZERO_PRIMITIVE_QUADLIST;
    desc.format = 0x1000110;
    desc._Codec = 0x50001;
    desc.vertexCount = static_cast<unsigned int>(_TumbleWeedList.GetCount() * 4) & 0x1ffff;
    ZeroVertexRecord record;
    desc.Lock(1, record);
    XBRenderCookie &cookie = XBRenderCookie::BeginElements(desc, 4);
    int nWeeds = 0;
    for (auto it = _TumbleWeedList.GetHead(); it; ++it) {
        const TumbleWeed &weed = **it;
        // Upright, turned to the camera about the vertical, and rolled by its angle in its own plane
        const float dx = pCam->_WorldMtx.posit___.x - weed._kPos.x, dz = pCam->_WorldMtx.posit___.z - weed._kPos.z;
        const float distance = std::sqrt(dz * dz + dx * dx);
        if (distance == 0.0f)
            continue;
        ++nWeeds;
        cookie.AddElement(&weed, 0);
        const ZeroVector3 kSide(dz / distance, 0.0f, 0.0f - dx / distance);
        const float s = std::sin(weed._fAngle), c = std::cos(weed._fAngle), size = weed._fRadius * 1.2f;
        // Lit from the one side
        const auto add = [&](float side, float up, short u, short v) {
            const float light = (side + 1.0f) * 0.31f + 0.38f;
            record.AddVertexPos(weed._kPos + (kSide * side + ZeroVector3(0.0f, up, 0.0f)) * size);
            record.AddVertexColor(GetShadowColor(weed._fShadow, light, weed._fAlpha));
            record.AddVertexUVPreCompressed(u, v);
        };
        add(c, -s, 0, 0);
        add(s, c, 0x7ff, 0);
        add(-c, s, 0x7ff, 0x7ff);
        add(-s, -c, 0, 0x7ff);
    }
    desc.Unlock();
    if (!nWeeds)
        return;
    if (nWeeds != _TumbleWeedList.GetCount())
        desc.Resize(nWeeds * 4, 0);
    video->SetMatrices(&GetIdentityMatrix(), 1);
    video->Render(desc, s_pMaterial);
}

// Now and then a new speed
void CTumbleWeedEmitter::UpdateWind(float dt) {
    float speed = _kVelocity.GetLength();
    if (Random().GetRandFloat() < (9.0f - speed) * dt * 0.11111111f) {
        const float r = Random().GetRandFloat() * 2.0f - 1.0f;
        speed = speed * 0.25f + (std::fabs(r) * r + 1.0f) * 0.5f * _fMaxSpeed * 0.75f;
    }
    _kVelocity.Normalize();
    _kVelocity *= speed;
}

ZeroVector3 CTumbleWeedEmitter::GetWind(ZeroVector3 kPos) {
    CParticle probe{};
    probe._kPosition = kPos;
    for (auto it = CParticleManager::Get()._kWinds.GetHead(); it; ++it)
        (*it)->UpdateParticle(&probe, 1.0f);
    return _kVelocity + probe._kExternalVelocity;
}

void CTumbleWeedEmitter::SetAmbientWindDir(float fAngle) {
    s_AmbientWindAngle = fAngle;  // inlined
}

}  // namespace fswth
