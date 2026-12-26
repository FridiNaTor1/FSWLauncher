#pragma once
// The game objects a level's world file creates (C:/FSW/FSW/Objects, Main/GameWorld.cpp; SLES_531.14), as far as
// they are ported: each owns its ZeroObject (a node of the ZeroWorld) and registers with the managers the original
// registers it with. What each InitInstance does that is not ported yet is listed at the function.
//
//   CBuilding::InitInstance 0x13b4a0   LoadMesh(this, WLDWorld+4, false) (the level's object chain under the
//                                      building); CAICellmap::Load("level.cell"), CSoundMap::Load("level.smp"); every
//                                      child but the one named 0x31bb6faf -> AddSceneObject(child, 2); name = +4;
//                                      SetWorldRoot; CHavokManager::CreateHKFromObject; the CGameObject children with
//                                      "|prp_" names -> SetupBreakable + the scene manager's prop list
//   CProp::InitInstance 0x135748       LoadMesh(this, +0x44, false); name = CRC("<InvertCRC(+0x40)>_inst"); the first
//                                      child's local = identity; local = the record's matrix; GameSimWorld::AddObject;
//                                      CPropManager::AddGenericProp; AddSceneObject(this, 6); dynamic cell (+0x48);
//                                      Havok objects; +0xb0 = +0x54; SetDegradable(+0x58); SetupBreakable(health)
//   CAnimObject::InitInstance 0x305368 (name, mesh, set) LoadMesh(this, mesh, true); +0xac = the AnimationSet
//                                      AnimDatabaseManager::GetAnimationSet(set ? set : mesh); name; SetupBones
//                                      0x3053d8 (+0xa8 bone objects: ZeroBaseNode::Find of each set bone's CRC)
//   CHuman::InitInstance 0x1068f0      CAnimObject::InitInstance; the first child's local = identity; Init; ragdoll
//                                      (CHavokManager+0xb0); the LOD / shadow / effector nodes by name
//   CSoldier::InitInstance 0x119810    CHuman::InitInstance(+0x40, +0x44, CRC("soldier")); Init 0x11b288 (the
//                                      animation queue starts with s_Transitions = FindAnim("sld1_std_idle0"));
//                                      local = the record's matrix (the heading +0xb0 / +0x1bc from it: with the
//                                      movement code); SetInitialPosition (the world ray down: game/physics);
//                                      CAISoldier / team / inventory / weapons (later); SetAnimHead(+0x48)
//                                      (a CAnimHead clone of the head template attached to "sld1_ct_cervB");
//                                      role 4: "GB_prp_Sldradio_01" on "sld1_ct_thorA"; GameSimWorld::AddObject;
//                                      AddSceneObject(this, 0xe); SetupHeadsAndWeaponLods
//   CCivilian::InitInstance 0x102580   CHuman::InitInstance(+0x40, +0x44, CRC("civilian")), the same as a soldier
//                                      for the parts ported here
//   GameSimWorld::LoadAll 0x1698b0     the level's records (game/level_data.h, filled from the world file by
//                                      fsw/main/wld.cpp) in order
#include <deque>
#include <unordered_map>
#include <list>
#include <functional>
#include <memory>
#include <string>
#include <optional>
#include <vector>

#include "game/scene_manager.h"
#include "game/ai.h"
#include "game/vehicle_friction.h"
#include "game/inven.h"
#include "game/flags.h"
#include "game/level_data.h"
#include "game/physics.h"
#include "game/ragdoll.h"
#include "game/weapon.h"
#include "game/soldier_tables.h"
#include "game/window_object.h"
#include "game/zero_world.h"
#include "scene/anim.h"
#include "sound/ambient_sound.h"

struct CSoundSource;

namespace fsw::script { class CExpression; }
namespace fsw::effects { class ParticleEffect; }

