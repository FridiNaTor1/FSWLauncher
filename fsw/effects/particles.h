#pragma once
// The particle system's simulation (C:/FSW/FSW/Effects/Particles, SLES_531.14): CParticle, CParticleState,
// CParticleEmitter, CParticleEffect, the winds and CParticleManager, ported from the decompile. The drawing is
// separate (effects/particle_render.h): the logic runs in the game's simulation step (CPhysicalWorld::Evolve ->
// CParticleManager::Update), the renderers only read the particles.
//
//   CParticleState::UpdateParticle 0x2aaf60   one state of a particle's life: at the state's start the per-second
//                                             changes toward its colour / size and the movement's acceleration
//                                             (0 none, 1 the state's acceleration, 2 toward the target velocity, 3
//                                             toward target x velocity scale); then position, rotation, velocity,
//                                             colour and size integrated; the time past the state goes to the next
//                                             one (the PS2 code uses none of the states' random deltas)
//   CParticleEmitter (0x5c)                   0x2a5f58 ctor, GetLifeTime 0x2a61f8, Update 0x2a6ac8 (births with the
//                                             effects random stream, the particle loop: states, winds, impulse and
//                                             inherited velocity, particle pushes, ground / Havok collisions, the
//                                             nested emitter, the bounds), Kill 0x2a61c8
//   CParticleEmitter::AllocateParticle 0x2a60a0 / FreeParticle 0x2a6178 / FreeParticleList 0x2a6198: one pool of
//                                             0xc00 CParticles (0x78 each) for every emitter
//   CParticleEffect (0xe0, a ZeroObject)      ctor 0x2a4788, AttachEmitter 0x2a50e0, Setup 0x2a5400 /
//                                             CreateRenderGroup 0x2a5ca0, Update 0x2a5430, GetStopTime 0x2a4de0, Kill
//                                             0x2a4d50, the Enable* setters 0x2a4ee8..0x2a5048
//   CParticleDirectionalWind / Ambient / Explosion  UpdateParticle 0x2ab390 / ctor 0x2ab3f0, Update 0x2ab650 /
//                                             ctor 0x2abb68, Update 0x2abbd8, UpdateParticle 0x2abc30
//   CParticleManager (0x44)                   Setup 0x2a9040, FindDescriptor 0x2a80e8, CreateEffect 0x2a82f0 /
//                                             0x2a83a0 / 0x2a8840 / 0x2a89e0 / 0x2a8ac0, CreatePhysicalEffect
//                                             0x2a8b10, CreateAmbientWind 0x2a8d18, CreateExplosionWind 0x2a8e30,
//                                             Update 0x2a9110
//
// Effects are shared (ZeroUnknown reference counting in the original: the manager holds one reference, a caller
// that keeps the effect another; an effect only the manager holds is killed once its emitters would run for more
// than 900 seconds). CreateHelicopterWind 0x2a8f38 only has the unused airstrike CChopper caller
// (0x12ef5c), separate from animated helicopter props. Not ported:
// CParticleAmbientWind::UpdateSound (it never starts a sound: its controller stays null), Load / Save, TraceLine.
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "effects/particle_data.h"
#include "scene/scene_math.h"

