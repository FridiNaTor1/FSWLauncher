#include "effects/ambient.h"

#include <cmath>

#include "effects/particles.h"
#include "interface/crc.h"
#include "managers/random_manager.h"
#include "mmi/trig.h"

namespace fsw::effects {

using scene::Mat4;
using scene::Quat;
using scene::Vec3;

namespace {
constexpr float kPi = 3.1415927f;
float Rand() { return CRandomManager::Get()->GetEffectsRand()->GetRandFloat(); }
uint32_t RandInt() { return CRandomManager::Get()->GetEffectsRand()->GetRand(); }
// the rotation about y by `angle` (VU0 Vu0_SinCos of angle / 2): (0, sin, 0, cos)
Quat AboutY(float halfAngle) {
    float s, c;
    MMI::Vu0SinCos(halfAngle, &s, &c);
    return {0.0f * s, 1.0f * s, 0.0f * s, c};
}
// the quaternion product the emitters write inline (q x a)
Quat Mul(const Quat& q, const Quat& a) {
    Quat r;
    r.x = (q.w * a.x + q.x * a.w + q.y * a.z) - q.z * a.y;
    r.y = (q.w * a.y + q.y * a.w + q.z * a.x) - q.x * a.z;
    r.z = (q.w * a.z + q.z * a.w + q.x * a.y) - q.y * a.x;
    r.w = ((q.w * a.w - q.x * a.x) - q.y * a.y) - q.z * a.z;
    return r;
}
AmbientTuning sTuning;
}  // namespace

AmbientTuning& Tuning() { return sTuning; }

// ---- CMshEmitter

bool MshEmitter::Setup(const EmitterRecord& r, const std::function<int(uint32_t)>& loadMesh) {
    alive = 0;
    maxCount = r.count;
    interval = r.interval;
    scale = r.scale;
    drawn = true;
    particles.assign(size_t(maxCount > 0 ? maxCount : 0), MshParticle{});
    for (int i = 0; i < 4; ++i) rgba[i] = r.rgba[i];
    meshes.clear();
    // strtok(names, ",;"): every mesh LoadMesh(null, CRC, false) finds
    size_t at = 0;
    const std::string& s = r.meshes;
    while (at < s.size()) {
        size_t e = s.find_first_of(",;", at);
        if (e == std::string::npos) e = s.size();
        if (e > at) {
            const int m = loadMesh ? loadMesh(CalcStrCRC(s.substr(at, e - at).c_str())) : -1;
            if (m >= 0) meshes.push_back(m);
        }
        at = e + 1;
    }
    return !meshes.empty();
}

void MshEmitter::SetSphere(const Vec3& c, float x, float y, float z) {
    // ZeroSphere::SetDimensions on an identity matrix moved to the area (its radius sqrt(x^2 + y^2 + z^2))
    centre = c;
    sphereDims[0] = x, sphereDims[1] = y, sphereDims[2] = z;
}

void MshEmitter::Render(scene::Scene& scene, const Mat4& camera,
                        const std::function<bool(const Vec3&, const Vec3&)>& visible) {
    drawn = false;
    const Vec3 cp = camera.Translation();
    const float dy = cp.y - centre.y, dx = cp.x - centre.x, dz = cp.z - centre.z;
    if (30.0f < std::sqrt(dx * dx + dy * dy + dz * dz)) {
        for (int i = 0; i < alive; ++i) particles[size_t(i)].alpha = 0.0f;
        return;
    }
    if (visible && !visible(centre, {sphereDims[0], sphereDims[1], sphereDims[2]})) return;
    drawn = true;
    if (!scene.Drawing()) return;
    Mat4 s;  // the identity with the mesh scale on the diagonal
    s.m[0][0] = s.m[0][0] * scale;
    s.m[1][1] = s.m[1][1] * scale;
    s.m[2][2] = s.m[2][2] * scale;
    const uint32_t rgb = uint32_t(uint8_t(int(rgba[0] * 255.0f))) << 16 | uint32_t(uint8_t(int(rgba[1] * 255.0f))) << 8 |
                         uint32_t(uint8_t(int(rgba[2] * 255.0f)));
    for (int i = Tuning().firstDrawn; i < alive; ++i) {
        const MshParticle& p = particles[size_t(i)];
        if (!p.active) continue;
        const uint32_t colour = uint32_t(uint8_t(int(p.alpha * rgba[3] * 255.0f))) << 24 | rgb;
        // ZeroMatrix(rotation, position), then scale x that; ZeroObject::Render(matrix, 0) with lighting set 0 (the
        // value SubmitObjects leaves in ZeroVideo +0x49e0: CSceneManager +0xc4)
        scene.SubmitDynamic(p.mesh, scene::Mul(s, scene::PoseMatrix(p.rot, p.pos)), colour, 0, p.which);
    }
}

void MshEmitter::UpdateEmitter(float dt) {
    const int n = alive;
    if (n < maxCount) {
        const float t = timer;
        timer = t - dt;
        if (t - dt < 0.0f) {
            alive = n + 1;
            SetupParticle(particles[size_t(n)]);
            timer = Rand() * interval;
        }
    }
}

bool MshEmitter::UpdateParticle(MshParticle& p, float dt) {
    if (!p.fadingIn) {
        p.alpha = p.alpha - Tuning().fadeOut * dt;
        if (p.alpha < 0.0f) {
            --alive;
            p = particles[size_t(alive)];
            return false;
        }
    } else {
        p.alpha = p.alpha + Tuning().fadeIn * dt;
        if (1.0f < p.alpha) p.alpha = 1.0f;
    }
    return true;
}

// ---- CLeafEmitter

bool LeafEmitter::Setup(const EmitterRecord& r, const std::function<int(uint32_t)>& loadMesh) {
    if (!MshEmitter::Setup(r, loadMesh)) return false;
    const float dx = std::fabs(r.dims[0]), dz = r.dims[2];
    origin = r.pos;
    radius = std::sqrt(dx * dx + std::fabs(dz) * std::fabs(dz));
    height = r.dims[1];
    const float half = height * 0.5f;
    SetSphere(Vec3{r.pos.x, r.pos.y + half, r.pos.z}, dx, half, radius + 3.0f);
    return true;
}

void LeafEmitter::SetupParticle(MshParticle& p) {
    p.which = render::newThing();
    const float half = radius * 0.5f;
    const float x = Rand() * radius - half;
    const float y = (Rand() - 0.5f) + height;
    const float z = Rand() * radius - half;
    p.pos = {x, y, z};
    if (p.pos.y < 0.0f) p.pos.y = 0.0f;
    const float d2 = p.pos.x * p.pos.x + p.pos.z * p.pos.z;
    if (radius * radius < d2) {
        const float f = radius * (1.0f / std::sqrt(d2));
        p.pos.z = p.pos.z * f;
        p.pos.x = p.pos.x * f;
    }
    p.mesh = meshes[size_t(RandInt() % uint32_t(meshes.size()))];
    p.pos = {p.pos.x + origin.x, p.pos.y + origin.y, p.pos.z + origin.z};
    const float r = Rand();
    p.rot = AboutY((r + r) * kPi * 0.5f);
    p.f30 = Rand() * -3.0f - 3.0f;
    p.f34 = Rand() + 0.2f;
    p.f2c = Rand() * kPi + 1.5707964f;
    const float last = Rand();
    p.active = true;
    p.vel = {};
    p.alpha = 0.0f;
    p.fadingIn = true;
    p.f30 = -(last * 3.0f + 3.0f);
}

bool LeafEmitter::Update(float dt, const Mat4& camera) {
    (void)camera;
    if (!drawn) return true;
    const Vec3 grav{0.0f, dt * -8.0f, 0.0f};
    Particle cp;  // one CParticle the winds move (constructed once: only its position is set per leaf)
    const auto& winds = ParticleManager::Get()->Winds();
    for (int i = 0; i < alive; ++i) {
        MshParticle& p = particles[size_t(i)];
        const Quat r = AboutY(p.f2c * dt * 0.5f);
        cp.pos = p.pos;
        for (const auto& w : winds) w->UpdateParticle(cp, p.f34);
        p.vel = p.vel + grav;
        const float v2 = Dot(p.vel, p.vel);
        if (0.0001f < v2) {
            const float k = p.f30 * dt * v2 * (1.0f / std::sqrt(v2));
            p.vel = p.vel + p.vel * k;
        }
        const Vec3 d{((cp.pos.x - p.pos.x) + p.vel.x) * dt, ((cp.pos.y - p.pos.y) + p.vel.y) * dt,
                     ((cp.pos.z - p.pos.z) + p.vel.z) * dt};
        p.pos = p.pos + d;
        if (origin.y < p.pos.y) {
            p.fadingIn = true;
            p.rot = Mul(p.rot, r);
        } else {
            // on the ground: the leaf stops falling and creeps back (the original subtracts dt from x and z when
            // it moved further than that)
            p.fadingIn = false;
            p.vel.y = 0.0f;
            p.pos.y = origin.y;
            if (d.x * d.x + d.z * d.z < dt) {
                p.pos.x = p.pos.x - d.x;
                p.pos.z = p.pos.z - d.z;
            } else {
                p.pos.z = p.pos.z - dt;
                p.pos.x = p.pos.x - dt;
            }
        }
        if (!UpdateParticle(p, dt)) --i;
    }
    UpdateEmitter(dt);
    return true;
}

// ---- CPaperEmitter

bool PaperEmitter::Setup(const EmitterRecord& r, const std::function<int(uint32_t)>& loadMesh) {
    if (!MshEmitter::Setup(r, loadMesh)) return false;
    const float dx = std::fabs(r.dims[0]), dz = std::fabs(r.dims[2]);
    sizeX = dx + dx;
    sizeZ = dz + dz;
    boxMin = {r.pos.x - dx, r.pos.y - 0.0f, r.pos.z - dz};
    boxMax = {r.pos.x + dx, r.pos.y + 0.0f, r.pos.z + dz};
    gustTimer = 0.0f;
    gustRadius = std::sqrt(dx * dx + dz * dz);
    alive = maxCount;
    push = {};
    drift = {};
    SetSphere(Vec3{r.pos.x, r.pos.y + 4.0f, r.pos.z}, dx, 4.0f, dz);
    UpdateWind(0.0f);
    for (int i = 0; i < alive; ++i) {
        SetupParticle(particles[size_t(i)], false);
        particles[size_t(i)].active = true;
    }
    return true;
}

void PaperEmitter::SetupParticle(MshParticle& p, bool atWindSide) {
    // the wind-side start (atWindSide: a spot on the side the type-1 winds blow from) is never asked for: Setup
    // and the vtable entry both pass false
    (void)atWindSide;
    p.which = render::newThing();
    const float a = Rand() * 0.6f;
    const float b = Rand();
    p.pos = {sizeX * (a + 0.2f), 0.0f, sizeZ * (b * 0.6f + 0.2f)};
    p.mesh = meshes[size_t(RandInt() % uint32_t(meshes.size()))];
    p.pos = p.pos + boxMin;
    const float r = Rand();
    p.rot = AboutY((r + r) * kPi * 0.5f);
    p.f30 = Rand() * 3.0f + 1.0f;
    p.f34 = Rand() * 0.5f + 0.4f;
    const float c = Rand();
    p.alpha = 1.0f;
    p.active = false;
    p.flip = 0.0f;
    p.f3c = 5.0f;
    p.fadingIn = true;
    p.f2c = (c + c) * kPi;
    const float s = Rand();
    p.vel = {};
    p.spin = (s + s) * kPi;
    p.axis[0] = 1.0f, p.axis[1] = 0.0f, p.axis[2] = 0.0f;
}

void PaperEmitter::UpdateWind(float dt) {
    // two CParticles at the origin: the type-1 winds move the first by one second, the type-2 winds the second
    Particle a, b;
    for (const auto& w : ParticleManager::Get()->Winds()) {
        if (w->type & 1)
            w->UpdateParticle(a, 1.0f);
        else if (w->type & 2)
            w->UpdateParticle(b, 1.0f);
    }
    push = a.pos;
    drift = (a.pos + b.pos) * dt;
    gustTimer = gustTimer - dt;
    if (gustTimer < 0.0f) {
        if (gustTimer < -3.0f) {
            gustTimer = Rand() * 5.0f + 4.0f;
            if (push.x * push.x + push.z * push.z < 0.001f) push = {1.0f, 0.0f, 1.0f};
            gustScale = {1.0f, 1.0f, 1.0f};
            const float rx = Rand(), rz = Rand();
            gustCentre = {(sizeX * rx + rx + rx) - 1.0f, 0.0f, (sizeZ * rz + rz + rz) - 1.0f};
            gustCentre = gustCentre + boxMin;
        } else {
            gustScale = {};
        }
    }
}

bool PaperEmitter::UpdateParticleBoundary(MshParticle& p, float dt) {
    const float soft = Tuning().boundary;
    const float nx = p.pos.x + p.vel.x * dt, nz = p.pos.z + p.vel.z * dt;
    float d = soft;
    if (p.vel.x < 0.0f)
        d = nx - boxMin.x;
    else if (0.0f < p.vel.x)
        d = boxMax.x - nx;
    if (d < soft) {
        p.vel.x = p.vel.x * (d / soft - 1.0f);
        if (0.0f <= p.f3c) p.f3c = p.f3c - dt;
    }
    d = soft;
    if (p.vel.z < 0.0f)
        d = nz - boxMin.z;
    else if (0.0f < p.vel.z)
        d = boxMax.z - nz;
    if (d < soft) {
        p.vel.z = p.vel.z * (d / soft - 1.0f);
        if (0.0f <= p.f3c) p.f3c = p.f3c - dt;
    }
    if ((p.pos.y + p.vel.y * dt) - boxMin.y < 0.0f) {
        const float s = std::sqrt(p.vel.x * p.vel.x + p.vel.z * p.vel.z);
        const float f = 1.0f < s ? 1.0f - 1.0f / s : 0.0f;
        p.vel.y = 0.0f;
        p.vel.x = p.vel.x * f;
        p.vel.z = p.vel.z * f;
        p.pos.y = boxMin.y;
        return true;
    }
    p.pos = p.pos + p.vel * dt;
    return false;
}

void PaperEmitter::UpdateParticleGust(MshParticle& p, float dt) {
    if (gustTimer <= 0.0f) return;
    const float dx = p.pos.x - gustCentre.x, dy = p.pos.y - gustCentre.y, dz = p.pos.z - gustCentre.z;
    float dist = std::sqrt(dx * dx + dz * dz);
    if (gustRadius < dist) return;
    float dirX, dirZ, k;
    if (dist < 0.001f) {
        k = 1.0f;
        dirX = 1.0f;
        dirZ = 0.0f;
    } else {
        // around the gust's centre and a little outwards
        const float inv = 1.0f / dist;
        const float ux = dx * inv, uz = dz * inv;
        k = ((gustRadius - dist) * 0.5f) / gustRadius + 0.5f;
        dirZ = -ux - uz * 0.2f;
        dirX = uz - ux * 0.2f;
    }
    if (gustTimer < 1.0f) k = k * gustTimer;
    float sa, ca, sb, cb;
    MMI::Vu0SinCos(p.f2c, &sa, &ca);
    MMI::Vu0SinCos(p.f2c * 5.0f, &sb, &cb);
    float lift = ca * 0.4f + 0.53f + sb * 0.07f;
    if (1.0f < dy) lift = lift / dy;
    k = k * dt;
    const AmbientTuning& t = Tuning();
    const float side = t.paperSide + t.paperSide;
    const float up = lift * (t.paperLift + t.paperLift + 0.5f);
    p.vel.x = p.vel.x + dirX * (t.paperWind + t.paperWind + lift * 0.8f) * k;
    p.vel.y = p.vel.y + up * k;
    p.vel.z = p.vel.z + dirZ * (side + up * 0.8f) * k;
}

bool PaperEmitter::Update(float dt, const Mat4& camera) {
    if (Tuning().paperPaused) return true;
    if (!drawn) {
        for (int i = 0; i < alive; ++i) particles[size_t(i)].active = true;
        return true;
    }
    UpdateWind(dt);
    const Vec3 camPos = camera.Translation(), front = camera.Row(0);
    Particle cp;
    const Vec3 grav{0.0f, dt * -3.0f, 0.0f};
    const auto& winds = ParticleManager::Get()->Winds();
    for (int i = 0; i < alive; ++i) {
        MshParticle& p = particles[size_t(i)];
        if (!p.active) {
            // a paper waits while the camera looks at it from close by
            const Vec3 d = p.pos - camPos;
            if (!(Dot(front, d) < 0.0f)) {
                if (!(400.0f < Dot(d, d))) continue;
                p.alpha = 0.0f;
            }
            p.active = true;
        }
        cp.pos = p.pos;
        cp.extVel = {};
        cp.time = 0.0f;
        for (const auto& w : winds)
            if ((w->type & 3) == 0) w->UpdateParticle(cp, p.f34 * dt);
        cp.extVel.y = cp.extVel.y * 0.2f;
        const Vec3 windDisp = cp.pos - p.pos;
        if (Dot(cp.extVel, cp.extVel) < 1e-05f) {
            p.vel = p.vel + grav;
            UpdateParticleGust(p, dt);
        }
        p.vel = p.vel + cp.extVel;
        if (!UpdateParticleBoundary(p, dt)) {
            float sa, ca;
            MMI::Vu0SinCos(p.f2c, &sa, &ca);
            float f = ca * 3.0f + sa * 0.6f + 2.0f;
            const float above = p.pos.y - boxMin.y;
            if (above < 0.2f) {
                const float k = above / 0.2f;
                f = f * k;
                p.flip = p.flip + f * dt;
                if (windDisp.y <= 0.0f) {
                    const float turns = std::floor(p.flip / 6.2831855f + 0.5f);
                    p.flip = p.flip * k + turns * 6.2831855f * (1.0f - k);
                }
            } else {
                p.flip = p.flip + f * dt;
            }
            p.spin = p.spin + f * dt;
            const Quat spinQ = AboutY(p.spin * 0.5f);
            float sf, cf;
            MMI::Vu0SinCos(p.flip * 0.5f, &sf, &cf);
            const Quat flipQ{-p.axis[2] * sf, sf * 0.0f, p.axis[0] * sf, cf};
            p.rot = Mul(spinQ, flipQ);
            p.fadingIn = true;
        } else {
            p.flip = 0.0f;
            p.rot = AboutY(p.spin * 0.5f);
            if (p.vel.y < 0.0f) p.vel.y = 0.0f;
            if (p.f3c < 0.0f) {
                p.f3c = p.f3c - dt;
                if (p.f3c < -5.0f) p.fadingIn = false;
            }
        }
        const float keep = 1.0f - dt;
        p.f2c = p.f2c + dt;
        p.vel = p.vel * keep;
        if (!UpdateParticle(p, dt)) --i;
    }
    UpdateEmitter(dt);
    return true;
}

std::unique_ptr<AmbientEffect> CreateMeshEmitter(const EmitterRecord& r, const std::function<int(uint32_t)>& loadMesh) {
    // CEmitter::ParseAndCreate: a failed Setup deletes the emitter
    if (r.type == kEmitterPaper) {
        auto e = std::make_unique<PaperEmitter>();
        if (e->Setup(r, loadMesh)) return e;
    } else if (r.type == kEmitterLeaves) {
        auto e = std::make_unique<LeafEmitter>();
        if (e->Setup(r, loadMesh)) return e;
    }
    return nullptr;
}

}  // namespace fsw::effects
