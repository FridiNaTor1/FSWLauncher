#include "effects/marks.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

#include "game/physics.h"
#include "interface/crc.h"
#include "managers/random_manager.h"

namespace fsw::effects {

using scene::Mat4;
using scene::Vec3;

namespace {
float Rand() { return CRandomManager::Get()->GetEffectsRand()->GetRandFloat(); }
float Len(const Vec3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }
// the VU0 outer product (vopmula / vopmsub) as the shell's constructor uses it: a x b
Vec3 Outer(const Vec3& a, const Vec3& b) { return {a.y * b.z - b.y * a.z, a.z * b.x - b.z * a.x, a.x * b.y - b.x * a.y}; }
void SetRow(Mat4* m, int r, const Vec3& v, float w) { m->m[r][0] = v.x, m->m[r][1] = v.y, m->m[r][2] = v.z, m->m[r][3] = w; }
// the shells' sine / cosine series (Update writes them inline)
float SinSeries(float x) {
    const float x2 = x * x;
    return x * (1.0f - x2 * (x2 * (0.008333334f - x2 * 0.0001984127f) + 0.16666667f));
}
float CosSeries(float x) {
    const float x2 = x * x;
    return 1.0f - x2 * (x2 * (0.041666668f - x2 * 0.0013888889f) + 0.5f);
}
}  // namespace

const char* ScorchmarkBase(int i) {
    static const char* const k[7] = {"decal_metal",        "decal_wall_light", "decal_wall_dark", "decal_wall_yellowish",
                                     "decal_wall_reddish", "decal_marble",     "decal_wood"};
    return i >= 0 && i < 7 ? k[i] : nullptr;
}

int ScorchmarkSurface(const scene::Scene& scene, int i) {
    const char* base = ScorchmarkBase(i / 3);
    if (!base || i < 0) return -1;
    char name[64];
    std::snprintf(name, sizeof name, "%s%d", base, i % 3 + 1);
    const uint32_t id = CalcStrID(name);
    for (size_t s = 0; s < scene.surfaceNames.size(); ++s)
        if (scene.surfaceNames[s] == id) return int(s);
    return -1;
}

int ScorchmarkGroup(int material) {
    switch (material) {
    case 1: case 2: return 0;
    case 0: case 4: case 0xc: return 3;
    case 5: case 0xd: return 6;
    case 7: return 9;
    case 6: return 12;
    case 10: return 15;
    case 8: case 9: return 18;
    default: return -1;  // 3, 0xb and others: no mark
    }
}

Mat4 Inverse4(const Mat4& a) {
    const float* p = &a.m[0][0];
    float inv[16];
    inv[0] = p[5] * p[10] * p[15] - p[5] * p[11] * p[14] - p[9] * p[6] * p[15] + p[9] * p[7] * p[14] + p[13] * p[6] * p[11] - p[13] * p[7] * p[10];
    inv[4] = -p[4] * p[10] * p[15] + p[4] * p[11] * p[14] + p[8] * p[6] * p[15] - p[8] * p[7] * p[14] - p[12] * p[6] * p[11] + p[12] * p[7] * p[10];
    inv[8] = p[4] * p[9] * p[15] - p[4] * p[11] * p[13] - p[8] * p[5] * p[15] + p[8] * p[7] * p[13] + p[12] * p[5] * p[11] - p[12] * p[7] * p[9];
    inv[12] = -p[4] * p[9] * p[14] + p[4] * p[10] * p[13] + p[8] * p[5] * p[14] - p[8] * p[6] * p[13] - p[12] * p[5] * p[10] + p[12] * p[6] * p[9];
    inv[1] = -p[1] * p[10] * p[15] + p[1] * p[11] * p[14] + p[9] * p[2] * p[15] - p[9] * p[3] * p[14] - p[13] * p[2] * p[11] + p[13] * p[3] * p[10];
    inv[5] = p[0] * p[10] * p[15] - p[0] * p[11] * p[14] - p[8] * p[2] * p[15] + p[8] * p[3] * p[14] + p[12] * p[2] * p[11] - p[12] * p[3] * p[10];
    inv[9] = -p[0] * p[9] * p[15] + p[0] * p[11] * p[13] + p[8] * p[1] * p[15] - p[8] * p[3] * p[13] - p[12] * p[1] * p[11] + p[12] * p[3] * p[9];
    inv[13] = p[0] * p[9] * p[14] - p[0] * p[10] * p[13] - p[8] * p[1] * p[14] + p[8] * p[2] * p[13] + p[12] * p[1] * p[10] - p[12] * p[2] * p[9];
    inv[2] = p[1] * p[6] * p[15] - p[1] * p[7] * p[14] - p[5] * p[2] * p[15] + p[5] * p[3] * p[14] + p[13] * p[2] * p[7] - p[13] * p[3] * p[6];
    inv[6] = -p[0] * p[6] * p[15] + p[0] * p[7] * p[14] + p[4] * p[2] * p[15] - p[4] * p[3] * p[14] - p[12] * p[2] * p[7] + p[12] * p[3] * p[6];
    inv[10] = p[0] * p[5] * p[15] - p[0] * p[7] * p[13] - p[4] * p[1] * p[15] + p[4] * p[3] * p[13] + p[12] * p[1] * p[7] - p[12] * p[3] * p[5];
    inv[14] = -p[0] * p[5] * p[14] + p[0] * p[6] * p[13] + p[4] * p[1] * p[14] - p[4] * p[2] * p[13] - p[12] * p[1] * p[6] + p[12] * p[2] * p[5];
    inv[3] = -p[1] * p[6] * p[11] + p[1] * p[7] * p[10] + p[5] * p[2] * p[11] - p[5] * p[3] * p[10] - p[9] * p[2] * p[7] + p[9] * p[3] * p[6];
    inv[7] = p[0] * p[6] * p[11] - p[0] * p[7] * p[10] - p[4] * p[2] * p[11] + p[4] * p[3] * p[10] + p[8] * p[2] * p[7] - p[8] * p[3] * p[6];
    inv[11] = -p[0] * p[5] * p[11] + p[0] * p[7] * p[9] + p[4] * p[1] * p[11] - p[4] * p[3] * p[9] - p[8] * p[1] * p[7] + p[8] * p[3] * p[5];
    inv[15] = p[0] * p[5] * p[10] - p[0] * p[6] * p[9] - p[4] * p[1] * p[10] + p[4] * p[2] * p[9] + p[8] * p[1] * p[6] - p[8] * p[2] * p[5];
    const float det = p[0] * inv[0] + p[1] * inv[4] + p[2] * inv[8] + p[3] * inv[12];
    Mat4 r;
    if (std::fabs(det) < 1.1920929e-07f) return r;
    const float k = 1.0f / det;
    for (int i = 0; i < 16; ++i) r.m[i >> 2][i & 3] = inv[i] * k;
    return r;
}

bool Scorchmark::Update(float dt) {
    if (active && fading) {
        time = time - dt;
        if (time <= 0.0f) {
            fading = false;
            active = false;
            return false;
        }
    }
    return true;
}

// ---- CShellCase

ShellCase::ShellCase(const Vec3& p, const Vec3& dir, const Vec3& v, float speed) {
    // the matrix: x along the direction, z = direction x up (x (0.1, 1, 0), then (0.1, 1.1, 0) when parallel), y = z x x
    const float dl = Len(dir);
    const Vec3 x{dir.x * (1.0f / dl), dir.y * (1.0f / dl), dir.z * (1.0f / dl)};
    Vec3 c = Outer(dir, Vec3{0.0f, 1.0f, 0.0f});
    if (c.x == 0.0f && c.y == 0.0f && c.z == 0.0f) {
        c = Outer(dir, Vec3{0.1f, 1.0f, 0.0f});
        if (c.x == 0.0f && c.y == 0.0f && c.z == 0.0f) c = Outer(dir, Vec3{0.1f, 1.1f, 0.0f});
    }
    const float cl = Len(c);
    c = {c.x * (1.0f / cl), c.y * (1.0f / cl), c.z * (1.0f / cl)};
    const Vec3 y = Outer(c, x);
    SetRow(&matrix, 0, x, 0.0f);
    SetRow(&matrix, 1, y, 0.0f);
    SetRow(&matrix, 2, c, 0.0f);
    SetRow(&matrix, 3, Vec3{}, 1.0f);
    pos = p;
    vel = v;
    float r = Rand();
    vel.x = vel.x + ((r - 0.5f) + (r - 0.5f)) / 2.5f;
    r = Rand();
    vel.y = vel.y + ((r - 0.5f) + (r - 0.5f)) / 3.5f;
    r = Rand();
    vel.z = vel.z + ((r - 0.5f) + (r - 0.5f)) / 2.5f;
    r = Rand();
    float s = speed + ((r - 0.5f) + (r - 0.5f)) * 0.25f;
    const float vl = Len(vel);
    s = vl == 0.0f ? s * 0.0f : (1.0f / vl) * s;
    vel = vel * s;
    impulse = {};
    NewRotations(0.1f);
    life = 2.0f;
    airborne = true;
    resting = false;
    restCount = 0;
}

void ShellCase::NewRotations(float f) {
    const float k = f + f;
    spin[0] = (Rand() - 0.5f) * k;
    spin[1] = (Rand() - 0.5f) * k;
    spin[2] = (Rand() - 0.5f) * k;
}

void ShellCase::OnImpulse() {
    NewRotations(5.0f);
    vel.x = vel.x * 0.75f;
    vel.z = vel.z * 0.75f;
    // (the bounce sound 0x44b7ceb3 at the shell, every tenth while +0xa4 bit 0 is set: the sound task; Evolve clears
    // that bit before it calls this, so it never plays)
}

void ShellCase::Fly(float dt) {
    pos = pos + vel * dt + impulse;
    impulse = {};
    vel.y = vel.y + dt * -2.0f;
}

// Evolve's second half: the last step went from `old` through a surface at `hit`
void ShellCase::Bounce(const Vec3& old, const Vec3& hit, const Vec3& n) {
    known = 0;
    const Vec3 d = pos - old;
    float k = n.x * d.x + n.y * d.y + n.z * d.z;
    if (!(k <= 0.0f)) return;
    k = -k;
    const Vec3 target = pos + n * k;
    const float vn = -(n.x * vel.x + n.y * vel.y + n.z * vel.z);
    const Vec3 dv = n * vn;
    vel = {vel.x + (dv.x + dv.x) * 0.6f, vel.y + (dv.y + dv.y) * 0.6f, vel.z + (dv.z + dv.z) * 0.6f};
    airborne = false;
    if (n.y <= 0.8f || 0.010000001f <= vel.x * vel.x + vel.y * vel.y + vel.z * vel.z) {
        pos = hit + n * 0.001f;
        impulse = target - pos;
        OnImpulse();
    } else {
        resting = true;
    }
}

// One ray along the chord of the next updates' way, from which it bends by less than 2 cm
void ShellCase::LookAhead(float dt) {
    Vec3 to = pos + impulse, v = vel;
    for (int i = 0; i < updatesPerRay; ++i) to = to + v * dt, v.y += dt * -2.0f;
    known = float(updatesPerRay) * dt;
    meets = game::CHavokUtils::CastRay(pos, to, nullptr, &surface, &normal, nullptr, 3);
}

bool ShellCase::Evolve(float dt, bool rayTick) {
    const Vec3 old = pos;
    if (resting) {
        const uint8_t c = restCount++;
        if (c <= 0xf) return true;
        if (!rayTick) {
            skipped += dt;
            return true;
        }
        Fly(dt + std::exchange(skipped, 0.0f));
        resting = !game::CHavokUtils::CastRay(old, pos, nullptr, nullptr, nullptr, nullptr, 3);
        if (updatesPerRay > 1) restCount = 0;
        return true;
    }
    const bool ahead = updatesPerRay > 1;
    if (ahead && known < dt * 0.5f) LookAhead(dt);
    Fly(dt);
    if (pos.y < -10.0f) return false;
    Vec3 hit = pos, n{0.0f, 1.0f, 0.0f};
    if (!ahead) {
        if (game::CHavokUtils::CastRay(old, pos, nullptr, &hit, &n, nullptr, 3)) Bounce(old, hit, n);
        return true;
    }
    known -= dt;
    const float before = scene::Dot(normal, old - surface), after = scene::Dot(normal, pos - surface);
    if (meets && after <= 0) Bounce(old, before > after ? old + (pos - old) * std::max(0.0f, before / (before - after)) : old, normal);
    return true;
}

bool ShellCase::Update(float dt, bool ageing, bool rayTick) {
    if (!Evolve(dt, rayTick)) return false;
    if (!resting) {
        // a small rotation by the spins (x dt), applied after the current one: matrix = matrix x R
        const float b = spin[1] * dt, c = spin[2] * dt, a = spin[0] * dt;
        const float s1 = SinSeries(b), c1 = CosSeries(b), s2 = SinSeries(c), c2 = CosSeries(c);
        const float s3 = SinSeries(a), c3 = CosSeries(a);
        Mat4 R;
        SetRow(&R, 0, Vec3{c1 * c2, c3 * c1 * s2 + s3 * s1, s3 * c1 * s2 - c3 * s1}, 0.0f);
        SetRow(&R, 1, Vec3{-s2, c3 * c2, s3 * c2}, 0.0f);
        SetRow(&R, 2, Vec3{s1 * c2, c3 * s1 * s2 - s3 * c1, s3 * s1 * s2 + c3 * c1}, 0.0f);
        SetRow(&R, 3, Vec3{}, 1.0f);
        matrix = scene::Mul(matrix, R);
        SetRow(&matrix, 3, pos, 1.0f);
        const float k = 1.0f - dt * 0.1f;
        spin[0] = spin[0] * k, spin[1] = spin[1] * k, spin[2] = spin[2] * k;
    }
    // only the shells beyond the newest 75 age (2 s); the others stay until they fall below y = -10
    if (!ageing && (airborne || life == 2.0f)) return true;
    life = life - dt;
    return 0.0f < life;
}

uint8_t ShellCase::Alpha() const { return uint8_t(int((1.0f <= life ? 1.0f : life) * 255.0f)); }

}  // namespace fsw::effects
