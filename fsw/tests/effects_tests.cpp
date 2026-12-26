// The particle system: the PSE table importer on a synthetic pak, CParticleState / CParticleEmitter / CParticleEffect /
// CParticleManager on hand-made definitions (values worked out from the decompiled code), the winds, the renderers'
// quads, the dev trigger's parser; `--data`: Train1.pak's particle library (FSW_TEST_INSTALL, else skipped with 77).
#include "game/pc_options.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "bolt/mmifile.h"
#include "effects/ambient.h"
#include "effects/camera_gfx.h"
#include "effects/effects_level.h"
#include "effects/effects_manager.h"
#include "effects/flies.h"
#include "effects/fog_of_war.h"
#include "effects/particle_render.h"
#include "effects/particle_storm.h"
#include "effects/particles.h"
#include "effects/projector.h"
#include "game/ai.h"
#include "game/ai_cellmap.h"
#include "game/ai_fire.h"
#include "game/camera.h"
#include "game/input_map.h"
#include "game/players.h"
#include "main/mission_handler.h"
#include "main/settings.h"
#include "script/script.h"
#include "script/script_manager.h"
#include "game/level_data.h"
#include "utility/ptree.h"
#include "game/objects.h"
#include "game/physics.h"
#include "game/rules_manager.h"
#include "game/weapon.h"
#include "game/zero_world.h"
#include "render/frame_layout.h"
#include "import/ps2/particle_pak.h"
#include "import/ps2/scene_pak.h"
#include "interface/crc.h"
#include "main/pakview.h"
#include "main/wld.h"
#include "managers/random_manager.h"
#include "mmi/trig.h"

using namespace fsw;
using namespace fsw::effects;
using scene::Mat4;
using scene::Vec3;

static int g_failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++g_failures; } } while (0)

static bool Near(float a, float b, float eps = 1e-4f) { return std::fabs(a - b) <= eps; }

static void put32(std::vector<uint8_t>& b, size_t o, uint32_t v) {
    for (int i = 0; i < 4; ++i) b[o + i] = uint8_t(v >> (8 * i));
}
static void putf(std::vector<uint8_t>& b, size_t o, float f) {
    uint32_t v;
    std::memcpy(&v, &f, 4);
    put32(b, o, v);
}

static void Importer() {
    // header 0x800, main block 0x1000 at 0x800: two states at main+0x100, two descs at main+0x200
    std::vector<uint8_t> p(0x800 + 0x1000);
    put32(p, 0x1c8, 0);
    put32(p, 0x178, 0x1000);
    put32(p, 0x5c, 0x74), put32(p, 0xd4, 0x100), put32(p, 0x14c, 2);
    put32(p, 0x60, 0xac), put32(p, 0xd8, 0x200), put32(p, 0x150, 2);
    const size_t s0 = 0x800 + 0x100, s1 = s0 + 0x74, d0 = 0x800 + 0x200, d1 = d0 + 0xac;
    put32(p, s0, 2), putf(p, s0 + 4, 0.5f), putf(p, s0 + 0xc, 2.0f), putf(p, s0 + 0x10, 200.0f), putf(p, s0 + 0x30, 3.0f);
    putf(p, s0 + 0x50, 1.0f), putf(p, s0 + 0x68, 4.0f), put32(p, s0 + 0x70, 0x100 + 0x74);
    putf(p, s1 + 4, 1.0f);
    put32(p, d0, 0x1234), putf(p, d0 + 4, 5.0f), putf(p, d0 + 0xc, 0.25f), putf(p, d0 + 0x3c + 4, 1.5f);
    put32(p, d0 + 0x6c, 4), put32(p, d0 + 0x70, 1), putf(p, d0 + 0x78 + 12, 128.0f), put32(p, d0 + 0x98, 0x99);
    put32(p, d0 + 0x9c, 1), put32(p, d0 + 0xa0, 0x200 + 0xac), put32(p, d0 + 0xa8, 0x100);
    put32(p, d1, 0x1234), put32(p, d1 + 0x9c, 0), put32(p, d1 + 0xa4, 0x200), put32(p, d1 + 0xa8, 0x100 + 0x74);
    PakView pak;
    CHECK(pak.Load(p));
    ParticleLibrary lib;
    std::string err;
    CHECK(LoadParticleLibrary(pak, &lib, &err));
    CHECK(lib.states.size() == 2 && lib.descs.size() == 2);
    CHECK(lib.states[0].movement == 2 && lib.states[0].lifetime == 0.5f && lib.states[0].ooLifetime == 2.0f);
    CHECK(lib.states[0].colour[0] == 200.0f && lib.states[0].size == 3.0f && lib.states[0].targetVel.x == 1.0f);
    CHECK(lib.states[0].velScale == 4.0f && lib.states[0].next == 1 && lib.states[1].next == -1);
    const ParticleDesc& a = lib.descs[0];
    CHECK(a.name == 0x1234 && a.nParticles == 5.0f && a.birthRate == 0.25f && a.position.y == 1.5f);
    CHECK(a.type == 4 && a.blendMode == 1 && a.colour[3] == 128.0f && a.geometry == 0x99);
    CHECK(a.geometryType == ParticleGeometry::Texture && a.chained == 1 && a.nested == -1 && a.firstState == 0);
    CHECK(a.surface == -1);  // no such surface in the pak
    CHECK(lib.descs[1].geometryType == ParticleGeometry::Mesh && lib.descs[1].nested == 0 && lib.descs[1].firstState == 1);
    // PC and Xbox carry export pointers instead of PS2 main-block offsets.
    for (const unsigned slots : {30u, 31u}) {
        auto foreign = p;
        std::fill_n(foreign.begin(), 0x800, 0);
        put32(foreign, 0, 3);
        put32(foreign, 4, slots == 30 ? 0x1d4 : 0x1e0);
        put32(foreign, 0x10, 20);
        put32(foreign, 12 + 12 * slots + 4, 0x1000);
        const unsigned first = slots - 10;
        const unsigned stride = slots == 31 ? 0xbc : 0xac;
        for (unsigned i : {first, first + 1}) {
            put32(foreign, 12 + 4 * i, i == first ? 0x74 : stride);
            put32(foreign, 12 + 4 * (slots + i), pc::Pak::Base + (i == first ? 0x100 : 0x200));
            put32(foreign, 12 + 4 * (2 * slots + i), 2);
        }
        const auto base = pc::Pak::Base;
        put32(foreign, s0 + 0x70, base + 0x174);
        const auto links = d0 + stride - 12;
        if (slots == 31) {
            // GOG adds a texture rectangle before the links.
            std::fill_n(foreign.begin() + d0 + 0xa0, 16, 0);
            putf(foreign, d0 + 0xa0, 0.25f);
            std::fill_n(foreign.begin() + d0 + stride, stride, 0);
        }
        put32(foreign, links, base + 0x200 + stride);
        put32(foreign, links + 4, 0);
        put32(foreign, links + 8, base + 0x100);
        put32(foreign, links + stride + 4, base + 0x200);
        put32(foreign, links + stride + 8, base + 0x174);
        PakView view;
        ParticleLibrary imported;
        CHECK(view.Load(foreign) && view.Pc());
        CHECK(LoadParticleLibrary(view, &imported, &err));
        CHECK(imported.states.size() == 2 && imported.states[0].next == 1);
        CHECK(imported.descs.size() == 2 && imported.descs[0].chained == 1 &&
              imported.descs[1].nested == 0 && imported.descs[1].firstState == 1);
        put32(foreign, links + stride + 4, base + 0x204);
        CHECK(view.Load(foreign) && !LoadParticleLibrary(view, &imported, &err));
        put32(foreign, links + stride + 4, 0);
        put32(foreign, 12 + 4 * first, 0x70);
        CHECK(view.Load(foreign) && !LoadParticleLibrary(view, &imported, &err));
    }
    // a link into the middle of a record, a table past the main block
    put32(p, d1 + 0xa4, 0x200 + 4);
    PakView bad;
    CHECK(bad.Load(p));
    CHECK(!LoadParticleLibrary(bad, &lib, &err));
    put32(p, d1 + 0xa4, 0);
    put32(p, 0x150, 100);
    PakView bad2;
    CHECK(bad2.Load(p));
    CHECK(!LoadParticleLibrary(bad2, &lib, &err));
}

static ParticleState State(int movement, float life) {
    ParticleState s;
    s.movement = movement;
    s.lifetime = life;
    s.ooLifetime = 1.0f / life;
    return s;
}

static void States() {
    ParticleLibrary lib;
    ParticleState s = State(1, 1.0f);
    s.colour[0] = 255.0f, s.colour[3] = 128.0f, s.size = 2.0f, s.accel = {0, -10, 0};
    lib.states.push_back(s);
    Particle p;
    p.vel = {1, 0, 0};
    p.size = 1.0f;
    // first step: the state's changes per second, then the integration with the old velocity
    CHECK(UpdateParticleState(lib, 0, p, 0.1f, 0.0f));
    CHECK(Near(p.pos.x, 0.1f) && Near(p.pos.y, 0.0f) && Near(p.vel.y, -1.0f));
    CHECK(Near(p.colour[0], 25.5f) && Near(p.colour[3], 12.8f) && Near(p.size, 1.1f));
    // t - dt = 0: the changes are worked out again from the current values (as the original does)
    CHECK(UpdateParticleState(lib, 0, p, 0.1f, 0.1f));
    CHECK(Near(p.pos.x, 0.2f) && Near(p.pos.y, -0.1f) && Near(p.vel.y, -2.0f));
    CHECK(Near(p.colour[0], 25.5f + 229.5f * 0.1f) && Near(p.size, 1.1f + 0.9f * 0.1f));
    // later steps keep the deltas
    const float c = p.colour[0];
    CHECK(UpdateParticleState(lib, 0, p, 0.1f, 0.5f));
    CHECK(Near(p.colour[0], c + 229.5f * 0.1f));
    // the state ends inside the step and has no successor: the particle dies
    CHECK(!UpdateParticleState(lib, 0, p, 0.1f, 0.95f));
    // a successor gets the time past the end
    lib.states[0].next = 1;
    ParticleState n = State(2, 2.0f);
    n.targetVel = {0, 0, 4};
    lib.states.push_back(n);
    Particle q;
    q.vel = {0, 0, 2};
    CHECK(UpdateParticleState(lib, 0, q, 0.1f, 0.95f));
    // 0.05 in state 0, then 0.05 in state 1 with accel (target - v) / 2
    // (its acceleration was never set: the particle starts past state 0's beginning)
    CHECK(Near(q.pos.z, 0.2f, 1e-5f) && Near(q.vel.y, 0.0f) && Near(q.accel.z, 1.0f) && Near(q.vel.z, 2.05f));
    CHECK(Near(StateMaxLifetime(lib, 0), 3.0f));
    // movement 3: toward target x scale
    lib.states[1].movement = 3;
    lib.states[1].velScale = 0.5f;
    Particle r;
    CHECK(UpdateParticleState(lib, 1, r, 0.1f, 0.0f));
    CHECK(Near(r.accel.z, 1.0f));
}

static ParticleLibrary EmitterLib() {
    ParticleLibrary lib;
    ParticleState s = State(0, 10.0f);
    s.colour[0] = 10.0f, s.colour[1] = 20.0f, s.colour[2] = 30.0f, s.colour[3] = 40.0f, s.size = 1.0f;
    lib.states.push_back(s);
    ParticleDesc d;
    d.name = 0xa;
    d.nParticles = 3.0f;
    d.birthRate = 0.1f;
    d.velocity = 2.0f;
    d.direction = {0, 1, 0};
    d.size = 1.0f;
    d.colour[0] = 10.0f, d.colour[1] = 20.0f, d.colour[2] = 30.0f, d.colour[3] = 40.0f;
    d.firstState = 0;
    d.geometry = 0x77;
    lib.descs.push_back(d);
    return lib;
}

static void Emitter() {
    CRandomManager::Destroy();
    ParticlePool::Get().Reset();
    ParticleManager::Destroy();
    ParticleLibrary lib = EmitterLib();
    ParticleEmitter e(&lib, 0);
    CHECK(Near(e.GetLifeTime(), 0.2f) && Near(e.stopTime, 0.2f));
    Mat4 m;
    m.m[3][0] = 5.0f;
    CHECK(e.Update(m, {}, nullptr, 0.25f, false, false));
    // the count (one random number) and two births (14 each) from the effects stream
    ZeroRandom ref(0);
    for (int i = 0; i < 1 + 2 * 14; ++i) ref.GetRand();
    CHECK(CRandomManager::Get()->GetEffectsRand()->Seed() == ref.Seed());
    CHECK(e.max == 3 && e.alive == 2 && Near(e.age, 0.2f) && Near(e.rest, 0.05f, 1e-5f));
    int n = 0;
    e.ForEach([&](const Particle& p) {
        CHECK(Near(p.pos.x, 5.0f) && Near(p.pos.y, 0.5f) && Near(p.vel.y, 2.0f) && Near(p.time, 0.25f));
        CHECK(p.index == uint32_t(n));
        CHECK(p.colour[0] == 10.0f && p.size == 1.0f);
        ++n;
    });
    CHECK(n == 2 && ParticlePool::Get().Used() == 2);
    // behind the camera a non-physical emitter does not give birth (and the stream does not advance)
    ParticleEmitter b(&lib, 0);
    const uint32_t seed = CRandomManager::Get()->GetEffectsRand()->Seed();
    CHECK(b.Update(m, {}, nullptr, 0.25f, false, true));
    CHECK(b.alive == 0);
    ZeroRandom ref2(seed);
    ref2.GetRand();
    CHECK(CRandomManager::Get()->GetEffectsRand()->Seed() == ref2.Seed());
    // a physical emitter starts from the projectile stream's state
    ParticleEmitter ph(&lib, 0);
    CRandomManager::Get()->GetProjectileRand()->SetSeed(1234);
    ph.Update(m, {}, nullptr, 0.15f, true, false);
    ZeroRandom ref3(1234);
    for (int i = 0; i < 1 + 14; ++i) ref3.GetRand();
    CHECK(CRandomManager::Get()->GetEffectsRand()->Seed() == ref3.Seed());
    CHECK(CRandomManager::Get()->GetProjectileRand()->Seed() == 1234u);
    // the bounds and the inherited velocity
    float bb[6] = {1e30f, 1e30f, 1e30f, -1e30f, -1e30f, -1e30f};
    ParticleEmitter v(&lib, 0);
    v.inheritSpeed = 0.5f;
    v.Update(m, {2, 0, 0}, bb, 0.15f, false, false);
    CHECK(v.alive == 1);
    v.ForEach([&](const Particle& p) {
        // pos += extVel x dt (1 x 0.15), the velocity 2 up, extVel then x (1 - dt)
        CHECK(Near(p.pos.x, 5.15f) && Near(p.pos.y, 0.3f) && Near(p.extVel.x, 0.85f));
    });
    CHECK(Near(bb[0], 5.15f) && Near(bb[4], 0.3f));
    // the particles die at the end of their states; the emitter ends once it is past its stop time and empty
    lib.states[0].lifetime = 0.3f, lib.states[0].ooLifetime = 1.0f / 0.3f;
    ParticleEmitter d(&lib, 0);
    int frames = 0;
    while (d.Update(m, {}, nullptr, 0.1f, false, false) && frames < 100) ++frames;
    CHECK(frames > 3 && frames < 20 && d.alive == 0);
    // no state: Update says finished
    lib.descs[0].firstState = -1;
    ParticleEmitter none(&lib, 0);
    CHECK(!none.Update(m, {}, nullptr, 0.25f, false, false));
}

