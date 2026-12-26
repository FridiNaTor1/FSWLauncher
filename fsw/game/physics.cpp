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

#include "dev_switch.h"
#include "effects/effects_manager.h"
#include "game/ragdoll.h"
#include "effects/particles.h"
#include "game/ai.h"
#include "game/objects.h"
#include "game/zero_world.h"
#include "scene/anim.h"
#include "scene/det_math.h"
#include "scene/float4.h"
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

// A box against four others at once, stored as their least x, y, z and their greatest x, y, z
struct BoxQuery {
    scene::F4 lx, ly, lz, hx, hy, hz;
    BoxQuery(const Vec3& lo, const Vec3& hi)
        : lx(scene::F4::all(lo.x)), ly(scene::F4::all(lo.y)), lz(scene::F4::all(lo.z)), hx(scene::F4::all(hi.x)),
          hy(scene::F4::all(hi.y)), hz(scene::F4::all(hi.z)) {}
    // Their widest gap on an axis, for each of the four: above 0 they are apart. False when all four are.
    bool Touches(const float* four, float* apart) const {
        using scene::F4;
        const F4 before = Max(Max(F4::load(four) - hx, F4::load(four + 4) - hy), F4::load(four + 8) - hz);
        const F4 behind = Max(Max(lx - F4::load(four + 12), ly - F4::load(four + 16)), lz - F4::load(four + 20));
        const F4 gap = Max(before, behind);
        if (gap.least() > 0) return false;
        gap.store(apart);
        return true;
    }
};

// BoxRay for four such boxes with some room around them: none that its test accepts is apart here.
struct WideRay {
    scene::F4 nearX, nearY, nearZ, farX, farY, farZ, ix, iy, iz;
    size_t x, y, z;  // where the planes are that the ray meets first
    explicit WideRay(const BoxRay& ray) {
        using scene::F4;
        const auto axis = [](float from, float inverse, size_t least, F4* entry, F4* exit, F4* scale) {
            constexpr float room = .01f;
            const float i = inverse == 0 ? 1e30f : std::clamp(inverse, -1e30f, 1e30f);
            *entry = F4::all(i > 0 ? from + room : from - room);
            *exit = F4::all(i > 0 ? from - room : from + room);
            *scale = F4::all(i);
            return i > 0 ? least : least + 12;
        };
        x = axis(ray.from.x, ray.inverse.x, 0, &nearX, &farX, &ix);
        y = axis(ray.from.y, ray.inverse.y, 4, &nearY, &farY, &iy);
        z = axis(ray.from.z, ray.inverse.z, 8, &nearZ, &farZ, &iz);
    }
    bool Meets(const float* four, float exit, float* apart) const {
        using scene::F4;
        const F4 enter = Max(Max((F4::load(four + x) - nearX) * ix, (F4::load(four + y) - nearY) * iy),
                             Max((F4::load(four + z) - nearZ) * iz, F4::all(0)));
        const F4 leave = Min(Min((F4::load(four + 12 - x) - farX) * ix, (F4::load(four + 20 - y) - farY) * iy),
                             Min((F4::load(four + 28 - z) - farZ) * iz, F4::all(exit)));
        const F4 gap = enter - leave;
        if (gap.least() > 0) return false;
        gap.store(apart);
        return true;
    }
};

// HitTriangle divides by the square of the sine of a triangle's first corner. Where that is next to nothing, or the
// triangle is huge, the rounding is not small, and what it takes may lie well beside the triangle.
bool Unsure(const Vec3& one, const Vec3& two, float* reach) {
    const Vec3 third = two - one;
    const float d1 = scene::Dot(one, one), d2 = scene::Dot(two, two), across = scene::Dot(one, two);
    *reach = std::sqrt(std::max({d1, d2, scene::Dot(third, third)}));
    return !(d1 * d2 - across * across > 2.5e-3f * d1 * d2) || !(*reach < 200);
}

// A segment against a leaf's triangles, all at once with some room: each one that HitTriangle takes is near here. The
// products are distances times the lengths of the edges and of the segment, so the room is never less than kRoom
// metres, which is much more than any rounding of either.
struct LeafRay {
    static constexpr float kRoom = .03f;
    scene::F4 fx, fy, fz, dx, dy, dz;
    float size;  // not less than the segment's length
    LeafRay(const Vec3& from, const Vec3& d)
        : fx(scene::F4::all(from.x)), fy(scene::F4::all(from.y)), fz(scene::F4::all(from.z)), dx(scene::F4::all(d.x)),
          dy(scene::F4::all(d.y)), dz(scene::F4::all(d.z)), size(std::fabs(d.x) + std::fabs(d.y) + std::fabs(d.z)) {}
    // A bit for each (`v`, `reach`: CHavokManager::Leaf's)
    unsigned Near(const float* v, float reach, float exit) const {
        using scene::F4;
        const F4 ax = F4::load(v + 12), ay = F4::load(v + 16), az = F4::load(v + 20);
        const F4 bx = F4::load(v + 24), by = F4::load(v + 28), bz = F4::load(v + 32);
        const F4 tx = fx - F4::load(v), ty = fy - F4::load(v + 4), tz = fz - F4::load(v + 8);
        const F4 px = dy * bz - dz * by, py = dz * bx - dx * bz, pz = dx * by - dy * bx;
        const F4 qx = ty * az - tz * ay, qy = tz * ax - tx * az, qz = tx * ay - ty * ax;
        const F4 whole = ax * px + ay * py + az * pz;
        const F4 one = SignOf(whole, tx * px + ty * py + tz * pz), two = SignOf(whole, dx * qx + dy * qy + dz * qz);
        const F4 along = SignOf(whole, bx * qx + by * qy + bz * qz), size4 = Abs(whole);
        const F4 inside = Min(Min(one, two), size4 - one - two) + F4::all(kRoom * reach * size);
        const F4 within = Min(along, size4 * exit - along) + F4::all(kRoom * reach * reach);
        const F4 least = Min(inside, within);
        if (least.most() < 0) return 0;
        float each[4];
        least.store(each);
        return unsigned(!(each[0] < 0)) | unsigned(!(each[1] < 0)) << 1 | unsigned(!(each[2] < 0)) << 2 |
               unsigned(!(each[3] < 0)) << 3;
    }
};
// Build stops at a depth of 48, and a Wide leaves at most three more on the stack than it takes.
constexpr int kWideStack = 48 * 3 + 4;

Vec3 Min(const Vec3& a, const Vec3& b) { return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)}; }
Vec3 Max(const Vec3& a, const Vec3& b) { return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)}; }
}  // namespace

