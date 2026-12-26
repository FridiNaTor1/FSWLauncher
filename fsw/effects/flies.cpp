#include "effects/flies.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "effects/effects_manager.h"
#include "interface/crc.h"
#include "managers/random_manager.h"
#include "mmi/trig.h"
#include "sound/sound_engine.h"

namespace fsw::effects {
namespace {

using scene::Vec3;

constexpr size_t kFlyLimit = 100;

float DistanceSquared(const Vec3& a, const Vec3& b) {
    const Vec3 delta = a - b;
    return scene::Dot(delta, delta);
}

}  // namespace

class Flies::Fly : public Effect {
public:
    Fly(Flies& swarm, const Vec3& pos, ZeroRandom& random) : m_swarm(swarm), m_pos(pos) {
        const float x = random.GetRandCentered();
        const float y = (random.GetRandFloat() - 0.5f) * 0.1f;
        const float z = random.GetRandCentered();
        m_heading = {x, y, z};
        m_swarm.m_flock.push_back(this);
    }

    ~Fly() override { std::erase(m_swarm.m_flock, this); }

    bool Update(float dt) override {
        if (DistanceSquared(m_pos, m_swarm.m_camera) > 2500.0f) return false;
        const auto& targets = m_swarm.m_targets;
        if (!targets.empty()) {
            const auto nearest = std::min_element(targets.begin(), targets.end(), [&](const Target& a, const Target& b) {
                return DistanceSquared(a.pos, m_pos) < DistanceSquared(b.pos, m_pos);
            });
            m_heading = m_heading + scene::Normalize(nearest->pos - m_pos) * 0.2f;
        }
        const Fly* nearest = nullptr;
        float best = std::numeric_limits<float>::max();
        for (const Fly* fly : m_swarm.m_flock) {
            if (fly == this) continue;
            const float d = DistanceSquared(fly->m_pos, m_pos);
            if (d < best) {
                nearest = fly;
                best = d;
            }
        }
        if (nearest) {
            const float distance = std::sqrt(best);
            const float sign = distance < 0.25f ? -1.0f : distance > 0.25f ? 1.0f : 0.0f;
            const float force = std::clamp(distance * 0.5f, 0.05f, 0.1f);
            m_heading = m_heading + scene::Normalize(nearest->m_pos - m_pos) * (sign * force);
            Vec3 sum = nearest->m_heading;
            Vec3 minimum = nearest->m_pos, maximum = nearest->m_pos;
            for (const Fly* fly : m_swarm.m_flock) {
                if (fly == this || fly == nearest || DistanceSquared(fly->m_pos, m_pos) > 4.0f) continue;
                sum = sum + fly->m_heading;
                const Vec3 p = fly->m_pos;
                minimum = {std::min(minimum.x, p.x), std::min(minimum.y, p.y), std::min(minimum.z, p.z)};
                maximum = {std::max(maximum.x, p.x), std::max(maximum.y, p.y), std::max(maximum.z, p.z)};
            }
            m_heading = m_heading + scene::Normalize(sum) * 0.05f;
            const Vec3 mid = minimum + (maximum - minimum) * 0.5f;
            m_heading = m_heading + scene::Normalize(mid - m_pos) * (0.05f * 0.5f);
        }

        m_heading.y *= std::max(0.0f, 1.0f - dt * 10.0f);
        m_heading = scene::Normalize(m_heading);
        auto& random = *CRandomManager::Get()->GetEffectsRand();
        float sine, cosine;
        constexpr float pi = 3.1415927f;
        MMI::Vu0SinCos(random.GetRandCentered() * pi * dt, &sine, &cosine);
        m_heading = {m_heading.x * cosine + m_heading.z * sine, m_heading.y,
                     -m_heading.x * sine + m_heading.z * cosine};
        MMI::Vu0SinCos(random.GetRandCentered() * pi * dt, &sine, &cosine);
        m_heading = {m_heading.x, m_heading.y * cosine - m_heading.z * sine,
                     m_heading.y * sine + m_heading.z * cosine};
        MMI::Vu0SinCos(random.GetRandCentered() * pi * dt, &sine, &cosine);
        m_heading = {m_heading.x * cosine - m_heading.y * sine,
                     m_heading.x * sine + m_heading.y * cosine, m_heading.z};
        m_pos = m_pos + (m_heading * m_speed) * dt;
        m_age += dt;  // +0x20
        m_speed = m_speed * (1.0f - dt) + random.GetRandFloat() * dt * 5.0f;
        return true;
    }