static void Ground() {
    ParticleLibrary lib = EmitterLib();
    lib.descs[0].direction = {0, -1, 0};
    lib.descs[0].velocity = 10.0f;
    Mat4 m;
    m.m[3][1] = 0.5f;
    ParticleEmitter e(&lib, 0);
    e.envCollisions = 1;
    e.Update(m, {}, nullptr, 0.15f, false, false);
    CHECK(e.alive == 1);
    // from 0.5 down 1.5: back at y = 0.001, the rest of the step (0.5) as the impulse, velocity x 0.1
    e.ForEach([&](const Particle& p) {
        CHECK(Near(p.pos.y, 0.001f) && Near(p.impulse.y, -0.5f + 0.5f - 0.001f + 0.5f, 1e-4f) && Near(p.vel.y, -1.0f));
    });
}

static void Winds() {
    // With zero separation PAL leaves the displacement at zero (0x2abc30, 0x2a6ac8).
    {
        ParticleExplosionWind local({2, -1, 3}, 4.0f, 2.0f);
        Particle center;
        center.pos = {2, -1, 3};
        local.UpdateParticle(center, 0.25f);
        CHECK(center.pos.x == 2 && center.pos.y == -1 && center.pos.z == 3);
        center.pos = {3, -1, 3};
        local.UpdateParticle(center, 0.25f);
        CHECK(center.pos.x == 3.75f && center.pos.y == -1 && center.pos.z == 3);
        ParticleLibrary lib = EmitterLib();
        lib.descs[0].velocity = 0;
        ParticleEmitter coincident(&lib, 0);
        coincident.particleCollisions = 1;
        Mat4 world;
        world.m[3][0] = 2;
        coincident.Update(world, {}, nullptr, 0.25f, false, false);
        CHECK(coincident.alive >= 2);
        coincident.ForEach([](const Particle& point) {
            CHECK(point.pos.x == 2 && point.pos.y == 0 && point.pos.z == 0);
        });
    }
    // the explosion wind: radius shrinks linearly over its duration; particles inside are pushed out
    ParticleExplosionWind w({0, 0, 0}, 4.0f, 2.0f);
    CHECK(w.type == 4 && w.curRadius == 4.0f);
    CHECK(w.Update(0.5f) && w.curRadius == 4.0f && w.time == 0.5f);
    CHECK(w.Update(0.5f) && Near(w.curRadius, 3.0f));
    Particle p;
    p.pos = {1, 0, 0};
    w.UpdateParticle(p, 0.5f);
    CHECK(Near(p.pos.x, 2.0f));
    p.index = 0x80000000u;  // the flag bit: not pushed
    w.UpdateParticle(p, 0.5f);
    CHECK(Near(p.pos.x, 2.0f));
    CHECK(w.Update(1.0f) && !w.Update(0.1f));
    // the directional wind
    ParticleDirectionalWind dw;
    dw.velocity = {1, 0, 2};
    Particle q;
    dw.UpdateParticle(q, 0.5f);
    CHECK(Near(q.pos.x, 0.5f) && Near(q.pos.z, 1.0f));
    // the ambient wind: four projectile random numbers in the constructor; its speed stays in [0, 2], the angular
    // speed in [-0.25, 0.25]; the velocity is horizontal along the angle
    CRandomManager::Destroy();
    ParticleAmbientWind a(1.0f, 0.1f, 0.1f, 15.0f);
    ZeroRandom ref(0);
    for (int i = 0; i < 4; ++i) ref.GetRand();
    CHECK(CRandomManager::Get()->GetProjectileRand()->Seed() == ref.Seed());
    CHECK(a.type == 2 && a.targetAngle == 1.0f && a.maxSpeed == 2.0f);
    for (int i = 0; i < 3000; ++i) {
        CHECK(a.Update(1.0f / 30.0f));
        CHECK(a.speed >= 0.0f && a.speed <= 2.0f && std::fabs(a.angleSpeed) <= 0.25f);
    }
    float s, c;
    MMI::Vu0SinCos(a.angle, &s, &c);
    CHECK(Near(a.velocity.x, c * a.speed) && a.velocity.y == 0.0f && Near(a.velocity.z, s * a.speed));
}

static ParticleLibrary ManagerLib() {
    ParticleLibrary lib = EmitterLib();
    lib.states[0].lifetime = 0.3f, lib.states[0].ooLifetime = 1.0f / 0.3f;
    ParticleDesc d = lib.descs[0];
    // 0: A -> 1 (A); 2: A again (not chained: FindDescriptor keeps 0); 3: B with nested 4; 5: C long-lived
    lib.descs[0].chained = 1;
    lib.descs.push_back(d);
    lib.descs.push_back(d);
    d.name = 0xb, d.nested = 4;
    lib.descs.push_back(d);
    d.name = 0xc0, d.nested = -1;
    lib.descs.push_back(d);
    d.name = 0xc, d.nParticles = 100.0f, d.lifeTime = 1000.0f;
    lib.descs.push_back(d);
    return lib;
}

// Chapter1_2 keeps its burning buildings alive through the script. Releasing
// those handles after the pool restarts used to splice old particles into it.
static void MissionReload() {
    struct Fire : script::CScript {
        const char* Name() const override { return "Fire"; }
        std::shared_ptr<ParticleEffect> effect;
    };
    auto* pm = ParticleManager::Get();
    auto* scripts = script::CScriptManager::Get();
    auto& pool = ParticlePool::Get();
    for (int pass = 0; pass < 3; ++pass) {
        pm->Clear();
        pm->Setup(std::make_shared<ParticleLibrary>(ManagerLib()));
        scripts->Reset();
        CHECK(pool.Used() == 0);
        auto fire = std::make_unique<Fire>();
        fire->effect = pm->CreateEffect(0xa, Vec3{});
        std::weak_ptr<ParticleEffect> held = fire->effect;
        scripts->AttachScript(std::move(fire));
        pm->Update(.25f, Mat4{});
        CHECK(pool.Used() > 0);
        MissionHandler::Exit();
        CHECK(held.expired());
        CHECK(pool.Used() == 0);
    }
}

// CAISoldierCornerFireAction::Update 0x258e90, watching: the eye sees the contact but something is in the muzzle's
// way (here the cloud at `block`): out from the corner once. With a free muzzle he stays and fires with the round,
// only while the weapon points at the contact.
static void CornerMuzzle(const Vec3& block) {
    using Corner = game::CAISoldierCornerFireAction;
    auto& rules = *game::CRulesManager::Get();
    const auto savedRules = rules;
    auto* projectile = CRandomManager::Get()->GetProjectileRand();
    const auto seed = projectile->Seed();
    rules.rangeShort = 1;
    rules.firingPointBurstsize = 3;
    game::ZeroWorld world;
    game::CSoldier body, other;
    game::CAISoldier shooter, target;
    game::CWeapon gun;
    shooter.body = shooter.human = &body;
    target.body = target.human = &other;
    shooter.SetSide(1);
    shooter.hostileSides = 1;
    target.SetSide(0);
    target.actorFlags |= 2;
    body.world = &world;
    body.node = world.NewObject();
    body.weapons[0] = &gun;
    gun.owner = &body;
    gun.node = world.NewObject();
    gun.muzzle = world.NewObject();
    gun.clip = gun.clipSize = 30;  // (OPFOR never empty theirs: the shot is seen by its clip of the body)
    gun.typeCrc = 0x2b2b4a49u;
    const Vec3 feet = block + Vec3{0, -1.9f, 30}, away = block + Vec3{20, -1.9f, 0};
    const Vec3 up{0, 1, 0};  // (the body's centre)
    body.curPos = feet, body.lodPos = feet + up;
    other.curPos = away, other.lodPos = away + up;
    const Vec3 dir = away - feet;
    body.curAngle = std::atan2(dir.x, dir.z);
    body.physicsActive = true;
    scene::Mat4 barrel;  // the weapon's first row is its barrel
    const Vec3 ahead = scene::Normalize(dir);
    barrel.m[0][0] = ahead.x, barrel.m[0][1] = ahead.y, barrel.m[0][2] = ahead.z;
    barrel.m[3][0] = feet.x, barrel.m[3][1] = feet.y + 1.5f, barrel.m[3][2] = feet.z;
    world.SetLocal(gun.node, barrel);
    scene::Animation ready;
    auto tables = std::make_unique<game::SoldierTables>();
    for (int idle : {game::IDLE_STD_SIGHT, game::IDLE_STD_SIGHT_SHIFT_L}) tables->shoot[idle].anim = &ready;
    body.tables = tables.get();
    body.SetIdlePosture(game::IDLE_STD_SIGHT);
    body.QueueAnim(game::HumanAnim::IDLE, game::IDLE_STD_SIGHT, 0, 0, {}, {}, 0, 1, 1);
    shooter.scanDir = scene::Normalize(dir);
    shooter.scanFov = 100;
    shooter.threatTracker.Search(shooter, {&target});
    const auto* threat = shooter.threatTracker.ChooseThreat();
    CHECK(threat && threat->Visible());
    if (!threat) return;
    game::CAICellEdge edge{};
    edge.v2 = {1, 0, 0};
    game::CornerFormation corner;
    corner.edge = &edge;
    const auto watch = [&](const Vec3& muzzle, float turn, int idle) {
        scene::Mat4 at;
        at.m[3][0] = muzzle.x, at.m[3][1] = muzzle.y, at.m[3][2] = muzzle.z;
        world.SetLocal(gun.muzzle, at);
        body.hTweak = turn;
        body.SetIdlePosture(idle);
        body.queue.front().idle = idle;
        Corner action;
        CHECK(action.Setup(shooter, threat->lastKnown, &corner));
        action.waitUpdates = 0;
        action.flags |= game::CAIAction::kLateSetupDone;
        action.phase = Corner::Watch;
        action.window = 10;
        action.delay = 0;
        rules.AdvanceRoundClock(rules.roundTime);
        CHECK(action.Update(0.02f) && action.targetShift);
        const int phase = action.phase;
        action.Finish(true);
        return phase;
    };
    const Vec3 blocked = block - Vec3{4, 0, 0}, open = feet + Vec3{0, 1.5f, 0};
    CHECK(watch(blocked, 0, game::IDLE_STD_SIGHT) == Corner::BeginRaise && !body.shootAnim);
    CHECK(watch(blocked, 0, game::IDLE_STD_SIGHT_SHIFT_L) == Corner::Watch && !body.shootAnim);
    CHECK(watch(open, 0.2f, game::IDLE_STD_SIGHT) == Corner::Watch && !body.shootAnim);
    CHECK(watch(open, 0, game::IDLE_STD_SIGHT) == Corner::Watch && body.shootAnim);
    projectile->SetSeed(seed);
    rules = savedRules;
}

