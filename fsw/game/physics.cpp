#include "game/physics.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <limits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>

#include "effects/effects_manager.h"
#include "game/ragdoll.h"
#include "effects/particles.h"
#include "game/ai.h"
#include "game/objects.h"
#include "game/zero_world.h"
#include "scene/anim.h"
#include "scene/det_math.h"
#include "interface/crc.h"
#include "mmi/system.h"

namespace fsw::game {

using scene::Vec3;

// CHavokManager::CreateVehicle 0x18b178. The setup constructors take
// hardpoints and the tire radius from the rest meshes before any motion.
void VehicleWheels::Bind(ZeroWorld& world, int root, const std::string& type) {
    const auto has = [&](const char* part) { return type.find(part) != std::string::npos; };
    placed = false;
    technical = has("technical");
    const bool truck = has("truck") && (has("flatbed") || has("m923"));
    const bool train = has("train");
    const int count = technical ? 2 : has("tank") ? 6 : truck ? 3 : train ? 4 : 0;
    wheels.clear();
    if (!count) return;
    first = train ? 1 : 0;
    last = train ? 2 : count == 6 ? 5 : 1;
    steering = technical || truck;
    lift = steering ? .1f : .01f;
    travel = technical ? .35f : truck ? .4f : .3f;
    extraTravel = truck ? .4f : .18f;
    maxBrakeTorque = has("tank") ? 3500.f : train ? 9000.f : 1500.f;
    scene::Mat4 inverse;
    if (!scene::Inverse(world.World(root), &inverse)) return;
    for (int axle = 0; axle < count; ++axle) {
        for (int side = 0; side < 2; ++side) {
            const auto id = (side ? "rtwheel" : "ltwheel") + std::to_string(axle);
            int node = world.Find(root, CalcStrID(id.c_str()));
            if (technical && node < 0) {
                constexpr const char* alternate[] = {"wheel_fl", "wheel_fr", "wheel_rl", "wheel_rr"};
                node = world.Find(root, CalcStrID(alternate[axle * 2 + side]));
            }
            if (node < 0 || world.NodeAt(node).dims[1] <= 0) continue;
            const auto rest = TransformPoint(world.World(node).Translation(), inverse);
            wheels.push_back(
                {node, axle, side, rest, world.NodeAt(node).local.Translation(), world.NodeAt(node).dims[1]});
        }
    }
}

std::vector<VehicleWheels::SuspensionWheel> VehicleWheels::SuspensionWheels() const {
    std::vector<SuspensionWheel> out;
    for (int axle : {first, last})
        for (int side : {0, 1})
            for (const auto& w : wheels)
                if (w.axle == axle && w.side == side) {
                    SuspensionWheel s;
                    s.hardpoint = w.local + Vec3{0, lift, 0};
                    s.rest = w.rest;
                    s.radius = w.radius;
                    s.length = travel;
                    s.axle = axle == first ? 0 : 1;
                    s.friction = technical ? (axle == first ? 2.f : 1.75f) : (axle == first ? 4.f : 3.5f);
                    s.viscosity = .05f;
                    s.mass = technical ? 50.f : 100.f;
                    s.maxBrakeTorque = maxBrakeTorque;
                    out.push_back(s);
                }
    for (auto& w : out) w.radius = out.front().radius;
    return out;
}

// UpdateStreamPlaybackCompressedStream 0x13f698 targets one fifth
// of the remaining motion each step. Old streams and discontinuities
// key the whole transform. Unbound scene objects use the pose directly.
scene::Mat4 VehicleWheels::KeyFrame(const scene::Mat4& current, const scene::Mat4& target, bool legacy) const {
    const auto delta = target.Translation() - current.Translation();
    if (wheels.empty() || legacy || Dot(delta, delta) >= 100) return target;
    auto rotation = scene::Interpolate(scene::QuatFromMatrix(current), scene::QuatFromMatrix(target), .2f);
    // the rigid body's orientation is a unit quaternion (hkRigidBody integrates and renormalises it); an
    // unnormalised one would scale the chassis and feed the next step's QuatFromMatrix
    const float n = std::sqrt(rotation.x * rotation.x + rotation.y * rotation.y + rotation.z * rotation.z +
                              rotation.w * rotation.w);
    if (n > 0) rotation = {rotation.x / n, rotation.y / n, rotation.z / n, rotation.w / n};
    return scene::PoseMatrix(rotation, current.Translation() + delta * .2f);
}

// UpdateVisual 0x13d2e8. Keep the wheels attached for scene traversal
// and interpolation, converting the world-space contact back to the parent.
void VehicleWheels::Update(ZeroWorld& world, int root, const scene::Mat4& previous, float steer, float dt) {
    if (wheels.empty()) return;
    const auto body = world.World(root);
    if (placed && steer == placedSteer && std::memcmp(&body, &previous, sizeof body) == 0 &&
        std::memcmp(&body, &placedBody, sizeof body) == 0) {
        placed = false;
        return;
    }
    placed = true;
    placedBody = body;
    placedSteer = steer;
    const auto up = body.Row(1);
    const auto displacement = body.Translation() - previous.Translation();
    const bool jump = Dot(displacement, displacement) >= 100;
    auto place = [&](const Wheel& wheel, scene::Mat4 pose, bool extra) {
        const auto rest = TransformPoint(wheel.rest, body);
        const auto start = rest + up * (extra ? .5f : lift);
        const auto end = rest - up * ((extra ? extraTravel : travel - lift) + wheel.radius);
        Vec3 contact;
        if (!CHavokUtils::CastRay(start, end, nullptr, &contact, nullptr, nullptr, 1)) contact = end;
        const auto center = contact + (extra ? Vec3{0, 1, 0} : up) * wheel.radius;
        pose.m[3][0] = center.x;
        pose.m[3][1] = center.y;
        pose.m[3][2] = center.z;
        scene::Mat4 inverse;
        const int parent = world.NodeAt(wheel.node).parent;
        if (parent >= 0 && !scene::Inverse(world.World(parent), &inverse)) return;
        world.SetLocal(wheel.node, Mul(pose, inverse));
    };
    scene::Mat4 rear[2] = {body, body};
    for (auto& wheel : wheels) {
        if (wheel.axle != first && wheel.axle != last) continue;
        const auto delta = TransformPoint(wheel.rest, body) - TransformPoint(wheel.rest, previous);
        // applyHardKeyFrame uses 30 Hz for velocity, while UpdateVisual
        // integrates over elapsed simulation time. Ignore vertical travel.
        const float forward = delta.x * body.m[0][0] + delta.z * body.m[0][2];
        if (!jump) wheel.angle += (forward * 30.f / wheel.radius) * dt;
        constexpr float turn = 6.2831855f;
        if (wheel.angle > turn) wheel.angle -= turn;
        if (wheel.angle < -turn) wheel.angle += turn;
        const float yaw = steering && wheel.axle == first ? -steer : 0;
        const auto rotation = scene::PoseMatrix({0, scene::det::Sin(yaw * .5f), 0, scene::det::Cos(yaw * .5f)}, {});
        const auto roll = scene::PoseMatrix({0, 0, scene::det::Sin(-wheel.angle * .5f), scene::det::Cos(-wheel.angle * .5f)}, {});
        rear[wheel.side] = Mul(Mul(roll, rotation), body);
        place(wheel, rear[wheel.side], false);
    }
    // UpdateVisual reuses the last two matrices by axle parity on
    // both sides, including the third axle of a truck.
    for (const auto& wheel : wheels) {
        if (wheel.axle != first && wheel.axle != last) place(wheel, rear[wheel.axle & 1], true);
    }
}

// SoftSpringAttachToNothing 0x18c7a0. Project the force at the moving
// attachment onto the hinge. The opposite end stays fixed in world space.
scene::Mat4 DoorSpring::Step(float dt) {
    auto rotation = [&] {
        const auto v = axis * scene::det::Sin(turn * .5f);
        return scene::PoseMatrix({v.x, v.y, v.z, scene::det::Cos(turn * .5f)}, {});
    };
    if (dt > 0 && strength > 0 && inertia > 0) {
        const auto arm = TransformVector(attachment - pivot, rotation());
        const auto delta = target - (pivot + arm);
        const auto tangent = Cross(axis, arm);
        const float leverage = Dot(tangent, Normalize(delta));
        const float length = std::sqrt(Dot(delta, delta));
        const float force = strength * (length - .2f) - .5f * speed * leverage;
        speed += force * leverage * dt / inertia;
        speed *= std::max(0.f, 1 - .05f * dt);
        const float next = turn + 2 * scene::det::Atan(.5f * speed * dt);
        turn = std::clamp(next, minTurn, maxTurn);
        if (turn != next) speed = 0;
    }
    auto rot = rotation();
    const auto offset = pivot - TransformVector(pivot, rot);
    rot.m[3][0] = offset.x;
    rot.m[3][1] = offset.y;
    rot.m[3][2] = offset.z;
    return Mul(rest, rot);
}

// The body-local diagonal of the inverse inertia tensor. CreateHKFromDescriptor 0x187888
// asks for uniform volume mass properties. The soldier shapes have one primitive per
// body, aligned with its local axes. Integrate each convex face once even if its plane
// occurs multiple times (the PAL left forearm has two repeated supporting faces).
scene::Vec3 BodyInverseInertia(const LevelHavokShape& shape, float mass, scene::Vec3* centreOut) {
    if (centreOut) *centreOut = shape.transform.Translation();
    if (!(mass > 0)) return {};
    auto inverse = [mass](Vec3 moment) {
        if (!(moment.x > 0 && moment.y > 0 && moment.z > 0)) return Vec3{};
        return Vec3{1 / (mass * (moment.y + moment.z)), 1 / (mass * (moment.x + moment.z)),
                    1 / (mass * (moment.x + moment.y))};
    };
    auto square = [](Vec3 v) { return Vec3{v.x * v.x, v.y * v.y, v.z * v.z}; };
    if (shape.type == 0) {
        // Project the three independent half axes into the body frame.
        const auto h = shape.halfExtents;
        if (!(h.x > 0 && h.y > 0 && h.z > 0)) return {};
        const auto x = square(shape.transform.Row(0) * h.x);
        const auto y = square(shape.transform.Row(1) * h.y);
        const auto z = square(shape.transform.Row(2) * h.z);
        return inverse((x + y + z) * (1.0f / 3));
    }
    if (shape.type == 1) {
        const float r = shape.radius;
        return inverse(square({r, r, r}) * .2f);
    }
    if (shape.type != 3) return {};

    // The signed tetrahedron volumes share a factor of 1/6 that cancels on normalisation.
    double volume = 0;
    Vec3 first, second;
    std::set<std::vector<size_t>> faces;
    for (const auto& plane : shape.planes) {
        const Vec3 n{plane[0], plane[1], plane[2]};
        std::vector<size_t> face;
        Vec3 centre;
        const auto& vertices = shape.vertices;
        for (size_t i = 0; i < vertices.size(); ++i) {
            if (std::fabs(Dot(n, vertices[i]) + plane[3]) > 1e-5f) continue;
            face.push_back(i);
            centre = centre + vertices[i];
        }
        if (face.size() < 3 || !faces.insert(face).second) continue;
        centre = centre * (1.0f / float(face.size()));
        const Vec3 x = vertices[face.front()] - centre, y = Cross(n, x);
        auto angle = [&](Vec3 v) { return scene::det::Atan2(Dot(v - centre, y), Dot(v - centre, x)); };
        std::sort(face.begin(), face.end(), [&](size_t a, size_t b) { return angle(vertices[a]) < angle(vertices[b]); });
        // Integrate in body axes so mixed moments rotate with the hull.
        // Keep translation out of the integrals to avoid cancellation.
        auto rotated = [&](size_t i) { return scene::TransformVector(vertices[i], shape.transform); };
        const Vec3 a = rotated(face.front());
        for (size_t i = 2; i < face.size(); ++i) {
            const Vec3 b = rotated(face[i - 1]), c = rotated(face[i]), sum = a + b + c;
            const float weight = Dot(a, Cross(b, c));
            volume += weight;
            first = first + sum * (weight / 4);
            second = second + (square(sum) + square(a) + square(b) + square(c)) * (weight / 20);
        }
    }
    if (!(volume > 0)) return {};
    const float scale = 1 / float(volume);
    if (centreOut) *centreOut = first * scale + shape.transform.Translation();
    return inverse(second * scale - square(first * scale));
}

namespace {
constexpr int kLeafTris = 4;

float Axis(const Vec3& v, int a) { return a == 0 ? v.x : a == 1 ? v.y : v.z; }

// CastStatic tests the same segment against every box on its path.
// Divide once per non-parallel axis. Keep the slab arithmetic and closed
// interval in x/y/z order, including a ray exactly on a parallel face.
struct BoxRay {
    Vec3 from, inverse;
    // Per axis: parallel (inverse 0: only the containment test), negative (the slab is entered through hi). With
    // a finite inverse lo <= hi gives (lo - from) x inverse <= (hi - from) x inverse when it is positive and >= when
    // negative, so taking the planes by sign gives the values the swap of the general test does.
    bool parallel[3], negative[3];
    bool general = false;  // an infinite inverse (a subnormal direction): the general test

