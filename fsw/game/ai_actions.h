#pragma once
// The AI's actions for move orders (C:/FSW/FSW/AI/Actions, SLES_531.14), ported:
//
//   CAIAction 0x28eea8 (+0x10 flags: bit 1 finished, 2 suspended, 4 late setup done, 5 "wait for late setup", 6,
//                                  7 / 8 inherited by sub-actions, 10 queued; +0xc start step, +0xe end step,
//                                  +8 the actor): Setup 0x28ef58 (the actor's NotifyActionAdded; flags & 0xfffff805
//                                  | 1; a start step suspends), LateSetup 0x28f148, Finish 0x28f188 (UnQueue, bit 1),
//                                  Update 0x28f1b8 (nothing while suspended; the actor must be active; a dead actor
//                                  finishes it), Suspend / Resume, Signal 0x28f290, DeferStart 0x28f318
//   CAICompoundAction 0x48cae8 (+0x18 sub-actions, head first; +0x20 flags): AddSubAction 0x28fd18, Update 0x28fdd0
//                                  (every unfinished sub-action's Update; all finished (and the late setup done when
//                                  bit 5 asks for it): Finish), Finish 0x28fed0 (the unfinished ones finished, all
//                                  deleted)
//   CAISequenceAction 0x48cab0 (+0x24 the step): Setup 0x2a2bf8 (step 0), AddSubAction 0x2a2c28 (the sub-action's
//                                  DeferStart(start, step)), Update 0x2a2d48 (the sub-actions of the current step
//                                  resumed; none left of it: the next step)
//   CAITeamMoveFormationAction 0x49bd88 (0x1d8): Setup 0x275718, Setup_DataAndDir 0x2752c8, Update_DirDist 0x275f70,
//                                  Setup_Formations 0x275360, LateSetup 0x275a40 (below MOVEFORMATION_
//                                  MINDISTFORHANDSIGNAL no hand signal; Setup_Movement 0x275c10: CAIFormation::Assign
//                                  by role, per soldier ChooseStopPosture and a CAISoldierPathAction to its slot),
//                                  Update 0x2762b8 (first the team avoider; waits while the squad leader's or the
//                                  team leader's gesticulator is busy; the hand signal tick; then the sequence and
//                                  the avoider's clock), Finish 0x2760b0 (the team's formation, position and
//                                  direction; MAIMoveActionDone), GetPathAction 0x2764c0, ClearToMove 0x49c848
//   CAITeamAvoider (+0x10c): Setup 0x2a3238 (a CAIRoute per soldier: its slot's position and facing, the target,
//                                  the soldier's position; priority 1000 - distance to the target
//                                  (CalculatePriority 0x2a2f80), sorted, highest first (CList<CAIRoute>::InsertSorted
//                                  0x4a0438); SingleFileNeeded 0x2a31a8 is always true, so every route gets a lead-off
//                                  for each route before it, and CalculateStallTime 0x2a3058 makes each route wait
//                                  0.5 s longer than the longest wait before it (CalculateETA 0x2a2e98 = CSoldier::
//                                  CalcETA, 1 in this build, is not used for single file); the path actions get the
//                                  others' slots as obstacles), Update 0x2a31f8 (the clock +0xb4 += dt x the physics
//                                  time scale), ClearToMove 0x2a3150 (the clock has reached the route's stall time)
//   CAISoldierPathAction 0x48c9c8 (0xb8): Setup 0x261d80, LateSetup 0x2616d8, Update 0x262138 (waits for the soldier
//                                  to be idle and the team action's ClearToMove, then FindPath 0x261728; later
//                                  CanReachNextWaypoint 0x262030: 10 times blocked for 0.5 s gives up), FindPath
//                                  (CAIPathfinder::Pathfind from the soldier's feet to the slot, then a
//                                  CAISoldierMoveAction over the path's points), Finish 0x261d08
//   CAISoldierMoveAction 0x49b958 (0x4c): Setup 0x260e58, LateSetup 0x260d58 (CAISoldier::SetPath 0x2475f0: the stop
//                                  facing +0xf4, then CSoldier::SetPath), Update 0x261008 (finished when the soldier
//                                  is idle with no waypoint left), Finish 0x261258 (StopMoving)
//   CAIFormation (0xb8 inside the action at +0x64): Setup 0x2907c8 (the type's standard offsets turned to the
//                                  direction, the facings = the direction), Assign 0x2908d8 / Assign_Role 0x290b00
//                                  (slot = role - 1; the squad leader to slot 3 when free)
//   CAIFormationManager::Setup 0x2980f8 (the 9 x 5 standard offsets), GetStandardOffset 0x298500
//   CAIPathfinder::Pathfind 0x28cb10: both points in cells; CanShort 0x28bea8 (heights within 2 and
//                                  LineCellCollides from the start's cell clear) returns the two endpoints.
//                                  The cell graph search and path tightening are in ai_pathfinder.cpp.
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "game/objects.h"
#include "game/target_cursor.h"
#include "scene/scene_math.h"