static void Manager() {
    CRandomManager::Destroy();
    ParticleManager::Destroy();
    ParticleManager* pm = ParticleManager::Get();
    pm->Setup(std::make_shared<ParticleLibrary>(ManagerLib()));
    CHECK(pm->FindDescriptor(0xa) == 0 && pm->FindDescriptor(0xb) == 3 && pm->FindDescriptor(0x5) == -1);
    auto a = pm->CreateEffect(0xa, Vec3{1, 2, 3});
    CHECK(a->Emitters().size() == 2 && a->RenderList().size() == 2 && a->Groups().size() == 1 &&
          a->Groups()[0].count == 2);
    CHECK(a->World().m[3][2] == 3.0f && a->GetDescCRC() == 0xa);
    auto b = pm->CreateEffect(0xb, Vec3{0, 0, 0});
    CHECK(b->Emitters().size() == 1 && b->Emitters()[0]->nested && b->RenderList()[0] == b->Emitters()[0]->nested.get());
    // the nested emitter gives birth at its parent's particles
    {
        Mat4 cam0;
        pm->Update(0.25f, cam0);
        CHECK(b->Emitters()[0]->alive == 2 && b->Emitters()[0]->nested->alive > 0);
    }
    // an unknown effect: no emitters, gone at the next update
    pm->CreateEffect(0x5, Vec3{0, 0, 0});
    CHECK(pm->Effects().size() == 3);
    Mat4 cam;
    pm->Update(0.1f, cam);
    CHECK(pm->Effects().size() == 2);
    // the long-lived effect is killed only once the manager alone holds it
    auto c = pm->CreateEffect(0xc, Vec3{0, 0, 0});
    pm->Update(0.1f, cam);
    CHECK(!c->Emitters()[0]->die);
    std::weak_ptr<ParticleEffect> wc = c;
    c.reset();
    a.reset();
    b.reset();
    for (int i = 0; i < 200 && !pm->Effects().empty(); ++i) pm->Update(0.1f, cam);
    CHECK(pm->Effects().empty() && wc.expired());
    // (the nested emitter's particles outlive its parent's: freed with the effect, FreeParticleList counting one)
    CHECK(ParticlePool::Get().Used() >= 0 && ParticlePool::Get().Used() < 10);
    pm->Clear();
    pm->Setup(std::make_shared<ParticleLibrary>(ManagerLib()));
    {
        std::weak_ptr<ParticleEffect> wa = pm->CreateEffect(0xa, Vec3{0, 0, 0});
        for (int i = 0; i < 200 && !wa.expired(); ++i) pm->Update(0.1f, cam);
        CHECK(wa.expired() && ParticlePool::Get().Used() == 0);
    }
    // the direction basis: x along the direction, y up, z = x cross y
    auto d = pm->CreateEffect(0xa, Vec3{0, 0, 0}, Vec3{0, 0, 2});
    const Mat4& m = d->local;
    CHECK(Near(m.m[0][2], 1.0f) && Near(m.m[1][1], 1.0f) && Near(m.m[2][0], -1.0f) && Near(m.m[2][1], 0.0f));
    auto u = pm->CreateEffect(0xa, Vec3{0, 0, 0}, Vec3{0, 3, 0});  // near vertical: y from the x axis
    CHECK(Near(u->local.m[0][1], 1.0f) && Near(u->local.m[1][2], -1.0f) && Near(u->local.m[2][0], -1.0f));
    // 0x2a83a0 tests the unnormalised y component. For a short vertical vector the
    // cross product with up vanishes, unlike the separate zero-direction fallback.
    for (float y : {0.5f, -0.5f}) {
        auto shortUp = pm->CreateEffect(0xa, Vec3{1, 2, 3}, Vec3{0, y, 0});
        for (int row = 0; row < 3; ++row)
            for (int col = 0; col < 3; ++col) CHECK(shortUp->local.m[row][col] == 0);
        CHECK(shortUp->local.m[3][2] == 3);
    }
    auto zero = pm->CreateEffect(0xa, Vec3{}, Vec3{});
    CHECK(zero->local.m[0][0] == 1 && zero->local.m[1][1] == 1 && zero->local.m[2][2] == 1);
    // the bounds recomputed for the effect the round robin points at
    pm->Clear();
    pm->Setup(std::make_shared<ParticleLibrary>(ManagerLib()));
    auto e = pm->CreateEffect(0xc0, Vec3{0, 0, 0});
    pm->Update(0.25f, cam);
    CHECK(Near(e->bounds[1], 0.5f) && Near(e->bounds[3], 0.5f));
    // physical effects and the winds
    auto ph = pm->CreatePhysicalEffect(0xc0, Vec3{0, 1, 0});
    CHECK(pm->PhysicalEffects().size() == 1);
    pm->CreateExplosionWind({0, 0, 0}, 1.0f, 0.2f);
    CHECK(pm->Winds().size() == 1);
    for (int i = 0; i < 5; ++i) pm->Update(0.1f, cam);
    CHECK(pm->Winds().empty());
    pm->Clear();
    CHECK(pm->Effects().empty() && pm->PhysicalEffects().empty() && ParticlePool::Get().Used() == 0);

    // CProjectile::Update budgets three clouds at full rate, then
    // applies a common birth factor with a floor of one quarter.
    auto lib = std::make_shared<ParticleLibrary>(ManagerLib());
    lib->descs[4].name = CalcStrCRC("smoke_grenade");
    pm->Setup(lib);
    // First live MOUT3 cloud particle at tick 31202. A visual effect
    // alone must not affect either trace. The physical copy does.
    const Vec3 center{-123.38567f, 2.43849f, -40.47363f};
    const Vec3 from = center - Vec3{4, 0, 0}, to = center + Vec3{4, 0, 0};
    auto addParticle = [&](ParticleEffect& effect) {
        auto& emitter = *effect.Emitters()[0];
        auto& pool = ParticlePool::Get();
        emitter.first = emitter.last = pool.Allocate(true);
        emitter.alive = 1;
        auto& particle = pool[emitter.first];
        particle.next = -1;
        particle.pos = center;
        particle.size = 3.34971f;
    };
    addParticle(*pm->CreateEffect(lib->descs[4].name, center));
    CHECK(!game::CPhysicsManager::TraceLine(from, to, nullptr, nullptr, true, false));
    // GetHitProbability traces eye to eye, while DistortBullet traces
    // the longer visual segment. The smoke penalty applies once.
    auto rules = *game::CRulesManager::Get();
    rules.rangeShort = rules.rangeMedium = 0;
    rules.hitprobOpforEasy = rules.hitprobLongrange = 1;
    rules.hitprobSmoke = .4f;
    game::CSoldier recipient;
    recipient.curPos = to - Vec3{0, 1.9f, 0};
    game::CAISoldier target;
    target.body = target.human = &recipient;
    target.SetSide(0);
    auto roll = [&]() {
        ZeroRandom random(1234);  // First aim roll is 48, between 40 and 100.
        return rules.RollVehicleRound(1, from - Vec3{0, 2, 0}, &target, {}, 1, random);
    };
    using Round = game::CRulesManager::CharacterRound;
    CHECK(roll() == Round::hit);
    game::CWeapon weapon;
    auto& random = *CRandomManager::Get()->GetProjectileRand();
    const auto seed = random.Seed();
    addParticle(*pm->CreatePhysicalEffect(lib->descs[4].name, center));
    CHECK(roll() == Round::missed);
    Vec3 hit, normal;
    CHECK(!game::CPhysicsManager::TraceLine(from, to, &hit, &normal, false, false));
    CHECK(game::CPhysicsManager::TraceLine(from, to, &hit, &normal, true, false));
    CHECK(hit.x == center.x && hit.y == center.y && hit.z == center.z);
    CHECK(normal.x == 1 && normal.y == 0 && normal.z == 0);
    CHECK(game::CPhysicsManager::TraceLineNoDyn(center, center, nullptr, nullptr, true));
    CHECK(!game::CPhysicsManager::TraceLineNoDyn(from, center - Vec3{2, 0, 0}, nullptr, nullptr, true));
    CHECK(game::CPhysicsManager::TraceLineNoDyn(from, center - Vec3{1, 0, 0}, nullptr, nullptr, true));
    CornerMuzzle(center);
    // Staged Lesson 5, tick 192. The PAL particle trace returned
    // this centre. Reuse the Lesson 3 size for an overlapping sphere.
    auto& emitter = *pm->PhysicalEffects().front()->Emitters().front();
    ParticlePool::Get()[emitter.first].pos = {-.36957052f, .32446635f, 165.15773f};
    const Vec3 start{-20.50317f, .24799041f, 165.37033f};
    const Vec3 end{19.49683f, .24799041f, 165.37033f};
    for (bool smoke : {false, true}) {
        random.SetSeed(2818478570u);
        const auto actual = weapon.DistortBullet(start, end, 0, smoke);
        CHECK(Near(actual.x, 19.389408f) && Near(actual.y, .46478727f) && Near(actual.z, 164.59103f));
        CHECK(random.Seed() == 476383259u);
    }
    random.SetSeed(seed);
    pm->Clear();
    pm->Setup(lib);
    auto* ai = game::CAIManager::Get();
    ai->ReleaseGrenade({}, 2, {0, 1, 0}, nullptr);
    ai->Update(.02f);
    CHECK(pm->PhysicalEffects().empty());
    for (int step = 1; step < 251; ++step) ai->Update(.02f);
    CHECK(pm->PhysicalEffects().size() == 1);
    for (int i = 1; i <= 13; ++i) {
        if (i > 1) ai->CreateSmoke({});
        ai->Update(0.02f);
        CHECK(pm->PhysicalEffects().size() == size_t(i));
        for (const auto& cloud : pm->PhysicalEffects())
            CHECK(Near(cloud->birthFactor, i < 4 ? 1.0f : i > 12 ? 0.25f : 3.0f / float(i)));
    }
    pm->Clear();
    pm->Setup(lib);
    ai->CreateSmoke({});
    ai->Update(0.02f);
    CHECK(pm->PhysicalEffects().size() == 1 && pm->PhysicalEffects()[0]->birthFactor == 1);
    ai->Reset();
    pm->Clear();
}

static void Pool() {
    ParticlePool& pool = ParticlePool::Get();
    pool.Reset();
    int got = 0;
    while (pool.Allocate(false) >= 0) ++got;
    CHECK(got == 0xa00);
    int more = 0;
    while (pool.Allocate(true) >= 0) ++more;
    CHECK(more == 0x200 && pool.Used() == 0xc00);
    pool.Free(5);
    CHECK(pool.Allocate(true) == 5);
    pool.Reset();
}

static void Quads() {
    ParticleLibrary lib = EmitterLib();
    ParticleEmitter e(&lib, 0);
    ParticlePool::Get().Reset();
    Mat4 m;
    m.m[3][0] = 1, m.m[3][1] = 2, m.m[3][2] = 3;
    lib.descs[0].direction = {0, 0, 0};
    lib.descs[0].velocity = 0.0f;
    lib.descs[0].size = 0.5f;
    lib.descs[0].colour[0] = 255.9f, lib.descs[0].colour[1] = 128.0f, lib.descs[0].colour[2] = 0.5f;
    lib.descs[0].colour[3] = 64.0f;
    lib.states[0].movement = 0;
    lib.states[0].colour[0] = 255.9f, lib.states[0].colour[1] = 128.0f, lib.states[0].colour[2] = 0.5f;
    lib.states[0].colour[3] = 64.0f, lib.states[0].size = 0.5f;
    e.Update(m, {}, nullptr, 0.15f, false, false);
    CHECK(e.alive == 1);
    RendererKey k;
    k.geometry = 0x77;
    std::vector<scene::ImmediateVertex> v;
    Mat4 cam;  // identity: row 1 (0,1,0), row 2 (0,0,1)
    ParticleRenderer::BuildQuads(k, e, Mat4{}, cam, &v);
    CHECK(v.size() == 4);
    if (v.size() == 4) {
        // the velocity is zero: the particle stays at the emitter
        CHECK(Near(v[0].pos.x, 1) && Near(v[0].pos.y, 2.5f) && Near(v[0].pos.z, 3.5f));
        CHECK(Near(v[1].pos.y, 2.5f) && Near(v[1].pos.z, 2.5f) && Near(v[2].pos.y, 1.5f) && Near(v[2].pos.z, 3.5f));
        CHECK(Near(v[3].pos.y, 1.5f) && Near(v[3].pos.z, 2.5f));
        CHECK(v[0].u == 0 && v[0].v == 0 && v[1].u == 1 && v[1].v == 0 && v[2].u == 0 && v[2].v == 1 && v[3].u == 1);
        CHECK(v[0].colour == 0x40ff8000u && v[3].colour == 0x40ff8000u);
    }
    // the flat renderer: rotation 0 -> the first plane, x = (0, sin, cos) size, y = (-size, 0, 0)
    k.type = 4;
    v.clear();
    ParticleRenderer::BuildQuads(k, e, Mat4{}, cam, &v);
    CHECK(v.size() == 4);
    if (v.size() == 4) CHECK(Near(v[0].pos.x, 0.5f, 1e-3f) && Near(v[0].pos.y, 2.0f, 1e-3f) && Near(v[0].pos.z, 3.5f, 1e-3f));
    // a rotated standard quad: A' = (row1 cos - row2 sin) size
    e.ForEach([](const Particle&) {});
    ParticlePool::Get()[e.first].rotation = 1.5707964f;
    k.type = 0;
    v.clear();
    ParticleRenderer::BuildQuads(k, e, Mat4{}, cam, &v);
    if (v.size() == 4) CHECK(Near(v[0].pos.y, 2.5f, 1e-3f) && Near(v[0].pos.z, 2.5f, 1e-3f));
}