namespace fsw::effects {

// CParticle (0x78)
struct Particle {
    int next = -1;           // +0x00 (a pool index)
    uint32_t index = 0;      // +0x04: the emitter's running number (31 bits; bit 31 a flag the explosion wind tests)
    scene::Vec3 pos;         // +0x08
    scene::Vec3 vel;         // +0x14
    scene::Vec3 extVel;      // +0x20 the inherited velocity (decays by 1 - dt per step)
    scene::Vec3 impulse;     // +0x2c a one-step displacement (collisions)
    float size = 0;          // +0x38
    float rotation = 0;      // +0x3c
    float rotationSpeed = 0; // +0x40
    float colour[4] = {0, 0, 0, 0};  // +0x44 RGBA, 0..255
    float time = 0;          // +0x54
    scene::Vec3 accel;       // +0x58 the current state's acceleration
    float sizeDelta = 0;     // +0x64 per second
    float colourDelta[4] = {0, 0, 0, 0};  // +0x68 per second
#ifndef __vita__
    uint32_t which = 0;      // (the port: DisplayList::recordParticle. The running number begins again with each emitter, and
                             // a flash that lasts one tick leaves its place in the pool to the next gun's.)
#endif
};

// The CParticle pool of AllocateParticle: 0xc00 particles made on first use, a free list, the particles in use
class ParticlePool {
public:
    static constexpr int kSize = 0xc00;
    static ParticlePool& Get();
    // AllocateParticle(physical): -1 when 0xa00 (0xc00 for a physical effect) are in use
    int Allocate(bool physical);
    void Free(int i);                  // FreeParticle
    void FreeList(int first, int last);  // FreeParticleList (as the original: the count drops by one)
    Particle& operator[](int i) { return m_pool[size_t(i)]; }
    const Particle& operator[](int i) const { return m_pool[size_t(i)]; }
    int Used() const { return m_used; }
    void Reset();  // tests / level change: everything free

private:
    std::vector<Particle> m_pool;
    int m_free = -1;  // gp-0x6aa4
    int m_used = 0;   // gp-0x6aac
};

// CParticleState::UpdateParticle on the library's states (0: the particle's life is over)
bool UpdateParticleState(const ParticleLibrary& lib, int state, Particle& p, float dt, float t);
// CParticleState::GetMaxLifetime 0x4a0850: the state's lifetime plus its successors'
float StateMaxLifetime(const ParticleLibrary& lib, int state);

// CParticleWind (ZeroUnknown, +0xc the wind type bits an emitter's +0x10 selects)
class ParticleWind {
public:
    explicit ParticleWind(uint32_t type) : type(type) {}
    virtual ~ParticleWind() = default;
    virtual bool Update(float dt) { (void)dt; return true; }  // CParticleWind::Update 0x4a07b0
    virtual void UpdateParticle(Particle& p, float dt) = 0;
    uint32_t type;
};

// CParticleDirectionalWind (type 2): pos += velocity x dt
class ParticleDirectionalWind : public ParticleWind {
public:
    ParticleDirectionalWind() : ParticleWind(2) {}
    void UpdateParticle(Particle& p, float dt) override;
    scene::Vec3 velocity;  // +0x10
};

// CParticleAmbientWind (0x54): the level's wind (GameSimWorld::LoadAll's WIND record); its direction and speed wander
// with the projectile random stream
class ParticleAmbientWind : public ParticleDirectionalWind {
public:
    // (angle, angular noise, speed noise, change interval): CreateAmbientWind passes (angle, speed, 0.1, 15)
    ParticleAmbientWind(float angle, float angleNoise, float speedNoise, float interval);
    bool Update(float dt) override;
    float minSpeed = 0, maxSpeed = 2.0f;  // +0x1c, +0x20
    float targetAngle;                    // +0x24
    float angleNoise, speedNoise, interval;  // +0x28, +0x2c, +0x30
    float time = 0;                       // +0x34
    float angle;                          // +0x38
    float angleSpeed, speed, speedChange;  // +0x3c, +0x40, +0x44
    float timer;                          // +0x48
};

// CParticleExplosionWind (0x30, type 4): pushes particles out of a shrinking sphere
class ParticleExplosionWind : public ParticleWind {
public:
    ParticleExplosionWind(const scene::Vec3& pos, float radius, float duration);
    bool Update(float dt) override;
    void UpdateParticle(Particle& p, float dt) override;
    scene::Vec3 pos;            // +0x10
    float radius, curRadius, curRadius2, duration, time = 0;  // +0x1c, +0x20, +0x24, +0x28, +0x2c
};

class ParticleEmitter {
public:
    ParticleEmitter(const ParticleLibrary* lib, int desc);
    ~ParticleEmitter();
    ParticleEmitter(const ParticleEmitter&) = delete;
    ParticleEmitter& operator=(const ParticleEmitter&) = delete;

