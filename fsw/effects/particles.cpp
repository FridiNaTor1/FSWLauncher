#include "effects/particles.h"

#include "scene/det_math.h"

#include <cfloat>
#include <cfenv>
#include <cmath>

#include "game/physics.h"
#include "managers/random_manager.h"
#include "mmi/trig.h"
#include "render/thing.h"

namespace fsw::effects {

using scene::Mat4;
using scene::Vec3;

// ---------------------------------------------------------------------------------------------------------------
// The pool

// Never destroyed: ParticleManager's static (made before the pool's first use) frees its emitters' particle lists
// into the pool when it is destroyed at exit, after a function-local static pool would already be gone.
ParticlePool& ParticlePool::Get() {
    static auto* pool = new ParticlePool;
    return *pool;
}

// CParticleEmitter::AllocateParticle 0x2a60a0: the limit (0xa00, or 0xc00 for a physical effect) on the particles in
// use; the 0xc00 particles made on the first call; the free list first, else the next never-used particle
int ParticlePool::Allocate(bool physical) {
    if (!physical) {
        if (m_used > 0x9ff) return -1;
    } else if (m_used > 0xbff) {
        return -1;
    }
    if (m_pool.empty()) m_pool.resize(kSize);
    int i;
    if (m_free < 0) {
        i = m_used;
    } else {
        i = m_free;
        m_free = m_pool[size_t(i)].next;
    }
    ++m_used;
    return i;
}

// FreeParticle 0x2a6178: onto the free list (its next pointer overwritten)
void ParticlePool::Free(int i) {
    m_pool[size_t(i)].next = m_free;
    m_free = i;
    --m_used;
}

// FreeParticleList 0x2a6198: the list's last particle points at the free list, the list becomes its head; the count
// drops by one only (the original's; emitters are destroyed with empty lists in play)
void ParticlePool::FreeList(int first, int last) {
    if (first >= 0 && last >= 0) {
        m_pool[size_t(last)].next = m_free;
        --m_used;
        m_free = first;
    }
}

void ParticlePool::Reset() {
    m_free = -1;
    m_used = 0;
}

// ---------------------------------------------------------------------------------------------------------------
// CParticleState

float StateMaxLifetime(const ParticleLibrary& lib, int s) {
    const ParticleState& st = lib.states[size_t(s)];
    float l = st.lifetime;
    if (st.next >= 0) l = l + StateMaxLifetime(lib, st.next);
    return l;
}

// 0x2aaf60 (state, particle, matrix (unused), dt, t = the particle's time in this state)
bool UpdateParticleState(const ParticleLibrary& lib, int s, Particle& p, float dt, float t) {
    const ParticleState& st = lib.states[size_t(s)];
    const float life = st.lifetime;
    const float over = (t + dt) - life;
    const float since = t - dt;
    const bool cross = t < life && 0.0f < over;  // the state ends inside this step
    if (cross) dt = dt - over;
    if (!(0.0f < since)) {
        // the state began within the last step: its changes per second
        const float oo = st.ooLifetime;
        switch (st.movement) {
        case 2:
            p.accel = {(st.targetVel.x - p.vel.x) * oo, (st.targetVel.y - p.vel.y) * oo, (st.targetVel.z - p.vel.z) * oo};
            break;
        case 1: p.accel = st.accel; break;
        case 3: {
            const float k = st.velScale;
            p.accel = {(st.targetVel.x * k - p.vel.x) * oo, (st.targetVel.y * k - p.vel.y) * oo,
                       (st.targetVel.z * k - p.vel.z) * oo};
            break;
        }
        default: p.accel = {}; break;
        }
        for (int i = 0; i < 4; ++i) p.colourDelta[i] = (st.colour[i] - p.colour[i]) * oo;
        p.sizeDelta = (st.size - p.size) * st.ooLifetime;
    }
    float nextDt, nextT;
    if (t < life) {
        p.pos.x = p.pos.x + p.vel.x * dt;
        p.pos.y = p.pos.y + p.vel.y * dt;
        p.pos.z = p.pos.z + p.vel.z * dt;
        p.rotation = p.rotation + p.rotationSpeed * dt;
        p.vel.x = p.vel.x + p.accel.x * dt;
        p.vel.y = p.vel.y + p.accel.y * dt;
        p.vel.z = p.vel.z + p.accel.z * dt;
        for (int i = 0; i < 4; ++i) p.colour[i] = p.colour[i] + p.colourDelta[i] * dt;
        p.size = p.size + p.sizeDelta * dt;
        if (!cross) return true;
        nextDt = over;
        nextT = life - st.lifetime;
    } else {
        nextDt = dt;
        nextT = t - st.lifetime;
    }
    if (st.next < 0) return false;
    return UpdateParticleState(lib, st.next, p, nextDt, nextT);
}

// ---------------------------------------------------------------------------------------------------------------
// Winds

// CParticleDirectionalWind::UpdateParticle 0x2ab390
void ParticleDirectionalWind::UpdateParticle(Particle& p, float dt) {
    p.pos.x = p.pos.x + velocity.x * dt;
    p.pos.y = p.pos.y + velocity.y * dt;
    p.pos.z = p.pos.z + velocity.z * dt;
}

namespace {
constexpr float kTwoPi = 6.2831855f;
// CParticleAmbientWind::GetRand 0x2ab580 / GetRandPivot 0x2ab5b0: the projectile random stream
float WindRand() { return CRandomManager::Get()->GetProjectileRand()->GetRandFloat(); }
float WindPivot() {
    const float r = CRandomManager::Get()->GetProjectileRand()->GetRandFloat();
    return (r - 0.5f) + (r - 0.5f);
}
// GetAngleDiff 0x2ab5f0
float AngleDiff(float a, float b) {
    float f = scene::det::Fmod(a - b, kTwoPi);
    if (3.1415927f <= f) f = kTwoPi - f;
    return f;
}
}  // namespace

// 0x2ab3f0
ParticleAmbientWind::ParticleAmbientWind(float a, float noise, float speedNoise, float interval)
    : targetAngle(a), angleNoise(noise), speedNoise(speedNoise), interval(interval), angle(a) {
    angleSpeed = noise * WindRand();
    const float r = WindRand();
    speed = r + r + minSpeed;
    speedChange = speedNoise * WindRand();
    timer = interval + WindPivot() * interval * 0.1f;
}

// 0x2ab650
bool ParticleAmbientWind::Update(float dt) {
    const float t0 = timer;
    timer = t0 - dt;
    if (t0 - dt < 0.0f) {
        timer = timer + interval + WindPivot() * interval * 0.1f;
        angleSpeed = angleSpeed + WindPivot();
        speedChange = speedChange + WindPivot();
        speed = speed + WindPivot() * maxSpeed * 0.2f;
    }
    angleSpeed = angleSpeed + AngleDiff(targetAngle, angle) * 0.25f * dt;
    angleSpeed = angleSpeed + angleNoise * WindPivot() * 5.0f * dt;
    float c;
    MMI::Vu0SinCos(time, nullptr, &c);
    float v = angleSpeed + c * angleNoise * dt;
    angleSpeed = v <= -0.25f ? -0.25f : (v < 0.25f ? v : 0.25f);
    const float pv = WindPivot();
    v = (speedChange + speedNoise * pv * dt) - speed * speedNoise * dt * 0.1f;
    speedChange = v <= -0.1f ? -0.1f : (v < 0.1f ? v : 0.1f);
    angle = scene::det::Fmod(angle + angleSpeed * dt, kTwoPi);
    v = speed + speedChange * dt;
    float s = minSpeed;
    if (minSpeed < v) s = maxSpeed <= v ? maxSpeed : v;
    speed = s;
    const float band = (maxSpeed - minSpeed) * 0.2f;
    if (s < minSpeed + band) speedChange = speedChange + (s - minSpeed) * (1.0f / band) * dt;
    else if (!(s <= maxSpeed - band)) speedChange = speedChange - (maxSpeed - s) * (1.0f / band) * dt;
    float sn, cs;
    MMI::Vu0SinCos(angle, &sn, &cs);
    velocity = {cs * speed, 0.0f * speed, sn * speed};
    time = time + dt;
    return true;
}

// 0x2abb68
ParticleExplosionWind::ParticleExplosionWind(const Vec3& p, float r, float d)
    : ParticleWind(4), pos(p), radius(r), curRadius(r), curRadius2(r * r), duration(d) {}

// 0x2abbd8
bool ParticleExplosionWind::Update(float dt) {
    const float t = time;
    if (duration <= t) return false;
    time = t + dt;
    curRadius = radius * (1.0f - t / duration);
    curRadius2 = curRadius * curRadius;
    return true;
}

// 0x2abc30: particles without the flag bit, inside the sphere, pushed out by (radius - distance) x dt
void ParticleExplosionWind::UpdateParticle(Particle& p, float dt) {
    if (int32_t(p.index) < 0) return;
    const Vec3 d = p.pos - pos;
    float l2 = d.x * d.x + d.y * d.y + d.z * d.z;
    // A zero offset stays zero on PAL. Avoid 0 * infinity on native floating point.
    if (0.0f < l2 && l2 <= curRadius2) {
        const float l = std::sqrt(l2);
        const float inv = 1.0f / l;
        const float f = (curRadius - l) * dt;
        p.pos.x = p.pos.x + d.x * inv * f;
        p.pos.y = p.pos.y + d.y * inv * f;
        p.pos.z = p.pos.z + d.z * inv * f;
    }
}

// ---------------------------------------------------------------------------------------------------------------
// CParticleEmitter

// 0x2a5f58
ParticleEmitter::ParticleEmitter(const ParticleLibrary* lib, int desc) : m_lib(lib), m_desc(desc) {
    stopTime = GetLifeTime();
}

// 0x2a6018: the nested emitter, then the particle list back to the pool
ParticleEmitter::~ParticleEmitter() {
    nested.reset();
    ParticlePool::Get().FreeList(first, last);
}

// 0x2a61f8: the span of the births; when the states end within it, the desc's own lifetime
float ParticleEmitter::GetLifeTime() const {
    const ParticleDesc& d = Desc();
    float span = (d.nParticles - 1.0f) * d.birthRate;
    if (d.firstState >= 0) {
        const ParticleState& s = m_lib->states[size_t(d.firstState)];
        float l = s.lifetime;
        if (s.next >= 0) l = l + StateMaxLifetime(*m_lib, s.next);
        if (l <= span) span = d.lifeTime;
    }
    return span;
}

// 0x2a61c8
void ParticleEmitter::Kill() {
    die = true;
    if (nested) nested->Kill();
}

// 0x2a6ac8
bool ParticleEmitter::Update(const Mat4& m, const Vec3& vel, float* bounds, float dt, bool physical, bool behind) {
    ParticlePool& pool = ParticlePool::Get();
    ZeroRandom* r = CRandomManager::Get()->GetEffectsRand();
    // a physical effect draws from the projectile stream's state (copied, the projectile stream does not advance)
    if (physical) r->SetSeed(CRandomManager::Get()->GetProjectileRand()->Seed());
    const ParticleDesc& d = Desc();
    if (max == 0) {
        const float f = r->GetRandFloat();
        max = int(d.nParticles + f * d.nParticlesDelta);
    }
    const float a = age;
    if (a <= stopTime && !die) {
        const float target = a + rest + dt * birthFactor;
        if (d.birthRate < target - a) {
            do {
                if (alive < max && (!behind || physical)) {
                    const int pi = pool.Allocate(physical);
                    if (pi >= 0) {
                        uint32_t index = 0;
                        if (last >= 0) index = uint32_t(int32_t(pool[last].index << 1) >> 1) + 1;
                        if (first < 0) first = pi;
                        if (last >= 0) pool[last].next = pi;
                        last = pi;
                        ++alive;
                        Particle& p = pool[pi];
                        const float speed = d.velocity + r->GetRandFloat() * d.velocityDelta;
                        p.index = (p.index & 0x80000000u) | (index & 0x7fffffffu);
#ifndef __vita__
                        p.which = render::newThing();
#endif
                        p.next = -1;
                        p.time = 0;
                        p.pos = m.Row(3);
                        const Vec3 r0 = m.Row(0), r1 = m.Row(1), r2 = m.Row(2);
                        float f = d.position.x + r->GetRandFloat() * d.positionDelta.x;
                        p.pos = {p.pos.x + r0.x * f, p.pos.y + r0.y * f, p.pos.z + r0.z * f};
                        f = d.position.y + r->GetRandFloat() * d.positionDelta.y;
                        p.pos = {p.pos.x + r1.x * f, p.pos.y + r1.y * f, p.pos.z + r1.z * f};
                        f = d.position.z + r->GetRandFloat() * d.positionDelta.z;
                        p.pos = {p.pos.x + r2.x * f, p.pos.y + r2.y * f, p.pos.z + r2.z * f};
                        f = d.direction.x + r->GetRandFloat() * d.directionDelta.x;
                        p.vel = {r0.x * f, r0.y * f, r0.z * f};
                        f = d.direction.y + r->GetRandFloat() * d.directionDelta.y;
                        p.vel = {p.vel.x + r1.x * f, p.vel.y + r1.y * f, p.vel.z + r1.z * f};
                        f = d.direction.z + r->GetRandFloat() * d.directionDelta.z;
                        p.vel = {p.vel.x + r2.x * f, p.vel.y + r2.y * f, p.vel.z + r2.z * f};
                        const float l2 = p.vel.x * p.vel.x + p.vel.y * p.vel.y + p.vel.z * p.vel.z;
                        if (0.0f < l2) {
                            const float l = std::sqrt(l2);
                            const float k = l == 0.0f ? speed * 0.0f : (1.0f / l) * speed;
                            p.vel = {p.vel.x * k, p.vel.y * k, p.vel.z * k};
                        } else {
                            p.vel.y = speed;
                        }
                        p.extVel = {vel.x * inheritSpeed, vel.y * inheritSpeed, vel.z * inheritSpeed};
                        p.impulse = {};
                        p.size = d.size + r->GetRandFloat() * d.sizeDelta;
                        p.rotation = d.rotation + r->GetRandFloat() * d.rotationDelta;
                        p.rotationSpeed = d.rotationSpeed + r->GetRandFloat() * d.rotationSpeedDelta;
                        for (int i = 0; i < 4; ++i) p.colour[i] = d.colour[i] + r->GetRandFloat() * d.colourDelta[i];
                        p.index &= 0x7fffffffu;
                    }
                }
                age = age + d.birthRate;
            } while (!(target - age <= d.birthRate));
        }
        rest = target - age;
    } else {
        if (alive == 0) return false;
        rest = 0;
        age = a + dt;
    }

    if (d.firstState < 0) return false;
    if (alive == 0) return true;
    const bool collide = 0.0f < particleCollisions;
    const ParticleManager* pm = ParticleManager::Get();
    // The bodies about the cloud are found once for all of its particles.
    game::CHavokManager::Nearby around;
    if (envCollisions == 2 && 2 < alive) {
        Vec3 lo = pool[first].pos, hi = lo;
        for (int i = first; i >= 0; i = pool[i].next) {
            const Vec3 at = pool[i].pos;
            lo = {std::min(lo.x, at.x), std::min(lo.y, at.y), std::min(lo.z, at.z)};
            hi = {std::max(hi.x, at.x), std::max(hi.y, at.y), std::max(hi.z, at.z)};
        }
        constexpr Vec3 step{.25f, .25f, .25f};  // (a longer one looks for itself)
        game::CHavokManager::Get()->Gather(lo - step, hi + step, &around);
    }
    int prev = -1;
    for (int i = first; i >= 0;) {
        Particle& p = pool[i];
        const int next = p.next;
        const Vec3 lastPos = p.pos;
        int cur = i;
        if (!UpdateParticleState(*m_lib, d.firstState, p, dt, p.time)) {
            if (last == i) last = prev;
            if (prev < 0) first = next;
            else pool[prev].next = next;
            pool.Free(i);
            // (the original then carries a null predecessor to the next particle)
            cur = -1;
            --alive;
        } else if (!behind || !physical) {
            if (0.0f < wind)
                for (const auto& w : pm->Winds())
                    if (w->type & windType) w->UpdateParticle(p, dt * wind);
            const float decay = 1.0f - dt;
            p.pos = {p.pos.x + p.impulse.x, p.pos.y + p.impulse.y, p.pos.z + p.impulse.z};
            p.pos = {p.pos.x + p.extVel.x * dt, p.pos.y + p.extVel.y * dt, p.pos.z + p.extVel.z * dt};
            p.impulse = {};
            p.extVel = {p.extVel.x * decay, p.extVel.y * decay, p.extVel.z * decay};
            if (collide) {
                for (int q = first; q >= 0; q = pool[q].next) {
                    if (q == i) continue;
                    Particle& o = pool[q];
                    const Vec3 dd = p.pos - o.pos;
                    const float l2 = dd.x * dd.x + dd.y * dd.y + dd.z * dd.z;
                    // Coincident particles have no separation direction (as in the radial wind).
                    if (0.0f < l2 && l2 <= p.size * p.size + o.size * o.size) {
                        const float inv = 1.0f / std::sqrt(l2);
                        const Vec3 n{dd.x * inv, dd.y * inv, dd.z * inv};
                        float f = p.size * inv * particleCollisions * dt;
                        p.pos = {p.pos.x + n.x * f, p.pos.y + n.y * f, p.pos.z + n.z * f};
                        f = o.size * inv * particleCollisions * dt;
                        o.pos = {o.pos.x - n.x * f, o.pos.y - n.y * f, o.pos.z - n.z * f};
                    }
                }
            }
            if (envCollisions == 1) {
                // the ground plane y = 0: back onto it, the rest of the step reflected as an impulse, velocity x 0.1
                if (p.pos.y < 0.0f) {
                    const Vec3 c = p.pos;
                    const Vec3 dd = c - lastPos;
                    float dn = dd.x * 0.0f + dd.y * 1.0f + dd.z * 0.0f;
                    if (dn < 0.0f) {
                        dn = -dn;
                        const float t = (lastPos.y - 0.0f) / (lastPos.y - c.y);
                        const Vec3 hit{lastPos.x + dd.x * t, lastPos.y + dd.y * t, lastPos.z + dd.z * t};
                        const Vec3 refl{c.x + dn * 0.0f, c.y + dn * 1.0f, c.z + dn * 0.0f};
                        p.pos = {hit.x + 0.0f, hit.y + 0.001f, hit.z + 0.0f};
                        p.impulse = refl - p.pos;
                        p.vel = {p.vel.x * 0.1f, p.vel.y * 0.1f, p.vel.z * 0.1f};
                    }
                }
            } else if (envCollisions == 2) {
                // CHavokUtils::CastRay (flags 3) along the step
                const Vec3 c = p.pos;
                const Vec3 dd = c - lastPos;
                if (0.001f < dd.x * dd.x + dd.y * dd.y + dd.z * dd.z) {
                    Vec3 hit, n;
                    if (game::CHavokUtils::CastRay(lastPos, c, nullptr, &hit, &n, nullptr, 3, nullptr, nullptr, &around)) {
                        float dn = n.x * dd.x + n.y * dd.y + n.z * dd.z;
                        if (dn <= 0.0f) {
                            dn = -dn;
                            const Vec3 refl{c.x + n.x * dn, c.y + n.y * dn, c.z + n.z * dn};
                            p.pos = {hit.x + n.x * 0.001f, hit.y + n.y * 0.001f, hit.z + n.z * 0.001f};
                            p.impulse = refl - p.pos;
                        }
                    }
                }
            }
            if (!nested) {
                if (bounds) {
                    if (p.pos.x < bounds[0]) bounds[0] = p.pos.x;
                    if (bounds[3] < p.pos.x) bounds[3] = p.pos.x;
                    if (p.pos.y < bounds[1]) bounds[1] = p.pos.y;
                    if (bounds[4] < p.pos.y) bounds[4] = p.pos.y;
                    if (p.pos.z < bounds[2]) bounds[2] = p.pos.z;
                    if (bounds[5] < p.pos.z) bounds[5] = p.pos.z;
                }
            } else {
                // the nested emitter at the particle, turned about x by the particle's rotation
                float s, c;
                MMI::Vu0SinCos(p.rotation, &s, &c);
                Mat4 nm;
                nm.m[0][0] = 1, nm.m[0][1] = 0, nm.m[0][2] = 0, nm.m[0][3] = 0;
                nm.m[1][0] = 0, nm.m[1][1] = c, nm.m[1][2] = s, nm.m[1][3] = 0;
                nm.m[2][0] = 0, nm.m[2][1] = -s, nm.m[2][2] = c, nm.m[2][3] = 0;
                nm.m[3][0] = p.pos.x, nm.m[3][1] = p.pos.y, nm.m[3][2] = p.pos.z, nm.m[3][3] = 1;
                nested->age = p.time;
                nested->Update(nm, vel, bounds, dt, physical, behind);
            }
            pool[i].time = pool[i].time + dt;
        } else {
            if (nested) {
                nested->age = p.time;
                nested->Update(m, vel, bounds, dt, physical, behind);
            }
            pool[i].time = pool[i].time + dt;
        }
        prev = cur;
        i = next;
    }
    return true;
}

// ---------------------------------------------------------------------------------------------------------------
// CParticleEffect

RendererKey ParticleEffect::KeyOf(const ParticleEmitter& e) const { return ParticleManager::KeyOf(e.Desc()); }

// 0x2a50e0
void ParticleEffect::AttachEmitter(std::unique_ptr<ParticleEmitter> e) {
    ParticleEmitter* r = e->nested ? e->nested.get() : e.get();
    m_emitters.push_back(std::move(e));
    if (r->Desc().geometry == 0) return;  // no renderer (Setup leaves +0x9c; no level desc does this)
    switch (KeyOf(*r).RenderType()) {
    case 1: ++m_solidCount; break;
    case 2: m_renderList.insert(m_renderList.begin(), r); break;
    default: ++m_otherCount; break;
    }
}

// Setup 0x2a5400 -> CreateRenderGroup 0x2a5ca0: runs of the type 2 list with the same renderer
void ParticleEffect::Setup() {
    m_groups.clear();
    for (ParticleEmitter* e : m_renderList) {
        const RendererKey k = KeyOf(*e);
        if (!m_groups.empty() && m_groups.back().renderer == k) ++m_groups.back().count;
        else m_groups.push_back({1, k});
    }
}

// 0x2a4d50
void ParticleEffect::Kill() {
    for (auto& e : m_emitters) e->Kill();
}

// 0x2a4de0
float ParticleEffect::GetStopTime() const {
    float t = 0.0f;
    for (const auto& e : m_emitters)
        if (t < e->stopTime) t = e->stopTime;
    return t;
}

// 0x2a4db8
uint32_t ParticleEffect::GetDescCRC() const { return m_emitters.empty() ? 0 : m_emitters.front()->Desc().name; }

void ParticleEffect::EnableEnvironmentCollisions(int mode) {
    for (auto& e : m_emitters) e->envCollisions = mode;
}
void ParticleEffect::EnableParticleCollisions(float f) {
    for (auto& e : m_emitters) e->particleCollisions = f;
}
void ParticleEffect::EnableWinds(float f) {
    for (auto& e : m_emitters) e->windType = 0xffffffffu, e->wind = f;
}
void ParticleEffect::EnableWindsEx(uint32_t type, float f) {
    for (auto& e : m_emitters) e->wind = f, e->windType = type;
}
void ParticleEffect::EnableInheritSpeed(float f) {
    for (auto& e : m_emitters) e->inheritSpeed = f;
}

int ParticleEffect::TotalRenderParticles() const {
    int n = 0;
    for (const ParticleEmitter* e : m_renderList) n += e->alive;
    return n;
}

// 0x2a5430 (camera world matrix, dt, physical, recompute the bounds)
bool ParticleEffect::Update(const Mat4& cam, float dt, bool physical, bool computeBounds) {
    if (m_emitters.empty()) return false;
    const Mat4 w = World();
    const Vec3 pos = w.Translation(), camPos = cam.Translation();
    bool behind = false;
    if (optimise) {
        const Vec3 d = pos - camPos;
        behind = cam.m[0][0] * d.x + cam.m[0][1] * d.y + cam.m[0][2] * d.z < -bounds[3];
    }
    float bf = birthFactor;
    if (distanceRange) {
        const Vec3 d = camPos - pos;
        const float dist = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
        if (farDist < dist) bf = 0.0f;
        else if (nearDist < dist) bf = bf * (1.0f - (dist - nearDist) / (farDist - nearDist));
    }
    Vec3 vel;
    if (0.0f < lastPos.x * lastPos.x + lastPos.y * lastPos.y + lastPos.z * lastPos.z && 0.0f < dt) {
        const float k = 1.0f / dt;
        vel = {(pos.x - lastPos.x) * k, (pos.y - lastPos.y) * k, (pos.z - lastPos.z) * k};
    }
    lastPos = pos;
    float bb[6] = {FLT_MAX, FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX, -FLT_MAX};  // DAT_0070f038 / DAT_0070f03c
    bool any = false;
    for (auto& e : m_emitters) {
        e->birthFactor = bf;
        any = e->Update(w, vel, computeBounds ? bb : nullptr, dt, physical, behind) || any;
    }
    if (!any) return false;
    if (!computeBounds) return true;
    if (bb[0] == FLT_MAX) {
        bounds[0] = bounds[1] = bounds[2] = bounds[3] = 0.0f;
        return true;
    }
    // the box corners relative to the effect, along its axes: the largest of both per axis
    float e[3];
    const Vec3 lo{bb[0] - pos.x, bb[1] - pos.y, bb[2] - pos.z}, hi{bb[3] - pos.x, bb[4] - pos.y, bb[5] - pos.z};
    for (int k = 0; k < 3; ++k) {
        const float a = std::fabs(lo.x * w.m[k][0] + lo.y * w.m[k][1] + lo.z * w.m[k][2]);
        const float b = std::fabs(hi.x * w.m[k][0] + hi.y * w.m[k][1] + hi.z * w.m[k][2]);
        e[k] = b <= a ? a : b;
    }
    bounds[0] = e[0], bounds[1] = e[1], bounds[2] = e[2];
    bounds[3] = std::sqrt(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]);
    return true;
}