namespace fsw::game {

class CAISoldier;
class CAITeam;
class CAICellEdge;

// The actor an action belongs to (CAIActor: CAISoldier / CAITeam). Only what the move actions use.
struct AIActorRef {
    CAISoldier* soldier = nullptr;
    CAITeam* team = nullptr;
};

class CAIAction {
public:
    enum Flags : uint32_t {
        kFinished = 2, kSuspended = 4, kAtomic = 8, kLateSetupDone = 0x10, kWaitLateSetup = 0x20, kNoStep = 0x40,
        kBackground = 0x80, kPreserveOnCancel = 0x100, kPreserveOnLateSetup = 0x200, kQueued = 0x400
    };
    virtual ~CAIAction();  // 0x28eed8 (the actor's NotifyActionRemoved, slot 39)
    bool Setup(AIActorRef actor, uint16_t start, uint16_t end);  // 0x28ef58
    static void CancelActions(std::vector<CAIAction*>& actions, const CAIAction* except, bool preserve);
    // One walk of the actor's list in order (KillActions 0x28f7c0, FinishLateKillActions 0x28f738): every action
    // listed when the walk starts and still listed when it is reached gets Finish(false) once if `eligible`. A
    // Finish can remove others from the list (a compound's children) or refuse (CAITeamPickupAction 0x276a00 keeps
    // a lift alive), so the walk never comes back to an action it has passed.
    static void FinishEach(std::vector<CAIAction*>& actions, bool (*eligible)(const CAIAction&, const void*),
                           const void* context);
    void Queue();                                                 // 0x28f028
    virtual void LateSetup();                                     // slot 21 (0x28f148)
    virtual bool Update(float dt);                                // slot 15 (0x28f1b8): false when finished
    virtual void Finish(bool cancelled);                          // slot 2 (0x28f188)
    virtual void Suspend() { flags |= kSuspended; }               // slot 3
    virtual void Resume() { flags &= ~uint32_t(kSuspended); }     // slot 4
    virtual void DeferStart(uint16_t by, uint16_t step);          // slot 20 (0x28f318)
    virtual bool ClearToMove(CAISoldier*) { return true; }        // slot 26 (CAISequenceAction 0x4a02c0: true)
    virtual bool IsMove() const { return false; }                 // slot 8 (0x49ea60; CAIActor::IsReadyToSave)
    virtual bool IsFire() const { return false; }                 // slot 9 (0x49ea68)
    // slot 19 (0x28f290; CAISequenceAction::Signal 0x2a2d28 the same): a sequence's step reached the action's end
    // (finished, cancelled) or its start (resumed); true when it was one of them (or step 0)
    virtual bool Signal(uint16_t step);
    bool Finished() const { return (flags & kFinished) != 0; }