    BoxRay(const Vec3& origin, const Vec3& d) : from(origin) {
        const auto reciprocal = [](float v) { return v == 0.f ? 0.f : 1.f / v; };
        inverse = {reciprocal(d.x), reciprocal(d.y), reciprocal(d.z)};
        const float inv[3] = {inverse.x, inverse.y, inverse.z};
        for (int i = 0; i < 3; ++i) {
            parallel[i] = inv[i] == 0.f;
            negative[i] = inv[i] < 0.f;
            if (!std::isfinite(inv[i])) general = true;
        }
    }

    bool intersectsGeneral(const Vec3& lo, const Vec3& hi, float exit) const {
        float enter = 0.f;
        const auto slab = [&](float low, float high, float origin, float inv) {
            if (inv == 0.f) return low <= origin && origin <= high;
            float a = (low - origin) * inv, b = (high - origin) * inv;
            if (a > b) std::swap(a, b);
            enter = std::max(enter, a);
            exit = std::min(exit, b);
            return enter <= exit;
        };
        return slab(lo.x, hi.x, from.x, inverse.x) && slab(lo.y, hi.y, from.y, inverse.y) &&
               slab(lo.z, hi.z, from.z, inverse.z);
    }

    bool intersects(const Vec3& lo, const Vec3& hi, float exit) const {
        if (general) [[unlikely]] return intersectsGeneral(lo, hi, exit);
        float enter = 0.f;
        const auto slab = [&](int axis, float low, float high, float origin, float inv) {
            if (parallel[axis]) return low <= origin && origin <= high;
            const float a = ((negative[axis] ? high : low) - origin) * inv;
            const float b = ((negative[axis] ? low : high) - origin) * inv;
            enter = std::max(enter, a);
            exit = std::min(exit, b);
            return enter <= exit;
        };
        return slab(0, lo.x, hi.x, from.x, inverse.x) && slab(1, lo.y, hi.y, from.y, inverse.y) &&
               slab(2, lo.z, hi.z, from.z, inverse.z);
    }
};

Vec3 Min(const Vec3& a, const Vec3& b) { return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)}; }
Vec3 Max(const Vec3& a, const Vec3& b) { return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)}; }
}  // namespace

CHavokManager* CHavokManager::Get() {
    static CHavokManager s;
    return &s;
}

void CHavokManager::Reset() {
    m_world = false;
    m_accumulated = 0;
    m_steps = 0;
    m_bodies.clear();
    m_rayBounds.clear();
    m_characterBoxes.clear();
    m_ghostWalls.clear();
    m_deathShapeFraction = 1;
    m_deferred.clear();
    m_lastGroup = kDestroyedGroup;
    m_objectNodes.clear();
    m_objectTableNext = 0;
    m_verts.clear();
    m_tris.clear();
    m_order.clear();
    m_nodes.clear();
}

void CHavokManager::AdvanceWorld(float scaledDt) {
    CRagdoll::RefreshActive();  // objects made, copied or destroyed since the last list
    m_steps = 0;
    m_deathShapeFraction = 1;
    if (CPhysicsManager::TimeScale() == 0.1f) {
        if (0.0001f < scaledDt) m_steps = 1;
        if (m_steps)
            for (const auto& body : m_bodies) CFSWCollisionListener::Cooldown(body.cooldown, scaledDt);
        return;
    }
    float t = m_accumulated + scaledDt;
    while (m_accumulated = t, m_fixedStep < t) {
        ++m_steps;
        t = m_accumulated - m_fixedStep;
    }
    // Update's last loop: the fixed bodies' impact sound waits (the solvers count their own bodies down)
    for (int i = 0; i < m_steps; ++i)
        for (const auto& body : m_bodies) CFSWCollisionListener::Cooldown(body.cooldown, m_fixedStep);
}

void CHavokManager::Setup(const LevelCollision& c) {
    Reset();
    m_world = true;
    static std::atomic<uint64_t> nextMesh{1};
    m_meshId = nextMesh.fetch_add(1, std::memory_order_relaxed);
    m_verts = c.vertices;
    m_tris = c.triangles;
    m_objectTableNext = c.objectTableBase;
    m_order.resize(m_tris.size());
    for (size_t i = 0; i < m_order.size(); ++i) m_order[i] = int(i);
    m_nodes.reserve(m_tris.size() / 2 + 1);
    if (!m_tris.empty()) Build(0, int(m_tris.size()), 0);
    BuildGrid();
    m_faces.resize(m_tris.size());
    for (size_t i = 0; i < m_tris.size(); ++i) {
        const auto& tr = m_tris[i];
        const Vec3 a = m_verts[tr.v[0]], b = m_verts[tr.v[1]], c = m_verts[tr.v[2]];
        m_faces[i] = Normalize(Cross(b - a, c - a));
    }
}

namespace {
constexpr float kGridMargin = .05f;
constexpr float kGridCell = 4.f;
constexpr int kGridCells = 1 << 16;
int GridIndex(float v, float origin, float inverseCell) { return int(std::floor((v - origin) * inverseCell)); }
}  // namespace

void CHavokManager::BuildGrid() {
    m_grid = {};
    if (m_nodes.empty()) return;
    const Node& root = m_nodes.front();
    const float width = root.hi.x - root.lo.x + 2 * kGridMargin, depth = root.hi.z - root.lo.z + 2 * kGridMargin;
    if (!(width > 0 && depth > 0) || !std::isfinite(width * depth)) return;
    const float cell = std::max(kGridCell, std::sqrt(width * depth / float(kGridCells)) * 1.01f);
    LeafGrid g;
    g.x0 = root.lo.x - kGridMargin;
    g.z0 = root.lo.z - kGridMargin;
    g.inverseCell = 1 / cell;
    g.nx = std::max(1, int(std::ceil(width / cell)) + 1);
    g.nz = std::max(1, int(std::ceil(depth / cell)) + 1);
    std::vector<int> leaves;
    for (size_t i = 0; i < m_nodes.size(); ++i)
        if (m_nodes[i].left < 0) leaves.push_back(int(i));
    std::sort(leaves.begin(), leaves.end(), [&](int a, int b) { return m_nodes[size_t(a)].first < m_nodes[size_t(b)].first; });
    auto range = [&](const Node& n, int* x0, int* x1, int* z0, int* z1) {
        *x0 = std::clamp(GridIndex(n.lo.x - kGridMargin, g.x0, g.inverseCell), 0, g.nx - 1);
        *x1 = std::clamp(GridIndex(n.hi.x + kGridMargin, g.x0, g.inverseCell), 0, g.nx - 1);
        *z0 = std::clamp(GridIndex(n.lo.z - kGridMargin, g.z0, g.inverseCell), 0, g.nz - 1);
        *z1 = std::clamp(GridIndex(n.hi.z + kGridMargin, g.z0, g.inverseCell), 0, g.nz - 1);
    };
    g.start.assign(size_t(g.nx) * size_t(g.nz) + 1, 0);
    int x0, x1, z0, z1;
    for (int leaf : leaves) {
        range(m_nodes[size_t(leaf)], &x0, &x1, &z0, &z1);
        for (int z = z0; z <= z1; ++z)
            for (int x = x0; x <= x1; ++x) ++g.start[size_t(z) * size_t(g.nx) + size_t(x) + 1];
    }
    for (size_t i = 1; i < g.start.size(); ++i) g.start[i] += g.start[i - 1];
    g.leaves.resize(size_t(g.start.back()));
    std::vector<int> fill(g.start.begin(), g.start.end() - 1);
    for (int leaf : leaves) {
        range(m_nodes[size_t(leaf)], &x0, &x1, &z0, &z1);
        for (int z = z0; z <= z1; ++z)
            for (int x = x0; x <= x1; ++x) g.leaves[size_t(fill[size_t(z) * size_t(g.nx) + size_t(x)]++)] = leaf;
    }
    m_grid = std::move(g);
}

const int* CHavokManager::GridCell(const Vec3& lo, const Vec3& hi, int* count) const {
    const auto& g = m_grid;
    if (g.nx == 0) return nullptr;
    const int x = GridIndex(lo.x - kGridMargin, g.x0, g.inverseCell), z = GridIndex(lo.z - kGridMargin, g.z0, g.inverseCell);
    if (x < 0 || z < 0 || x >= g.nx || z >= g.nz || GridIndex(hi.x + kGridMargin, g.x0, g.inverseCell) != x ||
        GridIndex(hi.z + kGridMargin, g.z0, g.inverseCell) != z)
        return nullptr;
    const size_t cell = size_t(z) * size_t(g.nx) + size_t(x);
    *count = g.start[cell + 1] - g.start[cell];
    return g.leaves.data() + g.start[cell];
}

int CHavokManager::Build(int first, int count, int depth) {
    const int index = int(m_nodes.size());
    m_nodes.emplace_back();
    Vec3 lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f};
    Vec3 clo = lo, chi = hi;  // the centroids' bounds
    for (int i = first; i < first + count; ++i) {
        const LevelCollision::Triangle& t = m_tris[size_t(m_order[size_t(i)])];
        Vec3 c{};
        for (uint16_t v : t.v) {
            lo = Min(lo, m_verts[v]);
            hi = Max(hi, m_verts[v]);
            c = c + m_verts[v];
        }
        c = c * (1.0f / 3.0f);
        clo = Min(clo, c);
        chi = Max(chi, c);
    }
    m_nodes[size_t(index)].lo = lo;
    m_nodes[size_t(index)].hi = hi;
    if (count <= kLeafTris || depth > 48) {
        m_nodes[size_t(index)].first = first;
        m_nodes[size_t(index)].count = count;
        return index;
    }
    const Vec3 ext = chi - clo;
    const int axis = ext.x >= ext.y && ext.x >= ext.z ? 0 : ext.y >= ext.z ? 1 : 2;
    auto centre = [&](int t) {
        const LevelCollision::Triangle& tr = m_tris[size_t(t)];
        return Axis(m_verts[tr.v[0]], axis) + Axis(m_verts[tr.v[1]], axis) + Axis(m_verts[tr.v[2]], axis);
    };
    const int mid = first + count / 2;
    std::nth_element(m_order.begin() + first, m_order.begin() + mid, m_order.begin() + first + count,
                     [&](int a, int b) { return centre(a) < centre(b); });
    const int l = Build(first, mid - first, depth + 1);
    const int r = Build(mid, first + count - mid, depth + 1);
    m_nodes[size_t(index)].left = l;
    m_nodes[size_t(index)].right = r;
    return index;
}

