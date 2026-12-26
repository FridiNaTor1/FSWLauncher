#include "fswth/effects/particles/CParticleManager.h"

#include <cmath>

#include "engine/once.h"
#include "fswth/effects/CTumbleWeed.h"
#include "fswth/effects/particles/CParticleDesc.h"
#include "fswth/effects/particles/CParticleEffect.h"
#include "fswth/effects/particles/CParticleEmitter.h"
#include "fswth/effects/particles/CParticleMaterial.h"
#include "fswth/effects/particles/CParticleWind.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/objects/flags/CFlagManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/runtime/ahead.h"
#include "fswth/runtime/local_players.h"
#include "fswth/utility/CBitStream.h"
#include "platform/prefetch.h"

namespace fswth {

CParticleManager &CParticleManager::Get() {
    return fsw::Once([]() -> auto & {
        static CParticleManager manager;
        return manager;
    });
}

CParticleManager::CParticleManager() : _iUpdatedEffect(0) {
    CParticleRenderer::InitTables();
}

CParticleManager::~CParticleManager() {}

void CParticleManager::Cleanup() {
    Ahead::Get().Close();
    _kStaticEffects.ReleaseAll();
    _kEffects.ReleaseAll();
    _kPhysicalEffects.ReleaseAll();
    _kWinds.ReleaseAll();
    for (auto *node = _kDescriptors.Minimum(); node; node = node->Next())
        node->info->Cleanup();
    _kDescriptors.RemoveAll();
}

void CParticleManager::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_SAVE) {
        pStream->WriteBit(_kPhysicalEffects.GetCount() != 0);
        if (!_kPhysicalEffects.GetCount())
            return;
        pStream->WriteBits(static_cast<uint32_t>(_kPhysicalEffects.GetCount()), 8);
        for (auto it = _kPhysicalEffects.GetHead(); it; ++it) {
            const ZeroVector4 &position = (*it)->_WorldMtx.posit___;
            pStream->WriteVector3(ZeroVector3(position.x, position.y, position.z));
            pStream->WriteCRC((*it)->GetDescCRC());
            (*it)->Save(pStream);
        }
    } else if (pass == LSP_LOAD && pStream->ReadBit()) {
        for (uint32_t n = pStream->ReadBits(8); n > 0; n--) {
            const ZeroVector3 position = pStream->ReadVector3();
            CreatePhysicalEffect(pStream->ReadCRC(), position)->Load(pStream);
        }
    }
}

bool CParticleManager::TraceLine(const ZeroVector3 &kStart, const ZeroVector3 &kEnd, ZeroVector3 *pIntersection,
        ZeroVector3 *pNormal) {
    for (auto it = _kPhysicalEffects.GetHead(); it; ++it)
        if ((*it)->TraceLine(kStart, kEnd, pIntersection, pNormal))
            return true;
    return false;
}

CParticleDesc *CParticleManager::FindDescriptor(CRC crcEffect) {
    auto *node = _kDescriptors.Find(crcEffect);
    return node ? node->info : nullptr;
}

// An effect of a level file: it has 10 s behind it when the mission starts
bool CParticleManager::ParseAndCreate(WLDParticleEffect *pDesc) {
    CParticleEffect *effect = CreateEffect(pDesc->desc, pDesc->matrix);
    effect->id = pDesc->name;
    _kStaticEffects.Append(effect);
    effect->AddRef();
    effect->EnableEnvironmentCollisions(static_cast<ECMODE>(pDesc->envCol));
    effect->EnableParticleCollisions(pDesc->prtCol);
    effect->EnableWindsEx(static_cast<WIND>(pDesc->windTypes), pDesc->windFactor);
    ZeroMatrix eye = GetIdentityMatrix();
    const ZeroVector4 &position = effect->_WorldMtx.posit___;
    eye.posit___.Set(position.x, position.y - 1.0f, position.z, 1.0f);
    float left = 10.0f;
    do {
        effect->Update(eye, 0.033333335f, left <= 0.033333335f);
        left -= 0.033333335f;
    } while (left > 0.0f);
    return true;
}

