#include "game/window_object.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "dev_switch.h"
#include "effects/effects_manager.h"
#include "game/zero_world.h"
#include "interface/crc.h"
#include "managers/random_manager.h"
#include "mmi/system.h"
#include "mmi/trig.h"
#include "sound/sound_engine.h"

namespace fsw::game {
using scene::Vec3;
using scene::Mat4;

namespace {

float Length(const Vec3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }

// 1 / |v| x v, the zero vector left as it is (ZeroVector3::Normalize's 0 guard)
Vec3 Unit(const Vec3& v) {
    const float l = Length(v);
    const float k = l != 0.0f ? 1.0f / l : 0.0f;
    return {v.x * k, v.y * k, v.z * k};
}

// the world centroid of three local vertices (the sum of the first two, then the third, x 0.33333334)
Vec3 Centroid(const Vec3& a, const Vec3& b, const Vec3& c) {
    const Vec3 s = (a + b) + c;
    return {s.x * 0.33333334f, s.y * 0.33333334f, s.z * 0.33333334f};
}

// CPhysicalWorld's particle group list (AddParticleGroup / RemoveParticleGroup)
// Never destroyed: a window that outlives main removes its group in its destructor at exit (see registry() in
// ragdoll.cpp).
std::vector<CWindowParticleGroup*>& Groups() {
    static auto* groups = new std::vector<CWindowParticleGroup*>;
    return *groups;
}

// DAT_004fe9e0: Tesselate's eight texture triangles over the four quarters of the shatter texture (u0 v0 u1 v1 u2 v2)
constexpr float kShardUV[8][6] = {
    {0.0f, 0.0f, 0.5f, 0.5f, 0.0f, 0.5f}, {0.0f, 0.0f, 0.5f, 0.0f, 0.5f, 0.5f},
    {0.5f, 0.0f, 1.0f, 0.5f, 0.5f, 0.5f}, {0.5f, 0.0f, 1.0f, 0.0f, 1.0f, 0.5f},
    {0.5f, 0.5f, 1.0f, 1.0f, 0.5f, 1.0f}, {0.5f, 0.5f, 1.0f, 0.5f, 1.0f, 1.0f},
    {0.0f, 0.5f, 0.5f, 1.0f, 0.0f, 1.0f}, {0.0f, 0.5f, 0.5f, 0.5f, 0.5f, 1.0f},
};

}  // namespace

void EvolveParticleGroups(float dt) {
    // CPhysicalWorld::Evolve: each group's Evolve (vtable +0x14) in list order
    for (CWindowParticleGroup* g : Groups()) g->Evolve(dt);
}

// ---- COriMassParticle

// CMassParticle::CMassParticle 0x30b7e0 (mass, the visual: the three vertex pointers, type 2) and COriMassParticle
// 0x30bf88 (spin damping 1, +0xc0 0.02)
COriMassParticle::COriMassParticle(Vertex* v0, Vertex* v1, Vertex* v2, float m) : mass(m), invMass(1.0f / m) {
    verts[0] = v0, verts[1] = v1, verts[2] = v2;
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) rotation.m[r][c] = 0;
}

void COriMassParticle::AddForce(const Vec3& f) {
    if (delay <= 0.0f) force = force + f;
}

void COriMassParticle::BaseAddImpulse(const Vec3& i) {
    if (delay > 0.0f) return;
    momentum = momentum + i;
    vel = momentum * invMass;
    settled = false;
}

// AddImpulse 0x30c3b8: the base impulse, then a spin about each axis of GetRand() % int(max(1, |impulse / mass|^2 x
// 0.02 x 20)) rad/s (unsigned remainder; one GetRand each for x, y, z)
void COriMassParticle::AddImpulse(const Vec3& i) {
    BaseAddImpulse(i);
    const Vec3 v = i * invMass;
    float f = (v.x * v.x + v.y * v.y + v.z * v.z) * spinScale * 20.0f;
    if (f < 1.0f) f = 1.0f;
    const uint32_t n = uint32_t(int(f));
    ZeroRandom& rnd = *CRandomManager::Get()->GetEffectsRand();
    const float sx = float(rnd.GetRand() % n);
    const float sy = float(rnd.GetRand() % n);
    const float sz = float(rnd.GetRand() % n);
    spin.x += sx;
    spin.y += sy;
    spin.z += sz;
}

