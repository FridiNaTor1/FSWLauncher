#pragma once

#include <memory>

#include "game/ragdoll.h"

class CSoundController;
struct CSoundSource;

namespace fsw::effects {
class ParticleEffect;
}

namespace fsw::game {

class CAISoldier;

// CProjectile 0x1927f8, from the release event until Detonate.
class CProjectile {
public:
    CProjectile(int item, scene::Vec3 origin, scene::Vec3 velocity, ZeroWorld* world = nullptr, int model = -1,
                scene::Vec3 wanted = {}, bool flight = false);
    bool Update(float dt, const CHavokManager& level);
    void Hide();
    unsigned id = 0;
    const CAISoldier* owner = nullptr;
    int item;
    bool scriptedFlight = false;
    scene::Vec3 position, velocity, normal{};
    float remaining = 5;
    float travelled = 0;  // +0x74: the distance flown before the sphere
    bool smokeTrail = false;  // +0x70 bit 4: ReleaseRPG 0x191db8 / FireRPG 0x191bf8 set 0x18
    CRagdoll body;
    // The flight loop (FireRPG 0x191bf8 / ReleaseRPG 0x191db8 / FireProjectile 0x191f18 set +0x8c to
    // weapons::wpn_missile_flies_loop): Update plays it on a held 3D source (+0x90) at the round, its controller +0x94;
    // StopSound 0x193308 when the round detonates
    uint32_t soundCue = 0;
    void StopSound();

private:
    void UpdateTrail(float dt);
    void UpdateSound();
    std::shared_ptr<CSoundSource> soundSource;
    std::shared_ptr<CSoundController> soundLoop;
    bool StrikesCharacter(const scene::Vec3& from, const scene::Vec3& to, scene::Vec3& at) const;
    void NewRotations(float scale);  // 0x193378
    std::shared_ptr<effects::ParticleEffect> trail;  // +0x30 (CreateSmokeTrail 0x195908)
    ZeroWorld* world;
    int node = -1, source = -1;
    scene::Vec3 rotation, target;
    scene::Mat4 pose;
};

}  // namespace fsw::game