// ---------------------------------------------------------------------------------------------------------------
// CParticleManager

namespace {
std::unique_ptr<ParticleManager> sManager;
}

ParticleManager* ParticleManager::Get() {
    if (!sManager) sManager = std::make_unique<ParticleManager>();
    return sManager.get();
}

void ParticleManager::Destroy() {
    sManager.reset();
    ParticlePool::Get().Reset();
}

RendererKey ParticleManager::KeyOf(const ParticleDesc& d) {
    RendererKey k;
    k.kind = d.geometryType;
    k.geometry = d.geometry;
    k.blend = d.blendMode;
    k.type = d.type;
    return k;
}

// 0x2a9040: every desc into the name tree (SetMesh / SetTexture: the renderer side, effects/particle_render)
void ParticleManager::Setup(std::shared_ptr<const ParticleLibrary> lib) {
    m_lib = std::move(lib);
}

void ParticleManager::Clear() {
    m_effects.clear();
    m_physical.clear();
    m_winds.clear();
    m_counter = 0;
    m_lib.reset();
    // (the level's pool allocations end with it)
    ParticlePool::Get().Reset();
}

// 0x2a80e8: ZeroTree::Find; of several descs with one name (the emitters of an effect) the first inserted
int ParticleManager::FindDescriptor(uint32_t crc) const {
    if (!m_lib) return -1;
    for (size_t i = 0; i < m_lib->descs.size(); ++i)
        if (m_lib->descs[i].name == crc) return int(i);
    return -1;
}

