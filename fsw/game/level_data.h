#pragma once
// A level's objects as GameSimWorld::LoadAll 0x1698b0 consumes them: platform-neutral, one entry per world file
// record in file order. The PS2 loader (fsw/main/wld.cpp: the world memory file, fsw/main/mission_load.cpp: the
// pak's WldHeader) fills it; another platform's loader can fill the same structures.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "game/soldier_tables.h"
#include "scene/scene_math.h"

namespace fsw::game {

// A world record's type: its four characters, the first in the top byte ("SLDR" = 0x534c4452)
constexpr uint32_t LevelTag(const char (&s)[5]) {
    return uint32_t(uint8_t(s[0])) << 24 | uint32_t(uint8_t(s[1])) << 16 | uint32_t(uint8_t(s[2])) << 8 |
           uint32_t(uint8_t(s[3]));
}

struct LevelWorld {  // WLDWorld: CBuilding::InitInstance
    uint32_t meshCrc = 0;    // the level's world object (LoadMesh)
    uint32_t scriptCrc = 0;  // CScript::CreateScript
};

struct LevelBlock {  // WLDBlock: CSceneManager::InitBlock
    uint32_t nameCrc = 0;
    float value = 0;  // CLODObject +0xb0
};

struct LevelProp {  // WLDProp: CProp::InitInstance
    scene::Mat4 matrix;
    uint32_t nameCrc = 0, meshCrc = 0;
    float value = 0;  // CProp +0xb0
    int cellPrototype = -1;  // +0x48: the AI dynamic cell's prototype (CAICellmap::CreateDynamicCell), -1 none
    bool hasActor = false;
    float healthPercent = 100;
    bool degradable = false;
    bool removeCellOnBreak = false;
    bool ownGroup = false;  // WLDProp +0x59: CProp::InitInstance gives its bodies a new collision group
    bool pinned = false;  // WLDProp +0x5a
    bool helicopter = false;
    bool planeCrash = false;
};

struct LevelTriggerTerm {
    uint32_t name = 0;
    uint8_t flags = 0;  // negate 1, AND 2, OR 4
    uint32_t downTarget = 0;  // TRIG CDownTrigger, otherwise resolve by name
};

// Named actor behaviour. A stationary actor has no destination locator.
struct LevelActorMove {
    uint32_t name = 0, unit = 0, locator = 0, finishedScript = 0;
    bool invincible = false;
    MovePosture posture = MOVE_RUN;
    bool deactivate = false;
    uint32_t target = 0, fireMode = 0, reactionScript = 0;
    bool targetLock = false, startStatic = false;
    float staticDelay = 0;
    bool holdFire = false;
    uint32_t activationTrigger = 0;
    bool scriptedDown = false;
    bool moveToPoint = false, stayActive = false;
    bool teleport = false;
    bool technicalCrew = false;
    std::string coverFireClip;
    float coverFireStride = 0;
    float changeDelay = 0;
    std::vector<LevelTriggerTerm> triggers{};
    uint32_t patrolPath = 0;
    float waypointDelay = 0;
    bool loop = false, waitAndSee = false, animatedStop = false;
    bool easy = true, hard = true;
    std::vector<uint32_t> changeTargets{};  // CChangeBehavior::FindRandomBehavior, in descriptor order
    float downDelay = -1;  // active CChangeDescriptor with one down trigger
    // CFixedWeapon::ParseLine 0x2cb630: EmplacedWeapon (+0x46c, the CStationaryWeapon's instance name) and
    // FirePoint (+0x4c0, a spawn locator). The mortar keys are unused by every level. Kept out of the content
    // records (main/content.cpp) so the release guards in data/content-unify.txt stay valid.
    uint32_t emplacedWeapon = 0, firePoint = 0;
    // Also outside the content records:
    // CStatic::ParseLine 0x2cf648: UseRPG +0x300, RPGAmmo +0x304, RPGLoaded +0x308, ThrowGrenades +0x2ee,
    // ThrowImmediately +0x2ef, GrenadeTimer +0x2f0, GrenadeAmmo +0x2f4, GrenadePath +0x2f8 (a path), OutOfAmmo +0x350
    // (the behaviour OnOutOfAmmo changes to)
    bool useRPG = false, rpgLoaded = false, throwGrenades = false, throwImmediately = false;
    int rpgAmmo = 0, grenadeAmmo = 0;
    float grenadeTimer = 0;
    uint32_t grenadePath = 0, outOfAmmo = 0;
    // CBehavior::ParseLine 0x2dd890 (every behaviour): GrenadeRange +0x124 (constructor 10), GrenadeDelay +0x128,
    // GrenadeRunaway +0x1fc (the behaviour OnDetectGrenade changes to; none: duck), BulletProof +0x217
    float grenadeRange = 10, grenadeDelay = 0;
    uint32_t grenadeRunaway = 0;
    bool bulletProof = false;
    // COpforBehavior::ParseLine 0x2dbe50 / Setup 0x2db170 (CStatic, CMoveAndFire, CMoveAlongPath; CFireAndRetreat is not
    // in the PAL levels): a group Target (+0x2b8 set) gives the unit a new hostile mask (CHumanScript::SetThreatMask
    // 0x2e1f60, CAISoldier +0x44) when the behaviour is set up: TF_SOLDIERS 1, TF_OPFORS 2, TF_CIVILIANS 4,
    // "TF_SOLDIERS & TF_CIVILIANS" 5. TF_PLAYER, TF_US_NPC and named targets leave it (-1)
    int threatMask = -1;
    // a COpforBehavior (CStatic, CMoveAndFire, CMoveAlongPath): its Setup also sets the unit's +0x98 bit 17, which
    // keeps the soldier out of CAISoldier::SelfPreservation's take-cover reaction
    bool opforBehavior = false;
    // Reactivation +0x120, ReactTrigger +0x11c: CBehavior::OnActivate 0x2dd170 arms OnRecreate 0x2dd0f0 on the named
    // trigger. A behaviour whose script is not active (+0xc5: descriptor active = 0, started by a change or a
    // FinishedScript through Reset 0x2dd138) then goes back to OnPreActivate 0x2dcf50: its own UseTrigger terms
    // (kept in preActivate) start it again. An active one only keeps waiting, so it is kept for inactive ones only
    bool reactivation = false;
    uint32_t reactTrigger = 0;
    std::vector<LevelTriggerTerm> preActivate;
    // CBehavior::ParseLine 0x2dd890: Easy +0x214 / Hard +0x215 of every behaviour; CBehavior::OnActivateCallback
    // 0x2dd038 (the triggered start: UseTrigger) does not start one that is off for the profile's difficulty
    // (CRulesManager +0x34: 0 easy, 1 / 2 hard). The descriptors with their own easy / hard above keep those; these
    // are the others' (CStatic, CMoveToPoint, CDeadBehavior, CChangeBehavior, ...), outside the content records.
    // Cheat +0x216 (only with CScriptManager +0x19d) is 0 in every PAL actor descriptor.
    bool behaviorEasy = true, behaviorHard = true;
    // COpforBehavior::ParseLine 0x2dbe50: SwapWeapon +0x2ac, WeaponType +0x2a8, WeaponAmmo +0x2b0 (clips)
    bool swapWeapon = false;
    uint32_t weaponType = 0;
    int weaponAmmo = 0;
    // CDeadBehavior::ParseLine 0x2da678: ThrowDude +0x228, TargetPoint +0x224 (a spawn locator), Force +0x220
    bool throwDude = false;
    uint32_t targetPoint = 0;
    float force = 0;
};

struct LevelPermanentTrigger {
    uint32_t name = 0, target = 0;
    float delay = 0;
    bool value = false;
    std::vector<LevelTriggerTerm> triggers;
    bool easy = true, hard = true, update = false;
    bool active = true, cheat = false;
};

struct LevelReport {
    uint32_t name = 0, report = 0, reminder = 0;
    std::vector<LevelTriggerTerm> triggers;
};

struct LevelObjective {
    uint32_t name = 0, locator = 0, description = 0, brief = 0, state = 0;
    bool exclusive = false;
    std::vector<LevelTriggerTerm> triggers;
    bool active = true;
};

struct LevelResumeCinema {
    uint32_t name = 0;
    std::vector<LevelTriggerTerm> triggers;
};

// CActivateCasevac::ParseLine 0x2d2aa8 (the constructor's defaults: AmmoCount 1000000; FragCount, M4203Count and
// the smoke counts are parsed but CHUDCASEVACManager::Register 0x20f8d0 stocks only the rounds)
struct LevelCasevac {
    uint32_t box = 0, medic = 0;
    bool autoHeal = false;
    LevelTriggerTerm disable{};
    std::vector<LevelTriggerTerm> triggers;
    uint32_t ammoBox = 0;  // AmmoBox + "_inst" (CPropManager::FindGenericProp in Setup 0x2d23b8)
    int ammoCount = 1000000;
    bool autoRefill = false;
};

struct LevelLoss {
    uint32_t cinematic = 0;
    float delay = 0;
    std::vector<LevelTriggerTerm> triggers;
    bool immediate = true;
};

struct LevelWin {
    uint32_t nextLevel = 0;
    std::vector<LevelTriggerTerm> triggers;
};

struct LevelSavePoint {
    uint32_t box = 0;
    LevelTriggerTerm disable{};
    std::string label;
    bool easy = false, hard = false;
    std::vector<LevelTriggerTerm> triggers;
    uint32_t name = 0;
    bool active = true, cheat = false;
};

struct LevelStrikeCursor {
    uint32_t area = 0, target = 0;
    std::vector<LevelTriggerTerm> triggers;
};

struct LevelTriggeredCinema {
    uint32_t name = 0, box = 0, cinematic = 0, end = 0;
    bool event = false, mode = false, reset = false;
    std::vector<LevelTriggerTerm> triggers;
    uint32_t pause = 0;
    bool cursor = true;
    uint32_t root = 0;
    float delay = 0;
    bool saveAfter = false;
    uint32_t bravoCinematic = 0;
    bool reactivate = false, timedReactivate = false;
    float reactivateTime = 0;
    LevelTriggerTerm kill{};
    bool active = true;
};

struct LevelNoGo {
    uint32_t area = 0, cinematic = 0;
    bool permanent = false, eventCinematic = true;
    std::vector<LevelTriggerTerm> triggers;
    LevelTriggerTerm hide;
    uint32_t exitName = 0;  // Exit Cursor uses the same area and trigger list
};

struct LevelAnimationActivation {
    uint32_t name = 0, prop = 0;
    bool hidden = false;
    std::vector<LevelTriggerTerm> triggers;
};

struct LevelPhysicsActivation {
    uint32_t name = 0, prop = 0;
    bool doors = false;
    float force = 0;
    std::vector<LevelTriggerTerm> triggers;
};

struct LevelScriptedFlight {
    uint32_t name = 0, start = 0, end = 0;
    uint32_t type = 0;
    int count = 1;
    float interval = 0;
    bool randomized = false, invisible = false;
    std::vector<LevelTriggerTerm> triggers;
};

struct LevelCellEdge {
    uint32_t name = 0, point = 0;
    bool block = false;
    std::vector<LevelTriggerTerm> triggers;
};

struct LevelVehicleChange {
    uint32_t name = 0, unit = 0, target = 0;
    float delay = 0;
    std::vector<LevelTriggerTerm> triggers;
};

struct LevelVehicleBlowUp {
    uint32_t name = 0, unit = 0, wreck = 0, particles = 0, sound = 0;
    std::vector<LevelTriggerTerm> triggers;
    bool enabled = true;
};

struct LevelVehicleMove {
    uint32_t unit = 0;
    std::vector<LevelTriggerTerm> triggers;
    std::string stream;
    uint32_t name = 0, next = 0, manual = 0;
    bool enabled = true;
};

struct LevelVehicleEffect {
    uint32_t unit = 0, path = 0;
    std::vector<LevelTriggerTerm> triggers;
    float minWait = 0, maxWait = 0, minLength = 0, maxLength = 0;
    uint32_t name = 0;
    bool enabled = true, cease = false;
    bool group = false;  // path holds the side mask for group orders, otherwise the target name
};

struct LevelVehicleBMP {
    uint32_t unit = 0, name = 0, target = 0;
    std::vector<LevelTriggerTerm> triggers;
    float downTime = 5, fovDot = -1;  // CVehBMP constructor 0x2cfb30
    bool enabled = false;
};

struct LevelVehicle {
    LevelProp prop;
    uint32_t physicsTypeCrc = 0;
    uint16_t side = 0;
    float turnRate = 0;
    uint32_t weaponType = 0;
};

// CAIDynamicCellPrototype (the pak's table at WldHeader+0xf4, count +0x16c; 0xc each): a prop's AI footprint shape
struct LevelCellPrototype {
    struct Edge {  // 0x20
        scene::Vec3 a, b;    // +0, +0xc
        float parm = 0;      // +0x18
        uint32_t flags = 0;  // +0x1c
    };
    uint32_t nameCrc = 0;     // +0
    std::vector<Edge> edges;  // +4 count, +8 the records
};

// StaticPropDescriptor (WldHeader+0xf8, count +0x170; 0x18 each): CAICellmap::UpdateStaticProps' props, parts of
// the level's scene
struct LevelStaticProp {
    int node = -1;        // +0: the scene object (its world matrix places the footprint), -1 none
    int prototype = -1;   // +4
    std::optional<scene::Mat4> placement;  // PAL footprint without a local scene node
    float healthPercent = 100;  // +8: SetupBreakable(0, +8 * 0.01 * the health modifier, the modifier)
    float lod = 0;              // +0x10: CLODObject +0xb0
    bool degradable = false;    // +0x14: SetDegradable
    bool removeCellOnBreak = false;  // +0x17 bit 0: CGameObject +0xa0 bit 4
};

// SLDR +0x80..0x97, copied to CSoldier +0x66c by InitInstance (0x119810).
struct CoverModifiers {
    struct Values {
        float duckTime = 0, duckChance = 0, attackWindow = 0;
    };
    Values underFire, engaged;
};

struct LevelCharacter {  // WLDSoldier (CSoldier::InitInstance) and WLDCivilian (CCivilian::InitInstance)
    scene::Mat4 matrix;
    uint32_t nameCrc = 0, meshCrc = 0, headCrc = 0;
    uint32_t flags = 0;  // soldiers: bits 0..2 team, 26..31 AI flags
    uint64_t soldierAIFlags = 0;
    uint32_t side = 0;   // soldiers: 0 US (+0x54); civilians: +0x4c (u16)
    uint32_t role = 0;   // soldiers: 4 carries the radio
    uint32_t scriptCrc = 0;
    // soldiers: the weapon (+0x60, CSoldier::SetupWeapon slot 0), its clips (+0x64, SetupAmmo), the grenade / second
    // weapon (+0x68: SetupWeapon slot 1 when it is 0x34aa3671, SetupGrenades), the grenades (+0x6c), active at the
    // start (+0x98: Activate, else DeActivate)
    uint32_t weaponCrc = 0, grenadeCrc = 0;
    int32_t clips = 0, grenades = 0;
    float baseHitProbability = -1.0f, baseDamageProbability = -1.0f;
    float attackScoreModifier = 0;
    CoverModifiers coverModifiers;
    bool active = true;
    std::string humanName;  // soldiers: +0xa0 (CHuman +0xdc)
};

struct LevelWeapon {  // WLDWeapon (0x18): CPropManager::AddWeaponDescriptor, CWeapon::InitInstance
    uint32_t typeCrc = 0;  // +0: the weapon's name ID (CPropManager::FindWeapon, CWeapon +0x168)
    uint32_t meshCrc = 0;  // +4: LoadMesh
    float rate = 0;        // +8: rounds per minute (CWeapon +0x148 = 60 / rate)
    float coverDamageScale = 0, hitProbabilityScale = 1;
    uint32_t v14 = 0;
};

struct LevelStationaryWeapon {
    scene::Mat4 matrix;
    uint32_t name = 0;
    LevelWeapon weapon;
};

struct LevelFlag {
    scene::Vec3 origin, direction;
    int columns = 0, rows = 0;
    float spacing = 0;
    bool banner = false;
    uint32_t texture = 0;
};

struct LevelSpawn {  // WLDSpawn (SPWN, 0x50): CScriptManager::AddSpawnLocator(matrix, name)
    scene::Mat4 matrix;
    uint32_t nameCrc = 0;  // +0x40
};

struct LevelExplosionTrigger {
    uint32_t name, origin;
    float radius;
    int type;
};

struct LevelTimerTrigger {
    uint32_t name;
    float seconds;
    bool repeat;
};

struct LevelDetectedTrigger {
    uint32_t name, actor;
};

struct LevelBulletTrigger {
    uint32_t name, actor;
    int sideMask, type;
    float distanceSquared;
};

struct LevelStressTrigger {
    uint32_t name, actor;
    float threshold;
};

struct LevelEngagedTrigger {
    uint32_t name, actor, mode;
};

struct LevelCoverTrigger {
    uint32_t name, actor;
    float threshold;
};

struct LevelSeeTrigger {
    uint32_t name, observer, selector;
};

struct LevelProximityTrigger {
    uint32_t name, origin, selector;
    float radius;
};

struct LevelManualTrigger {
    uint32_t name;
    bool initial;
};

struct LevelOccluder {
    scene::Mat4 transform;
    scene::Vec3 halfExtent;
    float radius;
};

struct LevelTriggerBox {
    scene::Mat4 transform;
    uint32_t nameCrc = 0;
    uint32_t selectorCrc = 0;
    float halfX = 0;
    float halfZ = 0;
};

struct LevelPath {  // WLDMultiPath (MPAT): CMultiPath::ParseAndCreate 0x2e28e0
    uint32_t nameCrc = 0;                         // +0
    std::vector<scene::Mat4> waypoints;           // +0xc: +4 of them, 0x40 each ("waypoint1".., in order)
    std::vector<std::pair<int, int>> links;       // then +8 of them: {from, to}
};

// WLDEmitter (EMT2, 0x170): CEmitter::ParseAndCreate 0x2b61b0 (the fields the emitters read; fsw/effects/ambient.h)
struct LevelEmitter {
    scene::Mat4 transform;       // +0x00; birds use the basis and origin
    uint32_t nameCrc = 0;         // +0x40
    uint32_t type = 0;            // +0x44 (birds 0xab143d32, paper 0x965fe14b, leaves 0xc8459f07, flies 0xe847f01e)
    float dims[3] = {0, 0, 0};    // +0x48 half width, height, half depth
    float scale = 1.0f;           // +0x54
    std::string meshes;           // +0x58 (0x100 bytes, "a;b,c")
    int count = 0;                // +0x158
    float interval = 0;           // +0x15c
    float rgba[4] = {1, 1, 1, 1}; // +0x160
};

struct LevelParticle {  // WLDParticleEffect (PRTC), 0x2a8118
    scene::Mat4 transform;
    uint32_t descriptor;
    int collisions;
    float particleCollisions, wind;
    uint32_t windType;
};

struct LevelAmbientSound {
    scene::Vec3 position;
    uint32_t cue;
    float nearRadius, farRadius, interval, variation, range;
    bool radial, timed, limited, once, complex;
};

struct LevelEntry {
    enum Kind : uint8_t {
        World, Block, Prop, Soldier, Civilian, Weapon, Spawn, Path, AmbientSound, Music, Wind, Emitter, Particle, Light, TriggerBox, ManualTrigger, AnimatedProp, Flag, StationaryWeapon, OcclusionColour, NoBehavior, Other
    } kind = Other;
    int index = -1;    // into the vector of that kind
    uint32_t tag = 0;  // Other: the record's type, for the not-yet-ported list (FourCC, first character high)
};

// The level's static collision mesh (CHavokManager::Setup 0x184110 builds an hkMeshShape over it, with the
// level.mopp bounding-volume code on top: the port builds its own tree, fsw/game/physics). One subpart: vertices
// and triangles {three vertex indices, material}; the material's top 4 bits are the surface class CHavokUtils::CastRay
// looks at (0xb and 0xe: shoot-through).
struct LevelCollision {
    struct Triangle {
        uint16_t v[3] = {0, 0, 0};
        uint16_t material = 0;
    };
    std::vector<scene::Vec3> vertices;
    std::vector<Triangle> triangles;
    // the header's third word (CHavokManager +0x9c / +0xac): the entries the object table (+0xa4) holds before
    // AddShapeObjectToLut 0x187708 appends the bodies' objects (Train1: 912)
    uint32_t objectTableBase = 0;
    std::vector<uint32_t> objectCrcs;  // names in the install's TRI object table
};

// The level's Havok descriptors (WldHeader +0xc4 / +0xc8, counts +0x13c / +0x140), platform-neutral: a rigid body
// (ZeroHavokRBDescriptor, 0xb0) is the list of its primitives (ZeroHavokPRDescriptor, 0x74), each a box, a sphere or a
// convex hull with its transform in the body. CHavokManager::CreateHKFromObject makes a body for each object of a
// building's / prop's tree whose name CRC and template CRC match a body descriptor.
struct LevelHavokShape {        // ZeroHavokPRDescriptor
    uint32_t nameCrc = 0;       // +0 (the body's list names it)
    float mass = 0;             // +4
    int material = 0;           // +0xc (the shape's user data: material << 12)
    scene::Mat4 transform;      // rows +0x1c / +0x28 / +0x34 (the hkTransform's columns), translation +0x10
    int type = 0;               // +0x40: 0 box, 1 sphere, 3 convex vertices
    scene::Vec3 halfExtents;    // +0x44 (box)
    float radius = 0;           // +0x50 (sphere)
    std::vector<scene::Vec3> vertices;           // +0x54 count, +0x5c (12 bytes each)
    std::vector<std::array<float, 4>> planes;    // +0x58 count, +0x60 (n, w: n . p + w <= 0 inside)
    uint32_t bodyCrc = 0;       // +0x64 (the body descriptor's template CRC, +0x84)
};
struct LevelHavokBody {         // ZeroHavokRBDescriptor
    scene::Mat4 matrix;         // +0 (the body's matrix without an object)
    uint32_t id = 0;            // +0x40
    std::vector<uint32_t> shapes;  // +0x48 count, +0x4c the primitives' name CRCs
    float mass = 0;             // +0x58
    uint32_t objectCrc = 0;     // +0x80 (the object's name CRC)
    uint32_t templateCrc = 0;   // +0x84 (CreateHKFromObject's template CRC)
};

// CRagdollSkeleton::Load selects one template from the level's body and constraint tables.
// Both anchors and both pairs of joint axes are in the respective body's local space.
struct LevelRagdoll {
    struct Joint {
        struct End {
            size_t body = 0;  // index in bodies, not in the full level table
            scene::Vec3 pivot, axis, plane;
        };
        struct Range { float min = 0, max = 0; };  // radians
        End a, b;
        bool hinge = false;
        Range hingeAngle, twist, cone, plane;
        // Motor frames relative to end B. The neck has only a carry target.
        std::optional<scene::Mat4> target, carryTarget;
    };
    std::vector<size_t> bodies;  // indices in LevelData::havokBodies
    std::vector<Joint> joints;
};

// The level's static light tree (CLightTree::Load 0x30b560 over the "level.ltr" memory file): a kd-tree over the
// static geometry's primitives that CSceneManager::UpdateLights asks for the primitives a dynamic light reaches
// (CLightTree::CollectSphere 0x30b4c0)
struct LevelLightTree {
    struct Segment {  // CLightSegment (0x1c)
        int mesh = -1, prim = -1;  // the ZeroRenderDescriptor (Scene mesh / primitive); -1: none (never collected)
        scene::Vec3 min, max;      // its box
    };
    struct Node {  // CLightNode (0x10)
        bool leaf = false;
        bool axisX = false;       // split on x (else z)
        float split = 0;
        int child[2] = {-1, -1};  // below / above the split
        std::vector<int> segments;  // leaf: the segments
    };
    std::vector<Segment> segments;
    std::vector<Node> nodes;  // nodes[0] = the root
};

// A placed light of the world file (LGHT, GameSimWorld::LoadAll): CSceneManager::CreateStaticLight (anim 0) or
// CreateAnimLight (anim 1 fire / 2 broken, between the two colours), kept alive by LoadAll's reference
struct LevelLight {
    scene::Vec3 pos;
    float colour[4] = {0, 0, 0, 0};   // +0xe / +0xd / +0xc / +0xf bytes / 255 (r g b a)
    float colour2[4] = {0, 0, 0, 0};  // +0x1a / +0x19 / +0x18 / +0x1b
    float radius = 0;                 // +0x10
    int anim = 0;                     // +0x14
};

struct LevelData {
    std::vector<std::string> names;  // the world file's name list (CalcStrCRC'd so InvertCRC knows them)
    std::vector<LevelEntry> entries;
    std::vector<LevelWorld> worlds;
    std::vector<LevelBlock> blocks;
    std::vector<LevelProp> props;
    std::vector<LevelCharacter> soldiers, civilians;
    std::vector<LevelWeapon> weapons;
    std::vector<LevelFlag> flags;
    std::vector<LevelStationaryWeapon> stationaryWeapons;
    uint32_t occlusionColour = 0xff000000;
    std::vector<LevelSpawn> spawns;
    std::vector<LevelExplosionTrigger> explosionTriggers;
    std::vector<LevelTimerTrigger> timerTriggers;
    std::vector<LevelDetectedTrigger> detectedTriggers;
    std::vector<LevelBulletTrigger> bulletTriggers;
    std::vector<LevelStressTrigger> stressTriggers;
    std::vector<LevelEngagedTrigger> engagedTriggers;
    std::vector<LevelCoverTrigger> coverTriggers;
    std::vector<LevelSeeTrigger> seeTriggers;
    std::vector<LevelProximityTrigger> proximityTriggers;
    std::vector<LevelManualTrigger> manualTriggers;
    std::vector<LevelTriggerBox> triggerBoxes;
    std::vector<LevelOccluder> occluders;
    std::vector<LevelPath> paths;
    std::vector<LevelParticle> particles;
    std::vector<LevelEmitter> emitters;  // EMT2
    std::vector<LevelLight> lights;  // LGHT
    LevelLightTree lightTree;
    std::vector<LevelAmbientSound> ambientSounds;
    uint32_t musicCue = 0;
    std::vector<int> winds;  // WIND: the wind's direction in degrees (GameSimWorld::LoadAll -> CreateAmbientWind)
    std::vector<LevelActorMove> actorMoves;
    std::vector<LevelNoGo> noGo;
    std::vector<LevelSavePoint> savePoints;
    std::vector<LevelTriggeredCinema> triggeredCinemas;
    std::vector<LevelStrikeCursor> strikeCursors;
    std::vector<LevelWin> wins;
    std::vector<LevelCasevac> stations;
    std::vector<LevelLoss> losses;
    std::vector<LevelReport> reports;
    uint32_t overallDescription = 0;
    std::vector<LevelObjective> objectives;
    std::vector<LevelResumeCinema> resumeCinemas;
    std::vector<LevelPermanentTrigger> permanentTriggers;
    std::vector<LevelAnimationActivation> animationActivations;
    std::vector<LevelPhysicsActivation> physicsActivations;
    std::vector<LevelScriptedFlight> scriptedFlights;
    std::vector<LevelCellEdge> cellEdges;
    std::vector<LevelVehicleChange> vehicleChanges;
    std::vector<LevelVehicleBlowUp> vehicleDestructions;
    std::vector<LevelVehicleMove> vehicleMoves;
    std::vector<LevelVehicleEffect> vehicleEffects;
    std::vector<LevelVehicleBMP> vehicleBMPs;
    std::vector<LevelProp> animatedProps;  // CAnimProp root transforms in creation order
    std::vector<LevelProp> recon;  // APRP reconchopper
    std::vector<LevelVehicle> vehicles;  // VHCL (an Other entry)
    std::vector<uint8_t> cellMap;  // level.cell, CAICellmap's portable input
    uint64_t navigationVersion = 0;
    std::vector<LevelCellPrototype> cellPrototypes;
    std::vector<LevelStaticProp> staticProps;
    std::vector<LevelStaticProp> staticPropObjects;  // the pak's static props with a scene object (their health)
    // SetupLighting 0x16b780: the level's ambient, sun colour and sun direction
    scene::Vec3 ambient{}, sunColour{}, sunDirection{};
    LevelCollision collision;
    std::vector<LevelHavokBody> havokBodies;
    LevelRagdoll ragdoll;
    std::vector<LevelRagdoll::Joint> hinges;  // prop endpoints index havokBodies
    std::vector<LevelHavokShape> havokShapes;
};

}  // namespace fsw::game