    uint16_t start = 0, end = 0;  // +0xc, +0xe
    uint32_t flags = 2;           // +0x10 (the constructor: finished until Setup)
    AIActorRef actor;             // +8

private:
    std::vector<CAIAction*> m_suspended;  // +0, newest suspension first
};

class CAICompoundAction : public CAIAction {
public:
    bool Setup(AIActorRef a, uint16_t s, uint16_t e) { cflags &= ~3u; return CAIAction::Setup(a, s, e); }  // 0x28fcc8
    virtual void AddSubAction(std::unique_ptr<CAIAction> a);  // slot 24 (0x28fd18)
    virtual void MidSetup() { cflags |= 1; }                  // slot 23 (0x28fd08)
    bool Update(float dt) override;                           // 0x28fdd0
    void Finish(bool cancelled) override;                     // 0x28fed0
    bool SignalAll(uint16_t step);                            // slot 25 (0x290010): Signal to every sub-action
    std::vector<std::unique_ptr<CAIAction>> subs;             // +0x18 (front = the list head: the last added)
    uint32_t cflags = 0;                                      // +0x20
};

class CAISequenceAction : public CAICompoundAction {
public:
    bool Setup(AIActorRef a, uint16_t s, uint16_t e) { step = 0; return CAICompoundAction::Setup(a, s, e); }  // 0x2a2bf8
    void AddSubAction(std::unique_ptr<CAIAction> a) override;  // 0x2a2c28
    void DeferStart(uint16_t by, uint16_t step) override;      // 0x2a2c78
    void Resume() override { step = start; CAIAction::Resume(); }  // 0x2a2d00
    bool Update(float dt) override;                            // 0x2a2d48
    uint16_t step = 0;                                         // +0x24
};

class CAISoldierSelfPreservationAction final : public CAISequenceAction {
public:
    bool IsFire() const override { return true; }  // 0x49ba98
    bool Setup(CAISoldier& soldier);
    bool Update(float dt) override;
    void Finish(bool cancelled) override;

    enum Phase { Wait, Choose, TakingCover, Reposition, Moving, Pinned, Engage, Watch, Duck, Sheltering, Recover };
    float recovery = 0;
    Phase phase = Wait;
    float delay = 0;
    bool unobserved = false;
};

class CAISoldierFireAction : public CAISequenceAction {
public:
    bool IsFire() const override { return true; }  // 0x49b878
    bool Setup(CAISoldier& soldier, const scene::Vec3& point, float cosine, bool launcher);
    void LateSetup() override;
    bool Update(float dt) override;

private:
    scene::Vec3 destination;
    float cone = -1.5f;
    bool launcher = false;
};

class CAISoldierGrenadeAction : public CAIAction {
public:
    scene::Vec3 destination, velocity;
    scene::Vec3 direction;
    int item = 1, slot = 4;
    bool started = false;
    bool fromHand = false;  // CHumanScript::ThrowGrenade: no release point (the hand at the toss event)
    void LateSetup() override;
    bool Update(float dt) override;
    void Finish(bool cancelled) override;
};

// CAISoldierAnimAction (0x44; CHumanScript::PlayAnimation 0x2e1a88 makes it): a script's custom clip on a soldier or a
// civilian as an AI action, so the actor is busy (CBusyTrigger) for the clip's length. Setup 0x2544b0 (clip name,
// facing, from / to postures, blend in / out, rate: +0x3c, +0x28, +0x34 / +0x38, +0x40 bits 2 / 3, +0x1c; bit 4 the
// custom kind, bit 0 "facing reached" when there is no facing), LateSetup 0x2545d8 (the human's QueueCustomAnim
// (vtable 0x244: CSoldier 0x11dd58 / CCivilian 0x103778) gives the clip's length x the rate into +0x18; refused:
// Finish), Update 0x2546a0 (the scanner turned to the facing once, then waits until the facing is within 0.05 on
// every axis; the custom kind waits while the human moves; LateSetup; then the length counts down by dt, Finish at
// 0). The TTriggerAnim kind (Setup 0x2543d0, vtable 0x234) has no caller live in PAL (Civilian3) and is not here.
class CAISoldierAnimAction : public CAIAction {
public:
    bool Setup(CAISoldier& s, const char* clip, const scene::Vec3* facing, int from, int to, bool blendIn,
               bool blendOut, float rate);
    void LateSetup() override;
    bool Update(float dt) override;

