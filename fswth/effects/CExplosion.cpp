#include "fswth/effects/CExplosion.h"

#include <algorithm>
#include <cmath>

#include "fswth/ai/CAIBreachManager.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIRoomManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/vo/CAIVOManager.h"
#include "fswth/camera/CameraAfterEffects.h"
#include "fswth/camera/CameraTune.h"
#include "fswth/effects/CBirdEmitter.h"
#include "fswth/effects/CDeadGuy.h"
#include "fswth/effects/CDecalManager.h"
#include "fswth/effects/particles/CParticleEffect.h"
#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/hud/dpadguide/CHUDDPad.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/input/InputSysRumble.h"
#include "fswth/libraries/physics/World.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/main/GameWorld.h"
#include "fswth/managers/CEffectsManager.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/physics/CHavokBody.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/runtime/local_players.h"
#include "fswth/script/gameplayobjects/CSoldierStorage.h"
#include "fswth/script/triggers/CExplosionTrigger.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/sound/CSoundSource.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

static float fForceScale = 150.0f;

CRC CExplosion::s_crcGrenadeParticleEffects[3] = {"m67_explosion", "m67_explosion_air", "m67_explosion_air"};
CRC CExplosion::s_crcShellParticleEffect("tank_building_explosion");
CRC CExplosion::s_crcMortarParticleEffect("Mortar_explosion_ground");
CRC CExplosion::s_crcAirstrikeParticleEffect("Airstrike_explosion");
CRC CExplosion::s_crcBradleyShellParticleEffect("bradley_explosion");
CRC CExplosion::s_crcRPGParticleEffects[2] = {"RPG_explosion_air", "RPG_explosion_ground"};
CRC CExplosion::s_crcM67GrenadeSound("Weapons::wpn_m67_grenade_expl");
CRC CExplosion::s_crcM203GrenadeSound("Weapons::wpn_m203_grenade_expl");
CRC CExplosion::s_crcT72ShellSound("Weapons::wpn_m67_grenade_expl");
CRC CExplosion::s_crcBradleyShellSound("Weapons::wpn_bradley_maingun_explosion");

bool CExplosion::Setup() {
    return true;
}