// One triangle against the segment from + s * d (s in [0, best->fraction]): both sides hit (the mesh shape's
// triangles have no back face culling); the normal faces the segment's start.
bool CHavokManager::HitTriangle(int t, const Vec3& from, const Vec3& d, RayHit* best) const {
    const LevelCollision::Triangle& tr = m_tris[size_t(t)];
    const Vec3& a = m_verts[tr.v[0]];
    const Vec3 e1 = m_verts[tr.v[1]] - a, e2 = m_verts[tr.v[2]] - a;
    const Vec3 n = scene::Cross(e1, e2);
    const float dn = scene::Dot(d, n);
    if (dn == 0.0f) return false;
    const float s = scene::Dot(a - from, n) / dn;
    if (!(s >= 0.0f && s <= best->fraction)) return false;
    // barycentric coordinates of the plane hit
    const Vec3 p = from + d * s - a;
    const float d11 = scene::Dot(e1, e1), d12 = scene::Dot(e1, e2), d22 = scene::Dot(e2, e2);
    const float p1 = scene::Dot(p, e1), p2 = scene::Dot(p, e2);
    const float den = d11 * d22 - d12 * d12;
    if (den == 0.0f) return false;
    const float u = (d22 * p1 - d12 * p2) / den, v = (d11 * p2 - d12 * p1) / den;
    if (u < 0.0f || v < 0.0f || u + v > 1.0f) return false;
    best->fraction = s;
    best->triangle = t;
    best->normal = dn > 0.0f ? n * -1.0f : n;
    return true;
}

bool CHavokManager::CastStatic(const Vec3& from, const Vec3& to, RayHit* hit, float limit) const {
    if (m_nodes.empty()) return false;
    // UpdateVisual (0x13d2e8) repeats the same ground rays on parked
    // vehicles. Only the level mesh is immutable. CastWorld still checks
    // moving bodies on every call. Keep independent slots per thread.
    struct Entry {
        uint64_t mesh = 0;
        Vec3 from, to;
        RayHit result;
    };
    static thread_local std::array<Entry, 256> cache;
    Entry* slot = nullptr;
    if (limit == 1.0f) {
        const uint32_t hash = std::bit_cast<uint32_t>(from.x) * 0x9e3779b1u +
                              std::bit_cast<uint32_t>(from.y) * 0x85ebca77u +
                              std::bit_cast<uint32_t>(from.z) * 0xc2b2ae3du;
        slot = &cache[hash >> 24];
        if (slot->mesh == m_meshId && !std::memcmp(&slot->from, &from, sizeof from) &&
            !std::memcmp(&slot->to, &to, sizeof to)) {
            if (slot->result.triangle < 0) return false;
            if (hit) *hit = slot->result;
            return true;
        }
    }
    const Vec3 d = to - from;
    RayHit best;
    best.fraction = limit;
    const BoxRay ray(from, d);
    bool found = false;
    int listed = 0;
    if (const int* cell = GridCell(Min(from, to), Max(from, to), &listed)) {
        // the tree pops right children (later positions) first
        for (int k = listed - 1; k >= 0; --k) {
            const Node& n = m_nodes[size_t(cell[k])];
            if (!ray.intersects(n.lo, n.hi, best.fraction)) continue;
            for (int i = n.first; i < n.first + n.count; ++i) found |= HitTriangle(m_order[size_t(i)], from, d, &best);
        }
        if (slot) *slot = {m_meshId, from, to, best};
        if (found && hit) *hit = best;
        return found;
    }
    int stack[128];
    int sp = 0;
    stack[sp++] = 0;
    while (sp > 0) {
        const Node& n = m_nodes[size_t(stack[--sp])];
        if (!ray.intersects(n.lo, n.hi, best.fraction)) continue;
        if (n.left < 0) {
            for (int i = n.first; i < n.first + n.count; ++i) found |= HitTriangle(m_order[size_t(i)], from, d, &best);
            continue;
        }
        if (sp + 2 <= int(sizeof stack / sizeof stack[0])) {
            stack[sp++] = n.left;
            stack[sp++] = n.right;
        }
    }
    if (slot) *slot = {m_meshId, from, to, best};
    if (found && hit) *hit = best;
    return found;
}

// Visit in tree order, including on a tie between two contacts.
template<class Nodes, class Visitor>
static void visitLeaves(const Nodes& nodes, const Vec3& lo, const Vec3& hi, Visitor visit) {
    if (nodes.empty()) return;
    int stack[128];
    int size = 0;
    stack[size++] = 0;
    while (size > 0) {
        const auto& n = nodes[size_t(stack[--size])];
        if (hi.x < n.lo.x || hi.y < n.lo.y || hi.z < n.lo.z ||
            lo.x > n.hi.x || lo.y > n.hi.y || lo.z > n.hi.z) continue;
        if (n.left >= 0) {
            stack[size++] = n.right;
            stack[size++] = n.left;
            continue;
        }
        for (int i = n.first; i < n.first + n.count; ++i)
            if (!visit(i)) return;
    }
}

template<class Visitor>
void CHavokManager::VisitLeaves(const Vec3& lo, const Vec3& hi, Visitor visit) const {
    int listed = 0;
    const int* cell = GridCell(lo, hi, &listed);
    if (!cell) return visitLeaves(m_nodes, lo, hi, visit);
    for (int k = 0; k < listed; ++k) {
        const Node& n = m_nodes[size_t(cell[k])];
        if (hi.x < n.lo.x || hi.y < n.lo.y || hi.z < n.lo.z || lo.x > n.hi.x || lo.y > n.hi.y || lo.z > n.hi.z) continue;
        for (int i = n.first; i < n.first + n.count; ++i)
            if (!visit(i)) return;
    }
}

void CHavokManager::VisitStaticTriangles(const Vec3& lo, const Vec3& hi,
    const std::function<bool(const Vec3&, const Vec3&, const Vec3&)>& visit) const {
    VisitLeaves(lo, hi, [&](int i) {
        const auto& tr = m_tris[size_t(m_order[size_t(i)])];
        return visit(m_verts[tr.v[0]], m_verts[tr.v[1]], m_verts[tr.v[2]]);
    });
}

// CreateHKFromDescriptor 0x187888. The convex vertices retain a collision
// radius outside the authored hull. Box half extents already describe its surface.
BodyHull::BodyHull(const LevelHavokShape& shape) {
    if (shape.type == 0 || (shape.type == 1 && shape.radius > 0) || (shape.type == 3 && !shape.planes.empty()))
        primitives.push_back({shape.type, shape.transform, shape.halfExtents, shape.radius, shape.planes});
    if (shape.type == 0) {
        const auto h = shape.halfExtents;
        vertices.reserve(8);
        for (int i = 0; i < 8; ++i) {
            const Vec3 corner{i & 1 ? h.x : -h.x, i & 2 ? h.y : -h.y, i & 4 ? h.z : -h.z};
            vertices.push_back(scene::TransformPoint(corner, shape.transform));
        }
    } else if (shape.type == 1 && shape.radius > 0) {
        vertices.push_back(shape.transform.Translation());
        radius = shape.radius;
    } else if (shape.type == 3) {
        vertices.reserve(shape.vertices.size());
        for (Vec3 v : shape.vertices) vertices.push_back(scene::TransformPoint(v, shape.transform));
        radius = .05f;
    }
}

static constexpr float meshRadius = .01f;  // Setup 0x184110

bool CHavokManager::OverlapsBody(const BodyHull& hull, const scene::Mat4& world, float extraMargin) const {
    const float radius = hull.radius + meshRadius + std::max(0.f, extraMargin);
    for (Vec3 v : hull.vertices) {
        const auto p = scene::TransformPoint(v, world);
        Contact hit;
        if (SweepStatic(p, p, radius, &hit) && hit.depth > 0) return true;
    }
    return false;
}

void CHavokManager::SweepBody(const BodyHull& hull, const scene::Mat4& world, Vec3 localCentre, Vec3 linear,
                              Vec3 angular, float dt, std::vector<BodyContact>& contacts) const {
    if (dt < 0) return;
    for (Vec3 v : hull.vertices) {
        const Vec3 p = scene::TransformPoint(v, world);
        const Vec3 r = scene::TransformVector(v - localCentre, world);
        const Vec3 step = (linear + Cross(angular, r)) * dt;
        Contact hit;
        if (!SweepStatic(p, p + step, hull.radius + meshRadius, &hit)) continue;
        // A box or convex piece can be released with a corner already through a
        // triangle. Resolve toward the centre side of the face in that case. The
        // corner is through when the mesh lies between it and the centre, facing
        // the centre against the contact normal. (The extended plane of the hit
        // face is no test: a thin body resting across a crease has its centre
        // behind a neighbouring face's plane with every corner above the mesh.)
        const float radius = hull.radius + meshRadius;
        RayHit through;
        if (hit.depth > 0 && CastStatic(p - r, p, &through) && through.fraction > 0 &&
            Dot(through.normal, hit.normal) < 0) {
            hit.normal = hit.normal * -1;
            hit.depth = 2 * radius - hit.depth;
        }
        // Include the rounded surface in the lever arm for tangential friction.
        contacts.push_back({r - hit.normal * hull.radius, hit.normal, -hit.depth - Dot(step, hit.normal) * hit.fraction});
    }
}

int CHavokManager::CreateKeyFramedCharacterBox(float radius, const Vec3& head, const Vec3& feet) {
    const Vec3 d = head - feet;
    CharacterBox box{(head + feet) * .5f, {radius, std::sqrt(Dot(d, d)) / 2.2f, radius}, true};
    for (size_t i = 0; i < m_characterBoxes.size(); ++i) {
        if (m_characterBoxes[i].used) continue;
        m_characterBoxes[i] = box;
        return int(i);
    }
    m_characterBoxes.push_back(box);
    return int(m_characterBoxes.size() - 1);
}

void CHavokManager::SetCharacterBoxPosition(int box, const Vec3& centre) {
    if (box >= 0 && size_t(box) < m_characterBoxes.size()) m_characterBoxes[size_t(box)].centre = centre;
}

void CHavokManager::RemoveCharacterBox(int box) {
    if (box >= 0 && size_t(box) < m_characterBoxes.size()) m_characterBoxes[size_t(box)].used = false;
}

