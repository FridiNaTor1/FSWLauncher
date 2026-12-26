#include "game/ragdoll.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <unordered_map>

#include "game/physics.h"
#include "game/objects.h"
#include "mmi/system.h"
#include "render/workers.h"
#include "mmi/trig.h"
#include "scene/det_math.h"
#include "scene/float4.h"
#include "interface/crc.h"

namespace fsw::game {

using scene::F4;
using scene::Vec3;

static constexpr float gravity = 9.f;

// Never destroyed: solvers that outlive main (CPropManager::Get's static keeps the last mission's weapons, each with
// its dropped body) unregister in their destructors at exit, possibly after a function-local static vector would
// already be gone (it is created by the first solver, which can come after the owner of a later one).
static std::vector<SolverRegistry*>& registry() {
    static auto* all = new std::vector<SolverRegistry*>;
    return *all;
}
SolverRegistry::SolverRegistry() { registry().push_back(this); activeStale = true; }
SolverRegistry::SolverRegistry(const SolverRegistry&) { registry().push_back(this); activeStale = true; }
SolverRegistry::SolverRegistry(SolverRegistry&&) noexcept { registry().push_back(this); activeStale = true; }
bool SolverRegistry::Touches(SolverRegistry* solver) const {
    return std::find(outgoing.begin(), outgoing.end(), solver) != outgoing.end();
}

void SolverRegistry::RefreshContacts() {
    // A vertex sweep is directional. Keep the edge until neither side reports contact.
    std::erase_if(neighbours, [this](auto* other) {
        if (Touches(other) || other->Touches(this)) return false;
        std::erase(other->neighbours, this);
        return true;
    });
    for (auto* other : outgoing) {
        if (std::find(neighbours.begin(), neighbours.end(), other) != neighbours.end()) continue;
        neighbours.push_back(other);
        other->neighbours.push_back(this);
    }
}

void SolverRegistry::Disconnect() {
    for (auto* other : neighbours) {
        std::erase(other->outgoing, this);
        std::erase(other->neighbours, this);
    }
    outgoing.clear();
    neighbours.clear();
    integrated = false;
}

// _ragdollList (CRagdoll::Setup 0x14ba08): the tracked ragdolls, oldest first, with their owners
struct TrackedBody {
    SolverRegistry* key;
    CRagdoll* ragdoll;
    const CHuman* owner;
};
static std::vector<TrackedBody>& tracked() {
    static auto* list = new std::vector<TrackedBody>;  // never destroyed, like registry()
    return *list;
}
static bool g_bodyLimit = false;

SolverRegistry::~SolverRegistry() {
    Disconnect();
    auto& all = registry();
    all.erase(std::find(all.begin(), all.end(), this));
    activeStale = true;
    std::erase_if(tracked(), [this](const TrackedBody& b) { return b.key == this; });
}

void CRagdoll::RebuildActive() {
    active.clear();
    for (SolverRegistry* entry : All())
        if (!static_cast<const CRagdoll*>(entry)->motion.empty()) active.push_back(entry);
    activeStale = false;
    castPlan.Clear();
    resting.assign(active.size(), {});
    for (size_t i = 0; i < active.size(); ++i) {
        auto* solver = static_cast<CRagdoll*>(active[i]);
        solver->place = i;
        solver->NoteBounds();
    }
}

// The bounds that CastSolvers asks for, and PairContacts for a solver at rest: of a cosmetic one that of its synced pose
// or of the local bodies.
void CRagdoll::NoteBounds() {
    if (activeStale || place >= active.size() || active[place] != this) return;
    {
        const auto& bound = cosmetic ? syncedBound : castBound;
        const float r = bound.valid ? bound.radius : std::numeric_limits<float>::infinity();
        castPlan.Set(place, bound.centre - Vec3{r, r, r}, bound.centre + Vec3{r, r, r});
    }
    auto& note = resting[place];
    note = {};
    if (!sleeping || frozen || !castBound.valid) return;
    if (cosmetic && !synced.empty() &&
        (!syncedBound.valid || std::memcmp(&syncedBound.centre, &castBound.centre, sizeof castBound.centre) != 0 ||
         syncedBound.radius != castBound.radius))
        return;
    note = {castBound.centre, castBound.radius};
}
const std::vector<SolverRegistry*>& SolverRegistry::All() { return registry(); }

void CRagdoll::Motion::ApplyForces(const Part& part, float dt) {
    if (!(dt > 0 && part.mass > 0)) return;
    // The free step in the PAL fall damps the gravity increment too.
    linear.y -= gravity * dt;
    linear = linear * std::max(0.f, 1 - part.linearDamping * dt);
    angular = angular * std::max(0.f, 1 - part.angularDamping * dt);
}

void CRagdoll::Motion::Integrate(const Part& part, float dt) {
    if (!(dt > 0)) return;
    const auto centre = TransformPoint(part.localCentre, world) + linear * dt;

    // PAL steps turn through 2 atan(|omega| dt / 2). Left-multiply by
    // (omega dt / 2, 1) for world-space spin and normalize the result.
    if (Dot(angular, angular) > 0) {
        const auto q = scene::QuatFromMatrix(world);
        const Vec3 axis{q.x, q.y, q.z}, halfStep = angular * (.5f * dt);
        const auto v = axis + halfStep * q.w + Cross(halfStep, axis);
        const float w = q.w - Dot(halfStep, axis);
        const float scale = 1 / std::sqrt(Dot(v, v) + w * w);
        world = scene::PoseMatrix({v.x * scale, v.y * scale, v.z * scale, w * scale}, {});
    }

    // The body's origin can orbit its freely translating centre of mass.
    const auto origin = centre - TransformVector(part.localCentre, world);
    world.m[3][0] = origin.x;
    world.m[3][1] = origin.y;
    world.m[3][2] = origin.z;
}

float CRagdoll::Motion::RestartSweep(const Part& part, const scene::Mat4& start, float dt,
                                      const CHavokManager& level, const BodyHull& hull, float clearance,
                                      const CHavokManager::Surroundings::Near* near, bool limb) {
    if (!(dt > 0) || (near && near->Nothing())) return 1;
    const auto initial = start;

    // The constraint passes leave some speed towards the floor. A limb that falls fast enough goes through the level's
    // thin surface in one sweep and then overlaps nothing: it would sink under the street and drag the body after it.
    // Set it back onto the surface and take the speed into it away. It keeps its way along the surface, so a limb can
    // follow a body that slides over an edge.
    if (limb && near) {
        Vec3 face;
        float depth;
        int turns = 0;
        for (; level.PassesSurface(hull, initial, world, *near, &face, &depth); ++turns) {
            if (turns == 4) {  // wedged
                world = initial;
                break;
            }
            world.m[3][0] += face.x * depth;
            world.m[3][1] += face.y * depth;
            world.m[3][2] += face.z * depth;
            linear = linear - face * std::min(0.f, Dot(linear, face));
        }
        if (turns) return 1;
    }
    if (!level.OverlapsBody(hull, world, 0, near)) return 1;

    // PAL floor impacts resume at half or three quarters of the previous
    // sweep. Reintegrate from its start each time because normalized
    // quaternion steps do not compose linearly.
    world = initial;
    Integrate(part, dt * .5f);
    if (level.OverlapsBody(hull, world, clearance, near)) return .5f;
    world = initial;
    Integrate(part, dt * .75f);
    return .75f;
}

static Vec3 spinResponse(const CRagdoll::Part& part, const scene::Mat4& world, Vec3 torque) {
    const auto x = world.Row(0), y = world.Row(1), z = world.Row(2);
    const auto inv = part.inverseInertia;
    return x * (inv.x * Dot(x, torque)) + y * (inv.y * Dot(y, torque)) + z * (inv.z * Dot(z, torque));
}

CRagdoll::PointResponse::PointResponse(const Part& part, const Motion& m, Vec3 worldOffset)
    : inverseMass(part.mass > 0 ? 1 / part.mass : 0), offset(worldOffset) {
    constexpr Vec3 axes[] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    for (int i = 0; i < 3; ++i)
        spin[i] = spinResponse(part, m.world, Cross(offset, axes[i]));
}

Vec3 CRagdoll::PointResponse::Response(Vec3 impulse) const {
    return spin[0] * impulse.x + spin[1] * impulse.y + spin[2] * impulse.z;
}

Vec3 CRagdoll::PointResponse::Velocity(const Motion& m) const {
    return m.linear + Cross(m.angular, offset);
}

void CRagdoll::PointResponse::Apply(Motion& m, Vec3 impulse) const {
    m.linear = m.linear + impulse * inverseMass;
    m.angular = m.angular + Response(impulse);
}

CRagdoll::Contact::Contact(const Part& part, const Motion& m, const CHavokManager::BodyContact& hit,
                            float dt, float correction)
    : point(part, m, hit.offset), normal(hit.normal), surface(hit.velocity), friction(std::max(0.f, part.friction)) {
    if (!(dt > 0 && point.inverseMass > 0)) return;
    // Allow travel to impact. Only recover a fraction of an existing overlap.
    target = -hit.separation * (hit.separation < 0 ? correction : 1.f) / dt;
    if (part.restitution > 0) {
        const float approach = -Dot(normal, point.Velocity(m) - surface);
        if (approach > gravity * dt)
            target = std::max(target, approach * std::sqrt(.4f * part.restitution));
    }
    auto response = [&](Vec3 axis) {
        return axis * point.inverseMass + Cross(point.Response(axis), hit.offset);
    };
    const float speed = Dot(normal, response(normal));
    if (!(speed > 0)) return;
    normalMass = 1 / speed;

    // Use the largest eigenvalue of the tangential response to bound the
    // sliding step. A common step in both directions keeps the friction
    // circle independent of the choice of tangent basis.
    const Vec3 seed = std::abs(normal.x) < std::abs(normal.y) ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
    u = Normalize(Cross(normal, seed));
    v = Cross(normal, u);
    const auto ru = response(u), rv = response(v);
    const float a = Dot(u, ru), b = Dot(u, rv), c = Dot(v, rv);
    // Invert the full tangent response for sticking. Off-centre contacts
    // can have very different effective masses along the two directions.
    const float det = a * c - b * b;
    if (det > 0) {
        invUU = c / det;
        invUV = -b / det;
        invVV = a / det;
    }
    tangentMass = 2 / (a + c + scene::det::Hypot(a - c, 2 * b));
}

void CRagdoll::Contact::Solve(Motion& m) {
    if (!(normalMass > 0)) return;
    const float delta = (target - Dot(normal, point.Velocity(m) - surface)) * normalMass;
    const float next = std::max(0.f, normalImpulse + delta);
    point.Apply(m, normal * (next - normalImpulse));
    normalImpulse = next;

    const auto velocity = point.Velocity(m) - surface;
    const float du = Dot(velocity, u), dv = Dot(velocity, v);
    auto impulse = frictionImpulse - u * (invUU * du + invUV * dv) - v * (invUV * du + invVV * dv);
    const float limit = friction * normalImpulse;
    if (invUU == 0 || Dot(impulse, impulse) > limit * limit) {
        // Sliding friction opposes slip. Clamping the sticking solution
        // directly would bias that direction towards the heavier axis.
        impulse = frictionImpulse - (u * du + v * dv) * tangentMass;
        // If the conservative step falls short while still sliding,
        // minimize kinetic energy along the slip direction.
        if (Dot(impulse, impulse) < limit * limit) {
            const auto slip = u * du + v * dv;
            const auto response = slip * point.inverseMass + Cross(point.Response(slip), point.offset);
            const float work = Dot(slip, response);
            if (work > 0) impulse = frictionImpulse - slip * (Dot(slip, slip) / work);
        }
        const float magnitude2 = Dot(impulse, impulse);
        if (magnitude2 > limit * limit) impulse = impulse * (limit / std::sqrt(magnitude2));
    }
    point.Apply(m, impulse - frictionImpulse);
    frictionImpulse = impulse;
}

// Two dynamic bodies share the contact (hkWorld's solver): the response of both points enters the effective mass.
// Friction and restitution combine as the geometric mean, as for the level contacts above.
CRagdoll::PairContact::PairContact(const Part& a, const Motion& ma, Vec3 offsetA, const Part& b, const Motion& mb,
                                   Vec3 offsetB, Vec3 contactNormal, float separation, float dt, float correction)
    : first(a, ma, offsetA), second(b, mb, offsetB), normal(contactNormal),
      friction(std::sqrt(std::max(0.f, a.friction) * std::max(0.f, b.friction))) {
    if (!(dt > 0) || !(first.inverseMass > 0 || second.inverseMass > 0)) return;
    target = -separation * (separation < 0 ? correction : 1.f) / dt;
    const float restitution = std::max(0.f, a.restitution) * std::max(0.f, b.restitution);
    if (restitution > 0) {
        const float approach = -Dot(normal, first.Velocity(ma) - second.Velocity(mb));
        if (approach > gravity * dt) target = std::max(target, approach * std::sqrt(restitution));
    }
    auto response = [&](Vec3 axis) {
        return axis * (first.inverseMass + second.inverseMass) + Cross(first.Response(axis), first.offset) +
               Cross(second.Response(axis), second.offset);
    };
    const float speed = Dot(normal, response(normal));
    if (!(speed > 0)) return;
    normalMass = 1 / speed;
    const Vec3 seed = std::abs(normal.x) < std::abs(normal.y) ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
    const Vec3 u = Normalize(Cross(normal, seed)), v = Cross(normal, u);
    const auto ru = response(u), rv = response(v);
    const float ua = Dot(u, ru), ub = Dot(u, rv), uc = Dot(v, rv);
    tangentMass = 2 / (ua + uc + scene::det::Hypot(ua - uc, 2 * ub));
}

void CRagdoll::PairContact::Solve(Motion& ma, Motion& mb) {
    if (!(normalMass > 0)) return;
    const float delta = (target - Dot(normal, first.Velocity(ma) - second.Velocity(mb))) * normalMass;
    const float next = std::max(0.f, normalImpulse + delta);
    first.Apply(ma, normal * (next - normalImpulse));
    second.Apply(mb, normal * (normalImpulse - next));
    normalImpulse = next;

    const auto relative = first.Velocity(ma) - second.Velocity(mb);
    const auto slip = relative - normal * Dot(normal, relative);
    auto impulse = frictionImpulse - slip * tangentMass;
    const float limit = friction * normalImpulse, magnitude2 = Dot(impulse, impulse);
    if (magnitude2 > limit * limit) impulse = magnitude2 > 0 ? impulse * (limit / std::sqrt(magnitude2)) : impulse;
    first.Apply(ma, impulse - frictionImpulse);
    second.Apply(mb, frictionImpulse - impulse);
    frictionImpulse = impulse;
}

// Both hinge and ragdoll descriptors (CreateRDCSFromDescriptor 0x1897e0) constrain a
// pair of local points. An impulse along one world axis can change all three components
// of the point velocity. Solve them together to avoid dependence on the level axes.
CRagdoll::Pivot::Pivot(const Part& a, const Motion& ma, Vec3 localA,
                        const Part& b, const Motion& mb, Vec3 localB, float correctionRate)
    : first(a, ma, TransformVector(localA - a.localCentre, ma.world)),
      second(b, mb, TransformVector(localB - b.localCentre, mb.world)) {
    constexpr Vec3 axes[] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    const auto gap = (mb.world.Translation() - ma.world.Translation()) +
                     (TransformVector(localB, mb.world) - TransformVector(localA, ma.world));
    target = gap * correctionRate;
    Vec3 column[3];
    for (int i = 0; i < 3; ++i)
        column[i] = axes[i] * (first.inverseMass + second.inverseMass) +
                    Cross(first.spin[i], first.offset) + Cross(second.spin[i], second.offset);
    const float det = Dot(column[0], Cross(column[1], column[2]));
    if (!(det > 0)) return;
    for (int i = 0; i < 3; ++i)
        inverse[i] = Cross(column[(i + 1) % 3], column[(i + 2) % 3]) * (1 / det);
}

void CRagdoll::Pivot::Solve(Motion& ma, Motion& mb) const {
    const auto delta = target + second.Velocity(mb) - first.Velocity(ma);
    const Vec3 impulse{Dot(inverse[0], delta), Dot(inverse[1], delta), Dot(inverse[2], delta)};
    first.Apply(ma, impulse);
    second.Apply(mb, impulse * -1);
}

// CreateRDCSFromDescriptor (0x1897e0). Measure A relative to B. Each interval
// allows free motion up to the stop this step. When already outside it, recover
// a fraction of the error without impeding faster motion back into the interval.
CRagdoll::AngularLimits::AngularLimits(const LevelRagdoll::Joint& joint, const Part& a, const Motion& ma,
                                       const Part& b, const Motion& mb, float dt, float correction) {
    if (!(dt > 0)) return;
    auto prepare = [&](Limit& l, Vec3 axis, float angle, LevelRagdoll::Joint::Range range) {
        if (!(range.min <= range.max)) return;
        l.axis = Normalize(axis);
        l.spinA = spinResponse(a, ma.world, l.axis);
        l.spinB = spinResponse(b, mb.world, l.axis);
        l.response = Dot(l.axis, l.spinA + l.spinB);
        l.low = (range.min - angle) / dt;
        l.high = (range.max - angle) / dt;
        if (range.min == range.max || l.low > 0) l.low *= correction;
        if (range.min == range.max || l.high < 0) l.high *= correction;
    };
    auto turn = [](Vec3 from, Vec3 to, Vec3 axis) {
        from = from - axis * Dot(from, axis);
        to = to - axis * Dot(to, axis);
        return scene::det::Atan2(Dot(Cross(from, to), axis), Dot(from, to));
    };
    const auto x = Normalize(TransformVector(joint.a.axis, ma.world));
    auto y = Normalize(TransformVector(joint.b.axis, mb.world));
    const auto p = Normalize(TransformVector(joint.a.plane, ma.world));
    const auto q = Normalize(TransformVector(joint.b.plane, mb.world));
    if (joint.hinge) {
        // The PAL elbows leave A's axis free even when the two frames drift
        // apart. Correct the misalignment in A's perpendicular plane.
        const auto z = Normalize(Cross(x, p));
        if (Dot(y, x) < 0) {
            // An impact can wrench the axes more than a right angle apart. The projections turn round there: one row
            // would see a half turn that is none and spin the limb for ever. Take the shortest way back first.
            const Vec3 way = Cross(y, x);
            const float length = std::sqrt(Dot(way, way));
            const Vec3 error = length > 0 ? way * (scene::det::Acos(std::max(Dot(y, x), -1.f)) / length) : p * scene::det::kPi;
            prepare(limits[0], p, Dot(error, p), {});
            prepare(limits[1], z, Dot(error, z), {});
            return;
        }
        prepare(limits[0], p, turn(y, x, p), {});
        prepare(limits[1], z, turn(y, x, z), {});
        // Measured from the middle of the free range: a limb bent past its stop goes back the way it came.
        const auto range = joint.hingeAngle;
        const float middle = .5f * (range.min + range.max);
        float angle = turn(q, p, x);
        if (angle > middle + scene::det::kPi) angle -= 2 * scene::det::kPi;
        if (angle < middle - scene::det::kPi) angle += 2 * scene::det::kPi;
        prepare(limits[2], x, angle, range);
        return;
    }

    const float centre = .5f * (joint.cone.min + joint.cone.max);
    const float radius = .5f * (joint.cone.max - joint.cone.min);
    y = Normalize(y * scene::det::Cos(centre) + Cross(q, y) * scene::det::Sin(centre));
    prepare(limits[1], Cross(y, x), scene::det::Acos(std::clamp(Dot(y, x), -1.f, 1.f)),
            {-std::numeric_limits<float>::infinity(), radius});
    // (twist and plane say nothing before the axes are back within a right angle)
    if (Dot(y, x) < 0 && radius < scene::det::kHalfPi) return;
    const auto twist = Normalize(x + y) * -1;
    prepare(limits[0], twist, turn(q, p, twist), joint.twist);
    prepare(limits[2], Cross(x, q), scene::det::Asin(std::clamp(Dot(x, q), -1.f, 1.f)), joint.plane);
}

void CRagdoll::AngularLimits::Relax() {
    for (auto& l : limits) {
        const bool locked = l.low == l.high;
        l.low = locked ? 0 : std::min(l.low, 0.f);
        l.high = locked ? 0 : std::max(l.high, 0.f);
    }
}

void CRagdoll::AngularLimits::Solve(Motion& ma, Motion& mb, float relaxation) {
    for (auto& l : limits) {
        if (!(l.response > 0)) continue;
        // Remove this row's previous contribution before projecting the free
        // speed. A contact or another joint can unload a stop on a later pass.
        const float freeSpeed = Dot(ma.angular - mb.angular, l.axis) - l.response * l.impulse;
        const float target = std::clamp(freeSpeed, l.low, l.high);
        const float change = ((target - freeSpeed) / l.response - l.impulse) * relaxation;
        l.impulse += change;
        ma.angular = ma.angular + l.spinA * change;
        mb.angular = mb.angular - l.spinB * change;
    }
}

CRagdoll::AngularDrive::AngularDrive(const scene::Mat4& target, const Part& a, const Motion& ma,
                                      const Part& b, const Motion& mb, float dt,
                                      float stiffness, float damping, float maxTorque) {
    if (!(dt > 0 && maxTorque > 0 && stiffness >= 0 && damping >= 0)) return;
    scene::Mat4 inverse;
    if (!scene::Inverse(ma.world, &inverse)) return;
    const auto desired = scene::Mul(target, mb.world);
    const auto q = scene::QuatFromMatrix(scene::Mul(inverse, desired));
    // Select the short arc, including for rotations close to a half turn.
    const Vec3 v{q.x, q.y, q.z};
    const float length = std::sqrt(Dot(v, v));
    const float angle = 2 * scene::det::Atan2(length, std::abs(q.w));
    const Vec3 error = length > 0 ? v * ((q.w < 0 ? -angle : angle) / length) : Vec3{};
    limit = maxTorque * dt;
    drag = dt * (damping + stiffness * dt);
    for (int i = 0; i < 3; ++i) {
        auto& row = rows[i];
        row.axis = mb.world.Row(i);
        row.spinA = spinResponse(a, ma.world, row.axis);
        row.spinB = spinResponse(b, mb.world, row.axis);
        const float response = Dot(row.axis, row.spinA + row.spinB);
        row.bias = stiffness * dt * Dot(error, row.axis);
        row.scale = 1 / (1 + drag * response);
    }
}

// A hinge motor acts only about A's free axis. Leave the other two
// components to AngularLimits, including when the frames are misaligned.
CRagdoll::AngularDrive::AngularDrive(const LevelRagdoll::Joint& hinge, float target, const Part& a,
                                    const Motion& ma, const Part& b, const Motion& mb,
                                    float dt, float stiffness, float damping) {
    if (!(dt > 0 && stiffness >= 0 && damping >= 0)) return;
    auto& row = rows[0];
    row.axis = Normalize(TransformVector(hinge.a.axis, ma.world));
    const auto p = TransformVector(hinge.a.plane, ma.world);
    const auto q = TransformVector(hinge.b.plane, mb.world);
    const float angle = scene::det::Atan2(Dot(Cross(q, p), row.axis), Dot(q, p) - Dot(q, row.axis) * Dot(p, row.axis));
    row.spinA = spinResponse(a, ma.world, row.axis);
    row.spinB = spinResponse(b, mb.world, row.axis);
    drag = dt * (damping + stiffness * dt);
    row.bias = stiffness * dt * (target - angle);
    row.scale = 1 / (1 + drag * Dot(row.axis, row.spinA + row.spinB));
    limit = std::numeric_limits<float>::infinity();
}

// Carry controllers drive the relative angle. Apply each axis's effective
// inertia to both terms so the angular response is independent of mass.
void CRagdoll::AngularDrive::ScaleByInertia() {
    for (auto& row : rows) {
        const float response = Dot(row.axis, row.spinA + row.spinB);
        if (!(response > 0)) continue;
        row.invResponse = 1 / response;
        row.bias *= row.invResponse;
        row.scale = 1 / (1 + drag);
    }
}

void CRagdoll::AngularDrive::Solve(Motion& ma, Motion& mb) {
    if (!(limit > 0)) return;
    for (auto& row : rows) {
        // Solve J = dt * (k * (error - dt * speed) - c * speed)
        // using the post-impulse relative speed, including other constraints.
        const float speed = Dot(ma.angular - mb.angular, row.axis);
        const float delta = (row.bias - drag * row.invResponse * speed - row.impulse) * row.scale;
        const float next = std::clamp(row.impulse + delta, -limit, limit);
        ma.angular = ma.angular + row.spinA * (next - row.impulse);
        mb.angular = mb.angular - row.spinB * (next - row.impulse);
        row.impulse = next;
    }
}

void CRagdoll::RestTracker::Reset() {
    bodies.clear();
    highTime = lowTime = 0;
    highCount = 0;
}

namespace {
// hkMotion +0x30: the body's orientation quaternion. Havok integrates it, so its sign stays continuous; a
// matrix has no sign, so the test takes the nearer of q and -q.
void RotationQuaternion(const scene::Mat4& m, float q[4]) {
    const float trace = m.m[0][0] + m.m[1][1] + m.m[2][2];
    if (trace > 0) {
        const float s = std::sqrt(trace + 1) * 2;
        q[3] = .25f * s;
        q[0] = (m.m[1][2] - m.m[2][1]) / s;
        q[1] = (m.m[2][0] - m.m[0][2]) / s;
        q[2] = (m.m[0][1] - m.m[1][0]) / s;
    } else if (m.m[0][0] > m.m[1][1] && m.m[0][0] > m.m[2][2]) {
        const float s = std::sqrt(1 + m.m[0][0] - m.m[1][1] - m.m[2][2]) * 2;
        q[3] = (m.m[1][2] - m.m[2][1]) / s;
        q[0] = .25f * s;
        q[1] = (m.m[1][0] + m.m[0][1]) / s;
        q[2] = (m.m[2][0] + m.m[0][2]) / s;
    } else if (m.m[1][1] > m.m[2][2]) {
        const float s = std::sqrt(1 + m.m[1][1] - m.m[0][0] - m.m[2][2]) * 2;
        q[3] = (m.m[2][0] - m.m[0][2]) / s;
        q[0] = (m.m[1][0] + m.m[0][1]) / s;
        q[1] = .25f * s;
        q[2] = (m.m[2][1] + m.m[1][2]) / s;
    } else {
        const float s = std::sqrt(1 + m.m[2][2] - m.m[0][0] - m.m[1][1]) * 2;
        q[3] = (m.m[0][1] - m.m[1][0]) / s;
        q[0] = (m.m[2][0] + m.m[0][2]) / s;
        q[1] = (m.m[2][1] + m.m[1][2]) / s;
        q[2] = .25f * s;
    }
}

// shouldDeactivateHighFrequency 0x355b10 / LowFrequency 0x355bc8: the centre of mass within `translation` and
// |dq|^2 * radiusSqrd below rotation^2 of the reference; otherwise the reference moves to the current pose.
bool StillAgainst(scene::Vec3& position, float (&rotation)[4], scene::Vec3 centre, const float (&q)[4],
                  float radiusSqrd, float translation, float turn) {
    const Vec3 d = position - centre;
    float plus = 0, minus = 0;
    for (int i = 0; i < 4; ++i) {
        plus += (rotation[i] - q[i]) * (rotation[i] - q[i]);
        minus += (rotation[i] + q[i]) * (rotation[i] + q[i]);
    }
    if (Dot(d, d) < translation * translation && std::min(plus, minus) * radiusSqrd < turn * turn) return true;
    position = centre;
    std::copy(q, q + 4, rotation);
    return false;
}
}  // namespace

bool CRagdoll::RestTracker::Update(std::vector<Motion>& motion, const std::vector<Part>& parts,
                                   const std::vector<BodyHull>& hulls, float dt) {
    if (motion.empty() || motion.size() != parts.size() || motion.size() != hulls.size() || !(dt > 0)) {
        Reset();
        return false;
    }
    if (!Advance(dt, motion, parts, hulls, nullptr)) return false;
    for (auto& body : motion) body.linear = body.angular = {};
    return true;
}

bool CRagdoll::RestTracker::Sample(const std::vector<Motion>& motion, const std::vector<Part>& parts,
                                   const std::vector<BodyHull>& hulls, bool high) {
    if (bodies.size() != motion.size()) {
        // ctor 0x355a38: references far away, so the first test of each kind fails; setRadiusSqrd 0x355c80:
        // half the shape's local AABB diagonal, squared (-1 without a shape)
        bodies.clear();
        bodies.resize(motion.size());
        constexpr float far = std::numeric_limits<float>::max();
        for (size_t i = 0; i < motion.size(); ++i) {
            auto& b = bodies[i];
            b.highPosition = b.lowPosition = {far, far, far};
            for (int k = 0; k < 4; ++k) b.highRotation[k] = b.lowRotation[k] = k == 3 ? 1.f : 0.f;
            if (hulls[i].vertices.empty()) continue;
            Vec3 lo = hulls[i].vertices.front(), hi = lo;
            for (const auto v : hulls[i].vertices) {
                lo = {std::min(lo.x, v.x), std::min(lo.y, v.y), std::min(lo.z, v.z)};
                hi = {std::max(hi.x, v.x), std::max(hi.y, v.y), std::max(hi.z, v.z)};
            }
            const Vec3 half = (hi - lo) * .5f + Vec3{hulls[i].radius, hulls[i].radius, hulls[i].radius};
            b.radiusSqrd = Dot(half, half);
        }
    }
    // Every body is tested (and re-referenced) even after one has failed.
    bool still = true;
    for (size_t i = 0; i < motion.size(); ++i) {
        auto& b = bodies[i];
        float q[4];
        RotationQuaternion(motion[i].world, q);
        const auto centre = TransformPoint(parts[i].localCentre, motion[i].world);
        still &= high ? StillAgainst(b.highPosition, b.highRotation, centre, q, b.radiusSqrd, .01f, .005f)
                      : StillAgainst(b.lowPosition, b.lowRotation, centre, q, b.radiusSqrd, .1f, .2f);
    }
    return still;
}

bool CRagdoll::RestTracker::Advance(float dt, const std::vector<Motion>& motion, const std::vector<Part>& parts,
                                    const std::vector<BodyHull>& hulls, const std::vector<CRagdoll*>* island) {
    constexpr float highPeriod = .2f, lowPeriod = 10;  // hkWorld::hkWorld 0x35e3a0
    highTime += dt;
    lowTime += dt;
    const auto test = [&](bool high) {
        if (!island) return Sample(motion, parts, hulls, high);
        bool still = true;
        for (auto* s : *island) still &= s->rest.Sample(s->motion, s->parts, s->hulls, high);
        return still;
    };
    bool deactivate = false;
    if (highTime > highPeriod) {
        highTime -= highPeriod;
        // A failed test keeps the count; the sixth passing test deactivates.
        if (test(true)) {
            if (highCount > 4) {
                highCount = 0;
                deactivate = true;
            } else {
                ++highCount;
            }
        }
    } else if (lowTime > lowPeriod) {
        lowTime -= lowPeriod;
        deactivate = test(false);
    }
    return deactivate;
}

// Contact edges connect whole solvers (including their joints). Recompute the connected component after
// refreshing the edges, so separating or removing a body can split the island again.
std::vector<CRagdoll*> CRagdoll::Island() {
    std::vector<CRagdoll*> members{this};
    for (size_t i = 0; i < members.size(); ++i)
        for (auto* n : members[i]->neighbours)
            if (std::find(members.begin(), members.end(), static_cast<CRagdoll*>(n)) == members.end())
                members.push_back(static_cast<CRagdoll*>(n));
    return members;
}

void CRagdoll::UpdateIsland(float dt) {
    if (neighbours.empty()) {
        sleeping = rest.Update(motion, parts, hulls, dt);
        if (sleeping) NoteBounds();
        return;
    }
    integrated = true;
    auto members = Island();
    // The game steps its solvers in sequence. Only the last one advances the common island clock
    // (shouldDeactivate 0x365218). Keep per-body spatial references through joins and splits.
    for (auto* s : members) if (!s->integrated) return;
    const bool sleep = rest.Advance(dt, motion, parts, hulls, &members);
    for (auto* s : members) {
        s->integrated = false;
        s->rest.highTime = rest.highTime;
        s->rest.lowTime = rest.lowTime;
        s->rest.highCount = rest.highCount;
        s->sleeping = sleep;
        if (!sleep) continue;
        for (auto& m : s->motion) m.linear = m.angular = {};
        s->NoteBounds();
    }
}

// hkEntity::forceActivate -> hkWorld::activateIsland 0x35cfb8: the island goes back to the active list with its
// deactivation timers (+0x2c / +0x30), its high-frequency count (+0x2a) and its bodies' deactivator references
// (hkSpatialRigidBodyDeactivator) as they were when it went to sleep.
void CRagdoll::Wake() {
    if (frozen) return;
    if (!neighbours.empty()) {
        for (auto* s : Island()) {
            s->sleeping = false;
            s->restReported = false;
            s->previous.clear();
            s->NoteBounds();
        }
        return;
    }
    sleeping = false;
    restReported = false;
    previous.clear();
    NoteBounds();
}

void CRagdoll::SetHolds() {
    holds.clear();
    if (joints.empty()) return;
    const auto add = [this](size_t body, size_t by, Vec3 at) {
        if (std::none_of(holds.begin(), holds.end(), [&](const Hold& h) { return h.body == body; }))
            holds.push_back({body, by, at});
    };
    size_t chest = 0;
    for (size_t i = 1; i < parts.size(); ++i)
        if (parts[i].mass > parts[chest].mass) chest = i;
    add(chest, chest, parts[chest].localCentre);
    for (size_t i = 0; i < holds.size(); ++i)
        for (const auto& j : joints)
            for (const auto& [near, far] : {std::pair(&j.a, &j.b), std::pair(&j.b, &j.a)})
                if (near->body == holds[i].body) add(far->body, near->body, far->pivot);
    for (size_t i = 0; i < parts.size(); ++i) add(i, i, parts[i].localCentre);
}

// Hull vertices stay fixed after loading. SetChassis can move the
// centre of mass, so key the local sphere by that centre. Only the
// simulation thread updates these bounds, never the ray-cast helpers.
float CRagdoll::BoundRadius(size_t index) {
    auto& part = parts[index];
    const auto centre = part.localCentre;
    const auto& cached = part.boundCentre;
    if (part.boundRadius < 0 || centre.x != cached.x || centre.y != cached.y || centre.z != cached.z) {
        float r = 0;
        for (Vec3 v : hulls[index].vertices) r = std::max(r, Dot(v - centre, v - centre));
        part.boundRadius = std::sqrt(r) + hulls[index].radius;
        part.boundCentre = centre;
        castBound.valid = false;
        NoteBounds();
    }
    return part.boundRadius;
}

void CRagdoll::WakeNearKeyframed(const CHavokManager& level, int index, float dt) {
    if (index < 0 || size_t(index) >= level.Bodies().size()) return;
    const auto& body = level.Bodies()[size_t(index)];
    const float speed = std::sqrt(Dot(body.linear, body.linear)) +
                        std::sqrt(Dot(body.angular, body.angular)) * body.boundRadius;
    if (!body.enabled || !body.keyframed || body.solverOwned || !(speed > 0)) return;
    const auto centre = TransformPoint(body.boundCentre, body.matrix);
    // hkSimulationIsland::collide 0x364640 takes a body's box where it is now, without the way it came. A stream can
    // begin far from where the vehicle stood: with the way, such a jump (10 m, from where
    // UpdateStreamPlaybackCompressedStream 0x13f698 no longer interpolates) woke every resting body of the level.
    const bool jump = Dot(body.linear, body.linear) * dt * dt >= 100;
    const float radius = body.boundRadius + (jump ? 0 : speed * dt);
    for (SolverRegistry* entry : Active()) {
        auto* other = static_cast<CRagdoll*>(entry);
        if (!other->sleeping || other->frozen || other->motion.empty() || other->motion.size() != other->parts.size() ||
            other->hulls.size() != other->parts.size())
            continue;
        for (size_t j = 0; j < other->motion.size(); ++j) {
            const auto& part = other->parts[j];
            if (!CHavokManager::IsCollisionEnabled(part.filter, body.filter)) continue;
            const float reach = other->BoundRadius(j);
            const auto d = TransformPoint(part.localCentre, other->motion[j].world) - centre;
            if (Dot(d, d) > (radius + reach) * (radius + reach)) continue;
            other->Wake();
            break;
        }
    }
}

// The parts' sphere test in CastSolvers rejects a part when the segment's closest point lies farther than
// boundRadius x 1.01 + 0.1 from its centre. A segment that misses the sphere around all of those spheres misses
// every one of them, so the solver's parts need no test at all (the same hits; the margin covers rounding).
template <class World>
CRagdoll::CastBound CRagdoll::BoundOf(World world) const {
    if (hulls.size() != parts.size() || parts.empty()) return {};
    Vec3 lo{}, hi{};
    for (size_t i = 0; i < parts.size(); ++i) {
        const auto& part = parts[i];
        const auto& hull = hulls[i];
        if (!(part.boundRadius > 0) || hull.primitives.size() != 1 ||
            (hull.primitives[0].type != 0 && hull.primitives[0].type != 3))
            return {};
        const Vec3 c = TransformPoint(part.boundCentre, world(i));
        lo = i ? Vec3{std::min(lo.x, c.x), std::min(lo.y, c.y), std::min(lo.z, c.z)} : c;
        hi = i ? Vec3{std::max(hi.x, c.x), std::max(hi.y, c.y), std::max(hi.z, c.z)} : c;
    }
    const Vec3 centre = (lo + hi) * .5f;
    float radius = 0;
    for (size_t i = 0; i < parts.size(); ++i) {
        const Vec3 d = TransformPoint(parts[i].boundCentre, world(i)) - centre;
        radius = std::max(radius, std::sqrt(Dot(d, d)) + parts[i].boundRadius * 1.01f + .1f);
    }
    if (!std::isfinite(radius)) return {};
    return {centre, radius * 1.001f + .05f, true};
}

void CRagdoll::RefreshCastBound() {
    ++moves;
    castBound.valid = false;
    if (!motion.empty() && motion.size() == parts.size() && hulls.size() == parts.size())
        castBound = BoundOf([this](size_t i) -> const scene::Mat4& { return motion[i].world; });
    NoteBounds();
}

bool CRagdoll::CastSolvers(const Vec3& from, const Vec3& to, CHavokManager::RayHit* best) {
    const Vec3 direction = to - from;
    const float lengthSq = Dot(direction, direction);
    const float inverse = lengthSq > 0 ? 1.f / lengthSq : 0.f;
    bool found = false;
    const auto cast = [&](const SolverRegistry* entry) {
        const auto* solver = static_cast<const CRagdoll*>(entry);
        if (!solver->worldCast || solver->frozen || solver->motion.empty() || solver->motion.size() != solver->parts.size() ||
            solver->hulls.size() != solver->parts.size())
            return;
        // a cosmetic body: its synced pose only (none yet: nothing to meet)
        const bool restPose = solver->cosmetic;
        if (restPose && solver->synced.size() != solver->parts.size()) return;
        const auto& bound = restPose ? solver->syncedBound : solver->castBound;
        if (bound.valid) {
            const Vec3 centre = bound.centre;
            const float t = std::clamp(Dot(centre - from, direction) * inverse, 0.f, 1.f);
            const Vec3 off = from + direction * t - centre;
            if (Dot(off, off) > bound.radius * bound.radius) return;
        }
        for (size_t i = 0; i < solver->parts.size(); ++i) {
            const auto& hull = solver->hulls[i];
            // Use the contact sphere of a single box or convex part.
            // Read the live pose even for sleeping bodies. Casts can run
            // on helpers, so leave an unbuilt bound to the full test.
            const auto& part = solver->parts[i];
            const auto& world = restPose ? solver->synced[i] : solver->motion[i].world;
            if (part.boundRadius > 0 && hull.primitives.size() == 1 &&
                (hull.primitives[0].type == 0 || hull.primitives[0].type == 3)) {
                const Vec3 centre = TransformPoint(part.boundCentre, world);
                const float t = std::clamp(Dot(centre - from, direction) * inverse, 0.f, 1.f);
                const Vec3 off = from + direction * t - centre;
                // Same allowance for local-space rounding as CastWorld.
                const float reach = part.boundRadius * 1.01f + .1f;
                if (Dot(off, off) > reach * reach) continue;
            }
            CHavokManager::RayHit r = *best;
            // (CreateMySphere 0x195178: hkLineSegmentShape(0.07, (0, -0.035, 0), (0, 0.035, 0)))
            const bool hit = solver->segment && hull.vertices.size() == 2
                                 ? CHavokManager::CastSegment(hull.vertices[0], hull.vertices[1], .07f,
                                                              world, from, to, &r)
                                 : CHavokManager::CastHull(hull.primitives, world, from, to, &r);
            if (!hit) continue;
            *best = r;
            best->body = -1, best->object = true;
            const int material = part.material;
            best->userData = material > 0 ? uint32_t(material) << 12 : 0;
            found = true;
        }
    };
    if (activeStale) {
        for (const SolverRegistry* entry : All()) cast(entry);
        return found;
    }
    const Vec3 lo{std::min(from.x, to.x), std::min(from.y, to.y), std::min(from.z, to.z)};
    const Vec3 hi{std::max(from.x, to.x), std::max(from.y, to.y), std::max(from.z, to.z)};
    castPlan.Touching(lo, hi, [&](size_t i) { cast(active[i]); });
    return found;
}

bool CRagdoll::CastsNear(const Vec3& lo, const Vec3& hi) {
    const auto meets = [&](const SolverRegistry* entry) {
        const auto* solver = static_cast<const CRagdoll*>(entry);
        if (!solver->worldCast || solver->frozen || solver->motion.empty()) return false;
        const auto& bound = solver->cosmetic ? solver->syncedBound : solver->castBound;
        const Vec3 c = bound.centre;
        const Vec3 off = c - Vec3{std::clamp(c.x, lo.x, hi.x), std::clamp(c.y, lo.y, hi.y), std::clamp(c.z, lo.z, hi.z)};
        return !bound.valid || !(Dot(off, off) > bound.radius * bound.radius * 1.01f);
    };
    if (activeStale) return std::any_of(All().begin(), All().end(), meets);
    bool any = false;
    castPlan.Touching(lo, hi, [&](size_t i) { any = any || meets(active[i]); });
    return any;
}

void CRagdoll::SetBodyLimit(bool on) { g_bodyLimit = on; }
size_t CRagdoll::TrackedCount() { return tracked().size(); }

void CRagdoll::Track(const CHuman* owner) {
    auto& list = tracked();
    SolverRegistry* key = this;
    std::erase_if(list, [key](const TrackedBody& b) { return b.key == key; });
    // IsOkToCreateRagDoll / DeleteOldestRagDoll before the new body is counted
    if (g_bodyLimit && list.size() >= kBodyLimit) {
        const auto oldest = std::find_if(list.begin(), list.end(),
                                         [](const TrackedBody& b) { return b.owner && b.owner->bodyState == 6; });
        if (oldest != list.end()) {
            oldest->ragdoll->Freeze();
            list.erase(oldest);
        }
    }
    list.push_back({key, this, owner});
}

void CRagdoll::Untrack() {
    SolverRegistry* key = this;
    std::erase_if(tracked(), [key](const TrackedBody& b) { return b.key == key; });
}

void CRagdoll::Freeze() {
    Disconnect();
    frozen = true;
    sleeping = true;
    previous.clear();
    pending = false;
    for (auto& m : motion) m.linear = m.angular = {};
    if (carry == Carry::Preparing) carry = Carry::Ready;  // the pose it has is the one it keeps
    RefreshCastBound();
}

void CRagdoll::Deactivate() {
    frozen = false;
    Untrack();
    Disconnect();
    Wake();
    rest.Reset();  // the bodies leave the world (a new activation creates them and their island again)
    carry = Carry::Off;
    motion.clear();
    pending = false;
    castBound.valid = false;
    synced.clear();
    syncedBound = {};
    syncedCarry = restReported = carryReported = false;
    RebuildActive();
}

CRagdoll::Publish CRagdoll::TakePublication() {
    if (!cosmetic || motion.empty() || motion.size() != parts.size()) return Publish::None;
    // a body at rest with its carry pose ready publishes once, as the carry pose
    if (carry == Carry::Ready && !carryReported) {
        carryReported = true;
        if (sleeping) restReported = true;
        return Publish::Carry;
    }
    if (sleeping && !restReported) {
        restReported = true;
        return Publish::Rest;
    }
    return Publish::None;
}

std::vector<scene::Mat4> CRagdoll::PoseWorlds() const {
    std::vector<scene::Mat4> worlds(motion.size());
    for (size_t i = 0; i < motion.size(); ++i) worlds[i] = motion[i].world;
    return worlds;
}

bool CRagdoll::ApplySyncedPose(const std::vector<scene::Mat4>& pose, uint32_t from, bool carryReady) {
    if (!cosmetic || from != activation || motion.empty() || pose.size() != parts.size() ||
        motion.size() != parts.size())
        return false;
    synced = pose;
    syncedBound = BoundOf([this](size_t i) -> const scene::Mat4& { return synced[i]; });
    NoteBounds();
    if (carryReady && carry != Carry::Off) syncedCarry = true;
    // Another machine's pose (the host's): the local bodies take it. On the machine that published it they are
    // there already and nothing changes.
    bool moved = false;
    for (size_t i = 0; i < motion.size(); ++i)
        moved = moved || std::memcmp(&motion[i].world, &pose[i], sizeof(scene::Mat4)) != 0;
    if (!moved) return true;
    SnapToSyncedPose();
    if (carryReady) {
        if (carry != Carry::Off) carry = Carry::Ready;
        carryReported = true;
    } else if (!frozen && neighbours.empty()) {
        for (auto& m : motion) m.linear = m.angular = {};
        sleeping = true;
        NoteBounds();
    }
    restReported = true;
    return true;
}

void CRagdoll::SnapToSyncedPose() {
    if (synced.size() != motion.size()) return;
    bool moved = false;
    for (size_t i = 0; i < motion.size(); ++i) {
        if (std::memcmp(&motion[i].world, &synced[i], sizeof(scene::Mat4)) == 0) continue;
        motion[i].world = synced[i];
        moved = true;
    }
    if (!moved) return;
    if (previous.size() == motion.size()) previous.clear();  // no sweep restart from the old place
    RefreshCastBound();
}

// SetRagDollTarget 0x151700 supplies X, Z and X cross Z in B's space.
// These orient the negative twist and plane axes of A, not its body axes.
scene::Mat4 CRagdoll::CarryOrientation(const LevelRagdoll::Joint::End& a, const scene::Mat4& target) {
    const auto x = a.axis * -1, y = a.plane * -1, z = Cross(x, y);
    const auto u = target.Row(0), v = target.Row(2), w = Cross(u, v);
    const scene::Mat4 local{{{x.x, y.x, z.x}, {x.y, y.y, z.y}, {x.z, y.z, z.z}, {0, 0, 0, 1}}};
    const scene::Mat4 goal{{{u.x, u.y, u.z}, {v.x, v.y, v.z}, {w.x, w.y, w.z}, {0, 0, 0, 1}}};
    return scene::Mul(local, goal);
}

// SetCarryPose 0x14e150. The caller can poll without restarting the
// transition. The carry drives remain active after readiness.
void CRagdoll::SetCarryPose() {
    if (motion.empty() || carry != Carry::Off) return;
    Wake();
    carry = Carry::Preparing;
    carryTime = 2.f;
    syncedCarry = carryReported = false;
}

// hkSimulationIsland::findPairCollision 0x363850 bisects the last sweep, halving the time
// interval until contact or hkWorld +0x244 (0.001 s). A rotating segment can still overlap at
// half time. Rebuild both end points from the initial rotation for each trial.
static void RestartSegmentSweep(CRagdoll::Motion& motion, const CRagdoll::Part& part, const scene::Mat4& start,
                                float dt, const CHavokManager& level, const BodyHull& hull,
                                const CHavokManager::Surroundings::Near& near) {
    if (!level.OverlapsBody(hull, motion.world, 0, &near)) return;
    float time = dt * .5f;
    for (float span = time; ; span *= .5f) {
        motion.world = start;
        motion.Integrate(part, time);
        if (span <= .001f) return;
        if (level.OverlapsBody(hull, motion.world, 0, &near)) time -= span * .5f;
        else if (!level.OverlapsBody(hull, motion.world, .03f, &near)) time += span * .5f;
        else return;
    }
}

// CHavokManager::Update 0x18a450 runs one fixed physics tick, or in slow motion
// one step of the scaled frame time. The iteration count and stabilization
// factors belong to this native constraint solver.
void CRagdoll::Step(const CHavokManager& level, float dt) {
    if (sleeping || frozen || motion.empty() || motion.size() != parts.size() || hulls.size() != parts.size() || dt <= 0)
        return;
    constexpr float correction = .95f;
    const bool restart = previous.size() == motion.size();
    // A fallen man's jointed bodies, whose joints press them against each other and into the level. They part from an
    // overlap by little more than their rounding a step.
    const bool limbs = Limbs();
    if (limbs && level.FarBelow(motion.front().world.Translation())) {
        // Thrown over the edge of the level (a script's blast in Chapter 1): he would fall until the mission ends.
        for (auto& m : motion) m.linear = m.angular = {};
        sleeping = true;
        return NoteBounds();
    }
    auto parted = [&](CHavokManager::BodyContact hit, size_t i) {
        if (limbs) hit.separation = std::max(hit.separation, -hulls[i].radius - .02f);
        return hit;
    };
    // The part's bound at `centre`, widened by its travel in this step and by the margins of the level queries
    auto widen = [&](size_t i, const Vec3& centre, Vec3* lo, Vec3* hi) {
        const float bound = parts[i].boundRadius;
        const float speed = std::sqrt(Dot(motion[i].linear, motion[i].linear)) + gravity * dt +
                            std::sqrt(Dot(motion[i].angular, motion[i].angular)) * bound;
        const float r = bound * 1.001f + speed * dt + .05f;
        *lo = {std::min(lo->x, centre.x - r), std::min(lo->y, centre.y - r), std::min(lo->z, centre.z - r)};
        *hi = {std::max(hi->x, centre.x + r), std::max(hi->y, centre.y + r), std::max(hi->z, centre.z + r)};
    };
    // Every place where the step can put the part: a restart takes it back on its way from the last step's start.
    auto places = [&](size_t i, Vec3* lo, Vec3* hi) {
        widen(i, TransformPoint(parts[i].localCentre, motion[i].world), lo, hi);
        if (restart) widen(i, TransformPoint(parts[i].localCentre, previous[i]), lo, hi);
    };
    constexpr float far = std::numeric_limits<float>::max();
    static CHavokManager::Surroundings around;  // (static: keeps its memory)
    {
        Vec3 lo{far, far, far}, hi{-far, -far, -far};
        for (size_t i = 0; i < motion.size(); ++i) {
            BoundRadius(i);
            places(i, &lo, &hi);
        }
        level.GatherMesh(lo, hi, &around);
    }
    previous.resize(motion.size());
    // Restart and sweep depend only on this part's previous pose and the
    // immutable level mesh. Keep callbacks, body contacts and the joint
    // solver on the simulation thread in their original order.
    using Hits = std::vector<CHavokManager::BodyContact>;
    const unsigned lanes = motion.size() == 1 ? 1u : std::min(render::threadCount(), unsigned(motion.size()));
    static std::vector<Hits> terrain;  // each part's contacts with the level
    static std::vector<CHavokManager::Surroundings::Near> near;  // and the triangles in its reach
    if (terrain.size() < motion.size()) terrain.resize(motion.size()), near.resize(motion.size());
    auto each = [&](const auto& part) {
        auto some = [&](unsigned lane) {
            const size_t end = motion.size() * (lane + 1) / lanes;
            for (size_t i = motion.size() * lane / lanes; i < end; ++i) part(i, motion[i]);
        };
        if (lanes > 1) render::parallel(lanes, some);
        else some(0);
    };
    each([&](size_t i, Motion& m) {
        Vec3 lo{far, far, far}, hi{-far, -far, -far};
        places(i, &lo, &hi);
        around.Find(lo, hi, &near[i]);
        if (restart) {
            if (segment) RestartSegmentSweep(m, parts[i], previous[i], dt, level, hulls[i], near[i]);
            else m.RestartSweep(parts[i], previous[i], dt, level, hulls[i], .02f, &near[i], limbs);
        }
        previous[i] = m.world;
    });
    if (limbs) {
        // (a joint that has been pressed through a surface holds nothing on its far side: the last place before it)
        held.resize(motion.size());
        for (const auto& h : holds) {
            const Vec3 at = TransformPoint(h.at, motion[h.body].world);
            held[h.body] = h.body == h.by ? at : near[h.by].Reach(held[h.by], at);
        }
    }
    each([&](size_t i, Motion& m) {
        m.ApplyForces(parts[i], dt);
        terrain[i].clear();
        if (!CHavokManager::IsCollisionEnabled(parts[i].filter, CHavokManager::kLevelFilter)) return;
        level.SweepBody(hulls[i], m.world, parts[i].localCentre, m.linear, m.angular, dt, terrain[i], &near[i],
                        limbs ? &held[i] : nullptr);
    });
    {   // the blocked edges and fixed bodies in reach: one sphere around what each part's queries below test
        Vec3 lo{far, far, far}, hi{-far, -far, -far};
        auto centre = [&](size_t i) { return TransformPoint(parts[i].localCentre, motion[i].world); };
        for (size_t i = 0; i < motion.size(); ++i) {
            const Vec3 c = centre(i);
            lo = {std::min(lo.x, c.x), std::min(lo.y, c.y), std::min(lo.z, c.z)};
            hi = {std::max(hi.x, c.x), std::max(hi.y, c.y), std::max(hi.z, c.z)};
        }
        const Vec3 middle = (lo + hi) * .5f;
        float radius = 0;
        for (size_t i = 0; i < motion.size(); ++i) {
            // (they measure from the middle of the vertices' box and take its diagonal for the turn)
            const Vec3 d = centre(i) - middle;
            const float bound = parts[i].boundRadius;
            const float travel = (std::sqrt(Dot(motion[i].linear, motion[i].linear)) +
                                  std::sqrt(Dot(motion[i].angular, motion[i].angular)) * bound * 3.5f) * dt;
            radius = std::max(radius, std::sqrt(Dot(d, d)) + bound * 3.2f + travel * 1.01f + .05f);
        }
        level.GatherObstacles(middle, radius, dt, &around);
    }

    struct Constraint {
        Pivot pivot;
        AngularLimits limits;
        std::optional<AngularDrive> drive;
    };
    std::vector<Constraint> constraints;
    constraints.reserve(joints.size());
    for (const auto& j : joints) {
        const size_t a = j.a.body, b = j.b.body;
        constraints.push_back({Pivot(parts[a], motion[a], j.a.pivot, parts[b], motion[b], j.b.pivot, correction / dt),
                               AngularLimits(j, parts[a], motion[a], parts[b], motion[b], dt, .3f), {}});
        // SetCarryPose and NewRagDollSpringDamperTwistMotor 0x1514c0.
        // Native implicit spring interpretation of the PAL controller gains.
        if (carry != Carry::Off) {
            if (j.hinge && parts[b].carryAngle)
                constraints.back().drive.emplace(j, *parts[b].carryAngle, parts[a], motion[a], parts[b], motion[b],
                                                 dt, 1000.f, 120.f);
            else if (j.carryTarget)
                constraints.back().drive.emplace(*j.carryTarget, parts[a], motion[a], parts[b], motion[b],
                                                 dt, 1000.f, std::sqrt(120.f), std::numeric_limits<float>::infinity());
            if (auto& drive = constraints.back().drive) drive->ScaleByInertia();
        } else if (!j.hinge && j.target)
            constraints.back().drive.emplace(*j.target, parts[a], motion[a], parts[b], motion[b],
                                             dt, 500.f, 173.205f, .01f);
    }

    std::vector<std::pair<size_t, Contact>> contacts;
    for (size_t i = 0; i < motion.size(); ++i) {
        const auto& m = motion[i];
        auto& hits = terrain[i];
        // A projected hit beyond the collision tolerance must not apply friction before
        // the segment reaches the mesh. Keep the sweep guard if the body would pass clear
        // through a thin surface and leave no overlap for collideNarrowPhaseBackstep 0x363ee8.
        if (segment && !hits.empty()) {
            auto next = m;
            next.Integrate(parts[i], dt);
            if (level.OverlapsBody(hulls[i], next.world))
                std::erase_if(hits, [](const auto& hit) { return hit.separation > .03f; });
        }
        auto surface = parts[i];
        surface.friction = std::sqrt(.8f * surface.friction);
        // contactPointAddedCallback 0x190e18: the contact's speed along its normal before the solver; a resting
        // contact (under 1 m/s) adds nothing
        const auto centre = TransformPoint(parts[i].localCentre, m.world);
        const Vec3* limb = limbs ? &held[i] : nullptr;
        for (const auto& hit : hits)
            CFSWCollisionListener::ContactPointAdded(parts[i].material, parts[i].cooldown, parts[i].mass,
                                                     Dot(hit.normal, m.linear + Cross(m.angular, hit.offset)),
                                                     centre + hit.offset);
        for (auto hit : hits) {
            // A released primitive can start partway through the mesh.
            // Limit its recovery speed to one gravity step to avoid bouncing.
            if (motion.size() == 1 && !restart)
                hit.separation = std::max(hit.separation, -gravity * dt * dt / correction);
            // addContactPoint 0x361080 assigns restitution on contact creation. A swept vertex
            // beyond the world contact tolerance (Setup 0x184110) only limits travel this step.
            // Recover existing penetration without treating it as a second impact.
            auto material = surface;
            // The phantom can hand off a segment already touching the floor. Its first step is
            // a new impact even with a negative separation, before there is a sweep to restart.
            if ((hit.separation < 0 && (!segment || restart)) || hit.separation > .03f) material.restitution = 0;
            contacts.emplace_back(i, Contact(material, m, hit, dt, correction));
        }
        // the soldiers' key-framed boxes (CreateKeyFramedCharacterBox 0x185cd0: friction 0.001)
        hits.clear();
        if (CHavokManager::IsCollisionEnabled(parts[i].filter, CHavokManager::kCharacterBoxFilter))
            level.SweepCharacterBoxes(hulls[i], m.world, parts[i].localCentre, m.linear, m.angular, dt, hits);
        surface.friction = std::sqrt(CHavokManager::kCharacterBoxFriction * parts[i].friction);
        for (const auto& hit : hits) contacts.emplace_back(i, Contact(surface, m, parted(hit, i), dt, correction));
        // the props' fixed descriptor bodies (friction and restitution 0.3; the Contact's level restitution is 0.4)
        hits.clear();
        level.SweepFixedBodies(hulls[i], m.world, parts[i].localCentre, m.linear, m.angular, dt, parts[i].filter, hits,
                               &around, limb);
        // and the vehicles' key-framed bodies (friction 0.8, restitution 0.4; infinite mass: 0 in the sound's sum;
        // their user data is AddShapeObjectToLut 0x187708's word, material 0)
        if (!hits.empty()) {
            auto prop = parts[i], vehicle = parts[i];
            prop.friction = std::sqrt(CHavokManager::kDescriptorFriction * parts[i].friction);
            prop.restitution = parts[i].restitution * CHavokManager::kDescriptorRestitution / .4f;
            vehicle.friction = std::sqrt(CHavokManager::kVehicleFriction * parts[i].friction);
            vehicle.restitution = parts[i].restitution * CHavokManager::kVehicleRestitution / .4f;
            for (const auto& hit : hits) {
                const auto& body = level.Bodies()[size_t(hit.body)];
                CFSWCollisionListener::ContactPointAdded(
                    parts[i].material, parts[i].cooldown, int((body.userData & 0xffffu) >> 12), body.cooldown,
                    parts[i].mass, Dot(hit.normal, m.linear + Cross(m.angular, hit.offset) - hit.velocity),
                    centre + hit.offset);
                // a script's CreatePropBox body: the character boxes' friction, the level's restitution
                auto box = parts[i];
                box.friction = std::sqrt(CHavokManager::kCharacterBoxFriction * parts[i].friction);
                contacts.emplace_back(i, Contact(body.keyframed && body.descriptor < 0 ? vehicle :
                                                 body.propBox ? box : prop, m, parted(hit, i), dt, correction));
            }
        }
        // the script-blocked edges' ghost walls (AddGhostWall 0x185048: friction 0.5, restitution 0.4 as the level's)
        if (!parts[i].ghostWalls || !CHavokManager::IsCollisionEnabled(parts[i].filter, CHavokManager::kGhostWallFilter))
            continue;
        hits.clear();
        level.SweepGhostWalls(hulls[i], m.world, parts[i].localCentre, m.linear, m.angular, dt, hits, &around, limb);
        surface.friction = std::sqrt(CHavokManager::kGhostWallFriction * parts[i].friction);
        for (const auto& hit : hits) contacts.emplace_back(i, Contact(surface, m, parted(hit, i), dt, correction));
    }
    auto pairs = PairContacts(dt, correction);
    // hkWorld::mergeTwoIslands 0x35d540 activates a sleeping partner before joining the lists.
    integrated = false;
    outgoing.clear();
    for (const auto& pair : pairs) {
        if (pair.fixed) {
            // a synced solver touching a resting cosmetic body wakes the local body (its own step then feels the
            // contact); the two never share an island
            if (!cosmetic && pair.other->sleeping) pair.other->Wake();
            continue;
        }
        if (!outgoing.empty() && outgoing.back() == pair.other) continue;
        if (pair.other->sleeping) pair.other->Wake();
        outgoing.push_back(pair.other);
    }
    RefreshContacts();
    // SetPinned 0x187068 attaches the origin to a fixed reference,
    // allowing vertical travel and limited tilt and twist.
    std::optional<PointResponse> anchor;
    std::optional<AngularLimits> angles;
    Motion fixed{};
    if (pin) {
        fixed.world = *pin;
        const auto& frame = parts.front();
        auto& m = motion.front();
        anchor.emplace(frame, m, TransformVector(frame.localCentre * -1, m.world));
        LevelRagdoll::Joint limit;
        limit.a.axis = limit.b.axis = {0, 1, 0};
        limit.a.plane = limit.b.plane = {1, 0, 0};
        limit.twist = {-.04712389f, .09424778f};
        limit.cone = {-.25132743f, .25132743f};
        limit.plane = {1, -1};
        angles.emplace(limit, frame, m, Part{}, fixed, dt, .3f);
    }
    const auto solve = [&] {
        for (size_t i = 0; i < joints.size(); ++i) {
            auto& a = motion[joints[i].a.body];
            auto& b = motion[joints[i].b.body];
            auto& c = constraints[i];
            c.pivot.Solve(a, b);
            c.limits.Solve(a, b, .5f);
            if (c.drive) c.drive->Solve(a, b);
        }
        for (auto& [i, contact] : contacts) contact.Solve(motion[i]);
        for (auto& pair : pairs)
            pair.contact.Solve(motion[pair.part], pair.fixed ? pair.fixedMotion : pair.other->motion[pair.otherPart]);
    };
    for (int pass = 0; pass < 12; ++pass) {
        solve();
        if (anchor) {
            auto& m = motion.front();
            angles->Solve(m, fixed);
            const auto offset = m.world.Translation() - fixed.world.Translation();
            constexpr Vec3 axes[] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
            for (auto axis : axes) {
                const float speed = Dot(anchor->Velocity(m), axis);
                const float gap = Dot(offset, axis);
                const float travel = axis.y * .2f;
                const float target = (std::clamp(gap + speed * dt, -travel, travel) - gap) / dt;
                const float response = anchor->inverseMass + Dot(axis, Cross(anchor->Response(axis), anchor->offset));
                if (response > 0) anchor->Apply(m, axis * ((target - speed) / response));
            }
        }
    }
    for (size_t i = 0; i < motion.size(); ++i) motion[i].Integrate(parts[i], dt);
    // The speeds that parted overlaps, closed joints and turned limbs back to their stops have done their work. Solve
    // once more without these corrections. As motion of its own they would let a body kick and crawl for ever.
    if (limbs) {
        for (auto& c : constraints) c.pivot.Relax(), c.limits.Relax();
        for (auto& [i, contact] : contacts) contact.Relax();
        for (auto& pair : pairs) pair.contact.Relax();
        for (int pass = 0; pass < 2; ++pass) solve();
    }
    RefreshCastBound();
    for (auto& part : parts) CFSWCollisionListener::Cooldown(part.cooldown, dt);
    // hkWorld::integrateInternal tests the island after it simulates.
    UpdateIsland(dt);
    // SetBonesToRB 0x14f0a8 tests inactivity before decrementing +0x180.
    if (carry == Carry::Preparing && (sleeping || (carryTime -= dt) <= 0)) carry = Carry::Ready;
}

// The bodies of the other solvers whose filters let them touch these (one hkWorld in the original).
std::vector<CRagdoll::Pair> CRagdoll::PairContacts(float dt, float correction) {
    std::vector<Pair> pairs;
    const bool limbs = Limbs();
    // A pair of parts is tested only when their centres lie within both bound radii plus their relative travel.
    // Around this solver's part spheres one sphere (built when there is another solver), its fastest part's speed;
    // another solver with a valid cast bound (it holds that solver's part spheres) whose sphere, widened by both
    // speeds, misses this one has no pair that passes: skip it (the same pairs in the same order).
    bool own = false;
    Vec3 ownCentre{};
    float ownRadius = 0, ownSpeed = 0;
    struct Reach {
        Vec3 centre;
        float radius, reach;  // the bound radius, and with the travel and some room
    };
    static std::vector<Reach> reaches;  // this solver's parts (static: keeps its memory)
    auto buildOwn = [&] {
        own = true;
        reaches.resize(motion.size());
        Vec3 lo{}, hi{};
        for (size_t i = 0; i < motion.size(); ++i) {
            const Vec3 c = TransformPoint(parts[i].localCentre, motion[i].world);
            lo = i ? Vec3{std::min(lo.x, c.x), std::min(lo.y, c.y), std::min(lo.z, c.z)} : c;
            hi = i ? Vec3{std::max(hi.x, c.x), std::max(hi.y, c.y), std::max(hi.z, c.z)} : c;
            const float speed = Dot(motion[i].linear, motion[i].linear), radius = BoundRadius(i);
            reaches[i] = {c, radius, (radius + std::sqrt(speed) * dt) * 1.002f + .01f};
            ownSpeed = std::max(ownSpeed, speed);
        }
        ownCentre = (lo + hi) * .5f;
        for (const auto& [c, radius, reach] : reaches) {
            const Vec3 d = c - ownCentre;
            ownRadius = std::max(ownRadius, std::sqrt(Dot(d, d)) + radius);
        }
        ownSpeed = std::sqrt(ownSpeed);
    };
    static std::vector<MovingVertex> vertices;  // (keeps its memory; a part's, once it comes near another)
    float apart[4];
    const auto& solvers = Active();
    const bool noted = !activeStale && resting.size() == solvers.size();
    for (size_t k = 0; k < solvers.size(); ++k) {
        // (a body at rest too far away even if it moved at 50 m/s: the test of the spheres below would drop it)
        if (noted && resting[k].radius >= 0) {
            if (!own) buildOwn();
            const Vec3 d = resting[k].centre - ownCentre;
            const float within = (ownRadius + resting[k].radius + (ownSpeed + 50) * dt) * 1.001f + .06f;
            if (Dot(d, d) > within * within) continue;
        }
        auto* other = static_cast<CRagdoll*>(solvers[k]);
        if (other == this || other->frozen || other->motion.empty() || other->motion.size() != other->parts.size() ||
            other->hulls.size() != other->parts.size())
            continue;
        // Cosmetic and synced solvers meet one way: a cosmetic body sees a synced solver's bodies as fixed (moving at
        // their velocities); a synced solver sees only a cosmetic body's synced pose, fixed and still (none: nothing)
        const bool oneWay = cosmetic != other->cosmetic;
        const bool restPose = oneWay && other->cosmetic;
        if (restPose && other->synced.size() != other->parts.size()) continue;
        const auto& otherBound = restPose ? other->syncedBound : other->castBound;
        if (!own) buildOwn();
        if (otherBound.valid && std::isfinite(ownRadius) && std::isfinite(ownSpeed)) {
            float speed = 0;
            if (!restPose)
                for (const auto& om : other->motion) speed = std::max(speed, Dot(om.linear, om.linear));
            const float within = (ownRadius + otherBound.radius + (ownSpeed + std::sqrt(speed)) * dt) * 1.001f + .05f;
            const Vec3 d = otherBound.centre - ownCentre;
            if (std::isfinite(within) && Dot(d, d) > within * within) continue;
        }
        // the other solver's part centres and reaches, once
        const size_t count = other->motion.size(), padded = (count + 3) & ~size_t(3);
        Motion still{};  // a part of the synced pose
        auto otherMotion = [&](size_t j) -> const Motion& {
            if (!restPose) return other->motion[j];
            still.world = other->synced[j];
            return still;
        };
        static std::vector<float> places;  // (keeps its memory)
        places.assign(padded * 4, 0);
        float *const xs = places.data(), *const ys = xs + padded, *const zs = ys + padded, *const rs = zs + padded;
        float fastest = 0;
        for (size_t j = 0; j < count; ++j) {
            const auto& om = otherMotion(j);
            const Vec3 c = TransformPoint(other->parts[j].localCentre, om.world);
            const float speed = std::sqrt(Dot(om.linear, om.linear));
            fastest = std::max(fastest, speed);
            xs[j] = c.x, ys[j] = c.y, zs[j] = c.z;
            rs[j] = (other->BoundRadius(j) + speed * dt) * 1.002f + .01f;
        }
        for (size_t i = 0; i < motion.size(); ++i) {
            const auto& m = motion[i];
            const auto& [centre, radius, reach] = reaches[i];
            if (otherBound.valid) {
                const Vec3 d = centre - otherBound.centre;
                const float within = reach + otherBound.radius + fastest * dt;
                if (Dot(d, d) > within * within) continue;
            }
            vertices.clear();
            for (size_t j = 0; j < count; ++j) {
                if (j % 4 == 0) {
                    const F4 dx = F4::load(xs + j) - F4::all(centre.x), dy = F4::load(ys + j) - F4::all(centre.y);
                    const F4 dz = F4::load(zs + j) - F4::all(centre.z), within = F4::load(rs + j) + F4::all(reach);
                    const F4 gap = dx * dx + dy * dy + dz * dz - within * within;
                    if (gap.least() > 0) {
                        j += 3;
                        continue;
                    }
                    gap.store(apart);
                }
                if (apart[j % 4] > 0) continue;
                auto& part = other->parts[j];
                if (!CHavokManager::IsCollisionEnabled(parts[i].filter, part.filter)) continue;
                const auto& om = otherMotion(j);
                const Vec3 otherCentre{xs[j], ys[j], zs[j]};
                const float distanceSq = Dot(centre - otherCentre, centre - otherCentre);
                const float reachSum = radius + other->BoundRadius(j) +
                                       std::sqrt(Dot(m.linear - om.linear, m.linear - om.linear)) * dt;
                if (distanceSq > reachSum * reachSum) continue;
                // how far a vertex can go relative to the other body, which turns about its own centre
                const float travel = std::sqrt(Dot(m.linear - om.linear, m.linear - om.linear)) +
                                     std::sqrt(Dot(m.angular, m.angular)) * radius +
                                     std::sqrt(Dot(om.angular, om.angular)) * (std::sqrt(distanceSq) + radius);
                for (const auto& primitive : other->hulls[j].primitives) {
                    const PlacedPrimitive placed(primitive, om.world);
                    if (placed.Apart(centre, radius + travel * dt)) continue;
                    if (vertices.empty())
                        MoveVertices(hulls[i], m.world, parts[i].localCentre, m.linear, m.angular, &vertices);
                    for (const auto& [p, r, velocity] : vertices) {
                        const Vec3 rb = p - otherCentre;
                        const Vec3 step = (velocity - om.linear - Cross(om.angular, rb)) * dt;
                        Vec3 normal;
                        float separation = 0;
                        if (!placed.Contact(p, step, hulls[i].radius, &normal, &separation, limbs ? &held[i] : nullptr))
                            continue;
                        if (limbs) separation = std::max(separation, -hulls[i].radius - .02f);
                        const Vec3 offset = r - normal * hulls[i].radius;
                        const Vec3 point = centre + offset;
                        // contactPointAddedCallback 0x190e18's branch for two bodies
                        const Vec3 relative = m.linear + Cross(m.angular, offset) - om.linear -
                                              Cross(om.angular, point - otherCentre);
                        // (a cosmetic step leaves a synced body's sound wait alone: its own wait only)
                        float otherCooldown = part.cooldown;
                        CFSWCollisionListener::ContactPointAdded(parts[i].material, parts[i].cooldown, part.material,
                                                                 cosmetic && oneWay ? otherCooldown : part.cooldown,
                                                                 parts[i].mass + part.mass, Dot(normal, relative),
                                                                 point);
                        if (!oneWay) {
                            pairs.push_back({i, other, j,
                                             PairContact(parts[i], m, offset, part, om, point - otherCentre, normal,
                                                         separation, dt, correction)});
                            continue;
                        }
                        // a fixed body: no mass, no inertia (it takes no impulse)
                        Part fixedPart = part;
                        fixedPart.mass = 0;
                        fixedPart.inverseInertia = {};
                        pairs.push_back({i, other, j,
                                         PairContact(parts[i], m, offset, fixedPart, om, point - otherCentre, normal,
                                                     separation, dt, correction),
                                         true, om});
                    }
                }
            }
        }
    }
    return pairs;
}

bool CHavokManager::ReleaseBody(int index, CRagdoll& solver) const {
    const auto& body = m_bodies.at(size_t(index));
    if (!body.enabled || body.shapes.empty()) return false;
    const float mass = m_bodyDescs->at(size_t(body.descriptor)).mass;
    const bool loaded = body.shapes.size() > 1 ? solver.LoadCompound(body, mass, *m_shapeDescs)
                                               : solver.LoadBody(m_shapeDescs->at(size_t(body.shapes.front())), mass,
                                                                 body.matrix);
    if (loaded) {
        solver.parts.front().ghostWalls = CollidesWithGhostWalls(mass);
        solver.parts.front().filter = body.filter;
    }
    return loaded;
}

void CRagdoll::UpdateDeathShapes(CHavokManager& level, float dt) {
    if (frozen || motion.empty() || motion.size() != parts.size()) return;
    age += dt;
    if (1.0f < age) return;
    struct Ray {
        int axis;
        float start, end;
    };
    static constexpr Ray rays[4] = {{0, -.25f, .26f}, {0, .25f, -.26f}, {1, .22f, -.22f}, {1, .22f, -.22f}};
    float& fraction = level.DeathShapeFraction();
    for (int i = 0; i < 4; ++i) {
        const int part = deathShapes[i];
        if (part < 0) continue;
        auto& m = motion[size_t(part)];
        const Vec3 position = m.world.Translation(), axis = m.world.Row(rays[i].axis);
        const Vec3 from = position + axis * rays[i].start, to = position + axis * rays[i].end;
        CHavokManager::RayHit hit;
        if (!level.CastStatic(from, to, &hit, fraction)) continue;
        fraction = hit.fraction;
        // The ray looks for a limb that goes through a surface away from the body. When the end next to the body has
        // slipped through as well, the push towards the start would press the limb into the ground for good.
        if (hit.triangle >= 0 && level.Behind(hit.triangle, from)) {
            const auto joint = std::find_if(joints.begin(), joints.end(), [&](const LevelRagdoll::Joint& j) {
                return j.a.body == size_t(part) || j.b.body == size_t(part);
            });
            if (joint != joints.end()) {
                const size_t next = joint->a.body == size_t(part) ? joint->b.body : joint->a.body;
                if (!level.Behind(hit.triangle, TransformPoint(parts[next].localCentre, motion[next].world))) continue;
            }
        }
        const float length = std::sqrt(Dot(hit.normal, hit.normal));
        const Vec3 normal = length != 0.0f ? hit.normal * (1.0f / length) : Vec3{};
        // (the original also takes the body's velocity along the normal, then drops it)
        const Vec3 span = from - to;
        const float push = 1.0f - fraction * std::sqrt(Dot(span, span));
        const Vec3 moved = position + normal * (push * .8f);
        if (sleeping) Wake();  // hkEntity::forceActivate
        // the rigid body's setPosition (vtable 0x8c): a new start for its next sweep as well
        m.world.m[3][0] = moved.x;
        m.world.m[3][1] = moved.y;
        m.world.m[3][2] = moved.z;
        if (previous.size() == motion.size()) previous[size_t(part)] = m.world;
        RefreshCastBound();
        MMI::BootLog("death shape: part %d moved %.3f along %.2f %.2f %.2f (fraction %.3f, age %.2f)", part,
                     push * .8f, normal.x, normal.y, normal.z, fraction, age);
    }
}

// PAL ShowTarget leaves the first contact sweep and its velocities in
// the sleeping body. A later impulse resumes from that pose.
void CRagdoll::PlaceBody(const CHavokManager& level) {
    if (motion.size() != 1 || !sleeping) return;
    Wake();
    Step(level);
    sleeping = neighbours.empty();
}

// AddForcePosObject 0x18b0d0, end of CHavokManager::Update 0x18a450.
// Drop the hold permanently above 2 m/s. Restore the active body's transform
// and sweep start without cancelling the velocities from the contact solver.
bool CRagdoll::ForcePosition(const scene::Mat4& pose) {
    if (motion.size() != 1) return false;
    auto& m = motion.front();
    if (std::sqrt(Dot(m.linear, m.linear)) > 2.f) return false;
    if (!sleeping) {
        m.world = pose;
        previous.clear();
        RefreshCastBound();
    }
    return true;
}

// CProjectile::CreateMySphere 0x195178, material and damping measured
// on the live body at +0x38 and its motion at +0x14.
void CRagdoll::LoadProjectile(Vec3 origin, Vec3 velocity) {
    LevelHavokShape sphere;
    sphere.type = 1;
    sphere.radius = .07f;
    LoadBody(sphere, 1, scene::PoseMatrix({0, 0, 0, 1}, origin));
    hulls.front().vertices = {{0, -.035f, 0}, {0, .035f, 0}};
    castBound.valid = false;  // a sphere part: the parts' test does not apply
    auto& part = parts.front();
    part.ghostWalls = false;  // the sphere's filter is +0xb8 << 16 (layer 0 in the ghost walls' group)
    part.filter = CHavokManager::Filter(CHavokManager::kGhostWallGroup, 0);  // CreateMySphere 0x195178
    part.restitution = .92f;
    part.material = 1;  // its hkLineSegmentShape's user data 0x1000
    worldCast = segment = true;
    part.linearDamping = .1f;
    part.angularDamping = .99999f;
    motion.front().linear = velocity;
    Wake();
}

// CreateHKFromDescriptor 0x187888 and CreateCSFromDescriptor 0x188ee8.
// Each instance has its own active subset of the template's descriptors.
bool CRagdoll::LoadCompound(const CHavokManager::Body& body, float massTotal,
                             const std::vector<LevelHavokShape>& shapes) {
    *this = CRagdoll{};
    if (body.shapes.empty() || !(massTotal > 0)) return false;

    // Combine the local mass properties about their common centre. Keep
    // the vertices of both the lower body and roof for static contacts.
    Part frame;
    frame.mass = massTotal;
    frame.material = int((body.userData & 0xffffu) >> 12);
    frame.friction = frame.restitution = .3f;
    float total = 0;
    for (int index : body.shapes) total += shapes[size_t(index)].mass;
    if (!(total > 0)) return false;
    Vec3 inertia;
    auto parallel = [](Vec3 p, float mass) {
        return Vec3{p.y*p.y + p.z*p.z, p.x*p.x + p.z*p.z, p.x*p.x + p.y*p.y} * mass;
    };
    for (int index : body.shapes) {
        const auto& shape = shapes[size_t(index)];
        const float mass = frame.mass * shape.mass / total;
        Vec3 centre;
        const Vec3 inv = BodyInverseInertia(shape, mass, &centre);
        if (!(inv.x > 0 && inv.y > 0 && inv.z > 0)) return false;
        frame.localCentre = frame.localCentre + centre * (mass / frame.mass);
        inertia = inertia + Vec3{1 / inv.x, 1 / inv.y, 1 / inv.z} + parallel(centre, mass);
        BodyHull hull(shape);
        if (hulls.empty()) hulls.push_back(std::move(hull));
        else {
            hulls.front().vertices.insert(hulls.front().vertices.end(), hull.vertices.begin(), hull.vertices.end());
            hulls.front().primitives.insert(hulls.front().primitives.end(), hull.primitives.begin(),
                                            hull.primitives.end());
        }
    }
    inertia = inertia - parallel(frame.localCentre, frame.mass);
    if (!(inertia.x > 0 && inertia.y > 0 && inertia.z > 0)) return false;
    frame.inverseInertia = {1 / inertia.x, 1 / inertia.y, 1 / inertia.z};
    parts.push_back(frame);
    motion.push_back({body.matrix, {}, {}});
    sleeping = true;
    RefreshCastBound();
    RebuildActive();
    return true;
}

bool CRagdoll::LoadChassis(const LevelData& data, const std::vector<CHavokManager::Body>& bodies,
                           size_t first, std::vector<int>& slots) {
    size_t master = first;
    for (; master < bodies.size(); ++master) {
        const auto crc = data.havokBodies[size_t(bodies[master].descriptor)].objectCrc;
        if (crc == CalcStrCRC("mst_body_car") || crc == CalcStrCRC("mst_body")) break;
    }
    if (master == bodies.size()) return false;
    const auto& body = bodies[master];
    const auto& desc = data.havokBodies[size_t(body.descriptor)];
    if (!LoadCompound(body, desc.mass, data.havokShapes)) return false;
    parts.front().ghostWalls = CHavokManager::CollidesWithGhostWalls(desc.mass);
    parts.front().filter = body.filter;
    slots.push_back(int(master));
    for (auto hinge : data.hinges) {
        if (hinge.a.body != size_t(body.descriptor)) continue;
        for (size_t i = first; i < bodies.size(); ++i) {
            const auto& door = bodies[i];
            if (size_t(door.descriptor) != hinge.b.body || door.shapes.size() != 1) continue;
            const auto& shape = data.havokShapes[size_t(door.shapes.front())];
            Part panel;
            // PAL hinged objects use the +0.133 mass tag and default material.
            panel.mass = data.havokBodies[hinge.b.body].mass + .133f;
            panel.friction = .3f;
            panel.restitution = .4f;
            panel.angularDamping = .05f;
            panel.material = shape.material & 0xf;
            panel.ghostWalls = CHavokManager::CollidesWithGhostWalls(panel.mass);
            panel.filter = door.filter;
            panel.inverseInertia = BodyInverseInertia(shape, panel.mass, &panel.localCentre);
            if (!(panel.inverseInertia.x > 0 && panel.inverseInertia.y > 0 && panel.inverseInertia.z > 0)) continue;
            hinge.a.body = 0;
            hinge.b.body = parts.size();
            joints.push_back(hinge);
            parts.push_back(panel);
            motion.push_back({door.matrix, {}, {}});
            hulls.emplace_back(shape);
            slots.push_back(int(i));
            break;
        }
    }
    sleeping = true;
    RefreshCastBound();
    RebuildActive();
    return true;
}

bool CRagdoll::LoadBody(const LevelHavokShape& shape, float mass, const scene::Mat4& pose) {
    *this = CRagdoll{};
    Part part;
    part.inverseInertia = BodyInverseInertia(shape, mass, &part.localCentre);
    if (!(part.inverseInertia.x > 0 && part.inverseInertia.y > 0 && part.inverseInertia.z > 0)) return false;
    part.mass = mass;
    part.friction = .3f;  // PAL raised target, rigid body +0x38
    part.material = shape.material & 0xf;
    parts.push_back(part);
    hulls.emplace_back(shape);
    if (shape.type == 0 || shape.type == 3) BoundRadius(0);
    motion.push_back({pose, {}, {}});
    sleeping = true;
    RefreshCastBound();
    RebuildActive();
    return true;
}

// CHuman::InitInstance 0x1068f0 and CRagdoll::LoadSetup 0x14ae38. Reconstruct the
// reference matrices without overwriting the live pose or dirtying the scene graph.
bool CRagdoll::LoadSetup(const CHuman& human, const LevelData& level) {
    Deactivate();
    worldCast = true;
    cosmetic = true;
    hulls.clear();
    joints.clear();
    parts.clear();
    root = cog = -1;
    hierarchy.clear();
    for (int& shape : deathShapes) shape = -1;
    leftLeg = rightLeg = level.ragdoll.bodies.size();
    if (!human.world || !human.set || human.node < 0 || level.ragdoll.bodies.empty() ||
        human.bones.size() != human.set->bones.size()) return false;
    auto& world = *human.world;
    std::unordered_map<int, scene::Mat4> local;
    for (size_t i = 0; i < human.bones.size(); ++i) {
        const auto& bone = human.set->bones[i];
        if (human.bones[i] >= 0) local[human.bones[i]] = scene::PoseMatrix(bone.rot, bone.pos);
    }

    std::vector<Part> bound;
    bound.reserve(level.ragdoll.bodies.size());
    std::vector<int> depths;
    for (const size_t index : level.ragdoll.bodies) {
        const auto& body = level.havokBodies[index];
        const char* name = InvertCRC(body.objectCrc);
        const char* suffix = name ? std::strchr(name, '_') : nullptr;
        if (!suffix || !suffix[1]) return false;
        Part part;
        const uint32_t bone = CalcStrID(suffix + 1);
        part.node = world.Find(human.node, bone);
        if (part.node < 0) return false;
        static const uint32_t deathBones[4] = {CalcStrID("sld1_ct_lf_ulna"), CalcStrID("sld1_ct_rt_ulna"),
                                               CalcStrID("sld1_ct_lf_knee"), CalcStrID("sld1_ct_rt_knee")};
        for (int i = 0; i < 4; ++i)
            if (bone == deathBones[i]) deathShapes[i] = int(bound.size());
        scene::Mat4 rest;
        int depth = 0;
        for (int n = part.node; n != human.node; n = world.NodeAt(n).parent) {
            if (n < 0) return false;
            ++depth;
            const auto it = local.find(n);
            rest = scene::Mul(rest, it == local.end() ? world.NodeAt(n).local : it->second);
        }

        // Setup 0x14ba08 stores reciprocal offsets for SetRBToBones and SetBonesToRB.
        scene::Mat4 invRest, invBody;
        if (!scene::Inverse(rest, &invRest) || !scene::Inverse(body.matrix, &invBody)) return false;
        part.bodyToBone = scene::Mul(body.matrix, invRest);
        part.boneToBody = scene::Mul(rest, invBody);
        if (body.shapes.size() != 1) return false;
        const auto shape = std::find_if(level.havokShapes.begin(), level.havokShapes.end(), [&](const auto& s) {
            return s.bodyCrc == body.templateCrc && s.nameCrc == body.shapes.front();
        });
        if (shape == level.havokShapes.end()) return false;
        part.inverseInertia = BodyInverseInertia(*shape, body.mass, &part.localCentre);
        if (!(part.inverseInertia.x > 0 && part.inverseInertia.y > 0 && part.inverseInertia.z > 0)) return false;
        hulls.emplace_back(*shape);
        part.mass = body.mass;
        part.material = shape->material & 0xf;  // CRagdoll::Setup's CreateHKFromDescriptor
        part.filter = CHavokManager::Filter(CHavokManager::kRagdollGroup, 0);  // Setup 0x14ba08: +0xb4 << 16
        part.linearDamping = .1f;
        part.angularDamping = .5f;
        part.friction = .1f;
        if (body.id == CalcStrID("torsoentity")) part.friction = .7f;
        if (body.id == CalcStrID("leftlowerarmentity") || body.id == CalcStrID("rightlowerarmentity"))
            part.friction = .03f;
        if (body.id == CalcStrID("leftlowerarmentity")) part.carryAngle = -.5f;
        if (body.id == CalcStrID("rightlowerarmentity")) part.carryAngle = -.7f;
        if (body.id == CalcStrID("leftlowerlegentity")) part.carryAngle = -.2f;
        if (body.id == CalcStrID("rightlowerlegentity")) part.carryAngle = -.05f;
        if (body.id == CalcStrID("leftlowerlegentity")) leftLeg = bound.size();
        if (body.id == CalcStrID("rightlowerlegentity")) rightLeg = bound.size();
        depths.push_back(depth);
        hierarchy.push_back(bound.size());
        bound.push_back(part);
    }
    std::sort(hierarchy.begin(), hierarchy.end(), [&](size_t a, size_t b) { return depths[a] < depths[b]; });
    for (const auto& j : level.ragdoll.joints)
        if (j.a.body >= bound.size() || j.b.body >= bound.size()) return false;
    joints = level.ragdoll.joints;
    for (auto& j : joints)
        if (j.carryTarget) j.carryTarget = CarryOrientation(j.a, *j.carryTarget);
    root = human.node;
    cog = world.Find(root, CalcStrID("sld1_ct_cog"));  // CSoldier::InitInstance 0x119810
    parts.swap(bound);
    SetHolds();
    for (size_t i = 0; i < parts.size(); ++i) BoundRadius(i);
    return true;
}

// 0x14edb0. Position the bodies from the current bone worlds and start both
// velocity channels at zero. Animation deltas are a separate step before the hit.
void CRagdoll::SetRBToBones(ZeroWorld& world) {
    frozen = false;  // a new Setup: the bodies are made again
    Wake();
    // CRagdoll::Setup 0x14ba08 made new bodies (CreateHKFromDescriptor: fresh deactivators) and SetRBToBones adds
    // them to the world (hkWorld::addEntity: a new island)
    rest.Reset();
    carry = Carry::Off;
    age = 0;
    ++activation;
    synced.clear();
    syncedBound = {};
    syncedCarry = restReported = carryReported = false;
    boneNote.valid = false;
    motion.assign(parts.size(), Motion{});
    for (size_t i = 0; i < parts.size(); ++i)
        motion[i].world = scene::Mul(parts[i].bodyToBone, world.World(parts[i].node));
    RefreshCastBound();
    RebuildActive();
}

// SetBonesToRB 0x14f0a8. The human origin follows the midpoint of the lower
// legs. Each local transform depends on its parent's newly updated world.
bool CRagdoll::SetBonesToRB(ZeroWorld& world, scene::Vec3* pelvis, const scene::Vec3* rootAt) const {
    if (root < 0 || motion.size() != parts.size() || leftLeg >= motion.size() || rightLeg >= motion.size())
        return false;
    auto setWorld = [&](int node, const scene::Mat4& frame) {
        const int parent = world.NodeAt(node).parent;
        scene::Mat4 inverse;
        if (parent >= 0 && !scene::Inverse(world.World(parent), &inverse)) return false;
        world.SetLocal(node, scene::Mul(frame, inverse));
        return true;
    };
    const auto centre = rootAt ? *rootAt : (motion[leftLeg].world.Translation() + motion[rightLeg].world.Translation()) * .5f;
    scene::Mat4 origin;
    origin.m[3][0] = centre.x;
    origin.m[3][1] = centre.y;
    origin.m[3][2] = centre.z;
    if (!setWorld(root, origin)) return false;
    for (const size_t i : hierarchy)
        if (!setWorld(parts[i].node, scene::Mul(parts[i].boneToBody, motion[i].world))) return false;
    // CSoldier::Update 0x11b680 reads +0x234 (the cog bone) for +0x43c.
    if (pelvis) *pelvis = cog >= 0 ? world.World(cog).Translation() : centre;
    return true;
}

bool CRagdoll::BonesInPlace(ZeroWorld& world, const scene::Vec3& rootAt) const {
    if (!boneNote.valid || boneNote.moves != moves || std::memcmp(&boneNote.rootAt, &rootAt, sizeof rootAt) != 0)
        return false;
    // Whoever writes a bone, or one of its parents, marks it dirty; its next evaluation raises the version.
    uint32_t versions = 0;
    auto still = [&](int node) {
        versions += world.Scene().WorldVersion(node);
        return !world.NodeAt(node).dirty;
    };
    if (!still(root)) return false;
    for (const size_t i : hierarchy)
        if (!still(parts[i].node)) return false;
    return versions == boneNote.versions;
}

void CRagdoll::NoteBones(ZeroWorld& world, const scene::Vec3& rootAt) {
    boneNote = {moves, 0, rootAt, true};
    auto add = [&](int node) {
        world.World(node);
        boneNote.versions += world.Scene().WorldVersion(node);
    };
    add(root);
    for (const size_t i : hierarchy) add(parts[i].node);
}

// 0x14e110. The last hit queued before activation wins. ApplyInitialImpulse
// uses distance from each bone, independent of the hit's body-part tag.
void CRagdoll::SetInitialImpulse(scene::Vec3 point, scene::Vec3 impulse) {
    pending = true;
    hitPoint = point;
    hitImpulse = impulse;
}

// 0x14eb70. Consume the hit only after setup and preserve animation velocity.
// The original multiplies the impulse by mass before applying it to the body.
void CRagdoll::ApplyInitialImpulse(ZeroWorld& world) {
    if (!pending || frozen || motion.empty()) return;
    pending = false;
    const auto direction = hitImpulse + scene::Vec3{0, 1, 0};
    if (!(Dot(direction, direction) > 0)) return;
    bool applied = false;
    for (size_t i = 0; i < parts.size(); ++i) {
        const auto delta = world.World(parts[i].node).Translation() - hitPoint;
        const float d2 = Dot(delta, delta);
        if (!(d2 < 5) || !(parts[i].mass > 0)) continue;
        const float scale = ((5 - d2) / 5) * 1.2f * .75f;
        motion[i].linear = motion[i].linear + direction * scale;
        applied = true;
    }
    // A miss leaves the rest timer and the previous sweep intact.
    if (applied) Wake();
}

void CRagdoll::ApplyPointImpulse(size_t index, Vec3 point, Vec3 impulse) {
    if (frozen || index >= motion.size() || index >= parts.size() || !(Dot(impulse, impulse) > 0)) return;
    const auto& part = parts[index];
    if (!(part.mass > 0)) return;
    auto& body = motion[index];
    // Subtract before rotating the centre offset to preserve small lever arms
    // when the body is far from the world origin.
    const auto offset = (point - body.world.Translation()) - TransformVector(part.localCentre, body.world);
    PointResponse(part, body, offset).Apply(body, impulse);
    Wake();
}

void CRagdoll::ApplyActionImpulse(size_t index, Vec3 point, Vec3 impulse) {
    if (frozen || index >= motion.size() || index >= parts.size() || !(parts[index].mass > 0)) return;
    auto& body = motion[index];
    const auto offset = (point - body.world.Translation()) - TransformVector(parts[index].localCentre, body.world);
    PointResponse(parts[index], body, offset).Apply(body, impulse);
}

bool CRagdoll::LoadVehicle(const std::vector<BodyHull::Primitive>& boxes, float mass, const scene::Mat4& pose,
                           uint32_t filter) {
    *this = CRagdoll{};
    if (boxes.empty() || !(mass > 0)) return false;
    Part part;
    part.mass = mass;
    const Vec3 h = boxes.front().half;
    const Vec3 inertia = Vec3{h.y * h.y + h.z * h.z, h.x * h.x + h.z * h.z, h.x * h.x + h.y * h.y} * (mass / 3);
    if (!(inertia.x > 0 && inertia.y > 0 && inertia.z > 0)) return false;
    part.inverseInertia = {1 / inertia.x, 1 / inertia.y, 1 / inertia.z};
    part.friction = CHavokManager::kVehicleFriction;
    part.restitution = CHavokManager::kVehicleRestitution;
    part.angularDamping = .05f;
    part.material = 0;  // AddShapeObjectToLut's word: material 0
    part.filter = filter;
    part.ghostWalls = CHavokManager::IsCollisionEnabled(filter, CHavokManager::kGhostWallFilter);
    BodyHull hull{LevelHavokShape{}};
    hull.vertices.clear();
    hull.primitives.clear();
    for (const auto& box : boxes) {
        LevelHavokShape shape;
        shape.type = 0;
        shape.transform = box.frame;
        shape.halfExtents = box.half;
        BodyHull one(shape);
        hull.vertices.insert(hull.vertices.end(), one.vertices.begin(), one.vertices.end());
        hull.primitives.insert(hull.primitives.end(), one.primitives.begin(), one.primitives.end());
    }
    parts.push_back(part);
    hulls.push_back(std::move(hull));
    motion.push_back({pose, {}, {}});
    RefreshCastBound();
    RebuildActive();
    return true;
}

void CRagdoll::SetChassis(float mass, Vec3 unitInertia, float centreX, float centreZ) {
    if (parts.empty() || !(mass > 0)) return;
    auto& part = parts.front();
    part.mass = mass;
    part.inverseInertia = {1 / (mass * unitInertia.x), 1 / (mass * unitInertia.y), 1 / (mass * unitInertia.z)};
    part.localCentre.x = centreX;
    part.localCentre.z = centreZ;
    castBound.valid = false;
    NoteBounds();
}

void CRagdoll::Repin(const scene::Mat4& pose) {
    Disconnect();
    if (motion.empty()) return;
    motion.front() = {pose, {}, {}};
    previous.clear();
    sleeping = false;
    pin = pose;
    RefreshCastBound();
}

// The hkAabbPhantom queries match the bodies' broadphase AABBs: the shape's getAabb (box 0x37e3c0 and the others add
// the convex radius) widened by half the collision tolerance (hkSimulationIsland::collide 0x364640 and
// hkWorld::addEntity: getAabb(tolerance * 0.5); hkProcessCollisionInput +0xc, 0.03 from CHavokManager::Setup 0x184110).
constexpr float kBroadphaseMargin = .03f * .5f;

// The broadphase (hk3AxisSweep) keeps those AABBs as 16-bit integers over the world box CHavokManager::Setup
// 0x184110 gives hkWorld, (-400, -100, -450) .. (500, 100, 800). The constructor 0x3771e0 sets the scale
// 65535 / span and the offsets -min (lower corners) and -min + span * 0x37800080 (1 / 65535, upper corners);
// querySingleAabb 0x37af00 (as addObject / updateAabbs) scales, clamps to [0, 65535], truncates, clears bit 0
// of the lower and sets it on the upper corner, and two boxes overlap when every axis' intervals do.
// (Read back in a PCSX2 Lesson 3 state: offsets 400 / 400.01373, scale 72.81667, 327.675, 52.428.)
static bool BroadphaseOverlap(Vec3 aLo, Vec3 aHi, Vec3 bLo, Vec3 bHi) {
    constexpr float kMin[3] = {-400.f, -100.f, -450.f}, kSpan[3] = {900.f, 200.f, 1250.f};
    const float al[3] = {aLo.x, aLo.y, aLo.z}, ah[3] = {aHi.x, aHi.y, aHi.z};
    const float bl[3] = {bLo.x, bLo.y, bLo.z}, bh[3] = {bHi.x, bHi.y, bHi.z};
    for (int axis = 0; axis < 3; ++axis) {
        const float scale = 65535.f / kSpan[axis];
        const float low = -kMin[axis], high = -kMin[axis] + kSpan[axis] * 1.52590219e-05f;
        const auto quant = [scale](float v, float offset) {
            return uint32_t(std::clamp((v + offset) * scale, 0.f, 65535.f));
        };
        if ((quant(al[axis], low) & ~1u) > (quant(bh[axis], high) | 1u) ||
            (quant(bl[axis], low) & ~1u) > (quant(ah[axis], high) | 1u))
            return false;
    }
    return true;
}

// CExplosion::ApplyForce 0x2b7360 queries a box of full width radius,
// then measures radial falloff at each overlapping body's transform origin.
void CRagdoll::ApplyExplosion(Vec3 origin, float radius, float strength) {
    if (frozen || !(radius > 0 && strength > 0) || motion.size() != hulls.size()) return;
    for (size_t i = 0; i < motion.size(); ++i) {
        auto& body = motion[i];
        const auto& part = parts[i];
        const auto delta = body.world.Translation() - origin;
        const float distance = std::sqrt(Dot(delta, delta));
        if (!(part.mass > 0 && distance > 0 && distance < radius)) continue;

        const auto& hull = hulls[i];
        if (hull.vertices.empty()) continue;
        Vec3 bmin{1e30f, 1e30f, 1e30f}, bmax{-1e30f, -1e30f, -1e30f};
        for (auto vertex : hull.vertices) {
            const auto v = TransformPoint(vertex, body.world);
            bmin = {std::min(bmin.x, v.x), std::min(bmin.y, v.y), std::min(bmin.z, v.z)};
            bmax = {std::max(bmax.x, v.x), std::max(bmax.y, v.y), std::max(bmax.z, v.z)};
        }
        const float r = hull.radius + kBroadphaseMargin, half = radius * .5f;
        if (!BroadphaseOverlap(bmin - Vec3{r, r, r}, bmax + Vec3{r, r, r}, origin - Vec3{half, half, half},
                               origin + Vec3{half, half, half}))
            continue;

        const float factor = part.mass > 500 ? .09f : part.mass >= 100 ? .3f : .2f;
        const auto impulse = delta * ((radius - distance) * strength * (part.mass * factor) / distance);
        // Moving the application point along the impulse leaves its torque unchanged.
        ApplyPointImpulse(i, body.world.Translation(), impulse);
    }
}

// CMortarStrike::CreateHavokExplosion 0x130468: an hkAabbPhantom from (x - size / 2, 0, z - size / 2) to
// (x + size / 2, size, z + size / 2); every body it overlaps that is not fixed is woken and takes, at one metre from
// its centre of mass toward the explosion, the impulse (sqrt(2) size - distance) x force along the direction from
// the explosion to that centre. It skips bodies whose shape's getPrimaryType (vtable slot 2) is 0x1b (no shape class of
// this executable returns it) or 5 (hkSphereShape, also CGrenadeShape): only the projectiles' bare spheres
// (CProjectile::CProjectile); every level body's shape is wrapped in an hkTransformShape (0x1a) or a list
// (CHavokManager::CreateHKFromDescriptor), so all of the port's ragdoll, prop and training bodies take part and the
// projectiles, which are not in these lists, do not: the filter is the original's as it is.
void CRagdoll::ApplyHavokExplosion(Vec3 origin, float size, float force) {
    if (frozen || motion.size() != hulls.size()) return;
    const float half = size * .5f;
    const Vec3 lo{origin.x - half, 0, origin.z - half}, hi{origin.x + half, size, origin.z + half};
    for (size_t i = 0; i < motion.size(); ++i) {
        const auto& body = motion[i];
        const auto& part = parts[i];
        const auto& hull = hulls[i];
        if (!(part.mass > 0) || hull.vertices.empty()) continue;
        Vec3 bmin{1e30f, 1e30f, 1e30f}, bmax{-1e30f, -1e30f, -1e30f};
        for (auto vertex : hull.vertices) {
            const auto v = TransformPoint(vertex, body.world);
            bmin = {std::min(bmin.x, v.x), std::min(bmin.y, v.y), std::min(bmin.z, v.z)};
            bmax = {std::max(bmax.x, v.x), std::max(bmax.y, v.y), std::max(bmax.z, v.z)};
        }
        const float r = hull.radius + kBroadphaseMargin;
        if (!BroadphaseOverlap(bmin - Vec3{r, r, r}, bmax + Vec3{r, r, r}, lo, hi)) continue;
        const auto centre = TransformPoint(part.localCentre, body.world);
        const auto d = centre - origin;
        const float distance = std::sqrt(Dot(d, d));
        if (!(distance > 0)) continue;
        const float k = (std::sqrt(size * size + size * size) - distance) / distance;
        const auto impulse = d * (k * force);
        const auto toward = d * (k < 0 ? 1.0f / distance : -1.0f / distance);
        ApplyPointImpulse(i, centre + toward, impulse);
    }
}

// ResetRagdoll 0x11b600 advances animation once by .03 after sampling the bodies.
// CalcDelta 0x150fd8 differences the new body origin against the old centre of
// mass, but uses the bone itself for the new orientation. A negative dt suppresses
// both channels when the body is being held.
void CRagdoll::CalcDelta(ZeroWorld& world, float dt) {
    for (size_t i = 0; i < motion.size(); ++i) {
        auto& m = motion[i];
        m.linear = m.angular = {};
        if (!(dt > 0)) continue;
        const auto& part = parts[i];
        const auto& bone = world.World(part.node);
        const auto target = scene::Mul(part.bodyToBone, bone);
        const auto centre = scene::TransformPoint(part.localCentre, m.world);
        m.linear = (target.Translation() - centre) * (1 / dt);

        // New rotation times conjugate of the old one, in world space.
        const auto a = scene::QuatFromMatrix(m.world), b = scene::QuatFromMatrix(bone);
        const scene::Vec3 u{a.x, a.y, a.z}, v{b.x, b.y, b.z};
        const auto axis = v * a.w - u * b.w + Cross(u, v);
        const float w = a.w * b.w + Dot(u, v);
        const float norm = std::sqrt(w * w + Dot(axis, axis));
        if (!(norm > 0)) continue;
        const float angle = 2 * MMI::TrigAcos(std::min(1.f, std::fabs(w) / norm));
        if (angle >= .001f) m.angular = Normalize(axis) * (w < 0 ? -angle / dt : angle / dt);
    }
}

// CHavokManager::Update 0x18a450: at the casualty scenes' time scale of exactly 0.1 the world steps once per frame by
// the scaled time; otherwise in fixed 0.02 s steps, as many as CHavokManager::AdvanceWorld counted this frame (one per
// 20 ms VBlank, five in six 16 / 17 ms VBlanks).
float CRagdoll::StepTime(float scaledDt) {
    return CPhysicsManager::TimeScale() == 0.1f ? scaledDt : CHavokManager::Get()->FixedStep();
}

int CRagdoll::Steps() { return CHavokManager::Get()->WorldSteps(); }
}  // namespace fsw::game