    float duration = 0;      // +0x18
    float rate = 1;          // +0x1c
    scene::Vec3 facing;      // +0x28
    int from = 0, to = 0;    // +0x34, +0x38
    std::string clip;        // +0x3c
    uint32_t bits = 0;       // +0x40 (1 facing reached, 2 scanned, 4 blend in, 8 blend out, 0x10 custom clip)
};

class CAISoldierMoveAction : public CAIAction {
public:
    bool IsMove() const override { return true; }  // 0x49b948
    // 0x260e58 (soldier, points, facing, move posture, idle posture, the sequence asking ClearToMove, start, end,
    // short move)
    bool Setup(CAISoldier& s, const std::vector<scene::Vec3>& points, const scene::Vec3& facing, int move, int idle,
               CAIAction* seq, uint16_t start, uint16_t end, bool shortMove);
    void LateSetup() override;  // 0x260d58
    bool Update(float dt) override;
    void Finish(bool cancelled) override;
    CAISoldier* soldier = nullptr;    // +0x18
    std::vector<scene::Vec3> points;  // +0x1c
    CAIAction* seq = nullptr;         // +0x24
    scene::Vec3 facing;               // +0x28
    int move = 0;                     // +0x34
    int idle = 0;                     // +0x38
    bool shortMove = false;           // +0x3c
    float wait = 0;                   // +0x44
};

class CAISoldierPathAction : public CAISequenceAction {
public:
    bool IsMove() const override { return true; }  // 0x49b9a0
    // 0x261d80 (the delay first: the original's float argument) soldier, destination, facing, move posture, idle
    // posture, start, end, flag 1 (skip CanShort), the sequence asking ClearToMove, flags 2..7 (bits 2..7 of +0xb4)
    bool Setup(float delay, CAISoldier& s, const scene::Vec3& dest, const scene::Vec3& facing, int move, int idle,
               uint16_t start, uint16_t end, bool noShort, CAIAction* seq, uint32_t bits);
    void LateSetup() override;  // 0x2616d8
    bool Update(float dt) override;
    void Finish(bool cancelled) override;
    void FindPath();             // 0x261728
    void AvoidOtherSoldiers();
    void AdjustPathForObstacles();
    struct Obstacle {
        scene::Vec3 pos, direction;  // preferred side for circles, full extent for zones
        float along = 0;
        bool used = false;
        bool zone = false;
        size_t sibling = size_t(-1);
        static constexpr float radius = 0.7f;
        scene::Vec3 Rear() const;
        bool Contains(scene::Vec3 point) const;
    };
    std::vector<Obstacle> obstacles;  // +0x98
    bool CanReachNextWaypoint();  // 0x262030
    CAISoldier* soldier = nullptr;  // +0x28
    scene::Vec3 dest;               // +0x2c
    scene::Vec3 facing;             // +0x80
    int move = 0, idle = 0;         // +0x8c, +0x90
    CAIAction* seq = nullptr;       // +0x94
    int state = 0;                  // +0xa0 (0 waiting, 1 moving)
    float blocked = 0;              // +0xa8
    int blockedCount = 0;           // +0xac
    float delay = 0;                // +0xb0
    uint32_t bits = 0;              // +0xb4
    std::vector<scene::Vec3> path;  // +0x38 (CAIPath's point list)
};

// CAIFormationManager (gp-0x4cc0): the formation types' standard slot offsets (x sideways, z ahead)
struct CAIFormationManager {
    static const scene::Vec3 kOffsets[9][5];  // Setup 0x2980f8
    // 0x298500: the offset of `slot` turned to `dir` (x' = dir.x z + dir.z x, z' = dir.z z - dir.x x; mirrored: -x)
    static scene::Vec3 GetStandardOffset(int type, int slot, const scene::Vec3& dir, bool mirrored);
};

bool ReachableFromAnchor(const scene::Vec3& p, const scene::Vec3& anchor, float clearance,
                         bool onTeam, bool requireOrigin);

class CAIFormation {
public:
    // 0x2907c8 (team, type, dir, dir2 (the facing for type 4), mirrored, the flag +0x98 bit 0)
    void Setup(CAITeam* team, int type, const scene::Vec3& dir, const scene::Vec3& dir2, bool mirrored, bool flag);
    // Assign 0x2908d8 with TReformAlgorithm 3 (Assign_Role 0x290b00): each soldier's slot (CAISoldier +0xe0)
    void AssignRole(const std::vector<CAISoldier*>& soldiers, std::vector<uint16_t>* slots);
    int GetRearFormationPos() const;  // 0x2912f0
    void MakeRegrouping(float radius);  // 0x297ed8
    bool SetupPickup(CAITeam& squad, const CAISoldier& carrier, const CAISoldier& casualty,
                     CSoldier::Approach& approach);
    void FitToTerrain();
    bool FitToCoverZone(CAICellEdge& edge);
    // FitToEdge 0x293598 (edge, anchor, the direction of the standard offsets, the distance off the edge, slots first
    // .. last): false when a slot found no place
    bool FitToEdge(CAICellEdge* edge, const scene::Vec3& anchor, const scene::Vec3& dir, float fitment, int first,
                   int last, const scene::Vec3* requestedFacing = nullptr);
    void FitToLanding(const CAICellEdge& edge, const scene::Vec3& position);  // 0x294eb8
    // CalculateLocalFitment 0x292960: how much further off the edge `p` must go (0.1 steps) to keep the spacing from
    // the other teams' US soldiers
    float CalculateLocalFitment(const CAICellEdge* edge, const scene::Vec3& p) const;
    bool DeviateOffset(int slot, const scene::Vec3& orderPos);  // 0x297af8
    // OffsetOverlaps 0x2911b8: a placed slot of first .. last nearer than the line spacing
    bool OffsetOverlaps(const scene::Vec3& offset, int first, int last) const;
    int type = 0;                   // +0
    scene::Vec3 offsets[5];         // +4
    scene::Vec3 facings[5];         // +0x40
    bool taken[5] = {};             // +0x7c
    bool valid[5] = {};             // +0x81
    CAITeam* team = nullptr;        // +0x88
    scene::Vec3 anchor;             // +0x8c
    uint32_t flags = 0;             // +0x98
};

// Wall-following child used by a forward shuffle (0x269268).
class CAISoldierWallHugAction : public CAICompoundAction {
public:
    bool Setup(CAISoldier& member, const scene::Vec3& destination, const scene::Vec3& facing,
               int idle, CAICellEdge* from, CAICellEdge* to, bool rush,
               int move = 1, uint16_t first = 1);
    int ChoosePorcupineRush(bool towardV2) const;
    bool specialRush = false;
    int movePosture = 1;
    void LateSetup() override;
    bool Update(float dt) override;
    scene::Vec3 dest, stopFacing;
    CAICellEdge* startEdge = nullptr;
    CAICellEdge* endEdge = nullptr;
    int stopPosture = 0;
};

class CAITeamShuffleAction : public CAISequenceAction {
public:
    bool Setup(CAISoldier& member, const scene::Vec3& position, const scene::Vec3& facing,
               const scene::Vec3& along, int idle, CAITeamShuffleAction* previous,
               CAICellEdge& wall, CAICellEdge* next, uint16_t first, bool last, bool flag6);
    void LateSetup() override;
    bool Update(float dt) override;
    bool NeedForward() const;  // 0x279490
    CAITeamShuffleAction* predecessor = nullptr;  // +0x2c
    scene::Vec3 dest, stopFacing, travel, tangent, edgeDir;  // +0x38..+0x70
    int stopPosture = 0;
    CAICellEdge* edge = nullptr;
    CAICellEdge* nextEdge = nullptr;
    uint32_t bits = 0;  // +0x84
};

class CAITeamReformAction : public CAISequenceAction {
public:
    bool Setup(CAITeam& team, const CAIFormation& initial, const scene::Vec3& destination,
               const CAIFormation& target, CAICellEdge& edge, int priority, bool postureFlag,
               uint16_t first, bool flag6);
    void SortSoldiers(const CAITeam& team, const CAIFormation& start, const CAICellEdge& edge,
                      const scene::Vec3& destination);
    bool IsEnder(const CAITeamShuffleAction& candidate) const;  // 0x278638
    scene::Vec3 tangent;                  // +0x2c
    CAISoldier* ordered[5] = {};          // +0x38
};

struct CAIRoute {  // 0x4c
    CAISoldier* soldier = nullptr;  // +0
    scene::Vec3 dest;               // +4
    scene::Vec3 facing;             // +0x10
    scene::Vec3 target;             // +0x1c
    scene::Vec3 from;               // +0x28
    float priority = 0;             // +0x34
    float stall = 0;                // +0x38
    std::vector<int> leadOffs;      // +0x3c (the routes before it, as indices into the avoider's list)
    bool singleFile = false;        // +0x44 bit 0
};

class CAITeamMoveFormationAction;

class CAITeamAvoider {
public:
    void Setup(CAITeam* team, const scene::Vec3& target, const CAIFormation& f, CAITeamMoveFormationAction* a);
    void Update(float dt) { clock += dt * 1.0f; }  // 0x2a31f8 (CPhysicsManager::GetTimeScale: 1)
    bool ClearToMove(CAISoldier* s) const;
    const CAIRoute* GetRoute(CAISoldier* s) const;  // 0x2a31b8
    CAITeam* team = nullptr;      // +0
    scene::Vec3 target;           // +4
    CAIFormation formation;       // +0x10
    std::vector<CAIRoute> routes;  // +0xac (highest priority first)
    float clock = 0;              // +0xb4
};

class CAITeamMoveFormationAction : public CAISequenceAction {
public:
    bool IsMove() const override { return !bound || !boundArrived; }  // 0x49c868, 0x49be80
    bool IsFire() const override { return bound && boundArrived; }    // 0x49be98
    CAITeamMoveFormationAction();
    ~CAITeamMoveFormationAction() override;
    struct Params {  // Setup's arguments after the team, position and edge (the order setups' values)
        int movePosture = 1;
        int type1 = 4, type = 4;   // TFormationType (the second one is the formation's)
        uint16_t start = 0;
        bool bound = false;
        BoundTarget target;
        bool handSignal = true;    // param_9 (+0x1d4 bit 2)
        int reform = 3;            // TReformAlgorithm (3: by role)
        int priority = 1;          // tPriority (+0x1c8)
        bool indoorFlag = false;   // param_14 (+0x1d4 bit 6)
        bool flag16 = true;        // +0x1d4 bit 0
        bool sub = false;          // param_19 (+0x1d4 bit 4: a sub-action of another action)
        bool flag21 = true;        // +0x1d4 bit 7
        bool deviate = true;       // param_23 (+0x1d4 bit 11: inexperienced soldiers deviate)
        const scene::Vec3* facing = nullptr;  // param_24 (+0x1d4 bit 12)
        const CAIFormation* fitted = nullptr;
        bool flag25 = false;       // +0x1d4 bit 14
    };
    bool Setup(CAITeam& team, const scene::Vec3& pos, CAICellEdge* edge, const Params& p);  // 0x275718
    void LateSetup() override;
    bool Update(float dt) override;
    void Finish(bool cancelled) override;
    bool ClearToMove(CAISoldier* s) override { return avoider.ClearToMove(s); }
    CAISoldierPathAction* GetPathAction(CAISoldier* s);
    void UpdateDirDist();                    // 0x275f70
    bool SetupFormations(int type, bool b);  // 0x275360
    bool SetupMovement();                    // 0x275c10
    bool FitFormationToEdge();               // the Setup_Formations call of CAIFormation::FitToEdge

