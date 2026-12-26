#pragma once
// CEffectsManager (C:/FSW/FSW/Managers/CEffectsManager.cpp, SLES_531.14) and the CEffect objects it updates, as far
// as the weapons need them. The gunfire / combat code calls the entry points (FireGun, BulletHit, CreateExplosion);
// they only make effects, the simulation is in Update and the drawing in Render (lines) and the particle manager.
//
//   CEffectsManager (0x4e60, Get 0x17f620)  +0 / +4 / +8 the CEffect list (count, last, first), +0x28.. the 32 effect
//                                     name CRCs of Setup 0x17f728 (13 muzzle flashes, then the bullet hits and dust)
//   MuzzleEffects 0x17f670            for every emitter after the first of the muzzle effect: velocity 0, birth
//                                     interval x 1.5, every state shorter than a second x 1.5 (1 / lifetime too);
//                                     Setup calls it once per muzzle slot, so a name in four slots is patched four times
//   Update 0x17fc00                   clears simple shadows and snapshots the bird targets; then updates the birds,
//                                     main effect list, paper and leaves, fly queues, shell cases and scorch marks.
//   Render 0x1801f8                   simple shadows, CEffect rendering and the fly sound. RenderBuffered 0x180290
//                                     submits paper/leaves, scorch marks and shells before the scene.
//   FireGun 0x180500                  with tracers allowed, 30% of the shots (an effects random each) make a
//                                     CBulletStreak; the muzzle effect of the weapon's TItem along the shot (x = the
//                                     shot direction, z = x * up, y = z * x) when a unit sphere there is visible to the
//                                     video camera: optimisation on, winds off. Notifies nearby birds of the shot.
//                                     Outside the lessons a shot passing within 6 m of the active camera (and fired
//                                     more than 2 m from it) plays the fly-by 0xd230488d one time in three.
//   BulletHit 0x180df8                flesh (material 15): the bullet_hit_flesh effect on the hit object and
//                                     CreateBloodSplash (sound by body part); other materials: the surface's bullet hit
//                                     effect at the hit (x = toward the shooter, y = up, z = x * up) when visible,
//                                     optimisation on; the impact sound on a temporary 3D source at the hit;
//                                     CreateScorchMark when CHavokUtils::_pLastHitObject is null
//   CBulletStreak (0x40) 0x2b4b88     a tracer: ctor (life 0.14 s, alpha bytes 150 / 50), Update 0x2b5008 (life -= dt),
//                                     Render 0x2b4c58 (a line from 60% to 100% of the way travelled, yellow to white;
//                                     near the end the two alpha bytes shrink)
//   CExplosion (0x5c)                 CreateExplosion 0x2b6438 (per TYPE: radius, particle effect, sound, wind and
//                                     damage factors), Update 0x2b6b78 (first frame: CreateParticles 0x2b6d28,
//                                     CreateWind 0x2b6da0, the scorch mark, sound, damage, breakables, props, Rumble
//                                     0x2b7f50 (camera shake + pad); frame 3: ApplyForce; then until +8 has passed)
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "effects/ambient.h"
#include "effects/birds.h"
#include "effects/flies.h"
#include "effects/marks.h"
#include "effects/particle_data.h"
#include "scene/scene.h"

