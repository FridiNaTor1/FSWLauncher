#pragma once
// The particle system's per-level state as the game drives it:
//   LoadWLD 0x16c510            CParticleManager::Setup(desc table, count) with the level pak's PSE_DESCRIPTOR table
//                               (the importer: fsw/import/ps2/particle_pak), the renderers' textures and materials
//   CPhysicalWorld::Evolve      CParticleManager::Update(dt) (from CPhysicsManager::Update in ProcessGame's
//                               CHavokManager step), with the camera manager's current camera matrix
//   ProcessGame's drawing       CParticleManager::Render 0x2a96e8 before CSceneManager::RenderAll: Scene::preSubmit
//
// Dev only (no counterpart in the original): FSW_DEV_EFFECTS creates effects at given ticks of the mission, through
// the same CreateEffect entry points the game's callers use, to show and compare them before the combat code that
// fires them is ported.
//   FSW_DEV_EFFECTS="TICK:NAME:X,Y,Z[:DX,DY,DZ][:physical];..."
//     TICK  the mission's logic tick (0 = the first), NAME the effect's name (its CRC is CalcStrCRC(NAME)), the
//     position and an optional direction (CreateEffect(crc, pos, dir)); "physical": CreatePhysicalEffect with the
//     environment collisions and winds CProjectile::CreateSmoke turns on. "@X,Y,Z": offsets along the camera
//     matrix's rows 0 (the view direction), 1, 2 from the camera. NAME "!FIRE" = CEffectsManager::FireGun from the
//     position to DX,DY,DZ (tracers on, the M4's TItem), "!HIT<material>" = BulletHit of a shot from the position
//     hitting DX,DY,DZ (the level's ray through it gives the hit and normal), "!SHELL" = CreateShell as
//     CWeapon::ReleaseShell makes it for a weapon at the position aimed at DX,DY,DZ, "!SCORCH<material>" = CreateScorchMark in the world on the level's ground below
//     the position (its normal; else DX,DY,DZ or up), "!BLOODPOOL", "!EXPL<type>" = CExplosion::CreateExplosion
//     (particles and wind), "!SCORCHPROJECTOR" = explosion with projected scorch only, "!BLOODSPLASH" = the kill-hit
//     spray along DX,DY,DZ. The latter omits actor-attached drops because this hook supplies a point and direction.
#include <string>
#include <vector>

#include "effects/particle_render.h"
#include "effects/particles.h"
#include "main/pakview.h"
#include "scene/scene.h"

namespace fsw::game {
class ZeroWorld;
struct LevelVehicle;
}

namespace fsw::effects {

// The manager emptied, the level's library loaded (false + error when the pak's tables are bad: the manager then
// has none and every effect is empty) and the texture renderers made in `scene`
bool SetupLevel(const PakView& pak, scene::Scene* scene, bool withTextures, std::string* error);
void ShutdownLevel();
void RegisterParkedVehicleParticles(game::ZeroWorld& world, int node, const game::LevelVehicle& vehicle);
void StartParkedVehicleParticles();
// CParticleManager::Render: the effects into the scene's bucket 6, then CEffectsManager::RenderBuffered (call from
// Scene::preSubmit; `camera` = the video camera's world matrix)
void SubmitParticles(scene::Scene& scene, const scene::Mat4& camera);
ParticleRenderer& Renderer();

struct DevEffect {
    int tick = 0;
    std::string name;
    scene::Vec3 pos, dir;
    bool hasDir = false, physical = false;
    // "@X,Y,Z": offsets along the camera matrix rows 0 (the view direction), 1, 2 from its position
    bool camRelative = false, dirCamRelative = false;
    bool hasSeed = false;  // "seed=HEX[/HEX]": the effects (and projectile) random seeds set first
    bool hasProjectileSeed = false;
    uint32_t seed = 0, projectileSeed = 0;
    bool noWind = false;  // "nowind": EnableWinds(0) on the effect
};
bool ParseDevEffects(const char* spec, std::vector<DevEffect>* out);
// the effects of `tick`; returns how many were created
int ApplyDevEffects(const std::vector<DevEffect>& list, int tick, const scene::Mat4& camera);
// FSW_DEV_FXTRACE=FILE: after the particle update of every tick, every particle of the dev-created effects' emitters
// (tick, effect, emitter, index, position, size, colour, time; tools/pcsx2/fxinject.py traces the original's)
void TraceDevEffects(int tick);
// FSW_DEV_FXSEEDS=FILE (a fxinject.py trace: "# frame F effects seed 0xS dt D" lines): before the particle update of
// tick T the effects random seed the original had at the same point of frame T + 1 (its flies, birds and leaves draw
// from the same stream; they are not ported); returns that frame's dt (the original's steps are 20 or 21 ms), or
// `dt` when the file has none
float ApplyDevSeeds(int tick, float dt);

}  // namespace fsw::effects
