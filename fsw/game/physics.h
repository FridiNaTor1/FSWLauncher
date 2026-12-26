#pragma once
// The game's collision queries (C:/FSW/FSW/Managers/CHavokManager.cpp, Effects/CSimpleShadow.cpp's CPhysicsManager;
// SLES_531.14). The original builds a Havok world (statically linked Havok 2: hkWorld, hkMeshShape,
// hkMoppBvTreeShape, hkRigidBody); the port answers the same queries natively on the level's collision data
// (game/level_data.h LevelCollision, decoded by the platform's importer).
//
//   CHavokManager::Setup 0x184110   (start of GameSimWorld::LoadAll) the hkWorld (+0x20), the group filter (+0x24),
//                                   GetTRI's triangle list as one hkMeshShape subpart (vertices +0x30, count +0x38,
//                                   triangles +0x2c (8 bytes: 3 x u16 index, u16 material), count +0x34; radius
//                                   0.01), level.mopp's MOPP code -> hkMoppBvTreeShape (+0x28), wrapped in an
//                                   hkConvexWelderShape on a fixed hkRigidBody (+0x3c) added to the world; the
//                                   ragdoll skeleton, the breakable listener. The port: a bounding-volume tree over
//                                   the same triangles (the MOPP code is only Havok's acceleration structure: same
//                                   hits, it is not read).
//   CHavokUtils::CastRay 0x18fac0   (from, to, material*, hit*, normal*, fraction*, flags) flags & 3 == 3: the
//                                   whole world (hkWorld broad phase + every collidable: the level body, props,
//                                   characters' boxes, ragdolls); the hit on the level mesh gives the triangle's
//                                   material only on request. Bodies always test their class. A class (material >> 12
//                                   == 0xe without flags & 4, or 0xb) restarts the cast 0.05 past the hit while that
//                                   is still inside the segment. Otherwise flags & 1: only the level's MOPP shape
//                                   (fraction* = hit fraction / segment length, as the original writes it).
//   CPhysicsManager::TraceLine 0x1a20a0 (from, to, hit*, normal*, particles, extra) CastRay flags 3 (7 with extra),
//                                   then CParticleManager::TraceLine when `particles`
//   CPhysicsManager::TraceLineNoDyn 0x1a1fb8  CastRay flags 1 (the static level only)
//   CPhysicsManager::TraceLine 0x1a21a0 (from, to, hit*, normal*, fraction*) CastRay flags 3
//
//   CHavokManager::CreateHKFromObject 0x186a48 (object, template CRC, check inactive, group, type, prop): for the object
//                                   and recursively its children: the body descriptor whose +0x80 is the object's
//                                   name CRC and +0x84 the template CRC (FindRBDescFromCRC 0x1876a0); unless an
//                                   object up the parent chain is named "...p_havok_inactive..." (then only marked
//                                   inactive), CreateHKFromDescriptor 0x187888: the descriptor's primitives (the PR
//                                   descriptors named in its list whose +0x64 is the body's +0x84) as hkBoxShape /
//                                   hkSphereShape / hkConvexVerticesShape, each in an hkTransformShape of the
//                                   primitive's transform, all in one hkListShape (user data +8 = the last
//                                   primitive's material << 12), a rigid body at the object's world matrix (fixed
//                                   or dynamic by the descriptor), AddObject: into the hkWorld. CBuilding::
//                                   InitInstance (the world, template = the record's mesh) and CProp::InitInstance
//                                   (the prop, template = WLDProp +0x44) call it.
// The soldiers' key-framed boxes (CreateKeyFramedCharacterBox 0x185cd0) exist only in two special cases of
// CSoldier::Update: a US soldier while the physics time scale is 0.1 (the slowed E_SoldierDown scenes; their layer 3
// touches only bodies on layers 1, 2, 5 and 6, not the ragdolls and dropped weapons on layer 0, see
// IsCollisionEnabled), and a soldier pushing a door prop's Havok body
// (released when no longer pushing; not ported). In normal play the world holds no character boxes.
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "game/level_data.h"
#include "scene/float4.h"
#include "scene/scene_math.h"