// CreateEffect(crc, matrix) 0x2a8840 / CreatePhysicalEffect's body: the effect at the matrix, an emitter per chained
// desc with its nested emitter
std::shared_ptr<ParticleEffect> ParticleManager::Build(int desc, const Mat4& m) {
    auto e = std::make_shared<ParticleEffect>(m_lib.get());
    e->local = m;
    for (int d = desc; d >= 0 && m_lib; d = m_lib->descs[size_t(d)].chained) {
        auto em = std::make_unique<ParticleEmitter>(m_lib.get(), d);
        const int n = m_lib->descs[size_t(d)].nested;
        if (n >= 0) em->nested = std::make_unique<ParticleEmitter>(m_lib.get(), n);
        e->AttachEmitter(std::move(em));
    }
    e->Setup();
    return e;
}

std::shared_ptr<ParticleEffect> ParticleManager::CreateEffect(uint32_t crc, const Mat4& m) {
    auto e = Build(FindDescriptor(crc), m);
    m_effects.push_back(e);
    return e;
}

// 0x2a82f0
std::shared_ptr<ParticleEffect> ParticleManager::CreateEffect(uint32_t crc, const Vec3& pos) {
    Mat4 m;
    m.m[3][0] = pos.x, m.m[3][1] = pos.y, m.m[3][2] = pos.z;
    return CreateEffect(crc, m);
}

