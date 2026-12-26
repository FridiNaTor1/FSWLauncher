// CLaserAim (see laser_aim.h)
#include "effects/laser_aim.h"

#include <cmath>

#include "game/ai.h"
#include "game/objects.h"
#include "game/physics.h"
#include "game/weapon.h"
#include "game/zero_world.h"
#include "mmi/trig.h"
#include "scene/material.h"

namespace fsw::effects {

using scene::Vec3;

namespace {

// gp-0x6984: each CLaserAim starts its noise phase 5 after the previous one (0 in the ELF's .sdata)
float sPhase = 0.0f;

// one octave: the cell (x >> shift, y >> shift) hashed at its corners (x 0xb57, y 0x9c7, xor, % 0xff, & mask), the
// corners weighted by the products of the squared distances to the opposite corner (>> drop)
int Octave(int x, int y, int shift, int mask, int drop) {
    const int x0 = (x >> shift) * 0xb57, x1 = x0 + 0xb57;
    const int y0 = (y >> shift) * 0x9c7, y1 = y0 + 0x9c7;
    const uint32_t fx = uint32_t(x & mask), fy = uint32_t(y & mask);
    const uint32_t gx = uint32_t(mask) - fx, gy = uint32_t(mask) - fy;
    const uint32_t w00 = gx * gx * gy * gy >> drop, w10 = fx * fx * gy * gy >> drop;
    const uint32_t w01 = gx * gx * fy * fy >> drop, w11 = fx * fx * fy * fy >> drop;
    auto h = [mask](int a, int b) { return uint32_t((a ^ b) % 0xff & mask); };
    return int(w00 * h(x0, y0) + w10 * h(x1, y0) + w01 * h(x0, y1) + w11 * h(x1, y1)) / int(w00 + w10 + w01 + w11);
}

// "LaserMat": ZeroStateGroup::Create(0xb0, {13 = 1, 14 = 5, 15 = 6, 20 = 1, 36 = 0, 6 = 1, 7 = 0}, g_TexStatesVColor)
constexpr scene::StatePair kLaserStates[] = {{scene::RS_ALPHABLEND, 1}, {scene::RS_SRCBLEND, 5},
                                            {scene::RS_DESTBLEND, 6},  {scene::RS_FOG, 1},
                                            {36, 0},                   {scene::RS_ZENABLE, 1},
                                            {scene::RS_ZWRITE, 0}};

}  // namespace

uint32_t Noise2DFast(int x, int y) {
    return uint32_t(Octave(x, y, 7, 0x7f, 6) + Octave(x, y, 6, 0x3f, 4) + Octave(x, y, 5, 0x1f, 2)) & 0xffu;
}

void LaserAimLink::SetTarget(const game::CAISoldier* actor) {
    if (!actor) return;
    target = actor;  // (the actor's vtable 0xbc: the soldier itself)
    sinceTarget = 0;
}

LaserAim::LaserAim(std::shared_ptr<LaserAimLink> link) : m_link(std::move(link)) {
    sPhase += 5.0f;
    m_link->time = sPhase;
}

std::shared_ptr<LaserAimLink> LaserAim::Create(game::CWeapon* weapon, game::ZeroWorld* world, int laser) {
    auto link = std::make_shared<LaserAimLink>();
    link->weapon = weapon;
    link->world = world;
    link->laser = laser;
    EffectsManager::Get()->Add(std::make_unique<LaserAim>(link));
    return link;
}

bool LaserAim::Update(float dt) {
    LaserAimLink& l = *m_link;
    if (!l.weapon) return false;  // (the port's weapons can go away before the effect list is cleared)
    if (l.laser < 0) return true;
    l.sinceTarget += dt;
    if (0.75f < l.sinceTarget) l.target = nullptr;
    float goal = 1.0f;
    if (0.5f < l.sinceTarget) {
        goal = 1.0f - (l.sinceTarget - 0.5f) / 0.75f;
        if (goal < 0.0f) goal = 0.0f;
        else if (1.0f < goal) goal = 1.0f;
    }
    if (l.intensity < goal) l.intensity = l.intensity * 0.9f + goal * 0.1f;
    const game::CHuman* body = l.target ? l.target->body : nullptr;
    float f = (!l.target || (body && 3 < body->bodyState)) ? l.intensity - dt * 0.4f : l.intensity + dt + dt;
    if (f < 0.0f) f = 0.0f;
    else if (0.98f < f) f = 0.98f;
    l.intensity = f;
    if (body && body->world && l.world) {
        // towards the target's GetBoneFromBodyPart(0) (collision bone 10's first object)
        const int bone = body->collBones[10].a;
        const Vec3 b = bone >= 0 ? body->world->World(bone).Translation() : Vec3{};
        const Vec3 d = b - l.world->World(l.laser).Translation();
        const float len = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
        const float inv = len != 0.0f ? 1.0f / len : 0.0f;
        l.targetDir.x = l.targetDir.x * 0.9f + d.x * inv * 0.1f;
        l.targetDir.y = l.targetDir.y * 0.9f + d.y * inv * 0.1f;
        l.targetDir.z = l.targetDir.z * 0.9f + d.z * inv * 0.1f;
    }
    l.time += dt * game::CPhysicsManager::TimeScale();
    return true;
}

void LaserAim::PrepareRender() {
    m_strip.clear();
    const LaserAimLink& l = *m_link;
    if (!l.weapon || !l.world || l.laser < 0) return;
    // the owner's soldier: shown (+0x64 bit 1) and not reloading; drawn while he has a fire sector cone (+0x140
    // bit 0) or a living target (its body state below 4)
    const game::CAISoldier* soldier = l.weapon->owner ? l.weapon->owner->aiSoldier : nullptr;
    bool cone = false;
    if (soldier) {
        if (!(soldier->actorFlags & 2)) return;
        if (soldier->body && (soldier->body->IsQueuedTrigger(9) || soldier->body->IsQueuedTrigger(10) ||
                              soldier->body->IsQueuedTrigger(11)))
            return;  // CAISoldier::IsReloading 0x24b350
        cone = soldier->coneOn;
    }
    if (!cone && !(l.target && l.target->body && l.target->body->bodyState < 4)) return;
    // the aim: the laser object's x axis blended with the target direction by the intensity, normalised
    const scene::Mat4& m = l.world->World(l.laser);
    const Vec3 row0 = m.Row(0);
    const Vec3 start = m.Translation();
    const float k = l.intensity, rest = 1.0f - k;
    Vec3 dir = {l.targetDir.x * k + row0.x * rest, l.targetDir.y * k + row0.y * rest, l.targetDir.z * k + row0.z * rest};
    const float dl = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
    const float di = dl != 0.0f ? 1.0f / dl : 0.0f;
    dir = {dir.x * di, dir.y * di, dir.z * di};
    if (!(0.8f <= dir.x * row0.x + dir.y * row0.y + dir.z * row0.z)) return;
    Vec3 end = {start.x + dir.x * 100.0f, start.y + dir.y * 100.0f, start.z + dir.z * 100.0f};
    // CHavokUtils::CastRay(flags 3); then CPhysicsManager::CharactersTraceLine, the nearer of the two
    uint32_t material = 0;
    Vec3 hit, normal;
    bool struck = game::CHavokUtils::CastRay(start, end, &material, &hit, &normal, nullptr, 3);
    if (struck) end = hit;
    {
        // a character on the way (to the level's hit or the 100 m end): its point when nearer than the end
        Vec3 onChar;
        float fraction = 0;
        int part = 0;
        if (game::CPhysicsManager::CharactersTraceLine(start, end, onChar, fraction, part)) {
            const Vec3 a = onChar - start, b = end - start;
            if (a.x * a.x + a.y * a.y + a.z * a.z < b.x * b.x + b.y * b.y + b.z * b.z) {
                end = onChar;
                struck = true;
            }
        }
    }
    const Vec3 seg = end - start;
    const float len = std::sqrt(seg.x * seg.x + seg.y * seg.y + seg.z * seg.z);
    if (!(0.1f <= len)) return;
    int n = int(len + len) + 2;
    if (n < 2) n = 2;
    else if (0x80 < n) n = 0x80;
    // the far end's width: grows with the camera's distance from it, only on a hit
    const Vec3 cam = EffectsManager::Get()->Listener();
    const Vec3 ce = cam - end;
    const float endWidth = struck ? std::sqrt((std::sqrt(ce.x * ce.x + ce.y * ce.y + ce.z * ce.z) + 2.0f) / 3000.0f)
                                  : 0.0f;
    // the noise's offset: VU0 sin of the phase x 350
    float s, c;
    MMI::Vu0SinCos(l.time, &s, &c);
    const float offset = s * 350.0f;
    std::vector<uint8_t> alpha(static_cast<size_t>(n));
    m_strip.resize(size_t(n) * 4);
    auto at = [&](int i) {
        float t = i == n - 1 ? float(n - 2) + 0.9f : float(i);
        t = t / float(n - 1);
        return Vec3{start.x + dir.x * len * t, start.y + dir.y * len * t, start.z + dir.z * len * t};
    };
    auto colour = [&](int i) { return uint32_t(alpha[size_t(i)]) << 24 | 0x00ff1414u; };
    // the vertical ribbon, near to far
    for (int i = 0; i < n; ++i) {
        const float w = i == n - 1 ? endWidth : 0.025f;
        const Vec3 p = at(i);
        if (i == n - 1) {
            alpha[size_t(i)] = 0xff;
        } else {
            const uint32_t v = Noise2DFast(int(offset + p.x * 250.0f), int(offset + p.z * 250.0f)) & 0xffu;
            alpha[size_t(i)] = uint8_t(v * v >> 9);
        }
        scene::ImmediateVertex& a = m_strip[size_t(i) * 2];
        scene::ImmediateVertex& b = m_strip[size_t(i) * 2 + 1];
        a.pos = {p.x, p.y - w * 0.5f, p.z};
        b.pos = {p.x, p.y - w * 0.5f + w, p.z};
        a.colour = b.colour = colour(i);
    }
    // the horizontal ribbon, far to near, across normalize(dir x (0, 1, 0))
    Vec3 side = {dir.z, 0.0f, -dir.x};
    const float sl = std::sqrt(side.x * side.x + side.z * side.z);
    const float si = sl != 0.0f ? 1.0f / sl : 0.0f;
    side = {side.x * si, 0.0f, side.z * si};
    size_t o = size_t(n) * 2;
    for (int i = n - 1; i >= 0; --i) {
        const float w = i == n - 1 ? endWidth : 0.025f;
        const Vec3 p = at(i);
        const Vec3 d = {side.x * w, side.y * w, side.z * w};
        scene::ImmediateVertex& a = m_strip[o++];
        scene::ImmediateVertex& b = m_strip[o++];
        a.pos = {p.x - d.x * 0.5f, p.y - d.y * 0.5f, p.z - d.z * 0.5f};
        b.pos = {a.pos.x + d.x, a.pos.y + d.y, a.pos.z + d.z};
        a.colour = b.colour = colour(i);
    }
}

void LaserAim::Render(scene::Scene& scene, render::DisplayList& list, scene::RenderStats* st) const {
    // ZeroVideo::SetMatrices(identity), PS2VertexRecord::Render(descriptor, LaserMat, 0)
    if (m_strip.empty()) return;
    const render::MovingScope moving(list, m_which);
    scene.RenderColourStrip(m_strip.data(), m_strip.size(), 0xb0, kLaserStates,
                            int(sizeof kLaserStates / sizeof kLaserStates[0]), list, st);
}

}  // namespace fsw::effects