// One hull vertex against a box expanded by the rounding radius, in the box's axes (`from` relative to its centre,
// `move` the vertex's step): the slab entry along the step, or the shallowest face when already inside. Returns the
// face axis (-1: no contact) and the separation (negative inside).
int BoxContact(const float from[3], const float move[3], const float half[3], float* separation) {
    float enter = 0, leave = 1;
    int axis = -1;
    bool inside = true, miss = false;
    for (int i = 0; i < 3 && !miss; ++i) {
        if (std::fabs(from[i]) > half[i]) inside = false;
        if (move[i] == 0) {
            if (std::fabs(from[i]) > half[i]) miss = true;
            continue;
        }
        float t0 = (-half[i] - from[i]) / move[i], t1 = (half[i] - from[i]) / move[i];
        if (t0 > t1) std::swap(t0, t1);
        if (t0 > enter) {
            enter = t0;
            axis = i;
        }
        leave = std::min(leave, t1);
        if (enter > leave) miss = true;
    }
    if (inside) {
        float depth = std::numeric_limits<float>::max();
        for (int i = 0; i < 3; ++i) {
            const float d = half[i] - std::fabs(from[i]);
            if (d >= depth) continue;
            depth = d;
            axis = i;
        }
        *separation = -depth;
        return axis;
    }
    if (miss || axis < 0 || enter > 1) return -1;
    *separation = std::fabs(from[axis]) - half[axis];
    return axis;
}

void CHavokManager::SweepCharacterBoxes(const BodyHull& hull, const scene::Mat4& world, Vec3 localCentre, Vec3 linear,
                                        Vec3 angular, float dt, std::vector<BodyContact>& contacts) const {
    if (dt < 0) return;
    const float radius = hull.radius + meshRadius;
    for (const auto& box : m_characterBoxes) {
        if (!box.used) continue;
        const float half[3] = {box.half.x + radius, box.half.y + radius, box.half.z + radius};
        for (Vec3 v : hull.vertices) {
            const Vec3 p = scene::TransformPoint(v, world);
            const Vec3 r = scene::TransformVector(v - localCentre, world);
            const Vec3 step = (linear + Cross(angular, r)) * dt;
            const Vec3 q = p - box.centre;
            const float from[3] = {q.x, q.y, q.z}, move[3] = {step.x, step.y, step.z};
            float separation = 0;
            const int axis = BoxContact(from, move, half, &separation);
            if (axis < 0) continue;
            float n[3] = {0, 0, 0};
            n[axis] = from[axis] < 0 ? -1.f : 1.f;
            const Vec3 normal{n[0], n[1], n[2]};
            contacts.push_back({r - normal * hull.radius, normal, separation});
        }
    }
}

void CHavokManager::AddGhostWall(const Vec3& a, const Vec3& b, const Vec3& key) {
    const Vec3 d = b - a;
    GhostWall wall;
    wall.half = {.1f, 4.f, std::sqrt(Dot(d, d)) * .5f + .1f};
    // (the direction's y is dropped before normalising; a zero length leaves a zero row as the original's does)
    const float length = std::sqrt(d.z * d.z + d.x * d.x);
    const float inverse = length != 0.0f ? 1.0f / length : 0.0f;
    wall.axes[0] = {-d.z * inverse, 0, d.x * inverse};
    wall.axes[1] = {0, 1, 0};
    wall.axes[2] = Cross(wall.axes[0], wall.axes[1]);
    wall.centre = (a + b) * .5f + Vec3{0, 3.5f, 0};
    wall.key = key;
    m_ghostWalls.push_back(wall);
    MMI::BootLog("ghost wall: key %.3f %.3f %.3f centre %.3f %.3f %.3f x %.4f %.4f %.4f half z %.3f (%zu)", key.x, key.y,
                 key.z, wall.centre.x, wall.centre.y, wall.centre.z, wall.axes[0].x, wall.axes[0].y, wall.axes[0].z,
                 wall.half.z, m_ghostWalls.size());
}

void CHavokManager::RemoveGhostWall(const Vec3& key) {
    const auto same = [](float a, float b) { return std::fabs(a - b) <= .0001f; };
    for (auto it = m_ghostWalls.begin(); it != m_ghostWalls.end(); ++it) {
        if (!same(it->key.x, key.x) || !same(it->key.y, key.y) || !same(it->key.z, key.z)) continue;
        m_ghostWalls.erase(it);
        MMI::BootLog("ghost wall: removed key %.3f %.3f %.3f (%zu)", key.x, key.y, key.z, m_ghostWalls.size());
        return;
    }
}

bool CHavokManager::CollidesWithGhostWalls(float mass) {
    if (mass == 0.0f) return true;
    const float fraction = mass - float(int(mass));
    return !(.152f < fraction && fraction < .154f);
}

void CHavokManager::SweepGhostWalls(const BodyHull& hull, const scene::Mat4& world, Vec3 localCentre, Vec3 linear,
                                    Vec3 angular, float dt, std::vector<BodyContact>& contacts) const {
    if (dt < 0 || m_ghostWalls.empty() || hull.vertices.empty()) return;
    // The same world-space movement is projected onto every blocked edge.
    // Keep wall then vertex order for simultaneous contacts.
    struct VertexStep { Vec3 position, offset, travel; };
    std::array<VertexStep, 8> box;
    std::vector<VertexStep> large;
    if (hull.vertices.size() > box.size()) large.resize(hull.vertices.size());
    VertexStep* swept = large.empty() ? box.data() : large.data();
    for (size_t i = 0; i < hull.vertices.size(); ++i) {
        const Vec3 v = hull.vertices[i];
        const Vec3 r = scene::TransformVector(v - localCentre, world);
        swept[i] = {scene::TransformPoint(v, world), r, (linear + Cross(angular, r)) * dt};
    }
    const float radius = hull.radius + meshRadius;
    // A sphere around the swept vertices and their longest travel: a wall whose slab on some axis lies farther
    // from that sphere than the travel can reach gives no vertex a contact (the first axis' test below, BoxContact's
    // miss on the others), so its vertices need no test.
    Vec3 lo = swept[0].position, hi = lo;
    for (size_t i = 1; i < hull.vertices.size(); ++i) {
        const Vec3 p = swept[i].position;
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
    }
    const Vec3 middle = (lo + hi) * .5f;
    float spread = 0, reach = 0;
    for (size_t i = 0; i < hull.vertices.size(); ++i) {
        const Vec3 d = swept[i].position - middle, t = swept[i].travel;
        spread = std::max(spread, Dot(d, d));
        reach = std::max(reach, Dot(t, t));
    }
    const float clear = (std::sqrt(spread) + std::sqrt(reach)) * 1.001f + .01f;
    for (const auto& wall : m_ghostWalls) {
        const float half[3] = {wall.half.x + radius, wall.half.y + radius, wall.half.z + radius};
        if (std::isfinite(clear)) {
            const Vec3 q = middle - wall.centre;
            bool apart = false;
            for (int axis = 0; axis < 3 && !apart; ++axis) {
                const Vec3 a = wall.axes[axis];
                apart = std::fabs(Dot(q, a)) - half[axis] > clear * std::max(1.f, std::sqrt(Dot(a, a)) * 1.001f);
            }
            if (apart) continue;
        }
        for (size_t i = 0; i < hull.vertices.size(); ++i) {
            const auto& [p, r, step] = swept[i];
            const Vec3 q = p - wall.centre;
            // If even the full travel cannot reach the thin slab, the
            // entry fraction exceeds one. Keep touches at either endpoint.
            const float distance = Dot(q, wall.axes[0]), travel = Dot(step, wall.axes[0]);
            if (std::fabs(distance) - half[0] > std::fabs(travel)) continue;
            const float from[3] = {distance, Dot(q, wall.axes[1]), Dot(q, wall.axes[2])};
            const float move[3] = {travel, Dot(step, wall.axes[1]), Dot(step, wall.axes[2])};
            float separation = 0;
            const int axis = BoxContact(from, move, half, &separation);
            if (axis < 0) continue;
            const Vec3 normal = wall.axes[axis] * (from[axis] < 0 ? -1.f : 1.f);
            contacts.push_back({r - normal * hull.radius, normal, separation});
        }
    }
}

// Sweep a hull vertex against the rounded level mesh (Setup 0x184110).
// Each triangle contributes two offset faces, three finite cylinders and
// three spherical caps. Keep the deepest initial contact when already inside.
bool CHavokManager::SweepStatic(const Vec3& from, const Vec3& to, float radius, Contact* hit) const {
    if (m_nodes.empty() || !(radius > 0)) return false;
    const Vec3 extent{radius, radius, radius}, step = to - from;
    Contact best;
    bool found = false;
    const Vec3 lo = Min(from, to) - extent, hi = Max(from, to) + extent;
    auto overlaps = [](Vec3 a, Vec3 b, Vec3 c, Vec3 low, Vec3 high) {
        auto outside = [](float a, float b, float c, float lo, float hi) {
            return (a < lo && b < lo && c < lo) || (a > hi && b > hi && c > hi);
        };
        return !outside(a.y, b.y, c.y, low.y, high.y) && !outside(a.x, b.x, c.x, low.x, high.x) &&
               !outside(a.z, b.z, c.z, low.z, high.z);
    };
    auto test = [&](int triangle, Vec3 a, Vec3 b, Vec3 c) {
        if (!overlaps(a, b, c, lo, hi)) return;
        const Vec3 face = m_faces[size_t(triangle)];
        if (Dot(face, face) == 0) return;
        auto accept = [&](float t, Vec3 normal, float depth) {
            if (found && (t > best.fraction || (t == best.fraction && depth <= best.depth))) return;
            best = {normal, t, depth};
            found = true;
        };
        const float side = Dot(from - a, face);
        const Vec3 n = side < 0 || (side == 0 && Dot(step, face) > 0) ? face * -1 : face;
        const float gap = std::fabs(side) - radius;
        const float approach = -Dot(step, n);
        if (gap <= 0 || approach >= gap) {
            const float t = gap <= 0 ? 0 : gap / approach;
            const Vec3 p = from + step * t;
            if (Dot(Cross(b - a, p - a), face) >= 0 && Dot(Cross(c - b, p - b), face) >= 0 &&
                Dot(Cross(a - c, p - c), face) >= 0) {
                accept(t, n, std::max(0.f, -gap));
                return;
            }
        }
        // The edges and corners lie in the face's plane: a sweep that stays farther from it than the radius by a
        // clear margin meets none of them (the rounded tests below would find no contact).
        if (gap - std::max(approach, 0.f) > .01f) return;

        // Solve |offset + t * velocity| = radius in the plane normal
        // to the edge, or in three dimensions for a vertex.
        auto rounded = [&](Vec3 offset, Vec3 velocity, float along, float rate) {
            // Keep the radius term when a long sweep grazes a small feature.
            auto dot64 = [](Vec3 x, Vec3 y) {
                return double(x.x) * y.x + double(x.y) * y.y + double(x.z) * y.z;
            };
            const double aa = dot64(velocity, velocity), bb = dot64(offset, velocity);
            const double cc = dot64(offset, offset) - double(radius) * radius;
            float t = 0;
            if (cc > 0) {
                const double disc = bb * bb - aa * cc;
                if (bb >= 0 || disc < 0) return;
                t = float(cc / (std::sqrt(disc) - bb));
            }
            const float u = along + rate * t;
            if (t > 1 || u < 0 || u > 1) return;
            const Vec3 r = offset + velocity * t;
            const float distance = std::sqrt(Dot(r, r));
            accept(t, distance > 0 ? r * (1 / distance) : n, t == 0 ? std::max(0.f, radius - distance) : 0);
        };
        auto edge = [&](Vec3 start, Vec3 end) {
            const Vec3 e = end - start, r = from - start;
            const float length2 = Dot(e, e);
            const float along = Dot(e, r) / length2, rate = Dot(e, step) / length2;
            rounded(r - e * along, step - e * rate, along, rate);
            rounded(r, step, 0, 0);
        };
        edge(a, b);
        edge(b, c);
        edge(c, a);
    };

    // Resting hulls repeat the overlap and motion queries near the same
    // vertices. Cache only candidates for a box padded by one radius.
    // Every sweep still uses its exact bounds and resolves all contacts.
    struct Region {
        uint64_t mesh = 0;
        Vec3 lo, hi;
        unsigned count;
        int triangles[7];
    };
    static thread_local std::array<Region, 256> regions;
    // Coarse position is just a slot hint. Require containment on all axes.
    const uint32_t hash = (std::bit_cast<uint32_t>(from.x) >> 14) * 0x9e3779b1u +
                          (std::bit_cast<uint32_t>(from.y) >> 18) * 0xc2b2ae3du +
                          (std::bit_cast<uint32_t>(from.z) >> 14) * 0x85ebca77u;
    auto& region = regions[hash >> 24];
    if (region.mesh == m_meshId && lo.x >= region.lo.x && lo.y >= region.lo.y && lo.z >= region.lo.z &&
        hi.x <= region.hi.x && hi.y <= region.hi.y && hi.z <= region.hi.z) {
        for (unsigned i = 0; i < region.count; ++i) {
            const auto& tr = m_tris[size_t(region.triangles[i])];
            test(region.triangles[i], m_verts[tr.v[0]], m_verts[tr.v[1]], m_verts[tr.v[2]]);
        }
    } else {
        region.mesh = m_meshId;
        region.lo = lo - extent;
        region.hi = hi + extent;
        region.count = 0;
        VisitLeaves(region.lo, region.hi, [&](int i) {
            const int index = m_order[size_t(i)];
            const auto& tr = m_tris[size_t(index)];
            const auto a = m_verts[tr.v[0]], b = m_verts[tr.v[1]], c = m_verts[tr.v[2]];
            if (!overlaps(a, b, c, region.lo, region.hi)) return true;
            if (region.count < std::size(region.triangles)) region.triangles[region.count++] = index;
            else region.mesh = 0;  // overflow: finish this sweep, never reuse a partial list
            test(index, a, b, c);
            return true;
        });
    }
    if (found && hit) *hit = best;
    return found;
}