    void Render(scene::Scene&, render::DisplayList&, scene::RenderStats*) const override {}
    const Vec3& Position() const { return m_pos; }
    const Vec3& Heading() const { return m_heading; }
    float Age() const { return m_age; }
    void Trace(std::FILE* out, int tick, size_t index) const {
        std::fprintf(out, "# fly %d %u %.9g %.9g %.9g %.9g %.9g %.9g %.9g\n", tick, unsigned(index),
                     double(m_pos.x), double(m_pos.y), double(m_pos.z),
                     double(m_heading.x), double(m_heading.y), double(m_heading.z), double(m_speed));
    }

private:
    Flies& m_swarm;
    Vec3 m_pos, m_heading;
    float m_speed = 0;  // +0x1c
    float m_age = 0;    // +0x20
};

void Flies::Reset() {
    m_pendingEmitters.clear();
    m_emitters.clear();
    m_pendingTargets.clear();
    m_targets.clear();
    if (m_sound) {
        m_sound->Stop(true);
        m_sound.reset();
    }
    m_source.reset();
}

void Flies::AddEmitter(const Vec3& pos, int count, float delay) {
    if (count > 0) m_pendingEmitters.push_back({pos, count, delay});
}

void Flies::AddTarget(const Vec3& pos, float life, float delay) {
    m_pendingTargets.push_back({pos, life, delay});
}

void Flies::Update(float dt, EffectsManager& manager) {
    // CreateFlies runs before UpdateData, so newly activated emitters first
    // contribute on the next tick. Newly spawned flies enter the effect list.
    if (m_flock.size() < kFlyLimit && !m_emitters.empty()) {
        auto& random = *CRandomManager::Get()->GetEffectsRand();
        const size_t index = random.GetRand() % m_emitters.size();
        Emitter& emitter = m_emitters[index];
        if (DistanceSquared(emitter.pos, m_camera) <= 2401.0f) {
            const float x = random.GetRandFloat() - 0.5f;
            const float y = random.GetRandFloat() - 0.5f;
            const float z = random.GetRandFloat() - 0.5f;
            manager.Add(std::make_unique<Fly>(*this, emitter.pos + Vec3{x, y, z}, random));
            --emitter.remaining;
            if (emitter.remaining > 0 && emitter.delay > 0) {
                emitter.age = 0;
                m_pendingEmitters.push_back(emitter);
            }
            if (emitter.remaining <= 0 || emitter.delay > 0)
                m_emitters.erase(m_emitters.begin() + long(index));
        }
    }
    const auto activate = [dt](auto& pending, auto& active) {
        std::erase_if(pending, [&](auto& entry) {
            const float age = entry.age;
            entry.age += dt;
            if (age <= entry.delay) return false;
            active.push_back(entry);
            return true;
        });
    };
    activate(m_pendingTargets, m_targets);
    std::erase_if(m_targets, [dt](Target& target) {
        target.life -= dt;
        return target.life < 0;
    });
    activate(m_pendingEmitters, m_emitters);
}

uint32_t Flies::PcColour(float age) {
    const float fade = age < 5.0f ? age * 0.2f : 1.0f;
    return uint32_t(uint8_t(int(fade * 127.0f))) << 24;
}

void Flies::Render(scene::Scene& scene, render::DisplayList& list, scene::RenderStats* st) {
    // FSW.dll CFly::RenderAll 0x101d15f0 (after UpdateSound): one vertex per fly in the "Fly" material, black with
    // alpha (age < 5 ? age x 0.2 : 1) x 127, a point list with the identity matrix. The PS2 build's 0x2ba7d8 only
    // calls UpdateSound.
    if (m_flock.empty()) return;
    m_points.clear();
    m_points.reserve(m_flock.size());
    for (const Fly* fly : m_flock) {
        scene::ImmediateVertex v;
        v.pos = fly->Position();
        v.colour = PcColour(fly->Age());
        m_points.push_back(v);
    }
    scene.RenderPointList(m_points.data(), m_points.size(), list, st);
}

void Flies::Trace(std::FILE* out, int tick) const {
    for (size_t index = 0; index < m_flock.size(); ++index) m_flock[index]->Trace(out, tick, index);
}

void Flies::UpdateSound(const Vec3& camera) {
    // 0x2ba608: with no fly the source is released (the loop that played on it is not stopped: it stays where the
    // source last was); a new source plays the buzz once (Play, looping) and then only follows the nearest fly
    auto* engine = CSoundEngine::Get();
    if (m_flock.empty()) {
        m_source.reset();
        m_sound.reset();
        return;
    }
    const Fly* nearest = *std::min_element(m_flock.begin(), m_flock.end(), [&](const Fly* a, const Fly* b) {
        return DistanceSquared(a->Position(), camera) < DistanceSquared(b->Position(), camera);
    });
    const bool start = !m_source;
    if (start) m_source = engine->Get3DSource();
    engine->MoveSource(*m_source, nearest->Position());
    m_source->SetVelocity(nearest->Heading());  // 0x2ba764 / 0x2ba7bc use +0x10 directly
    if (!start) return;
    constexpr uint32_t cue = 0x3dacae66;
    RecordCRCName(cue, "Ambient::");
    m_sound = engine->PlayControlledOn(m_source, cue, -1.0f, true);
}

}  // namespace fsw::effects