// The original writes this out in both kinds of effects
static void Fill(CParticleEffect *pEffect, CParticleDesc *pDesc, bool bPhysical) {
    for (; pDesc; pDesc = pDesc->GetChainedDesc()) {
        auto *emitter = new CParticleEmitter(pDesc, bPhysical);
        pEffect->AttachEmitter(emitter);
        if (CParticleDesc *nested = pDesc->GetNestedDesc())
            emitter->AttachNestedEmitter(new CParticleEmitter(nested, bPhysical));
    }
    pEffect->Setup();
}

static ZeroMatrix At(const ZeroVector3 &kPosition) {
    ZeroMatrix matrix = GetIdentityMatrix();
    matrix.posit___.Set(kPosition.x, kPosition.y, kPosition.z, 1.0f);
    return matrix;
}

CParticleEffect *CParticleManager::CreateEffect(CRC crcEffect, const ZeroVector3 &kPosition) {
    return CreateEffect(crcEffect, At(kPosition));
}

CParticleEffect *CParticleManager::CreateEffect(CRC crcEffect, const ZeroVector3 &kPosition,
        const ZeroVector3 &kDirection) {
    if (kDirection.GetLength() < 0.01f)
        return CreateEffect(crcEffect, kPosition);
    ZeroVector3 front;
    if (std::fabs(kDirection.y) >= 0.9f) {
        front = kDirection % ZeroVector3(1.0f, 0.0f, 0.0f);
        front.NormalizeFast();
    } else {
        front = kDirection % ZeroVector3(0.0f, 1.0f, 0.0f);
        front.NormalizeFast();
        front = front % kDirection;
    }
    return CreateEffect(crcEffect,
            NormalMatrix(ZeroVector4(front, 1.0f), ZeroVector4(kDirection, 1.0f), ZeroVector4(kPosition, 1.0f)));
}

CParticleEffect *CParticleManager::CreateEffect(CRC crcEffect, const ZeroMatrix &kMatrix) {
    Ahead::Get().Close();
    CParticleDesc *desc = FindDescriptor(crcEffect);
    auto *effect = new CParticleEffect();
    effect->SetMatrix(kMatrix);
    effect->UpdateWorldMatrix(true);
    _kEffects.Append(effect);
    Fill(effect, desc, false);
    return effect;
}

CParticleEffect *CParticleManager::CreateEffect(CRC crcEffect, ZeroObject *pParent, const ZeroVector3 &kOffset) {
    return CreateEffect(crcEffect, pParent, At(kOffset));
}

CParticleEffect *CParticleManager::CreateEffect(CRC crcEffect, ZeroObject *pParent, const ZeroMatrix &kMatrix) {
    CParticleEffect *effect = CreateEffect(crcEffect, kMatrix);
    effect->Attach(pParent);
    return effect;
}

// Its particles are part of the game (smoke that hides, for one), so they do not depend on what is looked at
CParticleEffect *CParticleManager::CreatePhysicalEffect(CRC crcEffect, const ZeroVector3 &kPos) {
    Ahead::Get().Close();
    CParticleDesc *desc = FindDescriptor(crcEffect);
    auto *effect = new CParticleEffect();
    effect->SetMatrix(At(kPos));
    effect->UpdateWorldMatrix(true);
    _kPhysicalEffects.Append(effect);
    Fill(effect, desc, true);
    return effect;
}

CParticleAmbientWind *CParticleManager::CreateAmbientWind(float fFocusAngle, float fAngleVariance, float fMinSpeed,
        float fMaxSpeed, float fSpeedVariance, float fGustFrequency) {
    CFlagManager::Get()._AmbientWindAngle = fFocusAngle;
    CTumbleWeedEmitter::s_AmbientWindAngle = fFocusAngle;
    auto *wind = new CParticleAmbientWind(fFocusAngle, fAngleVariance, fMinSpeed, fMaxSpeed, fSpeedVariance,
            fGustFrequency);
    _kWinds.Append(wind);
    return wind;
}