void PlanBoxes::Set(size_t index, const Vec3& lo, const Vec3& hi) {
    constexpr float inf = std::numeric_limits<float>::infinity();
    const auto grow = [](std::vector<float>* all, size_t size) {
        while (all->size() < size) all->insert(all->end(), {inf, inf, inf, inf, inf, inf, inf, inf,
                                                            -inf, -inf, -inf, -inf, -inf, -inf, -inf, -inf});
    };
    const auto put = [](float* four, size_t lane, float x0, float z0, float x1, float z1) {
        four[lane] = x0, four[lane + 4] = z0, four[lane + 8] = x1, four[lane + 12] = z1;
    };
    const size_t group = index / kGroup, floats = kGroup / 4 * kFour;
    grow(&m_boxes, (group + 1) * floats);
    grow(&m_groups, (group / 4 + 1) * kFour);
    put(m_boxes.data() + index / 4 * kFour, index % 4, lo.x, lo.z, hi.x, hi.z);
    const float* four = m_boxes.data() + group * floats;
    scene::F4 x0 = scene::F4::load(four), z0 = scene::F4::load(four + 4), x1 = scene::F4::load(four + 8),
              z1 = scene::F4::load(four + 12);
    for (size_t k = kFour; k < floats; k += kFour) {
        x0 = Min(x0, scene::F4::load(four + k)), z0 = Min(z0, scene::F4::load(four + k + 4));
        x1 = Max(x1, scene::F4::load(four + k + 8)), z1 = Max(z1, scene::F4::load(four + k + 12));
    }
    put(m_groups.data() + group / 4 * kFour, group % 4, x0.least(), z0.least(), x1.most(), z1.most());
}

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
    m_plan.Clear();
    m_characterBoxes.clear();
    m_ghostWalls.clear();
    m_deathShapeFraction = 1;
    m_deferred.clear();
    m_lastGroup = kDestroyedGroup;
    m_objectNodes.clear();
    m_objectTableNext = 0;
    // (with their memory, several MB: the next level's file is read before they are filled again)
    const auto release = [](auto&... v) { (std::remove_reference_t<decltype(v)>().swap(v), ...); };
    release(m_verts, m_tris, m_faces, m_order, m_nodes, m_wide, m_leaves);
    m_grid = LeafGrid{};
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
    if (!m_tris.empty()) {
        Build(0, int(m_tris.size()), 0);
        BuildLeaves();
        m_wide.reserve(m_nodes.size() / 4 + 1);
        Widen(0);
    }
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
    auto range = [&](const Node& n, int* x0, int* x1, int* z0, int* z1) {
        *x0 = std::clamp(GridIndex(n.lo.x - kGridMargin, g.x0, g.inverseCell), 0, g.nx - 1);
        *x1 = std::clamp(GridIndex(n.hi.x + kGridMargin, g.x0, g.inverseCell), 0, g.nx - 1);
        *z0 = std::clamp(GridIndex(n.lo.z - kGridMargin, g.z0, g.inverseCell), 0, g.nz - 1);
        *z1 = std::clamp(GridIndex(n.hi.z + kGridMargin, g.z0, g.inverseCell), 0, g.nz - 1);
    };
    g.start.assign(size_t(g.nx) * size_t(g.nz) + 1, 0);
    int x0, x1, z0, z1;
    for (const Leaf& leaf : m_leaves) {
        range(m_nodes[size_t(leaf.node)], &x0, &x1, &z0, &z1);
        for (int z = z0; z <= z1; ++z)
            for (int x = x0; x <= x1; ++x) ++g.start[size_t(z) * size_t(g.nx) + size_t(x) + 1];
    }
    for (size_t i = 1; i < g.start.size(); ++i) g.start[i] = g.start[i - 1] + ((g.start[i] + 3) & ~3);
    constexpr float inf = std::numeric_limits<float>::infinity();
    g.leaves.resize(size_t(g.start.back()));
    g.boxes.resize(g.leaves.size() * 6);
    for (size_t i = 0; i < g.boxes.size(); ++i) g.boxes[i] = i % 24 < 12 ? inf : -inf;
    std::vector<int> fill(g.start.begin(), g.start.end() - 1);
    for (size_t leaf = 0; leaf < m_leaves.size(); ++leaf) {
        const Node& n = m_nodes[size_t(m_leaves[leaf].node)];
        range(n, &x0, &x1, &z0, &z1);
        for (int z = z0; z <= z1; ++z)
            for (int x = x0; x <= x1; ++x) {
                const size_t k = size_t(fill[size_t(z) * size_t(g.nx) + size_t(x)]++);
                g.leaves[k] = int(leaf);
                float* box = g.boxes.data() + k / 4 * 24 + k % 4;
                box[0] = n.lo.x, box[4] = n.lo.y, box[8] = n.lo.z;
                box[12] = n.hi.x, box[16] = n.hi.y, box[20] = n.hi.z;
            }
    }
    m_grid = std::move(g);
}

