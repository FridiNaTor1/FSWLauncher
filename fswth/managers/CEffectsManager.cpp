#include "fswth/managers/CEffectsManager.h"

#include <algorithm>
#include <cmath>

#include "engine/once.h"
#include "fswth/effects/CBirdEmitter.h"
#include "fswth/effects/CBodyChunks.h"
#include "fswth/effects/CBulletStreak.h"
#include "fswth/effects/CCameraGFX.h"
#include "fswth/effects/CDecalManager.h"
#include "fswth/effects/CEffects.h"
#include "fswth/effects/CFly.h"
#include "fswth/effects/CGnat.h"
#include "fswth/effects/CShellCase.h"
#include "fswth/effects/CSimpleShadow.h"
#include "fswth/effects/particles/CParticleEffect.h"
#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/effects/xbeffects/HeatEffect.h"
#include "fswth/effects/xbeffects/MovieEffect.h"
#include "fswth/effects/xbeffects/WarmEffect.h"
#include "fswth/input/InputSysRumble.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/main/GameWorld.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/managers/CBulletManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/Sides.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/split_screen.h"
#include "fswth/sound/CSoundController.h"
#include "fswth/sound/CSoundCue.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/sound/CSoundSource.h"

namespace fswth {

bool CEffectsManager::s_DebugEffectsEnabled;

static float Random() {
    return CRandomManager::Get()._effectsRand.GetRandFloat();
}

CEffectsManager::CEffectsManager()
    : _nCurrentNumCollisions(0), _fCollisionRemoveWait(0.0f), _pShell(nullptr), _apTestEffects{},
      _bChooperRumbleOn(false), _pRumbleChopper(nullptr), _lpCylDesc(nullptr), _lpCylMtl(nullptr) {}

CEffectsManager::~CEffectsManager() {}

CEffectsManager &CEffectsManager::Get() {
    return fsw::Once([]() -> auto & {
        static CEffectsManager Manager;
        return Manager;
    });
}

bool CEffectsManager::Setup() {
    // By the numbers of the header; glass has no effect for small bullets, nor has flesh in BulletHit
    static const char *const names[NUM_PARTICLES] = {
        "bullet_hit_cement", "bullet_hit_metal", nullptr, "bullet_hit_wood", "bullet_hit_gravel", "bullet_hit_stone",
        "bullet_hit_cement_dark", "bullet_hit_concrete_red", "bullet_hit_concrete_yellow", "bullet_hit_flesh",
        "bullet_hit_water_gun", "bullet_hit_metal_hv", "bullet_hit_glass_hv", "bullet_hit_cement_hv",
        "bullet_hit_cement_dark_hv", "bullet_hit_concrete_red_hv", "bullet_hit_concrete_yellow_hv",
        "bullet_hit_wood_hv", "bullet_hit_stone_hv", "bullet_hit_dirt_hv", "bullet_hit_dirt_dark_hv",
        "bullet_hit_water_biggun", "dust_hit_s", "dust_hit_m", "dust_hit_l", "dust_hit_xl",
    };
    static const char *const tests[4] = {"testred.pse", "testgreen.pse", "testblue.pse", "testyellow.pse"};
    SetupCylinder();
    for (int i = 0; i < NUM_PARTICLES; ++i)
        _crcEffects[i] = names[i] ? CalcLowerCRC(names[i]) : CRC(0);
    _pShell = LoadMesh(nullptr, CalcLowerCRC("shell_case"), false);
    CCameraGFX::Get().Setup();
    XBWarmEffect::Get().Setup();
    CSimpleShadow::Get().Setup();
    XBMovieEffect::Get().Setup();
    _nCurrentNumCollisions = 20;
    _fCollisionRemoveWait = -4.0f;
    for (int i = 0; i < 4; ++i) {
        _apTestEffects[i] = nullptr;
        _crcTestEffects[i] = CalcLowerCRC(tests[i]);
    }
    return true;
}

void CEffectsManager::CleanUp() {
    CCameraGFX::Get().Cleanup();
    XBWarmEffect::Get().Cleanup();
    XBHeatEffect::Get().Cleanup();
    CSimpleShadow::Get().Cleanup();
    XBMovieEffect::Get().Cleanup();
    _effects.DeleteAll();
    _beffects.DeleteAll();
    if (_lpCylMtl)
        _lpCylMtl->Release();
    _lpCylMtl = nullptr;
    delete _lpCylDesc;
    _lpCylDesc = nullptr;
    _kShellList.ReleaseAll();
    if (_pShell)
        _pShell->Release();
    _pShell = nullptr;
    for (CParticleEffect *&pEffect : _apTestEffects) {
        if (!pEffect)
            continue;
        pEffect->Kill();
        pEffect->Release();
        pEffect = nullptr;
    }
    _kBodyChunksList.DeleteAll();
}

static void UpdateEffects(ZeroList<CEffect *> &kEffects, float t) {
    for (auto it = kEffects.GetHead(); it;) {
        CEffect *pEffect = *it;
        const bool alive = pEffect->Update(t);
        ++it;
        if (!alive) {
            kEffects.Remove(pEffect);
            delete pEffect;
        }
    }
}

void CEffectsManager::Update(float t) {
    CSimpleShadow::Get().Reset();
    CBirdEmitter::FrameTick();
    UpdateEffects(_effects, t);
    UpdateEffects(_beffects, t);
    for (auto it = _kBodyChunksList.GetHead(); it;) {
        CBodyChunks *pChunks = *it++;
        if (!pChunks->Update(t)) {
            _kBodyChunksList.Remove(pChunks);
            delete pChunks;
        }
    }
    CFly::CreateFlies(100);
    CFly::UpdateData(t);
    CGnat::CreateGnats(100);
    CGnat::UpdateData(t);
    // The oldest go when there are more than 75
    int nTooMany = _kShellList.GetCount() - 75;
    for (auto it = _kShellList.GetHead(); it; --nTooMany) {
        CShellCase *pShell = *it++;
        if (!pShell->Update(t, nTooMany > 0)) {
            _kShellList.Remove(pShell);
            pShell->Release();
        }
    }
    if (_bChooperRumbleOn && _pRumbleChopper) {
        local_players::ForEach([&] {
            const float fDistance = (ZeroVector3(ZeroVideo::GetVideo()->_pCamera->_WorldMtx.posit___) -
                    ZeroVector3(_pRumbleChopper->_WorldMtx.posit___)).GetLength();
            const float fStrength = fDistance >= 80.0f ? 0.0f : (1.0f - fDistance * 0.0125f) * 0.5f;
            g_InputSysRumbleManager->AdjustRumbleIntervalStrength(fStrength, fStrength);
        });
    }
}

void CEffectsManager::Render(ZeroCamera *pCam) {
    CSimpleShadow::Get().Render(pCam);
    for (auto it = _effects.GetHead(); it; ++it)
        (*it)->Render(pCam);
    CFly::RenderAll(pCam);
    CGnat::RenderAll(pCam);
}

void CEffectsManager::RenderBuffered(ZeroCamera *pCam) {
    ZeroVideo::GetVideo()->_nLighting = 0;
    for (auto it = _beffects.GetHead(); it; ++it)
        (*it)->Render(pCam);
    if (_pShell && _kShellList.GetCount()) {
        const Sides sides;
        const float reach = GetReach(*_pShell);
        for (auto it = _kShellList.GetHead(); it; ++it)
            if (!sides.IsBeside((*it)->_LocalMtx.posit___, reach))
                (*it)->Render(pCam, _pShell);
    }
}

static ZeroSphere UnitSphere(float radius) {
    return ZeroSphere(GetIdentityMatrix(), ZeroVector4(1.0f, 1.0f, 1.0f, radius));
}

// An effect that nobody looks at is not even begun
static void CreateVisibleEffect(CRC crcEffect, const ZeroMatrix &kMatrix, float radius) {
    if (!crcEffect.crc || !split_screen::Any([&] {
            return UnitSphere(radius).VisibilityTest(ZeroVideo::GetVideo()->_pCamera, kMatrix) >= 0;
        }))
        return;
    if (CParticleEffect *pEffect = CParticleManager::Get().CreateEffect(crcEffect, kMatrix)) {
        pEffect->_bOptimized = true;
        pEffect->EnableWinds(0.0f);
    }
}

bool CEffectsManager::FireGun(const ZeroVector3 &kFrom, const ZeroVector3 &kTo, bool bStreak, CRC crcEffect, bool,
        bool bFlash) {
    if ((kTo - kFrom).GetLength() < 0.01f)
        return false;
    if (bStreak)
        AttachEffect(new CBulletStreak(kFrom, kTo));
    ZeroVector3 front = kTo - kFrom;
    front.Normalize();
    ZeroVector3 right = front % ZeroVector3(0.0f, 1.0f, 0.0f);
    right.Normalize();
    CBirdEmitter::FireGunNotifyAll(kFrom);
    if (bFlash)
        CreateVisibleEffect(crcEffect, ZeroMatrix(ZeroVector4(front, 1.0f), ZeroVector4(right % front, 1.0f),
                ZeroVector4(right, 1.0f), ZeroVector4(kFrom, 1.0f)), 1.0f);
    // A bullet that flies past the camera
    const bool bPast = split_screen::Any([&] {
        const ZeroVector3 kCamera(ZeroVideo::GetVideo()->_pCamera->_WorldMtx.posit___);
        return (kFrom - kCamera).GetLength() > 2.0f && CBulletManager::Get().BulletSphereHit(kFrom, kTo, 6.0f, kCamera, nullptr);
    });
    if (bPast && CRandomManager::Get()._effectsRand.GetRand() < 0x55555555u)
        CSoundEngine::_pInstance->Play(CRC(0xd230488d));
    return true;
}

void CEffectsManager::BulletHit(const ZeroVector3 &kFrom, const ZeroVector3 &kTo, const ZeroVector3 &,
        HK_MATERIAL eMaterial, float fHitRadius, bool bPlaySound) {
    struct Hit {
        int effect, heavy;  // of a rifle, of something big
        const char *sound;
    };
    static const Hit hits[] = {
        {BULLET_HIT_METAL, BULLET_HIT_HV_METAL, "weapons::wpn_bullet_hits_metal"},
        {BULLET_HIT_METAL, BULLET_HIT_HV_METAL, "weapons::wpn_bullet_hits_metal_hollow"},
        {BULLET_HIT_GLASS, BULLET_HIT_HV_GLASS, "weapons::wpn_bullet_hits_glass"},
        {BULLET_HIT_CEMENT, BULLET_HIT_HV_CEMENT, "weapons::wpn_bullet_hits_gravel"},
        {BULLET_HIT_CEMENT_DARK, BULLET_HIT_HV_CEMENT_DARK, "weapons::wpn_bullet_hits_gravel"},
        {BULLET_HIT_CONCRETE_RED, BULLET_HIT_HV_CONCRETE_RED, "weapons::wpn_bullet_hits_gravel"},
        {BULLET_HIT_CONCRETE_YELLOW, BULLET_HIT_HV_CONCRETE_YELLOW, "weapons::wpn_bullet_hits_gravel"},
        {BULLET_HIT_WOOD, BULLET_HIT_HV_WOOD, "weapons::wpn_bullet_hits_wood"},
        {BULLET_HIT_WOOD, BULLET_HIT_HV_WOOD, "weapons::wpn_bullet_hits_wood"},
        {BULLET_HIT_STONE, BULLET_HIT_HV_STONE, "weapons::wpn_bullet_hits_tile"},
        {-1, -1, nullptr},
        {BULLET_HIT_GRAVEL, BULLET_HIT_HV_DIRT, "weapons::wpn_bullet_hits_dirt"},
        {BULLET_HIT_CEMENT_DARK, BULLET_HIT_HV_DIRT_DARK, "weapons::wpn_bullet_hits_dirt"},
        {-1, -1, nullptr},
        {-1, -1, nullptr},
        {BULLET_HIT_WATER, BULLET_HIT_HV_WATER, "weapons::bullet_hits_water"},
    };
    static_assert(std::size(hits) == HK_MATERIAL_COUNT);
    if ((kFrom - kTo).GetLength() < 0.01f)
        return;
    ZeroVector3 front = kFrom - kTo;
    front.Normalize();
    const ZeroVector3 up(0.0f, 1.0f, 0.0f);
    CBirdEmitter::BulletHitNotifyAll(kTo);
    CDecalManager &kDecals = CDecalManager::s_singleton;
    kDecals.PutDecal(kFrom, kTo - front, Random() * fHitRadius * 0.3f + fHitRadius, DECALGROUP_BULLETHOLE,
            DECALMOTIF_GET_FROM_MATERIAL, 0.3f, false);
    if (Random() < 0.1f)
        kDecals.PutDecal(kFrom, kTo - front, (Random() + 1.0f) * 0.25f, DECALGROUP_BULLETDIRT,
                DECALMOTIF_GET_FROM_MATERIAL, 0.3f, false);
    const Hit hit = eMaterial >= HK_MATERIAL_METAL && eMaterial <= HK_MATERIAL_COUNT ?
            hits[eMaterial - HK_MATERIAL_METAL] : Hit{-1, -1, nullptr};
    const int effect = fHitRadius > 0.1f ? hit.heavy : hit.effect;
    CreateVisibleEffect(effect < 0 ? CRC(0) : _crcEffects[effect], ZeroMatrix(ZeroVector4(front, 0.0f),
            ZeroVector4(up, 0.0f), ZeroVector4(front % up, 1.0f), ZeroVector4(kTo, 1.0f)), 1.7320508f);
    if (hit.sound && bPlaySound && CSoundEngine::_pInstance->GetMemoryLoad() < 0.75f)
        CSoundEngine::_pInstance->GetTemp3DSource(kTo, SOUNDSOURCEPRIORITY_MEDIUM)->Play(CalcLowerCRC(hit.sound));
}

void CEffectsManager::CreateBloodSplash(const ZeroVector3 &hitPos, const ZeroVector3 &bulletDir, bool) {
    if (!CGameWorld::_bGoreOption)
        return;
    CDecalManager &kDecals = CDecalManager::s_singleton;
    kDecals.PutDecal(hitPos + bulletDir * 0.5f, hitPos + bulletDir * 4.0f - ZeroVector3(0.0f, 0.1f, 0.0f),
            Random() * 0.4f + 0.5f, DECALGROUP_MISC, DECALMOTIF_BLOODSPASH, 1.5f, true);
    kDecals.PutDecal(hitPos, hitPos - ZeroVector3(0.0f, 2.0f, 0.0f), Random() * 0.4f + 0.8f, DECALGROUP_MISC,
            DECALMOTIF_BLOODSPASH, 1.5f, true);
}

void CEffectsManager::CreateBodyChunks(const ZeroVector3 &kPos) {
    _kBodyChunksList.Append(new CBodyChunks(kPos));
}

bool CEffectsManager::CreateShell(const ZeroVector3 &kFrom, const ZeroVector3 &kFacing,
        const ZeroVector3 &kDirection, float fSpeed) {
    if (!_pShell)
        return false;
    _kShellList.Append(new CShellCase(kFrom, kFacing, kDirection, fSpeed));
    return true;
}

void CEffectsManager::HavokCollisionHit(CRC soundCRC, ZeroVector3 point, float relVel, float masses) {
    const float fSpeed = std::abs(relVel);
    CSoundEngine *pSound = CSoundEngine::_pInstance;
    if (pSound->GetStreamLoad() < 0.75f && pSound->GetMemoryLoad() < 0.5f) {
        if (CSoundController *pController =
                pSound->GetTemp3DSource(point, SOUNDSOURCEPRIORITY_MEDIUM)->PlayControlled(soundCRC)) {
            const float fForce = masses < 500.0f ? fSpeed * 0.2f : fSpeed * 0.1f * std::max(masses * 0.002f, 1.0f);
            pController->SetParameter("force", std::clamp(fForce, 0.0f, 1.0f));
            pController->Release();
        }
    }
    if (soundCRC.crc) {
        const bool heavy = masses >= 250.0f;
        const int effect = fSpeed < 2.0f ? (heavy ? COLLISION_M : COLLISION_S)
                : fSpeed < 6.0f ? (heavy ? COLLISION_L : COLLISION_S) : heavy ? COLLISION_XL : COLLISION_M;
        ZeroMatrix kMatrix = GetIdentityMatrix();
        kMatrix.posit___ = ZeroVector4(point, 1.0f);
        if (CParticleEffect *pEffect = CParticleManager::Get().CreateEffect(_crcEffects[effect], kMatrix)) {
            pEffect->_bOptimized = true;
            pEffect->EnableWinds(0.0f);
        }
    }
    if (masses > 100.0f && fSpeed > 2.0f) {
        local_players::ForEach([&] {
            const float fDistance =
                    (ZeroVector3(ZeroVideo::GetVideo()->_pCamera->_WorldMtx.posit___) - point).GetLength();
            const float fStrength = 0.5f - std::min(fDistance, 50.0f) * 0.01f;
            if (fStrength > 0.0f)
                g_InputSysRumbleManager->StartLinearFallofRumble(fStrength * 0.1f, 1.0f, fStrength, 0.3f);
        });
    }
}

void CEffectsManager::StartChopperRumble(ZeroObject *pChopper) {
    _bChooperRumbleOn = true;
    _pRumbleChopper = pChopper;
    local_players::ForEach([] { g_InputSysRumbleManager->StartRumbleInterval(0.0f, 0.0f, 0.03f); });
}

void CEffectsManager::StopChopperRumble() {
    _bChooperRumbleOn = false;
    _pRumbleChopper = nullptr;
    local_players::ForEach([] { g_InputSysRumbleManager->StopRumbleInterval(); });
}

void CEffectsManager::SetupCylinder() {
    static ZeroRenderState rs[5] = {ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1),
            ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_SRCBLEND, 0x302),
            ZeroRenderState(ZERO_RENDERSTATE_DESTBLEND, 0x303), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
    _lpCylMtl = ZeroVideo::GetVideo()->CreateMaterial(
            ZeroMaterialDesc(CalcLowerCRC("Effects::Cylinder"), AttribData(0), 0, nullptr, 0));
    _lpCylMtl->SetStateGroup(ZeroStateGroup::Create(8, rs, nullptr, nullptr, nullptr, nullptr));
    _lpCylDesc = new ZeroRenderDescriptor();
    for (int i = 0; i < 21; ++i) {
        const float angle = static_cast<float>(i) * 0.31415924f;
        const float x = i == 20 ? 1.0f : std::cos(angle), z = i == 20 ? 0.0f : std::sin(angle);
        _lpCylinderVerts[2 * i] = ZeroVector3(x, 0.0f, z);
        _lpCylinderVerts[2 * i + 1] = ZeroVector3(x, 1.0f, z);
    }
}