bool CExplosion::CreateExplosion(const ZeroVector3 &kPos, CExplosion::TYPE eType, CExplosion::FLAGS eFlags,
        CCore *pOwner, ZeroVector3 kDirection, CRC crcParticleName, CRC crcSoundName) {
    CExplosion *p = new CExplosion(kPos);
    p->_kDirection = kDirection;
    p->_pOwner = pOwner;
    p->_eType = eType;
    p->_bCone = true;
    p->_bInstaDeath = true;
    p->_eDamageScoreType = DAMAGE_ST_UNKNOWN;
    p->_eFlags = eFlags;
    const auto Set = [p](float radius, CRC particles, CRC sound, float wind, float bodies, float breakables,
                             float rumble) {
        p->_fRadius = radius;
        p->_crcParticleEffect = particles;
        p->_decalMotif = DECALMOTIF_SCORCHMARK;
        p->_crcSound = sound;
        p->_fWindFactor = wind;
        p->_fRigidBodyFactor = bodies;
        p->_fBreakableFactor = breakables;
        p->_fRumbleFactor = rumble;
    };
    const ZeroVector3 kDown(0.0f, -1.0f, 0.0f);
    // Off the wall that it hit
    const auto Back = [&] { p->_kPos -= kDirection.GetNormalize() * 0.05f; };
    switch (eType) {
    case TYPE_M67GRENADE:
    case TYPE_M67GRENADE_AIR:
    case TYPE_AIRSTRIKE:
        if (eType != TYPE_M67GRENADE_AIR)
            p->_kDirection = kDown;
        Set(9.0f,
                eType == TYPE_AIRSTRIKE ? s_crcAirstrikeParticleEffect
                                        : s_crcGrenadeParticleEffects[eType != TYPE_M67GRENADE],
                s_crcM67GrenadeSound, 2.0f, 4.0f, 2.0f, 5.0f);
        p->_bInstaDeath = false;
        p->_eDamageScoreType = DAMAGE_ST_GRENADE;
        break;
    case TYPE_M203GRENADE:
    case TYPE_M203GRENADE_AIR:
        if (eType == TYPE_M203GRENADE)
            p->_kDirection = kDown;
        Set(9.0f, s_crcGrenadeParticleEffects[2], s_crcM67GrenadeSound, 2.0f, 2.0f, 2.0f, 5.0f);
        Back();
        p->_bCone = false;
        p->_bInstaDeath = false;
        p->_eDamageScoreType = DAMAGE_ST_GRENADE;
        break;
    case TYPE_T72SHELL:
        Set(10.0f, s_crcShellParticleEffect, s_crcM67GrenadeSound, 3.0f, 4.0f, 3.0f, 10.0f);
        p->_eDamage = DAMAGE_ARMORED;
        p->_bCone = false;
        p->_eDamageScoreType = DAMAGE_ST_TANKSHELL;
        break;
    case TYPE_BRADLEYSHELL:
        Set(9.0f, s_crcBradleyShellParticleEffect, s_crcBradleyShellSound, 2.0f, 4.0f, 0.6f, 5.0f);
        Back();
        p->_eDamage = DAMAGE_ARMORED;
        p->_bCone = false;
        p->_bInstaDeath = false;
        p->_eDamageScoreType = DAMAGE_ST_TANKSHELL;
        break;
    case TYPE_MORTAR:
    case TYPE_HARMLESS_MORTAR:
        Set(10.0f, s_crcMortarParticleEffect, s_crcM67GrenadeSound, 4.0f, 2.0f, 10.0f, 10.0f);
        p->_eDamage = DAMAGE_ARMORED;
        p->_bCone = false;
        if (eType == TYPE_HARMLESS_MORTAR)
            p->_eFlags = static_cast<FLAGS>(eFlags & ~FLAG_APPLYTOCHARACTERS);
        break;
    case TYPE_RPGGRENADE:
    case TYPE_RPGGRENADE_GROUND:
        if (eType == TYPE_RPGGRENADE_GROUND)
            p->_kDirection = kDown;
        Set(10.0f, s_crcRPGParticleEffects[eType != TYPE_RPGGRENADE], s_crcM67GrenadeSound, 4.0f, 3.0f, 2.5f, 10.0f);
        p->_eDamage = DAMAGE_ARMORED;
        p->_bCone = false;
        p->_bInstaDeath = false;
        p->_eDamageScoreType = DAMAGE_ST_RPG;
        break;
    case TYPE_INVISIBLE:
        Set(10.0f, CRC(), CRC(), 0.0f, 6.0f, 2.0f, 0.0f);
        p->_decalMotif = DECALMOTIF_NONE;
        break;
    default:
        delete p;
        return false;
    }
    if (crcSoundName != CRC())
        p->_crcSound = crcSoundName;
    if (crcParticleName != CRC())
        p->_crcParticleEffect = crcParticleName;
    if (p->_crcParticleEffect == CRC())
        p->_eFlags = static_cast<FLAGS>(p->_eFlags & ~FLAG_CREATEPARTICLES);
    if (p->_decalMotif == DECALMOTIF_NONE)
        p->_eFlags = static_cast<FLAGS>(p->_eFlags & ~FLAG_CREATESCORCHMARK);
    CExplosionTrigger::AddExplosion(new CExplosionTrigger::ListenerItem{
            p->_kPos, p->_fRadius * p->_fRadius, 0.5f, eType, pOwner});
    CEffectsManager::Get().AttachEffect(p);
    if (eType != TYPE_INVISIBLE) {
        CSceneLight *pLight = CSceneManager::Get().CreateLight(ZeroColorValue(1.5f, 1.0f, 0.3f, 1.0f), nullptr, kPos,
                5.0f, 1.0f);
        if (pLight) {
            pLight->_bAffectDynamic = true;
            pLight->_bAffectStatic = true;
        }
    }
    CBirdEmitter::GrenadeNotifyAll(kPos);
    CAICell *pCell = CAICellmap::Get().GetCell(kPos, nullptr, 2.0f);
    if (pCell && (pCell->_Flags & 0x100))
        CSpawnManager::Get().ExplosionNotify(pCell, pOwner);
    return true;
}

CExplosion::CExplosion(const ZeroVector3 &kPos)
    : _fAge(0.0f), _fMaxAge(0.5f), _lFrame(0), _eType(), _kPos(kPos), _kDirection(0.0f, 0.0f, 0.0f), _fRadius(5.0f),
      _eFlags(FLAG_NONE), _decalMotif(DECALMOTIF_NONE), _eDamage(DAMAGE_NORMAL), _eDamageScoreType(),
      _pOwner(nullptr), _bCone(false), _bInstaDeath(false), _fWindFactor(1.0f), _fRigidBodyFactor(1.0f),
      _fCharacterFactor(1.0f), _fBreakableFactor(1.0f), _fBreakableRadius(0.5f), _fRumbleFactor(1.0f) {}

CExplosion::~CExplosion() {}

