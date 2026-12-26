#pragma once
#include <optional>
#include <vector>
#include "game/physics.h"

namespace fsw::game {
class ZeroWorld;
class CHuman;

// Every solver in existence, so that bodies of different solvers can meet (the original's one hkWorld). Copies and
// moves register the new object; assignment keeps an object's own entry.
class SolverRegistry {
protected:
    SolverRegistry();
    SolverRegistry(const SolverRegistry&);
    SolverRegistry(SolverRegistry&&) noexcept;
    SolverRegistry& operator=(const SolverRegistry&) { Disconnect(); activeStale = true; return *this; }
    SolverRegistry& operator=(SolverRegistry&&) noexcept { Disconnect(); activeStale = true; return *this; }
    ~SolverRegistry();
    void Disconnect();
    void RefreshContacts();
    bool Touches(SolverRegistry* solver) const;
    std::vector<SolverRegistry*> neighbours, outgoing;
    bool integrated = false;
    static const std::vector<SolverRegistry*>& All();
    // The solvers with bodies (CRagdoll::RebuildActive), in All()'s order. While a solver may have been made,
    // copied, assigned or given bodies since the last rebuild, the list is stale and the passes use All().
    static inline bool activeStale = true;
    static inline std::vector<SolverRegistry*> active;
    static const std::vector<SolverRegistry*>& Active() { return activeStale ? All() : active; }
    // Beside `active`: the spheres of the solvers at rest (CRagdoll::NoteBounds), so that a moving one need not look
    // at each of them. A negative radius: look at the solver itself.
    struct Resting {
        scene::Vec3 centre;
        float radius = -1;
    };
    static inline std::vector<Resting> resting;
    static inline PlanBoxes castPlan;  // and all of their cast bounds
    size_t place = 0;  // in `active`
};

class CRagdoll : private SolverRegistry {
public:
    struct Part {
        int node = -1;
        std::optional<float> carryAngle;  // lower limb hinge
        scene::Mat4 bodyToBone, boneToBody;
        scene::Vec3 inverseInertia, localCentre;
        float mass = 0, friction = 0, linearDamping = 0, angularDamping = 0, restitution = 0;
        // the body's shape user data (CFSWCollisionListener): its material (-1: none), the impact sound's wait
        int material = -1;
        float cooldown = -0.1f;
        // the body's collision filter lets it touch the ghost walls (CHavokManager::CollidesWithGhostWalls; ragdoll
        // bodies are layer 0 of group +0xb4, a dropped weapon in its ragdoll's group, grenades in the walls' own group)
        bool ghostWalls = true;
        // its collidable's filter info (CHavokManager::IsCollisionEnabled): which bodies of other solvers, the
        // level and the soldiers' boxes it touches
        uint32_t filter = 0;
    private:
        friend class CRagdoll;
        scene::Vec3 boundCentre{};
        float boundRadius = -1;
    };
    // A free primitive uses the same solver with no joints.
    bool LoadCompound(const CHavokManager::Body& body, float massTotal, const std::vector<LevelHavokShape>& shapes);
    bool LoadChassis(const LevelData& data, const std::vector<CHavokManager::Body>& bodies, size_t first,
                     std::vector<int>& slots);
    void SetPinned() { pin = motion.front().world; }
    void UnPin() { pin.reset(); }
    bool Pinned() const { return pin.has_value(); }  // CProp +0xa0 bit 7 (SetPinned 0x187068 / UnPin 0x187600)
    void LoadProjectile(scene::Vec3 origin, scene::Vec3 velocity);
    // The bodies the world's ray casts meet besides CHavokManager's (hkRayCastCallback has no filter): a soldier's
    // ragdoll, a dropped weapon, a grenade's sphere, the planecrash engine. Off for the solvers that drive a body
    // CHavokManager already holds (a vehicle's chassis, released descriptor pieces). The grenade is an
    // hkLineSegmentShape (`segment`).
    bool worldCast = false, segment = false;
    // CastWorld's pass over the solvers in the world (activated: one motion per part): the nearest hit replaces
    // `best` (object set, user data = the part's material << 12)
    static bool CastSolvers(const scene::Vec3& from, const scene::Vec3& to, CHavokManager::RayHit* best);
    // whether it has anything to look at for a segment inside a box
    static bool CastsNear(const scene::Vec3& lo, const scene::Vec3& hi);
    // On the simulation thread: list the solvers with bodies (the passes over all solvers skip the others)
    static void RebuildActive();
    static void RefreshActive() { if (activeStale) RebuildActive(); }
    void PlaceBody(const CHavokManager& level);
    bool ForcePosition(const scene::Mat4& pose);
    bool LoadBody(const LevelHavokShape& shape, float mass, const scene::Mat4& pose);
    // Bind the descriptor frame to the animation set's rest pose, independent of the current clip.
    bool LoadSetup(const CHuman& human, const LevelData& level);
    std::vector<Part> parts;  // LevelRagdoll body order
    struct Motion {
        scene::Mat4 world;
        scene::Vec3 linear, angular;
        // Apply after sweep restart, before solving joint and contact impulses.
        void ApplyForces(const Part& part, float dt);
        // Advance from the world velocities after the last constraint pass.
        void Integrate(const Part& part, float dt);
        // Before changing velocities, shorten an overlapping sweep. A limb (a body with joints) that went through a
        // surface is set back onto it, with `near`. Returns the retained fraction.
        float RestartSweep(const Part& part, const scene::Mat4& start, float dt,
                           const CHavokManager& level, const BodyHull& hull, float clearance,
                           const CHavokManager::Surroundings::Near* near = nullptr, bool limb = false);
    };

private:
    struct PointResponse {
        PointResponse(const Part& part, const Motion& m, scene::Vec3 worldOffset);
        float inverseMass;
        scene::Vec3 offset, spin[3];
        scene::Vec3 Response(scene::Vec3 impulse) const;
        scene::Vec3 Velocity(const Motion& m) const;
        void Apply(Motion& m, scene::Vec3 impulse) const;
    };

public:
    // One static level contact from SweepBody (or a key-framed body's, moving at the hit's velocity). Keep between
    // passes of the same step.
    class Contact {
    public:
        Contact(const Part& part, const Motion& m, const CHavokManager::BodyContact& hit,
                float dt, float correction);
        void Solve(Motion& m);
        // For the passes after the step: keep the surfaces apart, no longer part an overlap.
        void Relax() { target = std::min(target, 0.f); }
        bool SupportsWeight() const { return normal.y > 0 && normalImpulse > 0; }

