#include "effects/effects_manager.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <cstdio>
#include <cstdlib>

#include "assets/trace.h"
#include "dev_switch.h"
#include "effects/particles.h"
#include "script/script_manager.h"
#include "effects/projector.h"
#include "game/physics.h"
#include "game/ai.h"
#include "game/ai_voice.h"
#include "game/ai_tuning.h"
#include "game/dev_protection.h"
#include "game/rules_manager.h"
#include "main/settings.h"
#include "game/objects.h"
#include "game/weapon.h"
#include "game/hud_widgets.h"
#include "game/camera.h"
#include "game/input_map.h"
#include "game/players.h"
#include "game/pc_options.h"
#include "sound/sound_engine.h"
#include "game/scene_manager.h"
#include "interface/crc.h"
#include "managers/random_manager.h"
#include "mmi/system.h"
#include "mmi/trig.h"

namespace fsw::effects {

using scene::Mat4;
using scene::Vec3;

namespace {

EffectsManager* sManager = nullptr;

Vec3 Sub(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
float Len(const Vec3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }
// ZeroVector3 normalise as the original writes it inline: 0 for a zero vector
Vec3 Norm(const Vec3& v) {
    const float l = Len(v);
    const float f = l != 0.0f ? 1.0f / l : 0.0f;
    return {v.x * f, v.y * f, v.z * f};
}

void SetRow(Mat4* m, int r, const Vec3& v, float w) {
    m->m[r][0] = v.x, m->m[r][1] = v.y, m->m[r][2] = v.z, m->m[r][3] = w;
}

uint32_t ScorchTexture() {
    static const uint32_t crc = CalcStrID("scorchmark");
    return crc;
}

uint32_t BloodTexture() {
    static const uint32_t crc = CalcStrID("Bloodpool02");
    return crc;
}

class ProjectedMark final : public Effect {
public:
    ProjectedMark(int material, std::vector<scene::ImmediateVertex> vertices, float life)
        : m_material(material), m_vertices(std::move(vertices)), m_life(life) {}
    bool Update(float dt) override {
        m_life -= dt;
        return m_life > 0.0f;
    }
    void Render(scene::Scene& scene, render::DisplayList& list, scene::RenderStats* st) const override {
        const uint32_t alpha = uint32_t(std::min(m_life * 0.25f, 1.0f) * 255.0f);
        scene.RenderTriList(m_material, m_vertices.data(), m_vertices.size(), list, st, alpha << 24 | 0x00ffffffu);
    }

private:
    int m_material;
    std::vector<scene::ImmediateVertex> m_vertices;
    float m_life;
};

int ProjectionMaterial(scene::Scene& scene, uint32_t texture) {
    const auto found = std::find(scene.surfaceNames.begin(), scene.surfaceNames.end(), texture);
    if (found == scene.surfaceNames.end()) return -1;
    scene::MaterialDesc desc;
    desc.nameCrc = CalcStrID("projection");
    desc.b5c = 0x34;
    desc.type = 0x10;
    desc.b5e = 0x01;
    desc.surfaceCount = 1;
    scene::SceneMaterial material;
    material.m = scene::CreateMaterial(desc);
    material.surfaces[0] = int(found - scene.surfaceNames.begin());
    material.surfaceCount = 1;
    return scene.AddMaterial(material);
}

void ExplosionScorch(const Vec3& pos, const Vec3& dir) {
    ZeroRandom* random = CRandomManager::Get()->GetEffectsRand();
    const float size = random->GetRandFloat() + 1.0f;
    const float radians = random->GetRandFloat() * 3.1415927f;
    const float angle = radians + radians;
    Vec3 axis = Norm(dir), vertical, horizontal;
    if (scene::Dot(axis, axis) > 0.0f) {
        const Vec3 ref = dir.x < 0.5f ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
        horizontal = Norm(ref - axis * scene::Dot(ref, axis));
        vertical = scene::Cross(horizontal, axis);
    } else {
        axis = {0, -1, 0};
        float sine, cosine;
        MMI::Vu0SinCos(angle, &sine, &cosine);
        vertical = {cosine, 0, sine};
        horizontal = {-sine, 0, cosine};
    }
    Mat4 matrix;
    SetRow(&matrix, 0, axis, 0.0f);
    SetRow(&matrix, 1, vertical, 0.0f);
    SetRow(&matrix, 2, horizontal, 0.0f);
    SetRow(&matrix, 3, pos, 1.0f);
    EffectsManager::Get()->PaintStatic(ScorchTexture(), matrix, {size, size, 1.0f}, 50.0f);
}

void BloodSplat(const Vec3& hit, const Vec3& direction, float depth, float size) {
    if (game::CHavokManager::Get()->CastStatic(hit, hit + Vec3{0, -0.5f, 0}, nullptr)) return;
    const Vec3 up{0, 1, 0};
    const Vec3 side = scene::Cross(up, direction);
    if (scene::Dot(side, side) == 0.0f) return;
    const Vec3 y = Norm(scene::Cross(Norm(side), direction));
    Mat4 matrix;
    SetRow(&matrix, 0, direction, 0.0f);
    SetRow(&matrix, 1, y, 0.0f);
    SetRow(&matrix, 2, Norm(scene::Cross(direction, y)), 0.0f);
    SetRow(&matrix, 3, hit + direction * depth, 1.0f);
    EffectsManager::Get()->PaintStatic(BloodTexture(), matrix, {depth, size, size}, 30.0f);
}

Vec3 RotateBloodDirection(const Vec3& dir, float angle) {
    float sine, cosine;
    MMI::Vu0SinCos(angle, &sine, &cosine);
    return {dir.x * cosine + dir.z * sine, dir.y, dir.z * cosine - dir.x * sine};
}

// ZeroSphere::SetDimensions(1, 1, 1): the radius sqrt(3)
const float kUnitSphereRadius = std::sqrt(3.0f);

}  // namespace

// ---- CBulletStreak

BulletStreak::BulletStreak(const Vec3& from, const Vec3& to) : m_from(from), m_to(to) {}

bool BulletStreak::Update(float dt) {
    m_time -= dt;
    if (!(0.0f < m_time)) return false;
    // Render 0x2b4c58's fade: the original does it in every Render, after this Update of the same frame; done here so
    // drawing only reads the streak (the same values once per frame)
    Fade();
    return true;
}

void BulletStreak::Line(Vec3* a, Vec3* b, uint32_t* ca, uint32_t* cb) const {
    const float f = 1.0f - m_time / m_life;
    const Vec3 d = Sub(m_to, m_from);
    *b = {m_from.x + d.x * f, m_from.y + d.y * f, m_from.z + d.z * f};                      // +0x28
    *a = {m_from.x + d.x * 0.6f * f, m_from.y + d.y * 0.6f * f, m_from.z + d.z * 0.6f * f};  // +0x1c
    // ZeroColor bytes (B, G, R, A): yellow at the near end with +0x3c, white at the far end with the +0x3d read
    // before the fade, times 1 - time / life
    *ca = uint32_t(m_alpha0) << 24 | 0x00ffff00u;
    const int a1 = int(float(m_drawAlpha1) * (1.0f - m_time / m_life));
    *cb = uint32_t(a1 & 0xff) << 24 | 0x00ffffffu;
}

void BulletStreak::Fade() {
    m_drawAlpha1 = m_alpha1;
    Vec3 a, b;
    uint32_t ca, cb;
    Line(&a, &b, &ca, &cb);
    // the far end's distance to the target over the whole shot's length; in the last tenth both alphas shrink
    const float r = Len(Sub(b, m_to)) / Len(Sub(m_from, m_to));
    if (r < 0.1f) {
        const float f = r / 0.1f;
        m_alpha1 = uint8_t(int(float(m_alpha1) * f));
        m_alpha0 = uint8_t(int(float(m_alpha0) * f));
    }
}

void BulletStreak::Render(scene::Scene& scene, render::DisplayList& list, scene::RenderStats* st) const {
    scene::ImmediateVertex v[2];
    Line(&v[0].pos, &v[1].pos, &v[0].colour, &v[1].colour);
    // WorldCLine with ZeroVideo::SetMatrices(identity)
    const render::MovingScope moving(list, m_which);
    scene.RenderLineList(v, 2, false, list, st);
}

// ---- CExplosion

Explosion::Explosion(const Vec3& p) : pos(p) {}

// InflictDamage 0x2b79e0, soldier branch. The damage query uses horizontal
// distance to the head. ApplyForce later tests individual rigid bodies.
static void DamageSoldiers(const Explosion& effect) {
    if (!(effect.radius > 0)) return;
    float slope, cosine;
    MMI::Vu0SinCos(.1308997f, &slope, &cosine);
    for (auto* actor : game::CAIManager::Get()->GetHumanTargetList()) {
        if (!(actor->actorFlags & 2) || !actor->human || actor->IsDeadOrKnockedOut()) continue;
        auto& soldier = *actor->human;
        const auto head = soldier.GetHeadPos();
        const auto delta = head - effect.pos;
        const float d2 = delta.x * delta.x + delta.z * delta.z;
        if (d2 > effect.radius * effect.radius) continue;
        actor->AddStress(game::CAITuning::Get()->stressExplosion);
        game::CAIVOManager::Get()->MicroEvent(0xfea41b2cu, nullptr, actor);
        if (soldier.invincible || game::ProtectedByDeveloper(actor)) continue;
        const float distance = std::sqrt(d2);
        const float fraction = distance / effect.radius * effect.f4c;
        if (fraction >= .25f && delta.y <= slope * distance) continue;
        if (!effect.b41 || fraction >= .5f) {
            auto from = effect.pos;
            if (effect.b40) from.y += .5f;
            Vec3 hit, normal;
            if (game::CPhysicsManager::TraceLineNoDyn(from, head, &hit, &normal, false)) continue;
        }

        // BulletHit 0x1395f8, flags 9 or 8, no shooter: the body part's draw also when it has no effect on
        // the fall, and blood away from the camera.
        auto& random = *CRandomManager::Get()->GetAIRand();
        using Rules = game::CRulesManager;
        const bool down = fraction < .25f || actor->side == 1 || actor->GetFeetPos().y > 3;
        const int damage = down ? (actor->side == 0 ? 4 : 6)
                                : Rules::Get()->ChooseWound(*actor, nullptr, Rules::CurrentDifficulty(), random);
        const int part = Rules::ChooseBodyPart(damage, random);
        actor->QueueDamageState(damage, nullptr, 2);
        game::CWeapon::Bleed(*actor, part, damage);
    }
}

// InflictDamage 0x2b79e0, after the human target list. The vehicle
// radius is subtracted from squared horizontal distance before sqrt.
static void DamageVehicles(const Explosion& effect) {
    if (!(effect.radius > 0)) return;
    for (auto* vehicle : game::CAIManager::Get()->GetVehicleTargetList()) {
        if (!vehicle->world || vehicle->node < 0) continue;
        const auto delta = effect.pos - vehicle->world->World(vehicle->node).Translation();
        const float d2 = delta.x * delta.x + delta.z * delta.z;
        if (d2 > effect.radius * effect.radius + vehicle->radius) continue;
        const float distance = std::sqrt(std::max(0.f, d2 - vehicle->radius));
        if (distance / effect.radius * effect.f4c > .5f) continue;
        if (unsigned(effect.type) < 4) {
            if (vehicle->damageMask & 1) ++vehicle->grenadeHits;  // 0x1292a8
        } else if (vehicle->damageMask & 4) {
            ++vehicle->artilleryHits;  // 0x1292d0
        }
    }
}

// DamageBreakables 0x2b7ee0 -> DestroyObjects 0x1a3900. Only the
// outer half of the radius tests the static line of sight.
static void DamageBreakables(const Explosion& effect) {
    EffectsManager::DestroyObjects(effect.pos, effect.radius * effect.f54, effect.f50);
}

void EffectsManager::DestroyObjects(const Vec3& pos, float radius, float scale) {
    for (auto* prop : game::CPropManager::Get()->Breakables()) {
        if (prop->health <= 0) continue;
        const auto target = prop->world->World(prop->node).Translation();
        const auto delta = target - pos;
        const float d2 = Dot(delta, delta);
        if (d2 > radius * radius) continue;
        Vec3 hit, normal;
        if (d2 > radius * radius * .25f &&
            game::CPhysicsManager::TraceLineNoDyn(pos + Vec3{0, .5f, 0}, target, &hit, &normal, false)) continue;
        prop->TakeHit(int(scale * 100), pos);
        // dev only: FSW_DEV_WINDOWS=1 logs each object the explosion reaches
        static const bool trace = [] { const char* e = fsw::DevSwitch("FSW_DEV_WINDOWS"); return e && *e == '1'; }();
        if (trace) {
            const char* name = InvertCRC(prop->world->NodeAt(prop->node).nameCrc);
            MMI::BootLog("DestroyObjects: %s health %d / %d", name ? name : "?", prop->health, prop->maxHealth);
        }
    }
}

static void ApplyBodyForce(const Explosion& effect, float scale) {
    for (auto* prop : game::CPropManager::Get()->Breakables())
        prop->ApplyPieceForce(effect.pos, effect.radius * effect.f54, effect.f48 * scale);
    game::CTrainingManager::Get()->ApplyTrainingForce(effect.pos, effect.radius * effect.f54, effect.f48 * scale);
    for (auto* actor : game::CAIManager::Get()->AllSoldiers()) {
        if (actor->body)
            actor->body->ragdoll.ApplyExplosion(effect.pos, effect.radius * effect.f54, effect.f48 * scale);
    }
    // and the parked vehicles' pinned chassis bodies (a dynamic body in the original's world like the others)
    for (auto* vehicle : game::CAIManager::Get()->GetVehicleTargetList())
        if (vehicle->vehicleBody)
            vehicle->vehicleBody->ApplyExplosion(effect.pos, effect.radius * effect.f54, effect.f48 * scale);
}

bool Explosion::Update(float dt) {
    const int f = frame++;
    const float t = time;
    if (f == 0) {
        if (flags & 1) CreateParticles();
        if (flags & 4) ExplosionScorch(pos, dir);
        if (flags & 2) CreateWind();
        if ((flags & 8) && sound) {
            auto* engine = CSoundEngine::Get();
            if (engine->IsSetUp() && engine->CheckCueExistance(sound))
                engine->PlayControlledAt(sound, -1.0f, pos);
        }
        if ((flags & 0x20) && CSettings::Get()->missionIndex < 0) {
            DamageSoldiers(*this);
            DamageVehicles(*this);
        }
        if (flags & 0x40) DamageBreakables(*this);
        if (flags & 0x80) game::CPropManager::Get()->InteractWithGrenade(pos);  // NotifyProps 0x2b7f20
        if (flags & 0x100) Rumble();
        // (Lesson actor damage remains.)
        return true;
    }
    if (f == 1) return true;
    if (f == 2) {
        if (flags & 0x10) ApplyBodyForce(*this, 1.f);
        return true;
    }
    time = t + dt;
    if (duration <= t) return false;
    // 0x2b6b78 scales the residual force by dt. Integrate it over
    // the physics step to get an impulse, unlike the one-shot push.
    if (flags & 0x10) ApplyBodyForce(*this, (1 - t / duration) * dt * dt);
    return true;
}

// CExplosion::Rumble 0x2b7f50: within radius x +0x58 of the camera manager's current camera, at 1 - distance / that
// reach, MExplosionEffect to the camera manager (the active camera's CImpactCamFX) and the pad's falloff rumble
void Explosion::Rumble() const {
    const float reach = radius * f58;
    auto* cameras = game::CCameraManager::Get();
    const Vec3 d = cameras->CurrentMatrix().Translation() - pos;
    const float d2 = Dot(d, d);
    if (reach * reach < d2) return;
    const float scale = 1.0f - std::sqrt(d2) / reach;
    cameras->ExplosionEffect(scale);
    game::CInputMapManager::Get()->StartLinearFallofRumble(scale, 2.0f, scale, 3.0f);
}

void Explosion::CreateParticles() {
    // CreateEffect(particles, pos, -dir), winds off
    auto e = ParticleManager::Get()->CreateEffect(particles, pos, Vec3{-dir.x, -dir.y, -dir.z});
    if (e) e->EnableWinds(0.0f);
}

void Explosion::CreateWind() { ParticleManager::Get()->CreateExplosionWind(pos, radius * windScale, duration); }

// ---- CEffectsManager

EffectsManager* EffectsManager::Get() {
    if (!sManager) sManager = new EffectsManager();
    return sManager;
}

void EffectsManager::Destroy() {
    delete sManager;
    sManager = nullptr;
}

uint32_t EffectsManager::GrenadeEffect(int i) {
    static const uint32_t t[4] = {CalcStrCRC("m67_explosion"), CalcStrCRC("m67_explosion_air"),
                                  CalcStrCRC("m67_explosion"), CalcStrCRC("m67_explosion_air")};
    return t[i & 3];
}

uint32_t EffectsManager::RPGEffect(int i) {
    static const uint32_t t[2] = {CalcStrCRC("RPG_explosion_air"), CalcStrCRC("RPG_explosion_ground")};
    return t[i & 1];
}

void EffectsManager::MuzzleEffects(ParticleLibrary* lib, uint32_t crc) {
    if (!lib) return;
    int d = -1;
    for (size_t i = 0; i < lib->descs.size(); ++i)
        if (lib->descs[i].name == crc) {
            d = int(i);
            break;
        }
    if (d < 0) return;
    // the walk starts at the emitter after the one found
    for (d = lib->descs[size_t(d)].chained; d >= 0; d = lib->descs[size_t(d)].chained) {
        ParticleDesc& pd = lib->descs[size_t(d)];
        pd.velocity = 0.0f;
        pd.birthRate *= 1.5f;
        for (int s = pd.firstState; s >= 0; s = lib->states[size_t(s)].next) {
            ParticleState& st = lib->states[size_t(s)];
            if (st.lifetime < 1.0f) {
                st.lifetime = st.lifetime * 1.5f;
                st.ooLifetime = 1.0f / st.lifetime;
            }
        }
    }
}

void EffectsManager::Setup(ParticleLibrary* lib) {
    static const char* const kNames[32] = {
        "muzzle_flash_m4", "muzzle_flash_ak47", "muzzle_flash_saw", "muzzle_flash_crewserve", "muzzle_flash_chopper",
        "muzzle_flash_t72", "muzzle_flash_bmp", "muzzle_flash_saw", "muzzle_flash_m4", "muzzle_flash_m4",
        "muzzle_flash_ak47", "muzzle_flash_m4", "muzzle_flash_saw", "bullet_hit_cement", "bullet_hit_metal",
        "bullet_hit_wood", "bullet_hit_gravel", "bullet_hit_stone", "bullet_hit_cement_dark", "bullet_hit_concrete_red",
        "bullet_hit_concrete_yellow", "bullet_hit_flesh", "bullet_hit_chopper", "CSG_bullet_hit_concrete_yellow",
        "CSG_bullet_hit_concrete_red", "CSG_bullet_hit_concrete_red_dark", "CSG_bullet_hit_cement_dark",
        "CSG_bullet_hit_cement_dark", "dust_hit_s", "dust_hit_m", "dust_hit_l", "dust_hit_xl"};
    for (int i = 0; i < 32; ++i) m_names[i] = CalcStrCRC(kNames[i]);
    // SetupObjects resolves the shell_case mesh and the textures for the projected and bullet impact marks.
    for (int i = 0; i < 13; ++i) MuzzleEffects(lib, m_names[i]);
}

void EffectsManager::StartChopperRumble(int motionNode) {
    if (!m_scene || motionNode < 0 || size_t(motionNode) >= m_scene->nodes.size()) return;
    m_chopperNode = motionNode;
    coop::ForEachView([] { game::CInputMapManager::Get()->StartRumbleInterval(0, 0, 0.03f); });
}

void EffectsManager::StopChopperRumble() {
    m_chopperNode = -1;
    coop::ForEachView([] { game::CInputMapManager::Get()->StopRumbleInterval(); });
}

void EffectsManager::Reset() {
    if (m_chopperNode >= 0) StopChopperRumble();
    m_effects.clear();
    m_emitters.clear();
    m_birds.Reset();
    m_flies.Reset();
    m_scene = nullptr;
    m_scorchProjection = m_bloodProjection = -1;
    for (Scorchmark& sm : m_scorch) sm = Scorchmark{};
    for (int& d : m_decals) d = -1;
    m_activeScorch = 0;
    m_ring = 199;
    m_shellMesh = -1;
    m_shells.clear();
    m_shellTick = m_shellSerial = 0;
}

// ---- CBloodpool / CBloodSplash

bool Bloodpool::Update(float dt) {
    if (!(0.0f <= time)) return false;
    if (time < 30.0f) time = time + dt;
    if (30.0f < time) time = 30.0f;
    return true;
}

namespace {
int sSplashes = 0;  // gp-0x6a44
}
int BloodSplash::Count() { return sSplashes; }
BloodSplash::BloodSplash(const Vec3& hit, const Vec3& dir, int bodyPart, bool kill,
                         std::function<Mat4()> objectWorld)
    : hit(hit), dir(dir), bodyPart(bodyPart), kill(kill), m_objectWorld(std::move(objectWorld)) {
    ++sSplashes;
}
BloodSplash::~BloodSplash() { --sSplashes; }
bool BloodSplash::Update(float dt) {
    time = time + dt;
    m_pending = true;
    return time < life;
}

void BloodSplash::PrepareRender() {
    if (!std::exchange(m_pending, false)) return;
    ZeroRandom* random = CRandomManager::Get()->GetEffectsRand();
    const int frame = m_frame++;
    if (kill) {
        const float size = random->GetRandFloat();
        if (frame < 9) {
            const float px = random->GetRandFloat();
            const float py = random->GetRandFloat();
            const float pz = random->GetRandFloat();
            struct Spray {
                float distance, spread, angle, forward, xShift, yBase, ySpread;
            };
            static constexpr Spray sprays[] = {
                {4.0f, 0.2f, 0, 1, -0.1f, 0, -0.1f},
                {1.5f, 0.2f, 0, -1, -0.1f, 0, -0.1f},
                {1.0f, 0.1f, 1.57f, 1, -0.1f, 0.1f, -0.45f},
                {1.0f, 0.1f, 4.71f, 1, -0.1f, 0.1f, -0.45f},
                {2.0f, 0.2f, 0.4f, 1, -0.1f, 0.1f, -0.45f},
                {2.0f, 0.2f, -0.4f, 1, -0.1f, 0.1f, -0.45f},
                {3.0f, 0.2f, 0, 1, -0.2f, -0.75f, -0.1f},
                {3.0f, 0.2f, 0, 1, -0.2f, -0.5f, -0.1f},
                {4.0f, 0.2f, 0, 1, -0.2f, -0.25f, -0.1f},
            };
            const Spray& s = sprays[frame];
            const Vec3 jitter{px * 0.2f + s.xShift, s.yBase + py * s.ySpread, pz * 0.2f - 0.1f};
            BloodSplat(hit, Norm(RotateBloodDirection(dir * s.forward, s.angle) + jitter),
                       s.distance, size * s.spread + 0.1f);
        }
    }
    if (DropDue()) {
        m_lastDrop = time;
        float size = random->GetRandFloat() * 0.15f + 0.1f;
        if (!kill) size *= random->GetRandFloat() * 0.15f + 0.2f;
        const Vec3 origin = m_objectWorld().Translation();
        const Vec3 direction = Norm({random->GetRandFloat() - 0.5f, -1.0f, random->GetRandFloat() - 0.5f});
        BloodSplat(origin, direction, 1.5f, size);
    }
}

void EffectsManager::CreateBloodpool(const Vec3& pos) {
    ZeroRandom* r = CRandomManager::Get()->GetEffectsRand();
    const float a = r->GetRandFloat();
    const float b = r->GetRandFloat();
    m_effects.push_back(std::make_unique<Bloodpool>(pos, a * 3.1415927f + a * 3.1415927f, b * 0.25f + 0.5f));
}

void EffectsManager::CreateBloodSplash(const Vec3& hit, const Vec3& dir, int bodyPart, bool kill,
                                       std::function<Mat4()> objectWorld) {
    if (!kill) {
        if (0.25f <= CRandomManager::Get()->GetEffectsRand()->GetRandFloat()) return;
        if (!(BloodSplash::Count() < 6)) return;  // AllowNonKillSpash
    } else if (!(BloodSplash::Count() < 11)) {  // AllowKillSpash
        return;
    }
    m_effects.push_back(std::make_unique<BloodSplash>(hit, dir, bodyPart, kill, std::move(objectWorld)));
}

bool EffectsManager::PaintStatic(uint32_t texture, const Mat4& projector, const Vec3& halfSize, float life) {
    if (!m_scene || life <= 0.0f) return false;
    int material = -1;
    if (texture == ScorchTexture()) material = m_scorchProjection;
    if (texture == BloodTexture()) material = m_bloodProjection;
    if (material < 0) return false;
    auto vertices = BuildProjection(projector, halfSize, 0.05f);
    if (vertices.empty()) return false;
    Add(std::make_unique<ProjectedMark>(material, std::move(vertices), life));
    return true;
}

// ---- scorch marks, shell cases

void EffectsManager::SetupObjects(scene::Scene* scene, const std::function<int(uint32_t)>& loadMesh) {
    m_scene = scene;
    // Setup: LoadMesh(null, CalcStrCRC("shell_case"), false) (0 when the level has none)
    m_shellMesh = loadMesh ? loadMesh(CalcStrCRC("shell_case")) : -1;
    // SetupScorchmarks 0x1815c8
    m_ring = 199;
    for (int& d : m_decals) d = -1;
    m_scorchProjection = m_bloodProjection = -1;
    if (!scene) return;
    m_scorchProjection = ProjectionMaterial(*scene, ScorchTexture());
    m_bloodProjection = ProjectionMaterial(*scene, BloodTexture());
    std::shared_ptr<scene::MeshGeometry> geo;
    std::shared_ptr<scene::MeshColours> col;
    for (int i = 0; i < 21; ++i) {
        // ZeroVideo vtable +0x74: the surface named CalcStrID("<base><1..3>")
        const int surface = ScorchmarkSurface(*scene, i);
        if (surface < 0) continue;
        // XBVideo::CreateMaterial {CalcStrID("Scorchmark"), 0x10a34 (+0x5c 0x34, class 0x0a, +0x5e 1), 1 surface}
        scene::MaterialDesc md;
        md.nameCrc = CalcStrID("Scorchmark");
        md.b5c = 0x34;
        md.type = 0x0a;
        md.b5e = 0x01;
        md.surfaceCount = 1;
        scene::SceneMaterial sm;
        sm.m = scene::CreateMaterial(md);
        sm.surfaces[0] = surface;
        sm.surfaceCount = 1;
        const int material = scene->AddMaterial(sm);
        if (!geo) {
            // the descriptor's fan (0 1 2, 0 2 3); RenderXBoxMesh's colours on the PS2 scale (c << 7) / 0xff
            geo = std::make_shared<scene::MeshGeometry>();
            col = std::make_shared<scene::MeshColours>();
            const float p[4][3] = {{0, 0.08f, -0.08f}, {0, 0.08f, 0.08f}, {0, -0.08f, 0.08f}, {0, -0.08f, -0.08f}};
            const float uv[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
            const uint32_t c = (0x50u << 7) / 0xffu, a = (0xb0u << 7) / 0xffu;
            for (int v = 0; v < 4; ++v) {
                render::MeshVertex mv;
                mv.pos[0] = p[v][0], mv.pos[1] = p[v][1], mv.pos[2] = p[v][2];
                mv.normal[0] = 1.0f;
                mv.uv[0] = uv[v][0], mv.uv[1] = uv[v][1];
                mv.flags = render::kVertexUniformColour;
                geo->vertices.push_back(mv);
                col->rgba.push_back(c | c << 8 | c << 16 | a << 24);
            }
            geo->indices = {0, 1, 2, 0, 2, 3};
            geo->runs.push_back({0, 6, true});
        }
        scene::Primitive prim;
        prim.kind = scene::PrimitiveKind::Static;
        prim.geometry = geo;
        prim.colours = col;
        prim.material = material;
        prim.descFlags = 0x114u;
        prim.lighting = 0;
        scene::Mesh mesh;
        mesh.prims.push_back(prim);
        scene->meshes.push_back(std::move(mesh));
        scene::Node node;
        node.mesh = int(scene->meshes.size()) - 1;
        node.nameCrc = CalcStrID("Scorch");
        scene->nodes.push_back(node);
        m_decals[i] = int(scene->nodes.size()) - 1;
    }
    int decals = 0;
    for (int d : m_decals) decals += d >= 0;
    MMI::BootLog("CEffectsManager::Setup: shell_case %s, %d of 21 scorch decals", m_shellMesh >= 0 ? "found" : "missing", decals);
}

void EffectsManager::CreateScorchMark(int node, const Vec3& hit, const Vec3& normal, int material) {
    ZeroRandom* rnd = CRandomManager::Get()->GetEffectsRand();
    const int pick = int(uint32_t(rnd->GetRandFloat() * 2.9f));
    const int group = ScorchmarkGroup(material);
    if (group < 0) return;
    const int decal = m_decals[size_t(pick + group)];
    if (decal < 0) return;
    m_ring = m_ring == 199 ? 0 : m_ring + 1;
    Scorchmark& sm = m_scorch[size_t(m_ring)];
    sm.active = true;
    // both builds set the fading flag (a 5 s fade); "Lasting bullet holes" (fsw.ini [extras]) leaves it clear, the
    // slot's own non-fading state (full alpha until the ring reuses the slot)
    sm.fading = !game::Options().lastingBulletHoles;
    sm.node = node;
    sm.decal = decal;
    sm.time = 5.0f;
    sm.which = node >= 0 ? render::newThing() : 0;
    // a random direction r; d = normalize(r - n); t = d without its normal part; c = n x normalize(t), made
    // orthogonal to the normalised n again; rows n, c x n, c, hit
    const float rx = rnd->GetRandFloat(), ry = rnd->GetRandFloat(), rz = rnd->GetRandFloat();
    const Vec3 r = Norm(Vec3{rx, ry, rz});
    const Vec3 d = Norm(Sub(r, normal));
    const float dn = d.x * normal.x + d.y * normal.y + d.z * normal.z;
    const Vec3 t = Norm(Sub(d, Vec3{normal.x * dn, normal.y * dn, normal.z * dn}));
    Vec3 c{normal.y * t.z - normal.z * t.y, normal.z * t.x - normal.x * t.z, normal.x * t.y - normal.y * t.x};
    const Vec3 n = Norm(normal);
    const float cn = c.x * n.x + c.y * n.y + c.z * n.z;
    c = Norm(Sub(c, Vec3{n.x * cn, n.y * cn, n.z * cn}));
    const Vec3 b{c.y * n.z - c.z * n.y, c.z * n.x - c.x * n.z, c.x * n.y - c.y * n.x};
    Mat4 m;
    SetRow(&m, 0, n, 0.0f);
    SetRow(&m, 1, b, 0.0f);
    SetRow(&m, 2, c, 0.0f);
    SetRow(&m, 3, hit, 1.0f);
    if (node >= 0 && m_scene && size_t(node) < m_scene->nodes.size()) m = scene::Mul(m, Inverse4(m_scene->World(node)));
    sm.matrix = m;
}

bool EffectsManager::CreateShell(const Vec3& pos, const Vec3& dir, const Vec3& vel, float speed) {
    if (m_shellMesh < 0) return false;
    m_shells.push_back(std::make_unique<ShellCase>(pos, dir, vel, speed));
    m_shells.back()->rayPhase = uint8_t(m_shellSerial++ & 3);
    return true;
}

void EffectsManager::Update(float dt, const Mat4& camera, const Mat4* secondView) {
    m_birds.Update(dt, camera);
    m_flies.SetCamera(camera.Translation());
    for (size_t i = 0; i < m_effects.size();) {
        if (!m_effects[i]->Update(dt)) m_effects.erase(m_effects.begin() + long(i));
        else ++i;
    }
    for (size_t i = 0; i < m_emitters.size();) {
        if (!m_emitters[i]->Update(dt, camera)) m_emitters.erase(m_emitters.begin() + long(i));
        else ++i;
    }
    m_flies.Update(dt, *this);
    // The oldest count - 75 shell cases age using the scaled simulation step.
    const float sdt = dt * game::CPhysicsManager::TimeScale();
    int excess = int(m_shells.size()) - 0x4b;
    ++m_shellTick;
    for (size_t i = 0; i < m_shells.size();) {
        const bool keep = m_shells[i]->Update(sdt, 0 < excess, ((m_shellTick + m_shells[i]->rayPhase) & 3) == 0);
        --excess;
        if (!keep) m_shells.erase(m_shells.begin() + long(i));
        else ++i;
    }
    // the 200 scorch slots
    m_activeScorch = 0;
    for (Scorchmark& sm : m_scorch) {
        sm.Update(dt);
        if (sm.active && !sm.fading) ++m_activeScorch;
    }
    // 0x1801a8 / 0x1801c8. A shared scene has a separate camera and pad for each local view.
    if (m_chopperNode >= 0 && m_scene && size_t(m_chopperNode) < m_scene->nodes.size()) {
        const Vec3 pos = m_scene->World(m_chopperNode).Translation();
        coop::ForEachView([&] {
            const auto& view = secondView && coop::Index() == 1 ? *secondView : camera;
            const Vec3 d = view.Translation() - pos;
            const float distance = std::sqrt(Dot(d, d));
            const float strength = distance < 80.0f ? (1.0f - distance / 80.0f) * 0.5f : 0.0f;
            game::CInputMapManager::Get()->AdjustRumbleIntervalStrength(strength, strength);
        });
    }
}

void EffectsManager::RenderBuffered(scene::Scene& scene, const Mat4& camera) {
    m_birds.SetVideoCamera(camera);
    m_listener = camera.Translation();
    for (const auto& e : m_emitters) {
        e->Render(scene, camera, [&scene](const Vec3& centre, const Vec3& halfExtent) {
            return scene.AxisAlignedBoxVisible(centre, halfExtent);
        });
    }
    if (!scene.Drawing() && scene::undrawnUpkeep && !assettrace::Enabled()) return;
    // the scorch marks: ZeroVideo +0x127 = (fading ? time / 5 : 1) x 255 (the RGB bytes as they are: white), the
    // decal's RenderDynamic(matrix, 0); on an object only while it is neither hidden nor culled, x its world matrix
    for (const Scorchmark& sm : m_scorch) {
        if (!sm.active || sm.decal < 0) continue;
        const float f = sm.fading ? sm.time / 5.0f : 1.0f;
        const uint32_t colour = uint32_t(uint8_t(int(f * 255.0f))) << 24 | 0x00ffffffu;
        if (sm.node < 0) {
            scene.SubmitDynamic(sm.decal, sm.matrix, colour, 0);
        } else if (size_t(sm.node) < scene.nodes.size() && (scene.nodes[size_t(sm.node)].flags & (2 | 9)) == 0) {
            scene.SubmitDynamic(sm.decal, scene::Mul(sm.matrix, scene.World(sm.node)), colour, 0, sm.which);
        }
    }
    // the shell cases (CShellCase::Render): alpha min(life, 1) x 255, the shell mesh's RenderDynamic(matrix, 0)
    if (m_shellMesh >= 0)
        for (const auto& s : m_shells)
            scene.SubmitDynamic(m_shellMesh, s->matrix, uint32_t(s->Alpha()) << 24 | 0x00ffffffu, 0, s->which);
}

bool EffectsManager::ReadsPoses() const {
    return std::any_of(m_effects.begin(), m_effects.end(), [](const auto& e) { return e->ReadsPose(); });
}

void EffectsManager::Render(scene::Scene& scene, render::DisplayList& list, scene::RenderStats* st) {
    if (scene.Drawing()) m_birds.DrawShadows(scene, list, st);
    for (size_t i = 0; i < m_effects.size(); ++i) {
        // Preparing a blood splash can append projectors to the end of this list.
        Effect* effect = m_effects[i].get();
        if (scene.Drawing() || !scene::undrawnUpkeep || !effect->PreparesPicture()) effect->PrepareRender();
        if (scene.Drawing()) effect->Render(scene, list, st);
    }
    // CFly::RenderAll: UpdateSound, then (FSW.dll only, the "Visible flies" PC extra) the flies themselves
    m_flies.UpdateSound(m_listener);
    if (scene.Drawing() && game::Options().visibleFlies) m_flies.Render(scene, list, st);
}

bool EffectsManager::FireGun(const Vec3& from, const Vec3& to, bool tracers, uint32_t item, const Vec3* muzzle, const Vec3* ahead) {
    if (tracers && CRandomManager::Get()->GetEffectsRand()->GetRandFloat() < 0.3f)
        m_effects.push_back(std::make_unique<BulletStreak>(from, to));
    if (Len(Sub(to, from)) < 0.01f) return false;
    m_birds.Notify(BirdDisturbance::Gunfire, from);
    const Vec3 x = Norm(Sub(to, from));
    const Vec3 z = Norm(scene::Cross(x, Vec3{0.0f, 1.0f, 0.0f}));
    const Vec3 y = scene::Cross(z, x);
    Mat4 m;
    SetRow(&m, 0, x, 0.0f);
    SetRow(&m, 1, y, 0.0f);
    SetRow(&m, 2, z, 0.0f);
    SetRow(&m, 3, from, 1.0f);
    // the weapon's muzzle effect (TItem CRCs; slot +0x30 is muzzle_flash_saw, +0x40 muzzle_flash_bmp, +0x58
    // muzzle_flash_saw)
    uint32_t fx = 0;
    switch (item) {
    case 0x8dea7abau: case 0xab99537cu: case 0xe4e3865eu: fx = m_names[12]; break;
    case 0x742eded2u: fx = m_names[6]; break;
    case 0x3d5c0e39u: case 0x215dff0fu /* AK47 */: case 0x2b2b4a49u /* M4 */: case 0x124b3899u /* crewserve */:
    case 0x69f06a2cu: case 0x44ee7983u: case 0xcc84ca49u: case 0xbdf93bb2u: case 0xc6cf8dc3u:
    case 0xe1ff9411u /* RPK74 */: case 0xedc58ae7u: case 0xf361875du: fx = m_names[2]; break;
    default: break;
    }
    if (muzzle) {
        // (only the flash is somewhere else)
        const Vec3 front = Norm(*ahead), side = Norm(scene::Cross(front, Vec3{0.0f, 1.0f, 0.0f}));
        SetRow(&m, 0, front, 0.0f);
        SetRow(&m, 1, scene::Cross(side, front), 0.0f);
        SetRow(&m, 2, side, 0.0f);
        SetRow(&m, 3, *muzzle, 1.0f);
    } else if (visible && !visible(from, kUnitSphereRadius)) fx = 0;
    if (fx) {
        auto e = ParticleManager::Get()->CreateEffect(fx, m);
        if (e) {
            e->EnableOptimization(true);
            e->EnableWinds(0.0f);
        }
    }
    // Outside the lessons (CSettings +0x1008 < 0), a shot fired more than 2 m from the active camera
    // (GetWorldMatrix(GetActiveCamID())) whose segment passes within 6 m of it (CBulletManager::BulletSphereHit
    // 0x1799e0) plays the fly-by 0xd230488d, one time in three (an effects random below 0x55555555).
    if (CSettings::Get()->missionIndex < 0) {
        auto* cameras = game::CCameraManager::Get();
        const game::CCamera* cam = cameras->GetCamera(cameras->Active());
        if (!cam) cam = cameras->GetCamera(0);  // RemapCamID -1 -> 0
        if (cam) {
            const Vec3 c = cam->GetWorldMatrix().Translation();
            const Vec3 d = Sub(from, c);
            const float d2 = Dot(d, d);
            if (2.0f < d2 * (1.0f / std::sqrt(d2)) && BulletSphereHit(from, to, 6.0f, c) &&
                CRandomManager::Get()->GetEffectsRand()->GetRand() < 0x55555555u)
                CSoundEngine::Get()->Play(0xd230488du, -1.0f, true);
        }
    }
    return true;
}

// CBulletManager::BulletSphereHit 0x1799e0 (no hit point wanted): the segment's closest point to `centre` within
// `radius` (an end past the segment: the far end; behind the start: the start)
bool EffectsManager::BulletSphereHit(const Vec3& from, const Vec3& to, float radius, const Vec3& centre) {
    Vec3 d = Sub(centre, from);
    const Vec3 s = Sub(to, from);
    const float t = Dot(s, d);
    if (0.0f < t) {
        const float l2 = Dot(s, s);
        if (l2 <= t) d = Sub(d, s);
        else {
            const float k = t * (1.0f / l2);
            d = Sub(d, Vec3{s.x * k, s.y * k, s.z * k});
        }
    }
    return Dot(d, d) < radius * radius;
}

void EffectsManager::BulletHit(const Vec3& from, const Vec3& hit, uint32_t item, bool hitObject,
                               std::function<Mat4()> objectWorld, const Vec3& normal, int material, bool havokBody,
                               int scorchNode, int bodyPart, bool kill) {
    if (!hitObject) return;
    if (Len(Sub(from, hit)) < 0.01f) return;
    m_birds.Notify(BirdDisturbance::Impact, hit);
    const Vec3 x = Norm(Sub(from, hit));
    // row 1 = up as given (not made orthogonal), row 2 = x * up
    const Vec3 up{0.0f, 1.0f, 0.0f};
    const Vec3 z{x.y * 0.0f - x.z * 1.0f, x.z * 0.0f - x.x * 0.0f, x.x * 1.0f - x.y * 0.0f};
    Mat4 m;
    SetRow(&m, 0, x, 0.0f);
    SetRow(&m, 1, up, 0.0f);
    SetRow(&m, 2, z, 0.0f);
    SetRow(&m, 3, hit, 1.0f);
    // BulletHit 0x180df8 plays its impact on a temporary 3D source at the hit.
    const auto playImpact = [&hit](uint32_t cue) {
        auto* engine = CSoundEngine::Get();
        if (cue && engine->IsSetUp() && engine->CheckCueExistance(cue)) engine->PlayControlledAt(cue, -1.0f, hit);
    };
    if (material == 0xf) {
        playImpact(bodyPart == 0 ? 0xd987a924u : 0x2ed160beu);
        // flesh: CreateBloodSplash(hit,
        // normalize(hit - shooter), ...), then bullet_hit_flesh on the hit object, its local matrix the hit's
        // rotation at the object's origin (the translation row is (0, 0, 0, 1)), winds off
        CreateBloodSplash(hit, Norm(Sub(hit, from)), bodyPart, kill, objectWorld);
        SetRow(&m, 3, Vec3{0.0f, 0.0f, 0.0f}, 1.0f);
        if (m_names[21] && objectWorld) {
            auto e = ParticleManager::Get()->CreateEffect(m_names[21], objectWorld, m);
            if (e) e->EnableWinds(0.0f);
        }
        return;
    }
    uint32_t fx = 0;
    const char* sound = nullptr;
    uint32_t soundCue = 0;
    switch (material) {
    case 0: case 4: fx = m_names[13], sound = "weapons::wpn_bullet_hits_gravel"; break;  // bullet_hit_cement
    case 1: fx = m_names[14], sound = "weapons::wpn_bullet_hits_metal"; break;           // bullet_hit_metal
    case 2: case 3: fx = m_names[14], sound = "weapons::wpn_bullet_hits_metal_hollow"; break;
    case 5: fx = m_names[18], sound = "weapons::wpn_bullet_hits_gravel"; break;          // bullet_hit_cement_dark
    case 6: fx = m_names[19], sound = "weapons::wpn_bullet_hits_gravel"; break;          // bullet_hit_concrete_red
    case 7: fx = m_names[20], sound = "weapons::wpn_bullet_hits_gravel"; break;          // bullet_hit_concrete_yellow
    case 8: case 9: fx = m_names[15], sound = "weapons::wpn_bullet_hits_wood"; break;    // bullet_hit_wood
    case 10: fx = m_names[17], sound = "weapons::wpn_bullet_hits_tile"; break;           // bullet_hit_stone
    case 0xc: fx = m_names[16], soundCue = 0x3b0e9c02u; break;                           // bullet_hit_gravel
    case 0xd: fx = m_names[18], soundCue = 0x3b0e9c02u; break;                           // bullet_hit_cement_dark
    default: break;                                                                       // 0xb: none
    }
    if (sound) soundCue = CalcStrID(sound);
    if (item == 0xf361875du) fx = m_names[22], soundCue = 0x3b0e9c02u;  // the chopper's gun: bullet_hit_chopper
    if (visible && !visible(hit, kUnitSphereRadius)) fx = 0;
    if (fx) {
        auto e = ParticleManager::Get()->CreateEffect(fx, m);
        if (e) e->EnableOptimization(true);
    }
    playImpact(soundCue);
    // CreateScorchMark(GetOrderedObject(...), hit, normal, material) when the hit was no Havok body
    if (!havokBody) CreateScorchMark(scorchNode, hit, normal, material);
}

void EffectsManager::HavokCollisionHit(uint32_t cue, const Vec3& pos, float velocity, float mass) {
    // dev only: FSW_DEV_IMPACTS=1 logs each call
    static const bool trace = [] { const char* e = fsw::DevSwitch("FSW_DEV_IMPACTS"); return e && *e == '1'; }();
    if (trace)
        MMI::BootLog("impact: cue 0x%08x at %.2f %.2f %.2f speed %.2f mass %.1f", cue, double(pos.x), double(pos.y),
                     double(pos.z), double(velocity), double(mass));
    auto* engine = CSoundEngine::Get();
    if (engine->IsSetUp() && engine->GetSourceLoad() < 0.75f) {
        // GetTemp3DSource(pos) + CSoundSource::PlayControlled(cue, -1, true)
        if (auto c = engine->PlayControlledAt(cue, -1.0f, pos)) {
            float force = mass < 500.0f ? std::fabs(velocity) * 0.2f
                                        : std::fabs(velocity) * 0.1f * std::max(mass / 500.0f, 1.0f);
            force = std::clamp(force, 0.0f, 1.0f);
            c->SetParameter("force", force);
        }
    }
    const float speed = std::fabs(velocity);
    uint32_t fx;
    if (speed < 2.0f) fx = 250.0f <= mass ? m_names[29] : m_names[28];
    else if (speed < 6.0f) fx = mass < 250.0f ? m_names[28] : m_names[30];
    else fx = mass < 250.0f ? m_names[29] : m_names[31];
    if (fx) {
        Mat4 m;
        SetRow(&m, 3, pos, 1.0f);
        if (auto e = ParticleManager::Get()->CreateEffect(fx, m)) e->EnableOptimization(true);
    }
    if (100.0f < mass && 2.0f < speed) {
        // the camera manager's current camera (+0x30: its position)
        const float d = std::min(Len(Sub(pos, m_listener)), 50.0f);
        const float f = 0.5f - d / 100.0f;
        if (0.0f < f) game::CInputMapManager::Get()->StartLinearFallofRumble(f * 0.1f, 1.0f, f, 0.3f);
    }
}

bool EffectsManager::CreateExplosion(const Vec3& pos, int type, uint32_t flags, const Vec3& dir, uint32_t particles,
                                     uint32_t sound) {
    auto x = std::make_unique<Explosion>(pos);
    x->type = type;
    x->dir = dir;
    x->b41 = true;
    x->b40 = true;
    const uint32_t m67Sound = CalcStrCRC("Weapons::wpn_m67_grenade_expl");
    switch (type) {
    case 0: case 1:
        x->flags = flags, x->radius = 9.0f, x->particles = GrenadeEffect(type == 0 ? 0 : 1), x->scorch = true;
        x->sound = m67Sound, x->windScale = 2.0f, x->f48 = 4.0f, x->f54 = 1.0f, x->f58 = 5.0f, x->b40 = true;
        x->f4c = 1.0f, x->f50 = 1.0f, x->b41 = false;
        break;
    case 2: case 3: {
        // (the table index tests type == 0, so both take m67_explosion_air)
        x->flags = flags, x->radius = 9.0f, x->particles = GrenadeEffect(1), x->scorch = true;
        x->sound = m67Sound, x->windScale = 2.0f, x->f48 = 4.0f, x->f58 = 5.0f, x->f4c = 1.0f, x->f50 = 5.0f;
        x->f54 = 1.0f, x->b40 = false;
        const Vec3 n = Norm(dir);
        x->pos = {x->pos.x - n.x * 0.05f, x->pos.y - n.y * 0.05f, x->pos.z - n.z * 0.05f};
        x->b41 = false;
        break;
    }
    case 4: case 5:
        x->flags = flags, x->radius = 10.0f;
        x->particles = type == 4 ? CalcStrCRC("tank_building_explosion") : CalcStrCRC("Mortar_explosion_ground");
        x->scorch = true, x->sound = m67Sound, x->windScale = type == 4 ? 3.0f : 4.0f, x->f48 = 4.5f, x->f50 = 2.0f;
        x->f54 = 1.0f, x->f58 = 20.0f, x->b41 = true, x->f4c = 1.0f, x->b40 = false;
        break;
    case 6: case 7:
        x->radius = 10.0f, x->flags = flags, x->particles = RPGEffect(type == 6 ? 0 : 1), x->scorch = true;
        x->sound = m67Sound, x->windScale = 4.0f, x->f48 = 4.5f, x->f4c = 1.0f, x->f50 = 2.0f, x->f54 = 1.5f;
        x->f58 = 20.0f, x->b40 = false, x->b41 = false;
        break;
    case 9:
        x->radius = 10.0f, x->flags = flags, x->f48 = 6.0f, x->f50 = 2.0f, x->f54 = 1.0f, x->b41 = true;
        x->particles = 0, x->scorch = false, x->sound = 0, x->windScale = 0.0f, x->f4c = 1.0f, x->f58 = 0.0f;
        break;
    default: return false;
    }
    if (sound) x->sound = sound;
    if (particles) x->particles = particles;
    if (!x->particles) x->flags &= ~1u;
    if (!x->scorch) x->flags &= ~4u;
    script::CScriptManager::Get()->NotifyExplosion(x->pos, x->radius, x->type);
    // The dynamic light uses the original position for every type but 9.
    if (type != 9) {
        static const float kColour[4] = {1.5f, 1.0f, 0.3f, 1.0f};
        game::CSceneManager::Get()->CreateDynamicLight(kColour, pos, 5.0f, 1.0f);
    }
    m_birds.Notify(BirdDisturbance::Explosion, pos);
    m_effects.push_back(std::move(x));
    return true;
}

}  // namespace fsw::effects