// CMassParticle::Evolve 0x30b8c8: nothing once settled; the start delay runs out first (a negative rest is cleared);
// then while it moves faster than the rest speed or is off the ground: the last position kept, Euler (momentum +=
// force dt, position += velocity dt), velocity = momentum / mass, the horizontal momentum damped by (1 - 0.3 dt),
// the force reset to gravity (0, -5 m, 0); else settled (UpdateVisualObj(null): nothing for type 2)
void COriMassParticle::BaseEvolve(float dt) {
    if (settled) return;
    if (0.0f < delay) {
        delay -= dt;
        return;
    }
    if (delay < 0.0f) delay = 0;
    if (restSpeed <= Length(vel) || !onGround) {
        lastPos = pos;
        momentum = momentum + force * dt;  // ODEDeriveStatesEuler 0x30bcf8
        pos = pos + vel * dt;
        vel = momentum * invMass;  // CalculateAuxilaries 0x30bdb0
        const float damp = 1.0f - dt * 0.29999998f;
        force = {};
        momentum.z *= damp;
        momentum.x *= damp;
        AddForce({0.0f, mass * -5.0f, 0.0f});
    } else {
        settled = true;
    }
}

// 0x30bff8: while moving the angles advance and the frame's turn is built from the sines / cosines (Vu0_SinCos) of
// spin x dt (z, x, y), the spin damped by (1 - 1 x dt); a settled particle stops spinning
void COriMassParticle::Evolve(float dt) {
    BaseEvolve(dt);
    if (settled) {
        spin = {};
        return;
    }
    angle = angle + spin * dt;
    float as, ac, bs, bc, gs, gc;
    MMI::Vu0SinCos(spin.z * dt, &as, &ac);
    MMI::Vu0SinCos(spin.x * dt, &bs, &bc);
    MMI::Vu0SinCos(spin.y * dt, &gs, &gc);
    const float f2 = bc * gs, f1 = bs * gs;
    rotation.m[0][0] = bc * gc;
    rotation.m[0][1] = ac * f2 + as * bs;
    rotation.m[0][2] = as * f2 - ac * bs;
    rotation.m[0][3] = 0;
    rotation.m[1][0] = -gs;
    rotation.m[1][1] = ac * gc;
    rotation.m[1][2] = as * gc;
    rotation.m[1][3] = 0;
    rotation.m[2][0] = bs * gc;
    rotation.m[2][1] = ac * f1 - as * bc;
    rotation.m[2][2] = as * f1 + ac * bc;
    rotation.m[2][3] = 0;
    rotation.m[3][0] = rotation.m[3][1] = rotation.m[3][2] = 0;
    rotation.m[3][3] = 1;
    const float k = 1.0f - spinDamping * dt;
    spin.x *= k;
    spin.y *= k;
    spin.z *= k;
}