    private:
        PointResponse point;
        // the surface's velocity (a key-framed body's at the contact): the targets are relative to it
        scene::Vec3 normal, frictionImpulse, u, v, surface;
        float invUU = 0, invUV = 0, invVV = 0;
        float target = 0, friction = 0, normalMass = 0, tangentMass = 0, normalImpulse = 0;
    };
    // World-space response at a joint, rebuilt once per step and reused across solver iterations.
    class Pivot {
    public:
        Pivot(const Part& a, const Motion& ma, scene::Vec3 localA,
              const Part& b, const Motion& mb, scene::Vec3 localB, float correctionRate);
        void Solve(Motion& ma, Motion& mb) const;
        void Relax() { target = {}; }

    private:
        PointResponse first, second;
        scene::Vec3 target, inverse[3];
    };
    // Rebuild at the start of a step. Keep the accumulated impulses between passes.
    // A contact between bodies of two solvers. Both bodies take the impulses; the other solver is woken when it
    // is pushed.
    class PairContact {
    public:
        PairContact(const Part& a, const Motion& ma, scene::Vec3 offsetA, const Part& b, const Motion& mb,
                    scene::Vec3 offsetB, scene::Vec3 normal, float separation, float dt, float correction);
        void Solve(Motion& ma, Motion& mb);
        void Relax() { target = std::min(target, 0.f); }
        float NormalImpulse() const { return normalImpulse; }

    private:
        PointResponse first, second;
        scene::Vec3 normal, frictionImpulse;
        float target = 0, friction = 0, normalMass = 0, tangentMass = 0, normalImpulse = 0;
    };

    class AngularLimits {
    public:
        AngularLimits(const LevelRagdoll::Joint& joint, const Part& a, const Motion& ma,
                      const Part& b, const Motion& mb, float dt, float correction);
        void Solve(Motion& ma, Motion& mb, float relaxation = 1);
        void Relax();

    private:
        struct Limit {
            scene::Vec3 axis, spinA, spinB;
            float low = 0, high = 0, response = 0, impulse = 0;
        };
        Limit limits[3];
    };
    // Implicit angular spring. Target is A's orientation in B's frame.
    // Build once per step, retaining each axis's torque budget across passes.
    class AngularDrive {
    public:
        AngularDrive(const scene::Mat4& target, const Part& a, const Motion& ma,
                     const Part& b, const Motion& mb, float dt,
                     float stiffness, float damping, float maxTorque);
        AngularDrive(const LevelRagdoll::Joint& hinge, float target, const Part& a, const Motion& ma,
                     const Part& b, const Motion& mb, float dt, float stiffness, float damping);
        // Convert spring gains from torque to angular acceleration.
        void ScaleByInertia();
        void Solve(Motion& ma, Motion& mb);