// 0x2a83a0: x along the direction, y the up vector made perpendicular to it (the x axis instead when the direction
// is near vertical), z = x cross y
std::shared_ptr<ParticleEffect> ParticleManager::CreateEffect(uint32_t crc, const Vec3& pos, const Vec3& dir) {
    if (std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z) < 0.01f) return CreateEffect(crc, pos);
    Vec3 v;
    if (std::fabs(dir.x * 0.0f + dir.y * 1.0f + dir.z * 0.0f) < 0.9f) {
        const Vec3 u0{dir.y * 0.0f - dir.z * 1.0f, dir.z * 0.0f - dir.x * 0.0f, dir.x * 1.0f - dir.y * 0.0f};
        const Vec3 u = scene::Normalize(u0);  // a zero cross product stays zero on PAL
        v = {u.y * dir.z - u.z * dir.y, u.z * dir.x - u.x * dir.z, u.x * dir.y - u.y * dir.x};
    } else {
        v = {dir.y * 0.0f - dir.z * 0.0f, dir.z - dir.x * 0.0f, dir.x * 0.0f - dir.y};
        v = scene::Normalize(v);
    }
    const Vec3 y = scene::Normalize(v);
    const Vec3 z = scene::Normalize(scene::Cross(dir, y));  // VOPMULA / VOPMSUB
    const Vec3 x = scene::Cross(y, z);
    Mat4 m;
    m.m[0][0] = x.x, m.m[0][1] = x.y, m.m[0][2] = x.z, m.m[0][3] = 0;
    m.m[1][0] = y.x, m.m[1][1] = y.y, m.m[1][2] = y.z, m.m[1][3] = 0;
    m.m[2][0] = z.x, m.m[2][1] = z.y, m.m[2][2] = z.z, m.m[2][3] = 0;
    m.m[3][0] = pos.x, m.m[3][1] = pos.y, m.m[3][2] = pos.z, m.m[3][3] = 1;
    return CreateEffect(crc, m);
}

