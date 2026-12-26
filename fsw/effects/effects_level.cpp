#include "effects/effects_level.h"
#include "dev_switch.h"
#include "effects/laser_aim.h"

#include "effects/fog_of_war.h"

#include "game/level_data.h"
#include "game/objects.h"
#include "game/physics.h"
#include "game/weapon.h"
#include "game/zero_world.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

#include "effects/effects_manager.h"
#include "import/ps2/particle_pak.h"
#include "import/ps2/scene_pak.h"
#include "interface/crc.h"
#include "mmi/controller.h"
#include "managers/random_manager.h"
#include "import/pc/handheld.h"
#include "mmi/system.h"
#include "mmi/trig.h"

namespace fsw::effects {

namespace {
ParticleRenderer sRenderer;
std::vector<std::weak_ptr<ParticleEffect>> sDevEffects;  // dev only: what FSW_DEV_EFFECTS made (for the trace)

struct ParkedVehicleEmitter {
    uint32_t name;
    scene::Mat4 matrix;
    std::shared_ptr<ParticleEffect> effect;
};
std::vector<ParkedVehicleEmitter> sParkedVehicleEmitters;

scene::Mat4 ExhaustMatrix(float heading, scene::Vec3 offset, const scene::Mat4& vehicle) {
    constexpr float pitch = 0.4f;
    float s, c;
    MMI::Vu0SinCos(pitch, &s, &c);
    scene::Mat4 tilt;
    tilt.m[0][0] = c;
    tilt.m[0][1] = s;
    tilt.m[1][0] = -s;
    tilt.m[1][1] = c;
    scene::Mat4 yaw;
    MMI::Vu0SinCos(heading, &s, &c);
    yaw.m[0][0] = yaw.m[2][2] = c;
    yaw.m[2][0] = s;
    yaw.m[0][2] = -yaw.m[2][0];
    // 0x13ec68: the exhaust rotates with the vehicle and translates from the vehicle-local offset.
    scene::Mat4 result = scene::Mul(scene::Mul(tilt, yaw), vehicle);
    const scene::Vec3 position = scene::TransformPoint(offset, vehicle);
    result.m[3][0] = position.x;
    result.m[3][1] = position.y;
    result.m[3][2] = position.z;
    return result;
}
}

ParticleRenderer& Renderer() { return sRenderer; }

bool SetupLevel(const PakView& pak, scene::Scene* scene, bool withTextures, std::string* error) {
    ParticleManager* pm = ParticleManager::Get();
    sParkedVehicleEmitters.clear();
    pm->Clear();
    sRenderer.Clear();
    EffectsManager* fx = EffectsManager::Get();
    fx->Reset();
    CFogOfWar::Get()->Reset();
    fx->visible = nullptr;
    auto lib = std::make_shared<ParticleLibrary>();
    std::string err;
    if (!LoadParticleLibrary(pak, lib.get(), &err)) {
        if (error) *error = err;
        MMI::BootLog("CParticleManager::Setup: %s", err.c_str());
        return false;
    }
    // the particle textures (the renderers' UseSurface)
    if (scene && withTextures) {
        std::string textureError;
        // (VH_win_shatter: CWindowObject's material, which nothing in the level references)
        for (const char* name : {"simpleshadow", "scorchmark", "Bloodpool02", "VH_win_shatter"}) {
            const int surface = pak.FindSurface(name);
            if (surface >= 0) MakeSurfaceTexture(pak, surface, scene, &textureError);
        }
        // SetupScorchmarks' 21 decal_* surfaces (the bullet holes' material; no level mesh references them, so the
        // scene import leaves them without a texture and the marks would draw as plain squares of the vertex colour)
        for (int i = 0; i < 21; ++i) {
            const int surface = ScorchmarkSurface(*scene, i);
            if (surface >= 0) MakeSurfaceTexture(pak, surface, scene, &textureError);
        }
        for (const ParticleDesc& d : lib->descs) {
            if (d.geometryType != ParticleGeometry::Texture || d.surface < 0) continue;
            std::string e;
            MakeSurfaceTexture(pak, d.surface, scene, &e);
        }
    }
    // CEffectsManager::Setup (PerMissionInit, after LoadWLD's CParticleManager::Setup): its MuzzleEffects patch the
    // library's muzzle emitters before any effect is made
    fx->Setup(lib.get());
    pm->Setup(lib);
    // Xbox also uses the PC pak reader. Keep its heat texture hidden, and the PS2's transparent one ordinary.
    using Heat = ParticleRenderer::Heat;
    const auto* pc = pak.Pc();
    // Only the PC renderer refracts a copy of the frame. The console
    // levels draw the fire and smoke without that extra emitter.
    const bool refract = pc && !pc->xbox() && !fsw::pc::handheld::enabled;
    sRenderer.Setup(scene, *lib, !pc ? Heat::Texture : refract ? Heat::Refraction : Heat::Hidden);
    if (scene) {
        fx->visible = [scene](const scene::Vec3& c, float r) { return scene->SphereVisible(c, r); };
        scene->drawEffects = [scene](render::DisplayList& l, scene::RenderStats* st) {
            EffectsManager::Get()->Render(*scene, l, st);
        };
    }
    MMI::BootLog("CParticleManager::Setup: %zu descriptors, %zu states", lib->descs.size(), lib->states.size());
    return true;
}

void ShutdownLevel() {
    sDevEffects.clear();
    sParkedVehicleEmitters.clear();
    EffectsManager::Get()->Reset();
    EffectsManager::Get()->visible = nullptr;
    ParticleManager::Get()->Clear();
    sRenderer.Clear();
}

void RegisterParkedVehicleParticles(game::ZeroWorld& world, int node, const game::LevelVehicle& vehicle) {
    const char* name = InvertCRC(vehicle.physicsTypeCrc);
    if (!name) return;
    std::string type(name);
    std::transform(type.begin(), type.end(), type.begin(),
                   [](unsigned char c) { return char(std::tolower(c)); });
    // CHavokManager::CreateVehicle (0x18b178), followed by the vehicle-specific wheel and exhaust setup.
    const bool technical = type.find("technical") != std::string::npos;
    const bool tank = type.find("tank") != std::string::npos;
    const bool truck = type.find("truck") != std::string::npos &&
                       (type.find("flatbed") != std::string::npos || type.find("m923") != std::string::npos);
    const bool train = type.find("train") != std::string::npos;
    const int axles = technical ? 2 : tank ? 6 : truck ? 3 : train ? 4 : 0;
    if (!axles) return;

    const uint32_t smoke = CalcStrCRC("vehicle_smoke");
    for (int axle = 0; axle < axles; ++axle) {
        for (const char* side : {"ltwheel", "rtwheel"}) {
            const std::string wheelName = side + std::to_string(axle);
            const int wheel = world.Find(node, CalcStrID(wheelName.c_str()));
            if (wheel < 0) continue;
            const scene::Vec3 position = world.World(wheel).Translation();
            scene::Mat4 matrix;
            matrix.m[3][0] = position.x;
            matrix.m[3][1] = position.y - world.NodeAt(wheel).dims[1];
            matrix.m[3][2] = position.z;
            sParkedVehicleEmitters.push_back({smoke, matrix, {}});
        }
    }
    const uint32_t exhaust = CalcStrCRC("vehicle_exhaust");
    if (technical) {
        sParkedVehicleEmitters.push_back({exhaust, ExhaustMatrix(2.3415f, {-1.4f, 1.23f, -1.25f},
                                                                 vehicle.prop.matrix), {}});
    } else if (!tank && truck) {
        constexpr float heading = 3.1415f;
        for (float side : {1.0f, -1.0f})
            sParkedVehicleEmitters.push_back({exhaust, ExhaustMatrix(heading, {1.0f, 1.4f, side},
                                                                     vehicle.prop.matrix), {}});
    }
}

void StartParkedVehicleParticles() {
    auto& manager = *ParticleManager::Get();
    // CFSWRaycastVehicle::UpdateEffects (0x13e8f0) creates wheel smoke and exhaust before particle simulation.
    // These vehicle instances are stationary. Their birth rates stay zero until a vehicle simulation drives them.
    for (auto& emitter : sParkedVehicleEmitters) {
        if (emitter.effect || manager.FindDescriptor(emitter.name) < 0) continue;
        emitter.effect = manager.CreateEffect(emitter.name, emitter.matrix);
        emitter.effect->EnableOptimization(true);
        emitter.effect->EnableInheritSpeed(0.5f);
        emitter.effect->birthFactor = 0.0f;
    }
}

void SubmitParticles(scene::Scene& scene, const scene::Mat4& camera) {
    if (scene.Drawing()) sRenderer.Submit(scene, *ParticleManager::Get());
    EffectsManager::Get()->RenderBuffered(scene, camera);
}

bool ParseDevEffects(const char* spec, std::vector<DevEffect>* out) {
    std::vector<DevEffect> list;
    std::string s = spec ? spec : "";
    size_t at = 0;
    while (at < s.size()) {
        size_t end = s.find(';', at);
        if (end == std::string::npos) end = s.size();
        const std::string item = s.substr(at, end - at);
        at = end + 1;
        if (item.empty()) continue;
        std::vector<std::string> f;
        size_t p = 0;
        while (true) {
            const size_t c = item.find(':', p);
            f.push_back(item.substr(p, c == std::string::npos ? std::string::npos : c - p));
            if (c == std::string::npos) break;
            p = c + 1;
        }
        if (f.size() < 3) return false;
        DevEffect e;
        char* endp = nullptr;
        e.tick = int(std::strtol(f[0].c_str(), &endp, 10));
        if (endp == f[0].c_str() || f[1].empty()) return false;
        e.name = f[1];
        auto vec = [](const std::string& t, scene::Vec3* v) {
            float x, y, z;
            if (std::sscanf(t.c_str(), "%f,%f,%f", &x, &y, &z) != 3) return false;
            *v = {x, y, z};
            return true;
        };
        e.camRelative = f[2][0] == '@';
        if (!vec(f[2].substr(e.camRelative ? 1 : 0), &e.pos)) return false;
        for (size_t i = 3; i < f.size(); ++i) {
            if (f[i] == "physical") e.physical = true;
            else if (f[i] == "nowind") e.noWind = true;
            else if (f[i].compare(0, 5, "seed=") == 0) {
                char* end = nullptr;
                e.seed = uint32_t(std::strtoul(f[i].c_str() + 5, &end, 16));
                e.hasSeed = end && end != f[i].c_str() + 5;
                if (e.hasSeed && *end == '/') {
                    e.projectileSeed = uint32_t(std::strtoul(end + 1, &end, 16));
                    e.hasProjectileSeed = true;
                }
                if (!e.hasSeed) return false;
            }
            else if (f[i][0] == '@' && vec(f[i].substr(1), &e.dir)) e.hasDir = e.dirCamRelative = true;
            else if (vec(f[i], &e.dir)) e.hasDir = true;
            else return false;
        }
        list.push_back(e);
    }
    out->insert(out->end(), list.begin(), list.end());
    return true;
}

int ApplyDevEffects(const std::vector<DevEffect>& list, int tick, const scene::Mat4& camera) {
    int n = 0;
    ParticleManager* pm = ParticleManager::Get();
    for (const DevEffect& e : list) {
        if (e.tick != tick) continue;
        const scene::Vec3 c = camera.Translation(), r = camera.Row(0), u = camera.Row(1), f = camera.Row(2);
        auto rel = [&](const scene::Vec3& o) {
            return scene::Vec3{r.x * o.x + u.x * o.y + f.x * o.z, r.y * o.x + u.y * o.y + f.y * o.z,
                               r.z * o.x + u.z * o.y + f.z * o.z};
        };
        const scene::Vec3 pos = e.camRelative ? c + rel(e.pos) : e.pos;
        // a camera-relative second vector: a point for the entry points, a direction for CreateEffect
        const scene::Vec3 dir = e.dirCamRelative ? rel(e.dir) : e.dir;
        const scene::Vec3 to = e.dirCamRelative ? c + rel(e.dir) : e.dir;
        if (e.hasSeed) CRandomManager::Get()->GetEffectsRand()->SetSeed(e.seed);
        if (e.hasProjectileSeed) CRandomManager::Get()->GetProjectileRand()->SetSeed(e.projectileSeed);
        if (e.name[0] == '!') {
            // the CEffectsManager entry points: !FIRE (from pos to dir, tracers on, the M4), !HIT<material> (shot from
            // pos, hit at dir), !EXPL<type> (at pos, direction dir, particles + wind)
            EffectsManager* fx = EffectsManager::Get();
            if (e.name == "!FIRE") fx->FireGun(pos, e.hasDir ? to : pos, true, 0x2b2b4a49u);
            else if (e.name.compare(0, 4, "!HIT") == 0) {
                // the hit point and normal of the level's ray from pos through the target (twice as far), else the
                // target with an up normal
                scene::Vec3 hit = e.hasDir ? to : pos, n{0, 1, 0};
                const scene::Vec3 far{pos.x + (hit.x - pos.x) * 2.0f, pos.y + (hit.y - pos.y) * 2.0f, pos.z + (hit.z - pos.z) * 2.0f};
                scene::Vec3 h, hn;
                if (e.hasDir && game::CHavokUtils::CastRay(pos, far, nullptr, &h, &hn, nullptr, 3)) hit = h, n = scene::Normalize(hn);
                fx->BulletHit(pos, hit, 0, true, nullptr, n, std::atoi(e.name.c_str() + 4));
                MMI::BootLog("FSW_DEV_EFFECTS: %s hit %.3f %.3f %.3f normal %.4f %.4f %.4f", e.name.c_str(), double(hit.x),
                             double(hit.y), double(hit.z), double(n.x), double(n.y), double(n.z));
            } else if (e.name == "!SHELL" && e.hasDir) {
                // CWeapon::ReleaseShell without an ejection object: the weapon matrix's x = the direction to the
                // target, from pos - x / 2, ejected along x * up, speed 1
                const scene::Vec3 x = scene::Normalize(scene::Vec3{to.x - pos.x, to.y - pos.y, to.z - pos.z});
                fx->CreateShell(scene::Vec3{pos.x - x.x * 0.5f, pos.y - x.y * 0.5f, pos.z - x.z * 0.5f}, x,
                                scene::Vec3{x.y * 0.0f - x.z * 1.0f, x.z * 0.0f - x.x * 0.0f, x.x * 1.0f - x.y * 0.0f}, 1.0f);
            } else if (e.name == "!BLOODSPLASH") {
                fx->CreateBloodSplash(pos, scene::Normalize(dir), 0, true);
            } else if (e.name == "!SCORCHPROJECTOR") {
                fx->CreateExplosion(pos, 0, 4u, dir);
            } else if (e.name.compare(0, 7, "!SCORCH") == 0) {
                // CreateScorchMark in the world at the level's ground below pos (ray from 1 m above to 4 m below;
                // else pos with the given normal or up)
                scene::Vec3 hit = pos, n = e.hasDir ? scene::Normalize(dir) : scene::Vec3{0, 1, 0}, h, hn;
                if (game::CHavokUtils::CastRay(scene::Vec3{pos.x, pos.y + 1.0f, pos.z}, scene::Vec3{pos.x, pos.y - 4.0f, pos.z},
                                               nullptr, &h, &hn, nullptr, 3))
                    hit = h, n = scene::Normalize(hn);
                const uint32_t seed = CRandomManager::Get()->GetEffectsRand()->Seed();
                fx->CreateScorchMark(-1, hit, n, std::atoi(e.name.c_str() + 7));
                MMI::BootLog("FSW_DEV_EFFECTS: %s hit %.3f %.3f %.3f normal %.4f %.4f %.4f effects seed 0x%08x", e.name.c_str(),
                             double(hit.x), double(hit.y), double(hit.z), double(n.x), double(n.y), double(n.z), seed);
            } else if (e.name.compare(0, 6, "!SHOOT") == 0 && e.hasDir) {
                // FireBulletFX's struck object: the level's ray from pos through the target (twice as far), the
                // object's TakeHit(damage, hit) (the number after !SHOOT; the windows of a car: 0 breaks the pane hit)
                const scene::Vec3 far{pos.x + (to.x - pos.x) * 2.0f, pos.y + (to.y - pos.y) * 2.0f, pos.z + (to.z - pos.z) * 2.0f};
                game::CWeapon::BulletTrace trace;
                trace.hit = game::CHavokUtils::CastRay(pos, far, &trace.material, &trace.end, &trace.normal, nullptr, 3,
                                                       &trace.body);
                const auto& props = game::CPropManager::Get()->GenericProps();
                const game::CProp* struck = trace.hit && !props.empty()
                    ? game::CWeapon::StrikeObject(props.front()->world, trace, std::atoi(e.name.c_str() + 6)) : nullptr;
                const char* struckName = struck ? InvertCRC(struck->world->NodeAt(struck->node).nameCrc) : nullptr;
                MMI::BootLog("FSW_DEV_EFFECTS: %s hit %d body %d at %.3f %.3f %.3f, object %s health %d", e.name.c_str(),
                             int(trace.hit), trace.body, double(trace.end.x), double(trace.end.y), double(trace.end.z),
                             struckName ? struckName : "-", struck ? struck->health : 0);
            } else if (e.name == "!LASERCONE" && e.hasDir) {
                // (dev check) every laser sight's owner gets a fire sector cone (CAISoldier::SetFireSectorCone, cosine 0.9)
                // towards the target point: CLaserAim::Render draws while the cone is on
                for (const auto& fe : fx->Effects()) {
                    const auto* la = dynamic_cast<const LaserAim*>(fe.get());
                    if (!la || !la->Link().weapon || !la->Link().weapon->owner) continue;
                    game::CAISoldier* s = la->Link().weapon->owner->aiSoldier;
                    if (!s) continue;
                    s->SetFireSectorCone(0.9f, scene::Normalize(to - s->GetWorldPos()));
                    s->actorFlags |= 2;  // (dev check only: shown, as CSoldier::Activate would)
                    MMI::BootLog("FSW_DEV_EFFECTS: !LASERCONE soldier %08x", s->name);
                }
            } else if (e.name == "!BLOODPOOL") {
                fx->CreateBloodpool(pos);
            } else if (e.name == "!FLIES") {
                fx->AddFlyEmitter(pos, 10);
            } else if (e.name == "!SCAVENGINGFLIES") {
                fx->AddScavengingFlies(pos);
            } else if (e.name.compare(0, 6, "!EXPLD") == 0)  // with DamageBreakables (0x40) and the body force (0x10)
                fx->CreateExplosion(pos, std::atoi(e.name.c_str() + 6), 0x53u, e.hasDir ? dir : scene::Vec3{0, -1, 0});
            else if (e.name.compare(0, 5, "!EXPL") == 0)
                fx->CreateExplosion(pos, std::atoi(e.name.c_str() + 5), 3u, e.hasDir ? dir : scene::Vec3{0, -1, 0});
            MMI::BootLog("FSW_DEV_EFFECTS: tick %d (VBlank %u): %s at %.3f %.3f %.3f to %.3f %.3f %.3f", tick,
                         unsigned(MMI::BOLTVBlankCount), e.name.c_str(), double(pos.x), double(pos.y), double(pos.z),
                         double(to.x), double(to.y), double(to.z));
            ++n;
            continue;
        }
        const uint32_t crc = CalcStrCRC(e.name.c_str());
        if (pm->FindDescriptor(crc) < 0) {
            MMI::BootLog("FSW_DEV_EFFECTS: no effect %s in this level", e.name.c_str());
            continue;
        }
        if (e.physical) {
            // as CProjectile::CreateSmoke 0x1954f8 sets its effect up
            auto fx = pm->CreatePhysicalEffect(crc, pos);
            fx->EnableEnvironmentCollisions(2);
            fx->EnableParticleCollisions(0.0f);
            fx->EnableWinds(0.75f);
            sDevEffects.push_back(fx);
        } else if (e.hasDir) {
            sDevEffects.push_back(pm->CreateEffect(crc, pos, dir));
        } else {
            sDevEffects.push_back(pm->CreateEffect(crc, pos));
        }
        if (e.noWind)
            if (auto fx = sDevEffects.back().lock()) fx->EnableWinds(0.0f);
        MMI::BootLog("FSW_DEV_EFFECTS: tick %d (VBlank %u): %s at %.2f %.2f %.2f", tick, unsigned(MMI::BOLTVBlankCount),
                     e.name.c_str(), double(pos.x), double(pos.y), double(pos.z));
        ++n;
    }
    return n;
}

void TraceDevEffects(int tick) {
    static std::FILE* f = nullptr;
    static bool tried = false;
    if (!tried) {
        tried = true;
        if (const char* path = fsw::DevSwitch("FSW_DEV_FXTRACE"); path && *path) {
            f = std::fopen(path, "w");
            if (f) std::fputs("tick\teffect\temitter\tindex\tx\ty\tz\tsize\tr\tg\tb\ta\ttime\n", f);
        }
    }
    if (!f) return;
    for (size_t k = 0; k < sDevEffects.size(); ++k) {
        auto e = sDevEffects[k].lock();
        if (!e) continue;
        for (size_t m = 0; m < e->Emitters().size(); ++m) {
            e->Emitters()[m]->ForEach([&](const Particle& p) {
                std::fprintf(f, "%d\t%u\t%u\t%u\t%.6g\t%.6g\t%.6g\t%.6g\t%.6g\t%.6g\t%.6g\t%.6g\t%.6g\n", tick, unsigned(k), unsigned(m),
                             p.index & 0x7fffffffu, double(p.pos.x), double(p.pos.y), double(p.pos.z), double(p.size),
                             double(p.colour[0]), double(p.colour[1]), double(p.colour[2]), double(p.colour[3]),
                             double(p.time));
            });
        }
    }
    std::fprintf(f, "# effects %d %08x\n", tick, CRandomManager::Get()->GetEffectsRand()->Seed());
    EffectsManager::Get()->TraceAmbient(f, tick);
    // the shell cases (as fxinject.py shells records them): "# shell TICK INDEX x y z vx vy vz flags rest life"
    const auto& shells = EffectsManager::Get()->Shells();
    for (size_t i = 0; i < shells.size(); ++i) {
        const ShellCase& c = *shells[i];
        std::fprintf(f, "# shell %d\t%u\t%.6g\t%.6g\t%.6g\t%.6g\t%.6g\t%.6g\t%d\t%d\t%.6g\n", tick, unsigned(i), double(c.pos.x),
                     double(c.pos.y), double(c.pos.z), double(c.vel.x), double(c.vel.y), double(c.vel.z),
                     (c.airborne ? 1 : 0) | (c.resting ? 2 : 0), int(c.restCount), double(c.life));
    }
    std::fflush(f);
}

float ApplyDevSeeds(int tick, float dt) {
    struct Seed {
        int frame;
        uint32_t seed;
        float dt;
    };
    static std::vector<Seed> seeds;
    static bool loaded = false;
    if (!loaded) {
        loaded = true;
        if (const char* path = fsw::DevSwitch("FSW_DEV_FXSEEDS"); path && *path)
            if (std::FILE* f = std::fopen(path, "r")) {
                char line[256];
                int created = -1;
                while (std::fgets(line, sizeof line, f)) {
                    int fr = 0;
                    unsigned v = 0;
                    unsigned eff = 0;
                    float d = 0.0f;
                    if (std::sscanf(line, "# effect 0x%x created at frame %d", &eff, &fr) == 2) created = fr;
                    // (the creation frame's seed is the one before the effect was made: the trigger's own seed= sets
                    // it; its dt still applies)
                    else if (std::sscanf(line, "# frame %d effects seed 0x%x dt %f", &fr, &v, &d) == 3)
                        seeds.push_back({fr, fr == created ? 0u : v, d});
                }
                std::fclose(f);
            }
    }
    for (const Seed& s : seeds)
        if (s.frame == tick + 1) {
            ZeroRandom* er = CRandomManager::Get()->GetEffectsRand();
            if (s.seed && er->Seed() != s.seed)
                MMI::BootLog("FSW_DEV_FXSEEDS: frame %d: own effects seed 0x%08x, the original's 0x%08x", s.frame,
                             er->Seed(), s.seed);
            if (s.seed) er->SetSeed(s.seed);
            return s.dt;
        }
    return dt;
}

}  // namespace fsw::effects