void CHavokManager::SetDescriptors(const std::vector<LevelHavokBody>* bodies,
                                   const std::vector<LevelHavokShape>* shapes) {
    m_bodyDescs = bodies;
    m_shapeDescs = shapes;
}

void CHavokManager::CreateHKFromObject(ZeroWorld& w, int node, uint32_t templateCrc, int group) {
    if (node < 0 || !m_bodyDescs || !m_shapeDescs) return;
    const uint32_t name = w.NodeAt(node).nameCrc;
    // FindRBDescFromCRC: the list is walked from its tail (the first descriptor added)
    int desc = -1;
    for (size_t i = 0; i < m_bodyDescs->size(); ++i)
        if ((*m_bodyDescs)[i].objectCrc == name && (*m_bodyDescs)[i].templateCrc == templateCrc) {
            desc = int(i);
            break;
        }
    if (desc >= 0) {
        bool active = true;
        for (int p = node; p >= 0 && active; p = w.NodeAt(p).parent) {
            const char* n = InvertCRC(w.NodeAt(p).nameCrc);
            if (n && std::strstr(n, "p_havok_inactive")) active = false;
        }
        if (active) AddBody(w, node, desc, group);
        else m_deferred.push_back({node, desc, group});
    }
    for (int c = w.NodeAt(node).child; c >= 0; c = w.NodeAt(c).sibling) CreateHKFromObject(w, c, templateCrc, group);
}

bool CHavokManager::IsCollisionEnabled(uint32_t a, uint32_t b) {
    if ((a >> 16) != 0 && (a >> 16) == (b >> 16)) return false;
    static const auto kTable = [] {
        std::array<uint32_t, 32> t{};
        t.fill(~0u);
        static constexpr int kOff[][2] = {{1, 1}, {2, 5}, {3, 0}, {4, 0}, {4, 1}, {4, 3}, {7, 3}, {7, 1}, {7, 0}, {7, 5}};
        for (const auto& p : kOff) {
            t[size_t(p[0])] &= ~(1u << p[1]);
            t[size_t(p[1])] &= ~(1u << p[0]);
        }
        return t;
    }();
    return (kTable[a & 31] >> (b & 31) & 1) != 0;
}

uint32_t CHavokManager::DescriptorFilter(int group, float mass) {
    if (group != -1) return uint32_t(group) << 16 | 1;
    const float fraction = mass - float(int(mass));
    if (.152f < fraction && fraction < .154f) return Filter(kGhostWallGroup, 0);
    if (.122f < fraction && fraction < .124f) return Filter(NewCollisionGroup(), 6);
    return 0;
}

int CHavokManager::AppendBody(Body&& body) {
    const size_t index = m_bodies.size();
    m_bodies.push_back(std::move(body));
    m_rayBounds.emplace_back();
    UpdateRayBound(index);
    return int(index);
}

void CHavokManager::UpdateRayBound(size_t index) {
    const Body& b = m_bodies[index];
    // Same padding as the segment test, including local-space rounding.
    m_rayBounds[index] = {scene::TransformPoint(b.boundCentre, b.matrix),
                          b.rayBound ? b.boundRadius * 1.01f + .1f : 0.f};
}

int CHavokManager::AddBody(ZeroWorld& w, int node, int desc, int group) {
    // CreateHKFromDescriptor: the primitives in the body's list order
    const LevelHavokBody& d = (*m_bodyDescs)[size_t(desc)];
    Body b;
    b.node = node, b.descriptor = desc;
    b.matrix = w.World(node);
    b.filter = DescriptorFilter(group, d.mass);
    b.fixed = d.mass == 0;
    for (uint32_t crc : d.shapes)
        for (size_t k = 0; k < m_shapeDescs->size(); ++k) {
            const LevelHavokShape& s = (*m_shapeDescs)[k];
            if (s.nameCrc != crc || s.bodyCrc != d.templateCrc) continue;
            b.shapes.push_back(int(k));
            b.userData = uint32_t(s.material) << 12;
            break;
        }
    AddShapeObjectToLut(b);
    Vec3 lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f};
    float pad = 0;
    bool covered = true;
    for (int index : b.shapes) {
        const auto& shape = (*m_shapeDescs)[size_t(index)];
        BodyHull hull(shape);
        covered &= shape.type == 0 || shape.type == 1 || (shape.type == 3 && !shape.vertices.empty());
        b.primitives.insert(b.primitives.end(), hull.primitives.begin(), hull.primitives.end());
        pad = std::max(pad, shape.type == 3 ? .05f : 0.f);
        for (Vec3 v : hull.vertices) {
            lo = {std::min(lo.x, v.x - hull.radius), std::min(lo.y, v.y - hull.radius), std::min(lo.z, v.z - hull.radius)};
            hi = {std::max(hi.x, v.x + hull.radius), std::max(hi.y, v.y + hull.radius), std::max(hi.z, v.z + hull.radius)};
        }
    }
    if (lo.x <= hi.x) {
        b.boundCentre = (lo + hi) * .5f;
        b.boundRadius = std::sqrt(Dot(hi - b.boundCentre, hi - b.boundCentre)) + pad;
        b.rayBound = covered;
    }
    return AppendBody(std::move(b));
}

int CHavokManager::ActivateHKObject(ZeroWorld& w, int node) {
    for (auto& pending : m_deferred) {
        if (pending.node != node) continue;
        if (pending.slot < 0) {
            pending.slot = AddBody(w, node, pending.descriptor, pending.group);
        } else {
            m_bodies[size_t(pending.slot)].enabled = true;
            SyncBodyPose(w, pending.slot);
        }
        return pending.slot;
    }
    return -1;
}

void CHavokManager::SyncBodyPose(ZeroWorld& w, int index) {
    auto& body = m_bodies.at(size_t(index));
    body.matrix = w.World(body.node);
    UpdateRayBound(size_t(index));
}

void CHavokManager::SetBodyFilter(int index, uint32_t filter) {
    if (index >= 0 && size_t(index) < m_bodies.size()) m_bodies[size_t(index)].filter = filter;
}

void CHavokManager::AddShapeObjectToLut(Body& b) {
    const uint32_t index = m_objectTableNext++;
    b.userData |= index | index << 17;
}

int CHavokManager::AddKeyframedBody(int node, const scene::Mat4& world, std::vector<BodyHull::Primitive> primitives,
                                    uint32_t filter) {
    Body b;
    b.node = node;
    b.matrix = world;
    b.filter = filter;
    b.keyframed = true;
    AddShapeObjectToLut(b);  // (the constructors' list shape: user data 0, material 0)
    Vec3 lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f};
    const auto include = [&](Vec3 p) {
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
    };
    for (const auto& primitive : primitives) {
        if (primitive.type == 0) {
            for (float x : {-1.f, 1.f})
                for (float y : {-1.f, 1.f})
                    for (float z : {-1.f, 1.f})
                        include(scene::TransformPoint(
                            {x * primitive.half.x, y * primitive.half.y, z * primitive.half.z}, primitive.frame));
        } else if (primitive.type == 1) {
            const Vec3 c = primitive.frame.Translation(), r{primitive.radius, primitive.radius, primitive.radius};
            include(c - r);
            include(c + r);
        }
    }
    if (lo.x <= hi.x) {
        b.boundCentre = (lo + hi) * .5f;
        b.boundRadius = std::sqrt(Dot(hi - b.boundCentre, hi - b.boundCentre));
        b.rayBound = std::all_of(primitives.begin(), primitives.end(),
                                 [](const BodyHull::Primitive& p) { return p.type == 0 || p.type == 1; });
    }
    b.primitives = std::move(primitives);
    return AppendBody(std::move(b));
}

int CHavokManager::CreatePropBox(const Vec3& half, const scene::Mat4& world) {
    Body b;
    b.matrix = scene::Mat4{};
    b.matrix.m[3][0] = world.m[3][0];
    b.matrix.m[3][1] = world.m[3][1];
    b.matrix.m[3][2] = world.m[3][2];
    b.fixed = b.propBox = true;
    b.userData = 0x4000;
    b.filter = 0;
    BodyHull::Primitive box;
    box.type = 0;
    box.half = half;
    b.primitives.push_back(box);
    b.boundRadius = std::sqrt(Dot(half, half));
    b.rayBound = true;
    return AppendBody(std::move(b));
}

// CGameObject::Load 0x306e38 keeps a body found at this node. Otherwise recreate it from the
// level's descriptors (RecreateHKFromDescIndex 0x186d18). AddBody also registers the shape for rays.
int CHavokManager::RecreateHKFromDescIndex(ZeroWorld& world, int node, int descriptor) {
    if (node < 0 || !m_bodyDescs || !m_shapeDescs || descriptor < 0 ||
        size_t(descriptor) >= m_bodyDescs->size()) return -1;
    for (size_t i = 0; i < m_bodies.size(); ++i) {
        auto& b = m_bodies[i];
        if (b.node != node || b.descriptor != descriptor) continue;
        SyncBodyPose(world, int(i));
        return int(i);
    }
    return AddBody(world, node, descriptor, -1);
}