// 0x2a89e0 / 0x2a8ac0: the effect attached to an object (its matrix relative to the object's)
std::shared_ptr<ParticleEffect> ParticleManager::CreateEffect(uint32_t crc, std::function<Mat4()> parent,
                                                              const Mat4& m) {
    auto e = CreateEffect(crc, m);
    e->parentWorld = std::move(parent);
    return e;
}

// 0x2a8b10
std::shared_ptr<ParticleEffect> ParticleManager::CreatePhysicalEffect(uint32_t crc, const Vec3& pos) {
    Mat4 m;
    m.m[3][0] = pos.x, m.m[3][1] = pos.y, m.m[3][2] = pos.z;
    auto e = Build(FindDescriptor(crc), m);
    m_physical.push_back(e);
    return e;
}

// 0x2a8d18
std::shared_ptr<ParticleAmbientWind> ParticleManager::CreateAmbientWind(float angle, float speed) {
    auto w = std::make_shared<ParticleAmbientWind>(angle, speed, 0.1f, 15.0f);
    m_winds.push_back(w);
    return w;
}

// 0x2a8e30
std::shared_ptr<ParticleExplosionWind> ParticleManager::CreateExplosionWind(const Vec3& pos, float radius,
                                                                            float duration) {
    auto w = std::make_shared<ParticleExplosionWind>(pos, radius, duration);
    m_winds.push_back(w);
    return w;
}