    const ParticleDesc& Desc() const { return m_lib->descs[size_t(m_desc)]; }
    int DescIndex() const { return m_desc; }
    float GetLifeTime() const;
    void Kill();
    // Update(m, effect velocity, bounds (min x y z, max x y z) or null, dt, physical, behind the camera); false
    // when the emitter is finished
    bool Update(const scene::Mat4& m, const scene::Vec3& vel, float* bounds, float dt, bool physical, bool behind);
    // the particles in list order
    template <class F> void ForEach(F f) const {
        const ParticlePool& pool = ParticlePool::Get();
        for (int i = first; i >= 0; i = pool[i].next) f(pool[i]);
    }

    std::unique_ptr<ParticleEmitter> nested;  // +0x04
    int envCollisions = 0;                    // +0x08 ECMODE: 1 the ground plane y = 0, 2 Havok rays
    float particleCollisions = 0;             // +0x0c
    uint32_t windType = 0xffffffffu;          // +0x10
    float wind = 1.0f;                        // +0x14
    float birthFactor = 1.0f;                 // +0x18
    float inheritSpeed = 0;                   // +0x1c
    bool die = false;                         // +0x20
    float age = 0, rest = 0, stopTime = 0;    // +0x24, +0x28, +0x2c
    int first = -1, last = -1;                // +0x3c, +0x40
    int alive = 0, max = 0;                   // +0x44, +0x48

private:
    const ParticleLibrary* m_lib;
    int m_desc;
};

// What the renderers group by (CParticleDesc +0x9c after Setup: the renderer CParticleTextureRenderer::Get /
// CParticleMeshRenderer::Get returns for (geometry, blend mode, type), shared by equal keys)
struct RendererKey {
    ParticleGeometry kind = ParticleGeometry::Texture;
    uint32_t geometry = 0;
    int blend = 0, type = 0;
    bool operator==(const RendererKey& o) const {
        return kind == o.kind && geometry == o.geometry && blend == o.blend && type == o.type;
    }
    // GetRenderType: 1 the mesh renderer (RenderSolid, which nothing calls on the PS2), 2 the texture renderers
    int RenderType() const { return kind == ParticleGeometry::Mesh ? 1 : 2; }
};

class ParticleEffect {
public:
    explicit ParticleEffect(const ParticleLibrary* lib) : m_lib(lib) {}
    // AttachEmitter: the update list, and the render list of the emitter's renderer type (the nested emitter's when
    // there is one; type 2 is kept newest first)
    void AttachEmitter(std::unique_ptr<ParticleEmitter> e);
    void Setup();  // CreateRenderGroup over the type 2 list
    bool Update(const scene::Mat4& camera, float dt, bool physical, bool computeBounds);
    void Kill();
    float GetStopTime() const;
    uint32_t GetDescCRC() const;
    void EnableOptimization(bool on) { optimise = on; }
    void EnableEnvironmentCollisions(int mode);
    void EnableParticleCollisions(float f);
    void EnableWinds(float f);
    void EnableWindsEx(uint32_t type, float f);
    void EnableInheritSpeed(float f);
    void SetMatrix(const scene::Mat4& m) { local = m; }
    scene::Mat4 World() const { return parentWorld ? scene::Mul(local, parentWorld()) : local; }
    int TotalRenderParticles() const;  // Render's count over the type 2 list

    struct RenderGroup {  // CRenderGroup (0x10): consecutive type 2 emitters with one renderer
        int count = 0;
        RendererKey renderer;
    };
    const std::vector<std::unique_ptr<ParticleEmitter>>& Emitters() const { return m_emitters; }
    const std::vector<ParticleEmitter*>& RenderList() const { return m_renderList; }
    const std::vector<RenderGroup>& Groups() const { return m_groups; }