// 0x30c5c8 (type 2, with the object's world matrix): the vertices moved so their centroid is the particle's position
// in the object's frame, the turn's rows made orthonormal again (row 0 normalised, row 2 without its row 0 part and
// normalised, row 1 = row 2 x row 0), then each vertex turned about the centroid
void COriMassParticle::UpdateVisualObj(const Mat4* world) {
    if (settled || !world) return;
    const Vec3 d = pos - world->Translation();
    const Vec3 local = {d.x * world->m[0][0] + d.y * world->m[0][1] + d.z * world->m[0][2],
                        d.x * world->m[1][0] + d.y * world->m[1][1] + d.z * world->m[1][2],
                        d.x * world->m[2][0] + d.y * world->m[2][1] + d.z * world->m[2][2]};
    Vec3& p0 = verts[0]->pos;
    Vec3& p1 = verts[1]->pos;
    Vec3& p2 = verts[2]->pos;
    const Vec3 shift = {local.x - (p0.x + p1.x + p2.x) * 0.33333334f, local.y - (p0.y + p1.y + p2.y) * 0.33333334f,
                        local.z - (p0.z + p1.z + p2.z) * 0.33333334f};
    p0 = p0 + shift;
    p1 = p1 + shift;
    p2 = p2 + shift;
    const Vec3 c = {(p0.x + 0.0f + p1.x + p2.x) * 0.33333334f, (p0.y + 0.0f + p1.y + p2.y) * 0.33333334f,
                    (p0.z + 0.0f + p1.z + p2.z) * 0.33333334f};
    const Vec3 r[3] = {p0 - c, p1 - c, p2 - c};
    Vec3 row0 = Unit(rotation.Row(0));
    Vec3 row2 = rotation.Row(2);
    const float k = Dot(row2, row0);
    row2 = Unit(row2 - row0 * k);
    const Vec3 row1 = {row2.y * row0.z - row2.z * row0.y, row2.z * row0.x - row2.x * row0.z,
                       row2.x * row0.y - row2.y * row0.x};
    const Vec3* const rows[3] = {&row0, &row1, &row2};
    for (int i = 0; i < 3; ++i) {
        rotation.m[i][0] = rows[i]->x;
        rotation.m[i][1] = rows[i]->y;
        rotation.m[i][2] = rows[i]->z;
    }
    const Vec3 t = rotation.Row(3);
    Vec3* out[3] = {&p0, &p1, &p2};
    for (int i = 0; i < 3; ++i) {
        const Vec3& v = r[i];
        *out[i] = {c.x + v.x * row0.x + v.y * row1.x + v.z * row2.x + t.x,
                   c.y + v.x * row0.y + v.y * row1.y + v.z * row2.y + t.y,
                   c.z + v.x * row0.z + v.y * row1.z + v.z * row2.z + t.z};
    }
}

// ---- CWindowParticleGroup

bool CWindowParticleGroup::CastRay(const Vec3& from, const Vec3& to, Vec3* hit, Vec3* normal) const {
    const float g = groundY;
    if (from.y < g || g < to.y || from.y == to.y) return false;
    const float t = (from.y - g) / (from.y - to.y);
    if (hit) *hit = {from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t, from.z + (to.z - from.z) * t};
    if (normal) *normal = {0.0f, 1.0f, 0.0f};
    return true;
}