static void RenderPath() {
    // the immediate quad list through a runtime particle material: two triangles per quad (0 1 2, 1 2 3); untextured
    // colours: RGB x 1, alpha x 128 / 255
    scene::Scene sc;
    ParticleLibrary lib = EmitterLib();
    ParticleRenderer r;
    r.Setup(&sc, lib);
    RendererKey k = ParticleManager::KeyOf(lib.descs[0]);
    const int mat = r.Material(k);
    CHECK(mat >= 0 && sc.materials[size_t(mat)].m.bucket == 6 && sc.materials[size_t(mat)].m.b5c == 0xb4);
    scene::ImmediateVertex q[4];
    for (int i = 0; i < 4; ++i) q[i].pos = {float(i), 0, 5}, q[i].colour = 0xff804020u;
    render::DisplayList list;
    sc.RenderQuadList(mat, q, 4, list, nullptr);
    CHECK(list.vertices().size() == 6);
    if (list.vertices().size() == 6) {
        const render::Vertex& a = list.vertices()[0];
        CHECK(a.r == 0x80 && a.g == 0x40 && a.b == 0x20 && a.a == 0x80);
    }
    // 0x2a5e18 tests the effect's oriented extents before scheduling a callback.
    ParticleManager pm;
    pm.Setup(std::make_shared<ParticleLibrary>(lib));
    auto effect = pm.CreateEffect(0xa, Vec3{4, 0, 6});
    effect->Update(Mat4{}, 0.15f, false, false);
    effect->bounds[0] = 0.2f, effect->bounds[1] = 3, effect->bounds[2] = 0.25f;
    effect->bounds[3] = std::sqrt(9.1025f);
    scene::ZeroCameraView cam;
    cam.proj.m[2][0] = 1.19175363f;
    cam.proj.m[1][1] = 1.58900487f;
    sc.SetCamera(cam);
    sc.preSubmit = [&] { r.Submit(sc, pm); };
    auto callbacks = [&] {
        scene::RenderStats stats;
        render::DisplayList frame;
        sc.Render(frame, {}, &stats);
        return stats.perBucket[6];
    };
    CHECK(callbacks() == 0);
    effect->local.m[1][1] = effect->local.m[2][2] = 0;
    effect->local.m[1][2] = 1, effect->local.m[2][1] = -1;
    CHECK(callbacks() == 1);
    // FSW.dll's Get on a PC level: the texture "heat" is the heat renderer (not drawn by the standard one), a PS2
    // level draws it with the standard renderer (its texture is transparent there)
    lib.descs[0].geometry = 0xf123331c;
    ParticleRenderer heatPs2, heatPc;
    heatPs2.Setup(&sc, lib);
    heatPc.Setup(&sc, lib, ParticleRenderer::Heat::Refraction);
    CHECK(heatPs2.Material(ParticleManager::KeyOf(lib.descs[0])) >= 0);
    CHECK(heatPc.Material(ParticleManager::KeyOf(lib.descs[0])) == -1);
    ParticleManager fire;
    fire.Setup(std::make_shared<ParticleLibrary>(lib));
    auto heat = fire.CreateEffect(0xa, Vec3{6, 0, 0});
    heat->Update(Mat4{}, 0.15f, false, false);
    CHECK(!heat->RenderList().empty() && heat->RenderList()[0]->alive == 1);
    if (heat->RenderList().empty() || !heat->RenderList()[0]->alive) return;
    auto& particle = ParticlePool::Get()[heat->RenderList()[0]->first];
    particle.pos = {6, 0, 0};
    particle.rotation = 1.5f;
    particle.index = 0;
    particle.colour[3] = 255;
    sc.ps2Picture = sc.bloomEnabled = sc.shadows = false;
    auto renderHeat = [&](render::DisplayList& frame) {
        sc.Render(frame, {}, nullptr);
        frame.finishWorld();
    };
    render::DisplayList fans;
    ParticleRenderer xbox;
    xbox.Setup(&sc, lib, ParticleRenderer::Heat::Hidden);
    sc.preSubmit = [&] { xbox.Submit(sc, fire); };
    renderHeat(fans);
    CHECK(fans.draws().empty());
    sc.preSubmit = [&] { heatPc.Submit(sc, fire); };
    sc.pcProps = false;
    renderHeat(fans);
    CHECK(fans.draws().empty());
    sc.pcProps = true;
    const auto seed = CRandomManager::Get()->GetEffectsRand()->Seed();
    fans.beginSplit(render::SplitLayout::SideBySide);
    renderHeat(fans);
    CHECK(fans.vertices().size() == 5 && fans.indices().size() == 12 && fans.sceneCopyAt() == 0);
    if (fans.vertices().size() != 5 || fans.indices().size() != 12) return;
    CHECK(fans.draws()[0].state.texture == render::kSceneColour && !fans.draws()[0].state.depthWrite);
    const uint16_t expected[] = {0,1,4, 1,2,4, 2,3,4, 3,0,4};
    CHECK(std::equal(fans.indices().begin(), fans.indices().end(), expected));
    for (unsigned i = 0; i < 4; ++i) CHECK(!fans.vertices()[i].s && !fans.vertices()[i].t);
    ZeroRandom reference;
    const float u = float(reference.GetRand()) * 0x1p-32f * .02f - .01f;
    const float v = float(reference.GetRand()) * 0x1p-32f * .02f - .01f;
    CHECK(Near(fans.vertices()[4].s, u) && Near(fans.vertices()[4].t, v));
    particle.index = 128;
    particle.colour[3] = 127.5f;
    renderHeat(fans);
    fans.secondView();
    renderHeat(fans);
    fans.endSplit();
    CHECK(fans.sceneCopyAt() == 0 && fans.sceneCopyAt(true) == 2);
    CHECK(fans.vertices().size() == 15 && Near(fans.vertices()[9].s, u * .5f) && Near(fans.vertices()[9].t, v * .5f));
    CHECK(CRandomManager::Get()->GetEffectsRand()->Seed() == seed);
    // blend modes other than 0 / 1: no material
    lib.descs[0].blendMode = 2;
    ParticleRenderer r2;
    r2.Setup(&sc, lib);
    CHECK(r2.Material(ParticleManager::KeyOf(lib.descs[0])) == -1);
}

// A flash that lasts one tick leaves its place in the pool to the next gun's, whose particle has the same running number
// and is just as old. In the pictures between the two ticks it doesn't come from the other muzzle.
static void FlashesBetweenTicks() {
    scene::Scene sc;
    sc.shadows = sc.bloomEnabled = false;
    scene::ZeroCameraView camera;
    camera.proj.m[2][0] = camera.proj.m[1][1] = 1.2f;
    sc.SetCamera(camera);
    ParticleLibrary lib = EmitterLib();
    lib.descs[0].nParticles = 1.0f;
    lib.descs[0].birthRate = 0.01f;
    lib.states[0].lifetime = 0.05f;
    ParticleRenderer r;
    r.Setup(&sc, lib);
    ParticleManager pm;
    pm.Setup(std::make_shared<ParticleLibrary>(lib));
    sc.preSubmit = [&] { r.Submit(sc, pm); };
    auto& pool = ParticlePool::Get();
    pool.Reset();
    render::DisplayList flash[2], moved;
    std::vector<std::shared_ptr<ParticleEffect>> guns;
    std::vector<std::tuple<int, uint32_t, float>> seen;  // the place in the pool, the running number, the age
    for (int i = 0; i < 2; ++i) {
        guns.push_back(pm.CreateEffect(0xa, Vec3{10, 0, float(i)}));
        for (const auto& gun : guns) gun->Update(Mat4{}, 0.04f, false, false);
        const auto& list = guns.back()->RenderList();
        CHECK(pool.Used() == 1 && !list.empty() && list[0]->alive == 1);
        if (list.empty() || list[0]->alive != 1) return;
        auto& p = pool[list[0]->first];
        seen.emplace_back(list[0]->first, p.index, p.time);
        sc.Render(flash[i], {}, nullptr);
        if (!i) continue;
        p.pos.z += 1.0f;
        sc.Render(moved, {}, nullptr);
    }
    CHECK(seen[0] == seen[1]);
    // Half way between two ticks: how far from where it was, and from where it is
    const auto way = [](const render::DisplayList& before, const render::DisplayList& now) {
        CHECK(before.vertices().size() == 6 && now.vertices().size() == 6);
        auto v = now.vertices();
        now.writePose(nullptr, nullptr, &before, 0.5f, v.data());
        const auto x = [](const std::vector<render::Vertex>& at) { return at.empty() ? 0.0f : at[0].x / at[0].w; };
        return std::pair{std::fabs(x(v) - x(before.vertices())), std::fabs(x(v) - x(now.vertices()))};
    };
    const auto other = way(flash[0], flash[1]), same = way(flash[1], moved);
    CHECK(other.first > 10 && other.second == 0);
    CHECK(same.first > 10 && Near(same.first, same.second, 0.01f));
    pool.Reset();
}

static void DevSpec() {
    std::vector<DevEffect> v;
    CHECK(ParseDevEffects("10:MUZZLE_FLASH_M4:1,2,3:0,0,1;20:SMOKE_GRENADE:4,5,6:physical", &v));
    CHECK(v.size() == 2 && v[0].tick == 10 && v[0].name == "MUZZLE_FLASH_M4" && v[0].hasDir && v[0].dir.z == 1.0f);
    CHECK(v[1].physical && !v[1].hasDir && v[1].pos.y == 5.0f);
    std::vector<DevEffect> w;
    CHECK(ParseDevEffects("5:B:@0,1,2", &w) && w.size() == 1 && w[0].camRelative && w[0].pos.z == 2.0f);
    w.clear();
    CHECK(!ParseDevEffects("x:A:1,2,3", &w) && !ParseDevEffects("1:A:1,2", &w) && w.empty());
}

static int Data() {
    const char* inst = std::getenv("FSW_TEST_INSTALL");
    if (!inst || !*inst) {
        std::puts("effects_tests --data: FSW_TEST_INSTALL not set, skipped");
        return 77;
    }
    MMI::SetBOLTPath(inst);
    PakView pak;
    CHECK(pak.Load(ReadFSWFile("Train1.pak")));
    auto lib = std::make_shared<ParticleLibrary>();
    std::string err;
    CHECK(LoadParticleLibrary(pak, lib.get(), &err));
    CHECK(lib->descs.size() == 187 && lib->states.size() == 436);
    // the effects the combat code asks for by name
    const char* names[] = {"MUZZLE_FLASH_M4", "MUZZLE_FLASH_AK47", "MUZZLE_FLASH_SAW", "BULLET_HIT_CEMENT",
                           "BULLET_HIT_METAL", "BULLET_HIT_WOOD", "DUST_HIT_S", "DUST_HIT_L", "M67_EXPLOSION",
                           "SMOKE_GRENADE", "mortar_explosion_ground"};
    ParticleManager::Destroy();
    CRandomManager::Destroy();
    ParticleManager* pm = ParticleManager::Get();
    pm->Setup(lib);
    for (const char* n : names) {
        const int d = pm->FindDescriptor(CalcStrCRC(n));
        CHECK(d >= 0);
        if (d < 0) std::fprintf(stderr, "  missing %s\n", n);
    }
    int textures = 0, unresolved = 0;
    for (const ParticleDesc& d : lib->descs) {
        if (d.geometry && d.geometryType == ParticleGeometry::Texture) {
            ++textures;
            if (d.surface < 0) ++unresolved;
        }
    }
    CHECK(textures > 0 && unresolved == 0);
    // every effect runs to its end (or, long-lived, is killed when the manager alone holds it) and frees its particles
    std::set<uint32_t> effects;
    for (const ParticleDesc& d : lib->descs) effects.insert(d.name);
    Mat4 cam;
    int ended = 0, peakTotal = 0;
    for (uint32_t crc : effects) {
        pm->Clear();
        pm->Setup(lib);
        auto fx = pm->CreateEffect(crc, Vec3{0, 1, 0}, Vec3{1, 0, 0});
        std::weak_ptr<ParticleEffect> w = fx;
        fx.reset();
        int peak = 0;
        for (int i = 0; i < 30 * 60 && !w.expired(); ++i) {
            pm->Update(1.0f / 30.0f, cam);
            peak = std::max(peak, ParticlePool::Get().Used());
        }
        if (w.expired()) ++ended;
        else std::fprintf(stderr, "  0x%08x (%s) still running after 60 s\n", crc, InvertCRC(crc) ? InvertCRC(crc) : "?");
        peakTotal += peak;
        CHECK(!w.expired() || ParticlePool::Get().Used() == 0);
    }
    CHECK(ended == int(effects.size()) && peakTotal > 0);
    pm->Clear();
    // the bullet holes' decal_* surfaces: no level mesh uses them, so only SetupLevel gives them their textures
    {
        scene::Scene sc;
        BuildScene(pak, &sc, true, false);
        int before = 0, after = 0;
        for (int i = 0; i < 21; ++i) {
            const int s = ScorchmarkSurface(sc, i);
            CHECK(s >= 0);
            if (s >= 0) before += sc.textures[size_t(s)].id != 0;
        }
        std::string setupError;
        CHECK(SetupLevel(pak, &sc, true, &setupError));
        for (int i = 0; i < 21; ++i) {
            const int s = ScorchmarkSurface(sc, i);
            if (s >= 0) after += sc.textures[size_t(s)].id != 0;
        }
        CHECK(before == 0 && after == 21);
        pm->Clear();
    }
    std::printf("effects_tests --data: Train1: %zu descriptors, %zu states, %zu effects (%d texture descriptors)\n",
                lib->descs.size(), lib->states.size(), effects.size(), textures);
    return 0;
}


// `--emitters`: every mission pak's world file, its EMT2 records by type (CEmitter::ParseAndCreate's +0x44: bird
// 0xab143d32, paper 0x965fe14b, leaf 0xc8459f07, fly 0xe847f01e) and their sizes
static int Emitters() {
    const char* inst = std::getenv("FSW_TEST_INSTALL");
    if (!inst || !*inst) return 77;
    MMI::SetBOLTPath(inst);
    for (const std::string& name : ListFSWPaks()) {
        PakView pak;
        if (!pak.Load(ReadFSWFile(name.c_str()))) continue;
        auto at = [&pak](uint32_t o, size_t n) -> const uint8_t* {
            return o && size_t(o) + n <= pak.MainSize() ? pak.Main() + o : nullptr;
        };
        for (int h : {0x194, 0x198}) {
            const uint8_t* fs = at(pak.Header(h), 4);
            if (!fs) continue;
            uint32_t n;
            std::memcpy(&n, fs, 4);
            for (uint32_t i = 0; i < n; ++i) {
                const uint8_t* e = at(pak.Header(h) + 4 + i * 12, 12);
                if (!e) break;
                uint32_t crc, size, off;
                std::memcpy(&crc, e, 4), std::memcpy(&size, e + 4, 4), std::memcpy(&off, e + 8, 4);
                const uint8_t* d = at(off, size);
                WldFile w;
                if (!d || size < 16 || !ParseWld(d, size, &w)) continue;
                bool world = false;
                for (const WldRecord& r : w.records) world = world || r.tag == FourCC("WRLD");
                if (!world) continue;
                for (const WldRecord& r : w.records) {
                    if (r.tag != FourCC("EMT2")) continue;
                    std::printf("%s %s EMT2 type 0x%08x name 0x%08x pos %g %g %g dims %g %g %g scale %g \"%.*s\" "
                                "count %d interval %g rgba %g %g %g %g\n",
                                name.c_str(), InvertCRC(crc) ? InvertCRC(crc) : "?", r.U32(0x44), r.U32(0x40),
                                r.F32(0x30), r.F32(0x34), r.F32(0x38), r.F32(0x48), r.F32(0x4c), r.F32(0x50),
                                r.F32(0x54), 64, reinterpret_cast<const char*>(r.data + 0x58), r.S32(0x158),
                                r.F32(0x15c), r.F32(0x160), r.F32(0x164), r.F32(0x168), r.F32(0x16c));
                }
            }
        }
    }
    return 0;
}