    scene::Mat4 local;                         // +0x20 (ZeroObject local matrix)
    std::function<scene::Mat4()> parentWorld;  // the ZeroObject parent's world matrix (CreateEffect(crc, obj, ..))
    float bounds[4] = {1.0f, 1.0f, 1.0f, 1.41f};  // +0x60.. the ZeroSphere extents and radius
    bool hidden = false;                       // ZeroObject +0x1c bit 1
    float birthFactor = 1.0f;                  // +0xb4
    bool distanceRange = false;                // +0xb8 (+0xbc near, +0xc0 far)
    float nearDist = 0, farDist = 0;
    bool frozen = false;                       // +0xc4: not updated while someone else holds it
    bool optimise = false;                     // +0xc5
    scene::Vec3 lastPos;                       // +0xc8

private:
    RendererKey KeyOf(const ParticleEmitter& e) const;
    [[maybe_unused]] const ParticleLibrary* m_lib;
    std::vector<std::unique_ptr<ParticleEmitter>> m_emitters;  // +0x80 count, +0x88 list
    std::vector<ParticleEmitter*> m_renderList;                // +0x98 / +0xa0 (type 2)
    int m_solidCount = 0, m_otherCount = 0;                    // +0x8c (type 1), +0xa4 (type 3)
    std::vector<RenderGroup> m_groups;                         // +0xb0
};

class ParticleManager {
public:
    static ParticleManager* Get();
    static void Destroy();

    // Setup(descs, count): the level's library (FindDescriptor's tree keeps the first desc of a name)
    void Setup(std::shared_ptr<const ParticleLibrary> lib);
    // between levels: every effect and wind dropped (the manager's lists are emptied with the level)
    void Clear();
    const ParticleLibrary* Library() const { return m_lib.get(); }
    int FindDescriptor(uint32_t crc) const;
    static RendererKey KeyOf(const ParticleDesc& d);

    std::shared_ptr<ParticleEffect> CreateEffect(uint32_t crc, const scene::Mat4& m);
    std::shared_ptr<ParticleEffect> CreateEffect(uint32_t crc, const scene::Vec3& pos);
    std::shared_ptr<ParticleEffect> CreateEffect(uint32_t crc, const scene::Vec3& pos, const scene::Vec3& dir);
    std::shared_ptr<ParticleEffect> CreateEffect(uint32_t crc, std::function<scene::Mat4()> parent,
                                                 const scene::Mat4& m);
    std::shared_ptr<ParticleEffect> CreatePhysicalEffect(uint32_t crc, const scene::Vec3& pos);
    std::shared_ptr<ParticleAmbientWind> CreateAmbientWind(float angle, float speed);
    std::shared_ptr<ParticleExplosionWind> CreateExplosionWind(const scene::Vec3& pos, float radius, float duration);

    // Update(dt) with the camera's world matrix (CCameraManager's current camera)
    void Update(float dt, const scene::Mat4& camera);
    void UpdateImpl(float dt, const scene::Mat4& camera);

    const std::vector<std::shared_ptr<ParticleEffect>>& Effects() const { return m_effects; }
    const std::vector<std::shared_ptr<ParticleEffect>>& PhysicalEffects() const { return m_physical; }
    const std::vector<std::shared_ptr<ParticleWind>>& Winds() const { return m_winds; }

private:
    std::shared_ptr<ParticleEffect> Build(int desc, const scene::Mat4& m);
    std::shared_ptr<const ParticleLibrary> m_lib;
    std::vector<int> m_sorted;  // desc indices by name (stable): the ZeroTree
    int m_counter = 0;          // +0x10 the effect whose bounds are recomputed
    std::vector<std::shared_ptr<ParticleEffect>> m_effects;   // +0x14..+0x1c
    std::vector<std::shared_ptr<ParticleEffect>> m_physical;  // +0x20..+0x28
    std::vector<std::shared_ptr<ParticleWind>> m_winds;       // +0x38..+0x40
};

}  // namespace fsw::effects