// 0x2a9110
// The EE's FPU rounds every operation toward zero (and has no denormals); the births' time arithmetic (age += birth
// interval, target - age <= interval) depends on it: compared against PCSX2 (tools/pcsx2/fxinject.py), the birth
// counts and the particles' values only match with the same rounding.
void ParticleManager::Update(float dt, const Mat4& cam) {
    const int oldRound = std::fegetround();
    std::fesetround(FE_TOWARDZERO);
    UpdateImpl(dt, cam);
    std::fesetround(oldRound);
}

void ParticleManager::UpdateImpl(float dt, const Mat4& cam) {
    for (size_t i = 0; i < m_winds.size();) {
        if (!m_winds[i]->Update(dt)) m_winds.erase(m_winds.begin() + long(i));
        else ++i;
    }
    const int count = int(m_effects.size());
    m_counter = count < 1 ? 0 : (m_counter + 1) % count;
    int budget = 5;
    int idx = 0;
    for (size_t k = 0; k < m_effects.size(); ++idx) {
        ParticleEffect* e = m_effects[k].get();
        const long refs = m_effects[k].use_count();  // the manager's reference and any caller's
        if (!e->frozen || refs < 2) {
            const float stop = e->GetStopTime();
            if (refs < 2 && 900.0f < stop) e->Kill();
            const bool alive = e->Update(cam, dt, false, m_counter == idx);
            const bool b = 0 < budget;
            --budget;
            if (b && m_counter == idx) m_counter = (idx + 1) % count;
            if (!alive) {
                m_effects.erase(m_effects.begin() + long(k));
                continue;
            }
        }
        ++k;
    }
    for (size_t k = 0; k < m_physical.size();) {
        ParticleEffect* e = m_physical[k].get();
        const long refs = m_physical[k].use_count();
        if (!e->frozen || refs < 2) {
            const float stop = e->GetStopTime();
            if (refs < 2 && 900.0f < stop) e->Kill();
            if (!e->Update(cam, dt, true, true)) {
                m_physical.erase(m_physical.begin() + long(k));
                continue;
            }
        }
        ++k;
    }
}

}  // namespace fsw::effects