namespace fsw::effects {

// CEffect: the base of the manager's list
class Effect {
public:
    virtual ~Effect() = default;
    virtual void PrepareRender() {}
    virtual bool PreparesPicture() const { return false; }  // PrepareRender only makes what Render draws
    virtual bool ReadsPose() const { return false; }        // the next PrepareRender starts from an object's drawn pose
    virtual bool Update(float dt) = 0;  // false: remove
    virtual void Render(scene::Scene& scene, render::DisplayList& list, scene::RenderStats* st) const = 0;
};

class BulletStreak : public Effect {
public:
    BulletStreak(const scene::Vec3& from, const scene::Vec3& to);  // 0x2b4b88
    bool Update(float dt) override;                                 // 0x2b5008 (+ Render's fade, see .cpp)
    void Render(scene::Scene& scene, render::DisplayList& list, scene::RenderStats* st) const override;
    // the line Render draws: from (+0x1c), to (+0x28), their colour words
    void Line(scene::Vec3* a, scene::Vec3* b, uint32_t* ca, uint32_t* cb) const;
    float Time() const { return m_time; }

private:
    void Fade();
    scene::Vec3 m_from, m_to;   // +0x04 / +0x10
    float m_life = 0.14f;       // +0x34
    float m_time = 0.14f;       // +0x38 (counts down)
    uint8_t m_alpha0 = 150;     // +0x3c (the near end's alpha)
    uint8_t m_alpha1 = 50;      // +0x3d (the far end's)
    uint8_t m_drawAlpha1 = 50;  // +0x3d as Render reads it before its fade
    render::Thing m_which;      // (the port: DisplayList::recordMoving)
};

// CExplosion::TYPE: 0 / 1 M67 ground / air, 2 / 3 the M203's, 4 tank shell on a building, 5 mortar, 6 / 7 RPG air /
// ground, 9 no effect
// CExplosion::FLAGS: 1 particles, 2 wind, 4 scorch mark, 8 sound, 0x10 force, 0x20 damage, 0x40 breakables, 0x80
// props, 0x100 rumble
class Explosion : public Effect {
public:
    explicit Explosion(const scene::Vec3& pos);  // 0x2b6ac8
    bool Update(float dt) override;               // 0x2b6b78
    void Render(scene::Scene&, render::DisplayList&, scene::RenderStats*) const override {}  // 0x2b6d20: nothing
    int type = 0;                // +0x10
    scene::Vec3 pos;             // +0x14
    scene::Vec3 dir;             // +0x20
    float radius = 5.0f;         // +0x2c
    uint32_t flags = 0;          // +0x30
    uint32_t particles = 0;      // +0x34
    bool scorch = false;         // +0x38 (the scorch mark's texture group exists)
    uint32_t sound = 0;          // +0x3c
    bool b40 = true, b41 = true; // +0x40 / +0x41
    float windScale = 1.0f;      // +0x44 (the wind's radius = radius x this)
    float f48 = 1.0f, f4c = 1.0f, f50 = 1.0f, f54 = 1.0f, f58 = 1.0f;  // +0x48.. (damage / force factors)
    float time = 0;              // +0x04
    float duration = 0.5f;       // +0x08
    int frame = 0;               // +0x0c

private:
    void Rumble() const;  // 0x2b7f50
    void CreateParticles();  // 0x2b6d28
    void CreateWind();       // 0x2b6da0
};

// CBloodpool (0x20, 0x2b3120): only a timer in this build (Update 0x2b3180 counts to 30 s and keeps it; Render
// 0x2b31e0 draws nothing)
class Bloodpool : public Effect {
public:
    Bloodpool(const scene::Vec3& pos, float angle, float size) : pos(pos), angle(angle), size(size) {}
    bool Update(float dt) override;
    void Render(scene::Scene&, render::DisplayList&, scene::RenderStats*) const override {}
    scene::Vec3 pos;     // +0x04
    float angle, size;   // +0x14, +0x18
    float time = 0;      // +0x1c
};

// CBloodSplash 0x2b31e8: Render emits CProjector marks, once per simulated frame.
class BloodSplash : public Effect {
public:
    BloodSplash(const scene::Vec3& hit, const scene::Vec3& dir, int bodyPart, bool kill,
                std::function<scene::Mat4()> objectWorld = {});
    ~BloodSplash() override;
    void PrepareRender() override;
    bool ReadsPose() const override { return m_pending && DropDue(); }
    bool Update(float dt) override;
    void Render(scene::Scene&, render::DisplayList&, scene::RenderStats*) const override {}
    static int Count();  // gp-0x6a44: the live splashes (AllowNonKillSpash < 6, AllowKillSpash < 11)
    scene::Vec3 hit, dir;   // +0x04, +0x10
    int bodyPart;           // +0x30
    bool kill;              // +0x34
    float time = 0, life = 45.0f;  // +0x20, +0x24

private:
    bool DropDue() const { return m_objectWorld && time < (kill ? 1.5f : 1.0f) && 0.24f < time - m_lastDrop; }
    std::function<scene::Mat4()> m_objectWorld;
    float m_lastDrop = 0.0f;
    int m_frame = 0;
    bool m_pending = true;
};

class EffectsManager {
public:
    EffectsManager() { Reset(); }
    static EffectsManager* Get();
    static void Destroy();
    // Setup 0x17f728 (the names) and its MuzzleEffects calls on the level's library (before the particle manager
    // gets it)
    void Setup(ParticleLibrary* lib);
    void Reset();
    void StartChopperRumble(int motionNode);  // 0x183600
    void StopChopperRumble();                 // 0x183640
    // 0x17fc00; `camera`: the current camera's world matrix (the second list's paper asks for it)
    // A split session still has one viewed camera during full-screen scenes.
    void Update(float dt, const scene::Mat4& camera = scene::Mat4{}, const scene::Mat4* secondView = nullptr);
    void Render(scene::Scene& scene, render::DisplayList& list, scene::RenderStats* st);  // 0x1801f8
    // RenderBuffered 0x180290 (ProcessGame, after CParticleManager::Render, before CSceneManager::RenderAll): the
    // second list's Render(camera) into the scene; `camera` = the video camera's world matrix
    void RenderBuffered(scene::Scene& scene, const scene::Mat4& camera);
    bool ReadsPoses() const;  // any effect's ReadsPose
    // the second list (+0xc..+0x14): CEmitter::ParseAndCreate's paper and leaf emitters
    void AddEmitter(std::unique_ptr<AmbientEffect> e) { m_emitters.push_back(std::move(e)); }
    void AddBirdEmitter(game::ZeroWorld& world, const game::LevelEmitter& emitter) { m_birds.AddEmitter(world, emitter); }
    void AddFlyEmitter(const scene::Vec3& pos, int count) { m_flies.AddEmitter(pos, count); }
    void AddScavengingFlies(const scene::Vec3& pos) {
        m_flies.AddEmitter(pos, 5, 10.0f);
        m_flies.AddTarget(pos, 300.0f, 0.0f);
    }
    void TraceAmbient(std::FILE* out, int tick) const {
        m_birds.Trace(out, tick);
        m_flies.Trace(out, tick);
    }
    const std::vector<std::unique_ptr<AmbientEffect>>& Emitters() const { return m_emitters; }
    // FireGun(from, to, tracers, TItem, -): false for a zero-length shot
    // `muzzle`, `ahead`: where the flash is, if the gun is seen in a headset's player's own hands
    bool FireGun(const scene::Vec3& from, const scene::Vec3& to, bool tracers, uint32_t item, const scene::Vec3* muzzle = nullptr,
                 const scene::Vec3* ahead = nullptr);
    static bool BulletSphereHit(const scene::Vec3& from, const scene::Vec3& to, float radius, const scene::Vec3& centre);
    // BulletHit(shooter's end, hit, -, TItem, hit object, normal, CMATERIAL_POLY, TBodyPart, -): `hitObject` false =
    // nothing hit (no effect); `objectWorld` gives the hit object's world matrix for the flesh effect
    // `havokBody`: CHavokUtils::_pLastHitObject was set (a Havok body: no scorch mark); `scorchNode`: the scene node
    // of CSceneManager::GetOrderedObject for the hit object (-1: the mark stays in the world); `bodyPart` / `kill`:
    // for the flesh hit's CreateBloodSplash
    void BulletHit(const scene::Vec3& from, const scene::Vec3& hit, uint32_t item, bool hitObject,
                   std::function<scene::Mat4()> objectWorld, const scene::Vec3& normal, int material,
                   bool havokBody = false, int scorchNode = -1, int bodyPart = 0, bool kill = false);
    // HavokCollisionHit 0x183140 (CFSWCollisionListener::contactPointAddedCallback): the surface pair's cue on a
    // temporary 3D source at the contact (while under 75% of the 3D sources play) with "force" from the speed and
    // mass, a dust_hit_s / _m / _l / _xl effect by speed (2, 6 m/s) and mass (250), and over 100 kg faster than 2 m/s
    // a rumble falling off with the camera's distance (none beyond 50 m)
    void HavokCollisionHit(uint32_t cue, const scene::Vec3& pos, float velocity, float mass);
    // The level objects of Setup that need the world: the "shell_case" mesh (LoadMesh(null, CRC, false)) and
    // SetupScorchmarks' 21 decals in `scene` (called by GameSimWorld::LoadAll before its records)
    void SetupObjects(scene::Scene* scene, const std::function<int(uint32_t)>& loadMesh);
    // CreateScorchMark 0x181b90 (`node` -1: in the world)
    void CreateScorchMark(int node, const scene::Vec3& hit, const scene::Vec3& normal, int material);
    // CreateShell 0x183030 (CWeapon::ReleaseShell): false when the level has no shell mesh
    bool CreateShell(const scene::Vec3& pos, const scene::Vec3& dir, const scene::Vec3& vel, float speed);
    // CreateBloodpool 0x182d70 (CSoldier::SoldierDieComplete / CCivilian::CivilianDieComplete)
    void CreateBloodpool(const scene::Vec3& pos);
    // CreateBloodSplash 0x182ec0 (BulletHit's flesh case, CWeapon::BulletHit)
    void CreateBloodSplash(const scene::Vec3& hit, const scene::Vec3& dir, int bodyPart, bool kill,
                           std::function<scene::Mat4()> objectWorld = {});
    bool PaintStatic(uint32_t texture, const scene::Mat4& projector, const scene::Vec3& halfSize, float life);
    const Scorchmark& Scorch(int i) const { return m_scorch[size_t(i)]; }
    int ScorchRing() const { return m_ring; }
    int Decal(int i) const { return m_decals[size_t(i)]; }
    int ShellMesh() const { return m_shellMesh; }
    const std::vector<std::unique_ptr<ShellCase>>& Shells() const { return m_shells; }
    // CExplosion::CreateExplosion(pos, TYPE, FLAGS, dir, particle effect (0: the type's), sound (0: the type's))
    bool CreateExplosion(const scene::Vec3& pos, int type, uint32_t flags, const scene::Vec3& dir,
                         uint32_t particles = 0, uint32_t sound = 0);
    // CSceneManager::DestroyObjects 0x1a3900(pos, radius, damage scale): the breakable props in reach take scale * 100
    static void DestroyObjects(const scene::Vec3& pos, float radius, float scale);
    // the video camera's view test FireGun / BulletHit use (ZeroSphere::VisibilityTest against ZeroVideo +0xd0, the
    // camera of the last frame drawn); unset: everything visible
    std::function<bool(const scene::Vec3& centre, float radius)> visible;
    // MuzzleEffects 0x17f670 on `lib`
    static void MuzzleEffects(ParticleLibrary* lib, uint32_t crc);
    uint32_t Name(int i) const { return m_names[size_t(i)]; }  // +0x28 + 4 i
    const std::vector<std::unique_ptr<Effect>>& Effects() const { return m_effects; }
    void Add(std::unique_ptr<Effect> e) { m_effects.push_back(std::move(e)); }
    // the camera position RenderBuffered last saw (the effects' Render: CLaserAim's far end width)
    const scene::Vec3& Listener() const { return m_listener; }

