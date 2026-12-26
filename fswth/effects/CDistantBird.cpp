#include "fswth/effects/CDistantBird.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

#include "fswth/effects/CLeaves.h"
#include "fswth/libraries/graphic/graphicxb/XBRenderCooky.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroQuaternion.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/managers/CRandomManager.h"

namespace fswth {

int CDistantBirdEmitter::s_nEmitters;

static ZeroRandom &Random() {
    return CRandomManager::Get()._effectsRand;
}

void CDistantBirdEmitter::AddEmitter(CDistantBirdEmitter *pEmitter) {
    s_nEmitters++;
}

void CDistantBirdEmitter::RemoveEmitter(CDistantBirdEmitter *pEmitter) {
    s_nEmitters--;
}

ZeroMaterial *CDistantBirdEmitter::CreateMaterial(CRC BitmapFilenameCRC) {
    ZeroVideo *video = ZeroVideo::GetVideo();
    ZeroSurface *surface = video->UseSurface(BitmapFilenameCRC);
    if (!surface)
        return video->CreateMaterial(ZeroMaterialDesc(CalcLowerCRC(" tumble weed material", BitmapFilenameCRC.crc),
                AttribData(0xf0), 0, nullptr, 0));
    ZeroMaterial *material = video->CreateMaterial(
            ZeroMaterialDesc(CalcLowerCRC("DistantBirdMaterial"), AttribData(0x10ab4), 0, &surface, 1));
    surface->Release();
    return material;
}

CDistantBirdEmitter::CDistantBirdEmitter()
    : _pMaterialWing(nullptr), _pMaterialBody(nullptr), _fTime(0.0f), _fDelay(0.0f), _nMax(0) {}

CDistantBirdEmitter::CDistantBirdEmitter(WLDEmitter &Desc)
    : _kExtents(Desc.extents), _kMatrix(Desc.matrix), _pMaterialWing(nullptr), _pMaterialBody(nullptr), _fTime(0.0f),
      _fDelay(Desc.spawnDelay), _nMax(Desc.maxItems), _fScale(Desc.itemScale), _fMaxSpeed(Desc.itemScale * 4.5f) {
    AddEmitter(this);
    UpdateSpawn();
    // "wing;body"
    const std::string kNames(Desc.meshes, strnlen(Desc.meshes, sizeof(Desc.meshes)));
    size_t at = 0;
    for (ZeroMaterial **ppMaterial : {&_pMaterialWing, &_pMaterialBody}) {
        const size_t start = std::min(kNames.find_first_not_of(",;", at), kNames.size());
        at = std::min(kNames.find_first_of(",;", start), kNames.size());
        const std::string kName = kNames.substr(start, at - start);
        *ppMaterial = CreateMaterial(kName.empty() ? CRC(0) : CRC(CalcLowerCRC(kName.c_str())));
    }
}

CDistantBirdEmitter::~CDistantBirdEmitter() {
    RemoveEmitter(this);
    _DistantBirdList.DeleteAll();
    if (_pMaterialBody)
        _pMaterialBody->Release();
    if (_pMaterialWing)
        _pMaterialWing->Release();
}

bool CDistantBirdEmitter::Update(float dt) {
    _fTime += dt;
    if (Random().GetRandFloat() <= dt / _fDelay && _DistantBirdList.GetCount() < _nMax) {
        if (Random().GetRandFloat() < 0.3f)
            UpdateSpawn();
        ZeroVector3 kPos = ZeroVector3(_kSpawnWindow.up___) * Random().GetRandFloat();
        kPos += ZeroVector3(_kSpawnWindow.right___) * Random().GetRandFloat();
        kPos += ZeroVector3(_kSpawnWindow.posit___);
        const float size = (Random().GetRandFloat() * 0.2f + 0.9f) * _fScale;
        _DistantBirdList.Append(new DistantBird{kPos, ZeroVector3(_kSpawnWindow.front___), _fMaxSpeed, 0.0f, 0.0f, 0.0f,
                size, 0.0f, false});
        _fTime = 0.0f;
    }
    if (dt <= 0.0001f)
        return true;
    for (auto it = _DistantBirdList.GetHead(); it;) {
        DistantBird &bird = **it++;
        // A beat of the wings takes 0.4 seconds; after some it glides, with the wings held at the top of the beat
        if (!bird._bGlide) {
            bird._fTime += dt * 2.5f;
            if (bird._fTime > 1.0f) {
                bird._fTime = std::fmod(bird._fTime, 1.0f);
                if (Random().GetRandFloat() < 0.15f)
                    bird._bGlide = true;
            }
        } else {
            bird._fTime += dt * (bird._fTime >= 0.25f ? 0.1f : 2.5f);
            if (bird._fTime > 0.45f) {
                if (bird._fTime > 1.0f)
                    bird._fTime = std::fmod(bird._fTime, 1.0f);
                bird._bGlide = false;
            }
        }
        bird._kPos += bird._kDir * (bird._fSpeed * dt);
        if (!bird._bGlide) {
            bird._kPos.y += (0.3f - std::cos(6.2831855f * bird._fTime - 0.25f) * 0.75f) * _fScale * dt;
        } else {
            bird._kPos.y -= (2.0f - bird._fTime) * _fScale * dt * 0.5f;
            bird._fRollVel += (1.0f - bird._fRoll) * (Random().GetRandFloat() - 0.5f) * dt;
        }
        bird._fRollVel -= dt * bird._fRoll;
        bird._fRoll += bird._fRollVel * dt;
        const ZeroVector3 kAway = bird._kPos - ZeroVector3(_kMatrix.posit___);
        if (std::fabs(kAway ^ _kMatrix.front___) > _kExtents.x || std::fabs(kAway ^ _kMatrix.right___) > _kExtents.z)
            bird._fAlpha -= dt * 0.5f;
        else
            bird._fAlpha = std::fmin(bird._fAlpha + dt, 1.0f);
        if (bird._fAlpha < 0.0f) {
            _DistantBirdList.Remove(&bird);
            delete &bird;
        }
    }
    return true;
}

static ZeroColor GetColor(float alpha) {
    const ZeroColorValue &sun = ZeroVideo::GetVideo()->_SunColor;
    const auto unit = [](float v) { return std::clamp(v, 0.0f, 1.0f); };
    return ZeroColorValue(unit(sun.r * 2.0f), unit(sun.g * 2.0f), unit(sun.b * 2.0f), unit(alpha));
}

void CDistantBirdEmitter::Render(ZeroCamera *pCam) {
    ZeroVideo *video = ZeroVideo::GetVideo();
    if (!_pMaterialWing || !video || !_DistantBirdList.GetCount())
        return;
    const auto setup = [this](ZeroRenderDescriptor &desc, ZeroVertexRecord &record, int nVertices) {
        desc.primitive = ZERO_PRIMITIVE_TRIANGLELIST;
        desc.format = 0x1000110;
        desc._Codec = 0x50001;
        desc.vertexCount = static_cast<unsigned int>(_DistantBirdList.GetCount() * nVertices) & 0x1ffff;
        desc.Lock(1, record);
    };
    ZeroRenderDescriptor wings, body;
    ZeroVertexRecord wingRecord, bodyRecord;
    setup(wings, wingRecord, 18);
    setup(body, bodyRecord, 6);
    XBRenderCookie &wingCookie = XBRenderCookie::BeginElements(wings, 18);
    XBRenderCookie &bodyCookie = XBRenderCookie::BeginElements(body, 6);
    int nBirds = 0;
    for (auto it = _DistantBirdList.GetHead(); it; ++it) {
        const DistantBird &bird = **it;
        const ZeroVector3 kAway = bird._kPos - ZeroVector3(pCam->_WorldMtx.posit___);
        const float distance = kAway.GetLength();
        if (distance < 1.0f || (kAway ^ pCam->_WorldMtx.front___) < 0.5f * distance)
            continue;
        ++nBirds;
        wingCookie.AddElement(&bird, 0);
        bodyCookie.AddElement(&bird, 0);
        const ZeroVector3 &kFront = bird._kDir;
        ZeroVector3 kLevel(kFront.z, 0.0f, 0.0f - kFront.x);
        kLevel.Normalize();
        const float roll = bird._fRoll * 0.5f, s = std::sin(roll);
        const ZeroVector3 kSide =
                ZeroQuaternion(std::cos(roll), kFront.x * s, kFront.y * s, kFront.z * s).RotateVector(kLevel);
        const ZeroVector3 kUp = kFront % kSide;
        const float beat = 6.2831855f * bird._fTime, size = bird._fSize;
        const float s0 = std::sin(beat), s1 = std::sin(beat - 0.64f), s2 = std::sin(beat - 0.78f);
        const auto at = [&](float front, float up, float side) {
            return bird._kPos + (kFront * front + kUp * up + kSide * side) * size;
        };
        const ZeroColor colour = GetColor(bird._fAlpha);
        const auto add = [&colour](ZeroVertexRecord &record, const ZeroVector3 &kPos, short u, short v) {
            record.AddVertexPos(kPos);
            record.AddVertexColor(colour);
            record.AddVertexUVPreCompressed(u, v);
        };
        for (float side : {-1.0f, 1.0f}) {
            // From the tip, which follows the rest of the wing, to the shoulder
            const ZeroVector3 tip = at(s2 * 0.4f + 0.1f, s0 * 0.35f - 0.1f, side * (s2 * 0.35f + 0.9f - 0.35f));
            const ZeroVector3 rear =
                    at(s1 * 0.2f, std::sin(beat - 0.32f) * 0.2f + 0.1f, side * (s1 * 0.2f + 0.4f - 0.1f));
            const ZeroVector3 fore = at(s0 * 0.1f + 0.36f, s0 * 0.2f, side * (s0 * 0.1f + 0.4f - 0.1f));
            const ZeroVector3 back = at(0.0f, 0.1f, 0.0f), neck = at(0.36f, 0.0f, 0.0f);
            add(wingRecord, tip, 0x3f, 0x77f);
            add(wingRecord, rear, 0x3f, 0x41f);
            add(wingRecord, fore, 0x47f, 0x59f);
            add(wingRecord, rear, 0x3f, 0x41f);
            add(wingRecord, back, 0x75d, 0x11e);
            add(wingRecord, fore, 0x47f, 0x59f);
            add(wingRecord, fore, 0x47f, 0x59f);
            add(wingRecord, back, 0x75d, 0x11e);
            add(wingRecord, neck, 0x75d, 0x4bd);
        }
        const ZeroVector3 tail = at(-0.4f, 0.0f, -0.235f), head = at(0.54f, 0.0f, 0.235f);
        add(bodyRecord, tail, 0, 0);
        add(bodyRecord, at(-0.4f, 0.0f, 0.235f), 0x7ff, 0);
        add(bodyRecord, head, 0x7ff, 0x7ff);
        add(bodyRecord, tail, 0, 0);
        add(bodyRecord, head, 0x7ff, 0x7ff);
        add(bodyRecord, at(0.54f, 0.0f, -0.235f), 0, 0x7ff);
    }
    wings.Unlock();
    body.Unlock();
    if (!nBirds)
        return;
    if (nBirds != _DistantBirdList.GetCount()) {
        wings.Resize(nBirds * 18, 0);
        body.Resize(nBirds * 6, 0);
    }
    video->SetMatrices(&GetIdentityMatrix(), 1);
    video->Render(wings, _pMaterialWing);
    video->Render(body, _pMaterialBody);
}

// New birds come in at one of the four sides, in a window of up to 3 x 3 metres, and fly to the side across
void CDistantBirdEmitter::UpdateSpawn() {
    const int side = static_cast<int>(Random().GetRand(4));
    const bool bX = side < 2;
    const float edge = bX ? _kExtents.x : _kExtents.z, along = bX ? _kExtents.z : _kExtents.x;
    const float width = std::fmin(along, 3.0f), sign = side & 1 ? -1.0f : 1.0f;
    const auto place = [&] {
        const float at = (along - width) * (Random().GetRandFloat() - 0.5f);
        return at + at - width * 0.5f;
    };
    const float from = place(), to = place();
    _kSpawnWindow.right___ = ZeroVector4(ZeroVector3(bX ? _kMatrix.right___ : _kMatrix.front___) * width, 1.0f);
    const float height = std::fmin(_kExtents.y, 3.0f);
    const float up = (_kExtents.y - height) * Random().GetRandFloat();
    _kSpawnWindow.up___ = ZeroVector4(ZeroVector3(_kMatrix.up___) * up, 1.0f);
    const auto world = [&](float across, float beside) {
        const float x = bX ? across : beside, z = bX ? beside : across;
        return ZeroVector3(_kMatrix.posit___) + ZeroVector3(_kMatrix.front___) * x + ZeroVector3(_kMatrix.right___) * z;
    };
    const ZeroVector3 kStart = world(edge * sign, from);
    ZeroVector3 kWay = world(0.0f - edge * sign, to) - kStart;
    _kSpawnWindow.posit___ = ZeroVector4(kStart, 1.0f);
    _kSpawnWindow.front___ = ZeroVector4(kWay.Normalize(), 1.0f);
}

}  // namespace fswth
