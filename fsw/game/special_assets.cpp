#include "game/special_assets.h"

#include <cmath>

#include "effects/effects_manager.h"
#include "effects/particles.h"
#include "game/ai.h"
#include "game/camera.h"
#include "game/dev_protection.h"
#include "game/hud_widgets.h"
#include "game/movement_cursor.h"
#include "game/objects.h"
#include "game/physics.h"
#include "game/rules_manager.h"
#include "game/weapon.h"
#include "interface/crc.h"
#include "managers/random_manager.h"
#include "sound/sound_engine.h"

namespace fsw::game {

namespace {
constexpr uint32_t kIncoming = 0x218af3b9u;  // the shell whistle CMortarStrike::Update plays 0.3 s before a strike

void PlayCue(uint32_t cue) {
    auto* sound = CSoundEngine::Get();
    if (sound->IsSetUp() && sound->CheckCueExistance(cue)) sound->Play(cue, -1.0f, true);
}
}  // namespace

CSpecialAssetManager* CSpecialAssetManager::Get() {
    static CSpecialAssetManager manager;
    return &manager;
}

void CSpecialAssetManager::Reset() {
    m_assets.clear();
    strikeRadiusSet = false;
    strikeRadius = 0;
    whistleArmed = true;
    rangingFired = 0;
}

// 0x1a13e8 with the manager's actual attack point unset (Lesson5::SetupAirstrike sets it to the same locator).
void CSpecialAssetManager::CreateMortarAttack(const scene::Vec3& pos) {
    auto strike = std::make_unique<CMortarStrike>();
    strike->pos = pos;
    strike->scatter = 7.5f;
    strike->effect = CalcStrCRC("ChopperMissileExplosion");
    strike->state = CMortarStrike::Ranging;
    m_assets.push_back(std::move(strike));
}

void CSpecialAssetManager::Update(float dt) {
    for (size_t i = 0; i < m_assets.size();) {
        if (m_assets[i]->Update(dt)) {
            ++i;
            continue;
        }
        m_assets.erase(m_assets.begin() + long(i));
        // CSpecialAssetTrigger::SetCalled 0x2fe250 (false)
        CMovementCursor::Get()->supportRequested = false;
    }
}

// 0x12fcb0. Three ranging shots 15 m wide (a TankShot cue between them), one strike and a barrage of nine at the
// scatter radius; each shell 3 s (barrage 1 s) after the last, the whistle 0.3 s before. AfterRanging falls through
// into the Strike case, as in the original's jump table.
bool CMortarStrike::Update(float dt) {
    auto& m = *CSpecialAssetManager::Get();
    if (!m.strikeRadiusSet) {
        m.strikeRadius = scatter;
        m.strikeRadiusSet = true;
    }
    timer += dt;
    auto shell = [&](float wait) {
        if (wait - .3f < timer && m.whistleArmed) {
            PlayCue(kIncoming);
            m.whistleArmed = false;
        }
        if (!(wait < timer)) return false;
        m.whistleArmed = true;
        ShellStrike();
        timer = 0;
        return true;
    };
    switch (state) {
    case Done:
        return false;
    case Ranging:
        scatter = 15.0f;
        if (shell(delay)) {
            state = AfterRanging;
            ++m.rangingFired;
        }
        return true;
    case AfterRanging:
        if (pause < timer) {
            PlayCue(CalcStrCRC("ChapterSeven_TankShot_TL_2"));
            timer = 0;
            state = Ranging;
        }
        if (!(m.rangingFired < rangingShots)) {
            timer = 0;
            state = Strike;
        }
        [[fallthrough]];
    case Strike:
        scatter = m.strikeRadius;
        if (shell(delay)) state = AfterStrike;
        return true;
    case AfterStrike:
        if (pause < timer) {
            timer = 0;
            state = Barrage;
        }
        return true;
    case Barrage:
        if (shell(interval)) ++fired;
        if (barrage < fired) {
            m.whistleArmed = true;
            state = Done;
            return false;
        }
        return true;
    default:
        return true;
    }
}

// 0x12ffb0: two mission draws scatter the shell in x and z, then CreateExplosion(15, ...) and
// CreateHavokExplosion(15, 10, ...).
void CMortarStrike::ShellStrike() {
    auto& random = *CRandomManager::Get()->GetMissionRand();
    const float dx = random.GetRandFloat() * scatter * 2 - scatter;
    const float dz = random.GetRandFloat() * scatter * 2 - scatter;
    const scene::Vec3 at = pos + scene::Vec3{dx, 0, dz};
    CreateExplosion(15.0f, at);
    CreateHavokExplosion(15.0f, 10.0f, at);
}

// 0x130468 (CRagdoll::ApplyHavokExplosion): the port's free bodies are the props' released pieces, the training
// props, the ragdolls and the parked vehicles' pinned chassis bodies
void CMortarStrike::CreateHavokExplosion(float size, float force, const scene::Vec3& at) {
    for (auto* prop : CPropManager::Get()->GenericProps()) prop->ApplyPieceHavokExplosion(at, size, force);
    CTrainingManager::Get()->ApplyTrainingHavokExplosion(at, size, force);
    for (auto* actor : CAIManager::Get()->AllSoldiers())
        if (actor->body) actor->body->ragdoll.ApplyHavokExplosion(at, size, force);
    for (auto* vehicle : CAIManager::Get()->GetVehicleTargetList())
        if (vehicle->vehicleBody) vehicle->vehicleBody->ApplyHavokExplosion(at, size, force);
}

// 0x1300b8
void CMortarStrike::CreateExplosion(float radius, const scene::Vec3& at) const {
    auto* particles = effects::ParticleManager::Get();
    particles->CreateEffect(effect, at);
    particles->CreateExplosionWind(at, radius, 5.0f);
    // Every human of the target list in reach with a clear line from half a metre above the shell:
    // CWeapon::BulletHit(no shooter, flags 1) downs or kills (4 for the squad, 6 for the rest).
    for (auto* actor : CAIManager::Get()->GetHumanTargetList()) {
        if (!(actor->actorFlags & 2) || !actor->human) continue;
        const auto head = actor->human->GetHeadPos();
        const auto delta = at - head;
        if (scene::Dot(delta, delta) > radius * radius) continue;
        scene::Vec3 hit, normal;
        if (CPhysicsManager::TraceLine(at + scene::Vec3{0, .5f, 0}, head, &hit, &normal, false, false)) continue;
        if (actor->human->invincible || ProtectedByDeveloper(actor)) continue;
        const int damage = actor->side == 0 ? 4 : 6;
        const int part = CRulesManager::ChooseBodyPart(damage, *CRandomManager::Get()->GetAIRand());
        actor->QueueDamageState(damage, nullptr, 1);
        CWeapon::Bleed(*actor, part, damage);
    }
    effects::EffectsManager::DestroyObjects(at, radius, 1.0f);
    // MExplosionEffect to the camera manager (the active camera's CImpactCamFX) at 1 - d / radius, d = the camera's
    // distance / sqrt 2, while d is below the radius
    auto* cameras = CCameraManager::Get();
    const scene::Vec3 toCamera = cameras->CurrentMatrix().Translation() - at;
    const float half = scene::Dot(toCamera, toCamera) * 0.5f;
    if (half < radius * radius) cameras->ExplosionEffect(1.0f - std::sqrt(half) / radius);
    CPropManager::Get()->InteractWithGrenade(at);
}

}  // namespace fsw::game