namespace fsw::game {

struct ZeroCamera;
class CWeapon;

class CGameObject {
public:
    virtual ~CGameObject() = default;
    virtual const char* Kind() const { return "CGameObject"; }
    virtual void Update(float) {}
    int node = -1;  // the object's own ZeroObject
    ZeroWorld* world = nullptr;  // the world the object lives in (set by InitInstance)
    scene::Mat4 prevLocal;  // the node's local matrix at the end of the previous logic tick (SaveTickState)
};

class CProp;
class CBuilding : public CGameObject {
public:
    const char* Kind() const override { return "CBuilding"; }
    void InitInstance(ZeroWorld& w, const LevelWorld& r, const std::vector<uint8_t>& cells = {});
    void Update(float dt) override;
    // the "|prp_" CGameObjects below the world object (InitInstance's SetupBreakable(-1, -1) and breakable list)
    std::vector<std::unique_ptr<CProp>> parts;
};

class CProp : public CGameObject {
public:
    const char* Kind() const override { return "CProp"; }
    void InitInstance(ZeroWorld& w, const LevelProp& r, bool clone = false);
    int health = -1, maxHealth = 100;
    int initialHealth = -1;
    scene::Mat4 initialPose;
    bool initiallyHidden = false;
    void RestoreProp(const scene::Mat4& pose, bool hidden, int hp);
    void InitBuildingPart(ZeroWorld& w, int node);  // a "|prp_" CGameObject of the world object (CBuilding)
    void SetupStaticProp(ZeroWorld& w, const LevelStaticProp& s, class CAIDynamicCell* cell);
    float GetHealth() const { return health < 0 ? 1.0f : float(health) / float(maxHealth); }
    void TakeHit(int damage, scene::Vec3 point = {});
    virtual void TakeBulletHit(int damage, scene::Vec3 point) { TakeHit(damage, point); }
    void Update(float dt) override;
    // CProp::AddDoorSwing 0x136268 (list +0xc0..+0xc8): a node of the prop turns about an axis of its own frame at
    // `speed` rad/s for angle / |int(speed)| seconds. UpdateDoors 0x136128 runs the swings (CDoorSwing::Update
    // 0x135e80) and drops the finished ones; CProp::Update and CVehicle::Update call it.
    void AddDoorSwing(const scene::Vec3& axis, float speed, float angle, uint32_t nodeCrc);
    void UpdateDoors(float dt);
    float value = 0;  // +0xb0
    class CAIDynamicCell* aiCell = nullptr;  // +0xcc (CProp::Setup: the AI dynamic cell)
    // CProp::Update 0x135240's dynamic-cell part (UpdateAICell): the world position at the end of the previous
    // update (+0xd0), the position and x axis (y left 0) the cell was last placed at (+0xdc, +0xe8); Setup 0x134ef0
    // starts all three at the prop's matrix
    scene::Vec3 lastPos, cellPos, cellAxis;
    // +0xa0 bit 5: CProp::InitInstance 0x135748 sets it when the prop's one Havok object's first entry has the
    // type CRC 0xb800739d (bit 6: 0xd0bcc37f); such a prop's moving body leaves its cell alone. (The CRC's name is
    // not in the port's tables: no prop sets it yet.)
    bool cellStaysWhileMoving = false;
    void UpdateAICell(float dt, bool force = false);
    void PlaceAICell(float dt, bool pinned, bool force);
    // the CWindows below the prop (CallSetupBreakable reaches each: CWindows::SetupBreakable 0x30a0b8)
    std::vector<std::unique_ptr<CWindows>> windows;
    CWindows* WindowsAt(int n) const {
        for (const auto& w : windows)
            if (w->node == n) return w.get();
        return nullptr;
    }

private:
    struct Piece {
        CRagdoll solver;
        int slot = -1, delay = 3;
        scene::Vec3 point, impulse;
    };
    std::vector<DoorSpring> doors;
    struct DoorSwing {
        int node = -1;
        float time = 0;
        scene::Vec3 axis;
        float rate = 0;
    };
    std::vector<DoorSwing> swings;
    std::vector<Piece> pieces;
    std::unique_ptr<CRagdoll> chassis;
    std::vector<int> chassisSlots;
    bool removeCellOnBreak = false;
    int firstBody = -1;  // +0xfc[0]: the first rigid body CreateHKFromObject made for the prop (Bodies() index)
    bool pakSections = false;  // a building part: SetupBreakable(-1, -1), the sections keep the pak's health
    std::unordered_map<int, int> sectionHealth;
    void UpdateCoverHealth();
    void SetupWindows(ZeroWorld& w);
    void UpdateDamage(int parent, int hp, int maximum, int damage, scene::Vec3 point, bool hit = false);
    void ReleasePieces(int group, float remaining);
public:
    void ForceActivateHierarchy(const LevelData* data = nullptr);
    void ActivateDoorSprings(float strength);
    void SetupChassis(const LevelData& data, size_t first, bool pinned);
    void ApplyPieceForce(scene::Vec3 pos, float radius, float strength) {
        if (chassis) chassis->ApplyExplosion(pos, radius, strength);
        for (auto& piece : pieces) piece.solver.ApplyExplosion(pos, radius, strength);
    }
    void ApplyPieceHavokExplosion(scene::Vec3 pos, float size, float force) {
        if (chassis) chassis->ApplyHavokExplosion(pos, size, force);
        for (auto& piece : pieces) piece.solver.ApplyHavokExplosion(pos, size, force);
    }
};

class CVehicle : public CProp {
public:
    // CBehaviorVehicle activation by name (CVehicleChange::OnChange 0x2dc9f0): the order in
    // progress ends and the named move / effect starts without its triggers, or the named BMP behaviour activates.
    // False when the vehicle has no behaviour of that name.
    bool ChangeBehavior(uint32_t name);
    const char* Kind() const override { return "CVehicle"; }
    uint32_t damageMask = 0xffffffffu;  // +0x124
    uint32_t grenadeHits = 0, artilleryHits = 0;  // +0x264, +0x268
    uint32_t bulletHits = 0;  // +0x26c, CVehicleDamageTrigger
    void TakeBulletHit(int damage, scene::Vec3 point) override;
    uint32_t actorName = 0;  // CAIActor +0x14, before CProp appends _inst
    uint16_t side = 0;
    uint32_t actorFlags = 3;
    CAIThreatTracker threatTracker;
    size_t scanRegistration = 0;  // one-based rank in resource zero
    bool detected = false;  // +0x150 bit 8, CAIThreat::Spot
    bool out = false;  // CAIVehicle +0x6c, shared by IsDead and IsKOd
    float radius = 0;
    static float ShapeRadius(const char* type, const std::vector<int>& indices = {},
                             const std::vector<LevelHavokShape>& shapes = {});
    // The two translated boxes the vehicle classes' constructors build when the vehicle has no descriptor body
    // (CHavokManager::CreateVehicle 0x18b178's class by the physics type); empty for a type without them
    static std::vector<BodyHull::Primitive> ConstructorBoxes(const char* type);
    // Whether the class reuses a descriptor body CreateHKFromObject made for the vehicle (GetFSWHavokObj)
    static bool ReusesDescriptorBody(const char* type);
    // The vehicle's chassis rigid body (CHavokManager::Bodies(), key-framed; -1 none), set at creation
    int physicsBody = -1;
    int bodyDescriptor = -1;  // CGameObject +0x96
    void RestoreChassis(bool released);
    // Without a stream the chassis is a dynamic body pinned where it stands (CVehicle::InitInstance 0x124e68 /
    // CFSWRaycastVehicle::Stop 0x13f118 -> CHavokManager::SetPinned 0x187068: x and z held, y within 0.2, tilt and
    // twist limited) that the RaycastVehicle carries on its suspension; CFSWRaycastVehicle::Update 0x13d1e8 keeps it
    // active for its first 60 updates (+0x358) and while the driver input's brake (+0x24) is under 0.01 or its
    // steering (+0x20) over 0.01: a parked vehicle (CVehicle::Update's states 0 and 1 set the brake to 1 every
    // update) may then go to sleep like any body (hkSpatialRigidBodyDeactivator); a sleeping chassis' island runs no
    // vehicle action. UpdateVisual 0x13d2e8 puts the vehicle where the body is. A train (+0x28 4) stays key-framed
    // while pinned (SetPinned's last argument).
    std::unique_ptr<CRagdoll> vehicleBody;
    bool keyframeWhenPinned = false;
    bool brakesReleased = false;  // CVehicle +0x150
    void ReleaseBrakes(scene::Vec3 impulse);
    void ReturnBrakes();
    std::vector<VehicleWheels::SuspensionWheel> suspension;
    // the RaycastVehicle's friction (description +0x3c, axle status +0x114), the wheels' spin (wheel infos +0x8c) and
    // skid (+0x9c), the brake (DefaultBrake: torques +0xc, blocked wheels +0x10, block timer +0x28), the driver input's
    // brake and the updates counted
    vehiclekit::FrictionDescription friction;
    vehiclekit::AxleStatus axleStatus[2];
    scene::Vec3 frictionInertia;  // RaycastVehicle +0x150: the friction solver's local inverse inertia
    float wheelSpin[4] = {}, wheelSkid[4] = {}, brakeTorque[4] = {};
    bool wheelBlocked[4] = {};
    float blockTimer = 2.4e7f;
    void InitLoaded();
    float brakeInput = 1, steeringInput = 0;
    int vehicleUpdates = 0;
    // RaycastVehicle::updateBodiesInfo 0x3bd738 + DefaultSuspension::updateComponent 0x3bed90 +
    // RaycastVehicle::doSimulationStep 0x3bde98 for one world step of the pinned body
    void SuspensionStep(float dt);
    // and the chassis' mass properties (CRagdoll::SetChassis): the hkDefaultChassisBP mass of the class
    void SetupSuspension(float chassisMass);
    static float StepHeading(float current, float goal, float rate, float dt);
    void BindVehicleParts(const char* type);
    void BindBehaviors(const LevelData& level, const LevelVehicle& vehicle);
    // `shots` (CAIVehiclePointFireAction +0x44): the order ends after that many Fire requests (0: until replaced)
    void PointFire(scene::Vec3 position, bool forcePoint, bool allowTurn = false, int shots = 0);
    ~CVehicle() override;
    struct SoundCues { uint32_t loop = 0, tail = 0; };
    static SoundCues EffectSound(uint32_t type, bool first);
    void StopEffect();
    std::optional<scene::Vec3> PointTarget() const { return directPoint; }
    uint32_t EffectTarget() const { return active.path; }
    // the attached weapon's type (CAIVehicle::GetWeapon: CVehicle +0x250), 0 without one
    uint32_t EffectItem() const { return effectItem; }
    bool Playback(const char* name);
    // CVehicleScript::SetActive 0x304930 (+0xc5, the script's active flag) -> Activate 0x126ef0 / DeActivate 0x126ff0:
    // the AI actor's active bit (+0x128 +0x64 bit 1), the object's hidden bit (+0x18 bit 33), the AI cell; the
    // port's chassis body follows the hidden bit (no contacts while hidden), the pinned body is pinned again where
    // the vehicle stands
    void Activate();
    void DeActivate();
    bool scriptActive = true;  // CVehicleScript +0xc5
    void SetScriptActive(bool on);
    // CVehicle::LoadParticles 0x1253b0: the descriptor of the wreck smoke (+0x1e8; chapter scripts' Setup)
    void LoadParticles(uint32_t crc) { smokeParticles = crc; }
    // CVehicle::Kill 0x1289e0 (CAIVehicle::Kill 0x253cb0 / CVehicleScript::Kill 0x305060): the order in progress
    // ends, the engine sounds stop for good (CFSWRaycastVehicle::KillSounds 0x13e1f8 clears both cues), the AI
    // vehicle is out (+0x6c) and the smoke starts
    void Kill();
    // CVehicle::CreateSmoke 0x127e78: with a descriptor loaded and no smoke yet, the effect at the vehicle's origin
    // as its child (environment collisions 1, winds of every type but 2 at 0.5); +0x1f0 set (CVehicle::LoadSave
    // keeps that bit and creates the smoke again on load)
    void CreateSmoke();
    bool SmokeCreated() const { return smokeCreated; }
    struct PlaybackState {
        uint32_t stream = 0, next = 0, manual = 0;
        float seconds = 0;
        struct Request { uint32_t name; bool immediate; };
        std::vector<Request> moves, effects;
    };
    PlaybackState SavePlayback() const;
    void RestorePlayback(const PlaybackState& state);
    bool StreamPlaying() const { return !frames.empty(); }
    // CVehBMP::LoadSave 0x2cfc50 (with CBehaviorVehicle / CScript::LoadSave): the BMP behaviour's active bit and its
    // attack triggers, the OnRotateTurret / OnRecover waits among the script actions
    struct BMPState {
        bool active = false;
        uint32_t name = 0;
        std::optional<float> recovery;
        float rotation = 0;
    };
    bool HasBMP() const { return bmp || !bmpScripts.empty(); }
    BMPState SaveBMP() const;
    bool RestoreBMP(const BMPState& state);
    std::vector<LevelVehicleMove> moves;
    std::vector<LevelVehicleEffect> pending;
    void Update(float dt) override;
private:
    void UpdatePlayback(float dt);
    void UpdateCrew();
    int crewLocator = -1, crewBody = -1;
    CAISoldier* crew = nullptr;
    void FinishPlayback();
    void ActivateBMP(const LevelVehicleBMP& script);
    void UpdateBMP(float dt);
    void TurnTo(float goal, float dt);
    std::vector<LevelVehicleBMP> bmpScripts;
    std::optional<LevelVehicleBMP> bmp;
    enum class PointPhase { Waiting, Acquired, Tracking };
    PointPhase pointPhase = PointPhase::Waiting;
    bool forcePoint = false, allowTurn = false;
    int pointShots = 0;  // PointFire's shots still to request (0 unlimited, -1 spent)
    void TryLTurn(scene::Vec3 target);
    std::optional<float> idleHeading;
    std::vector<bool> bmpConditions;
    std::optional<size_t> lastEnteredBox;
    std::shared_ptr<script::CExpression> bmpExplosion;
    std::optional<float> recoveryElapsed;
    float rotationElapsed = 0;
    std::vector<LevelVehicleMove> moveScripts;
    std::vector<LevelVehicleEffect> effectScripts;
    uint32_t nextScript = 0, completion = 0;
    void UpdateEffects(float dt);
    void ClearOrder();
    void StartEffect();
    void UpdateFiring();
    void StopEffectSound(bool playTail);
    std::shared_ptr<CSoundController> effectLoop;
    uint32_t effectTail = 0;
    // the attached weapon's muzzle light (CWeapon +0x17c; UpdateFiring's weapon here lasts one round)
    CWeapon::LightHandle muzzleLight;
    std::optional<scene::Vec3> firingPoint;
    const CAISoldier* firingActor = nullptr;  // +0x234, copied with the point
    bool firingAtVehicle = false;
    bool firstRound = false;
    float firingTime = 0;
    std::optional<scene::Vec3> directPoint;
    LevelVehicleEffect active;
    int anchor = -1;
    uint32_t effectItem = 0;
    float effectPeriod = 0, effectDamageScale = 0;
    float heading = 0, turnRate = 0;
    int pivot = -1;
    size_t waypoint = 0;
    float pointElapsed = 0, delay = 0, duration = 0, interval = 0;
    struct StreamFrame : scene::BonePose {
        float steering = 0;
    };
    std::vector<StreamFrame> frames;
    uint32_t streamName = 0;
    bool legacyStream = false;
    float steering = 0;
    VehicleWheels wheels;
    float elapsed = 0;
public:
    // CFSWRaycastVehicle's engine sound. SetupSounds 0x13e0e8 (the constructors CreateVehicle 0x18b178 picks by the
    // physics type: tank, technical (humvees, SUVs), truck (flatbed, M923; truck / truck2 alternate), train);
    // UpdateSound 0x13e358 (CFSWRaycastVehicle::Update, after the stream): a held 3D source (+0x74, parented to the
    // vehicle) with the drive loop (+0x104, its speed parameter +0x51 following the horizontal speed / 10 at 1 per
    // second) and the acceleration cue when the vehicle sets off; StopSounds 0x13e180 when hidden, beyond 50 m of the
    // camera, or (a train) after 1 s standing.
    void SetupSounds(uint32_t accel, uint32_t drives, const char* parameter, bool loop);
    void UpdateSound(const scene::Vec3& velocity, float dt);
    void StopSounds();
    uint32_t AccelCue() const { return accelCue; }
    uint32_t DrivesCue() const { return drivesCue; }
    const CSoundSource* EngineSource() const { return engineSource.get(); }
    float SpeedParameter() const { return speedParam; }
private:
    uint32_t accelCue = 0, drivesCue = 0;           // +0x48, +0x4c
    bool soundLoop = false;                         // +0x50 (false: the train)
    std::string speedName;                          // +0x51
    std::shared_ptr<CSoundSource> engineSource;     // +0x74
    std::shared_ptr<CSoundController> engineSound;  // +0x104
    float speedParam = 0;                           // +0x108
    float soundTime = 0;                            // +0x110
    int activeFrames = 0;                           // +0x360 (UpdateVisual: frames the body / stream has been active)
    bool repin = true;                              // the next pinned update starts with Stop + SetPinned
    uint32_t smokeParticles = 0;                    // +0x1e8
    std::shared_ptr<effects::ParticleEffect> smoke; // +0x1e4
    bool smokeCreated = false;                      // +0x1f0
    scene::Mat4 bodyPose;                           // the pose the pinned body last gave the vehicle
};

class CAnimObject : public CGameObject {
public:
    const char* Kind() const override { return "CAnimObject"; }
    bool InitInstance(ZeroWorld& w, uint32_t name, uint32_t mesh, uint32_t setId);
    void SetupBones(ZeroWorld& w);
    // CAnimObject::Update 0x3055b0: the pose (+0xa0 positions, +0xa4 rotations) into the bone objects' locals
    void ApplyPose(ZeroWorld& w, bool drawing = false);
    // What only a picture shows of the pose: works it out before the object is drawn (a soldier's installed clips, a
    // face). The update only notes what it takes.
    virtual void PrepareDrawing() {}
    // The part of that which touches nothing but the object's own data (DrawPoses: also on another thread)
    virtual void EvaluateDrawing() {}
    bool inPicture = false;  // drawn since DrawPoses last looked
    // Nothing of the object's own pose can show in the scene's current view
    virtual bool OutOfView(scene::Scene&) const { return false; }
    std::vector<scene::BonePose> visualPose;
    const scene::AnimationSet* set = nullptr;  // +0xac
    std::vector<int> bones;                    // +0xa8
    std::vector<scene::BonePose> pose;         // +0xa0 / +0xa4
    std::vector<scene::BonePose> prevPose;     // the pose at the end of the previous logic tick (SaveTickState)
};

class CAnimProp : public CAnimObject {
public:
    const char* Kind() const override { return "CAnimProp"; }
    bool InitInstance(ZeroWorld& w, const LevelProp& record);
    void SetupClips();
    virtual void ActivateAnimation(bool on);
    bool playing = true;
    virtual bool FlightClip() const { return helicopter; }
    // The node that carries the object's own motion. CHelicopter::Update 0x133638 moves the object's matrix with
    // track zero; the port keeps that motion on the first bone (UpdateAnimation), so a camera or script that follows
    // the object (CCinematic's viewed / reference / follow objects) has to use that bone.
    int MotionNode() const { return FlightClip() && !bones.empty() && bones.front() >= 0 ? bones.front() : node; }
    // CHelicopter +0x120 (the held 3D source, parented to the helicopter) and +0x124 (the rotor loop on it)
    std::shared_ptr<CSoundSource> rotorSource;
    std::shared_ptr<CSoundController> rotorSound;
    std::shared_ptr<effects::ParticleEffect> dust;
    void Interact(float seconds);
    bool shortProp = false;
    bool helicopter = false;
    // CHelicopter +0x140: the lens dirt still to throw; the port's split-screen co-op keeps one per view (as the
    // lens stains), indexed by coop::Index()
    float dirt[2] = {0, 0};
    void ThrowDirt(float dt);
    void ThrowDirtAtView(float dt);
    enum class Motion { Slow, Rising, Falling, Fast };
    Motion motion = Motion::Slow;
    float blend = 0, hold = 0, cycle = 0;
    bool pauseOffscreen = false;
    bool occluded = false;
    bool started = false;
    virtual void UpdateAnimation(float dt);
    float elapsed = 0;
    const scene::Animation* slow = nullptr;
    const scene::Animation* fast = nullptr;
};

class CPlanecrash final : public CAnimProp {
public:
    const char* Kind() const override { return "CPlanecrash"; }
    bool FlightClip() const override { return true; }
    void ActivateAnimation(bool on) override;
    void UpdateAnimation(float dt) override;
    void Update(float dt) override;
    void MakeFlame();
    void DropEngine(scene::Vec3 target);
    void KillParticles();
private:
    int engine = -1;
    CRagdoll falling;
    std::shared_ptr<effects::ParticleEffect> propellers[4];
    std::shared_ptr<effects::ParticleEffect> AttachEffect(const char* name, int part);
};

class CReconChopper : public CAnimProp {
public:
    const char* Kind() const override { return "CReconChopper"; }
    ~CReconChopper() override;
    bool InitInstance(ZeroWorld& w, const LevelProp& r);
    bool FlyIn(scene::Vec3 start, scene::Vec3 target, int circuits = 2);
    void FlyAway(int metres);
    static CReconChopper* Current() { return current; }
    static bool CreateReconPass(const scene::Vec3& pos);
    void Update(float dt) override;