namespace fsw::game {

class ZeroWorld;
class CRagdoll;
class CHuman;

// For single, axis-aligned primitives in body space. Zero on degenerate input.
scene::Vec3 BodyInverseInertia(const LevelHavokShape& shape, float mass, scene::Vec3* centreOut = nullptr);

// A primitive in body space. A sphere has one central sample.
struct BodyHull {
    std::vector<scene::Vec3> vertices;
    float radius = 0;
    // the primitives as other bodies meet them (in the body's space)
    struct Primitive {
        int type = 0;  // LevelHavokShape::type: 0 box, 1 sphere, 3 convex (with its planes)
        scene::Mat4 frame;
        scene::Vec3 half;
        float radius = 0;
        std::vector<std::array<float, 4>> planes;
    };
    std::vector<Primitive> primitives;
    explicit BodyHull(const LevelHavokShape& shape);
};

// A point of another body moving by `step` (both in world space) against one primitive of a body at `world`, the
// point's rounding `pad` added to the primitive (and a convex piece's own radius 0.05): a box's face it enters (or the
// shallowest when inside), a sphere it ends inside, the shallowest plane of a convex piece it ends inside. The normal
// points out of the primitive; the separation is negative on overlap.
// `limb`: where the jointed body that the point belongs to is held (CRagdoll::Part::hold). A limb leaves a solid
// through the shallowest face on that side, never through the opposite one: the parts of an arm that has gone through a
// board would be pushed out on both sides for ever. It may also come back from the far side.
bool PrimitiveContact(const BodyHull::Primitive& primitive, const scene::Mat4& world, scene::Vec3 point,
                      scene::Vec3 step, float pad, scene::Vec3* normal, float* separation,
                      const scene::Vec3* limb = nullptr);

// A primitive in its place in the world, for the vertices of a whole hull (PrimitiveContact: a single point)
class PlacedPrimitive {
public:
    PlacedPrimitive(const BodyHull::Primitive& primitive, const scene::Mat4& world);
    // No point within `reach` of `centre`, its rounding and its step included, touches the primitive.
    bool Apart(const scene::Vec3& centre, float reach) const;
    bool Contact(const scene::Vec3& point, const scene::Vec3& step, float pad, scene::Vec3* normal, float* separation,
                 const scene::Vec3* limb = nullptr) const;

private:
    const BodyHull::Primitive& primitive;
    scene::Vec3 axes[3], origin;
    float stretch;  // the longest axis
};

// A hull's vertices in the world, each with its offset from the centre of mass and its speed
struct MovingVertex {
    scene::Vec3 position, offset, velocity;
};
void MoveVertices(const BodyHull& hull, const scene::Mat4& world, scene::Vec3 localCentre, scene::Vec3 linear,
                  scene::Vec3 angular, std::vector<MovingVertex>* out);

// One hull vertex against a box expanded by the rounding radius, in the box's axes (`from` relative to its centre,
// `move` the vertex's step): the face axis it meets (-1: none) and the separation (negative inside).
int BoxContact(const float from[3], const float move[3], const float half[3], float* separation);

// A limited hinge against a fixed post has only one degree of freedom.
struct DoorSpring {
    int slot = -1;
    scene::Mat4 rest;
    scene::Vec3 axis, pivot, attachment, target;
    float minTurn = 0, maxTurn = 0, inertia = 0;
    float strength = 0, speed = 0, turn = 0;
    scene::Mat4 Step(float dt);
};

// CFSWRaycastVehicle. Four suspension contacts, with extra mesh axles
// on trucks, tracked vehicles and trains.
class VehicleWheels {
public:
    void Bind(ZeroWorld& world, int root, const std::string& type);
    scene::Mat4 KeyFrame(const scene::Mat4& current, const scene::Mat4& target, bool legacy) const;
    void Update(ZeroWorld& world, int root, const scene::Mat4& previous, float steer, float dt);
    // The RaycastVehicle's four suspension wheels (CTechnicalVehicleSetup 0x143a68 / CFSWHavokTruckSetup 0x148120 /
    // CFSWHavokTankSetup 0x141658 / CFSWHavokTrainSetup 0x145950::buildVehicle): ltwheel / rtwheel of the first and
    // last axle (technical and truck 0 and 1, tank 0 and 5, train 1 and 2), each a hardpoint at the wheel object's
    // local position (+0x50: in its parent, the tank's wheels hang below the hull's) raised by 0.1 (technical, truck)
    // or 0.01, the first left wheel's radius (+0x64) for all four, the suspension length 0.35 (technical), 0.4
    // (truck) or 0.3, direction (0, -1, 0); `rest` is the wheel's position in the vehicle (the class constructors'
    // centre of mass: the mean of the four)
    struct SuspensionWheel {
        scene::Vec3 hardpoint, rest;
        float radius = 0, length = 0;
        int axle = 0;  // 0 first, 1 last (hkWheelsComponentBP's axle of the wheel)
        // the setups' setupBlueprint(hkDefaultWheelsBP) (CFSWHavokTruckSetup 0x1489c8, CTechnicalVehicleSetup
        // 0x1443b8, tank / train as the truck): friction +0x10 4 on the first axle, 3.5 on the last (technical 2 /
        // 1.75), viscosity friction +0x14 0.05, mass +0x18 100 (technical 50)
        float friction = 0, viscosity = 0, mass = 0;
        // setupBlueprint(hkDefaultBrakeBP): maximum braking torque +4 1500 (technical, truck), 3500 (tank), 9000
        // (train); the hand brake on the last axle (+0x10), minimum pedal to block +8 0.9, minimum time to block +0xc
        // 2.4e7 s for every class
        float maxBrakeTorque = 0;
    };
    std::vector<SuspensionWheel> SuspensionWheels() const;
private:
    struct Wheel {
        int node;
        int axle;
        int side;
        scene::Vec3 rest, local;
        float radius;
        float angle = 0;
    };
    std::vector<Wheel> wheels;
    int first = 0, last = 1;
    bool technical = false;
    float maxBrakeTorque = 0;
    float lift = 0, travel = 0, extraTravel = 0;
    bool steering = false;
    // the port: a parked vehicle (the same body matrix and steering as the last placement) places its wheels on
    // every other update; between them the wheels keep the last contact (only something moving under a parked
    // wheel would have changed it)
    scene::Mat4 placedBody{};
    float placedSteer = 0;
    bool placed = false;
};

// Boxes on the ground plan by index, to find those that a box touches without a look at each of them: groups of sixteen
// and in them four boxes at a time.
class PlanBoxes {
public:
    void Clear() { m_boxes.clear(), m_groups.clear(); }
    // An index that has no box yet, or a box of nothing but infinities the wrong way round, touches nothing.
    void Set(size_t index, const scene::Vec3& lo, const scene::Vec3& hi);
    // `visit(index)` in the order of the indices
    template <class Visit>
    void Touching(const scene::Vec3& lo, const scene::Vec3& hi, Visit&& visit) const {
        using scene::F4;
        const F4 lx = F4::all(lo.x), lz = F4::all(lo.z), hx = F4::all(hi.x), hz = F4::all(hi.z);
        const auto apart = [&](const float* four, float* gaps) {
            const F4 gap = Max(Max(F4::load(four) - hx, F4::load(four + 4) - hz),
                               Max(lx - F4::load(four + 8), lz - F4::load(four + 12)));
            if (gap.least() > 0) return true;
            gap.store(gaps);
            return false;
        };
        float group[4], box[4];
        for (size_t g = 0; g < m_groups.size(); g += kFour) {
            if (apart(m_groups.data() + g, group)) continue;
            for (size_t k = 0; k < 4; ++k) {
                if (group[k] > 0) continue;
                const size_t first = (g / kFour * 4 + k) * kGroup;
                for (size_t i = first; i < first + kGroup; i += 4) {
                    if (apart(m_boxes.data() + i / 4 * kFour, box)) continue;
                    for (size_t j = 0; j < 4; ++j)
                        if (!(box[j] > 0)) visit(i + j);
                }
            }
        }
    }

private:
    static constexpr size_t kGroup = 16, kFour = 16;  // boxes in a group; floats of four boxes
    std::vector<float> m_boxes, m_groups;  // of every four the least x, least z, greatest x, greatest z
};

class CHavokManager {
public:
    static CHavokManager* Get();
    void Reset();
    // Setup 0x184110 over the level's collision mesh
    void Setup(const LevelCollision& c);
    bool HasWorld() const { return m_world; }
    // The world's step in CHavokManager::Update 0x18a450 (the same in SLES-531.14 and SLUS-211.45): at the physics
    // time scale 0.1 the world steps once by the scaled time (when above 0.0001 s); otherwise the scaled time adds to
    // +0xc and the world steps by the fixed +0x10 (0.02 s, set by the constructor 0x183b20) while +0xc exceeds it.
    // With 20 ms frames that is one step per VBlank (none on the first); with the NTSC 16 / 17 ms frames five steps
    // in six VBlanks. AdvanceWorld runs once per simulated frame; WorldSteps is the count of this frame.
    void AdvanceWorld(float scaledDt);
    int WorldSteps() const { return m_steps; }
    float FixedStep() const { return m_fixedStep; }