bool CExplosion::Update(float fDelta) {
    const int frame = _lFrame++;
    if (frame == 0) {
        if (_eFlags & FLAG_CREATEPARTICLES)
            CreateParticles();
        if (_eFlags & FLAG_CREATESCORCHMARK)
            CreateScorchMark();
        if (_eFlags & FLAG_CREATEWIND)
            CreateWind();
        if (_eFlags & FLAG_PLAYSOUND)
            PlaySound();
        bool bOwnVehicle = false;
        if (_eFlags & FLAG_APPLYTOBREAKABLES)
            bOwnVehicle = DamageBreakables();
        if (_eFlags & FLAG_APPLYTOCHARACTERS)
            InflictDamage();
        if (_eFlags & FLAG_RUMBLE)
            Rumble(bOwnVehicle);
        return true;
    }
    // The dead of the first picture have their places by now
    if (frame == 1) {
        if (_eFlags & FLAG_APPLYTOCHARACTERS)
            BodyChunks();
        return true;
    }
    const float age = _fAge;
    _fAge += fDelta;
    if (age >= _fMaxAge)
        return false;
    if (_eFlags & FLAG_APPLYTORIGIDBODIES)
        ApplyForce(fDelta, 1.0f - (_fMaxAge > 0.0f ? age / _fMaxAge : 0.0f));
    return true;
}

void CExplosion::Render(ZeroCamera *pCamera) {}

void CExplosion::CreateParticles() {
    if (CParticleEffect *pEffect = CParticleManager::Get().CreateEffect(_crcParticleEffect, _kPos, -_kDirection))
        pEffect->EnableWinds(0.0f);
}

void CExplosion::CreateWind() {
    CParticleManager::Get().CreateExplosionWind(_kPos, _fWindFactor * _fRadius, _fMaxAge);
}

void CExplosion::CreateScorchMark() {
    if (_decalMotif == DECALMOTIF_NONE)
        return;
    const ZeroVector3 kTo =
            _kPos + (_kDirection.GetLengthSq() > 0.0f ? _kDirection : ZeroVector3(0.0f, 1.0f, 0.0f));
    CDecalManager::s_singleton.PutDecal(_kPos, kTo, 2.5f, DECALGROUP_MISC, _decalMotif, 0.3f, false);
}

void CExplosion::PlaySound() {
    const CHavokManager &havok = CHavokManager::Get();
    const ZeroVector3 &a = havok._kWorldMin, &b = havok._kWorldMax;
    if (_kPos.x < a.x || _kPos.x > b.x || _kPos.y < a.y || _kPos.y > b.y || _kPos.z < a.z || _kPos.z > b.z)
        return;
    if (!CSoundEngine::_pInstance)
        return;
    if (CSoundSource *pSource = CSoundEngine::_pInstance->GetTemp3DSource(_kPos, SOUNDSOURCEPRIORITY_MEDIUM))
        pSource->Play(_crcSound);
}

// Pushes what lies in a box around the place away from it, the less the farther and the later
void CExplosion::ApplyForce(float fDelta, float fForceFactor) {
    const float reach = _fBreakableRadius * _fRadius, half = reach * 0.5f;
    hkAabbPhantom *pPhantom = new hkAabbPhantom(
            hkAabb(hkVector4(_kPos.x - half, _kPos.y - half, _kPos.z - half),
                    hkVector4(_kPos.x + half, _kPos.y + half, _kPos.z + half)),
            0x12);
    hkWorld *pWorld = CHavokManager::Get()._pHKWorld;
    pWorld->addPhantom(pPhantom);
    const std::vector<hkCollidable *> kFound = pPhantom->getOverlappingCollidables();
    for (hkCollidable *pCollidable : kFound) {
        const hkShape *pShape = pCollidable->m_shape;
        if (!pShape || pShape->getType() == HK_SHAPE_PLANE || pShape->getType() == HK_SHAPE_SPHERE)
            continue;
        CHavokBody *pBody = dynamic_cast<CHavokBody *>(pCollidable->m_owner);
        if (!pBody)
            continue;
        if (pBody->_pReference)
            CHavokUtils::ActivateExplosion(pBody->_pReference);
        else
            CHavokUtils::ActivateExplosion(pBody);
        if (pBody->isFixedOrKeyframed())
            continue;
        const hkVector4 &t = pBody->getTransform().m_translation;
        const ZeroVector3 kCentre(t.x, t.y, t.z), kAway = kCentre - _kPos;
        hkAabb kBox;
        pShape->getAabb(hkTransform(), 0.01f, kBox);
        const ZeroVector3 kSize(kBox.m_max.x - kBox.m_min.x, kBox.m_max.y - kBox.m_min.y, kBox.m_max.z - kBox.m_min.z);
        const float radius = kSize.GetLength() * 0.5f;
        const float distanceSq = kAway.GetLengthSq() - radius * radius;
        if (distanceSq > reach * reach)
            continue;
        const ZeroVector3 kWay = kAway.GetNormalize();
        const float force =
                (reach - std::sqrt(std::fmax(distanceSq, 0.0f))) / reach * fForceScale * _fRigidBodyFactor;
        const ZeroVector3 kAt = kCentre - kWay * radius,
                          kPush = kWay * ((pBody->getMass() * 5.0f
                                  + force) * fForceFactor * fForceFactor * fForceFactor);
        pBody->activate();
        pBody->applyForce(fDelta, hkVector4(kPush.x, kPush.y, kPush.z), hkVector4(kAt.x, kAt.y, kAt.z));
    }
    pWorld->removePhantom(pPhantom);
    pPhantom->removeReference();
}