    private:
        struct Row {
            scene::Vec3 axis, spinA, spinB;
            float bias = 0, scale = 0, impulse = 0, invResponse = 1;
        };
        Row rows[3];
        float drag = 0, limit = 0;
    };
    // Havok's deactivation for the solver's bodies as one simulation island. hkRigidBodyCinfo +0x88 is 1
    // (CHavokManager::CreateBox 0x184c20), so every body gets an hkSpatialRigidBodyDeactivator (ctor 0x355a38).
    // hkSimulationIsland::shouldDeactivate 0x365218 runs its high-frequency test every 0.2 s and its
    // low-frequency test every 10 s (hkWorld +0x30 / +0x34).
    class RestTracker {
    public:
        // True when the island deactivates this step; the velocities are then cleared.
        bool Update(std::vector<Motion>& bodies, const std::vector<Part>& parts, const std::vector<BodyHull>& hulls,
                    float dt);
        // New bodies in a new island: references far away, timers and count zero. Waking an island keeps them.
        void Reset();

    private:
        friend class CRagdoll;
        bool Sample(const std::vector<Motion>& motion, const std::vector<Part>& parts,
                    const std::vector<BodyHull>& hulls, bool high);
        bool Advance(float dt, const std::vector<Motion>& motion, const std::vector<Part>& parts,
                     const std::vector<BodyHull>& hulls, const std::vector<CRagdoll*>* island);
        struct Deactivator {
            scene::Vec3 highPosition, lowPosition;
            float highRotation[4], lowRotation[4];
            float radiusSqrd = -1;
        };
        std::vector<Deactivator> bodies;
        float highTime = 0, lowTime = 0;
        int highCount = 0;
    };
    // Return control to animation while retaining the skeleton binding.
    void Deactivate();
    // Whether SetBonesToRB with this origin would find the bones as it left them (NoteBones): neither the bodies nor
    // a bone or one of its parents have moved since.
    bool BonesInPlace(ZeroWorld& world, const scene::Vec3& rootAt) const;
    void NoteBones(ZeroWorld& world, const scene::Vec3& rootAt);
    // Step: the impulses of the contacts with other solvers' bodies go to both
    // A one-way pair (`fixed`): the other body is a fixed body at `fixedMotion` (a synced solver as a cosmetic body
    // sees it, or a cosmetic body's synced pose as a synced solver sees it); it takes no impulse and joins no island.
    struct Pair {
        size_t part;
        CRagdoll* other;
        size_t otherPart;
        PairContact contact;
        bool fixed = false;
        Motion fixedMotion{};
    };
    std::vector<Pair> PairContacts(float dt, float correction);
    void Step(const CHavokManager& level, float dt = .02f);
    static float StepTime(float scaledDt);
    // How many StepTime steps the world takes this frame (CHavokManager::WorldSteps; one at the time scale 0.1).
    static int Steps();
    // One step as long as the tick for every falling man instead of the world's steps: what this platform wants in a
    // mission of its own (the Vita's fsw.ini [vita] long_falls). Where a body comes to rest is part of the mission, so
    // the mission's recording decides (CReplayManager::LongFalls), and two machines in one game never use it.
    static inline bool longFalls = false;
    static scene::Mat4 CarryOrientation(const LevelRagdoll::Joint::End& a, const scene::Mat4& target);
    void SetCarryPose();
    // A cosmetic body's readiness is the synced one: its carry pose published (SyncedPose below)
    bool CarryReady() const { return cosmetic ? carry != Carry::Off && syncedCarry : carry == Carry::Ready; }
    bool Sleeping() const { return sleeping; }
    void SetRBToBones(ZeroWorld& world);
    // `rootAt`: the human origin there (no rotation) instead of the lower legs' midpoint
    bool SetBonesToRB(ZeroWorld& world, scene::Vec3* pelvis = nullptr, const scene::Vec3* rootAt = nullptr) const;