    struct RayHit {
        float fraction = 1.0f;  // hkRayResults +0x10 (along from -> to)
        int triangle = -1;      // +0x14 the shape key: the triangle index of the mesh's one subpart (-1: a body)
        scene::Vec3 normal{};   // +0 (unnormalised: the triangle's normal, facing the ray's start; a body's: world)
        int body = -1;          // the rigid body hit (Bodies()), -1 the level mesh
        // another collidable of the world (a solver's body: a ragdoll part, a dropped weapon, a grenade's sphere; a
        // character box): its shape's user data word (0: none)
        bool object = false;
        uint32_t userData = 0;
    };
    // a rigid body made by CreateHKFromObject
    struct Body {
        int node = -1;              // the object the body belongs to
        bool enabled = true;        // hidden props retain their slot across raises
        int descriptor = -1;        // LevelData::havokBodies index
        scene::Mat4 matrix;         // the body's transform (the object's world matrix at creation)
        std::vector<int> shapes;    // LevelData::havokShapes indices (the list shape's children, in list order)
        // the list shape's +8: the last primitive's material << 12, then AddShapeObjectToLut 0x187708 ORs in the
        // object table index i as i | i << 17 (the table starts after the level's own entries, so a body's low half
        // is never 0: CastRay 0x18fac0 hands it out as the material even for material 0)
        uint32_t userData = 0;
        uint32_t filter = 0;        // the collidable's +0x20 (DescriptorFilter)
        bool fixed = false;         // a descriptor of mass 0 (a fixed rigid body)
        // a key-framed body (the vehicles' chassis, AddKeyframedBody): moved by its owner, infinite mass, `linear`
        // the velocity of its origin and `angular` about it (hkKeyFrameUtility::applyHardKeyFrame's velocities)
        bool keyframed = false;
        // a pinned vehicle's chassis that a solver (CVehicle's) simulates: its contacts are that solver's, the entry
        // stays for the world's ray casts
        bool solverOwned = false;
        // a script's CreatePropBox body (fixed, its friction the character boxes' 0.001)
        bool propBox = false;
        scene::Vec3 linear{}, angular{};
        std::vector<BodyHull::Primitive> primitives;
        scene::Vec3 boundCentre;    // in the body's space: the sphere about its primitives
        float boundRadius = 0;
        // the bound covers every shape a ray cast tests (CastWorld skips the body when the ray misses it)
        bool rayBound = false;
        mutable float cooldown = -0.1f;  // the user data's impact sound wait (CFSWCollisionListener)
    };
    // the level's descriptors (LoadWLD: AddRBDescriptor / AddPRDescriptor)
    void SetDescriptors(const std::vector<LevelHavokBody>* bodies, const std::vector<LevelHavokShape>* shapes);
    // 0x186a48 (check inactive: true as both callers pass; `group` -1 or CProp::InitInstance's new group)
    void CreateHKFromObject(ZeroWorld& w, int node, uint32_t templateCrc, int group = -1);
    // ActivateHKObject 0x186a20. Activate a deferred p_havok_inactive child at its current world pose.
    int ActivateHKObject(ZeroWorld& w, int node);
    void SyncBodyPose(ZeroWorld& w, int index);
    bool ReleaseBody(int index, CRagdoll& solver) const;
    void DisableBody(int index);
    const std::vector<Body>& Bodies() const { return m_bodies; }
    // The level mesh's ray cast (hkMoppBvTreeShape::castRay through hkMeshShape's triangles): the nearest hit with a
    // fraction in [0, `limit`] (Havok's hkRayResults +0x10 on entry: hkTriangleShape::castRay 0x381750 only takes a
    // hit nearer than the fraction the results already hold; 1 for a fresh result)
    bool CastStatic(const scene::Vec3& from, const scene::Vec3& to, RayHit* hit, float limit = 1.0f) const;
    // The world's ray cast (hkWorld broad phase + the collidables' castRay): level and enabled bodies; `ignore` a body
    // the query leaves out (the vehicle's own chassis: RaycastVehicle's phantom has hkRemoveMyselfFilter)
    // hkRayCastCallback::castPrimitive 0x3807f0 has no filter: every collidable with a shape answers, so the cast
    // also meets the solvers' bodies (CRagdoll::CastSolvers) and the character boxes
    bool CastWorld(const scene::Vec3& from, const scene::Vec3& to, RayHit* hit, int ignore = -1) const;
    // What CastWorld can meet inside a box besides the level's mesh, for many short segments there: a cloud's particles.
    struct Nearby {
        scene::Vec3 lo, hi;
        std::array<uint16_t, 32> bodies;
        unsigned count = 0;
        bool known = false, others = false;  // others: a character box or a solver