void CExplosion::InflictDamage() {
    int victims = 0;
    ZeroList<CCore *> kSoldiers;
    CAIManager::Get().GetHumanTargetList(kSoldiers);
    for (auto it = kSoldiers.GetHead(); it;) {
        CAIActor *pActor = (*it++)->_pActor;
        CAISoldier *pSoldier = pActor ? pActor->GetSoldierPtr() : nullptr;
        if (!pSoldier || !pSoldier->_bActive || pSoldier->IsOut())
            continue;
        const ZeroVector3 kHead = pSoldier->_pSoldier->GetHeadPos();
        const float x = _kPos.x - kHead.x, z = _kPos.z - kHead.z, distanceSq = x * x + z * z;
        if (distanceSq > _fRadius * _fRadius)
            continue;
        const float distance = std::sqrt(distanceSq) / _fRadius;
        if (g_bAIPanic)
            pSoldier->_VOStress =
                    std::clamp(CAITuning::Get().VO_STRESS_EXPLOSION + pSoldier->_VOStress, 0.0f, 100.0f);
        CAIVOManager::Get().MicroEvent(VOMICROEVENT_PROJECTILE, pSoldier->_pCore);
        // Cover helps, but not next to a big one
        if ((!_bInstaDeath || _fCharacterFactor * distance >= 0.5f)
                && CHavokUtils::CastRay(_kPos + ZeroVector3(0.0f, _bCone ? 0.5f : 0.0f, 0.0f), kHead,
                        HK_LAYER_RAYCAST_DEFAULT, 0))
            continue;
        if (pSoldier->_pSoldier->_bIsInvincible)
            continue;
        if (_fCharacterFactor * distance < 0.25f) {
            CWeapon::BulletHit(pSoldier, _pOwner, nullptr, 9, nullptr, _eDamageScoreType);
            victims++;
            continue;
        }
        CBulletHitResult result = {};
        CWeapon::BulletHit(pSoldier, _pOwner, nullptr, 8, &result, _eDamageScoreType);
        if (result._DmgState == DMG_IMMOBILE || result._DmgState == DMG_DEAD)
            victims++;
    }
    if (CAICell *pCell = CAICellmap::Get().GetCell(_kPos, nullptr, 2.0f)) {
        if (CAIRoom *pRoom = CAIRoomManager::Get().FindRoom(pCell)) {
            for (auto it = CAIBreachManager::Get()._Breaches.GetHead(); it; ++it) {
                if ((*it)._pRoom == pRoom) {
                    (*it).ResolveGrenade();
                    break;
                }
            }
        }
    }
    if (_pOwner)
        CScoreManager::Get().TryNewMax(0xb, _pOwner->_cFaction, victims);
}

static void BoxDistance(const float fPos, const float fSize, float &fCurrentDistance, bool &bInside) {
    if (fPos >= -fSize && fPos <= fSize)
        return;
    fCurrentDistance = std::fmax(fCurrentDistance, std::fabs(fPos) - fSize);
    bInside = false;
}