// CProp::InitInstance 0x135748 transfers the mst_ object's descriptor and body to the prop itself.
// Without a master, a single body belongs to the root. Called immediately after the prop's descriptors load.
int CHavokManager::BindVehicleMaster(ZeroWorld& world, int root, int first) {
    if (first < 0 || size_t(first) >= m_bodies.size()) return -1;
    for (size_t i = size_t(first); i < m_bodies.size(); ++i) {
        auto& b = m_bodies[i];
        const char* name = InvertCRC(world.NodeAt(b.node).nameCrc);
        if (b.node != root && m_bodies.size() - size_t(first) != 1 && !(name && std::strstr(name, "mst_")))
            continue;
        b.node = root;
        SyncBodyPose(world, int(i));
        return int(i);
    }
    return -1;
}

void CHavokManager::MakeKeyframed(int index, uint32_t filter) {
    if (index < 0 || size_t(index) >= m_bodies.size()) return;
    auto& body = m_bodies[size_t(index)];
    body.keyframed = true;
    body.fixed = false;
    body.filter = filter;
}

void CHavokManager::MoveKeyframedBody(int index, const scene::Mat4& world, float dt, bool enabled) {
    if (index < 0 || size_t(index) >= m_bodies.size()) return;
    auto& body = m_bodies[size_t(index)];
    body.enabled = enabled;
    body.linear = body.angular = {};
    if (dt > 0) {
        body.linear = (world.Translation() - body.matrix.Translation()) * (1 / dt);
        // the new rotation times the old one's conjugate (as CRagdoll::CalcDelta)
        const auto a = scene::QuatFromMatrix(body.matrix), b = scene::QuatFromMatrix(world);
        const Vec3 u{a.x, a.y, a.z}, v{b.x, b.y, b.z};
        const Vec3 axis = v * a.w - u * b.w + Cross(u, v);
        const float w = a.w * b.w + Dot(u, v);
        const float norm = std::sqrt(w * w + Dot(axis, axis));
        if (norm > 0) {
            const float angle = 2 * scene::det::Acos(std::min(1.f, std::fabs(w) / norm));
            if (angle >= .001f) body.angular = Normalize(axis) * (w < 0 ? -angle / dt : angle / dt);
        }
    }
    body.matrix = world;
    UpdateRayBound(size_t(index));
}

void CHavokManager::SetSolverOwned(int index, bool owned) {
    if (index >= 0 && size_t(index) < m_bodies.size()) m_bodies[size_t(index)].solverOwned = owned;
}

void CHavokManager::SweepFixedBodies(const BodyHull& hull, const scene::Mat4& world, Vec3 localCentre, Vec3 linear,
                                     Vec3 angular, float dt, uint32_t filter, std::vector<BodyContact>& contacts) const {
    if (dt < 0 || hull.vertices.empty()) return;
    Vec3 lo = hull.vertices.front(), hi = lo;
    for (Vec3 v : hull.vertices) {
        lo = {std::min(lo.x, v.x), std::min(lo.y, v.y), std::min(lo.z, v.z)};
        hi = {std::max(hi.x, v.x), std::max(hi.y, v.y), std::max(hi.z, v.z)};
    }
    const Vec3 centre = scene::TransformPoint((lo + hi) * .5f, world);
    const float reach = std::sqrt(Dot(hi - lo, hi - lo)) * .5f + hull.radius + std::sqrt(Dot(linear, linear)) * dt +
                        std::sqrt(Dot(angular, angular)) * dt * std::sqrt(Dot(hi - lo, hi - lo));
    for (size_t index = 0; index < m_bodies.size(); ++index) {
        const auto& body = m_bodies[index];
        if (!body.enabled || !(body.fixed || body.keyframed) || body.solverOwned || body.primitives.empty() ||
            !IsCollisionEnabled(filter, body.filter))
            continue;
        const Vec3 d = m_rayBounds[index].centre - centre;
        const float bodyReach = body.keyframed ? (std::sqrt(Dot(body.linear, body.linear)) +
                                                  std::sqrt(Dot(body.angular, body.angular)) * body.boundRadius) * dt
                                               : 0.f;
        const float within = reach + body.boundRadius + bodyReach;
        if (Dot(d, d) > within * within) continue;
        for (const auto& primitive : body.primitives)
            for (Vec3 v : hull.vertices) {
                const Vec3 p = scene::TransformPoint(v, world);
                const Vec3 r = scene::TransformVector(v - localCentre, world);
                const Vec3 surface = body.linear + Cross(body.angular, p - body.matrix.Translation());
                Vec3 normal;
                float separation = 0;
                if (!PrimitiveContact(primitive, body.matrix, p, (linear + Cross(angular, r) - surface) * dt,
                                      hull.radius, &normal, &separation))
                    continue;
                contacts.push_back({r - normal * hull.radius, normal, separation, int(index), surface});
            }
    }
}

bool CHavokManager::SweepBodies(const Vec3& from, const Vec3& to, float radius, uint32_t filter) const {
    const Vec3 step = to - from, middle = (from + to) * .5f;
    const float reach = std::sqrt(Dot(step, step)) * .5f + radius;
    for (const auto& body : m_bodies) {
        if (!body.enabled || body.primitives.empty() || !IsCollisionEnabled(filter, body.filter)) continue;
        const Vec3 d = scene::TransformPoint(body.boundCentre, body.matrix) - middle;
        const float within = reach + body.boundRadius;
        if (Dot(d, d) > within * within) continue;
        for (const auto& primitive : body.primitives) {
            Vec3 normal;
            float separation = 0;
            if (PrimitiveContact(primitive, body.matrix, from, step, radius, &normal, &separation)) return true;
        }
    }
    return false;
}

bool PrimitiveContact(const BodyHull::Primitive& primitive, const scene::Mat4& world, Vec3 point, Vec3 step,
                      float pad, Vec3* normal, float* separation) {
    const scene::Mat4 frame = scene::Mul(primitive.frame, world);
    const Vec3 axes[3] = {frame.Row(0), frame.Row(1), frame.Row(2)};
    const Vec3 q = point - frame.Translation();
    const Vec3 from{Dot(q, axes[0]), Dot(q, axes[1]), Dot(q, axes[2])};
    const Vec3 move{Dot(step, axes[0]), Dot(step, axes[1]), Dot(step, axes[2])};
    Vec3 local;
    if (primitive.type == 0) {
        const float f[3] = {from.x, from.y, from.z}, m[3] = {move.x, move.y, move.z};
        const float half[3] = {primitive.half.x + pad, primitive.half.y + pad, primitive.half.z + pad};
        const int axis = BoxContact(f, m, half, separation);
        if (axis < 0) return false;
        float n[3] = {0, 0, 0};
        n[axis] = f[axis] < 0 ? -1.f : 1.f;
        local = {n[0], n[1], n[2]};
    } else if (primitive.type == 1) {
        const float radius = primitive.radius + pad;
        const Vec3 end = from + move;
        if (Dot(end, end) >= radius * radius) return false;
        const float distance = std::sqrt(Dot(from, from));
        if (!(distance > 0)) return false;
        local = from * (1 / distance);
        *separation = distance - radius;
    } else if (primitive.type == 3) {
        const float rounding = .05f + pad;
        const Vec3 end = from + move;
        int best = -1;
        float bestEnd = -1e30f;
        for (size_t k = 0; k < primitive.planes.size(); ++k) {
            const auto& pl = primitive.planes[k];
            const float e = pl[0] * end.x + pl[1] * end.y + pl[2] * end.z + pl[3] - rounding;
            if (e >= 0) return false;
            if (e > bestEnd) bestEnd = e, best = int(k);
        }
        if (best < 0) return false;
        const auto& pl = primitive.planes[size_t(best)];
        local = {pl[0], pl[1], pl[2]};
        *separation = pl[0] * from.x + pl[1] * from.y + pl[2] * from.z + pl[3] - rounding;
    } else {
        return false;
    }
    *normal = axes[0] * local.x + axes[1] * local.y + axes[2] * local.z;
    return true;
}

void CHavokManager::DisableBody(int index) {
    m_bodies.at(size_t(index)).enabled = false;
}

namespace {
// a segment (from + t d, t in [0, best)) against the primitive in its own space: the entry fraction and the normal
bool CastPrimitive(int type, const Vec3& halfExtents, float radius, const std::vector<std::array<float, 4>>& planes,
                   const Vec3& from, const Vec3& d, float* t, Vec3* normal) {
    if (type == 1) {  // hkSphereShape
        const float a = scene::Dot(d, d), b = scene::Dot(from, d), c = scene::Dot(from, from) - radius * radius;
        if (a == 0.0f || c < 0.0f) return false;
        const float disc = b * b - a * c;
        if (disc < 0.0f) return false;
        const float r = (-b - std::sqrt(disc)) / a;
        if (r < 0.0f || r > *t) return false;
        *t = r;
        *normal = from + d * r;
        return true;
    }
    // the box and the convex hull: the planes' slab test (the box's six faces at its half extents)
    float enter = -3.4028235e38f, exit = *t;
    Vec3 n{};
    auto plane = [&](const Vec3& pn, float pw) {
        const float den = scene::Dot(pn, d), dist = scene::Dot(pn, from) + pw;
        if (den == 0.0f) return dist <= 0.0f;
        const float r = -dist / den;
        if (den < 0.0f) {
            if (r > enter) enter = r, n = pn;
        } else if (r < exit) {
            exit = r;
        }
        return enter <= exit;
    };
    if (type == 0) {
        const Vec3 h = halfExtents;
        if (!plane({1, 0, 0}, -h.x) || !plane({-1, 0, 0}, -h.x) || !plane({0, 1, 0}, -h.y) ||
            !plane({0, -1, 0}, -h.y) || !plane({0, 0, 1}, -h.z) || !plane({0, 0, -1}, -h.z))
            return false;
    } else if (type == 3) {
        for (const auto& p : planes)
            if (!plane({p[0], p[1], p[2]}, p[3])) return false;
    } else {
        return false;
    }
    if (enter < 0.0f || enter > exit || enter > *t) return false;  // (a start inside the shape: no hit)
    *t = enter;
    *normal = n;
    return true;
}

// the inverse of a rigid transform (the transposed rotation), as hkTransform's setInverse
scene::Mat4 RigidInverse(const scene::Mat4& m) {
    scene::Mat4 r;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) r.m[i][j] = m.m[j][i];
    const Vec3 t = m.Translation();
    for (int j = 0; j < 3; ++j) r.m[3][j] = -(t.x * r.m[0][j] + t.y * r.m[1][j] + t.z * r.m[2][j]);
    return r;
}
}  // namespace

bool CHavokManager::CastBody(const Body& b, const Vec3& from, const Vec3& to, RayHit* best) const {
    bool found = false;
    const auto cast = [&](const scene::Mat4& frame, int type, const Vec3& half, float radius,
                          const std::vector<std::array<float, 4>>& planes) {
        const scene::Mat4 toWorld = scene::Mul(frame, b.matrix);
        const scene::Mat4 inv = RigidInverse(toWorld);
        const Vec3 f = scene::TransformPoint(from, inv), e = scene::TransformPoint(to, inv);
        float t = best->fraction;
        Vec3 n;
        if (!CastPrimitive(type, half, radius, planes, f, e - f, &t, &n)) return;
        if (t >= best->fraction && found) return;
        best->fraction = t;
        best->normal = scene::TransformVector(n, toWorld);
        best->triangle = -1;
        found = true;
    };
    for (int si : b.shapes) {
        const LevelHavokShape& s = (*m_shapeDescs)[size_t(si)];
        cast(s.transform, s.type, s.halfExtents, s.radius, s.planes);
    }
    // a body built from its own primitives (the vehicles' constructor boxes: hkListShape of two hkTransformShape
    // boxes; the list keeps the nearest child hit)
    if (b.shapes.empty())
        for (const auto& p : b.primitives) cast(p.frame, p.type, p.half, p.radius, p.planes);
    return found;
}