        bool Holds(const scene::Vec3& p) const {
            return p.x >= lo.x && p.y >= lo.y && p.z >= lo.z && p.x <= hi.x && p.y <= hi.y && p.z <= hi.z;
        }
    };
    void Gather(const scene::Vec3& lo, const scene::Vec3& hi, Nearby* near) const;
    bool CastWorld(const scene::Vec3& from, const scene::Vec3& to, RayHit* hit, int ignore, const Nearby* near) const;
    // one body's primitives at `world` (CastBody's test); a nearer hit than `best` replaces it
    static bool CastHull(const std::vector<BodyHull::Primitive>& primitives, const scene::Mat4& world,
                         const scene::Vec3& from, const scene::Vec3& to, RayHit* best);
    // hkLineSegmentShape::castRay 0x37f2a8: the segment a-b (body space) rounded by `radius`; a start inside: no hit
    static bool CastSegment(const scene::Vec3& a, const scene::Vec3& b, float radius, const scene::Mat4& world,
                            const scene::Vec3& from, const scene::Vec3& to, RayHit* best);
    struct Contact {
        scene::Vec3 normal{};   // unit direction away from the surface
        float fraction = 1;     // first contact along the segment
        float depth = 0;        // initial penetration, zero for a future impact
    };
    bool SweepStatic(const scene::Vec3& from, const scene::Vec3& to, float radius, Contact* hit) const;
    // The thrown projectile's hkCharacterPhantom (CProjectile::Update 0x193a00: a 0.06 sphere whose updateCollisions
    // meets every collidable of the collision environment): the enabled bodies with primitives (fixed descriptor
    // parts, key-framed and pinned vehicle chassis) that a body of `filter` touches, along the step; the box faces
    // and convex planes pushed out by the radius (their edges and corners are not rounded)
    bool SweepBodies(const scene::Vec3& from, const scene::Vec3& to, float radius, uint32_t filter) const;
    struct BodyContact {
        scene::Vec3 offset;   // from the centre of mass in world axes
        scene::Vec3 normal;
        float separation;     // negative on initial overlap
        int body = -1;        // SweepFixedBodies: the Bodies() index met
        scene::Vec3 velocity{};  // the surface's velocity at the contact (a key-framed body's; 0 for the others)
    };
    // What lies around a solver during one of its steps, found once for all its parts and vertices: copies of the
    // level triangles that touch a box, in the order the box queries visit them, and the ghost walls and fixed bodies
    // that a sphere can reach.
    struct Surroundings {
        struct Triangle {
            scene::Vec3 a, b, c, face;
        };
        std::vector<Triangle> triangles;
        std::vector<float> boxes;  // of every four triangles the least x, y, z and the greatest x, y, z
        std::vector<uint32_t> walls, bodies;
        bool mesh = false;  // false: too many triangles
        // Those that touch a smaller box, in the same order
        struct Near {
            const Triangle* triangles[64];
            unsigned count = 0;
            bool known = false;  // false: too many, the queries search the level themselves
            bool Nothing() const { return known && count == 0; }
            // `to`, or a point on the way there from `from` if a triangle is in between: in front of the first one
            scene::Vec3 Reach(const scene::Vec3& from, const scene::Vec3& to) const;
        };
        void Find(const scene::Vec3& lo, const scene::Vec3& hi, Near* near) const;
    };
    void GatherMesh(const scene::Vec3& lo, const scene::Vec3& hi, Surroundings* out) const;
    // the sphere holds every part on its way through the step (CRagdoll::Step)
    void GatherObstacles(const scene::Vec3& centre, float radius, float dt, Surroundings* out) const;
    // Test the transformed hull vertices against the rounded level surface.
    // `near` (here and below): the level's triangles at every place the query can test, found before.
    bool OverlapsBody(const BodyHull& hull, const scene::Mat4& world, float extraMargin = 0,
                      const Surroundings::Near* near = nullptr) const;
    // A vertex that has gone through the surface between two poses: in front of a triangle, or in its rounding, at
    // `from` and behind it at `to`. Such a body need not overlap anything at `to`. False when there is none, otherwise
    // the deepest one's triangle and how far the body has to go back along its face to lie in the rounding again.
    // (The level's triangles face the side people walk on. The way out from behind stays open.)
    bool PassesSurface(const BodyHull& hull, const scene::Mat4& from, const scene::Mat4& to,
                       const Surroundings::Near& near, scene::Vec3* face, float* depth) const;
    // Append contacts for one primitive over a step. Linear velocity is at the centre of mass.
    // `limb` (here and below): where a jointed body is held, which its joints can press through a surface or over an
    // edge. With `near`, a vertex behind a surface in front of which the limb is held goes back up when the surface
    // lies over it. If not, the limb hangs over an edge and rests where it crosses it.
    void SweepBody(const BodyHull& hull, const scene::Mat4& world, scene::Vec3 localCentre, scene::Vec3 linear,
                   scene::Vec3 angular, float dt, std::vector<BodyContact>& contacts,
                   const Surroundings::Near* near = nullptr, const scene::Vec3* limb = nullptr) const;
    // Visit level triangles in BVH leaves overlapping the query box. A false return ends the query.
    void VisitStaticTriangles(const scene::Vec3& lo, const scene::Vec3& hi,
        const std::function<bool(const scene::Vec3&, const scene::Vec3&, const scene::Vec3&)>& visit) const;
    // CreateKeyFramedCharacterBox 0x185cd0 with its last argument true (CSoldier::Update's call): an axis-aligned
    // hkBoxShape of half extents (radius, |head - feet| / 2.2, radius) centred between the two points, a key-framed
    // rigid body (motion type 4, mass 1, friction 0.001, restitution 0) in the character boxes' collision group
    // (+0xbc << 16 | 3: they never touch each other, nor layer 0's ragdolls, dropped weapons, grenades and plain
    // props; see IsCollisionEnabled).
    // Returns its handle (CSoldier +0x218).
    int CreateKeyFramedCharacterBox(float radius, const scene::Vec3& head, const scene::Vec3& feet);
    // the body's setPosition (vtable 0x8c): its centre moves, its size stays
    void SetCharacterBoxPosition(int box, const scene::Vec3& centre);
    // RemoveEntity 0x186828 (from CSoldier::Update)
    void RemoveCharacterBox(int box);
    // Append the contacts of one primitive's vertices with the character boxes over a step (as SweepBody does for
    // the level): an inside vertex is pushed out of the nearest face, an outside one meets the face it enters.
    void SweepCharacterBoxes(const BodyHull& hull, const scene::Mat4& world, scene::Vec3 localCentre,
                             scene::Vec3 linear, scene::Vec3 angular, float dt,
                             std::vector<BodyContact>& contacts) const;
    static constexpr float kCharacterBoxFriction = .001f;