// CEffectsManager: MuzzleEffects, FireGun / BulletHit / CreateExplosion, the tracer's line and fade
static void EffectsMgr() {
    // MuzzleEffects: the emitters after the first one, the states below a second (each patch again)
    {
        ParticleLibrary lib = ManagerLib();  // desc 0 (0xa) -> desc 1, both with state 0 (0.3 s)
        lib.descs[1].firstState = 0;
        const float v0 = lib.descs[0].velocity, b0 = lib.descs[0].birthRate, b1 = lib.descs[1].birthRate;
        lib.descs[1].velocity = 5.0f;
        EffectsManager::MuzzleEffects(&lib, 0xa);
        CHECK(lib.descs[0].velocity == v0 && lib.descs[0].birthRate == b0);
        CHECK(lib.descs[1].velocity == 0.0f && Near(lib.descs[1].birthRate, b1 * 1.5f));
        CHECK(Near(lib.states[0].lifetime, 0.45f) && Near(lib.states[0].ooLifetime, 1.0f / 0.45f));
        EffectsManager::MuzzleEffects(&lib, 0xa);
        CHECK(Near(lib.states[0].lifetime, 0.675f));
        EffectsManager::MuzzleEffects(&lib, 0xa);  // 1.0125: not below a second any more
        EffectsManager::MuzzleEffects(&lib, 0xa);
        CHECK(Near(lib.states[0].lifetime, 1.0125f) && Near(lib.descs[1].birthRate, b1 * 1.5f * 1.5f * 1.5f * 1.5f));
        EffectsManager::MuzzleEffects(&lib, 0x77);  // unknown: nothing
    }
    CRandomManager::Destroy();
    ParticleManager::Destroy();
    EffectsManager::Destroy();
    EffectsManager* fx = EffectsManager::Get();
    ParticleLibrary lib = ManagerLib();
    lib.descs[0].name = CalcStrCRC("muzzle_flash_saw");
    lib.descs[3].name = CalcStrCRC("bullet_hit_wood");
    lib.descs[4].name = CalcStrCRC("m67_explosion");
    fx->Setup(&lib);
    CHECK(fx->Name(0) == CalcStrCRC("muzzle_flash_m4") && fx->Name(31) == CalcStrCRC("dust_hit_xl"));
    ParticleManager* pm = ParticleManager::Get();
    pm->Setup(std::make_shared<ParticleLibrary>(lib));
    // FireGun: one effects random for the tracer (below 0.3 makes one), the M4 shows the SAW's muzzle effect
    {
        ZeroRandom probe = *CRandomManager::Get()->GetEffectsRand();
        const bool streak = probe.GetRandFloat() < 0.3f;
        CHECK(fx->FireGun(Vec3{0, 1, 0}, Vec3{10, 1, 0}, true, 0x2b2b4a49u));
        CHECK(CRandomManager::Get()->GetEffectsRand()->Seed() == probe.Seed());
        CHECK(fx->Effects().size() == (streak ? 1u : 0u));
        CHECK(pm->Effects().size() == 1 && pm->Effects()[0]->GetDescCRC() == CalcStrCRC("muzzle_flash_saw"));
        const Mat4& m = pm->Effects()[0]->local;  // x along the shot, z = x * up, y = z * x
        CHECK(Near(m.m[0][0], 1.0f) && Near(m.m[2][2], 1.0f) && Near(m.m[1][1], 1.0f) && Near(m.m[3][1], 1.0f));
        CHECK(pm->Effects()[0]->optimise);
        // no tracers: no random; zero length: false; an unknown item: no effect
        const uint32_t seed = CRandomManager::Get()->GetEffectsRand()->Seed();
        CHECK(!fx->FireGun(Vec3{0, 0, 0}, Vec3{0, 0, 0}, false, 0x2b2b4a49u));
        CHECK(fx->FireGun(Vec3{0, 0, 0}, Vec3{1, 0, 0}, false, 0x12345678u));
        CHECK(CRandomManager::Get()->GetEffectsRand()->Seed() == seed && pm->Effects().size() == 1);
        // not visible to the camera: no muzzle effect
        fx->visible = [](const Vec3&, float r) { return r < 1.0f; };
        fx->FireGun(Vec3{0, 0, 0}, Vec3{1, 0, 0}, false, 0x2b2b4a49u);
        CHECK(pm->Effects().size() == 1);
        fx->visible = nullptr;
        // BulletSphereHit 0x1799e0: the segment's closest point, the ends clamped
        CHECK(EffectsManager::BulletSphereHit(Vec3{-10, 0, 3}, Vec3{10, 0, 3}, 6.0f, Vec3{0, 0, 0}));
        CHECK(!EffectsManager::BulletSphereHit(Vec3{-10, 0, 7}, Vec3{10, 0, 7}, 6.0f, Vec3{0, 0, 0}));
        CHECK(!EffectsManager::BulletSphereHit(Vec3{10, 0, 0}, Vec3{20, 0, 0}, 6.0f, Vec3{0, 0, 0}));
        CHECK(EffectsManager::BulletSphereHit(Vec3{-20, 0, 0}, Vec3{-5, 0, 0}, 6.0f, Vec3{0, 0, 0}));
        // the fly-by: a shot from beyond 2 m passing the active camera draws one effects random
        auto* cams = game::CCameraManager::Get();
        const game::CCamera* cam = cams->GetCamera(cams->Active());
        if (!cam) cam = cams->GetCamera(0);
        if (cam && CSettings::Get()->missionIndex < 0) {
            const Vec3 c = cam->GetWorldMatrix().Translation();
            ZeroRandom flyby = *CRandomManager::Get()->GetEffectsRand();
            flyby.GetRand();
            fx->FireGun(Vec3{c.x - 10, c.y, c.z + 3}, Vec3{c.x + 10, c.y, c.z + 3}, false, 0x12345678u);
            CHECK(CRandomManager::Get()->GetEffectsRand()->Seed() == flyby.Seed());
            const uint32_t before = CRandomManager::Get()->GetEffectsRand()->Seed();
            fx->FireGun(Vec3{c.x - 10, c.y, c.z + 7}, Vec3{c.x + 10, c.y, c.z + 7}, false, 0x12345678u);
            CHECK(CRandomManager::Get()->GetEffectsRand()->Seed() == before);
        }
    }
    // BulletHit: wood (8) -> bullet_hit_wood at the hit, x toward the shooter; nothing hit: nothing
    {
        fx->BulletHit(Vec3{0, 0, 0}, Vec3{0, 0, 5}, 0, false, nullptr, Vec3{0, 1, 0}, 8);
        CHECK(pm->Effects().size() == 1);
        fx->BulletHit(Vec3{0, 0, 0}, Vec3{0, 0, 5}, 0, true, nullptr, Vec3{0, 1, 0}, 8);
        CHECK(pm->Effects().size() == 2 && pm->Effects()[1]->GetDescCRC() == CalcStrCRC("bullet_hit_wood"));
        const Mat4& m = pm->Effects()[1]->local;
        CHECK(Near(m.m[0][2], -1.0f) && Near(m.m[1][1], 1.0f) && Near(m.m[2][0], 1.0f) && Near(m.m[3][2], 5.0f));
        fx->BulletHit(Vec3{0, 0, 0}, Vec3{0, 0, 5}, 0, true, nullptr, Vec3{0, 1, 0}, 0xb);  // no effect for 0xb
        CHECK(pm->Effects().size() == 2);
    }
    // the tracer: 0.14 s, the line from 60% to 100% of the way travelled
    {
        BulletStreak b(Vec3{0, 0, 0}, Vec3{10, 0, 0});
        Vec3 p0, p1;
        uint32_t c0, c1;
        b.Line(&p0, &p1, &c0, &c1);
        CHECK(p0.x == 0.0f && p1.x == 0.0f && c0 == 0x96ffff00u && (c1 >> 24) == 0);
        CHECK(b.Update(0.07f));
        b.Line(&p0, &p1, &c0, &c1);
        CHECK(Near(p1.x, 5.0f) && Near(p0.x, 3.0f) && (c1 & 0xffffff) == 0xffffff && (c1 >> 24) == 25);
        CHECK(b.Update(0.063f));  // 95% of the way: the fade (both alphas x 0.5)
        b.Line(&p0, &p1, &c0, &c1);
        CHECK((c0 >> 24) >= 74 && (c0 >> 24) <= 75);
        CHECK(!b.Update(0.01f));
    }
    // CreateExplosion: M67 on the ground (type 0), particles + wind on its first update, gone after 0.5 s more
    {
        pm->Clear();
        pm->Setup(std::make_shared<ParticleLibrary>(lib));
        fx->Reset();
        CHECK(!fx->CreateExplosion(Vec3{0, 0, 0}, 8, 3u, Vec3{0, -1, 0}));
        CHECK(fx->CreateExplosion(Vec3{1, 0, 2}, 0, 3u, Vec3{0, -1, 0}));
        auto* x = static_cast<const Explosion*>(fx->Effects()[0].get());
        CHECK(x->radius == 9.0f && x->windScale == 2.0f && x->particles == CalcStrCRC("m67_explosion"));
        fx->Update(0.02f);
        CHECK(pm->Effects().size() == 1 && pm->Effects()[0]->GetDescCRC() == CalcStrCRC("m67_explosion"));
        CHECK(pm->Winds().size() == 1);
        int n = 1;
        while (!fx->Effects().empty() && n < 100) fx->Update(0.02f), ++n;
        CHECK(n == 29);  // frames 0..2, then 0.5 s of 0.02 (26 steps until the time has reached 0.5)
        CHECK(fx->CreateExplosion(Vec3{0, 0, 0}, 2, 1u, Vec3{0, 0, 2}));  // the M203: pulled back along dir
        auto* y = static_cast<const Explosion*>(fx->Effects()[0].get());
        CHECK(Near(y->pos.z, -0.05f) && y->particles == CalcStrCRC("m67_explosion_air"));
        CHECK(fx->CreateExplosion(Vec3{0, 0, 0}, 9, 3u, Vec3{0, 0, 0}));
        CHECK((static_cast<const Explosion*>(fx->Effects()[1].get())->flags & 1u) == 0);
    }
    pm->Clear();
    fx->Reset();
}