    bool bound = false;
    bool boundArrived = false;  // +0x270 bit 12, retained when the groups are released
    struct BoundGroups;
    std::unique_ptr<BoundGroups> groups;
    bool SetupBoundGroups();
    bool UpdateBoundGroups(float dt);
    bool SetNewArrivalTeamFireOrder(const CTargetBoxInfo& box, bool suppress);  // 0x26b3a0
    bool IsMovingBound() const;  // 0x49be80
    BoundTarget target;
    CTargetBoxInfo arrival;
    CAITeam* team = nullptr;          // +0x28
    CAISoldier* leader = nullptr;     // +0x2c
    scene::Vec3 pos;                  // +0x30
    scene::Vec3 dir2;                 // +0x3c
    scene::Vec3 dir;                  // +0x48
    scene::Vec3 facing;               // +0x54
    float dist = 0;                   // +0x60
    CAIFormation formation;           // +0x64
    int movePosture = 0;              // +0x108
    CAITeamAvoider avoider;           // +0x10c
    CAICellEdge* edge = nullptr;      // +0x1c4
    int priority = 1;                 // +0x1c8
    std::vector<CAISoldierPathAction*> pathActions;  // +0x1cc (head first)
    uint32_t mflags = 0;              // +0x1d4
    int posCode = 0;                  // +0x104 (CalcDirAtPos's TPosCode)
};

class CAITeamPickupAction final : public CAISequenceAction {
public:
    bool Setup(CAITeam& squad, CAISoldier& wounded);
    void LateSetup() override;
    bool Update(float dt) override;
    void Finish(bool completed) override;

