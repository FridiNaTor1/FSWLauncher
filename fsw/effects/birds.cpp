#include "effects/birds.h"

#include "scene/det_math.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>

#include "game/ai.h"
#include "game/objects.h"
#include "game/physics.h"
#include "game/scene_manager.h"
#include "interface/crc.h"
#include "managers/random_manager.h"
#include "mmi/trig.h"
#include "sound/sound_engine.h"

namespace fsw::effects {
namespace {

using scene::Mat4;
using scene::Vec3;

ZeroRandom& Random() { return *CRandomManager::Get()->GetEffectsRand(); }

enum Clip {
    Look, Feed, Breath, Fidget, Walk, Hop, Takeoff, Rise, Straight, Soar,
    Agitated, ClipCount
};
enum class Motion { Start, Ground, Takeoff, Flight, Walk, Transition, Knocked, Falling };
enum Species { Buzzard, Raven, Chicken };

struct BirdSpec {
    const char* model;
    size_t first, last;
    float threatMin, threatRange, shadowSize;
    std::array<const char*, ClipCount> clips;
};
constexpr BirdSpec kSpecies[] = {
    {"ch_buzzard_01", 0, 8, 15.0f, 5.0f, 2.0f,
     {"look_loop", "peck_loop", "breath_loop", "wing_flap_loop", "walk", nullptr,
      "take_off", "fly_up", "fly_straight", "soar", nullptr}},
    {"ch_raven_01", 8, 32, 10.0f, 5.0f, 1.2f,
     {"look_loop", "feed_loop", "high_breath_loop", "fidget_loop", "walk", "hop",
      "take_off", "rise", "fly_straight", "soar", nullptr}},
    {"ch_chicken_01", 32, 64, 4.0f, 4.0f, 1.1f,
     {"look_loop", "feed_loop", "breath_loop", "scratch_loop", "walk", "run",
      nullptr, nullptr, nullptr, nullptr, "run"}},
};

struct Emitter {
    Mat4 transform;
    Vec3 extents;
    std::vector<size_t> birds;
    float interval = 0, timer = 0, undisturbed = 0;
    unsigned species = 0;
    bool fixed = false, hidden = false;
    std::array<std::optional<Vec3>, 3> events;
};

struct Shadow {
    Vec3 position;
    float scale, opacity;
    uint32_t which;  // the bird's
};

Mat4 RotationY(float angle, const Vec3& position = {}) {
    float s, c;
    MMI::Vu0SinCos(angle, &s, &c);
    Mat4 m;
    m.m[0][0] = c;
    m.m[0][2] = -s;
    m.m[2][0] = s;
    m.m[2][2] = c;
    m.m[3][0] = position.x;
    m.m[3][1] = position.y;
    m.m[3][2] = position.z;
    return m;
}

bool Outside(const Vec3& pos, const Vec3& extents, float margin) {
    return std::abs(pos.x) > extents.x + margin || std::abs(pos.z) > extents.z + margin;
}

float GroundHeight(const Vec3& pos, float previous) {
    Vec3 hit;
    uint32_t material = 0;
    const Vec3 height{0, 1, 0};
    if (game::CHavokUtils::CastRay(pos - height, pos + height, &material, &hit, nullptr, nullptr, 3))
        return hit.y;
    return previous;
}

struct Bird {
    game::CAnimObject model;
    std::array<const scene::Animation*, ClipCount> clips{};
    const scene::Animation* current = nullptr;
    const scene::Animation* queued = nullptr;
    const BirdSpec* spec = nullptr;
    Motion motion = Motion::Start, after = Motion::Start;
    Vec3 position, target, root, rootDelta;
    Mat4 fallStart;
    unsigned id = 0;
    uint32_t which = 0;  // (the port: DisplayList::recordMoving)
    int avoid = 0;
    float heading = 0, age = 0, animTime = 0, life = 0, voice = 0;
    float alarm = 0, alertRadius = 0, ground = 0, groundTarget = 0;
    bool alive = false, loop = false, nextLoop = false, clipStart = false, hidden = false, culled = false;