bool CHavokManager::CastHull(const std::vector<BodyHull::Primitive>& primitives, const scene::Mat4& world,
                            const Vec3& from, const Vec3& to, RayHit* best) {
    bool found = false;
    for (const auto& p : primitives) {
        const scene::Mat4 toWorld = scene::Mul(p.frame, world);
        const scene::Mat4 inv = RigidInverse(toWorld);
        const Vec3 f = scene::TransformPoint(from, inv), e = scene::TransformPoint(to, inv);
        float t = best->fraction;
        Vec3 n;
        if (!CastPrimitive(p.type, p.half, p.radius, p.planes, f, e - f, &t, &n) || t >= best->fraction) continue;
        best->fraction = t;
        best->normal = scene::TransformVector(n, toWorld);
        best->triangle = -1;
        found = true;
    }
    return found;
}

bool CHavokManager::CastSegment(const Vec3& a, const Vec3& b, float radius, const scene::Mat4& world, const Vec3& from,
                               const Vec3& to, RayHit* best) {
    const scene::Mat4 inv = RigidInverse(world);
    const Vec3 f = scene::TransformPoint(from, inv), d = scene::TransformPoint(to, inv) - f;
    const Vec3 axis = b - a;
    const float axisSq = scene::Dot(axis, axis);
    const auto closest = [&](const Vec3& p) {
        const float s = axisSq > 0 ? std::clamp(scene::Dot(p - a, axis) / axisSq, 0.f, 1.f) : 0.f;
        return a + axis * s;
    };
    {
        const Vec3 c = f - closest(f);
        if (scene::Dot(c, c) <= radius * radius) return false;  // a start inside
    }
    float t = best->fraction;
    bool hit = false;
    // the side: the ray against the infinite cylinder, kept where the point projects inside the segment
    if (axisSq > 0) {
        const Vec3 ao = f - a;
        const Vec3 dp = d - axis * (scene::Dot(d, axis) / axisSq), op = ao - axis * (scene::Dot(ao, axis) / axisSq);
        const float qa = scene::Dot(dp, dp), qb = scene::Dot(dp, op), qc = scene::Dot(op, op) - radius * radius;
        const float disc = qb * qb - qa * qc;
        if (qa > 0 && disc >= 0) {
            const float r = (-qb - std::sqrt(disc)) / qa;
            const float s = scene::Dot(ao + d * r, axis) / axisSq;
            if (r >= 0 && r < t && s >= 0 && s <= 1) t = r, hit = true;
        }
    }
    // the ends: the two spheres
    for (const Vec3& c : {a, b}) {
        const Vec3 o = f - c;
        const float qa = scene::Dot(d, d), qb = scene::Dot(o, d), qc = scene::Dot(o, o) - radius * radius;
        const float disc = qb * qb - qa * qc;
        if (qa == 0 || disc < 0) continue;
        const float r = (-qb - std::sqrt(disc)) / qa;
        if (r >= 0 && r < t) t = r, hit = true;
    }
    if (!hit) return false;
    const Vec3 p = f + d * t;
    best->fraction = t;
    best->normal = scene::TransformVector(p - closest(p), world);
    best->triangle = -1;
    return true;
}

bool CHavokManager::CastWorld(const Vec3& from, const Vec3& to, RayHit* hit, int ignore) const {
    // the hkWorld's collidables: the level body and the objects' rigid bodies; the nearest hit
    RayHit best;
    bool found = CastStatic(from, to, &best);
    if (!found) best.fraction = 1.0f;
    // A body whose bounding sphere the segment misses cannot be hit: skip its per-shape transforms (the same
    // hits; the margin covers the shapes' local-space rounding). Most casts (the camera's, the AI's) miss most bodies.
    const Vec3 dir = to - from;
    const float dirSq = scene::Dot(dir, dir);
    // Bound the rounded expression below at s = 0 and 1. Most bodies
    // miss even that interval, so only nearby ones need a projection.
    const Vec3 lo = Min(from, from + dir), hi = Max(from, from + dir);
    for (size_t i = 0; i < m_rayBounds.size(); ++i) {
        const auto& [c, reach] = m_rayBounds[i];
        if (reach > 0) {
            if (lo.x - c.x > reach || c.x - hi.x > reach || lo.z - c.z > reach || c.z - hi.z > reach)
                continue;
            const float s = dirSq > 0 ? std::clamp(scene::Dot(c - from, dir) / dirSq, 0.f, 1.f) : 0.f;
            const Vec3 off = from + dir * s - c;
            if (scene::Dot(off, off) > reach * reach) continue;
        }
        if (!m_bodies[i].enabled || int(i) == ignore) continue;
        RayHit r = best;
        if (!CastBody(m_bodies[i], from, to, &r)) continue;
        if (found && r.fraction >= best.fraction) continue;
        best = r;
        best.body = int(i);
        found = true;
    }
    // the character boxes (CreateKeyFramedCharacterBox 0x185cd0: axis-aligned hkBoxShape, no user data)
    for (const auto& box : m_characterBoxes) {
        if (!box.used) continue;
        // The inverse is translation alone. Subtract the centre from both
        // endpoints before differencing, preserving CastHull's rounding and ties.
        const Vec3 f = from - box.centre, e = to - box.centre;
        float t = best.fraction;
        Vec3 normal;
        if (!CastPrimitive(0, box.half, 0, {}, f, e - f, &t, &normal) || t >= best.fraction) continue;
        best.fraction = t;
        best.normal = normal;
        best.triangle = -1;
        best.body = -1, best.object = true, best.userData = 0;
        found = true;
    }
    if (CRagdoll::CastSolvers(from, to, &best)) found = true;
    if (found && hit) *hit = best;
    return found;
}

// CHavokManager::InitLoaded 0x18a210 replaces each CRC in the TRI table with a scene
// reference. Resolve in the instantiated world mesh, not in the list of templates.
void CHavokManager::ResolveObjectTable(const LevelCollision& collision, const ZeroWorld& world, int root) {
    m_objectNodes.clear();
    if (root < 0) return;
    for (auto crc : collision.objectCrcs) m_objectNodes.push_back(world.Find(root, crc));
    if (std::getenv("FSW_DEV_HKBODIES") && !m_objectNodes.empty()) {
        const int node = m_objectNodes.front();
        MMI::BootLog("TRI object table %zu entries, slot zero %08x", m_objectNodes.size(),
                     node < 0 ? 0 : world.Scene().nodes[size_t(node)].nameCrc);
    }
}

// CSceneManager::GetHitObject 0x1a3888 / GetOrderedObject 0x1a3850. Solver shapes with
// zero user data return 0xffff. CreateMySphere's 0x1000 is a real reference to entry zero.
int CHavokManager::GetOrderedObject(uint32_t material) const {
    const size_t i = material & 0xfff;
    return (material & 0xffff) != 0xffff && i < m_objectNodes.size() ? m_objectNodes[i] : -1;
}

float CHavokManager::Friction(const RayHit& hit) const {
    if (hit.body < 0 || size_t(hit.body) >= m_bodies.size()) return .8f;
    const auto& body = m_bodies[size_t(hit.body)];
    return body.keyframed && body.descriptor < 0 ? kVehicleFriction : body.propBox ? kCharacterBoxFriction : kDescriptorFriction;
}

uint16_t CHavokManager::Material(int triangle) const {
    return triangle >= 0 && size_t(triangle) < m_tris.size() ? m_tris[size_t(triangle)].material : 0;
}

// ---- CHavokUtils::CastRay 0x18fac0
bool CHavokUtils::CastRay(const Vec3& from, const Vec3& to, uint32_t* material, Vec3* hit, Vec3* normal,
                          float* fraction, int flags, int* body, bool* object) {
    if (object) *object = false;
    const CHavokManager* hm = CHavokManager::Get();
    if (!hm->HasWorld()) return false;
    CHavokManager::RayHit r;
    if ((flags & 3) == 3) {
        if (!hm->CastWorld(from, to, &r)) return false;
        const Vec3 d = to - from;
        if (hit) *hit = from + d * r.fraction;
        if (normal) *normal = scene::Normalize(r.normal);  // (rotated by the hit body's rotation: the level's is 1)
        if (fraction) *fraction = r.fraction;
        if (body) *body = r.body;
        if (object) *object = r.object;
        // 0x18fac0 tests a body's user data before looking at the optional
        // material output. Only mesh triangles skip the lookup without it.
        if (r.body < 0 && !r.object && !material) return true;
        const uint32_t value = r.body >= 0 ? hm->Bodies()[size_t(r.body)].userData & 0xffffu :
                               r.object   ? r.userData & 0xffffu :
                                            hm->Material(r.triangle);
        const uint32_t cls = value >> 12;
        if (material) *material = (r.body >= 0 || r.object) && !value ? 0xffffffffu : value;
        if (!((cls == 0xe && !(flags & 4)) || cls == 0xb)) return true;
        // shoot-through: again from 0.05 past the hit, while that is still inside the segment
        const Vec3 p = hit ? *hit : from + d * r.fraction;
        const Vec3 next = p + scene::Normalize(d) * 0.05f;
        const Vec3 rest = next - from;
        if (scene::Dot(rest, rest) < scene::Dot(d, d))
            return CastRay(next, to, material, hit, normal, fraction, flags, body, object);
        return false;
    }
    if (!(flags & 1)) return false;
    if (!hm->CastStatic(from, to, &r)) return false;
    const Vec3 d = to - from;
    if (hit) *hit = from + d * r.fraction;
    if (normal) *normal = scene::Normalize(r.normal);
    if (body) *body = -1;
    if (fraction) {
        const float len = std::sqrt(scene::Dot(d, d));
        *fraction = len == 0.0f ? 0.0f : r.fraction / len;
    }
    if (material) *material = hm->Material(r.triangle);
    return true;
}

// ---- CPhysicsManager
namespace {
float sTimeScale = 1.0f;
}
void CPhysicsManager::SetTimeScale(float s) { sTimeScale = s; }
float CPhysicsManager::TimeScale() { return sTimeScale; }
// CParticleManager::TraceLine 0x2a8040, CParticleEffect::TraceLine
// 0x2a4e40 and CParticleEmitter::TraceLine 0x2a6898. Physical effects
// and their emitters are visited in insertion order. Return the first
// overlapping particle's centre and the segment direction.
bool CPhysicsManager::TraceParticles(const Vec3& from, const Vec3& to, Vec3* hit, Vec3* normal) {
    const auto& physical = effects::ParticleManager::Get()->PhysicalEffects();
    if (physical.empty()) return false;
    const auto& pool = effects::ParticlePool::Get();
    const Vec3 delta = to - from;
    const float length2 = scene::Dot(delta, delta);
    for (const auto& effect : physical) {
        for (const auto& emitter : effect->Emitters()) {
            for (int i = emitter->first; i >= 0; i = pool[i].next) {
                const auto& particle = pool[i];
                Vec3 offset = particle.pos - from;
                const float along = scene::Dot(offset, delta);
                if (along > 0) {
                    if (along >= length2) offset = offset - delta;
                    else offset = offset - delta * along * (1.0f / length2);
                }
                const float radius = particle.size * 0.5f;
                if (scene::Dot(offset, offset) >= radius * radius) continue;
                if (hit) *hit = particle.pos;
                if (normal) *normal = scene::Normalize(delta);
                return true;
            }
        }
    }
    return false;
}