static void Ambient() {
    // CLeafEmitter / CPaperEmitter (fsw/effects/ambient.cpp): set-up values, one leaf's draws replayed with the same
    // generator, the fall to the ground and the fade, the paper's area and gusts; no winds
    CRandomManager::Destroy();
    ParticleManager::Destroy();
    ParticleManager::Get()->Clear();
    Mat4 cam;
    cam.m[3][0] = 10.0f, cam.m[3][1] = 3.0f, cam.m[3][2] = 0.0f;  // 5 m from the leaves
    int loads = 0;
    auto loadMesh = [&loads](uint32_t crc) { ++loads; return crc == CalcStrCRC("missing") ? -1 : int(100 + loads); };
    EmitterRecord r;
    r.type = kEmitterLeaves, r.pos = {10, 2, 5}, r.dims[0] = -3, r.dims[1] = 1.5f, r.dims[2] = 4;
    r.scale = 1.5f, r.meshes = "leaf_a;leaf_b,missing", r.count = 4, r.interval = 0.5f;
    r.rgba[0] = 0.698f, r.rgba[1] = 0.498f, r.rgba[2] = 0.298f, r.rgba[3] = 1.0f;
    {
        LeafEmitter e;
        CHECK(e.Setup(r, loadMesh));
        CHECK(loads == 3 && e.meshes.size() == 2 && e.meshes[0] == 101 && e.meshes[1] == 102);
        CHECK(Near(e.radius, 5.0f) && Near(e.height, 1.5f) && e.particles.size() == 4 && e.alive == 0 && e.drawn);
        CHECK(Near(e.centre.y, 2.75f) && Near(e.sphereDims[0], 3.0f) && Near(e.sphereDims[2], 8.0f));
        ZeroRandom* er = CRandomManager::Get()->GetEffectsRand();
        er->SetSeed(0x1234567u);
        ZeroRandom ref(0x1234567u);
        e.Update(0.02f, cam);  // the timer (0) runs out: the first leaf, then the next interval
        CHECK(e.alive == 1);
        const MshParticle& p = e.particles[0];
        {
            const float x = ref.GetRandFloat() * 5.0f - 2.5f, y = (ref.GetRandFloat() - 0.5f) + 1.5f;
            const float z = ref.GetRandFloat() * 5.0f - 2.5f;
            float px = x, pz = z;
            if (25.0f < x * x + z * z) {
                const float f = 5.0f * (1.0f / std::sqrt(x * x + z * z));
                px = x * f, pz = z * f;
            }
            const int mesh = int(101 + ref.GetRand() % 2u);
            CHECK(p.mesh == mesh && Near(p.pos.x, px + 10.0f) && Near(p.pos.y, (y < 0 ? 0 : y) + 2.0f) &&
                  Near(p.pos.z, pz + 5.0f));
            const float a = ref.GetRandFloat();
            float sn, cs;
            MMI::Vu0SinCos((a + a) * 3.1415927f * 0.5f, &sn, &cs);
            CHECK(Near(p.rot.y, sn) && Near(p.rot.w, cs) && p.rot.x == 0.0f && p.rot.z == 0.0f);
            ref.GetRandFloat();  // +0x30 (written again below)
            CHECK(Near(p.f34, ref.GetRandFloat() + 0.2f));
            CHECK(Near(p.f2c, ref.GetRandFloat() * 3.1415927f + 1.5707964f));
            CHECK(Near(p.f30, -(ref.GetRandFloat() * 3.0f + 3.0f)));
            CHECK(Near(e.timer, ref.GetRandFloat() * 0.5f));
            CHECK(p.active && p.fadingIn && p.alpha == 0.0f);
        }
        // falling (gravity 8, drag) until it lies on the ground (origin y) and fades out at 0.1 / s
        bool landed = false;
        float t = 0;
        for (int i = 0; i < 400 && !landed; ++i, t += 0.02f) {
            e.Update(0.02f, cam);
            landed = !e.particles[0].fadingIn;
        }
        CHECK(landed && Near(e.particles[0].pos.y, 2.0f) && e.particles[0].vel.y == 0.0f && t < 3.0f);
        CHECK(e.alive == 4);  // one more every interval x random
        // Render: within 30 m drawn (the fake meshes are no scene nodes: nothing submitted); beyond: alpha 0
        scene::Scene sc;
        e.Render(sc, cam, nullptr);
        CHECK(e.drawn);
        Mat4 far = cam;
        far.m[3][0] = 50.0f;
        e.Render(sc, far, nullptr);
        CHECK(!e.drawn && e.particles[0].alpha == 0.0f);
        const MshParticle before = e.particles[0];
        e.Update(0.02f, far);  // not drawn: nothing moves
        CHECK(e.particles[0].pos.x == before.pos.x && e.particles[0].alpha == 0.0f);
        e.Render(sc, cam, [](const Vec3&, const Vec3&) { return false; });  // near but not visible
        CHECK(!e.drawn);
    }
    {
        // the fade: alpha in at 1 / s up to 1, out at 0.1 / s; below 0 the last particle takes the slot
        LeafEmitter e;
        CHECK(e.Setup(r, loadMesh));
        e.alive = 2;
        e.particles[0].fadingIn = false, e.particles[0].alpha = 0.001f, e.particles[0].mesh = 7;
        e.particles[1].alpha = 0.85f, e.particles[1].mesh = 8, e.particles[1].pos = {10, 12, 5};  // in the air
        e.timer = 100.0f;
        e.Update(0.1f, cam);  // leaf 1 -> slot 0, then updated there in the same step
        CHECK(e.alive == 1 && e.particles[0].mesh == 8 && e.particles[0].fadingIn && Near(e.particles[0].alpha, 0.95f));
        e.Update(0.1f, cam);
        CHECK(e.particles[0].alpha == 1.0f);
    }
    {
        PaperEmitter e;
        EmitterRecord q = r;
        q.type = kEmitterPaper, q.pos = {0, 0, 0}, q.dims[0] = 2, q.dims[1] = 0, q.dims[2] = -3, q.count = 6;
        CRandomManager::Get()->GetEffectsRand()->SetSeed(0xabcdefu);
        CHECK(e.Setup(q, loadMesh));
        CHECK(e.alive == 6 && Near(e.sizeX, 4.0f) && Near(e.sizeZ, 6.0f) && Near(e.boxMin.x, -2.0f) &&
              Near(e.boxMax.z, 3.0f) && Near(e.gustRadius, std::sqrt(13.0f)) && Near(e.centre.y, 4.0f));
        for (int i = 0; i < 6; ++i) {
            const MshParticle& p = e.particles[size_t(i)];
            CHECK(p.active && p.alpha == 1.0f && p.pos.y == 0.0f && Near(p.f3c, 5.0f));
            CHECK(-2.0f + 0.8f - 1e-4f <= p.pos.x && p.pos.x <= 2.0f - 0.8f + 1e-4f);
            CHECK(-3.0f + 1.2f - 1e-4f <= p.pos.z && p.pos.z <= 3.0f - 1.2f + 1e-4f);
        }
        // the gust timer runs below -3, then a gust of 4..9 s lifts the papers near its centre; they stay inside
        // the area's walls (the soft metre slows them before the edge)
        float top = 0, gust = 0;
        bool inside = true;
        Mat4 c2;
        c2.m[3][0] = 0.0f, c2.m[3][1] = 1.7f, c2.m[3][2] = -8.0f;
        for (int i = 0; i < 1000; ++i) {
            e.Update(0.02f, c2);
            gust = std::fmax(gust, e.gustTimer);
            for (int k = 0; k < e.alive; ++k) {
                const MshParticle& p = e.particles[size_t(k)];
                top = std::fmax(top, p.pos.y);
                if (p.pos.x < -2.5f || 2.5f < p.pos.x || p.pos.z < -3.5f || 3.5f < p.pos.z || p.pos.y < 0.0f)
                    inside = false;
            }
        }
        CHECK(4.0f <= gust && gust <= 9.0f && 0.1f < top && inside);
        // the ground: a paper that hits it stops falling; one faster than 1 m/s keeps 1 - 1 / speed of its push
        MshParticle p;
        p.pos = {0, 0.01f, 0}, p.vel = {4, -2, 0};
        CHECK(e.UpdateParticleBoundary(p, 0.02f));
        CHECK(p.pos.y == 0.0f && p.vel.y == 0.0f && Near(p.vel.x, 3.0f));
        // a wall within the soft metre: the velocity towards it scaled by (distance - 1)
        p.pos = {1.5f, 1, 0}, p.vel = {1, 0, 0}, p.f3c = 5;
        CHECK(!e.UpdateParticleBoundary(p, 0.1f));
        CHECK(Near(p.vel.x, 0.4f - 1.0f) && Near(p.f3c, 4.9f) && Near(p.pos.x, 1.5f - 0.06f));
        // the camera rule: a new paper (active 0) waits while the camera sees it from within 20 m
        e.particles[0].active = false;
        const Vec3 p0 = e.particles[0].pos;
        Mat4 look;  // row 0 (+x) from (p0.x - 5, ..) towards the paper
        look.m[3][0] = p0.x - 5.0f, look.m[3][1] = p0.y, look.m[3][2] = p0.z;
        e.timer = 100.0f;
        e.Update(0.02f, look);
        CHECK(!e.particles[0].active && e.particles[0].pos.x == p0.x);
        look.m[3][0] = p0.x + 5.0f;  // now behind the camera
        e.Update(0.02f, look);
        CHECK(e.particles[0].active);
    }
    CHECK(CreateMeshEmitter(r, [](uint32_t) { return -1; }) == nullptr);  // no mesh: no emitter
    EmitterRecord b = r;
    b.type = kEmitterBirds;
    CHECK(CreateMeshEmitter(b, loadMesh) == nullptr);
    CRandomManager::Destroy();
    ParticleManager::Destroy();
}

static void AmbientAnimals() {
    // EMT2 carries a full transform. The rotated emitter spawns in its local XZ rectangle.
    std::vector<uint8_t> record(0x170);
    putf(record, 0x08, -1.0f);
    putf(record, 0x14, 1.0f);
    putf(record, 0x20, 1.0f);
    putf(record, 0x30, -50.0f);
    putf(record, 0x34, 0.5f);
    putf(record, 0x38, 12.0f);
    putf(record, 0x3c, 1.0f);
    put32(record, 0x40, CalcStrCRC("raven"));
    put32(record, 0x44, kEmitterBirds);
    putf(record, 0x48, 7.0f);
    putf(record, 0x50, 3.0f);
    WldFile wld;
    wld.records.push_back({FourCC("EMT2"), record.data(), record.size()});
    game::LevelData level;
    DecodeLevel(wld, &level);
    CHECK(level.emitters.size() == 1);
    const game::LevelEmitter& emitter = level.emitters.front();
    CHECK(emitter.type == kEmitterBirds && emitter.dims[0] == 7.0f && emitter.dims[2] == 3.0f);
    const Vec3 spawn = scene::TransformPoint({2, 0, 1}, emitter.transform);
    CHECK(spawn.x == -49 && spawn.y == 0.5f && spawn.z == 10.0f);

    auto* random = CRandomManager::Get()->GetEffectsRand();
    random->SetSeed(0x12345678);
    ZeroRandom reference(random->Seed());
    game::ZeroWorld world;
    EffectsManager manager;
    manager.AddBirdEmitter(world, emitter);
    for (unsigned i = 0; i < 40 + 64 * 2 + 2; ++i) reference.GetRand();
    CHECK(random->Seed() == reference.Seed());
    manager.AddBirdEmitter(world, emitter);
    reference.GetRand();
    reference.GetRand();
    CHECK(random->Seed() == reference.Seed());
    manager.Reset();

    manager.AddFlyEmitter({0, 0, 0}, 2);
    // Zero delay still means promotion after an update with positive age.
    manager.Update(0.02f);
    manager.Update(0.02f);
    CHECK(manager.Effects().empty() && random->Seed() == reference.Seed());
    manager.Update(0.02f);
    for (int i = 0; i < 7; ++i) reference.GetRand();
    CHECK(manager.Effects().size() == 1 && random->Seed() == reference.Seed());
    manager.Update(0.02f);
    for (int i = 0; i < 4 + 7; ++i) reference.GetRand();
    CHECK(manager.Effects().size() == 2 && random->Seed() == reference.Seed());
    manager.Update(0.02f);
    for (int i = 0; i < 8; ++i) reference.GetRand();
    CHECK(manager.Effects().size() == 2 && random->Seed() == reference.Seed());
    Mat4 distant;
    distant.m[3][0] = 60.0f;
    manager.Update(0.02f, distant);
    CHECK(manager.Effects().empty() && random->Seed() == reference.Seed());
    // FSW.dll CFly::RenderAll's colour word (the "Visible flies" PC extra): black, fading in over 5 s to alpha 127
    CHECK(Flies::PcColour(0.0f) == 0u);
    CHECK(Flies::PcColour(2.5f) == 63u << 24);
    CHECK(Flies::PcColour(5.0f) == 127u << 24 && Flies::PcColour(60.0f) == 127u << 24);
}

static void ChopperRumble() {
    scene::Scene sc;
    sc.nodes.resize(1);
    EffectsManager fx;
    fx.SetupObjects(&sc, {});
    auto* map = game::CInputMapManager::Get();
    map->ResetRumble();
    const auto& r = map->Rumble(0);
    fx.StartChopperRumble(0);
    CHECK(r.interval && Near(r.period, 0.03f) && r.intervalStrength[0] == 0 && r.intervalStrength[1] == 0);
    Mat4 camera;
    camera.m[3][1] = 32;
    sc.nodes[0].local.m[3][0] = 24;
    fx.Update(0.02f, camera);
    CHECK(Near(r.intervalStrength[0], 0.25f) && Near(r.intervalStrength[1], 0.25f));
    sc.nodes[0].local = camera;
    sc.nodes[0].dirty = true;
    fx.Update(0.02f, camera);
    CHECK(Near(r.intervalStrength[0], 0.5f) && Near(r.intervalStrength[1], 0.5f));
    camera.m[3][2] = 80;
    fx.Update(0.02f, camera);
    CHECK(r.interval && r.intervalStrength[0] == 0 && r.intervalStrength[1] == 0);
    fx.StopChopperRumble();
    camera.m[3][2] = 0;
    fx.Update(0.02f, camera);
    CHECK(!r.interval && r.intervalStrength[0] == 0);
    coop::Configure(coop::Mode::Split);
    fx.StartChopperRumble(0);
    coop::ForEachView([] { CHECK(game::CInputMapManager::Get()->Rumble(0).interval); });
    // A shared cinematic suspends the other camera. Both local pads feel the same movement.
    fx.Update(0.02f, camera);
    coop::ForEachView([] { CHECK(Near(game::CInputMapManager::Get()->Rumble(0).intervalStrength[0], 0.5f)); });
    Mat4 other = camera;
    other.m[3][2] = 40;
    fx.Update(0.02f, camera, &other);
    coop::ForEachView([] {
        CHECK(Near(game::CInputMapManager::Get()->Rumble(0).intervalStrength[0], coop::Index() ? 0.25f : 0.5f));
    });
    fx.Reset();
    coop::ForEachView([] { CHECK(!game::CInputMapManager::Get()->Rumble(0).interval); });
    coop::Configure(coop::Mode::Solo);
}