    int heliRoot = -1;
    // InitInstance +0x15c..+0x174, in moving state order.
    const scene::Animation* flight[7]{};

private:
    static CReconChopper* current;
    enum State { Hidden, Approach, Bank = 5, Orbit, Straighten, Depart };
    State phase = Hidden;
    std::deque<State> pending;
    scene::Vec3 origin{}, direction{}, destination{};
    bool scanned = false, reported = false;
    // FlyIn's Get3DSource (+0x158, parented to the chopper, never released) and the loop played on it: each pass
    // takes a new source and starts a new loop, the earlier ones keep playing (and keep following the chopper)
    struct RotorLoop {
        std::shared_ptr<CSoundSource> source;
        std::shared_ptr<CSoundController> loop;
    };
    std::vector<RotorLoop> rotors;
    void MoveRotors();
    void ApplyFlightPose();
};

// CHuman::CAnim (0x50; the field names are Ten Hammers' CHuman::CAnim, which has a TAnimBlend at +0x34 that this
// build does not have): one node of the animation queue (CHuman +0xcc head, +0xd0 tail, linked by +0x1c)
struct HumanAnim {
    enum Mode {
        IDLE = 0, TRANSITION, TRIGGER, TURN, START, STOP, MOVE, ADJUST, DEATH, CUSTOM, CUSTOM_IDLE, CIN_IDLE
    };
    int mode = IDLE;                   // +0 _Mode
    int idle = IDLE_STD;               // +4 _Idle (TIdlePosture)
    float time = 0;                    // +8 _Time (seconds into the animation)
    AnimRef anim, anim2;               // +0xc _pAnim, +0x10 _pAnim2 (the blended one)
    float blend = 0;                   // +0x14 _Blend (anim2's weight)
    float duration = 0;                // +0x18 _Duration
    float inBlend = 0, outBlend = 0;   // +0x20, +0x24 (x 1/4: the fade in from the saved pose / out into the next)
    float turnScale = 1, moveScale = 1;  // +0x28, +0x2c (the root motion's turn / travel factors)
    int lf = 0;                        // +0x30 _Lf (the foot)
    float startAngle = 0;              // +0x34 _StartAngle (the heading the root's travel is turned by)
    float moveAngle = 0;               // +0x38 _MoveAngle
    scene::Vec3 transLeft;             // +0x3c _TransLeft (the root travel still to come)
    float turnLeft = 0;                // +0x48 _TurnLeft
    std::optional<scene::Vec3> secondaryTarget;
    scene::Vec3 secondaryVelocity;
    int trigger = -1;                  // +0x4c _Trigger (TTriggerAnim)
};

// CAnimHead (0xc0; C:/FSW/FSW/Objects/Soldiers/CHuman.cpp): the head, a CAnimObject of the "head" set on
// "sld1_ct_cervB" with its own update (vtable 0xc4, called by CHuman::UpdateHead)
class CAnimHead : public CAnimObject {
public:
    const char* Kind() const override { return "CAnimHead"; }
    using CGameObject::Update;
    // 0x105418: the head's bones each update: the mouth bones from the lip animation's mouth keys, the brows / cheeks
    // from its expression keys (each: the key's viseme / expression at its time, blended into the next key's over
    // the key interval), the eyes halfway between the eye tweaks up and down, the lids from the blink (a timer of
    // 1..8 s from the effects random, then 0.12 s: closing, closed, opening), the rest the base pose; hideEyes (the
    // human drawn transparent): eyes and lids 1e6 down. The port works the bones out in PrepareDrawing.
    void Update(float dt, bool hideEyes);
    void PrepareDrawing() override;
    void EvaluateDrawing() override;
    int LipRecordId() const;
    float PlayAnimation(int id);  // 0x105f88: the lip record `id` from its start; its length (0 when none)
    float lipTime = 0;      // +0xb0
    int lipAnim = -1;       // +0xb4 (the lip record; -1 none)
    float blinkTimer = 0;   // +0xb8
private:
    int lipDrawn = -1, lipTick = 0;  // the last update's lip record (-1 none) and its time in 1/100 s
    float lids = 0;         // how far the blink has closed them
    bool eyesHidden = false, due = false;
    bool evaluated = false;  // `pose` waits for PrepareDrawing to put it into the bones
};

// LoadLipData 0x105158 (InitLevel): the level's "<language>.lip" (the lip records and keyframes)
std::u16string SubtitleFromLip(const uint8_t* data,size_t size,int soundIndex);
std::u16string GetSubtitleText(int soundIndex);  // 0x106000
void LoadLipData(const uint8_t* data, size_t size, int language = 0, bool xbox = false);
int SubtitleLanguage();  // the language of the loaded records (0: not known)
bool SubtitlesXbox();    // and whether they are an Xbox or PC release's
// a lip key list's state at time cs (1/100 s; EvalHeadKeys: CAnimHead::Update's search, inlined there): the key's
// s_Animations index and time, and the next key's (b, -1 none) with the blend over the key interval
struct HeadKey {
    int a = -1, b = -1;
    float ta = 0, tb = 0, blend = 0;
};
HeadKey EvalHeadKeys(const uint8_t* keys, int cs);

class CHuman : public CAnimObject {
public:
    const char* Kind() const override { return "CHuman"; }
    bool InitInstance(ZeroWorld& w, uint32_t name, uint32_t mesh, uint32_t setId);
    void Init();  // 0x1065e0
    // SetStairsInfo 0x108868 (+0x1e0..+0x1e8).
    // +0x160: the CRC of "<vehicle>_inst" (CMissionScript::EnterExitHumvee 0x2e53f0); the doors and the seat
    // dummies the vehicle clips' events move are found on that prop.
    uint32_t vehicle = 0;
    // SetDummyVisible 0x108ac8: shows or hides the seated figure ("dummy2..4") of the seat a seat or clip CRC names.
    void SetDummyVisible(bool visible, uint32_t crc);
    // OpenDoor 0x1089b8 / CloseDoor 0x108a40 (the same body): a door swing on the vehicle.
    void SwingDoor(const char* node, const scene::Vec3& axis, float angle, float speed);
    int stairDirection = 0;
    float stairStart = -0.1f, stairEnd = -0.1f;
    void SetStairsInfo(int direction, float from, float to) {
        stairDirection = direction;
        stairStart = from - 0.1f;
        stairEnd = to - 0.1f;
    }
    void SetAnimHead(ZeroWorld& w, uint32_t head);
    // ---- the animation queue (C:/FSW/FSW/Objects/Soldiers/CHuman.cpp)
    void ClearQueue();  // 0x1063b0
    void ClearTail();   // 0x106400: all but the head
    // 0x106ea8: a node at the tail; flagged animations raise in / out blend to at least 2, both are capped at 4 x
    // the duration (anim's, or lerped to anim2's by blend)
    void QueueAnim(int mode, int idle, float inBlend, float outBlend, AnimRef anim, AnimRef anim2, float blend,
                   float turnScale, float moveScale);
    bool CheckNextAnim(int mode, int idle, float inBlend, float outBlend, AnimRef anim, AnimRef anim2) const;  // 0x107098
    bool IsQueuedTrigger(int trigger) const;  // 0x107110
    void SkipQueuedIdles();  // Common prefix of 0x100648 and 0x111240
    void RemoveAnim();                        // 0x107150
    void Turn(float a);                       // 0x107190
    // 0x107218: the head node to `time`: the root bone's (track 0) motion turns and moves the human, the
    // animation's events between the old and the new time go to HandleEvent
    void ApplyAnimation(float time);
    virtual void HandleEvent(uint32_t id, uint32_t arg);  // 0x107b38 (CSoldier 0x110a80)
    // 0x10a6f8 (vtable 0x284): a foot's step at `pos` (from the mission clock's second second): the surface under it
    // (CSceneManager::GetHitObject of the 1 m ray down, the material's class: 1..3 metal, 10 tile, 12 / 13 dirt, else
    // concrete), the event's argument the kind (0x968c4570 a plain step, which also kicks up "step_dirt" where the
    // view sees it, except on metal; _lite, _scuff, _scuff_lite, _slide, _slide_lite, _double); the cue
    // "<GetAnimationSoundPrefix>_fs<surface><kind>" on a temporary source at the foot
    void OnStepEvent(const scene::Vec3& pos, uint32_t arg);
    // GetAnimationSoundPrefix (vtable 0x28c): CHuman 0x488ee8 "Animation::anm", CCivilian 0x488828 "Animation::anm_civ"
    virtual const char* AnimationSoundPrefix() const { return "Animation::anm"; }
    // the step events' nodes (CSoldier::InitInstance 0x119810 / CCivilian::InitInstance 0x102580): +0x234
    // "sld1_ct_cog", +0x24c "sld1_ct_rt_toes_eff_root", +0x250 "sld1_ct_lf_toes_eff_root"
    int cogNode = -1, rtToesNode = -1, lfToesNode = -1;
    // 0x1084a8: the position, the object's matrix from the heading, the LOD position (+0x43c: the cog track's
    // position over the head animation, turned)
    void SetCurrPosition(const scene::Vec3& p);
    void SetOrientation(const scene::Vec3& dir);  // 0x108970
    void SetOrientation(float a);                 // 0x1089a8
    void SetIdlePosture(int idle);                // 0x108d50
    bool IsIdle() const { return !queue.empty() && queue.front().mode == HumanAnim::IDLE; }  // 0x108c70
    bool IsIdle(int idle) const { return IsIdle() && queue.front().idle == idle; }         // 0x108ce8
    bool IsTransition() const { return !queue.empty() && queue.front().mode == HumanAnim::TRANSITION; }
    bool IsCustomIdle() const { return !queue.empty() && queue.front().mode == HumanAnim::CUSTOM_IDLE; }
    bool IsPlayingTrigger() const;  // 0x108cb0
    bool IsMoving() const;          // 0x108d10
    int GetIdlePosture() const { return idleReq; }  // 0x108890
    CAISoldier* aiSoldier = nullptr;  // +0x15c (CSoldier / CCivilian::InitInstance)
    CInven* GetInven() { return inventory; }
    void ShareInven(CInven* shared) { inventory = shared; }
    const CInven* GetInven() const { return inventory; }
    int head = -1;  // the CAnimHead's object (its node)
    // +0x464: the OPFOR voice set SetAnimHead 0x106160 picks from the head ("opfor1".."opfor3"); null without a head
    const char* voiceName = nullptr;
    std::unique_ptr<CAnimHead> animHead;  // +0x468
    void PlayHeadAnim(int id) { if (animHead) animHead->PlayAnimation(id); }  // 0x106388
    bool groundSnap = true;  // +0x45c (CHuman::CHuman: 1)
    bool physicsActive = false;  // CCFSoldierPhysics +0x120
    bool invincible = false;  // +0x209 (CHumanScript::SetInvincibility)
    // +0x208 (CHuman::CHuman: 1; CHumanScript::SetInflictsDamage 0x2e1e80): off, the human's rounds roll nothing and
    // never hit (CWeapon::FireBulletLogic 0x137e28), its grenades / rockets explode without damage
    // (CProjectile::Detonate 0x192dc8 clears FLAGS 0x20) and a US one trips no group proximity trigger
    // (CProximityTrigger::Update 0x2f8700)
    bool inflictsDamage = true;
    CRagdoll ragdoll;        // +0x210
    // +0x650: SetIsBody(false) 0x112458 on a body that was carried (SetCarriedBody(null) at the drop). While set,
    // Update 0x11b680 no longer takes the bones from the ragdoll's rigid bodies (SetBonesToRB): the body keeps the
    // carry clip's last pose where it was laid down. ActivateRagdoll 0x11b4d8 and Init 0x11b288 clear it
    // (kept on CHuman so the +0x214 checks below see a released body as an active ragdoll)
    bool bodyReleased = false;
    bool RagdollActive() const { return !ragdoll.motion.empty() || bodyReleased; }  // +0x214
    // ---- The ragdoll outside the synced simulation (CRagdoll::cosmetic; the port's rule, not the original's)
    // While the ragdoll drives the bones, the synced simulation keeps the casualty's position (curPos, lodPos, the
    // root node, `pose`) and head where it went down, or where its last synced pose (CRagdoll::ApplySyncedPose)
    // put them; the bones the camera sees follow the local bodies (UpdateRagdoll).
    virtual bool RagdollDrivesBones() const { return !ragdoll.motion.empty() && !bodyReleased; }
    // The synced update asks for this tick's ragdoll step; UpdateCosmeticRagdolls takes it after the objects
    bool ragdollStepDue = false;
    // The synced head (sld1_ct_cervB) of the activation `ragdollSeen` (CRagdoll::Activation)
    scene::Vec3 ragdollHead;
    uint32_t ragdollSeen = 0;
    // The synced values from the current bones (at the activation, and from a synced pose)
    void CaptureRagdollState();
    // The cosmetic step (UpdateCosmeticRagdolls): the solver's steps, the death shapes and the visible bones
    virtual void UpdateRagdoll(float dt);
    void PrepareDrawing() override;
    void EvaluateDrawing() override;
    bool OutOfView(scene::Scene& sc) const override;
    // The installed clips' pose (visualPose), when an update has left it to be worked out
    virtual void EvaluateVisualPose() {}
    void DropVisualPose() {
        EvaluateVisualPose();
        visualPose.clear();
    }
    // Every peer on the same turn: the published pose of activation `activation` becomes the synced state
    bool ApplyRagdollPose(const std::vector<scene::Mat4>& pose, uint32_t activation, bool carryReady);
    int bodyState = 0;       // +0x20c (CHuman::CHuman: 0; above 3 no ground snapping)
    float curAngle = 0;                  // +0xb0 _CurAngle
    scene::Vec3 curPos, lastPos;         // +0xb4 _CurPos, +0xc0 _lasFramePos
    std::list<HumanAnim> queue;          // +0xcc / +0xd0
    std::vector<scene::BonePose> oldVisualPose;
    std::vector<scene::BonePose> oldPose;  // +0xd4 / +0xd8 _OldPos / _OldRot (the pose an animation fades in from)
    std::string name;                    // +0xdc (InitInstance's name: the WLDSoldier's +0xa0, e.g. "PvtShehadi")
    float tweakSpeed = 1;                // +0x1b4 _TweakSpeed
    int idleReq = IDLE_STD;              // +0x1b8 _IdleReq
    float requestedDir = 0;              // +0x1bc _RequestedDir
    bool hasRequestedDir = false;        // +0x1c0 _HasRequestedDir
    int moveReq = MOVE_WLK;              // +0x1c4 _MoveReq
    float moveDir = 0;                   // +0x1c8 (the heading to stop in: SetPath's direction)
    int stopIdleReq = IDLE_NONE;         // +0x1cc
    bool stopping = false;               // +0x1d0 (the stop is queued)
    // CHuman::CWaypoint (0x20): a point of the path, the direction it is reached in (xz, normalised), the path's
    // length from it to the end; the list +0x1d4 (count +0x1d8), the current one +0x1dc (-1: none)
    struct Waypoint {
        scene::Vec3 pos, dir;
        float dist = 0;
    };
    std::vector<Waypoint> path;
    int curWaypoint = -1;
    virtual bool SetPath(const std::vector<scene::Vec3>&, int, int, const scene::Vec3&, bool) { return false; }
    virtual void StopMoving() {}
    void AdvanceWaypoints();  // (inlined in SetPath and UpdateMove) the waypoints already passed are left
    int slope = 0;                       // +0x1e0 (1 up, 2 down: s_MoveUp / s_MoveDown; set by the physics task)
    float slopeY0 = 0, slopeY1 = 0;      // +0x1e4, +0x1e8 (the heights UpdateMove's move blend compares)
    scene::Vec3 lastSeg;                 // +0x1ec (SetPath: the last segment, y 0)
    float lastSpeed = 0;                 // +0x1f8 _LastSpeed (the root's ground speed of the last ApplyAnimation)
    scene::Vec3 lodPos{0, 1, 0};         // +0x43c (the cog; the camera distance of the LOD choice)
    // 0x1088a0: the world position of +0x23c ("sld1_ct_cervB", effectors[0]); while idle (and no ragdoll, +0x214)
    // the position is kept (+0x448) as long as the idle posture (+0x454, -1: none) stays the same
    scene::Vec3 GetHeadPos();
    // GetSoundSource (vtable 0x26c; CSoldier 0x11f878, CHuman 0x10a6a8): a soldier below body state 3 that is not on
    // side 1 keeps one pooled 3D source (+0x638, CSoundEngine::Get3DSource, at the effector its source hangs from)
    // until ReleaseSoundSource (ActivateRagdoll, DeActivate, or a call in the other state); everyone else gets a
    // temporary source at the head (CSoundEngine::GetTemp3DSource). Its weapons, voice and launches play on it.
    std::shared_ptr<CSoundSource> GetSoundSource();
    void ReleaseSoundSource() { soundSource.reset(); }  // 0x11f938
    std::shared_ptr<CSoundSource> soundSource;            // CSoldier +0x638
    scene::Vec3 PeekHeadPos() const;
    scene::Vec3 headCache;               // +0x448
    int headCacheIdle = -1;              // +0x454
    float timeScale = 1;                 // +0x458 _MovingTimeScale
    const scene::Animation* customIdle = nullptr;  // +0x460 _CustomIdle
    std::vector<scene::AnimEvent> events;  // the animation events HandleEvent got (for the systems not ported yet)
    // ---- the LOD objects (C:/FSW/FSW/Objects/Soldiers/CHuman.cpp); node indices, -1: none
    // InitInstance 0x1068f0: "us01_body_lod1..3" (+0x168.., any of them: +0x164), "lod1_shadow" (else "body_shadow")
    // and "lod2_shadow" (+0x174 / +0x178, both: +0x165); SetupHeadsAndWeaponLods 0x106ca0 (after the head and the
    // weapons are on): "us01_lod1..3_head" (+0x180.., +0x17c), "lod1..3_head_shadow" (+0x190.., a missing one takes
    // the one before; none: "head_shadow" alone, without the flag +0x17d), "us01_lod1_helmet" (+0x18c, +0x17e),
    // "gun_lod1" / "gun_lod2" (+0x1a4 / +0x1a8, both: +0x1a0)
    void SetupHeadsAndWeaponLods(ZeroWorld& w);
    // 0x109498: (update: CAnimObject::Update, the pose into the bones) UpdateHead (vtable 0x22c), UpdateAlpha
    // (0x224); then the LOD objects shown / hidden (ZeroObject +0x1c bit 1) by the distance from the video camera to
    // the LOD position over the camera's zoom: body LOD 0 below 3 (3.5 while at 0), 1 below 6 (6.5 while below 2),
    // else 2; the gun LOD 0 below 2 (2.5 while at 0); a running cinematic or the scene manager's +0x11 multiply the
    // distances by 1e6, its +0x10 shows every LOD; missions 8..10 the far shadows, mission 10 hides the shadows of
    // the soldiers not on the US side
    void UpdateHuman(float dt, bool update);
    // 0x109048: 1 unless the active camera is inside the bound (+0x6c) of the human's position; then the least of
    // the camera's distance to the 11 collision bones' segments over 3 x their radius, and below 1 that is 0.2
    float CalcCameraProximity() const;
    // 0x109288 (vtable 0x224): alpha (+0x47c) towards the camera proximity (0 while hidden) at 2 per second, from
    // at least 0.2 when it rises; below 0.0001 the human is hidden (+0x1c bit 1), else shown
    void UpdateAlpha(float dt);
    // CHuman::_bNoTransparencies 0x7119c0 (gp-0x4130): CHUDCmd::SetCineractiveMode 0x1f3628 sets it to the mode, so
    // a cineractive scene (the chapter intros) draws every human opaque; UpdateAlpha then takes 1 at once
    static bool s_noTransparencies;
    void UpdateHead(float dt);  // 0x109430 (vtable 0x22c): the CAnimHead's update (dt 0 above body state 3)
    // 0x10b320: the bound (+0x60 half extents, +0x6c radius) from the 4 effectors (+0x46c "sld1_ct_cervB", +0x470 /
    // +0x474 the wrist effectors, +0x478 "sld1_ct_ground") in the human's frame: |2x|, |1.1y|, |1.3z| at most
    void UpdateBound();
    // the AI actor's side (+0x15c -> +0x1c)
    int AISide() const;
    int bodyLods[3] = {-1, -1, -1}, shadowLods[2] = {-1, -1}, headLods[3] = {-1, -1, -1};
    int headShadowLods[3] = {-1, -1, -1}, helmet = -1, gunLods[2] = {-1, -1};
    bool hasBodyLods = false, hasShadowLods = false, hasHeadLods = false, hasHeadShadowLods = false;
    bool hasHelmet = false, hasGunLods = false;
    int lod = 0, gunLod = 0;      // +0x19c, +0x1ac
    float alpha = 1;              // +0x47c (Init: 1; Activate / DeActivate: 0); CHuman::Render draws only above 0
    int effectors[4] = {-1, -1, -1, -1};  // +0x46c.. (UpdateBound)
    // CSoldier::InitInstance's collision bones (CollBone, +0x254, 0x2c each): two bone objects (+0, +4), the radius
    // (+0x24), the name (+0x28); entry 0 the CCFSoldierPhysics capsule ("sld1_ct_cervB" .. "sld1_ct_ground")
    struct CollBone {
        int a = -1, b = -1;
        float radius = 0;
        uint32_t name = 0;
    };
    CollBone collBones[11];
    // the bone table both CSoldier::InitInstance 0x119810 and CCivilian::InitInstance 0x102580 fill (entry 0's radius
    // is the CCFSoldierPhysics' +0x110, 0.3 for both)
    void SetupCollBones(ZeroWorld& w);
    // CPhysicalCharacter::TraceLine 0x30f410: when the segment passes within entry 0's radius (the physics capsule,
    // +0x110) of the capsule's axis, entries 1..10: the nearest (by the closest point's fraction along the segment)
    // whose axis passes within its radius; `hit` the segment's point at that fraction, `bone` the last entry matched
    bool TraceLine(const scene::Vec3& from, const scene::Vec3& to, scene::Vec3& hit, float& fraction,
                   const CollBone** bone) const;

protected:
    CInven* inventory = nullptr;  // +0x224 (owned by the soldier or shared with the team)
};

class CSoldier : public CHuman {
public:
    const char* Kind() const override { return "CSoldier"; }
    void InitInstance(ZeroWorld& w, const LevelCharacter& r);
    void SetInitialPosition(ZeroWorld& w, const scene::Vec3& p);  // 0x11b0a8
    void Init();                                                  // 0x11b288
    bool ResolveClosedEdges();  // CPhysicalCharacter::Evolve 0x30dab0; true when they moved him
    // CPhysicalCharacter::Evolve 0x30dab0 (CCFSoldierPhysics::Evolve 0x120710 runs it after the soldier's update
    // while ground snapping is on): gravity while not grounded, then a ray from 0.6 above to 0.5 below the position
    // (prone: under the cog) that moves the height toward the ground by at most 0.02 a step, then the closed edges.
    void EvolveCharacter(float dt);
    scene::Vec3 physicsPosition{100, 0, 0};  // +0x124, last collision step
    float fallMomentum = 0;   // CPhysics +0xc0 (the mass is 1 / +0x10: the momentum is the speed)
    bool grounded = false;    // +0x118
    int groundMisses = 0;     // +0x11c, steps without ground (above 2: not grounded)
    bool evolvedProne = false;  // +0x130
    void StepPastEdges(float dt);
    scene::Vec3 heldAt;        // where the closed edges have held him since heldFor seconds
    float heldFor = 0;
    bool longSteps = false;    // ... and they count every 1/15 s
    float edgeTime = 0;
    void Update(float dt) override;                               // 0x11b680
    // 0x1135d0: the animation queue advanced by dt (x the time scale), then the bone pose: the head node's
    // animation (and its blend), the head / weapon aim tweak, the overlays (+0x4b4 shoot, +0x4bc hit), the fade in
    // from the saved pose and the fade out into the next node; then the left arm's two-bone IK onto the gun
    // ("sld1_lf_wrist_IK" in "sld1_ac_gun_joint"), the overlays' time, UpdateMove
    void Tick(float dt);
    void PrepareDrawing() override;
    void EvaluateDrawing() override;
    void EvaluateVisualPose() override;
    void SkipIdles();    // 0x111240
    void ProcessIdle();  // 0x112110
    void CreateTransition(int from, int to, int turn, int turn2, float a, float b);  // 0x111378
    // 0x1165e8: the path from the current position through `points` (none while moving: false); shorter than 0.05
    // the idle and heading are only requested; else the start (move kind 0: the transition into the move posture's
    // idle) or the adjust steps (kind 1 short < 2 m, kind 2 `shortMove`)
    bool SetPath(const std::vector<scene::Vec3>& points, int move, int idle, const scene::Vec3& dir, bool shortMove) override;
    // 0x116bd0 (vtable 0x29c, from Tick): the waypoints passed, the turn towards the current one, then the start /
    // move / stop nodes chosen by the distance left (kind 0) or the adjust steps (kinds 1..3), the head's move scale
    void UpdateMove(float dt);
    void StopMoving() override;  // 0x1185f8 (vtable 0x18c)
    bool CornerFire(int slot);  // 0x11f910
    bool QueueCustomAnim(const char* name, int from, int to, bool blendIn, bool blendOut,
                         float* duration = nullptr);  // 0x11dd58 (duration: the clip's length)
    bool TriggerAnimation(int trigger, const scene::Vec3* secondaryTarget = nullptr);  // 0x11dac8
    int pendingToss = 0;
    scene::Vec3 tossDestination, tossVelocity;
    // CHumanScript::ThrowGrenade 0x2e17a8 passes no release point: the toss leaves from the hand (+0x240,
    // "sld1_ct_rt_wrist_eff")
    bool tossFromHand = false;
    bool IsSighted() const;  // 0x118940
    // Start a burst and resolve the explicitly aimed round against the supplied training target.
    // `blind`: the round is not resolved against the target (CWeapon::Use's last argument: FireBulletFX only)
    // `vehicleTarget`: the target actor is a vehicle (CAIVehicle; `target` null)
    bool FireWorldBurst(const scene::Vec3& aim, int rounds, float pause, float variance, bool throughSmoke,
                        CAISoldier* target = nullptr, bool blind = false, const CVehicle* vehicleTarget = nullptr);
    // 0x11cb70 (vtable 0x1ac; pause, aim, burst, TFiring, target, blind) for the primary weapon: the burst size and
    // pause of the always-aimed types drawn from the projectile stream, then FireWorldBurst with the aim variance.
    // `pause` is the caller's rate of fire: CAISoldier::ChooseROF 0x24c078 returns 0.0 for every soldier.
    bool FireGun(float pause, const scene::Vec3& aim, int burst, int firing, CAISoldier* target, bool blind,
                 const CVehicle* vehicleTarget = nullptr);
    bool IsFiring() const { return shootAnim != nullptr; }  // 0x11d5f8 (vtable 0x1bc)
    // CAITeamFireAction LogAttacksInFrustum 0x272db0: the weapon in hand's target (CWeapon::SetTarget 0x139c88) at
    // `aim` for one CWeapon::Use(1, target, true, false, false) 0x1376b0, then restored: one round's ammunition,
    // FireBulletLogic (the AI spheres and the hit roll at `target`) and FireBulletFX, with the burst's variance
    void FireRoundAt(CAISoldier& target, const scene::Vec3& aim);
    int BurstRoundsLeft() const { return worldBurst.roundsLeft; }        // +0x4c8
    bool BurstIsOver() const { return worldBurst.roundsLeft <= 0 && worldBurst.burstCooldown <= 0 && worldBurst.roundCooldown <= 0; }
    void EndBurst() { worldBurst.roundsLeft = 0; }  // (after the round that has just gone)
    void CutBurst() { worldBurst.roundsLeft = 0, worldBurst.burstCooldown = 0; }  // (and its sound; the next one may begin with the next round)
    bool RoundIsReady() const { return worldBurst.roundCooldown <= 0; }
    const scene::Vec3& BurstAim() const { return worldBurst.aim; }       // +0x4d8
    float aimVariance = 10;  // CHuman +0x200 (CHuman::CHuman: 10; SetAimVariance 0x108410 clamps to 0..100)
    // +0x644 on the carrier. Both actors belong to the current level.
    CSoldier* carried = nullptr;
    bool dropping = false;  // CAISoldier::IsDropping 0x24e2d8, CSoldier +0x648
    CSoldier* carrier = nullptr;
    float bodyBlendTime = -1;  // +0x64c, negative until the first paired track
    void Down();
    void ActivateRagdoll();  // 0x11b4d8 (with ResetRagdoll 0x11b600)
    enum class Approach { North, East, South, West };
    bool PickUp(CSoldier& other, Approach approach);
    bool PickUpForCinema(CSoldier& other);
    bool QueuePickup(CSoldier& other, const char* approach, bool flip);
    bool Deliver();
    void Revive();
    bool LowerBody(const char* riseName);
    void UpdateBody(float dt);  // 0x112ea0, called by the carrier
    void UpdateCasualty(float dt);
    // (carried or blending into the carry clip: the clip drives the bones)
    bool RagdollDrivesBones() const override { return CHuman::RagdollDrivesBones() && bodyBlendTime < 0; }
    void UpdateRagdoll(float dt) override;
    void PlayDamage();  // 0x119458
    // 0x119568 (scripted: a script's own casualty, whom the developer's protection does not cover)
    void ApplyDamageState(int damageState, bool scripted = false);
    float CalcETA(const scene::Vec3& /*to*/, int /*move*/) const { return 1.0f; }  // 0x11f810: 1 in this build
    void SetTweakDirection(int point, const scene::Vec3& dir, float speed);  // 0x11d658
    void ClearTweakDirection();                                             // 0x11d8d8
    scene::Vec3 GetCurTweakDirection() const;                               // 0x11d800
    bool IsTweakCleared() const;                                            // 0x11d908
    void SetOrientation(const scene::Vec3& dir);                            // 0x11d958
    void HandleEvent(uint32_t id, uint32_t arg) override;                   // 0x110a80
    // EquipWeapon 0x11f278 / UnEquipWeapon 0x11f378, and the crew-serve pair SoldierEqipCrewServe 0x11e528 /
    // SoldierUnEqipCrewServe 0x11e570 (the animation events 0x2f63f36b / 0xe2bf2560)
    bool EquipWeapon(CWeapon* weapon);
    bool UnEquipWeapon(CWeapon* weapon);
    // DropWeapon 0x11c5c8 (ActivateRagdoll: the hand weapon falls as a 15 kg box with the velocities from
    // `previous` over `dt`) and GrabWeapon 0x11c450 (null: the hand weapon back from the ground)
    void DropWeapon(const scene::Mat4* previous, float dt);
    void GrabWeapon(CWeapon* weapon = nullptr);
    // CSoldier::Update 0x11b680 (0x11bb10..0x11bc80): a US soldier off the ragdoll keeps a key-framed box (0.15)
    // between his head and feet while the physics time scale is exactly 0.1; otherwise it is removed
    void UpdateCharacterBox();
    int characterBox = -1;  // +0x218 (CHavokManager's character box handle)
    float deathHackTime = 0;  // +0x65c (Update 0x11b680: the ragdoll's time inside a moving dynamic cell)
    void UpdateDeathHack(float dt);
    void SoldierEqipCrewServe();
    void SoldierUnEqipCrewServe();
    bool HasStationaryWeapon() const;  // 0x489430 (vtable 0x1d4)
    // 0x11e820: the weapon onto "sld1_ct_thorA" (its "spine_null" on the thorax; none: identity)
    void PutBackWeapon(CWeapon* weapon);
    // 0x11f1f8: with no RPG in hand or holstered, the RPG goes onto the back as the holstered weapon
    void SetupRPG(CWeapon* rpg);
    // CSoldier::LoadSave 0x11fe30 (with CHuman::LoadSave 0x10ab40's inventory) for a checkpoint: the idle posture
    // (+0x1b8; 38 is saved as 2), the weapons in hand (+0x228), in slot 1 (+0x22c) and holstered (+0x230) by type with
    // their clips (+0x160), and the inventory (+0x224). During an RPG posture (26..31) with another weapon in hand
    // the hand and holster are saved swapped. A stationary weapon (the original saves its instance name and finds
    // it again) is kept as it is (kKeepWeapon)
    static constexpr uint32_t kKeepWeapon = 1;
    struct Gear {
        int idle = IDLE_STD;
        uint32_t type[3] = {};  // in hand, slot 1, holstered (0: none)
        int clip[3] = {};
        int inven[8] = {};
    };
    Gear SaveGear() const;
    void RestoreGear(const Gear& gear);
    // ReloadWeapon 0x11f470 (the weapon of the slot asked for): the US reload macro (not for grenade kinds 1..4), StopSound, the clip from the
    // inventory (taken from it unless a soldier without a team, the infinite rounds cheat or a cineractive keeps it;
    // the RPG always), the reload trigger queued (not for grenade kinds); false: no rounds (`low`: the last ones)
    bool ReloadWeapon(CWeapon* weapon, bool* low);
    // CProjectileManager::GrabGrenade 0x1918c8 for the RPG round: a clone of the RPG master's "projectile" onto
    // `parent` (identity); -1 without the master
    int GrabRPGRound(int parent, int* model) const;
    void GrabGrenade();   // 0x11e1b0 (the RPG reload's grab, onto Left_Grab_Bone)
    void PlaceGrenade();  // 0x11e128 (the held round onto the RPG's muzzle)
    // CWeapon::Use 0x1376b0 for the RPG from TossGrenade 0x11e330 (the fire trigger's release event)
    void UseRPG();
    int firing = 0;                    // +0x4e4 (FireGun's TFiring, ThrowGrenade's toss kind)
    int held = -1, heldModel = -1;     // +0x62c (the grabbed round in the hand; a clone of heldModel)
    // +0x62c / +0x630 for a toss (GrabGrenade 0x11e1b0 with +0x4e4 set): the grenade in the right hand from the
    // grab event to the toss, a clone of the item's grenade master object (+0x118). Nothing else releases it (the
    // grabbed CProjectile has no fuse), so a thrower downed before the toss keeps it in his hand
    int heldGrenade = -1, heldGrenadeModel = -1, heldGrenadeItem = 0;
    void GrabHandGrenade();
    CWeapon* crewServe = nullptr;      // +0x4e8 (vtable 0x1b4: the emplaced weapon to man)
    CWeapon* holstered = nullptr;      // +0x230 (the hand weapon EquipWeapon displaced)
    bool mannedWeapon = false;         // +0x4ec
    // 0x11a558 / 0x11a610: the radio's "phone" handset onto Left_Grab_Bone, back onto "phone_null"
    void GetRadio();
    void ReleaseRadio();
    // 0x11c7c8: a weapon of the type named `name` (CPropManager::CreateWeapon) into slot 0..2 (slot 1 only for
    // 0x34aa3671), owned by this soldier (CWeapon::ChangeOwner: on the gun joint), its clip full
    void SetupWeapon(ZeroWorld& w, const char* name, int slot);
    // 0x11f720 / 0x11f770: CCFSoldierPhysics +0x120 (CPhysicalWorld::Evolve 0x30fa70 steps a character only with it
    // set; CCFSoldierPhysics::Evolve 0x120710 calls the soldier's update), the scene manager's active flag
    void Activate();
    void DeActivate();
    const SoldierTables* tables = nullptr;
    uint32_t flags = 0, side = 0, role = 0;  // LevelCharacter flags, side, role
    int radio = -1;     // +0x654
    // the aim tweak (Ten Hammers' names)
    float hTweak = 0, vTweak = 0;        // +0x480, +0x484 (-1 .. 1: +-45 degrees)
    float hSpeed = 0, vSpeed = 0;        // +0x488, +0x48c
    bool detected = false;  // +0x45d, CAIThreat::Spot
    bool bHead = false, bTargetHead = false;  // +0x490, +0x491 (the head looks instead of the weapon aiming)
    scene::Vec3 targetDir;               // +0x494
    bool coverFire = false;  // +0x4a8, CMoveAndFire::OnMoving
    bool bClearTweaks = true, bTurnTweak = false;  // +0x4a0, +0x4a1
    float transitionBlend = 0;           // +0x4a4 (the s_Transitions60 weight)
    float moveBlend = 0;                 // +0x4b0 (a move node's anim2 weight)
    const scene::Animation* shootAnim = nullptr;  // +0x4b4
    float shootTime = 0;                 // +0x4b8
    const scene::Animation* hitAnim = nullptr;    // +0x4bc
    float hitTime = 0;                   // +0x4c0
    CWeapon* weapons[3] = {};            // +0x228.. (0 the weapon in hand, 1 the grenade launcher's, 2)
    float baseHitProbability = -1.0f, baseDamageProbability = -1.0f;
    float attackScoreModifier = 0;
    CoverModifiers coverModifiers;
    int reloadTrigger = -1;  // +0x4f4, action override for ReloadWeapon (0x11f470)
    int moveKind = 0;                    // +0x4ac (SetPath: 0 move, 1 short, 2 SetPath's bool, 3)
    bool moving = false;                 // +0x658 (SetPath .. StopMoving)

private:
    // What Tick's evaluation of the bones reads apart from the pose a fade starts from
    struct PoseInputs {
        HumanAnim head, next;  // (next: no animation, no node behind the head)
        const scene::Animation *tweakA = nullptr, *tweakB = nullptr, *shoot = nullptr, *hit = nullptr;
        float tweakT = 0, tweakBW = 0, shootT = 0, hitT = 0;
        bool far = false, headTweak = false, lowGrip = false;
    };
    void EvaluateBones(const PoseInputs& in, std::vector<scene::BonePose>& pose,
                       std::vector<scene::BonePose>& oldPose) const;
    PoseInputs visualInputs;  // of the last update, while visualDue
    bool visualDue = false;
    void UpdateFiring(float dt);  // 0x11d4f8
    void FireWorldBullet(bool playEffects, bool resolveTarget);
    struct WorldBurst {
        scene::Vec3 aim{};
        CAISoldier* target = nullptr;
        const CVehicle* vehicle = nullptr;  // (+0x4f0 when the target actor is a vehicle)
        float variance = 0;
        float roundCooldown = 0;
        float burstCooldown = 0;
        float pause = 0;
        int roundsLeft = 0;
        bool throughSmoke = false;
    } worldBurst;
    CInven ownedInventory;
};

// UpdateMove's start / stop turn (inlined there): the bin of the angle d (0 straight, 1 within +-45 degrees with the
// blend f in 5 degree steps, 2 / 3 left / right, 4 / 5 back left / right) and the blend f towards the bin's animation
void SoldierTurnBin(float d, int* turn, float* f);
// UpdateAlpha's step (0x109288): alpha towards target at 2 per second (rising: at least 0.2, at most the target;
// falling: at least the target), then below 0.0001 0 (the human is hidden) and at most 1
float HumanAlphaStep(float alpha, float target, float dt);
// the move posture's row of s_Start / s_Stop (the low rushes share MOVE_RSH's, the slow carry the carry's)
int SoldierMoveRow(int move);

class CCivilian : public CHuman {
public:
    enum { Stand = 0, Cower = 1, Kneel = 2, CoverRun = 2 };
    const scene::Animation* Clip(const char* key) const;
    void Play(int mode, const char* key, int idle);
    void Posture(int idle);
    // 0x103778 appends the clip between posture transitions, preserving the requested idle.
    void QueuePosture(int from, int to, float blend, float angle = 0);
    void SetTweakDirection(const scene::Vec3& dir, float speed);
    void ClearTweakDirection() { clearLook = true; }  // 0x103570
    bool IsTweakCleared() const;
    scene::Vec3 GetTweakDirection() const { return lookDir; }  // 0x1034d8
    scene::Vec3 GetCurTweakDirection() const;
    void EvaluateBody(float dt);
    float lookOffset = 0, lookSpeed = 0;  // +0x480, +0x484
    scene::Vec3 lookDir{};               // +0x488
    bool clearLook = true;               // +0x494
    bool QueueCustomAnim(const char* name, int from, int to, bool blendIn, bool blendOut, float* duration = nullptr);
    void UpdateMove(float dt);
    float CalcETA(const scene::Vec3& to, int move) const;
    bool female = false;  // +0x4cc, selects the travel cycle
    void Down();
    bool SetPath(const std::vector<scene::Vec3>& points, int move, int idle, const scene::Vec3& dir, bool shortMove) override;
    void StopMoving() override;
    const char* Kind() const override { return "CCivilian"; }
    const char* AnimationSoundPrefix() const override { return "Animation::anm_civ"; }  // 0x488828
    void InitInstance(ZeroWorld& w, const LevelCharacter& r);
    void Update(float dt) override;
    // 0x104580 / 0x1045d0: CHuman::Activate / DeActivate (alpha 0), CCFSoldierPhysics +0x120, the scene manager's
    // active flag, the AI actor's +0x64 bit 1
    void Activate();
    void DeActivate();
};

// GameSimWorld (0x80) + the objects it owns (GameSimWorld::AddObject keeps no list in this build: the port keeps them
// here so they live as long as the level)
class GameSimWorld {
public:
    struct Stats {
        int records = 0, created = 0, notPorted = 0;
        std::vector<std::string> seams;  // record tags met whose handling is not ported yet (once each)
    };
    void UpdatePropOcclusion(ZeroWorld& w, const LevelData& data, const scene::Vec3& eye);
    // LoadAll 0x1698b0 over the level's records
    void LoadAll(ZeroWorld& w, const LevelData& d, const std::vector<scene::AnimationSet>* sets);
    // A soldier made during the mission (CHUDCmd::HandleMsg(MAICASEVAC) 0x1f4660: new CSoldier, InitInstance of a
    // WLDSoldier descriptor): LoadAll's soldier record path
    CSoldier* SpawnSoldier(ZeroWorld& w, const LevelData& d, const LevelCharacter& r);
    std::vector<CPositionedAmbientSound> ambient;
    bool musicStarted = false;
    std::vector<std::shared_ptr<effects::ParticleEffect>> levelParticles;
    // Objects live until level teardown. Index each new object once, including
    // mid-mission spawns. Views must visit each subset in the original order.
    class ObjectList {
        std::vector<std::unique_ptr<CGameObject>> owned;
        std::vector<CAnimObject*> animated;
        std::vector<CHuman*> humans;
        std::vector<CAnimProp*> props;
    public:
        void push_back(std::unique_ptr<CGameObject> object);
        void clear();
        auto begin() const { return owned.begin(); }
        auto end() const { return owned.end(); }
        size_t size() const { return owned.size(); }
        const auto& Animated() const { return animated; }
        const auto& Humans() const { return humans; }
        const auto& AnimatedProps() const { return props; }
    } objects;
    CFlagManager flags;
    Stats stats;
};

// After the objects' update, before the particles: the ragdoll steps the synced updates asked for
// (CHuman::UpdateRagdoll), then the poses this machine publishes (CRagdoll::TakePublication), in the humans' order.
// The steps write only the local bodies and the bones the camera sees, so a platform may run them elsewhere.
// `longSteps`: one step a tick (CRagdoll::longFalls).
void UpdateCosmeticRagdolls(const std::vector<CHuman*>& humans, float dt, bool longSteps = false);
// The current mission's humans (GameSimWorld::ObjectList::Humans; null: none): a published pose names its body by
// the index there
void SetRagdollHumans(const std::vector<CHuman*>* humans);
// A published pose from the order stream (the host's, online)
bool ApplyRagdollPoseOrder(uint32_t human, uint32_t activation, bool carryReady,
                           const std::vector<scene::Mat4>& pose);

// The current mission's soldier spawner (SetupMission installs GameSimWorld::SpawnSoldier over its level); none:
// SpawnSoldier returns null
void SetSoldierSpawner(std::function<CSoldier*(const LevelCharacter&)> spawner);
CSoldier* SpawnSoldier(const LevelCharacter& r);

// The video camera (ZeroVideo::s_pVideo + 0xd0) CSoldier::Tick measures the LOD distance from (its position and
// zoom +0xbc); null: never far
void SetVideoCamera(const ZeroCamera* cam);
const ZeroCamera* GetVideoCamera();  // (the script's CCameraDirectionTrigger reads it too)
// CAnimHead::Setup's choice of the head skin surface in a head mesh: the first material whose first surface's name
// contains "head" (case-insensitive); none: the first material's first surface (`firstAsDefault`) or -1
int HeadSkinSurface(const scene::Scene& sc, int mesh, bool firstAsDefault);
// CUIMissionDataManager::GetMissionIndex(CSettings +0x1004), which UpdateHuman reads (the mission handler sets it)
void SetMissionIndex(unsigned index);

// AnimDatabaseManager::GetAnimationSet: the level's sets (FUN_0016b538 AddAnimationSet) by id. The soldiers' and the
// heads' tables point into the sets of the level before: they are made anew. (Not when the sets' address is another one:
// the next level's often lie exactly where those of the last one did.)
void SetAnimationSets(const std::vector<scene::AnimationSet>* sets);
void ForgetAnimationSets(const std::vector<scene::AnimationSet>* sets);  // before they are freed
void SetHeadTablesDirty();
const scene::AnimationSet* GetAnimationSet(uint32_t id);

}  // namespace fsw::game