CHavokManager::GridCell CHavokManager::CellOf(const Vec3& lo, const Vec3& hi) const {
    const auto& g = m_grid;
    if (g.nx == 0) return {};
    const int x = GridIndex(lo.x - kGridMargin, g.x0, g.inverseCell), z = GridIndex(lo.z - kGridMargin, g.z0, g.inverseCell);
    if (x < 0 || z < 0 || x >= g.nx || z >= g.nz || GridIndex(hi.x + kGridMargin, g.x0, g.inverseCell) != x ||
        GridIndex(hi.z + kGridMargin, g.z0, g.inverseCell) != z)
        return {};
    const size_t cell = size_t(z) * size_t(g.nx) + size_t(x), first = size_t(g.start[cell]);
    return {g.leaves.data() + first, g.boxes.data() + first * 6, g.start[cell + 1] - g.start[cell]};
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

// (Build makes the leaves in the order of their triangles)
void CHavokManager::BuildLeaves() {
    m_leaves.reserve(size_t(std::count_if(m_nodes.begin(), m_nodes.end(), [](const Node& n) { return n.left < 0; })));
    for (size_t i = 0; i < m_nodes.size(); ++i) {
        Node& n = m_nodes[i];
        if (n.left >= 0) continue;
        n.right = int(m_leaves.size());
        Leaf& leaf = m_leaves.emplace_back();
        leaf = {{}, 0, int(i), n.first, n.count};
        for (int k = 0; k < 4; ++k) {
            const auto& t = m_tris[size_t(m_order[size_t(n.first + std::min(k, n.count - 1))])];
            const Vec3 a = m_verts[t.v[0]];
            Vec3 one = m_verts[t.v[1]] - a, two = m_verts[t.v[2]] - a;
            float reach;
            if (Unsure(one, two, &reach)) one = two = {};  // (always near, so that HitTriangle decides)
            else leaf.reach = std::max(leaf.reach, reach);
            const Vec3 parts[3] = {a, one, two};
            for (int part = 0; part < 3; ++part) {
                float* v = leaf.v + part * 12 + k;
                v[0] = parts[part].x, v[4] = parts[part].y, v[8] = parts[part].z;
            }
        }
    }
}

int CHavokManager::Widen(int node) {
    // open the largest boxes until there are four
    std::vector<int> open{node};
    while (open.size() < 4) {
        auto largest = open.end();
        float most = -1;
        for (auto it = open.begin(); it != open.end(); ++it) {
            const Node& n = m_nodes[size_t(*it)];
            const Vec3 e = n.hi - n.lo;
            const float area = e.x * e.y + e.y * e.z + e.z * e.x;
            if (n.left >= 0 && area > most) largest = it, most = area;
        }
        if (largest == open.end()) break;
        const Node& n = m_nodes[size_t(*largest)];
        *largest = n.right;
        open.insert(largest, n.left);
    }
    const size_t index = m_wide.size();
    m_wide.emplace_back();
    for (size_t k = 0; k < 4; ++k) {
        // (an empty place: a point that nothing reaches)
        constexpr float away = 1e18f;
        Vec3 lo{away, away, away}, hi = lo;
        int next = -1;
        if (k < open.size()) {
            const Node& n = m_nodes[size_t(open[k])];
            lo = n.lo, hi = n.hi;
            next = n.left < 0 ? ~n.right : Widen(open[k]);
        }
        Wide& w = m_wide[index];
        w.next[k] = next;
        w.boxes[k] = lo.x, w.boxes[k + 4] = lo.y, w.boxes[k + 8] = lo.z;
        w.boxes[k + 12] = hi.x, w.boxes[k + 16] = hi.y, w.boxes[k + 20] = hi.z;
    }
    return int(index);
}

// One triangle against the segment from + s * d (s in [0, best->fraction]): both sides hit (the mesh shape's
// triangles have no back face culling); the normal faces the segment's start.
bool CHavokManager::HitTriangle(int t, const Vec3& from, const Vec3& d, RayHit* best) const {
    const LevelCollision::Triangle& tr = m_tris[size_t(t)];
    return HitTriangle(m_verts[tr.v[0]], m_verts[tr.v[1]], m_verts[tr.v[2]], t, from, d, best);
}

bool CHavokManager::HitTriangle(const Vec3& a, const Vec3& b, const Vec3& c, int t, const Vec3& from, const Vec3& d,
                                RayHit* best) {
    const Vec3 e1 = b - a, e2 = c - a;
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

// What a thread remembers of the level meshes, which never change
struct CHavokManager::RayMemory {
    // UpdateVisual (0x13d2e8) repeats the same ground rays on parked vehicles, and shell cases at rest theirs: whole
    // rays, two in a place, the later one first. CastWorld still checks moving bodies on every call.
    struct Ray {
        uint64_t mesh = 0;
        Vec3 from, to;
        RayHit result;
    };
    std::array<Ray, 512> rays;
    // InTheAir's cubes: the mesh, the place, and whether it is empty
    std::array<uint64_t, 1024> cubes{};
    // What was in the way of the last long ray between two places
    struct Blocker {
        uint64_t mesh = 0;
        int triangle = -1;
    };
    std::array<Blocker, 256> blockers;
};
namespace {
uint32_t Mix(uint32_t hash, uint32_t v) { return (hash ^ hash >> 15 ^ v) * 0x9e3779b1u; }
}  // namespace

bool CHavokManager::EmptyCube(const Vec3& centre, float half) const {
    bool empty = true;
    const Vec3 room{half, half, half};
    VisitLeaves(centre - room, centre + room, [&](int i) {
        const int t = m_order[size_t(i)];
        const auto& tr = m_tris[size_t(t)];
        const Vec3 a = m_verts[tr.v[0]] - centre, b = m_verts[tr.v[1]] - centre, c = m_verts[tr.v[2]] - centre;
        const Vec3 n = m_faces[size_t(t)];
        const auto beside = [&](float u, float v, float w) {
            return std::min({u, v, w}) > half || std::max({u, v, w}) < -half;
        };
        float reach;
        empty = !Unsure(b - a, c - a, &reach) &&
                (beside(a.x, b.x, c.x) || beside(a.y, b.y, c.y) || beside(a.z, b.z, c.z) ||
                 std::fabs(Dot(a, n)) > half * (std::fabs(n.x) + std::fabs(n.y) + std::fabs(n.z)) + .01f);
        return empty;
    });
    return empty;
}

// A cloud's particles move a few centimetres a tick, most of them nowhere near the mesh. Whether there is any of it in
// the half metre around such a step is asked once and remembered.
bool CHavokManager::InTheAir(const Vec3& lo, const Vec3& hi, RayMemory* memory) const {
    constexpr float size = .5f, half = size / 2 + .15f;
    const float x = (lo.x + hi.x) * (.5f / size), y = (lo.y + hi.y) * (.5f / size), z = (lo.z + hi.z) * (.5f / size);
    if (!(std::max({std::fabs(x), std::fabs(y), std::fabs(z)}) < 8190)) return false;
    const auto place = [](float v) { return int(v + 8192) - 8192; };
    const int i = place(x), j = place(y), k = place(z);
    const Vec3 centre{(float(i) + .5f) * size, (float(j) + .5f) * size, (float(k) + .5f) * size};
    if (lo.x < centre.x - half || lo.y < centre.y - half || lo.z < centre.z - half || hi.x > centre.x + half ||
        hi.y > centre.y + half || hi.z > centre.z + half)
        return false;
    const uint64_t key = (m_meshId & 0xfffff) << 44 | uint64_t(i & 0x3fff) << 30 | uint64_t(j & 0x3fff) << 16 |
                         uint64_t(k & 0x3fff) << 2 | 2;
    uint64_t& known = memory->cubes[Mix(Mix(Mix(0, uint32_t(i)), uint32_t(j)), uint32_t(k)) >> 22];
    if ((known & ~uint64_t(1)) != key) known = key | uint64_t(EmptyCube(centre, half + .05f));
    return known & 1;
}

bool CHavokManager::CastStatic(const Vec3& from, const Vec3& to, RayHit* hit, float limit) const {
    if (m_nodes.empty()) return false;
    static thread_local RayMemory memory;
    const Vec3 lo = Min(from, to), hi = Max(from, to);
    if (InTheAir(lo, hi, &memory)) return false;
    RayMemory::Ray* pair = nullptr;
    if (limit == 1.0f) {
        uint32_t hash = 0;
        for (float v : {from.x, from.y, from.z, to.x, to.y, to.z}) hash = Mix(hash, std::bit_cast<uint32_t>(v));
        pair = &memory.rays[(hash >> 24) * 2];
        for (const auto* ray : {pair, pair + 1}) {
            if (ray->mesh != m_meshId || std::memcmp(&ray->from, &from, sizeof from) || std::memcmp(&ray->to, &to, sizeof to))
                continue;
            if (ray->result.triangle < 0) return false;
            if (hit) *hit = ray->result;
            return true;
        }
    }
    const Vec3 d = to - from;
    const BoxRay ray(from, d);
    const LeafRay close(from, d);
    RayHit best;
    best.fraction = limit;
    bool found = false, early = false, missed = false;
    const auto ask = [&](const Leaf& leaf) {
        const unsigned near = close.Near(leaf.v, leaf.reach, best.fraction);
        if (!near) return;
        const auto take = [&](RayHit* nearest) {
            bool any = false;
            for (int i = 0; i < leaf.count; ++i)
                if (i > 3 || near >> i & 1) any |= HitTriangle(m_order[size_t(leaf.first + i)], from, d, nearest);
            return any;
        };
        const Node& n = m_nodes[size_t(leaf.node)];
        if (ray.intersects(n.lo, n.hi, best.fraction)) {
            found |= take(&best);
        } else if (early && !found) {
            RayHit other = best;
            missed |= take(&other);
        }
    };
    if (const GridCell cell = CellOf(lo, hi); cell.leaves) {
        // (some room for the rounding of the slab test, which decides)
        constexpr Vec3 room{.01f, .01f, .01f};
        const BoxQuery near(lo - room, hi + room);
        // the tree pops right children (later positions) first
        for (int block = cell.count - 4; block >= 0; block -= 4) {
            float apart[4];
            if (!near.Touches(cell.boxes + block * 6, apart)) continue;
            for (int k = 3; k >= 0; --k)
                if (!(apart[k] > 0)) ask(m_leaves[size_t(cell.leaves[block + k])]);
        }
    } else {
        const WideRay wide(ray);
        const auto search = [&] {
            int stack[kWideStack];
            int sp = 0;
            stack[sp++] = 0;
            while (sp > 0) {
                const int at = stack[--sp];
                if (at < 0) {
                    ask(m_leaves[size_t(~at)]);
                    continue;
                }
                const Wide& w = m_wide[size_t(at)];
                float apart[4];
                if (!wide.Meets(w.boxes, best.fraction, apart)) continue;
                for (int k = 0; k < 4; ++k)
                    if (!(apart[k] > 0)) stack[sp++] = w.next[k];
            }
        };
        // What was in the way between the same two places, a soldier and the one he watches, is mostly in the way
        // again, and then nothing behind it matters. A search that ends early, there, takes the same triangle as one
        // of the whole segment, also between equals: once one of them takes any that near, both go on alike. Only
        // rounding could part them, where a leaf's box counts as met later than its triangle: that is `missed`.
        const float length2 = Dot(d, d);
        RayMemory::Blocker* blocker = nullptr;
        if (length2 > 4 && length2 < 1e8f) {
            uint32_t places = 0;
            for (float v : {from.x, from.y, from.z, to.x, to.y, to.z}) places = Mix(places, uint32_t(int(v)));
            blocker = &memory.blockers[places >> 24];
            RayHit last = best;
            if (blocker->mesh == m_meshId && HitTriangle(blocker->triangle, from, d, &last)) {
                best.fraction = std::min(limit, last.fraction + .25f / std::sqrt(length2));
                early = true;
                search();
                early = false;
            }
        }
        if (!found || missed) {
            best = {};
            best.fraction = limit;
            found = false;
            search();
        }
        if (blocker && found) *blocker = {m_meshId, best.triangle};
    }
    if (pair) {
        pair[1] = pair[0];
        pair[0] = {m_meshId, from, to, best};
    }
    if (found && hit) *hit = best;
    return found;
}

// Visit in tree order, including on a tie between two contacts.
template<class Visitor>
void CHavokManager::VisitLeaves(const Vec3& lo, const Vec3& hi, Visitor visit) const {
    if (m_nodes.empty()) return;  // (Reset leaves the grid of the last level)
    const GridCell cell = CellOf(lo, hi);
    const BoxQuery near(lo, hi);
    float apart[4];
    if (!cell.leaves) {
        int stack[kWideStack];
        int sp = 0;
        stack[sp++] = 0;
        while (sp > 0) {
            const int at = stack[--sp];
            if (at < 0) {
                const Leaf& n = m_leaves[size_t(~at)];
                for (int i = n.first; i < n.first + n.count; ++i)
                    if (!visit(i)) return;
                continue;
            }
            const Wide& w = m_wide[size_t(at)];
            if (!near.Touches(w.boxes, apart)) continue;
            for (int k = 3; k >= 0; --k)
                if (!(apart[k] > 0)) stack[sp++] = w.next[k];
        }
        return;
    }
    for (int block = 0; block < cell.count; block += 4) {
        if (!near.Touches(cell.boxes + block * 6, apart)) continue;
        for (int k = 0; k < 4; ++k) {
            if (apart[k] > 0) continue;
            const Leaf& n = m_leaves[size_t(cell.leaves[block + k])];
            for (int i = n.first; i < n.first + n.count; ++i)
                if (!visit(i)) return;
        }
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

// Sweep a hull vertex against the rounded level mesh (Setup 0x184110).
// Each triangle contributes two offset faces, three finite cylinders and
// three spherical caps. Keep the deepest initial contact when already inside.
struct VertexSweep {
    Vec3 from, step, lo, hi;
    float radius;
    CHavokManager::Contact best;
    bool found = false;

    VertexSweep(const Vec3& start, const Vec3& to, float r)
        : from(start), step(to - start), lo(Min(start, to) - Vec3{r, r, r}), hi(Max(start, to) + Vec3{r, r, r}), radius(r) {}

    static bool Overlaps(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& low, const Vec3& high) {
        auto outside = [](float a, float b, float c, float lo, float hi) {
            return (a < lo && b < lo && c < lo) || (a > hi && b > hi && c > hi);
        };
        return !outside(a.y, b.y, c.y, low.y, high.y) && !outside(a.x, b.x, c.x, low.x, high.x) &&
               !outside(a.z, b.z, c.z, low.z, high.z);
    }

    void Test(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& face) {
        if (!Overlaps(a, b, c, lo, hi)) return;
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
    }
};

void CHavokManager::GatherMesh(const Vec3& lo, const Vec3& hi, Surroundings* out) const {
    out->triangles.clear();
    out->boxes.clear();
    out->mesh = true;
    VisitLeaves(lo, hi, [&](int i) {
        const auto index = size_t(m_order[size_t(i)]);
        const auto& tr = m_tris[index];
        const Vec3 &a = m_verts[tr.v[0]], &b = m_verts[tr.v[1]], &c = m_verts[tr.v[2]];
        if (!VertexSweep::Overlaps(a, b, c, lo, hi)) return true;
        const size_t n = out->triangles.size(), lane = n % 4;
        if (n == 256) return out->mesh = false;
        out->triangles.push_back({a, b, c, m_faces[index]});
        if (lane == 0) {
            // (a lane without a triangle lies outside of every box)
            out->boxes.resize(out->boxes.size() + 12, std::numeric_limits<float>::infinity());
            out->boxes.resize(out->boxes.size() + 12, -std::numeric_limits<float>::infinity());
        }
        float* box = out->boxes.data() + n / 4 * 24 + lane;
        const Vec3 least = Min(Min(a, b), c), most = Max(Max(a, b), c);
        box[0] = least.x, box[4] = least.y, box[8] = least.z;
        box[12] = most.x, box[16] = most.y, box[20] = most.z;
        return true;
    });
}

void CHavokManager::GatherObstacles(const Vec3& centre, float radius, float dt, Surroundings* out) const {
    out->walls.clear();
    out->bodies.clear();
    for (size_t i = 0; i < m_ghostWalls.size(); ++i) {
        const auto& wall = m_ghostWalls[i];
        const Vec3 q = centre - wall.centre;
        const float half[3] = {wall.half.x, wall.half.y, wall.half.z};
        bool apart = false;
        for (int axis = 0; axis < 3 && !apart; ++axis) {
            const Vec3 a = wall.axes[axis];
            apart = std::fabs(Dot(q, a)) - half[axis] > radius * std::max(1.f, std::sqrt(Dot(a, a)) * 1.001f);
        }
        if (!apart) out->walls.push_back(uint32_t(i));
    }
    const float around = dt <= .1f ? radius * 1.001f + .01f : std::numeric_limits<float>::infinity();
    const Vec3 room{around, around, around};
    m_plan.Touching(centre - room, centre + room, [&](size_t i) {
        const auto& body = m_bodies[i];
        if (!body.enabled || !(body.fixed || body.keyframed) || body.solverOwned || body.primitives.empty()) return;
        const Vec3 d = m_rayBounds[i].centre - centre;
        const float bodyReach = body.keyframed ? (std::sqrt(Dot(body.linear, body.linear)) +
                                                  std::sqrt(Dot(body.angular, body.angular)) * body.boundRadius) * dt
                                               : 0.f;
        const float within = (radius + body.boundRadius + bodyReach) * 1.001f + .01f;
        if (Dot(d, d) > within * within) return;
        out->bodies.push_back(uint32_t(i));
    });
}

using scene::F4;

void CHavokManager::Surroundings::Find(const Vec3& lo, const Vec3& hi, Near* near) const {
    near->count = 0;
    near->known = false;
    if (!mesh) return;
    const BoxQuery query(lo, hi);
    for (size_t block = 0; block * 24 < boxes.size(); ++block) {
        float apart[4];
        if (!query.Touches(boxes.data() + block * 24, apart)) continue;
        for (size_t k = 0; k < 4; ++k) {
            if (apart[k] > 0) continue;
            if (near->count == std::size(near->triangles)) return;
            near->triangles[near->count++] = &triangles[block * 4 + k];
        }
    }
    near->known = true;
}

Vec3 CHavokManager::Surroundings::Near::Reach(const Vec3& from, const Vec3& to) const {
    RayHit hit;
    bool met = false;
    for (unsigned k = 0; known && k < count; ++k) {
        const auto& t = *triangles[k];
        const float plane = Dot(t.a, t.face);
        if (Dot(from, t.face) > plane && Dot(to, t.face) <= plane)
            met |= HitTriangle(t.a, t.b, t.c, 0, from, to - from, &hit);
    }
    return met ? from + (to - from) * (.5f * hit.fraction) : to;
}

namespace {
// A hull's vertices, or their steps, four at a time
struct Lanes {
    static constexpr size_t kMost = 32;
    alignas(16) float x[kMost], y[kMost], z[kMost];

    void Set(size_t i, const Vec3& v) { x[i] = v.x, y[i] = v.y, z[i] = v.z; }
    void Close(size_t n) {
        for (size_t i = n; i & 3; ++i) x[i] = x[n - 1], y[i] = y[n - 1], z[i] = z[n - 1];
    }
    F4 Along(size_t at, const Vec3& d) const {
        return F4::load(x + at) * d.x + F4::load(y + at) * d.y + F4::load(z + at) * d.z;
    }
};
// The plane distances of the lanes are sums of level coordinates in single precision: room for their rounding
constexpr float kPlaneRounding = .002f;
}  // namespace

bool CHavokManager::OverlapsBody(const BodyHull& hull, const scene::Mat4& world, float extraMargin,
                                 const Surroundings::Near* near) const {
    if (near && near->Nothing()) return false;
    const float radius = hull.radius + meshRadius + std::max(0.f, extraMargin);
    const size_t n = hull.vertices.size();
    if (near && near->known && n && n <= Lanes::kMost && radius > 0) {
        Vec3 at[Lanes::kMost];
        Lanes lanes;
        for (size_t i = 0; i < n; ++i) lanes.Set(i, at[i] = scene::TransformPoint(hull.vertices[i], world));
        lanes.Close(n);
        // Only a vertex nearer to a triangle's plane than the radius can overlap it. A vertex that does not move has
        // the depth of its deepest triangle, so each triangle can answer by itself.
        for (unsigned k = 0; k < near->count; ++k) {
            const auto& t = *near->triangles[k];
            const F4 plane = F4::all(Dot(t.a, t.face)), reach = F4::all(radius + kPlaneRounding);
            for (size_t block = 0; block < n; block += 4) {
                float clear[4];
                (Abs(lanes.Along(block, t.face) - plane) - reach).store(clear);
                for (size_t i = block; i < std::min(block + 4, n); ++i) {
                    if (clear[i - block] > 0) continue;
                    VertexSweep sweep(at[i], at[i], radius);
                    sweep.Test(t.a, t.b, t.c, t.face);
                    if (sweep.found && sweep.best.depth > 0) return true;
                }
            }
        }
        return false;
    }
    for (Vec3 v : hull.vertices) {
        const auto p = scene::TransformPoint(v, world);
        Contact hit;
        if (SweepStatic(p, p, radius, &hit) && hit.depth > 0) return true;
    }
    return false;
}

bool CHavokManager::PassesSurface(const BodyHull& hull, const scene::Mat4& from, const scene::Mat4& to,
                                  const Surroundings::Near& near, Vec3* face, float* depth) const {
    const size_t n = hull.vertices.size();
    if (!near.known || !near.count || !n || n > Lanes::kMost) return false;
    const float radius = hull.radius + meshRadius;
    Vec3 end[Lanes::kMost];
    Lanes ends;
    for (size_t i = 0; i < n; ++i) ends.Set(i, end[i] = scene::TransformPoint(hull.vertices[i], to));
    ends.Close(n);
    bool found = false;
    for (unsigned k = 0; k < near.count; ++k) {
        const auto& t = *near.triangles[k];
        const F4 plane = F4::all(Dot(t.a, t.face)), back = F4::all(radius - kPlaneRounding);
        for (size_t block = 0; block < n; block += 4) {
            float front[4];
            (ends.Along(block, t.face) - plane + back).store(front);
            for (size_t i = block; i < std::min(block + 4, n); ++i) {
                if (front[i - block] > 0) continue;
                const Vec3 start = scene::TransformPoint(hull.vertices[i], from);
                const float s0 = Dot(start - t.a, t.face) + radius, s1 = Dot(end[i] - t.a, t.face) + radius;
                if (!(s0 > 0 && s1 <= 0) || (found && -s1 < *depth)) continue;
                const Vec3 p = start + (end[i] - start) * (s0 / (s0 - s1));
                if (Dot(Cross(t.b - t.a, p - t.a), t.face) >= 0 && Dot(Cross(t.c - t.b, p - t.b), t.face) >= 0 &&
                    Dot(Cross(t.a - t.c, p - t.c), t.face) >= 0) {
                    *face = t.face;
                    *depth = -s1;
                    found = true;
                }
            }
        }
    }
    if (found) *depth += .001f;
    return found;
}

void CHavokManager::SweepBody(const BodyHull& hull, const scene::Mat4& world, Vec3 localCentre, Vec3 linear,
                              Vec3 angular, float dt, std::vector<BodyContact>& contacts,
                              const Surroundings::Near* near, const Vec3* limb) const {
    if (dt < 0 || (near && near->Nothing())) return;
    const float radius = hull.radius + meshRadius;
    // `apart`: the centre of mass and the vertex may lie on two sides of a triangle
    const auto add = [&](const Vec3& p, const Vec3& r, const Vec3& step, Contact hit, bool apart) {
        // A box or convex piece can be released with a corner already through a
        // triangle. Resolve toward the centre side of the face in that case. The
        // corner is through when the mesh lies between it and the centre, facing
        // the centre against the contact normal. (The extended plane of the hit
        // face is no test: a thin body resting across a crease has its centre
        // behind a neighbouring face's plane with every corner above the mesh.)
        RayHit through;
        if (apart && hit.depth > 0 && CastStatic(p - r, p, &through) && through.fraction > 0 &&
            Dot(through.normal, hit.normal) < 0) {
            hit.normal = hit.normal * -1;
            hit.depth = 2 * radius - hit.depth;
        }
        // Include the rounded surface in the lever arm for tangential friction.
        contacts.push_back({r - hit.normal * hull.radius, hit.normal, -hit.depth - Dot(step, hit.normal) * hit.fraction});
    };
    const size_t n = hull.vertices.size();
    if (near && near->known && n && n <= Lanes::kMost && radius > 0) {
        struct {
            Vec3 p, r, step;
        } swept[Lanes::kMost];
        Lanes at, steps;
        for (size_t i = 0; i < n; ++i) {
            const Vec3 v = hull.vertices[i];
            auto& s = swept[i];
            s.p = scene::TransformPoint(v, world);
            s.r = scene::TransformVector(v - localCentre, world);
            s.step = (linear + Cross(angular, s.r)) * dt;
            at.Set(i, s.p);
            steps.Set(i, s.step);
        }
        at.Close(n);
        steps.Close(n);
        const Vec3 centre = scene::TransformPoint(localCentre, world);
        // VertexSweep finds nothing for a vertex that stays farther from the triangle's plane than the radius by a clear
        // margin, wherever it goes: which vertices need the test, per triangle.
        uint32_t close[std::size(near->triangles)], behind[std::size(near->triangles)], any = 0, apart = 0, through = 0;
        for (unsigned k = 0; k < near->count; ++k) {
            const auto& t = *near->triangles[k];
            const float distance = Dot(t.a, t.face), inside = Dot(centre, t.face) - distance;
            const bool held = limb && Dot(*limb, t.face) > distance;
            const F4 plane = F4::all(distance), reach = F4::all(radius + .01f + kPlaneRounding);
            close[k] = behind[k] = 0;
            for (size_t block = 0; block < n; block += 4) {
                const F4 side = at.Along(block, t.face) - plane;
                float clear[4], sides[4];
                (Abs(side) - Abs(steps.Along(block, t.face)) - reach).store(clear);
                side.store(sides);
                for (size_t i = block; i < std::min(block + 4, n); ++i) {
                    if (!(clear[i - block] > 0)) close[k] |= 1u << i;
                    const float s = sides[i - block];
                    if (inside > kPlaneRounding ? !(s > kPlaneRounding) : inside < -kPlaneRounding ? !(s < -kPlaneRounding) : true)
                        apart |= 1u << i;
                    if (held && s < 0) behind[k] |= 1u << i;
                }
            }
            any |= close[k];
            through |= behind[k];
        }
        for (size_t i = 0; i < n; ++i) {
            const auto& s = swept[i];
            if (through >> i & 1) {
                RayHit cross;
                const Surroundings::Triangle* first = nullptr;
                for (unsigned k = 0; k < near->count; ++k) {
                    const auto& t = *near->triangles[k];
                    if ((behind[k] >> i & 1) && HitTriangle(t.a, t.b, t.c, 0, *limb, s.p - *limb, &cross)) first = &t;
                }
                if (first) {
                    const Vec3 face = first->face;
                    const float depth = Dot(first->a - s.p, face);
                    bool covered = false;
                    for (unsigned k = 0; k < near->count && !covered; ++k) {
                        const auto& t = *near->triangles[k];
                        RayHit over;
                        covered = Dot(t.face, face) > 0 &&
                                  HitTriangle(t.a, t.b, t.c, 0, s.p, face * (depth + meshRadius), &over);
                    }
                    if (covered)
                        contacts.push_back({s.r - face * hull.radius, face, -radius - std::min(depth, meshRadius)});
                    else
                        contacts.push_back({*limb + (s.p - *limb) * cross.fraction - centre, face, 0});
                    continue;
                }
            }
            if (!(any >> i & 1)) continue;
            VertexSweep sweep(s.p, s.p + s.step, radius);
            for (unsigned k = 0; k < near->count; ++k) {
                if (!(close[k] >> i & 1)) continue;
                const auto& t = *near->triangles[k];
                sweep.Test(t.a, t.b, t.c, t.face);
            }
            if (sweep.found) add(s.p, s.r, s.step, sweep.best, apart >> i & 1);
        }
        return;
    }
    for (Vec3 v : hull.vertices) {
        const auto p = scene::TransformPoint(v, world);
        const auto r = scene::TransformVector(v - localCentre, world);
        const auto step = (linear + Cross(angular, r)) * dt;
        Contact hit;
        if (SweepStatic(p, p + step, radius, &hit)) add(p, r, step, hit, true);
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

// A face is on a limb's side when the limb is held in front of it or at most this far behind it: its thickness.
static constexpr float kLimbDepth = .1f;

// BoxContact for a vertex of a limb that is held `at` in the box's axes (see PrimitiveContact). False when the vertex
// comes back through a board from the far side.
static bool LimbExit(const float at[3], const float from[3], const float half[3], float pad, int* axis, float* side,
                     float* separation) {
    const auto toward = [&](int i) { return at[i] < 0 ? -1.f : 1.f; };
    if (*separation >= 0) return *side == toward(*axis) || std::fabs(at[*axis]) <= half[*axis] - pad;
    int nearest = 0;
    for (int i = 1; i < 3; ++i)
        if (std::fabs(at[i]) - half[i] > std::fabs(at[nearest]) - half[nearest]) nearest = i;
    const auto depth = [&](int i) { return from[i] * toward(i) - half[i]; };
    *axis = nearest;
    for (int i = 0; i < 3; ++i)
        if (std::fabs(at[i]) - half[i] > -kLimbDepth && depth(i) > depth(*axis)) *axis = i;
    *side = toward(*axis);
    *separation = depth(*axis);
    return true;
}

// One hull vertex against a box expanded by the rounding radius, in the box's axes (`from` relative to its centre,
// `move` the vertex's step): the slab entry along the step, or the shallowest face when already inside. Returns the
// face axis (-1: no contact) and the separation (negative inside).
int BoxContact(const float from[3], const float move[3], const float half[3], float* separation) {
    // The step is too short to reach a face from outside: the entry fraction below would exceed one.
    for (int i = 0; i < 3; ++i)
        if (std::fabs(from[i]) - half[i] > std::fabs(move[i])) return -1;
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
                                    Vec3 angular, float dt, std::vector<BodyContact>& contacts,
                                    const Surroundings* around, const Vec3* limb) const {
    if (dt < 0 || m_ghostWalls.empty() || hull.vertices.empty() || (around && around->walls.empty())) return;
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
    for (size_t k = 0, walls = around ? around->walls.size() : m_ghostWalls.size(); k < walls; ++k) {
        const auto& wall = m_ghostWalls[around ? around->walls[k] : k];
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
        const Vec3 offset = limb ? *limb - wall.centre : Vec3{};
        const float limbAt[3] = {Dot(offset, wall.axes[0]), Dot(offset, wall.axes[1]), Dot(offset, wall.axes[2])};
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
            int axis = BoxContact(from, move, half, &separation);
            if (axis < 0) continue;
            float side = from[axis] < 0 ? -1.f : 1.f;
            if (limb && !LimbExit(limbAt, from, half, radius, &axis, &side, &separation)) continue;
            const Vec3 normal = wall.axes[axis] * side;
            contacts.push_back({r - normal * hull.radius, normal, separation});
        }
    }
}

bool CHavokManager::SweepStatic(const Vec3& from, const Vec3& to, float radius, Contact* hit) const {
    if (m_nodes.empty() || !(radius > 0)) return false;
    const Vec3 extent{radius, radius, radius};
    VertexSweep sweep(from, to, radius);
    const Vec3 lo = sweep.lo, hi = sweep.hi;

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
            sweep.Test(m_verts[tr.v[0]], m_verts[tr.v[1]], m_verts[tr.v[2]], m_faces[size_t(region.triangles[i])]);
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
            if (!VertexSweep::Overlaps(a, b, c, region.lo, region.hi)) return true;
            if (region.count < std::size(region.triangles)) region.triangles[region.count++] = index;
            else region.mesh = 0;  // overflow: finish this sweep, never reuse a partial list
            sweep.Test(a, b, c, m_faces[size_t(index)]);
            return true;
        });
    }
    if (sweep.found && hit) *hit = sweep.best;
    return sweep.found;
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
    const float reach = b.rayBound ? b.boundRadius * 1.01f + .1f : 0.f;
    const Vec3 c = scene::TransformPoint(b.boundCentre, b.matrix);
    m_rayBounds[index] = {c, reach};
    // (GatherObstacles adds the way in a step of at most a tenth of a second)
    const float r = reach > 0 ? reach + (std::sqrt(Dot(b.linear, b.linear)) +
                                         std::sqrt(Dot(b.angular, b.angular)) * b.boundRadius) * .101f
                              : std::numeric_limits<float>::infinity();
    m_plan.Set(index, c - Vec3{r, r, r}, c + Vec3{r, r, r});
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
                                     Vec3 angular, float dt, uint32_t filter, std::vector<BodyContact>& contacts,
                                     const Surroundings* around, const Vec3* limb) const {
    if (dt < 0 || hull.vertices.empty() || (around && around->bodies.empty())) return;
    Vec3 lo = hull.vertices.front(), hi = lo;
    for (Vec3 v : hull.vertices) {
        lo = {std::min(lo.x, v.x), std::min(lo.y, v.y), std::min(lo.z, v.z)};
        hi = {std::max(hi.x, v.x), std::max(hi.y, v.y), std::max(hi.z, v.z)};
    }
    const Vec3 centre = scene::TransformPoint((lo + hi) * .5f, world);
    const float reach = std::sqrt(Dot(hi - lo, hi - lo)) * .5f + hull.radius + std::sqrt(Dot(linear, linear)) * dt +
                        std::sqrt(Dot(angular, angular)) * dt * std::sqrt(Dot(hi - lo, hi - lo));
    static thread_local std::vector<MovingVertex> vertices;  // (keeps its memory; filled for the first body in reach)
    vertices.clear();
    for (size_t k = 0, bodies = around ? around->bodies.size() : m_bodies.size(); k < bodies; ++k) {
        const size_t index = around ? around->bodies[k] : k;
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
        // (a point of the hull and a point of a moving body's surface there, over the step)
        const Vec3 arm = centre - body.matrix.Translation();
        const float most = reach + (std::sqrt(Dot(body.linear, body.linear)) +
                                    std::sqrt(Dot(body.angular, body.angular)) * (std::sqrt(Dot(arm, arm)) + reach)) * dt;
        for (const auto& primitive : body.primitives) {
            const PlacedPrimitive placed(primitive, body.matrix);
            if (placed.Apart(centre, most)) continue;
            if (vertices.empty()) MoveVertices(hull, world, localCentre, linear, angular, &vertices);
            for (const auto& [p, r, velocity] : vertices) {
                const Vec3 surface = body.linear + Cross(body.angular, p - body.matrix.Translation());
                Vec3 normal;
                float separation = 0;
                if (!placed.Contact(p, (velocity - surface) * dt, hull.radius, &normal, &separation, limb))
                    continue;
                contacts.push_back({r - normal * hull.radius, normal, separation, int(index), surface});
            }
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
                      float pad, Vec3* normal, float* separation, const Vec3* limb) {
    return PlacedPrimitive(primitive, world).Contact(point, step, pad, normal, separation, limb);
}

void MoveVertices(const BodyHull& hull, const scene::Mat4& world, Vec3 localCentre, Vec3 linear, Vec3 angular,
                  std::vector<MovingVertex>* out) {
    out->clear();
    for (Vec3 v : hull.vertices) {
        const Vec3 r = scene::TransformVector(v - localCentre, world);
        out->push_back({scene::TransformPoint(v, world), r, linear + Cross(angular, r)});
    }
}

PlacedPrimitive::PlacedPrimitive(const BodyHull::Primitive& shape, const scene::Mat4& world) : primitive(shape) {
    const scene::Mat4 frame = scene::Mul(shape.frame, world);
    for (int i = 0; i < 3; ++i) axes[i] = frame.Row(i);
    origin = frame.Translation();
    stretch = std::sqrt(std::max({Dot(axes[0], axes[0]), Dot(axes[1], axes[1]), Dot(axes[2], axes[2])}));
}

bool PlacedPrimitive::Apart(const Vec3& centre, float reach) const {
    const Vec3 q = centre - origin;
    const float at[3] = {Dot(q, axes[0]), Dot(q, axes[1]), Dot(q, axes[2])};
    const float room = reach * std::max(1.f, stretch) * 1.002f + .01f;
    if (primitive.type == 0)
        return std::fabs(at[0]) - primitive.half.x > room || std::fabs(at[1]) - primitive.half.y > room ||
               std::fabs(at[2]) - primitive.half.z > room;
    if (primitive.type == 1)
        return at[0] * at[0] + at[1] * at[1] + at[2] * at[2] > (primitive.radius + room) * (primitive.radius + room);
    if (primitive.type != 3) return true;
    for (const auto& pl : primitive.planes)
        if (pl[0] * at[0] + pl[1] * at[1] + pl[2] * at[2] + pl[3] - .05f >
            room * std::max(1.f, pl[0] * pl[0] + pl[1] * pl[1] + pl[2] * pl[2]))
            return true;
    return false;
}

bool PlacedPrimitive::Contact(const Vec3& point, const Vec3& step, float pad, Vec3* normal, float* separation,
                              const Vec3* limb) const {
    const Vec3 q = point - origin;
    const Vec3 from{Dot(q, axes[0]), Dot(q, axes[1]), Dot(q, axes[2])};
    const Vec3 move{Dot(step, axes[0]), Dot(step, axes[1]), Dot(step, axes[2])};
    const Vec3 centre = limb ? *limb - origin : Vec3{};
    const float at[3] = {Dot(centre, axes[0]), Dot(centre, axes[1]), Dot(centre, axes[2])};
    Vec3 local;
    if (primitive.type == 0) {
        const float f[3] = {from.x, from.y, from.z}, m[3] = {move.x, move.y, move.z};
        const float half[3] = {primitive.half.x + pad, primitive.half.y + pad, primitive.half.z + pad};
        int axis = BoxContact(f, m, half, separation);
        if (axis < 0) return false;
        float side = f[axis] < 0 ? -1.f : 1.f;
        if (limb && !LimbExit(at, f, half, pad, &axis, &side, separation)) return false;
        float n[3] = {0, 0, 0};
        n[axis] = side;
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
        if (limb) {
            const auto distance = [&](size_t k, float x, float y, float z) {
                const auto& pl = primitive.planes[k];
                return pl[0] * x + pl[1] * y + pl[2] * z + pl[3] - rounding;
            };
            const auto held = [&](size_t k) { return distance(k, at[0], at[1], at[2]); };
            const auto depth = [&](size_t k) { return distance(k, from.x, from.y, from.z); };
            size_t nearest = 0;
            for (size_t k = 1; k < primitive.planes.size(); ++k)
                if (held(k) > held(nearest)) nearest = k;
            const auto across = [&](size_t k) {
                const auto &a = primitive.planes[k], &b = primitive.planes[nearest];
                return a[0] * b[0] + a[1] * b[1] + a[2] * b[2] < -.7f;
            };
            if (depth(size_t(best)) < 0) {
                best = int(nearest);
                for (size_t k = 0; k < primitive.planes.size(); ++k)
                    if (held(k) > -kLimbDepth && !across(k) && depth(k) > depth(size_t(best))) best = int(k);
            } else if (across(size_t(best)) && held(nearest) > 0) {
                return false;
            }
        }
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

void CHavokManager::Gather(const Vec3& lo, const Vec3& hi, Nearby* near) const {
    near->lo = lo, near->hi = hi;
    near->count = 0;
    near->known = true;
    m_plan.Touching(lo, hi, [&](size_t i) {
        const auto& [c, reach] = m_rayBounds[i];
        const Vec3 off = c - Min(Max(c, lo), hi);
        if ((reach > 0 && scene::Dot(off, off) > reach * reach * 1.01f) || !m_bodies[i].enabled) return;
        if (near->count == near->bodies.size() || i > 0xffff) near->known = false;
        else near->bodies[near->count++] = uint16_t(i);
    });
    near->others = CRagdoll::CastsNear(lo, hi) || std::any_of(m_characterBoxes.begin(), m_characterBoxes.end(), [&](const auto& box) {
        const Vec3 off = box.centre - Min(Max(box.centre, lo), hi), room = box.half * 1.01f;
        return box.used && !(std::fabs(off.x) > room.x || std::fabs(off.y) > room.y || std::fabs(off.z) > room.z);
    });
}

bool CHavokManager::CastWorld(const Vec3& from, const Vec3& to, RayHit* hit, int ignore) const {
    return CastWorld(from, to, hit, ignore, nullptr);
}

bool CHavokManager::CastWorld(const Vec3& from, const Vec3& to, RayHit* hit, int ignore, const Nearby* near) const {
    // the hkWorld's collidables: the level body and the objects' rigid bodies; the nearest hit
    RayHit best;
    bool found = CastStatic(from, to, &best);
    if (!found) best.fraction = 1.0f;
    if (near && (!near->known || !near->Holds(from) || !near->Holds(to))) near = nullptr;
    // A body whose bounding sphere the segment misses cannot be hit: skip its per-shape transforms (the same
    // hits; the margin covers the shapes' local-space rounding). Most casts (the camera's, the AI's) miss most bodies.
    const Vec3 dir = to - from;
    const float dirSq = scene::Dot(dir, dir);
    const auto meet = [&](size_t i) {
        const auto& [c, reach] = m_rayBounds[i];
        if (reach > 0) {
            const float s = dirSq > 0 ? std::clamp(scene::Dot(c - from, dir) / dirSq, 0.f, 1.f) : 0.f;
            const Vec3 off = from + dir * s - c;
            if (scene::Dot(off, off) > reach * reach) return;
        }
        if (!m_bodies[i].enabled || int(i) == ignore) return;
        RayHit r = best;
        if (!CastBody(m_bodies[i], from, to, &r)) return;
        if (found && r.fraction >= best.fraction) return;
        best = r;
        best.body = int(i);
        found = true;
    };
    // Most bodies lie beside the segment even on the ground plan, so only nearby ones need a projection.
    if (near) std::for_each_n(near->bodies.begin(), near->count, meet);
    else m_plan.Touching(Min(from, to), Max(from, to), meet);
    if (near && !near->others) {
        if (found && hit) *hit = best;
        return found;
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
    if (fsw::DevSwitch("FSW_DEV_HKBODIES") && !m_objectNodes.empty()) {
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
                          float* fraction, int flags, int* body, bool* object, const CHavokManager::Nearby* near) {
    if (object) *object = false;
    const CHavokManager* hm = CHavokManager::Get();
    if (!hm->HasWorld()) return false;
    CHavokManager::RayHit r;
    if ((flags & 3) == 3) {
        if (!hm->CastWorld(from, to, &r, -1, near)) return false;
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
            return CastRay(next, to, material, hit, normal, fraction, flags, body, object, near);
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