static void Marks() {
    // CEffectsManager's scorch marks (SetupObjects' decals, CreateScorchMark's pick / group / ring / matrix, the 5 s
    // fade), shell cases (the constructor's draws replayed, the fall, the bounce and rest on a synthetic floor, the
    // 16 resting frames, the ageing beyond the newest 75) and the blood pool / splash limits
    CRandomManager::Destroy();
    ParticleManager::Destroy();
    EffectsManager::Destroy();
    EffectsManager* fx = EffectsManager::Get();
    scene::Scene sc;
    for (int i = 0; i < 21; ++i) {
        char name[64];
        std::snprintf(name, sizeof name, "%s%d", ScorchmarkBase(i / 3), i % 3 + 1);
        if (i != 20) sc.surfaceNames.push_back(CalcStrID(name));  // no "decal_wood3"
    }
    fx->SetupObjects(&sc, [](uint32_t crc) { return crc == CalcStrCRC("shell_case") ? 7 : -1; });
    CHECK(fx->ShellMesh() == 7 && fx->ScorchRing() == 199);
    for (int i = 0; i < 20; ++i) CHECK(fx->Decal(i) >= 0 && ScorchmarkSurface(sc, i) == i);
    CHECK(fx->Decal(20) < 0 && ScorchmarkSurface(sc, 20) < 0 && ScorchmarkSurface(sc, 21) < 0);
    CHECK(ScorchmarkGroup(1) == 0 && ScorchmarkGroup(0xc) == 3 && ScorchmarkGroup(0xd) == 6 && ScorchmarkGroup(7) == 9 &&
          ScorchmarkGroup(6) == 12 && ScorchmarkGroup(10) == 15 && ScorchmarkGroup(9) == 18 && ScorchmarkGroup(3) < 0 &&
          ScorchmarkGroup(0xb) < 0 && ScorchmarkGroup(15) < 0);
    ZeroRandom* er = CRandomManager::Get()->GetEffectsRand();
    er->SetSeed(0x1edf5cb9u);
    ZeroRandom ref(0x1edf5cb9u);
    const Vec3 hit{-88.362f, -0.15f, 88.486f};
    game::Options().lastingBulletHoles = false;  // the original's 5 s fade
    fx->CreateScorchMark(-1, hit, Vec3{0, 2, 0}, 0);  // (the normal is normalised for the rows)
    const int pick = int(uint32_t(ref.GetRandFloat() * 2.9f));
    for (int k = 0; k < 3; ++k) ref.GetRandFloat();
    CHECK(er->Seed() == ref.Seed());  // 4 effects randoms
    CHECK(fx->ScorchRing() == 0);
    const Scorchmark& m = fx->Scorch(0);
    CHECK(m.active && m.fading && Near(m.time, 5.0f) && m.node == -1 && m.decal == fx->Decal(3 + pick));
    CHECK(Near(m.matrix.m[0][0], 0) && Near(m.matrix.m[0][1], 1) && Near(m.matrix.m[0][2], 0));
    CHECK(Near(m.matrix.m[3][0], hit.x) && Near(m.matrix.m[3][1], hit.y) && Near(m.matrix.m[3][2], hit.z));
    for (int a = 0; a < 3; ++a)
        for (int b = 0; b < 3; ++b) {
            const float d = m.matrix.m[a][0] * m.matrix.m[b][0] + m.matrix.m[a][1] * m.matrix.m[b][1] +
                            m.matrix.m[a][2] * m.matrix.m[b][2];
            CHECK(Near(d, a == b ? 1.0f : 0.0f));
        }
    const uint32_t before = er->Seed();
    fx->CreateScorchMark(-1, hit, Vec3{0, 1, 0}, 3);  // no group: one random, no slot
    CHECK(fx->ScorchRing() == 0 && er->Seed() != before);
    for (int i = 0; i < 200; ++i) fx->CreateScorchMark(-1, hit, Vec3{1, 0, 0}, 1);
    CHECK(fx->ScorchRing() == 0);  // wrapped at 199
    for (int i = 0; i < 49; ++i) fx->Update(0.1f);
    CHECK(fx->Scorch(0).active && Near(fx->Scorch(0).time, 0.1f, 1e-3f));
    fx->Update(0.2f);
    CHECK(!fx->Scorch(0).active && !fx->Scorch(0).fading);
    // "Lasting bullet holes": the slot's non-fading state, kept (and counted) until the ring reuses it
    game::Options().lastingBulletHoles = true;
    fx->CreateScorchMark(-1, hit, Vec3{1, 0, 0}, 1);
    const Scorchmark& lasting = fx->Scorch(fx->ScorchRing());
    CHECK(lasting.active && !lasting.fading);
    for (int i = 0; i < 100; ++i) fx->Update(0.1f);
    CHECK(fx->Scorch(fx->ScorchRing()).active);
    game::Options() = {};

    // shell cases: CWeapon::ReleaseShell without an ejection object (the captured PCSX2 call of frame 461)
    game::CHavokManager::Get()->Reset();
    CHECK(fx->CreateShell(Vec3{0, 1.3f, 0}, Vec3{-0.7071068f, 0, -0.7071068f}, Vec3{0.7071068f, 0, -0.7071068f}, 1.0f));
    {
        er->SetSeed(0x1edf5cb9u);
        ShellCase c(Vec3{-85.6464466f, 1.3f, 92.3535534f}, Vec3{-0.7071068f, 0, -0.7071068f},
                    Vec3{0.7071068f, 0, -0.7071068f}, 1.0f);
        // the velocity of PCSX2's trace (fxinject.py shells) after the constructor's 4 + 3 randoms
        CHECK(Near(c.vel.x, 0.597616f, 2e-6f) && Near(c.vel.z, -0.466132f, 2e-6f) && Near(c.vel.y + 0.018f * -2.0f, 0.0791246f, 2e-6f));
        CHECK(Near(c.matrix.m[0][0], -0.7071068f) && Near(c.matrix.m[2][1], 0) && Near(c.matrix.m[1][1], 1));
        c.Update(0.018f, false);  // the trace's first frame
        CHECK(Near(c.pos.x, -85.6357f, 1e-4f) && Near(c.pos.y, 1.30207f, 1e-4f) && Near(c.pos.z, 92.3452f, 1e-4f));
        CHECK(c.airborne && !c.resting && c.life == 2.0f);
        CHECK(Near(c.matrix.m[3][0], c.pos.x) && Near(c.matrix.m[3][2], c.pos.z));
        // no level: a free fall until y < -10
        int frames = 0;
        while (c.Update(0.1f, false) && frames < 1000) ++frames;
        CHECK(c.pos.y < -10.0f && frames < 100);
    }
    {
        game::LevelCollision lc;
        lc.vertices = {{-10, 0, -10}, {-10, 0, 10}, {10, 0, 10}, {10, 0, -10}};
        lc.triangles.push_back({{0, 1, 2}, 0x4000});
        lc.triangles.push_back({{0, 2, 3}, 0x4000});
        game::CHavokManager::Get()->Setup(lc);
        ShellCase c(Vec3{0, 0.5f, 0}, Vec3{1, 0, 0}, Vec3{0, 0, 1}, 1.0f);
        int frames = 0, bounces = 0;
        bool wasAirborne = true;
        while (!c.resting && frames < 2000) {
            c.Update(1.0f / 60.0f, false);
            if (wasAirborne && !c.airborne) ++bounces;
            wasAirborne = c.airborne;
            ++frames;
        }
        CHECK(c.resting && bounces == 1 && Near(c.pos.y, 0.0f, 0.01f));
        CHECK(c.life == 2.0f);  // not ageing after its bounce while it is not one of the oldest
        // resting: 16 frames still, then it moves (falls through the floor it lies on: the ray starts on it)
        const Vec3 rest = c.pos;
        for (int i = 0; i < 16; ++i) c.Update(1.0f / 60.0f, false);
        CHECK(c.pos.x == rest.x && c.pos.y == rest.y && c.restCount == 16);
        // (the port's ray ticks: a resting shell skips its ray and stays put off its tick, then moves by the
        // skipped time too: the same place as two steps of the summed time)
        ShellCase skip = c, once = c;
        CHECK(skip.Update(1.0f / 60.0f, false, false) && skip.pos.x == rest.x && skip.pos.y == rest.y &&
              skip.skipped == 1.0f / 60.0f && skip.restCount == 17);
        skip.Update(1.0f / 60.0f, false, true);
        once.restCount = 17;
        once.Update(1.0f / 60.0f + 1.0f / 60.0f, false, true);
        CHECK(skip.skipped == 0 && skip.pos.x == once.pos.x && skip.pos.y == once.pos.y && skip.pos.z == once.pos.z);
        c.Update(1.0f / 60.0f, false);
        CHECK(c.pos.y != rest.y || c.pos.x != rest.x);
        // (the port: one ray for eight updates of the flight) the same way with its bounces in the same updates; on a
        // slope the last hops, of millimetres, may differ
        for (float slope : {0.0f, 0.4f}) {
            game::LevelCollision tilted = lc;
            for (auto& v : tilted.vertices) v.y = v.x * slope;
            game::CHavokManager::Get()->Setup(tilted);
            er->SetSeed(7);
            ShellCase every(Vec3{0, 1.3f, 0}, Vec3{1, 0, 0}, Vec3{0.3f, 0.2f, 1}, 1.0f), ahead = every;
            const float room = slope == 0 ? 1e-4f : 2e-2f;
            uint32_t seeds[2] = {er->Seed(), er->Seed()};
            for (int i = 0; i < 90 && !every.resting; ++i) {
                for (int k = 0; k < 2; ++k) {
                    er->SetSeed(seeds[k]);
                    ShellCase::updatesPerRay = k ? 8 : 1;
                    (k ? ahead : every).Update(1.0f / 30.0f, false);
                    seeds[k] = er->Seed();
                }
                CHECK(slope != 0 || (seeds[0] == seeds[1] && every.airborne == ahead.airborne && every.resting == ahead.resting));
                CHECK(Near(every.pos.x, ahead.pos.x, room) && Near(every.pos.y, ahead.pos.y, room) &&
                      Near(every.pos.z, ahead.pos.z, room));
            }
            CHECK(!every.airborne && !ahead.airborne);
            ShellCase::updatesPerRay = 1;
        }
        game::CHavokManager::Get()->Setup(lc);
        // ageing: a bounced shell loses life; under 1 s its alpha falls
        ShellCase d = c;
        CHECK(d.Update(0.5f, true) && Near(d.life, 1.5f) && d.Alpha() == 255);
        CHECK(d.Update(0.75f, true) && d.Alpha() == uint8_t(int(0.75f * 255.0f)));
        CHECK(!d.Update(1.0f, true));
        game::CHavokManager::Get()->Reset();
    }
    // the manager: only the shells beyond the newest 75 age
    for (int i = 0; i < 79; ++i) fx->CreateShell(Vec3{0, float(i), 0}, Vec3{1, 0, 0}, Vec3{0, 0, 1}, 0.0f);
    CHECK(fx->Shells().size() == 80);
    fx->Update(0.01f);
    int aged = 0;
    for (const auto& c : fx->Shells()) aged += c->life < 2.0f;
    CHECK(aged == 5 && fx->Shells()[0]->life < 2.0f && fx->Shells()[5]->life == 2.0f);

    // blood: the pool's draws and timer, the splash limits (non-kill: a random below 0.25 and fewer than 6 alive;
    // kill: fewer than 11)
    EffectsManager::Destroy();
    fx = EffectsManager::Get();
    er->SetSeed(0x42u);
    ref.SetSeed(0x42u);
    fx->CreateBloodpool(Vec3{1, 2, 3});
    const float a = ref.GetRandFloat(), b = ref.GetRandFloat();
    CHECK(fx->Effects().size() == 1);
    const auto* pool = dynamic_cast<const Bloodpool*>(fx->Effects()[0].get());
    CHECK(pool && Near(pool->angle, a * 3.1415927f * 2.0f) && Near(pool->size, b * 0.25f + 0.5f));
    for (int i = 0; i < 40; ++i) fx->Update(1.0f);
    CHECK(fx->Effects().size() == 1 && Near(pool->time, 30.0f));
    for (int i = 0; i < 20; ++i) fx->CreateBloodSplash(Vec3{}, Vec3{1, 0, 0}, 0, true);
    CHECK(BloodSplash::Count() == 11 && fx->Effects().size() == 12);
    for (int i = 0; i < 200; ++i) fx->CreateBloodSplash(Vec3{}, Vec3{1, 0, 0}, 0, false);
    CHECK(BloodSplash::Count() == 11);  // full for non-kill splashes too
    fx->Update(45.0f);
    CHECK(BloodSplash::Count() == 0 && fx->Effects().size() == 1);
    int made = 0;
    for (int i = 0; i < 200; ++i) {
        const int n = BloodSplash::Count();
        fx->CreateBloodSplash(Vec3{}, Vec3{1, 0, 0}, 0, false);
        made += BloodSplash::Count() - n;
    }
    CHECK(made == 6 && BloodSplash::Count() == 6);
    EffectsManager::Destroy();
    CHECK(BloodSplash::Count() == 0);
    CRandomManager::Destroy();
    ParticleManager::Destroy();
}

static void ProjectedMarks() {
    game::LevelCollision collision;
    collision.vertices = {{0, -3, -3}, {0, -3, 3}, {0, 3, 0}, {0.8f, -3, -3},
                          {0.8f, -3, 3}, {0.8f, 3, 0}, {-0.4f, -2, -2}, {-0.4f, 2, 0},
                          {-0.4f, -2, 2}};
    collision.triangles = {{{0, 1, 2}, 0}, {{3, 4, 5}, 0}, {{6, 7, 8}, 0}};
    auto* physics = game::CHavokManager::Get();
    physics->Setup(collision);
    const auto vertices = BuildProjection(Mat4{}, {1, 1, 1}, 0.05f);
    CHECK(vertices.size() == 12);
    float area = 0;
    for (size_t i = 0; i < vertices.size(); i += 3) {
        const auto& a = vertices[i];
        area += 0.5f * std::fabs(scene::Cross(vertices[i + 1].pos - a.pos, vertices[i + 2].pos - a.pos).x);
    }
    CHECK(Near(area, 8.0f));
    for (const auto& v : vertices) {
        const bool far = v.pos.x > 0.0f;
        CHECK(Near(v.pos.x, far ? 0.75f : -0.05f));
        CHECK(Near(v.u, (v.pos.z + 1.0f) * 0.5f));
        CHECK(Near(v.v, (v.pos.y + 1.0f) * 0.5f));
        CHECK((v.colour >> 24) == (far ? 63u : 255u));
    }

    scene::Scene scene;
    const uint32_t scorch = CalcStrID("scorchmark");
    scene.surfaceNames.push_back(scorch);
    auto* fx = EffectsManager::Get();
    fx->SetupObjects(&scene, {});
    CHECK(fx->PaintStatic(scorch, Mat4{}, {1, 1, 1}, 5.0f));
    CHECK(!fx->PaintStatic(0, Mat4{}, {1, 1, 1}, 5.0f));
    CHECK(fx->Effects().size() == 1);
    fx->Update(4.0f);
    CHECK(fx->Effects().size() == 1);
    fx->Update(1.0f);
    CHECK(fx->Effects().empty());
    physics->Reset();
    EffectsManager::Destroy();
}