// 0x1a20a0 / 0x1a1fb8 copy both endpoints before writing through the caller's
// outputs. A rejected contact still writes hit, but only a successful cast
// shortens the segment tested against particles.
static bool TraceScene(Vec3 from, Vec3 to, Vec3* hit, Vec3* normal, bool particles, int flags) {
    Vec3 scratch;
    Vec3* contact = hit ? hit : &scratch;
    const bool geometry = CHavokUtils::CastRay(from, to, nullptr, contact, normal, nullptr, flags);
    if (particles && CPhysicsManager::TraceParticles(from, geometry ? *contact : to, hit, normal)) return true;
    return geometry;
}

bool CPhysicsManager::TraceLine(const Vec3& from, const Vec3& to, Vec3* hit, Vec3* normal, bool particles,
                                bool extra) {
    return TraceScene(from, to, hit, normal, particles, extra ? 7 : 3);
}

bool CPhysicsManager::TraceLine(const Vec3& from, const Vec3& to, Vec3* hit, Vec3* normal, float* fraction) {
    // 0x1a21a0 also permits an endpoint as the output.
    const Vec3 start = from, end = to;
    return CHavokUtils::CastRay(start, end, nullptr, hit, normal, fraction, 3);
}

bool CPhysicsManager::TraceLineNoDyn(const Vec3& from, const Vec3& to, Vec3* hit, Vec3* normal, bool particles) {
    return TraceScene(from, to, hit, normal, particles, 1);
}

// 0x1a1c88
CHuman* CPhysicsManager::CharactersTraceLine(const Vec3& from, const Vec3& to, Vec3& hit, float& fraction,
                                             int& bodyPart, int* bone) {
    const Vec3 d = from - to;
    if (!(0.0001f <= d.x * d.x + d.y * d.y + d.z * d.z)) return nullptr;
    CHuman* best = nullptr;
    float nearest = 8000001.0f;
    const CHuman::CollBone* matched = nullptr;  // (the original's bone slot, written by every matching TraceLine)
    const CAIManager* ai = CAIManager::Get();
    if (!ai) return nullptr;
    for (CAISoldier* s : ai->AllSoldiers()) {
        CHuman* h = s->body;
        if (!h || !h->world || !(s->actorFlags & 2) || h->invincible || h->bodyState == 6) continue;
        Vec3 p;
        float f = 0;
        if (!h->TraceLine(from, to, p, f, &matched) || !(std::fabs(f) < std::fabs(nearest))) continue;
        hit = p;
        best = h;
        nearest = f;
        if (bone) *bone = matched->a;
    }
    if (best) {
        fraction = nearest;
        bodyPart = BodyPartOfBone(matched->name);
    }
    return best;
}

int CPhysicsManager::BodyPartOfBone(uint32_t name) {
    switch (name) {
    case 0xbd32e86cu: return 0;  // head
    case 0x992e3324u: return 2;  // upLeftArm
    case 0x7b8d8a6bu: return 3;  // lwLeftArm
    case 0xf7d26357u: return 4;  // upRightArm
    case 0x98403140u: return 5;  // lwRightArm
    case 0xdc47b430u: return 6;  // leftThigh
    case 0xa8b92f9cu: return 7;  // leftCalf
    case 0x5b9c3115u: return 8;  // rightThigh
    case 0xce88d792u: return 9;  // rightCalf
    default: return 1;           // torso (and Bound)
    }
}

// 0x423298
Vec3 ZeroPointRayDistance(const Vec3& p, const Vec3& a, const Vec3& b) {
    const Vec3 v = b - a;
    const float vv = scene::Dot(v, v);
    const float t = scene::Dot(v, p - a);
    if (t < 0.0f) return a;
    if (vv < t) return b;
    return a + v * (t / vv);
}

// 0x423478
void ZeroRayRayDistance(const Vec3& a0, const Vec3& a1, const Vec3& b0, const Vec3& b1, Vec3& onA, Vec3& onB) {
    const Vec3 u = a1 - a0, v = b1 - b0, r = a0 - b0;
    const float uu = scene::Dot(u, u), vv = scene::Dot(v, v), b = -scene::Dot(u, v);
    const float ur = scene::Dot(u, r), vr = scene::Dot(v, r);
    float det = uu * vv - b * b;
    if (std::fabs(det) < 0.0001f) {
        onA = a0;
        onB = ZeroPointRayDistance(a0, b0, b1);
        return;
    }
    det = 1.0f / det;
    const float s = (-ur * vv - b * vr) * det;
    const float t = (uu * vr - -ur * b) * det;
    // both clamped: the end of A against B and the end of B against A, the closer pair (B's on a tie)
    auto pick = [&](const Vec3& ea, const Vec3& eb) {
        const Vec3 qb = ZeroPointRayDistance(ea, b0, b1);
        const Vec3 qa = ZeroPointRayDistance(eb, a0, a1);
        const Vec3 da = ea - qb, db = eb - qa;
        const float la = scene::Dot(da, da), lb = scene::Dot(db, db);
        if (la < lb) {
            onA = ea;
            onB = qb;
        } else {
            onA = qa;
            onB = eb;
        }
    };
    if (1.0f < s) {
        if (1.0f < t) return pick(a1, b1);
        if (t < 0.0f) return pick(a1, b0);
        onA = a1;
        onB = ZeroPointRayDistance(a1, b0, b1);
        return;
    }
    if (0.0f <= s) {
        if (t < 0.0f) {
            onA = ZeroPointRayDistance(b0, a0, a1);
            onB = b0;
        } else if (t <= 1.0f) {
            onA = a0 + u * s;
            onB = b0 + v * t;
        } else {
            onA = ZeroPointRayDistance(b1, a0, a1);
            onB = b1;
        }
        return;
    }
    if (t < 0.0f) return pick(a0, b0);
    if (1.0f < t) return pick(a0, b1);
    onA = a0;
    onB = ZeroPointRayDistance(a0, b0, b1);
}

namespace CFSWCollisionListener {

uint32_t SurfaceCue(int a, int b) {
    // DAT_004fd658 (the rows' unused upper part is zero)
    static const uint32_t kCue[16][16] = {
        {0x5e4ef3ffu},
        {0x5e4ef3ffu, 0xc48723dbu},
        {0x9f53ac1du, 0x9f53ac1du, 0x9f53ac1du},
        {0xc48723dbu, 0x9f53ac1du, 0x9f53ac1du, 0x9f53ac1du},
        {0xcd6c3394u, 0xc48723dbu, 0x9f53ac1du, 0xc48723dbu, 0xcd6c3394u},
        {0xcd6c3394u, 0xc48723dbu, 0x9f53ac1du, 0xc48723dbu, 0xcd6c3394u, 0xcd6c3394u},
        {0xcd6c3394u, 0xc48723dbu, 0x9f53ac1du, 0xc48723dbu, 0xcd6c3394u, 0xcd6c3394u, 0xcd6c3394u},
        {0xcd6c3394u, 0xc48723dbu, 0x9f53ac1du, 0xc48723dbu, 0xcd6c3394u, 0xcd6c3394u, 0xcd6c3394u, 0xcd6c3394u},
        {0x45b8e38bu, 0x45b8e38bu, 0x9f53ac1du, 0x45b8e38bu, 0x45b8e38bu, 0x45b8e38bu, 0xcd6c3394u, 0x45b8e38bu, 0x45b8e38bu},
        {0x45b8e38bu, 0x9f53ac1du, 0x9f53ac1du, 0x45b8e38bu, 0x45b8e38bu, 0x45b8e38bu, 0x45b8e38bu, 0x45b8e38bu, 0x45b8e38bu, 0x45b8e38bu},
        {0xcd6c3394u, 0xc48723dbu, 0x9f53ac1du, 0xc48723dbu, 0xcd6c3394u, 0xcd6c3394u, 0x45b8e38bu, 0xcd6c3394u, 0x45b8e38bu, 0x45b8e38bu, 0xcd6c3394u},
        {0xcd6c3394u, 0xc48723dbu, 0x9f53ac1du, 0xc48723dbu, 0xcd6c3394u, 0xcd6c3394u, 0xcd6c3394u, 0xcd6c3394u, 0x45b8e38bu, 0x45b8e38bu, 0xcd6c3394u, 0xcd6c3394u},
        {0xcd6c3394u, 0xc48723dbu, 0x9f53ac1du, 0xc48723dbu, 0xcd6c3394u, 0xcd6c3394u, 0xcd6c3394u, 0xcd6c3394u, 0x45b8e38bu, 0x45b8e38bu, 0xcd6c3394u, 0xcd6c3394u, 0xcd6c3394u},
        {0xcd6c3394u, 0xc48723dbu, 0x9f53ac1du, 0xc48723dbu, 0xcd6c3394u, 0xcd6c3394u, 0xcd6c3394u, 0xcd6c3394u, 0x45b8e38bu, 0x45b8e38bu, 0xcd6c3394u, 0xcd6c3394u, 0xcd6c3394u, 0xcd6c3394u},
        {0xcd6c3394u, 0xc48723dbu, 0x9f53ac1du, 0xc48723dbu, 0xcd6c3394u, 0xcd6c3394u, 0xcd6c3394u, 0xcd6c3394u, 0x45b8e38bu, 0x45b8e38bu, 0xcd6c3394u, 0xcd6c3394u, 0xcd6c3394u, 0xcd6c3394u, 0xcd6c3394u},
        {0x5e4ef3ffu, 0x5e4ef3ffu, 0x5e4ef3ffu, 0x5e4ef3ffu, 0x5e4ef3ffu, 0x5e4ef3ffu, 0x5e4ef3ffu, 0x5e4ef3ffu, 0x5e4ef3ffu, 0x5e4ef3ffu, 0x5e4ef3ffu, 0x5e4ef3ffu, 0x5e4ef3ffu, 0x5e4ef3ffu, 0x5e4ef3ffu, 0x5e4ef3ffu},
    };
    const int hi = std::max(a, b) & 0xf, lo = std::min(a, b) & 0xf;
    return kCue[hi][lo];
}

void ContactPointAdded(int material, float& cooldown, float mass, float velocity, const scene::Vec3& point) {
    if (!(1.0f <= std::fabs(velocity)) || velocity < -1e15f || 1e15f < velocity) return;
    for (float c : {point.x, point.y, point.z})
        if (!(-1e15f <= c && c <= 1e15f)) return;
    if (material < 0 || 0.0f < cooldown) return;
    cooldown = 0.4f;
    effects::EffectsManager::Get()->HavokCollisionHit(SurfaceCue(material, 0), point, velocity, mass);
}

void ContactPointAdded(int materialA, float& cooldownA, int materialB, float& cooldownB, float mass, float velocity,
                       const scene::Vec3& point) {
    if (!(1.0f <= std::fabs(velocity)) || velocity < -1e15f || 1e15f < velocity) return;
    for (float c : {point.x, point.y, point.z})
        if (!(-1e15f <= c && c <= 1e15f)) return;
    if (materialA < 0 || materialB < 0 || 0.0f < cooldownA || 0.0f < cooldownB) return;
    cooldownA = cooldownB = 0.4f;
    effects::EffectsManager::Get()->HavokCollisionHit(SurfaceCue(materialA, materialB), point, velocity, mass);
}

}  // namespace CFSWCollisionListener

}  // namespace fsw::game