void CWindowParticleGroup::Evolve(float dt) {
    settled = true;
    const float step = dt * timeScale;
    // the particles (the last added first): Evolve, UpdateVisualObj with the object's world matrix, the shard's
    // normal (v2 - v0) x (v1 - v0) into its three vertices
    for (auto it = particles.rbegin(); it != particles.rend(); ++it) {
        COriMassParticle& p = **it;
        p.Evolve(step);
        p.UpdateVisualObj(&world->World(object));
        const Vec3& v0 = p.verts[0]->pos;
        const Vec3 a = p.verts[2]->pos - v0, b = p.verts[1]->pos - v0;
        const Vec3 n = {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
        for (auto* v : p.verts) v->normal = n;
        if (!p.settled) settled = false;
    }
    // the bounds of the particles in the object's frame: each axis' larger magnitude (at least 0.15) and the radius,
    // the object's +0x60..+0x6c
    Vec3 lo = {3.4028235e38f, 3.4028235e38f, 3.4028235e38f}, hi = {-3.4028235e38f, -3.4028235e38f, -3.4028235e38f};
    for (auto it = particles.rbegin(); it != particles.rend(); ++it) {
        const Mat4& w = world->World(object);
        const Vec3 d = (*it)->pos - w.Translation();
        const Vec3 l = {d.x * w.m[0][0] + d.y * w.m[0][1] + d.z * w.m[0][2],
                        d.x * w.m[1][0] + d.y * w.m[1][1] + d.z * w.m[1][2],
                        d.x * w.m[2][0] + d.y * w.m[2][1] + d.z * w.m[2][2]};
        if (!(lo.x <= l.x)) lo.x = l.x;
        if (l.y < lo.y) lo.y = l.y;
        if (l.z < lo.z) lo.z = l.z;
        if (hi.x < l.x) hi.x = l.x;
        if (hi.y < l.y) hi.y = l.y;
        if (hi.z < l.z) hi.z = l.z;
    }
    float dims[3];
    dims[0] = std::fabs(hi.x) < std::fabs(lo.x) ? std::fabs(lo.x) : std::fabs(hi.x);
    dims[1] = std::fabs(hi.y) < std::fabs(lo.y) ? std::fabs(lo.y) : std::fabs(hi.y);
    dims[2] = std::fabs(hi.z) < std::fabs(lo.z) ? std::fabs(lo.z) : std::fabs(hi.z);
    for (float& d : dims)
        if (d < 0.15f) d = 0.15f;
    scene::Node& node = world->NodeAt(object);
    std::memcpy(node.dims, dims, sizeof dims);
    node.radius = std::sqrt(dims[0] * dims[0] + dims[1] * dims[1] + dims[2] * dims[2]);
    // the ground: each moving particle's step from its last position
    for (auto it = particles.rbegin(); it != particles.rend(); ++it) {
        COriMassParticle& p = **it;
        if (p.settled) continue;
        Vec3 hit, n;
        if (!CastRay(p.lastPos, p.pos, &hit, &n)) {
            p.onGround = false;
            continue;
        }
        if (0.2f < std::fabs(n.y)) p.onGround = true;
        // the momentum into the plane (VU0: x + y + z of the product)
        const float d = p.momentum.x * n.x + p.momentum.y * n.y + p.momentum.z * n.z;
        if (!(d < 0.0f)) {
            p.onGround = false;
            continue;
        }
        const Vec3 bounce = n * -d * (p.restitution + 1.0f);
        const Vec3 normalPart = n * d;
        // the tangential momentum, reversed
        const Vec3 rub = {-(p.momentum.x - normalPart.x), -(p.momentum.y - normalPart.y), -(p.momentum.z - normalPart.z)};
        p.pos = {hit.x + n.x * 0.01f, hit.y + n.y * 0.01f, hit.z + n.z * 0.01f};
        // (Evolve also builds (n x the rubbing velocity), at most |d| long, and does not use it)
        p.AddImpulse(bounce);
        float friction = Length(rub) * 0.01f;
        if (std::fabs(d) < friction) friction = std::fabs(d);
        if (1e-05f < friction) p.AddImpulse(Unit(rub) * friction);
    }
}

// ---- CWindowObject

// Tesselate 0x308088: a triangle with every edge at most 0.4 is a shard (a random one of the eight texture
// triangles); else its longest edge is cut at 0.3 + 0.4 x rand and both halves are tesselated
void CWindowObject::Tesselate(const Vec3& p1, const Vec3& p2, const Vec3& p3, std::vector<COriMassParticle::Vertex>* out) {
    const float ab = Length(p1 - p2), bc = Length(p2 - p3), ca = Length(p3 - p1);
    ZeroRandom& rnd = *CRandomManager::Get()->GetEffectsRand();
    if (!(0.4f < ab) && !(0.4f < bc) && !(0.4f < ca)) {
        const float* uv = kShardUV[rnd.GetRand(8)];
        const Vec3* p[3] = {&p1, &p2, &p3};
        for (int i = 0; i < 3; ++i) {
            COriMassParticle::Vertex v;
            v.pos = *p[i];
            v.u = uv[i * 2];
            v.v = uv[i * 2 + 1];
            out->push_back(v);
        }
        return;
    }
    auto cut = [&](const Vec3& from, const Vec3& to) {
        const Vec3 d = to - from;
        const float t = rnd.GetRandFloat() * 0.4f + 0.3f;
        const Vec3 s = {d.x * t, d.y * t, d.z * t};
        return Vec3{from.x + s.x, from.y + s.y, from.z + s.z};
    };
    if (bc < ab && ca < ab) {
        const Vec3 m = cut(p1, p2);
        Tesselate(p1, m, p3, out);
        Tesselate(m, p2, p3, out);
    } else if (ca < bc) {
        const Vec3 m = cut(p2, p3);
        Tesselate(p1, p2, m, out);
        Tesselate(m, p3, p1, out);
    } else {
        const Vec3 m = cut(p3, p1);
        Tesselate(p1, p2, m, out);
        Tesselate(m, p2, p3, out);
    }
}

CWindowObject::CWindowObject(ZeroWorld& world, int pane, float groundY, const Vec3* hit) {
    scene::Scene& sc = world.Scene();
    const Mat4 paneWorld = world.World(pane);
    const int mi = world.NodeAt(pane).mesh;
    if (mi < 0 || size_t(mi) >= sc.meshes.size()) return;
    // the shard object (a new ZeroObject; its ZeroMesh below) and its particle group
    m_object = world.NewObject(CalcStrCRC("WindowObject"));
    m_group = std::make_unique<CWindowParticleGroup>(world, m_object, groundY);
    // the pane's triangle lists (type 4 with indices; every PAL pane is one: the strip branch has no data)
    for (const scene::Primitive& p : sc.meshes[size_t(mi)].prims) {
        if (!p.xbox || p.xbox->type != 4 || p.xbox->indices.empty()) continue;
        const auto& v = p.xbox->vertices;
        const auto& ix = p.xbox->indices;
        for (size_t i = 0; i + 2 < ix.size(); i += 3) Tesselate(v[ix[i]].pos, v[ix[i + 1]].pos, v[ix[i + 2]].pos, &m_verts);
    }
    ZeroRandom& rnd = *CRandomManager::Get()->GetEffectsRand();
    // the centre: the world centroid of a random shard
    Vec3 centre;
    if (m_verts.size() >= 3) {
        const size_t c = size_t(rnd.GetRand(uint32_t(m_verts.size() / 3))) * 3;
        centre = scene::TransformPoint(Centroid(m_verts[c].pos, m_verts[c + 1].pos, m_verts[c + 2].pos), paneWorld);
    }
    for (size_t i = 0; i + 2 < m_verts.size(); i += 3) {
        auto particle = std::make_unique<COriMassParticle>(&m_verts[i], &m_verts[i + 1], &m_verts[i + 2], 1.0f);
        COriMassParticle& p = *particle;
        const Vec3 at = scene::TransformPoint(Centroid(m_verts[i].pos, m_verts[i + 1].pos, m_verts[i + 2].pos), paneWorld);
        p.pos = at;  // SetPosition
        p.lastPos = p.pos;
        if (!hit) {
            // outwards along the shard's normal (its own frame), a little random, weaker away from the centre; the
            // shards further out start later (the distance as the delay, at most 2 s)
            const Vec3 a = m_verts[i + 1].pos - m_verts[i].pos, b = m_verts[i + 2].pos - m_verts[i].pos;
            Vec3 n = Unit({a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x});
            const float r1 = rnd.GetRandFloat(), r2 = rnd.GetRandFloat(), r3 = rnd.GetRandFloat();
            n.x = n.x + r1 * 0.2f;
            n.y = n.y + r2 * 0.2f;
            n.z = n.z + r3 * 0.2f;
            float d = Length(at - centre);
            if (2.0f < d) d = 2.0f;
            const float dd = d < 0.1f ? 0.1f : d;
            const float k = (rnd.GetRandFloat() * 0.5f + 0.1f) / std::sqrt(dd);
            p.AddImpulse(n * k);
            p.delay = d;
        } else {
            // away from the hit point, up to 5
            const Vec3 dir = Unit(at - *hit);
            const float k = rnd.GetRandFloat() * 5.0f;
            p.AddImpulse(dir * k);
        }
        m_group->particles.push_back(std::move(particle));
    }
    // the descriptor (format 0x104, a triangle list of the shard vertices) with the material {CalcStrID("mtl"),
    // 0x10521: +0x5c 0x21, class 5, +0x5e 1; the surface CalcStrCRC("VH_win_shatter")}
    scene::MaterialDesc md;
    md.nameCrc = CalcStrID("mtl");
    md.b5c = 0x21;
    md.type = 0x05;
    md.b5e = 0x01;
    md.surfaceCount = 1;
    scene::SceneMaterial sm;
    const uint32_t surfaceName = CalcStrCRC("VH_win_shatter");
    const auto s = std::find(sc.surfaceNames.begin(), sc.surfaceNames.end(), surfaceName);
    md.textured = s != sc.surfaceNames.end();
    if (md.textured) sm.surfaces[0] = int(s - sc.surfaceNames.begin());
    sm.surfaceCount = 1;
    sm.m = scene::CreateMaterial(md);
    m_mesh = std::make_shared<scene::XBoxMesh>();
    m_mesh->type = 4;
    m_mesh->vertices.resize(m_verts.size());
    scene::Mesh mesh;
    scene::Primitive prim;
    prim.kind = scene::PrimitiveKind::Immediate;
    prim.material = sc.AddMaterial(sm);
    prim.descFlags = 0x104;
    prim.lighting = 0;
    prim.xbox = m_mesh;
    mesh.prims.push_back(std::move(prim));
    world.NodeAt(m_object).mesh = int(sc.meshes.size());
    sc.meshes.push_back(std::move(mesh));
    world.SetLocal(m_object, paneWorld);
    // the group's position = the pane's; +0x44 clear; CPhysicalWorld::AddParticleGroup
    m_group->position = paneWorld.Translation();
    m_group->settled = false;
    Groups().push_back(m_group.get());
}

CWindowObject::~CWindowObject() {
    // RemoveParticleGroup (the shard object itself stays in the port's node table, hidden from now on: see Update)
    auto& g = Groups();
    g.erase(std::remove(g.begin(), g.end(), m_group.get()), g.end());
}

bool CWindowObject::Update(float dt, const Mat4&) {
    if (!m_group) return false;
    m_timer -= dt;
    if (m_group->settled && 1.0f < m_timer) m_timer = 1.0f;
    if (m_timer < 0.0f) m_alpha -= dt;
    if (!(0.0f <= m_alpha)) {
        m_group->world->NodeAt(m_object).flags |= 2;
        return false;
    }
    return true;
}

void CWindowObject::Render(scene::Scene& scene, const Mat4&,
                           const std::function<bool(const Vec3&, const Vec3&)>&) {
    if (!m_group) return;
    // the vertices into the descriptor, then ZeroObject::Render(obj, 0) (ZeroVideo +0x127 = alpha x 255 below 1)
    for (size_t i = 0; i < m_verts.size(); ++i) {
        scene::ImmediateVertex& v = m_mesh->vertices[i];
        v.pos = m_verts[i].pos;
        v.colour = 0xffffffffu;
        v.u = m_verts[i].u;
        v.v = m_verts[i].v;
    }
    const uint32_t alpha = m_alpha < 1.0f ? uint32_t(int(m_alpha * 255.0f)) & 0xffu : 0xffu;
    scene.SubmitDynamic(m_object, scene.World(m_object), alpha << 24 | 0x00ffffffu, 0, m_which);
}

// ---- CWindows

void CWindows::SetupBreakable(ZeroWorld& w, int n) {
    world = &w;
    node = n;
    const scene::Scene& sc = w.Scene();
    for (int c = w.NodeAt(n).child; c >= 0; c = w.NodeAt(c).sibling) {
        const int mi = w.NodeAt(c).mesh;
        if (mi < 0 || size_t(mi) >= sc.meshes.size()) continue;
        Window win;
        win.pane = c;
        win.min = {3.4028235e38f, 3.4028235e38f, 3.4028235e38f};
        win.max = {-3.4028235e38f, -3.4028235e38f, -3.4028235e38f};
        for (const scene::Primitive& p : sc.meshes[size_t(mi)].prims) {
            if (!p.xbox || p.xbox->type - 4u >= 2u) continue;
            for (const scene::ImmediateVertex& v : p.xbox->vertices) {
                win.min = {std::min(win.min.x, v.pos.x), std::min(win.min.y, v.pos.y), std::min(win.min.z, v.pos.z)};
                win.max = {std::max(win.max.x, v.pos.x), std::max(win.max.y, v.pos.y), std::max(win.max.z, v.pos.z)};
            }
        }
        win.min = {win.min.x - 0.1f, win.min.y - 0.1f, win.min.z - 0.1f};
        win.max = {win.max.x + 0.1f, win.max.y + 0.1f, win.max.z + 0.1f};
        panes.push_back(win);
        // dev only: FSW_DEV_WINDOWS=1 logs each pane (its box's centre in the world)
        static const bool trace = [] { const char* e = fsw::DevSwitch("FSW_DEV_WINDOWS"); return e && *e == '1'; }();
        if (trace) {
            const Vec3 at = scene::TransformPoint((win.min + win.max) * 0.5f, w.World(c));
            MMI::BootLog("CWindows %d: pane %d (%s) centre %.3f %.3f %.3f", n, win.pane,
                         InvertCRC(w.NodeAt(win.pane).nameCrc) ? InvertCRC(w.NodeAt(win.pane).nameCrc) : "?",
                         double(at.x), double(at.y), double(at.z));
        }
    }
    initialPanes = panes.size();
    // the ground locator: the first sibling (in the parent's child list) whose name ends in "p_ground_locator"
    ground = -1;
    const int parent = w.NodeAt(n).parent;
    if (parent < 0) return;
    for (int c = w.NodeAt(parent).child; c >= 0; c = w.NodeAt(c).sibling) {
        const char* name = InvertCRC(w.NodeAt(c).nameCrc);
        const size_t len = name ? std::strlen(name) : 0;
        if (len >= 16 && std::strcmp(name + len - 16, "p_ground_locator") == 0) {
            ground = c;
            w.NodeAt(c).flags |= 2;
            break;
        }
    }
}

void CWindows::TakeHitInternal(int damage, const Vec3& point) {
    if (!world) return;
    const bool killed = GetAbsHealth() <= damage;
    for (auto it = panes.begin(); it != panes.end();) {
        const Mat4& m = world->World(it->pane);
        const Vec3 d = point - m.Translation();
        const float x = d.x * m.m[0][0] + d.y * m.m[0][1] + d.z * m.m[0][2];
        const float z = d.x * m.m[2][0] + d.y * m.m[2][1] + d.z * m.m[2][2];
        const float y = d.x * m.m[1][0] + d.y * m.m[1][1] + d.z * m.m[1][2];
        const bool inside = it->min.x < x && it->min.y < y && it->min.z < z && x < it->max.x && y < it->max.y &&
                            z < it->max.z;
        if (!killed && !inside) {
            ++it;
            continue;
        }
        world->NodeAt(it->pane).flags |= 2;
        const float groundY = ground >= 0 ? world->World(ground).m[3][1] : 0.0f;
        effects::EffectsManager::Get()->AddEmitter(
            std::make_unique<CWindowObject>(*world, it->pane, groundY, killed ? &point : nullptr));
        if (!killed) {
            panes.erase(it);
            return;
        }
        if (CSoundEngine::Get()->IsSetUp())
            CSoundEngine::Get()->PlayControlledAt(CalcStrID("weapons::wpn_bullet_hits_glass"), -1.0f, point);
        ++it;
    }
    if (killed) panes.clear();
}

std::vector<uint32_t> CWindows::SavePanes() const {
    std::vector<uint32_t> out;
    for (const Window& w : panes) out.push_back(world->NodeAt(w.pane).nameCrc);
    return out;
}

void CWindows::LoadPanes(const std::vector<uint32_t>& kept) {
    for (auto it = panes.begin(); it != panes.end();) {
        if (std::find(kept.begin(), kept.end(), world->NodeAt(it->pane).nameCrc) != kept.end()) {
            ++it;
            continue;
        }
        world->NodeAt(it->pane).flags |= 2;
        it = panes.erase(it);
    }
}

}  // namespace fsw::game