CParticleDirectionalWind *CParticleManager::CreateDirectionalWind(const ZeroVector3 &kDirection) {
    auto *wind = new CParticleDirectionalWind(kDirection);
    _kWinds.Append(wind);
    return wind;
}

CParticleExplosionWind *CParticleManager::CreateExplosionWind(const ZeroVector3 &kPosition, float fRadius,
        float fLifetime) {
    auto *wind = new CParticleExplosionWind(kPosition, fRadius, fLifetime);
    _kWinds.Append(wind);
    return wind;
}

// One in the same place starts over
CParticleTunnelWind *CParticleManager::CreateTunnelWind(const ZeroVector3 &kStart, const ZeroVector3 &kEnd,
        float fRadius, const ZeroVector3 &kDirection, float fTimeVariant, float fLifetime,
        CParticleTunnelWind::MODE eMode) {
    for (auto it = _kWinds.GetHead(); it; ++it) {
        // The original asks for the type, which the helicopters' winds have too, and then reads behind their end
        auto *wind = dynamic_cast<CParticleTunnelWind *>(*it);
        if (!wind || wind->GetMode() != eMode)
            continue;
        const ZeroVector3 start = wind->GetStart() - kStart, end = wind->GetEnd() - kEnd;
        if ((start ^ start) > 0.0625f || (end ^ end) > 0.0625f)
            continue;
        wind->AddRef();
        wind->Restart();
        return wind;
    }
    auto *wind = new CParticleTunnelWind(kStart, kEnd, fRadius, kDirection, fTimeVariant, fLifetime, eMode);
    _kWinds.Append(wind);
    return wind;
}

CParticleHelicopterWind *CParticleManager::CreateHelicopterWind(const ZeroVector3 &kStart, const ZeroVector3 &kEnd,
        float fRadius) {
    auto *wind = new CParticleHelicopterWind(kStart, kEnd, fRadius);
    _kWinds.Append(wind);
    return wind;
}

void CParticleManager::Setup(CParticleDesc *pDescriptors, int nDescriptors) {
    for (int i = 0; i < nDescriptors; i++) {
        CParticleDesc *desc = &pDescriptors[i];
        if (const CRC geometry = desc->GetGeometryCRC(); geometry.crc) {
            const int type = desc->GetGeometryType();
            desc->_pRenderer = nullptr;
            if (type == 0)
                desc->SetMesh(geometry);
            else if (type == 1)
                desc->SetTexture(geometry);
        }
        _kDescriptors.Insert(desc, desc->GetNameCRC());
    }
}

// What the winds would do to a particle of this size in a second
ZeroVector3 CParticleManager::CalcWind(const ZeroVector3 &kPosition, float fSize) const {
    CParticle particle{};
    particle._kPosition = kPosition;
    particle._fSize = fSize;
    for (auto *node = _kWinds.GetFirst(); node; node = node->GetNext())
        node->info->UpdateParticle(&particle, 1.0f);
    return particle._kExternalVelocity;
}

bool CParticleManager::IsEffectAttached(CParticleEffect *pEffect) const {
    return _kEffects.Find(pEffect) || _kPhysicalEffects.Find(pEffect);
}