    CAIFormation formation;
    CSoldier::Approach approach = CSoldier::Approach::North;

private:
    CAISoldier* carrier = nullptr;
    CAISoldier* casualty = nullptr;
    enum Phase { Prepare, Move, Arrive, Lift, WaitIdle } phase = Prepare;
    float elapsed = 0;
    bool cinematic = false;  // +0x170 bit 1: E_SoldierAid started (Finish continues it)
};

// CAITeamCASEVACAction (0x240; Setup 0x26ba10, CarryingWounded 0x26bda0, ChooseResupplier 0x26bdf8, SetupFormation
// 0x26bed8, HandleMsg(MAISoldierDied) 0x26c6e0, Finish 0x26c800, Update 0x26c878): CAIManager::SetupAction_CASEVAC
// 0x29d5e0 gives it a move order that ends in a CASEVAC station's box (EntersCASEVAC 0x29bf28). The team lines up
// across the order point, plays E_CASEVAC_AmmoOnly, the carriers lay their casualties down one after the other,
// the station's medic treats them one at a time (CAISoldierTreatAction), and one soldier walks to the station's
// Restocking_locator and refills the team over 5 s.
class CAITeamCASEVACAction final : public CAISequenceAction {
public:
    // Setup 0x26ba10 (team, the order position and edge, the travel posture, the station's id; `preview`: the
    // live formation's flag 8, only SetupFormation)
    bool Setup(CAITeam& team, const scene::Vec3& position, CAICellEdge* edge, int posture, int stationId,
               bool preview);
    bool Update(float dt) override;
    void Finish(bool completed) override;
    void SoldierDied(const CAISoldier& soldier);  // HandleMsg(MAISoldierDied) 0x26c6e0
    bool CarryingWounded() const;                  // 0x26bda0
    CAISoldier* ChooseResupplier() const;          // 0x26bdf8
    bool SetupFormation(bool preview);             // 0x26bed8
    CAIFormation formation;                        // +0xdc (GetTargetFormation 0x49bef0)

private:
    void UpdateRefill(float dt);
    void UpdateDrop();
    int stationId = -1;            // +0x38
    bool carrying = false;         // +0x3c
    scene::Vec3 pos;               // +0x4c
    CAICellEdge* edge = nullptr;   // +0x5c
    int posture = 0;               // +0x178
    int state = 0;                 // +0x1c0
    std::vector<CAISoldier*> treat, dead;  // +0x1cc, +0x1d4
    int refillState = 0;           // +0x1e0 (5: done)
    CAISoldier* resupplier = nullptr;  // +0x1e4
    scene::Vec3 target, facing, home, homeFacing;  // +0x1e8, +0x1f4, +0x200, +0x20c
    int quantity = 0;              // +0x218
    scene::Mat4 doorBack{};        // +0x180 (the station prop's door_back local matrix before the restock)
    bool doorBackSaved = false;
    int dropState = 2;             // +0x21c
    std::vector<CAISoldier*> carriers;  // the carriers still to put their casualty down
    CAISoldier* carrier = nullptr;      // +0x224 (the current one)
    CAISoldier* casualty = nullptr;
    int busy = 0;                  // +0x22c
    bool cancelled = false;        // +0x230
    bool cinematic = false;        // +0x231
    bool canRefill = false;
    bool preview = false;
};

class CAITeamClimbStairsAction : public CAISequenceAction {
public:
    bool Setup(CAITeam& team, CAICellEdge& entry, int posture, int priority, bool climb);
    void LateSetup() override;
    bool Update(float dt) override;
    void Finish(bool completed) override;

private:
    CAICellEdge* nearEdge = nullptr;
    CAITeamMoveFormationAction::Params params;
};

class CAITeamStackAction : public CAISequenceAction {
public:
    bool Setup(CAITeamMoveFormationAction& fitted, int code, int priorityIn, bool allowRush);
    scene::Vec3 CalculateFormationTarget() const;
    void SetupPull(int move, bool rush);
    void MidSetup() override;              // 0x27b350
    bool Update(float dt) override;        // 0x27bbf0
    void Finish(bool completed) override;  // 0x27bdc0
    bool ClearToMove(CAISoldier* member) override { return avoider.ClearToMove(member); }
    scene::Vec3 pos, facing;
    CAICellEdge* edge = nullptr;
    int priority = 1;
    bool handSignal = false;
    CAIFormation formation;
    CAITeamAvoider avoider;
};

// CAITeamTakeCoverAction (0xc0): every member's CAISoldierTakeCoverAction, the squad's feet and the chosen points
// reserved. Setup 0x27bf88 (team, priority 0, query, centre, the last bool: passed to the members' setups, which do
// not read it). MTakeCoverOrder and the halt use the plain form (no centre, no query); CAITeamFallbackAction gives a
// centre and query: each member then goes to his slot of an open-ground formation (type 4) fitted around the centre.
class CAITeamTakeCoverAction : public CAICompoundAction {
public:
    bool Setup(CAITeam& team, bool query = false, const scene::Vec3* centre = nullptr);
    CAIFormation formation;  // +0x24
};

// CAITeamFallbackAction (0x44): the fallback order (MFallbackOrder, CAIManager::HandleMsg 0x29f810; the PS2 sends it
// only as the network command 14, CNetCommands::ProcessFallBack 0x226df8). Setup 0x26f4d8 keeps the team and the
// direction; LateSetup 0x26f790 finds the point FALLBACK_DIST back along it (FindFallbackPos 0x26f558) and takes cover
// around it (CAITeamTakeCoverAction, query and centre).
class CAITeamFallbackAction : public CAISequenceAction {
public:
    bool Setup(CAITeam& team, const scene::Vec3& direction);  // 0x26f4d8
    void LateSetup() override;                                 // 0x26f790
    bool Update(float dt) override;                            // 0x26f890
    bool FindFallbackPos(scene::Vec3& pos) const;              // 0x26f558
    CAITeam* team = nullptr;  // +0x28
    scene::Vec3 direction;    // +0x2c
    scene::Vec3 pos;          // +0x38
};

class CAITeamHaltAction : public CAISequenceAction {
public:
    bool Setup(AIActorRef actor, uint16_t start, uint16_t end);
    bool Update(float dt) override;  // 0x274d18

private:
    float m_elapsed = 0.0f;
    bool m_stopped = false;
    bool m_regrouped = false;
};

// CAITeamTurnAction 0x49f648 (0x3c): the team's soldiers face a direction (MTurnInPlaceOrder: Cross tapped)
class CAITeamTurnAction : public CAIAction {
public:
    bool Setup(CAITeam& team, const scene::Vec3& dir, uint16_t start);  // 0x27c930 (5 AI-random delays 0 .. 1 s)
    bool Update(float dt) override;  // 0x27c9d8 (each slot whose delay ran out: CAIScanner::Scan towards the dir)
    CAITeam* team = nullptr;  // +0x18
    float delays[5] = {};     // +0x1c
    scene::Vec3 dir;          // +0x30
};

// CAIScanner::Scan 0x2a1288 (the soldier's scanner, CAISoldier +0x1c4) for the callers that set the stop facing
// (param_4 true; its other branch, the stop facing kept within the scan arc, has no ported caller): the scanner's
// direction = `dir` normalised, along the wall when the soldier stands close to a high wall's middle and the
// direction points into it (CAICellEdge::FacingInto; param_5: return false there instead); SetStopFacing(dir) (the
// body turns: CSoldier::SetOrientation); a prone soldier whose direction changed: SetStopPosture(3, false, true);
// then CSoldier::SetTweakDirection(the head (param_2) or the weapon, the direction, speed 1)
bool CAIScannerScan(CAISoldier& s, const scene::Vec3& dir, bool head, bool stopAtWall);
// The whole of CAIScanner::Scan (dir, head (param_2), keepArc (param_3: no stop facing given, the soldier turns only
// when the direction leaves the scan cone), setStop (param_4), stopAtWall (param_5))
bool CAIScannerScan(CAISoldier& s, const scene::Vec3& dir, bool head, bool keepArc, bool setStop, bool stopAtWall);

// CAIPathfinder::Pathfind 0x28cb10 for a soldier: true with the path's points (start first)
bool Pathfind(const scene::Vec3& from, const scene::Vec3& to, CAISoldier* s, bool tryShort,
              std::vector<scene::Vec3>* out, bool allowIndoorChange = false);

}  // namespace fsw::game