static void FogOfWar() {
    CFogOfWar* f = CFogOfWar::Get();
    f->Reset();
    CHECK(!f->Enabled() && f->Team() == 1);
    f->enable(true);
    CHECK(f->Enabled());
    f->Reset();
    CHECK(!f->Enabled());
    // buildPlayerView / buildPlayerBounds: 12 points and 60 indices, 42 points and 240 indices
    CHECK(f->ViewPoints().size() == 12 && f->ViewIndices().size() == 60);
    CHECK(f->BoundPoints().size() == 42 && f->BoundIndices().size() == 240);
    for (uint16_t i : f->ViewIndices()) CHECK(i < 12);
    for (uint16_t i : f->BoundIndices()) CHECK(i < 42);
    CHECK(Near(f->ViewPoints()[2].x, 1.0f) && Near(f->ViewPoints()[11].x, std::cos(0.6283185f * 9)));
    CHECK(Near(f->BoundPoints()[3].y, 1.0f) && Near(f->BoundPoints()[2].x, 1.0f));
    // updateVolumes: per soldier 300 corners; the cone's apex at the eye, the rim 250 m along row 2 at radius
    // tan(acos(0.5)) x 250; the cylinder 2.75 wide from 0.25 below the feet up 4.25
    CFogOfWar::Viewer v;
    v.eye = {10, 2, 5};
    v.feet = {10, 0.1f, 5};
    v.fovDot = 0.5f;  // identity look: axis +z, rim in x / y
    std::vector<CFogOfWar::Viewer> vs(6, v);
    CHECK(f->BuildVolumes({}).empty());
    const std::vector<scene::Vec3> c = f->BuildVolumes(vs);
    CHECK(c.size() == 5 * 300);
    CHECK(Near(c[0].x, 10) && Near(c[0].y, 2) && Near(c[0].z, 5));  // index 0 of the first fan triangle: the apex
    const float r = std::tan(std::acos(0.5f)) * 250.0f;
    CHECK(Near(c[1].x, 10 + r, 0.05f) && Near(c[1].y, 2, 0.05f) && Near(c[1].z, 255, 1e-3f));  // point 2
    CHECK(Near(c[3].x, 10) && Near(c[3].z, 255));  // second triangle starts at point 1, the cap's centre
    CHECK(Near(c[60].x, 10) && Near(c[60].y, -0.15f) && Near(c[60].z, 5));   // cylinder point 0: bottom centre
    CHECK(Near(c[63].y, 4.1f) && Near(c[63].x, 10));                         // point 1: top centre
    float ymin = 1e9f, ymax = -1e9f, rmax = 0;
    for (size_t i = 60; i < 300; ++i) {
        ymin = std::min(ymin, c[i].y), ymax = std::max(ymax, c[i].y);
        rmax = std::max(rmax, std::hypot(c[i].x - 10, c[i].z - 5));
    }
    CHECK(Near(ymin, -0.15f) && Near(ymax, 4.1f) && Near(rmax, 2.75f, 1e-3f));
    CHECK(Near(c[300].x, 10) && Near(c[300].z, 5));  // the second soldier's apex

    // MOUT 4 at tick 16286. The active record supplies a narrower
    // cone at the saved position while the cylinder follows the feet.
    game::ZeroWorld world;
    game::CSoldier actor;
    actor.world = &world;
    actor.node = world.NewObject();
    auto* ai = game::CAIManager::Get();
    ai->Reset();
    auto* soldier = ai->NewSoldier(1, &actor, 4, 0);
    ai->AddUSSoldier(soldier, game::kTeam0);
    soldier->coneOn = true;
    soldier->coneOrigin = {-86.758f, 0.613f, -6.199f};
    soldier->coneCos = 0.944f;
    auto views = f->Viewers(world);
    CHECK(views.size() == 1);
    if (!views.empty()) {
        CHECK(Near(views[0].eye.x, -86.758f) && Near(views[0].fovDot, 0.944f));
        CHECK(Near(views[0].feet.x, 0));
    }
    soldier->CancelFireSectorCone();
    actor.bodyState = 5;
    views = f->Viewers(world);
    CHECK(views.size() == 1 && Near(views[0].eye.y, views[0].feet.y + 1.9f));
    actor.bodyState = 6;
    CHECK(f->Viewers(world).empty());
    ai->Reset();
}

// CCameraGFX::AddBlood 0x2b52f0: within 4 m and in front (front . d >= 0.7) four effects-stream draws and a stain on
// the hit's side of the screen; at most ten; Render drops a stain without its texture
// CParticleStorm: ProcessParticleStormInfo's keys (Chapter4_1's level.sky values), enable, Render's step
static void ParticleStorm() {
    using fsw::effects::CParticleStorm;
    auto& storm = *CParticleStorm::Get();
    storm.Reset();
    CHECK(!storm.Enabled() && storm.TweakZWrite() && storm.Config().verticalShift == 0x30);
    CHECK(Near(storm.Config().wind.x, 0.45f / std::sqrt(0.45f * 0.45f + 0.0225f + 0.0081f)));
    const char* text = "ParticleStormInfo() { enable(1); depthScale(0, 0, 0, 0.7); depthShift(0.48); densityScale(0.4);"
                       " verticalShift(100); color0(120, 90, 40, 255); color1(40, 50, 70, 255);"
                       " velocity(0.75, -0.06, 0.13); depthBounds(0.5, 0.2); densityBounds(0.1, 0.43);"
                       " densityAnimPeriod(30); depthAnimPeriod(20); animDepth(0); animDensity(0); }";
    fsw::config::PTree t;
    t.AddText("level.sky", text, std::strlen(text));
    fsw::config::FScope* g = t.GetGlobalScope();
    while (fsw::config::FScope* f = g->NextFunction())
        if (f->NameCrc() == 0xa4982fea) fsw::config::ProcessScope(f, fsw::effects::ProcessParticleStormInfo);
    const auto& c = storm.Config();
    CHECK(storm.Enabled() && !storm.TweakZWrite());
    CHECK(c.verticalShift == 100 && Near(c.depthScale[3], 0.7f) && Near(c.depthShift, 0.48f) && Near(c.densityScale, 0.4f));
    CHECK(Near(c.colour0[0], 120 / 255.0f) && Near(c.colour1[2], 70 / 255.0f) && Near(c.colour1[3], 1.0f));
    CHECK(Near(c.depthBounds[0], 0.1f) && Near(c.depthBounds[1], 0.65f));  // (min > max: kept)
    CHECK(Near(c.densityBounds[0], 0.1f) && Near(c.densityBounds[1], 0.43f) && Near(c.densityAnimPeriod, 30.0f));
    const float len = std::sqrt(0.75f * 0.75f + 0.06f * 0.06f + 0.13f * 0.13f);
    CHECK(Near(c.wind.x, 0.75f / len) && Near(c.wind.y, -0.06f / len) && Near(c.wind.z, 0.13f / len));
    // PAL intro7 at tick 2000: +0x80 = 0.4 and +0x7c = 0.48. A guest is the only view on its machine.
    coop::Configure(coop::Mode::Online, coop::Player::Two);
    storm.Render({}, 20, 0.02f, nullptr, {}, 0);
    CHECK(Near(storm.Density(), 0.4f) && Near(storm.Depth(), 0.48f));
    coop::Configure(coop::Mode::Solo);
    storm.Update(0.02f);
    CHECK(Near(storm.Density(), 0.4f) && Near(storm.Depth(), 0.48f));
    // PCSX2 Chapter 7 intro (ch7 + 1000 VBlanks): row 0 (-0.038, 0, 0.9993), the yaw after it 1.6088
    fsw::scene::Mat4 cam{};
    cam.m[0][0] = -0.038f, cam.m[0][2] = 0.9993f, cam.m[1][1] = 1.0f, cam.m[2][0] = 0.9993f, cam.m[2][2] = 0.038f;
    storm.Advance(cam);
    const auto& v = storm.CurrentView();
    CHECK(Near(v.yaw, 1.6088f, 2e-3f) && Near(v.prevAcos, v.yaw));
    CHECK(v.fix == 8 && v.top == 128 && v.bottom == 51);
    const float side = std::sqrt(1.0f - std::pow(-0.038f * c.wind.x + 0.9993f * c.wind.z, 2.0f));
    CHECK(Near(v.u, -side * 0.04f, 1e-3f) && Near(v.v, (v.yaw - 1.5f) * 0.025f, 1e-5f));
    // the same view again: no turn, the scroll goes on; looking along +x (acos 0): FIX 0
    storm.Advance(cam);
    CHECK(Near(v.v, 2.0f * (v.yaw - 1.5f) * 0.025f, 1e-5f));
    fsw::scene::Mat4 east{};
    east.m[0][0] = east.m[1][1] = east.m[2][2] = 1.0f;
    storm.Advance(east);
    CHECK(Near(v.yaw, 0.0f, 2e-3f) && v.fix == 0);
    // looking down (row 0 y -1): the lower edge floor only
    fsw::scene::Mat4 down{};
    down.m[0][1] = -1.0f, down.m[1][0] = 1.0f, down.m[2][2] = 1.0f;
    storm.Advance(down);
    CHECK(v.top == 51 && v.bottom == 51);
    storm.enable(false);
    CHECK(!storm.Enabled() && !storm.TweakZWrite());  // (nothing sets ZeroVideo +0x5a60 back)
    storm.Reset();
}

static void CameraGFX() {
    using fsw::effects::CCameraGFX;
    using fsw::scene::Mat4;
    auto& gfx = *CCameraGFX::Get();
    gfx.Reset();
    Mat4 camera{};  // rows: front +x, up +y, right +z, the position (10, 0, 0)
    camera.m[0][0] = camera.m[1][1] = camera.m[2][2] = camera.m[3][3] = 1;
    camera.m[3][0] = 10;
    auto& rand = *CRandomManager::Get()->GetEffectsRand();
    rand.SetSeed(1234);
    gfx.AddBlood(camera, {15, 0, 0}, CCameraGFX::Blood);  // 5 m: too far
    gfx.AddBlood(camera, {8, 0, 0}, CCameraGFX::Blood);   // behind
    gfx.AddBlood(camera, {12, 0, 1.5f}, CCameraGFX::Blood);  // front . d = 0.8, to the right
    CHECK(gfx.Stains().size() == 1);
    ZeroRandom ref(1234);
    const float angle = ref.GetRandFloat() * 2 * 3.1415927f, rx = ref.GetRandFloat(), ry = ref.GetRandFloat();
    const float size = ref.GetRandFloat() * 0.8f + 0.4f;
    CHECK(rand.Seed() == ref.Seed());
    if (gfx.Stains().size() == 1) {
        const auto& b = gfx.Stains()[0];
        const float cx = (b.corner[0].x + b.corner[2].x) * 0.5f, cy = (b.corner[0].y + b.corner[2].y) * 0.5f;
        CHECK(std::fabs(cx - (rx * 640 + 480) * 0.5f) < 1e-3f);  // the right half
        CHECK(std::fabs(cy - (-ry * 480 + 360) * 0.5f) < 1e-3f);  // up . d = 0: the upper half
        float s, c;
        MMI::Vu0SinCos(angle, &s, &c);
        const float w = 192 * (size + 0.6f * 1.5f), h = 144 * size;
        CHECK(std::fabs(b.corner[1].x - b.corner[0].x - c * w) < 1e-3f);
        CHECK(std::fabs(b.corner[1].y - b.corner[0].y - s * h) < 1e-3f);
        CHECK(b.duration == 2.0f && b.stain == CCameraGFX::Blood);
    }
    for (int i = 0; i < 12; ++i) gfx.AddBlood(camera, {12, 0, 0}, CCameraGFX::Dirt);
    CHECK(gfx.Stains().size() == 10);
    gfx.Render(nullptr);  // no level: neither texture exists
    CHECK(gfx.Stains().empty());
    // split screen: a lens per view, a hit tried against each view's camera (both at the manager's start matrix)
    {
        namespace coop = fsw::coop;
        const Mat4 cam1 = fsw::game::CCameraManager::Get()->CurrentMatrix();
        const scene::Vec3 hit = cam1.Translation() + cam1.Row(0) * 2.0f;
        auto& two = *[] { coop::PlayerScope p(coop::Player::Two); return CCameraGFX::Get(); }();
        CHECK(&two != &gfx);
        two.Reset();
        coop::mode = coop::Mode::Split;
        CCameraGFX::AddBloodToViews(hit, CCameraGFX::Blood);
        CHECK(gfx.Stains().size() == 1 && two.Stains().size() == 1);
        coop::mode = coop::Mode::Solo;
        CCameraGFX::AddBloodToViews(hit, CCameraGFX::Blood);
        CHECK(gfx.Stains().size() == 2 && two.Stains().size() == 1);
        gfx.Reset();
        two.Reset();
    }
}

int main(int argc, char** argv) {
    if (argc > 1 && std::strcmp(argv[1], "--emitters") == 0) return Emitters();
    if (argc > 1 && std::strcmp(argv[1], "--data") == 0) {
        const int r = Data();
        if (r == 77) return 77;
        if (g_failures == 0) std::puts("effects_tests --data: ok");
        return g_failures;
    }
    Importer();
    States();
    Emitter();
    Ground();
    Winds();
    Pool();
    Manager();
    MissionReload();
    Quads();
    RenderPath();
    FlashesBetweenTicks();
    DevSpec();
    EffectsMgr();
    Ambient();
    AmbientAnimals();
    ChopperRumble();
    Marks();
    ProjectedMarks();
    FogOfWar();
    CameraGFX();
    ParticleStorm();
    if (g_failures == 0) std::puts("effects_tests: ok");
    return g_failures;
}