void CParticleManager::Update(float dt) {
    Ahead::Get().Close();
    for (auto it = _kWinds.GetHead(); it;) {
        CParticleWind *wind = *it++;
        if (!wind->Update(dt)) {
            _kWinds.Remove(wind);
            wind->Release();
        }
    }
    // Fewer particles far away, and less exact ones behind the camera: with several players the nearest of those who may
    // see the effect counts, or the nearest of all
    const auto cameraOf = [](const CParticleEffect &effect) -> const ZeroMatrix & {
        const ZeroMatrix *best = nullptr;
        float least = 0.0f;
        bool front = false;
        local_players::ForEach([&] {
            const ZeroMatrix &camera = ZeroVideo::GetVideo()->GetCamera()->_WorldMtx;
            const ZeroVector3 way = ZeroVector3(effect._WorldMtx.posit___) - ZeroVector3(camera.posit___);
            const bool ahead = (way ^ ZeroVector3(camera.front___)) >= -effect._LocalMtx.size.w;
            if (const float distance = way.GetLengthSq(); !best || (ahead == front ? distance < least : ahead)) {
                best = &camera;
                least = distance;
                front = ahead;
            }
        });
        return *best;
    };
    const auto update = [dt, &cameraOf](ZeroList<CParticleEffect *> &kList, CParticleEffect *pEffect, bool bExtents) {
        if (pEffect->GetRefCount() - (pEffect->parent ? 1 : 0) < 2 && pEffect->GetStopTime() > 900.0f)
            pEffect->Kill();  // nobody has it any more, and it would go on for ever
        if (pEffect->Update(cameraOf(*pEffect), dt, bExtents))
            return;
        if (pEffect->parent)
            pEffect->Detach();
        kList.Remove(pEffect);
        pEffect->Release();
    };
    // Each effect gets its bounds anew when it is its turn
    const auto effects = static_cast<unsigned int>(_kEffects.GetCount());
    _iUpdatedEffect = effects ? (_iUpdatedEffect + 1) % effects : 0;
    int more = 5;
    unsigned int index = 0;
    for (auto it = _kEffects.GetHead(); it; index++) {
        CParticleEffect *effect = *it++;
        fsw::PrefetchAll(it ? *it : nullptr);
        if (effect->IsManualUpdate() && effect->GetRefCount() > 1)
            continue;
        const bool turn = _iUpdatedEffect == index;
        if (more-- > 0 && turn)
            _iUpdatedEffect = (_iUpdatedEffect + 1) % effects;
        update(_kEffects, effect, turn);
    }
    for (auto it = _kPhysicalEffects.GetHead(); it;) {
        CParticleEffect *effect = *it++;
        if (!effect->IsManualUpdate() || effect->GetRefCount() < 2)
            update(_kPhysicalEffects, effect, true);
    }
}

void CParticleManager::PreRender(ZeroCamera *pCamera) {
    ZeroVideo *video = ZeroVideo::GetVideo();
    ZeroPointLight *lights[4] = {};
    video->SubmitLighting(lights);
    video->_Lighting[video->_nLighting]._SunColor = video->_SunColor;  // inlined
    for (auto it = _kEffects.GetHead(); it; ++it)
        (*it)->PreRender(pCamera);
    for (auto it = _kPhysicalEffects.GetHead(); it; ++it)
        (*it)->PreRender(pCamera);
}

void CParticleManager::Render() {
    ZeroCamera *camera = ZeroVideo::GetVideo()->GetCamera();
    uint32_t number = 0;
    for (ZeroList<CParticleEffect *> *effects : {&_kEffects, &_kPhysicalEffects})
        for (auto it = effects->GetHead(); it; ++it) {
            (*it)->_nSheet = number++;
            (*it)->Render(camera);
        }
}

int CParticleManager::CountPostRender() {
    int count = 0;
    if (!CParticleHeatTextureRenderer::Get())
        return 0;
    for (auto it = _kEffects.GetHead(); it; ++it)
        count += (*it)->GetPostRenderParticleCount();
    for (auto it = _kPhysicalEffects.GetHead(); it; ++it)
        count += (*it)->GetPostRenderParticleCount();
    return count;
}

void CParticleManager::PostRender(ZeroCamera *pCamera) {
    CParticleHeatTextureRenderer *renderer = CParticleHeatTextureRenderer::Get();
    if (!renderer || !renderer->BeginRenderImmediate(CountPostRender()))
        return;
    for (auto it = _kEffects.GetHead(); it; ++it)
        (*it)->PostRender(pCamera);
    for (auto it = _kPhysicalEffects.GetHead(); it; ++it)
        (*it)->PostRender(pCamera);
    renderer->EndRenderImmediate();
}

ZeroList<CParticleWind *> &CParticleManager::GetWindList() {
    return _kWinds;  // inlined
}

CParticleEffect *CParticleManager::GetStaticEffect(CRC name) {
    for (auto it = _kStaticEffects.GetHead(); it; ++it)  // inlined
        if ((*it)->id == name)
            return *it;
    return nullptr;
}

}  // namespace fswth