    // AddGhostWall 0x185048 (from CAICellmap::BlockEdge 0x2864f8, edge ends a, b and the blocking point `key`): a
    // CGhostWallShape (an hkBoxShape of half extents (0.1, 4, |b - a| / 2 + 0.1), user data 0xb000) on a fixed
    // rigid body (mass 1, friction 0.5, restitution 0.4) whose rows are (-dz, 0, dx) / |..|, (0, 1, 0) and their
    // cross product, centred 3.5 above the edge's midpoint; collision filter +0xb8 << 16 | 2 (layer 2: touches every
    // layer but 5; never the bodies of its own group +0xb8: the other ghost walls, CProjectile::CreateMySphere's
    // grenades and the descriptor bodies CreateHKFromDescriptor puts there, see CollidesWithGhostWalls). The list
    // (+0x80 count, +0x88 head, +0x84 tail) keeps {body, key}; the shape's castRay 0x48cee8 answers nothing while
    // CGhostWallShape::g_bSkipCastRay (0x70e069, 1 in the ELF and never written) is set, so rays pass through.
    struct GhostWall {
        scene::Vec3 centre, half, key;
        scene::Vec3 axes[3];  // the body's rows (world directions of the box's x, y, z)
    };
    void AddGhostWall(const scene::Vec3& a, const scene::Vec3& b, const scene::Vec3& key);
    // RemoveGhostWall 0x185790: the first wall (from the head) whose key is within 0.0001 of `key` on every axis
    void RemoveGhostWall(const scene::Vec3& key);
    const std::vector<GhostWall>& GhostWalls() const { return m_ghostWalls; }
    static constexpr float kGhostWallFriction = .5f;
    // CreateHKFromDescriptor 0x187888's filter for a non-ragdoll body of this mass: a fractional part in (0.152,
    // 0.154) puts it in the ghost walls' group (+0xb8 << 16, layer 0: it passes through them); in (0.122, 0.124) its
    // own new group on layer 6, otherwise 0 (layer 0): both touch them.
    static bool CollidesWithGhostWalls(float mass);