void CEffectsManager::RenderCylinder(ZeroVector3 &pos, ZeroColor &color0, float radius0, ZeroColor &color1,
        float radius1, float height) {
    _lpCylDesc->vertexCount = 42;
    _lpCylDesc->indexCount = 0;
    _lpCylDesc->format = 0x10;
    _lpCylDesc->primitive = ZERO_PRIMITIVE_TRIANGLESTRIP;
    ZeroVertexRecord rec;
    _lpCylDesc->Lock(1, rec);
    for (const ZeroVector3 &v : _lpCylinderVerts) {
        const bool low = v.y == 0.0f;
        const float radius = low ? radius0 : radius1;
        rec.AddVertexPos(v.x * radius + pos.x, v.y * height + pos.y, v.z * radius + pos.z);
        rec.AddVertexColor(low ? color0 : color1);
    }
    _lpCylDesc->Unlock();
    ZeroVideo *video = ZeroVideo::GetVideo();
    video->SetMatrices(&GetIdentityMatrix(), 1);
    video->Render(*_lpCylDesc, _lpCylMtl);
}

void CEffectsManager::AttachEffect(CEffect *pEffect) {
    _effects.Append(pEffect);  // inlined
}

void CEffectsManager::AttachBufferedEffect(CEffect *pEffect) {
    _beffects.Append(pEffect);
}

}  // namespace fswth