    // CExplosion's statics (FUN_002b80f8)
    static uint32_t GrenadeEffect(int i);  // s_crcGrenadeParticleEffects[4]
    static uint32_t RPGEffect(int i);      // s_crcRPGParticleEffects[2]

private:
    uint32_t m_names[32] = {};
    Birds m_birds;
    Flies m_flies;
    scene::Vec3 m_listener;
    int m_scorchProjection = -1;
    int m_bloodProjection = -1;
    std::vector<std::unique_ptr<Effect>> m_effects;  // +0..+8 (appended, updated oldest first)
    std::vector<std::unique_ptr<AmbientEffect>> m_emitters;  // +0xc..+0x14
    scene::Scene* m_scene = nullptr;
    int m_chopperNode = -1;  // +0x4c4c / +0x4c50 active helicopter in this scene
    Scorchmark m_scorch[200];                         // +0xb0
    int m_decals[21];                                 // +0x4bb0 (scene nodes, -1: no texture)
    int m_activeScorch = 0;                           // +0x4c04
    int m_ring = 199;                                 // +0x4c08
    int m_shellMesh = -1;                             // +0x4c10
    std::vector<std::unique_ptr<ShellCase>> m_shells; // +0x4c14..+0x4c1c (oldest first)
    // (the port: the resting shells' ray ticks, ShellCase::Update; reset with the shells)
    uint32_t m_shellTick = 0, m_shellSerial = 0;
};

}  // namespace fsw::effects