    // ---- Casualty ragdolls outside the synced simulation (the port's own rule, owner 2026-12-17; not the original's)
    // A soldier's / civilian's ragdoll (LoadSetup) is cosmetic while it is in flight: the gameplay ray casts
    // (CastSolvers), the other solvers' contacts and the soldier's synced position never see its moving bodies, so
    // its step may differ per platform and per machine (cheaper steps, helper threads) without moving the game.
    // When the body comes to rest (its island sleeps) or its carry pose is ready, the machine with the authority
    // publishes that pose (single player and split screen: this machine, at once; online co-op: the host, through a
    // lockstep order every peer applies on the same turn). From then on the synced pose blocks rays and meets the
    // other solvers as a fixed body (as the resting bodies did in the original), and carry, the cinematic pick-up and
    // DEATHHACK read it. A body woken again keeps its last synced pose until it rests again.
    bool cosmetic = false;
    enum class Publish { None, Rest, Carry };
    // After a cosmetic step: the pose this machine has to publish now (once per rest and per carry readiness)
    Publish TakePublication();
    // The local bodies' current worlds (LevelRagdoll body order)
    std::vector<scene::Mat4> PoseWorlds() const;
    // Every peer, on the same turn: the published pose becomes the synced one and the local bodies take it (they are
    // there already on the machine that published it). False for a stale pose (another activation since).
    bool ApplySyncedPose(const std::vector<scene::Mat4>& pose, uint32_t activation, bool carryReady);
    bool HasSyncedPose() const { return !synced.empty(); }
    // The local bodies back to the synced pose (a carry starts from it)
    void SnapToSyncedPose();
    // Counts the activations (SetRBToBones): a published pose names the one it belongs to
    uint32_t Activation() const { return activation; }
    void CalcDelta(ZeroWorld& world, float dt);
    void SetInitialImpulse(scene::Vec3 point, scene::Vec3 impulse);
    void ApplyInitialImpulse(ZeroWorld& world);
    // World-space impulse at a world-space contact, indexed by solver part.
    void ApplyPointImpulse(size_t index, scene::Vec3 point, scene::Vec3 impulse);
    // The same from an action inside the world's step (hkRigidMotion::applyPointImpulse on an active body): the
    // body stays in its current sweep
    void ApplyActionImpulse(size_t index, scene::Vec3 point, scene::Vec3 impulse);
    // A vehicle's chassis (CFSWTechnicalVehicle 0x1424f0 / CFSWHavokTruck 0x1467e8): the constructor's two boxes,
    // `mass` with the mass properties hkInertiaTensorComputer::computeBoxVolumeMassProperties gives the first box (its
    // centre at the body's origin), friction 0.8, restitution 0.4, Havok's default angular damping 0.05; active
    // (SetChassis then replaces the mass properties as the vehicle kit does)
    bool LoadVehicle(const std::vector<BodyHull::Primitive>& boxes, float mass, const scene::Mat4& pose,
                     uint32_t filter);
    // The vehicle kit's chassis (RaycastVehicle::reinitializeInternal 0x3bcfc0): setMass(the hkDefaultChassisBP's
    // mass) and setInertiaLocal(mass x the hkRaycastVehicleBP's unit inertias along the chassis axes); then the class
    // constructor's setCenterOfMassInLocal(the mean of the four suspension wheels' rest positions in x and z, the
    // centre's y kept)
    void SetChassis(float mass, scene::Vec3 unitInertia, float centreX, float centreZ);
    // CFSWRaycastVehicle::Stop 0x13f118 + CHavokManager::SetPinned 0x187068: zero velocities, pinned where it is
    void Repin(const scene::Mat4& pose);
    void ApplyExplosion(scene::Vec3 origin, float radius, float strength);
    // CMortarStrike::CreateHavokExplosion 0x130468: the bodies in the box `size` wide in x and z about `origin`, from
    // y 0 to y `size`
    void ApplyHavokExplosion(scene::Vec3 origin, float size, float force);
    std::vector<Motion> motion;  // empty until activation, parallel to parts

    void Wake();
    // A moving key-framed body (a vehicle on its stream) activates the sleeping solvers it reaches over the step:
    // every solver with a part its filter touches within the body's bound sphere, widened by the body's travel
    static void WakeNearKeyframed(const CHavokManager& level, int index, float dt);
    // CHavokManager::Update 0x18a450 adds its scaled step to every ragdoll's +0x184 (Setup 0x14ba08 sets it to 0),
    // then UpdateDeathShapes 0x18e1b0: for a ragdoll with content (+2 clear: DeleteContent 0x14db68 sets it) no
    // older than 1 s, a ray through each of four bodies along its own axis against the level mesh (CHavokManager
    // +0x28's castRay): the left ulna (+0x190) along x from -0.25 to +0.26, the right ulna (+0x194) from +0.25 to
    // -0.26, the left and right knee (+0x188, +0x18c) along y from +0.22 to -0.22. On a hit the body (woken if it
    // was asleep) moves by 0.8 x (1 - fraction x the ray's length) along the hit's unit normal (it faces the ray's
    // start). Every ray of the call shares one result, so a later ray only answers a hit nearer than the fraction
    // of the last hit (CHavokManager::DeathShapeFraction).
    void UpdateDeathShapes(CHavokManager& level, float dt);
    float Age() const { return age; }