    // Setup 0x184110's hkGroupFilter (+0x24). A collidable's filter info is group << 16 | layer. Two bodies of
    // one non-zero group never touch (hkGroupFilter::isCollisionEnabled 0x350ae8); otherwise the layer table
    // decides: every pair of layers 0..7 touches but (1,1), (2,5), (3,0), (4,0), (4,1), (4,3), (7,3), (7,1),
    // (7,0) and (7,5) (enableCollisionsUsingBitfield(0xff, 0xff) undoes the first round's three pairs). Setup takes
    // the groups from the filter's counter (+8) in this order: +0xb4 ragdolls and their dropped weapons, +0xb8 the
    // ghost walls (and grenades), +0xbc the soldiers' key-framed boxes, +0xc0 vehicles, +0xc4 door pushing boxes,
    // +0xc8, +0xcc destroyed props; a later new group (CProp::InitInstance for WLDProp +0x59, CreateHKFromDescriptor
    // for the 0.123 mass tag) counts on from there.
    enum CollisionGroup : uint32_t {
        kRagdollGroup = 1, kGhostWallGroup, kCharacterBoxGroup, kVehicleGroup, kDoorBoxGroup, kSpareGroup,
        kDestroyedGroup
    };
    static constexpr uint32_t Filter(uint32_t group, uint32_t layer) { return group << 16 | layer; }
    static constexpr uint32_t kLevelFilter = 0xffff0000u;  // the level mesh's body (Setup)
    static constexpr uint32_t kGhostWallFilter = uint32_t(kGhostWallGroup) << 16 | 2;
    static constexpr uint32_t kCharacterBoxFilter = uint32_t(kCharacterBoxGroup) << 16 | 3;
    static bool IsCollisionEnabled(uint32_t a, uint32_t b);
    // hkGroupFilter +8 += 1
    uint32_t NewCollisionGroup() { return ++m_lastGroup; }
    // CreateHKFromDescriptor 0x187888's filter for a body of the group argument `group` and this mass (1 / its
    // inverse mass): group << 16 | 1 for a group, else by the mass's fractional part: (0.152, 0.154) the ghost
    // walls' group (layer 0), (0.122, 0.124) a new group on layer 6, otherwise 0
    uint32_t DescriptorFilter(int group, float mass);
    // The ghost walls' contacts with one primitive over a step (as SweepCharacterBoxes does for the soldiers' boxes).
    void SweepGhostWalls(const BodyHull& hull, const scene::Mat4& world, scene::Vec3 localCentre, scene::Vec3 linear,
                         scene::Vec3 angular, float dt, std::vector<BodyContact>& contacts,
                         const Surroundings* around = nullptr, const scene::Vec3* limb = nullptr) const;
    // The fixed descriptor bodies (CreateHKFromDescriptor with mass 0: the props' static parts, outside the level
    // mesh) and the key-framed bodies (vehicles) whose filters let a body of `filter` touch them, as SweepGhostWalls
    // does for the walls: a vertex meets a box's face, a sphere's surface or the shallowest plane of a convex piece
    // (its 0.05 radius outside). A key-framed body's own motion counts in the vertex's step (relative), and the
    // contact carries the body's velocity at the vertex.
    void SweepFixedBodies(const BodyHull& hull, const scene::Mat4& world, scene::Vec3 localCentre, scene::Vec3 linear,
                          scene::Vec3 angular, float dt, uint32_t filter, std::vector<BodyContact>& contacts,
                          const Surroundings* around = nullptr, const scene::Vec3* limb = nullptr) const;
    // The vehicles' chassis bodies (CFSWTechnicalVehicle 0x1424f0, CFSWHavokTank 0x140460, CFSWHavokTruck,
    // CFSWHavokTrain 0x144910): a list shape of two translated boxes (or the descriptor body CreateHKFromObject made
    // for the vehicle), a rigid body at the vehicle's world matrix in the vehicles' group on layer 5 (+0xc0 << 16 | 5:
    // layer 0's ragdolls, dropped weapons and grenades touch it, the ghost walls and destroyed props do not), friction
    // 0.8, restitution 0.4. The stream playback key-frames it (CFSWRaycastVehicle::Playback 0x13eef0 setKeyframed(1),
    // applyHardKeyFrame each stream frame); CVehicle::DeActivate 0x126ff0 removes it from the world, Activate adds it.
    int AddKeyframedBody(int node, const scene::Mat4& world, std::vector<BodyHull::Primitive> primitives,
                         uint32_t filter);
    // CreatePropBox 0x1859f0: a fixed box (half extents `half`) at `world`'s translation, unrotated, user data 0x4000,
    // friction 0.001, collision filter 0; a script removes it with RemoveEntity 0x18f980 (DisableBody here)
    int CreatePropBox(const scene::Vec3& half, const scene::Mat4& world);
    int RecreateHKFromDescIndex(ZeroWorld& world, int node, int descriptor);
    int BindVehicleMaster(ZeroWorld& world, int root, int first);
    // An existing body (a vehicle's descriptor body) becomes key-framed with this filter.
    void MakeKeyframed(int index, uint32_t filter);
    // The owner moved a key-framed body: its new matrix, its velocities from the old one over `dt` (none for dt 0)
    void MoveKeyframedBody(int index, const scene::Mat4& world, float dt, bool enabled);
    void SetSolverOwned(int index, bool owned);
    static constexpr float kVehicleFriction = .8f, kVehicleRestitution = .4f;
    // CreateHKFromDescriptor's friction and restitution of a descriptor body
    static constexpr float kDescriptorFriction = .3f, kDescriptorRestitution = .3f;
    // CProp::TakeHit 0x134f90 / CGameObject::TakeHitInternal 0x305e10: a destroyed prop's first body (+0xfc[0]) gets
    // the destroyed props' filter (+0xcc << 16 | 7) and updateCollisionFilter
    void SetBodyFilter(int index, uint32_t filter);
    // UpdateDeathShapes 0x18e1b0 starts each call with one fresh hkRayResults (fraction 1) and reuses it for every ray
    // of every ragdoll; the port's ragdolls run the rays in their own update, so the frame's result lives here
    // (AdvanceWorld starts it again).
    float& DeathShapeFraction() { return m_deathShapeFraction; }
    // whether a point lies behind a level triangle's plane
    bool Behind(int triangle, const scene::Vec3& p) const {
        return scene::Dot(p - m_verts[m_tris[size_t(triangle)].v[0]], m_faces[size_t(triangle)]) < 0;
    }
    uint16_t Material(int triangle) const;  // +0x2c table, the u16 at +6
    // the friction of what a ray hit (the collidable's material +0x38): the level body's 0.8 (Setup), a vehicle's 0.8,
    // a prop box's 0.001, a descriptor body's 0.3
    float Friction(const RayHit& hit) const;
    void ResolveObjectTable(const LevelCollision& collision, const ZeroWorld& world, int root);
    int GetOrderedObject(uint32_t material) const;
    size_t TriangleCount() const { return m_tris.size(); }
    // Whether a place is far below everything the level's mesh has.
    bool FarBelow(const scene::Vec3& at) const { return !m_nodes.empty() && at.y < m_nodes.front().lo.y - 50; }

private:
    // AddShapeObjectToLut 0x187708: the body's object goes to the next table slot; its index into the user data
    void AddShapeObjectToLut(Body& b);
    struct Node {
        scene::Vec3 lo, hi;
        int left = -1, right = -1;  // children (inner node), or -1 and the place in m_leaves
        int first = 0, count = 0;   // leaf: m_order[first .. first + count)
    };
    // A leaf's triangles side by side, for a look at all of them at once (LeafRay)
    struct Leaf {
        float v[36];  // of all four x, y and z of the first corner, then of the two edges from it
        float reach;  // no edge is longer
        int node, first, count;
    };
    std::vector<Leaf> m_leaves;  // in the order of m_order
    void BuildLeaves();
    int Build(int first, int count, int depth);
    // The tree's leaves over a grid in x and z, for queries that fit in one cell (shell cases, wheels, the bodies'
    // sweeps). A cell lists every leaf whose box comes within kGridMargin of it, in m_order position order: the
    // order the box queries visit the leaves (CastStatic visits them backwards). A leaf passes a query's test only
    // if its ancestors' boxes, which contain its own, pass too, so testing the listed leaves alone in that order
    // gives the tree's answers; a leaf the cell does not list is too far from the query to pass.
    struct LeafGrid {
        float x0 = 0, z0 = 0, inverseCell = 0;
        int nx = 0, nz = 0;
        std::vector<int> start, leaves;  // (every cell's list filled up to a multiple of four)
        std::vector<float> boxes;        // of every four leaves the least x, y, z and the greatest x, y, z
    } m_grid;
    void BuildGrid();
    // The tree once more with up to four subtrees in a node, in their order. A query asks for four boxes at once and
    // comes to the same leaves in the same order.
    struct Wide {
        float boxes[24];  // the least x, y, z of the four and their greatest
        int next[4];      // a Wide, or ~ a leaf in m_leaves
    };
    std::vector<Wide> m_wide;
    int Widen(int node);
    struct GridCell {
        const int* leaves = nullptr;
        const float* boxes = nullptr;
        int count = 0;
    };
    // The cell holding the box lo..hi with the margin, or none (outside the grid or across cells: use the tree)
    GridCell CellOf(const scene::Vec3& lo, const scene::Vec3& hi) const;
    template<class Visitor> void VisitLeaves(const scene::Vec3& lo, const scene::Vec3& hi, Visitor visit) const;
    struct RayMemory;
    // Whether a short step lo..hi has no triangle about it
    bool InTheAir(const scene::Vec3& lo, const scene::Vec3& hi, RayMemory* memory) const;
    bool EmptyCube(const scene::Vec3& centre, float half) const;
    bool HitTriangle(int t, const scene::Vec3& from, const scene::Vec3& d, RayHit* best) const;
    static bool HitTriangle(const scene::Vec3& a, const scene::Vec3& b, const scene::Vec3& c, int index,
                            const scene::Vec3& from, const scene::Vec3& d, RayHit* best);