// True when the vehicle that the player sees was hit
bool CExplosion::DamageBreakables() {
    bool bOwnVehicle = false;
    const float reach = _fBreakableRadius * _fRadius;
    for (auto *node = CPropManager::Get()._kDegradables.Minimum(); node; node = node->Next()) {
        CGameObject *pObject = node->info._pObject;
        const ZeroMatrix &kMatrix = pObject->_WorldMtx;
        const ZeroVector4 &kSize = node->info._kSize;
        const ZeroVector3 kCentre = kMatrix.TransformVector(node->info._kOffset), kAway = kCentre - _kPos;
        if (kAway.GetLengthSq() - kSize.w * kSize.w > reach * reach)
            continue;
        bool bInside = true;
        float distance = -3.4028235e+38f;
        BoxDistance(kAway ^ kMatrix.front___, kSize.x, distance, bInside);
        BoxDistance(kAway ^ kMatrix.up___, kSize.y, distance, bInside);
        BoxDistance(kAway ^ kMatrix.right___, kSize.z, distance, bInside);
        if (bInside)
            distance = 0.0f;
        if (distance > reach * 0.25f
                && CHavokUtils::CastRay(_kPos + ZeroVector3(0.0f, 0.5f, 0.0f), kCentre, HK_LAYER_RAYCAST_STATICONLY, 0))
            continue;
        const float most = _fBreakableFactor * 100.0f, damage = (1.0f - distance / reach) * most;
        pObject->ApplyDamage(_eDamage, static_cast<int>(damage < 1.0f ? 1.0f : std::fmin(damage, most)), _kPos,
                _eDamageScoreType, _pOwner);
        if (pObject->GetTypeID() != CVehicle::rtti.GetTypeID())
            continue;
        local_players::ForEach([&] {
            const CCore *pCore = CHUDCmd::Get()._pViewedCore;
            CAIVehicle *pVehicle = pCore && pCore->_pActor ? pCore->_pActor->GetVehiclePtr() : nullptr;
            if (pVehicle && pVehicle->GetVehicle() == pObject) {
                bOwnVehicle = true;
                CHUDDPad::Get()._fExplosionDamageTimer = 3.0f;
            }
        });
    }
    return bOwnVehicle;
}

void CExplosion::Rumble(bool bExtraRumble) {
    local_players::ForEach([&] { RumblePlayer(bExtraRumble); });
}

void CExplosion::RumblePlayer(bool bExtraRumble) {
    const float distanceSq =
            (ZeroVector3(ZeroVideo::GetVideo()->_pCamera->_WorldMtx.posit___) - _kPos).GetLengthSq();
    const float reach = _fRadius * _fRumbleFactor;
    if (distanceSq > reach * reach)
        return;
    const float strength = 1.0f - (bExtraRumble ? 0.0f : std::sqrt(distanceSq) / reach);
    g_CameraAfterEffects->_ExplosionMag =
            std::fmax(g_CameraAfterEffects->_ExplosionMag, strength * g_CameraTune._ExplosionMagnitude);
    g_InputSysRumbleManager->StartLinearFallofRumble(strength, 2.0f, strength, 3.0f);
}

void CExplosion::BodyChunks() {
    if (!CGameWorld::_bGoreOption)
        return;
    ZeroList<CCore *> kSoldiers;
    CAIManager::Get().GetHumanTargetList(kSoldiers);
    for (auto it = kSoldiers.GetHead(); it;) {
        CAIActor *pActor = (*it++)->_pActor;
        CAISoldier *pSoldier = pActor ? pActor->GetSoldierPtr() : nullptr;
        if (!pSoldier || !pSoldier->_bActive || !pSoldier->IsDead() || !pSoldier->_pSoldier)
            continue;
        // Who carries the flag stays whole
        CCore *pCore = pSoldier->_pCore;
        if (pCore->_pStorage && pCore->_pStorage->GetObjectCount(CBaseObject::FLAG))
            continue;
        const ZeroVector3 kPos = pSoldier->_pSoldier->_GroinPos;
        const float x = _kPos.x - kPos.x, z = _kPos.z - kPos.z, distance = std::sqrt(x * x + z * z) / _fRadius;
        if (distance > 1.0f || _fCharacterFactor * distance > 0.25f)
            continue;
        CEffectsManager::Get().CreateBodyChunks(kPos);
        CSpawnManager::Get().KillCore(pCore, true);
    }
    for (auto it = CDeadGuy::_deadGuyList.GetHead(); it;) {
        CDeadGuy *pDeadGuy = *it++;
        const ZeroVector3 kPos = pDeadGuy->_vPosition, kAway = kPos - _kPos;
        if (kAway.GetLength() > _fRadius * 0.5f || pDeadGuy->IsNearFlagObject())
            continue;
        CEffectsManager::Get().CreateBloodSplash(kPos, kAway.GetNormalize(), false);
        CEffectsManager::Get().CreateBodyChunks(kPos);
        CDeadGuy::DeleteDeadGuy(pDeadGuy);
    }
}

void CExplosion::NotifyProps() {}

}  // namespace fswth