    // The body limit (PcOptions::bodyLimit, taken at the mission's load: SetBodyLimit). CRagdoll::Setup 0x14ba08
    // appends every new soldier / civilian ragdoll to _ragdollList (0x7120f4 / 0x7120f8); when the list is full
    // (IsOkToCreateRagDoll 0x14ded0, PS2 5, here the PC's 15) DeleteOldestRagDoll 0x14dee0 takes the oldest whose
    // owner is dead (CHuman +0x20c == 6) out of the physics world (DeleteContent 0x14db68: the bodies leave the
    // hkWorld, the pose stays) and off the list. DeleteRagDoll 0x14dfe8 (CSoldier::Update: a revived soldier) takes one
    // off. Frozen bodies keep their pose and carry state, take no impulses and meet no rays or other bodies; a new
    // activation (SetRBToBones) brings the body back. (When no listed body is dead the PS2 code freezes the last
    // one it looked at, a living casualty; the port then freezes nothing.)
    void Track(const CHuman* owner);
    void Untrack();
    bool Frozen() const { return frozen; }
    static void SetBodyLimit(bool on);
    static constexpr size_t kBodyLimit = 15;
    static size_t TrackedCount();

private:
    bool frozen = false;
    void Freeze();
    enum class Carry { Off, Preparing, Ready };
    Carry carry = Carry::Off;
    float carryTime = 0;
    RestTracker rest;
    std::vector<CRagdoll*> Island();
    void UpdateIsland(float dt);
    std::optional<scene::Mat4> pin;
    bool sleeping = false;
    std::vector<scene::Mat4> previous;
    std::vector<BodyHull> hulls;
    float BoundRadius(size_t index);
    // Where each body of a man is held: by his heaviest one, the chest, at the joints on the way to it. The body belongs
    // on that side of the surfaces it touches.
    struct Hold {
        size_t body, by;  // (the same: the first one, held at its centre of mass)
        scene::Vec3 at;   // in the body's space
    };
    std::vector<Hold> holds;        // from the chest outwards
    std::vector<scene::Vec3> held;  // this step's places in the world, by body
    void SetHolds();
    bool Limbs() const { return cosmetic && !joints.empty(); }  // a man (not a car with its doors)
    // CastSolvers' test for the whole solver: one sphere holding every part's contact sphere (centre in world
    // space, reach as the parts' own test widens it). Valid only while every part has a built sphere and the
    // poses are the ones it was made from: whatever moves a body or changes a part's sphere rebuilds or drops it.
    struct CastBound {
        scene::Vec3 centre;
        float radius = 0;
        bool valid = false;
    } castBound;
    template <class World> CastBound BoundOf(World world) const;  // world(i): part i's world
    void NoteBounds();
    uint32_t moves = 0;  // counts the changes of the bodies' poses (RefreshCastBound)
    struct {
        uint32_t moves = 0, versions = 0;
        scene::Vec3 rootAt;
        bool valid = false;
    } boneNote;
    // the synced pose of a cosmetic body (empty: none yet for this activation) and its cast bound
    std::vector<scene::Mat4> synced;
    CastBound syncedBound;
    bool syncedCarry = false;
    bool restReported = false, carryReported = false;
    uint32_t activation = 0;

public:
    // Code that writes motion[].world directly (outside Step and the loaders) calls this afterwards.
    void RefreshCastBound();

private:
    std::vector<LevelRagdoll::Joint> joints;
    int root = -1, cog = -1;
    size_t leftLeg = 0, rightLeg = 0;
    std::vector<size_t> hierarchy;  // part indices, parents before children
    bool pending = false;
    scene::Vec3 hitPoint, hitImpulse;
    float age = 0;  // +0x184
    // the parts of the bones gp-0x7e60 / -0x7e5c / -0x7e68 / -0x7e64 (sld1_ct_lf_ulna, sld1_ct_rt_ulna,
    // sld1_ct_lf_knee, sld1_ct_rt_knee: Setup 0x14ba08 stores their bodies at +0x190 / +0x194 / +0x188 / +0x18c)
    int deathShapes[4] = {-1, -1, -1, -1};
};
}  // namespace fsw::game