    bool CastBody(const Body& b, const scene::Vec3& from, const scene::Vec3& to, RayHit* best) const;
    const std::vector<LevelHavokBody>* m_bodyDescs = nullptr;
    const std::vector<LevelHavokShape>* m_shapeDescs = nullptr;
    int AddBody(ZeroWorld& w, int node, int descriptor, int group);
    struct DeferredBody { int node, descriptor, group = -1, slot = -1; };
    uint32_t m_lastGroup = kDestroyedGroup;
    std::vector<int> m_objectNodes;
    uint32_t m_objectTableNext = 0;  // +0xac
    std::vector<DeferredBody> m_deferred;
    std::vector<Body> m_bodies;
    // Parallel to m_bodies. Publish with the pose so ray workers only read it.
    struct RayBound {
        scene::Vec3 centre;
        float reach = 0;  // zero when a primitive has no enclosing sphere
    };
    std::vector<RayBound> m_rayBounds;
    PlanBoxes m_plan;  // around them, with the way of a moving body in a step
    int AppendBody(Body&& body);
    void UpdateRayBound(size_t index);
    struct CharacterBox {
        scene::Vec3 centre, half;
        bool used = false;
    };
    std::vector<CharacterBox> m_characterBoxes;
    std::vector<GhostWall> m_ghostWalls;
    float m_deathShapeFraction = 1;
    bool m_world = false;
    float m_accumulated = 0;     // +0xc
    float m_fixedStep = .02f;    // +0x10
    int m_steps = 0;
    std::vector<scene::Vec3> m_verts;
    std::vector<LevelCollision::Triangle> m_tris;
    std::vector<scene::Vec3> m_faces;  // each triangle's unit normal as SweepStatic computes it
    std::vector<int> m_order;
    std::vector<Node> m_nodes;
    uint64_t m_meshId = 0;  // identity of the immutable level mesh, shared by copies
};

namespace CHavokUtils {
// 0x18fac0
bool CastRay(const scene::Vec3& from, const scene::Vec3& to, uint32_t* material, scene::Vec3* hit,
             scene::Vec3* normal, float* fraction, int flags, int* body = nullptr, bool* object = nullptr,
             const CHavokManager::Nearby* near = nullptr);
}  // namespace CHavokUtils

// CFSWCollisionListener (CHavokManager's contact listener). A shape's user data (CreateHKFromDescriptor /
// AddShapeObjectToLut, CreateMySphere 0x1000, ghost walls and destroyed objects 0xb000, CreatePropBox 0x4000) points
// to {material << 12 | ..., the time until it may sound again (-0.1 at creation)}.
namespace CFSWCollisionListener {
// DAT_004fd658: the cue of a material pair (16 x 16, [larger][smaller]; the level's triangles count as 0)
uint32_t SurfaceCue(int a, int b);
// contactPointAddedCallback 0x190e18 for a body against the level mesh (hkTriangleShape, type 7): nothing under
// 1 m/s of projected speed, for a body without user data (material < 0) or one that sounded less than 0.4 s ago
// (`cooldown` > 0); else 0.4 s, and CEffectsManager::HavokCollisionHit(SurfaceCue(material, 0), point, velocity,
// the body's mass (1 / its inverse mass))
void ContactPointAdded(int material, float& cooldown, float mass, float velocity, const scene::Vec3& point);
// the same callback for two bodies (neither a triangle): both need user data (material >= 0) and neither may have
// sounded less than 0.4 s ago; then both wait 0.4 s and HavokCollisionHit gets SurfaceCue(material A, material B)
// and the sum of both masses
void ContactPointAdded(int materialA, float& cooldownA, int materialB, float& cooldownB, float mass, float velocity,
                       const scene::Vec3& point);
// CHavokManager::Update 0x18a450's last loop: a shape that sounded counts its time down by the update's step
inline void Cooldown(float& cooldown, float dt) {
    if (0.0f <= cooldown) cooldown -= dt;
}
}  // namespace CFSWCollisionListener

namespace CPhysicsManager {
// SetTimeScale 0x1a1b88 / the scale CPhysicsManager::Update 0x1a1bf8 multiplies its step by (gp-0x7a14, 1.0 in the
// ELF's .sdata; the cinematics and CRulesManager::Pause change it)
void SetTimeScale(float s);
float TimeScale();
// CParticleManager::TraceLine 0x2a8040, independent of scene geometry.
bool TraceParticles(const scene::Vec3& from, const scene::Vec3& to, scene::Vec3* hit = nullptr,
                    scene::Vec3* normal = nullptr);
// 0x1a20a0 (`particles`: CParticleManager::TraceLine as well)
bool TraceLine(const scene::Vec3& from, const scene::Vec3& to, scene::Vec3* hit, scene::Vec3* normal, bool particles,
               bool extra);
// 0x1a21a0
bool TraceLine(const scene::Vec3& from, const scene::Vec3& to, scene::Vec3* hit, scene::Vec3* normal, float* fraction);
// 0x1a1fb8
bool TraceLineNoDyn(const scene::Vec3& from, const scene::Vec3& to, scene::Vec3* hit, scene::Vec3* normal,
                    bool particles);
// CharactersTraceLine 0x1a1c88: CPhysicalCharacter::TraceLine on every character of the physical world (CPhysicalWorld
// +0x20, the first added first) whose AI actor is shown (+0x64 bit 1), not invincible (+0x209) and not in body state
// 6; the nearest by fraction wins (strictly nearer: the first of equals). Nothing for a segment under 0.01 long
// (squared 0.0001). Returns the human; `hit` its point on the segment, `fraction` that point's distance from `from`
// over the segment's length, `bodyPart` the TBodyPart of the last collision bone any TraceLine matched (as the
// original: the bone pointer is not reset per character), `bone` the matched bone's first object at the time of the
// best hit.
CHuman* CharactersTraceLine(const scene::Vec3& from, const scene::Vec3& to, scene::Vec3& hit, float& fraction,
                            int& bodyPart, int* bone = nullptr);
// the TBodyPart of a collision bone's name (CharactersTraceLine's switch): head 0, torso 1, upLeftArm 2, lwLeftArm 3,
// upRightArm 4, lwRightArm 5, leftThigh 6, leftCalf 7, rightThigh 8, rightCalf 9; anything else (Bound) 1
int BodyPartOfBone(uint32_t name);
}  // namespace CPhysicsManager

// ZeroPointRayDistance 0x423298: the point of the segment a..b nearest p (the projection clamped to the ends)
scene::Vec3 ZeroPointRayDistance(const scene::Vec3& p, const scene::Vec3& a, const scene::Vec3& b);
// ZeroRayRayDistance 0x423478: the nearest points of the segments a0..a1 (onA) and b0..b1 (onB); near-parallel
// segments (|det| < 0.0001) take a0 and its nearest point on b; an end clamped on both sides keeps the pair of the
// two end-to-segment projections that is closer
void ZeroRayRayDistance(const scene::Vec3& a0, const scene::Vec3& a1, const scene::Vec3& b0, const scene::Vec3& b1,
                        scene::Vec3& onA, scene::Vec3& onB);

}  // namespace fsw::game