    void Reset();
    bool Spawn(game::ZeroWorld& world, Species species, const Vec3& pos, unsigned serial);
    void Start(const scene::Animation* animation, bool repeat);
    void Queue(const scene::Animation* animation, bool repeat);
    bool Threat(const Emitter& emitter, const std::vector<game::CAISoldier*>& actors, unsigned frame);
    void Animate(float dt, bool onGround);
    bool Update(float dt, const Emitter& emitter, const std::array<Bird, 64>& pool,
                const std::vector<game::CAISoldier*>& actors, const Mat4& camera, unsigned frame);
};

void Bird::Reset() {
    current = queued = nullptr;
    motion = after = Motion::Start;
    heading = age = animTime = alarm = ground = groundTarget = 0;
    root = rootDelta = {};
    avoid = 0;
    alive = loop = nextLoop = clipStart = hidden = culled = false;
    life = Random().GetRandFloat() * 60.0f + 45.0f;
    voice = Random().GetRandFloat() * 10.0f + 10.0f;
}

void Bird::Start(const scene::Animation* animation, bool repeat) {
    if (current == animation && loop == repeat) return;
    current = animation;
    loop = repeat;
    clipStart = true;
    queued = nullptr;
    age = animTime = 0.0f;
}

void Bird::Queue(const scene::Animation* animation, bool repeat) {
    if (!current) {
        Start(animation, repeat);
    } else {
        queued = animation;
        nextLoop = repeat;
        loop = false;
    }
}

bool Bird::Spawn(game::ZeroWorld& world, Species species, const Vec3& pos, unsigned serial) {
    spec = &kSpecies[species];
    if (model.node < 0) {
        const uint32_t name = CalcStrCRC(spec->model);
        if (world.Template(name) < 0 || !game::GetAnimationSet(name)) return false;
        if (!model.InitInstance(world, name, name, 0)) return false;
        game::CSceneManager::Get()->AddSceneObject(world, model.node, 4);
        for (size_t i = 0; i < clips.size(); ++i) {
            if (!spec->clips[i]) continue;
            const int index = model.set->Find(CalcLowerCRC(spec->clips[i]));
            if (index >= 0) clips[i] = &model.set->anims[size_t(index)];
        }
        if (species == Chicken) clips[Agitated] = clips[Hop];
    } else {
        game::CSceneManager::Get()->SetActive(world, model.node, true);
        world.Scene().Forget(model.node);  // (it was another bird's)
    }
    Reset();
    position = pos;
    heading = Random().GetRandFloat() * 6.28f;
    id = serial;
    which = render::newThing();
    alertRadius = Random().GetRandFloat() * spec->threatRange + spec->threatMin;
    voice = Random().GetRandFloat() * 10.0f + 10.0f;
    ground = groundTarget = pos.y;
    if (const scene::Animation* look = clips[Look]; look && !look->tracks.empty())
        root = scene::TrackPosition(look->tracks.front(), 0.0f);
    world.SetLocal(model.node, RotationY(heading, pos));
    alive = true;
    return true;
}

bool Bird::Threat(const Emitter& emitter, const std::vector<game::CAISoldier*>& actors, unsigned frame) {
    const auto& explosion = emitter.events[size_t(BirdDisturbance::Explosion)];
    const auto& impact = emitter.events[size_t(BirdDisturbance::Impact)];
    const auto& gunfire = emitter.events[size_t(BirdDisturbance::Gunfire)];
    bool immediate = explosion.has_value();
    std::optional<Vec3> nearby;
    if (explosion) {
        nearby = *explosion;
        const Vec3 d = *explosion - position;
        if (!clips[Takeoff] && scene::Dot(d, d) < 64.0f) {
            target = *explosion;
            after = Motion::Start;
            motion = Motion::Knocked;
            loop = false;
            return true;
        }
    } else if (gunfire) {
        const Vec3 d = *gunfire - position;
        if (scene::Dot(d, d) < 625.0f) nearby = *gunfire;
    } else if (impact) {
        const Vec3 d = *impact - position;
        if (scene::Dot(d, d) < 225.0f) nearby = *impact;
    }
    if (!nearby && (id & 3) == (frame & 3)) {
        for (const game::CAISoldier* actor : actors) {
            // HandleThreats 0x2aef00: shown (+0x64 bit 1) and not out (slot 34 IsOut 0x49ee50: IsDead or IsKOd)
            if (!(actor->actorFlags & 2) || actor->IsDeadOrKnockedOut()) continue;
            const Vec3 p = actor->GetFeetPos();  // slot 12 (+0x60 / +0x64)
            const Vec3 d = p - position;
            const float d2 = scene::Dot(d, d);
            const float reach = actor->human && actor->human->node >= 0 &&
                                        !(actor->human->world->NodeAt(actor->human->node).flags & 0xffff)
                                    ? alertRadius : alertRadius * 0.25f;
            if (d2 < reach * reach) nearby = p;
            if (d2 < 3.0f) {
                nearby = p;
                immediate = true;
                break;
            }
        }
    }
    if (!nearby) return false;

    target = *nearby;
    const float delay = Random().GetRandFloat();
    alarm = immediate ? delay + delay + 6.0f : delay + 2.0f;
    if (clips[Takeoff]) {
        if (immediate) {
            motion = Motion::Takeoff;
            voice *= 0.2f;
            Start(clips[Takeoff], false);
        } else {
            motion = Motion::Transition;
            after = Motion::Takeoff;
            voice *= 0.4f;
            Queue(clips[Takeoff], false);
        }
        return true;
    }
    if (motion != Motion::Ground) return false;
    motion = Motion::Walk;
    Start(clips[Agitated], false);
    return true;
}

void Bird::Animate(float dt, bool onGround) {
    if (!current) return;
    const float phase = current->duration > 0.0f ? animTime / current->duration : 0.0f;
    const Vec3 previous = root;
    const size_t count = std::min(model.pose.size(), current->tracks.size());
    for (size_t i = 0; i < count; ++i) {
        const auto& track = current->tracks[i];
        model.pose[i] = {scene::TrackPosition(track, phase), scene::TrackRotation(track, phase)};
    }
    if (count) root = model.pose.front().pos;
    if (!clipStart && animTime != 0.0f) rootDelta = root - previous;
    clipStart = false;
    if (motion != Motion::Falling) {
        const Mat4 rotation = RotationY(heading);
        position = position + scene::TransformVector(rootDelta, rotation);
        if (onGround) position.y = ground + root.y;
        model.world->SetLocal(model.node, RotationY(heading, position));
    }
    model.ApplyPose(*model.world);
    animTime += dt;
}

bool Bird::Update(float dt, const Emitter& emitter, const std::array<Bird, 64>& pool,
                  const std::vector<game::CAISoldier*>& actors, const Mat4& camera, unsigned frame) {
    const bool groundBird = !clips[Rise];
    if (groundBird) dt *= 1.0f - float(id & 7) * 0.015f;
    voice -= dt;
    if (voice < 0 && motion != Motion::Knocked && motion != Motion::Falling) {
        if (Birds::CanVocalize()) {
            const char* cue = !groundBird ? "Ambient::amb_crow"
                : current == clips[Agitated] ? "Ambient::amb_chicken_agitated" : "Ambient::amb_chicken";
            CSoundEngine::Get()->PlayControlledAt(CalcStrCRC(cue), -1.0f, position);
        }
        voice = Random().GetRandFloat() * 10.0f + 10.0f;
        if (motion == Motion::Takeoff) voice *= 0.3f;
    }
    if (current && current->duration > 0 && animTime > current->duration) {
        if (loop) {
            animTime = scene::det::Fmod(animTime, current->duration);
            clipStart = true;
        } else {
            if (after != Motion::Start && after != motion) {
                motion = after;
                age = animTime = 0;
                after = Motion::Start;
            }
            if (queued) {
                current = queued;
                queued = nullptr;
                loop = nextLoop;
                animTime = 0;
                clipStart = true;
            }
        }
    }

    const bool onGround = !emitter.fixed && (motion == Motion::Ground || motion == Motion::Walk);
    if (onGround) {
        if ((id & 31) == (frame & 31)) groundTarget = GroundHeight(position, groundTarget);
        const float limit = dt * 0.05f;
        ground += std::clamp(groundTarget - ground, -limit, limit);
    }
    alarm = std::max(0.0f, alarm - dt);
    life -= dt;

    const Vec3 offset = position - emitter.transform.Translation();
    const Vec3 cameraDelta = position - camera.Translation();
    const bool scheduled = unsigned(int(age * 0.5f)) % 8 == (id & 7);
    const float turnSign = float(id & 2) - 1.0f;
    switch (motion) {
    case Motion::Start:
        motion = Motion::Ground;
        Start(clips[Look], true);
        break;
    case Motion::Ground:
        if (Threat(emitter, actors, frame) || motion == Motion::Knocked) break;
        if (emitter.fixed || age < Random().GetRandFloat() * 20.0f + 3.0f) {
            after = Motion::Start;
            Queue(clips[Random().GetRand() & 3], false);
            if (emitter.fixed && current == clips[Fidget] && current && current->duration > 0) {
                float a, b, ignored;
                MMI::Vu0SinCos(animTime / current->duration * 3.14f, &a, &ignored);
                MMI::Vu0SinCos(age * 0.3f, &b, &ignored);
                heading = a * 1.25f * b * dt;
            }
        } else {
            after = Motion::Walk;
            Queue(clips[Walk], true);
        }
        if (clips[Takeoff] && life < 0) {
            motion = Motion::Transition;
            after = Motion::Takeoff;
            Queue(clips[Takeoff], false);
        }
        if ((hidden || culled) && scheduled &&
            (scene::Dot(cameraDelta, camera.Row(0)) < -15.0f || scene::Dot(cameraDelta, cameraDelta) > 900.0f))
            return false;
        break;
    case Motion::Walk: {
        if (Threat(emitter, actors, frame) && (!groundBird || motion == Motion::Knocked)) break;
        if (!groundBird || alarm <= 0) {
            if (Random().GetRandFloat() * 100.0f + 5.0f <= age) {
                Start(clips[Fidget], false);
                after = Motion::Ground;
                motion = Motion::Transition;
                break;
            }
        }
        if (groundBird && alarm > 0) Start(clips[Agitated], true);
        else if (groundBird && current == clips[Agitated]) Queue(clips[Walk], true);
        else Start(clips[Walk], true);

        const Mat4 world = model.world->World(model.node);
        if ((id & 3) == (frame & 3)) {
            avoid = 0;
            float nearest = 1000.0f;
            for (size_t other : emitter.birds) {
                if (&pool[other] == this) continue;
                const Vec3 d = pool[other].position - position;
                const float ahead = scene::Dot(d, world.Row(0));
                const float side = scene::Dot(d, world.Row(2));
                if (alarm <= 0 && ahead > 0.1f && ahead < 0.8f && std::abs(side) < 0.7f) {
                    motion = Motion::Ground;
                    Start(clips[Fidget], false);
                    avoid = 1;
                    break;
                }
                const float score = std::abs(side) + (ahead > 0 ? ahead : 10.0f);
                if (ahead > -0.3f && ahead < 3.0f && std::abs(side) < 1.2f && score < nearest) {
                    nearest = score;
                    avoid = side < 0 ? 1 : -1;
                }
            }
        }
        float s, c;
        MMI::Vu0SinCos(age, &s, &c);
        heading += (s * 0.3f + Random().GetRandCentered() * 0.1f) * dt;
        if (Outside(offset, emitter.extents, -1.0f)) {
            Vec3 toward = emitter.transform.Translation() - position;
            toward.y = 0;
            const float extent2 = emitter.extents.x * emitter.extents.x + emitter.extents.z * emitter.extents.z;
            if (extent2 > 0 && scene::Dot(world.Row(0), scene::Normalize(toward)) < 0.75f)
                heading += ((scene::Dot(toward, toward) * 0.5f / extent2 + 0.2f) *
                            std::min(alarm * 0.5f + 1.7f, 3.5f) + 0.1f) * dt;
            position = position + scene::Normalize(emitter.transform.Translation() - position) * (0.1f * dt);
        } else if (avoid) {
            heading += float(avoid) * 1.25f * dt;
        } else if (clips[Hop] && !groundBird && (Random().GetRand() & 0x3ff) >= 0x3f3) {
            motion = Motion::Transition;
            after = Motion::Walk;
            Start(clips[Hop], false);
        }
        break;
    }
    case Motion::Takeoff:
        after = Motion::Flight;
        if (Outside(offset, emitter.extents, -1.0f)) {
            heading += turnSign * 1.5f * dt;
            position = position + scene::Normalize(Vec3{-offset.x, 0, -offset.z}) * (0.3f * dt);
        }
        break;
    case Motion::Flight: {
        if ((hidden || culled) && age > 20.0f && scheduled) return false;
        const float climbTime = (emitter.fixed ? 2.0f : 5.0f) + float(id & 7) * 0.5f;
        if (age < climbTime) {
            if (Outside(offset, emitter.extents, -1.0f)) {
                const float pull = (1.0f - age / climbTime) * (emitter.fixed ? 0.1f : 1.0f);
                heading += pull * turnSign * 1.5f * dt;
                position = position + scene::Normalize(Vec3{-offset.x, 0, -offset.z}) * (0.3f * pull * dt);
            }
            Start(clips[Rise], true);
            break;
        }
        Queue(current == clips[Rise] || (Random().GetRand() & 1) ? clips[Soar] : clips[Straight], false);
        if (Outside(offset, emitter.extents, 0) &&
            (std::abs(offset.x) > emitter.extents.x * 2 || std::abs(offset.z) > emitter.extents.z * 2)) {
            float turn = (id & 1) ? 1.0f : -1.0f;
            if (((unsigned(int(age)) + id) & 31) > 15) turn = -turn;
            heading += turn * 0.5f * dt;
            position = position + scene::Normalize(emitter.transform.Translation() - position) * (0.2f * dt);
        } else {
            float s, c;
            MMI::Vu0SinCos(float(int8_t(id)) + age * 0.4f, &s, &c);
            heading += s * 0.3f * dt;
        }
        position.y += std::clamp(28.0f - position.y, 0.0f, 0.5f) * dt;
        position.y -= std::clamp(position.y - 35.0f, 0.0f, 0.5f) * dt;
        float a, b, ignored;
        MMI::Vu0SinCos(age * 0.131f, &a, &ignored);
        MMI::Vu0SinCos(age * 0.4f, &b, &ignored);
        position.y += (a * 0.1f + b * 0.1f) * dt;
        break;
    }
    case Motion::Knocked: {
        fallStart = model.world->NodeAt(model.node).local;
        Start(clips[Fidget], false);
        const Vec3 away = fallStart.Translation() - target;
        const float kick = 6.0f * (std::clamp(1.0f - std::sqrt(scene::Dot(away, away)) / 10.0f, 0.0f, 1.0f) + 0.2f);
        target = fallStart.Translation() + scene::Normalize(Vec3{away.x, 0, away.z}) * kick;
        uint32_t material = 0;
        Vec3 hit;
        if (game::CHavokUtils::CastRay(position + Vec3{0, 1, 0}, target - Vec3{0, 1, 0},
                                      &material, &hit, nullptr, nullptr, 3)) {
            target = hit;
        } else {
            target = (fallStart.Translation() + target) * 0.5f;
        }
        target.y += 0.1f;
        motion = Motion::Falling;
        break;
    }
    case Motion::Falling: {
        current = nullptr;
        const Vec3 d = target - fallStart.Translation();
        const float length = std::sqrt(scene::Dot(d, d));
        const float t = std::min(age / (length * 0.25f + 0.2f), 1.0f);
        float s, c;
        MMI::Vu0SinCos(t * 1.57f, &s, &c);
        Mat4 pitch;
        pitch.m[0][0] = pitch.m[1][1] = c;
        pitch.m[0][1] = s;
        pitch.m[1][0] = -s;
        Mat4 transform = scene::Mul(pitch, fallStart);
        position = fallStart.Translation() + d * t;
        ground = position.y - 0.1f;
        MMI::Vu0SinCos(t * t * 3.0f * 3.14f, &s, &c);
        position.y += length * 0.2f * (1.0f - t) * scene::det::Fmod(s, 3.14f);
        transform.m[3][0] = position.x;
        transform.m[3][1] = position.y;
        transform.m[3][2] = position.z;
        model.world->SetLocal(model.node, transform);
        if ((hidden || culled) && scheduled &&
            (scene::Dot(cameraDelta, camera.Row(0)) < -5.0f || scene::Dot(cameraDelta, cameraDelta) > 225.0f))
            return false;
        break;
    }
    case Motion::Transition:
        break;
    }

    hidden = emitter.hidden && (motion == Motion::Ground || motion == Motion::Walk);
    auto& node = model.world->NodeAt(model.node);
    node.flags = (node.flags & ~2u) | (hidden ? 2u : 0u);
    Animate(dt, onGround);
    age += dt;
    return true;
}

int ShadowMaterial(scene::Scene& scene) {
    const uint32_t texture = CalcStrCRC("simpleshadow");
    const auto surface = std::find(scene.surfaceNames.begin(), scene.surfaceNames.end(), texture);
    if (surface == scene.surfaceNames.end()) return -1;
    scene::MaterialDesc desc;
    desc.nameCrc = CalcStrID("SimpleShadowMat");
    desc.b5c = 0x34;
    desc.type = 0x0a;
    desc.b5e = 1;
    desc.surfaceCount = 1;
    scene::SceneMaterial material;
    material.m = scene::CreateMaterial(desc);
    material.surfaces[0] = int(surface - scene.surfaceNames.begin());
    material.surfaceCount = 1;
    return scene.AddMaterial(material);
}

}  // namespace

struct Birds::State {
    std::array<Bird, 64> pool;
    std::vector<Emitter> emitters;
    std::array<Shadow, 128> shadows;
    size_t shadowCount = 0;
    game::ZeroWorld* world = nullptr;
    std::optional<Mat4> videoCamera;
    unsigned tick = 0, serial = 0;
    size_t alive = 0;
    int shadowMaterial = -1;
};

bool Birds::CanVocalize() {
    // CBird::Update 0x2af418. GetStreamLoad 0x164ae8 always returns zero in PAL.
    // GetSourceLoad includes silent 3D holders as well as playing sources.
    return CSoundEngine::Get()->GetSourceLoad() <= 0.5f;
}

Birds::Birds() : m_state(std::make_unique<State>()) {}
Birds::~Birds() = default;

void Birds::Reset() { *m_state = {}; }

void Birds::AddEmitter(game::ZeroWorld& world, const game::LevelEmitter& record) {
    State& state = *m_state;
    if (!state.world) {
        // The original allocates the 40 emitter entries and the 64 bird entries
        // on first use. Every constructor samples the shared effects stream.
        for (int i = 0; i < 40; ++i) Random().GetRandFloat();
        for (Bird& bird : state.pool) bird.Reset();
        state.world = &world;
        state.shadowMaterial = ShadowMaterial(world.Scene());
    }
    if (state.emitters.size() >= 40) return;
    Emitter emitter;
    emitter.transform = record.transform;
    emitter.extents = {std::abs(record.dims[0]), std::abs(record.dims[1]), std::abs(record.dims[2])};
    emitter.fixed = emitter.extents.x < 1.0f && emitter.extents.z < 1.0f;
    const float r = Random().GetRandFloat();
    emitter.interval = emitter.fixed ? r * 30.0f + 35.0f : r + 1.0f;
    emitter.timer = scene::det::Fmod(Random().GetRandFloat(), emitter.interval);
    std::string name;
    if (const char* n = InvertCRC(record.nameCrc)) name = n;
    for (char& c : name) if ('A' <= c && c <= 'Z') c = char(c - 'A' + 'a');
    if (name.find("buzzard") != std::string::npos) emitter.species |= 1 << Buzzard;
    if (name.find("raven") != std::string::npos) emitter.species |= 1 << Raven;
    if (name.find("chicken") != std::string::npos) emitter.species |= 1 << Chicken;
    emitter.hidden = name.find("hidden") != std::string::npos;
    if (!emitter.species && !emitter.hidden && name.find("rat") == std::string::npos) emitter.species = 1 << Raven;
    state.emitters.push_back(std::move(emitter));
}

void Birds::Notify(BirdDisturbance event, const Vec3& pos) {
    constexpr float reach[] = {35.0f, 15.0f, 25.0f};
    for (Emitter& e : m_state->emitters) {
        const Vec3 d = pos - e.transform.Translation();
        if (std::abs(d.x) < e.extents.x + reach[size_t(event)] && std::abs(d.z) < e.extents.z + reach[size_t(event)]) {
            e.events[size_t(event)] = pos;
            e.undisturbed = 0.0f;
        }
    }
}

void Birds::SetVideoCamera(const Mat4& camera) {
    State& state = *m_state;
    state.videoCamera = camera;
    if (!state.world) return;
    const scene::Scene& scene = state.world->Scene();
    // The original's next bird update reads the cull result left by the video camera.
    for (Bird& bird : state.pool) {
        if (!bird.alive) continue;
        const scene::Node& node = state.world->NodeAt(bird.model.node);
        const Vec3 halfExtent{node.dims[0], node.dims[1], node.dims[2]};
        bird.culled = scene.cull && !scene.BoxVisible(state.world->World(bird.model.node), halfExtent);
    }
}

void Birds::Update(float dt, const Mat4& activeCamera) {
    State& state = *m_state;
    state.shadowCount = 0;
    if (state.emitters.empty()) return;
    ++state.tick;
    const Mat4& camera = state.videoCamera ? *state.videoCamera : activeCamera;
    auto actors = game::CAIManager::Get()->GetHumanTargetList();
    // FrameTick calls the array overload, which walks the lists forwards.
    std::reverse(actors.begin(), actors.end());
    if (actors.size() > 64) actors.resize(64);
    dt *= game::CPhysicsManager::TimeScale();
    bool sceneListChanged = false;
    for (Emitter& e : state.emitters) {
        e.undisturbed += dt;
        while (e.timer >= e.interval) {
            e.timer -= e.interval;
            const float density = e.hidden ? 0.6f : 0.15f;
            const float limit = std::trunc(std::fabs(e.extents.x * 4.0f * e.extents.z) * density);  // ABS in 0x2b2280
            if (state.alive >= state.pool.size() || float(e.birds.size()) > limit || e.undisturbed < 1.0f || !e.species)
                continue;
            Species kinds[3];
            size_t count = 0;
            for (Species kind : {Buzzard, Raven, Chicken})
                if (e.species & (1u << kind)) kinds[count++] = kind;
            const Species kind = kinds[Random().GetRand() % count];

            for (int attempt = 0; attempt < (e.fixed ? 1 : 5); ++attempt) {
                Vec3 candidate = e.transform.Translation();
                if (!e.fixed) {
                    const float x = Random().GetRandCentered() * (e.extents.x - 1.0f);
                    const float z = Random().GetRandCentered() * (e.extents.z - 1.0f);
                    candidate = scene::TransformPoint({x, 0, z}, e.transform);
                }
                const Vec3 d = candidate - camera.Translation();
                const float distance2 = scene::Dot(d, d);
                if (distance2 >= 12100.0f ||
                    (distance2 <= 5625.0f && scene::Dot(scene::Normalize(d), camera.Row(0)) >= 0.5f)) continue;
                auto close = [&](const Vec3& pos, float separation2) {
                    const Vec3 diff = pos - candidate;
                    return scene::Dot(diff, diff) < separation2;
                };
                if (std::any_of(e.birds.begin(), e.birds.end(), [&](size_t index) {
                        return close(state.pool[index].position, 6.25f);
                    })) continue;
                // ValidatePos 0x2b2ce8: shown actors that are not out (IsOut, slot 34), by their feet (slot 12)
                if (std::any_of(actors.begin(), actors.end(), [&](const game::CAISoldier* actor) {
                        return (actor->actorFlags & 2) && !actor->IsDeadOrKnockedOut() && close(actor->GetFeetPos(), 56.25f);
                    })) continue;

                const BirdSpec& spec = kSpecies[kind];
                for (size_t index = spec.first; index < spec.last; ++index) {
                    Bird& bird = state.pool[index];
                    if (bird.alive) continue;
                    if (bird.Spawn(*state.world, kind, candidate, state.serial + 1)) {
                        ++state.serial;
                        ++state.alive;
                        e.birds.push_back(index);
                        sceneListChanged = true;
                    }
                    break;
                }
                break;
            }
        }
        for (auto at = e.birds.begin(); at != e.birds.end();) {
            Bird& bird = state.pool[*at];
            if (!bird.Update(dt, e, state.pool, actors, camera, state.tick)) {
                game::CSceneManager::Get()->SetActive(*state.world, bird.model.node, false);
                bird.Reset();
                --state.alive;
                sceneListChanged = true;
                at = e.birds.erase(at);
                continue;
            }
            if (!e.fixed && !bird.hidden && !bird.culled && state.shadowCount < state.shadows.size()) {
                const float opacity = std::min(1.0f, 1.0f - (bird.position.y - bird.ground) * 0.6f);
                if (opacity > 0)
                    state.shadows[state.shadowCount++] = {{bird.position.x, bird.ground + 0.025f, bird.position.z},
                        bird.spec->shadowSize - opacity * 0.5f, opacity * 0.55f, bird.which};
            }
            ++at;
        }
        e.events = {};
        e.timer += dt;
    }
    if (sceneListChanged) game::CSceneManager::Get()->SyncScene(*state.world);
}

void Birds::Trace(std::FILE* out, int tick) const {
    const State& state = *m_state;
    for (size_t emitter = 0; emitter < state.emitters.size(); ++emitter) {
        const Emitter& e = state.emitters[emitter];
        const Vec3 at = e.transform.Translation();
        std::fprintf(out, "# bird-emitter %d %u %u %.9g %.9g species %u at %.2f %.2f %.2f extents %.2f %.2f\n", tick,
                     unsigned(emitter), unsigned(e.birds.size()), double(e.timer), double(e.interval), e.species, double(at.x), double(at.y),
                     double(at.z), double(e.extents.x), double(e.extents.z));
        for (size_t index : e.birds) {
            const Bird& b = state.pool[index];
            std::fprintf(out, "# bird %d %u %u %d %.9g %.9g %.9g %.9g %.9g\n", tick, unsigned(emitter), b.id,
                         int(b.motion), double(b.position.x), double(b.position.y), double(b.position.z),
                         double(b.ground), double(b.age));
        }
    }
}

void Birds::DrawShadows(scene::Scene& scene, render::DisplayList& list, scene::RenderStats* stats) const {
    const State& state = *m_state;
    if (!scene.shadows || state.shadowMaterial < 0 || !state.videoCamera) return;
    constexpr Vec3 corners[] = {{-1, 0, 1}, {1, 0, 1}, {-1, 0, -1}, {1, 0, -1}};
    const Vec3 bias = state.videoCamera->Row(0) * -0.05f;
    for (size_t index = 0; index < state.shadowCount; ++index) {
        const Shadow& shadow = state.shadows[index];
        scene::ImmediateVertex quad[4];
        const uint32_t colour = uint32_t(shadow.opacity * 255.0f) << 24;
        for (unsigned corner = 0; corner < 4; ++corner) {
            quad[corner].pos = shadow.position + bias + corners[corner] * shadow.scale;
            quad[corner].u = float(corner & 1);
            quad[corner].v = float(corner >> 1);
            quad[corner].colour = colour;
        }
        const render::MovingScope moving(list, shadow.which, shadow.position);
        scene.RenderQuadList(state.shadowMaterial, quad, 4, list, stats, 0xffffffffu);
    }
}

}  // namespace fsw::effects
