#include "game/projectile.h"

#include <cmath>

#include "effects/particles.h"
#include "game/ai.h"
#include "game/cinematic.h"
#include "game/objects.h"
#include "game/physics.h"
#include "game/scene_manager.h"
#include "interface/crc.h"
#include "game/zero_world.h"
#include "scene/anim.h"
#include "managers/random_manager.h"
#include "sound/sound_engine.h"

namespace fsw::game {

using scene::Vec3;

// GrabGrenade 0x1918c8 and ReleaseGrenade 0x191a68. Clone the level
// master, leaving the original available for the next simultaneous toss.
CProjectile::CProjectile(int type, Vec3 start, Vec3 speed, ZeroWorld* sceneWorld, int model, Vec3 wanted, bool flight)
    : item(type), scriptedFlight(flight), position(start), velocity(speed), world(sceneWorld), target(wanted) {
    auto& random = *CRandomManager::Get()->GetProjectileRand();
    auto axis = [&] { return (random.GetRandFloat() - .5f) * .2f; };
    if (scriptedFlight || item == 4 || item == 7) {
        remaining = 10;
        rotation = {};
    } else {
        rotation = {axis(), axis(), axis()};
    }
    pose = scene::PoseMatrix({0, 0, 0, 1}, position);
    if (!world || model < 0) return;
    source = model;
    node = CSceneManager::Get()->AcquireClone(*world, model);
    world->NodeAt(node).flags &= ~2u;
    world->SetLocal(node, pose);
    auto* sm = CSceneManager::Get();
    sm->AddSceneObject(*world, node, 0);
    sm->SyncScene(*world);
}

void CProjectile::Hide() {
    if (node < 0) return;
    CSceneManager::Get()->ReleaseClone(*world, source, node);
    node = -1;
}

// CProjectile::Update 0x193420. A hand throw follows the preview's
// acceleration only until the first contact. The timer runs in both phases.
bool CProjectile::Update(float dt, const CHavokManager& level) {
    // CreateSmokeTrail 0x195908 once the round has its object; a trail that has died is let go
    if (node >= 0 && smokeTrail && !trail && (item == 7 || item == 8)) {
        auto* pm = effects::ParticleManager::Get();
        uint32_t crc;
        if (item == 7) {
            // CProjectileManager::Setup 0x191598: "RPGSmoke_Trail"; the Chapter 11 ending's missile its own
            const auto* cm = CCinematicManager::Get();
            crc = !cm->IsDone() && cm->Current() == CalcStrCRC("ChapterEleven_End") ? CalcStrCRC("ChopperMissileTrail")
                                                                                    : CalcStrCRC("RPGSmoke_Trail");
        } else {
            crc = CalcStrCRC("muzzle_flash_mortar");
        }
        if (pm->FindDescriptor(crc) >= 0) {
            trail = pm->CreateEffect(crc, position);
            trail->EnableWinds(0.25f);
            trail->frozen = item == 7;  // +0xc4: the round steps it itself (below), the manager leaves it alone
        }
    }
    if (trail && !trail->frozen) trail->SetMatrix(scene::PoseMatrix({0, 0, 0, 1}, position));
    if (dt <= 0) return true;
    remaining -= dt;
    if (remaining <= 0) return false;
    if (scriptedFlight || item == 4 || item == 7) {
        // FireProjectile 0x191f18. The wanted point gates collision
        // testing, it does not terminate the flight.
        const auto start = position;
        position = position + velocity * dt;
        const auto delta = target - position;
        CHavokManager::RayHit hit;
        bool struck = false;
        Vec3 at;
        if ((scriptedFlight || item == 7 || Dot(delta, velocity) < 0 || Dot(delta, delta) < 16) &&
            level.CastWorld(start, position, &hit)) {
            normal = Normalize(hit.normal);
            at = start + (position - start) * hit.fraction;
            struck = true;
        }
        // a character on the step replaces the level's hit (its normal zero)
        if (StrikesCharacter(start, position, at)) {
            normal = {};
            struck = true;
        }
        if (struck) {
            position = at - Normalize(velocity) * .02f;
            return false;
        }
        travelled += std::sqrt(Dot(position - start, position - start));
        pose = scene::PoseMatrix({0, 0, 0, 1}, position);
    } else if (!body.motion.empty()) {
        // the Havok sphere moves with the world's fixed steps (CHavokManager::AdvanceWorld; the count of the last
        // frame's physics update)
        for (int i = 0, n = CRagdoll::Steps(); i < n; ++i) body.Step(level);
        pose = body.motion.front().world;
        position = pose.Translation();
    } else {
        const Vec3 start = position;
        position = position + velocity * dt;
        velocity.y -= 9.82f * .3f * dt;
        rotation = rotation * (1 - dt * .1f);
        CRagdoll::Motion spin{pose, velocity, rotation};
        spin.Integrate({}, dt);
        pose = spin.world;
        CHavokManager::Contact contact;
        CHavokManager::RayHit ray;
        Vec3 onCharacter;
        // the 0.06 phantom (0x193a00) meets the level and the bodies; the ray stays for anything thinner
        if (level.SweepStatic(start, position, .06f, &contact) ||
            level.SweepBodies(start, position, .06f,
                              CHavokManager::Filter(CHavokManager::kGhostWallGroup, 0)) ||
            level.CastWorld(start, position, &ray)) {
            // CreateMySphere 0x195178 starts at the previous position.
            // Its line segment uses sphere mass properties at the midpoint.
            body.LoadProjectile(start, velocity * .6f);
            position = start;
            pose = body.motion.front().world;
        } else if (StrikesCharacter(start, position, onCharacter)) {
            // the bounce with the character's zero normal: at the point, 0.9 of the speed (the normal's y is not
            // above 0.5), new spins (NewRotations(5)); no bounce sound (the speed into the normal is 0). (With a
            // level contact on the same step the sphere created above takes over from the next step on, so the
            // bounce's change to the position and speed is not kept there.)
            position = onCharacter;
            velocity = velocity * .9f;
            NewRotations(5.0f);
            pose.m[3][0] = position.x, pose.m[3][1] = position.y, pose.m[3][2] = position.z;
        }
        travelled += std::sqrt(Dot(position - start, position - start));
    }
    if (node >= 0) world->SetLocal(node, pose);
    UpdateSound();
    UpdateTrail(dt);
    return true;
}

// CProjectile::Update 0x193420's sound: a round with a cue (+0x8c) takes a 3D source once (Get3DSource, +0x90), puts it
// at the round each frame and plays the cue on it once (PlayControlled, +0x94); a cue that does not play stops it
// (StopSound: the cue cleared)
void CProjectile::UpdateSound() {
    if (!soundCue) return;
    auto* engine = CSoundEngine::Get();
    if (!soundSource) soundSource = engine->Get3DSource();
    engine->MoveSource(*soundSource, position);
    soundSource->SetVelocity(velocity);  // 0x194f78 / 0x1955f4
    if (soundLoop) return;
    soundLoop = engine->PlayControlledOn(soundSource, soundCue, -1.0f, true);
    if (!soundLoop) StopSound();
}

// 0x193308: the controller stopped (fading) and released, the source released, the cue cleared
void CProjectile::StopSound() {
    if (soundLoop) soundLoop->Stop(true);
    soundLoop.reset();
    soundSource.reset();
    soundCue = 0;
}

// CProjectile::Update 0x193420 (every projectile has +0x70 bit 5, set by the constructor): after more than 4 m of
// flight (+0x74), CPhysicsManager::CharactersTraceLine over the step; a character counts when the projectile has
// flown 8 m or the character is not on side 0
bool CProjectile::StrikesCharacter(const Vec3& from, const Vec3& to, Vec3& at) const {
    if (!(4.0f < travelled)) return false;
    Vec3 hit;
    float fraction = 0;
    int part = 0;
    const CHuman* h = CPhysicsManager::CharactersTraceLine(from, to, hit, fraction, part);
    if (!h || !(8.0f <= travelled || (h->aiSoldier && h->aiSoldier->side != 0))) return false;
    at = hit;
    return true;
}

// NewRotations 0x193378: each spin axis (rand - 0.5) x 2 x the scale from the projectile stream
void CProjectile::NewRotations(float scale) {
    auto& random = *CRandomManager::Get()->GetProjectileRand();
    for (float* a : {&rotation.x, &rotation.y, &rotation.z}) {
        const float r = (random.GetRandFloat() - .5f) * scale;
        *a = r + r;
    }
}

// The end of CProjectile::Update 0x193420: a held trail is stepped seven times from where it is to the round's
// position, a seventh of the frame each (identity camera, bounds on all but the last step).
void CProjectile::UpdateTrail(float dt) {
    if (!trail || !trail->frozen) return;
    scene::Vec3 at = trail->World().Translation();
    const scene::Vec3 step = (position - at) * 0.14285715f;
    for (int i = 0; i < 7; ++i) {
        at = at + step;
        trail->local.m[3][0] = at.x, trail->local.m[3][1] = at.y, trail->local.m[3][2] = at.z;
        trail->local.m[3][3] = 1.0f;
        if (!trail->Update(scene::Mat4{}, dt / 7.0f, false, i < 6)) {
            trail.reset();
            return;
        }
    }
}

}  // namespace fsw::game
