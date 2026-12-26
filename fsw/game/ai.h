#pragma once

#include <array>
// The AI manager's soldier and team registry (C:/FSW/FSW/AI; SLES_531.14), as far as the level setup and the camera use
// it: which soldiers make up the US fire teams and who leads each.
//
//   CSoldier::InitInstance 0x119810    new CAISoldier(name, human); vfunc 0x14c = CAISoldier::Setup(role = WLDSoldier
//                                      +0x58, side = +0x54 & 7); side 0 and team (+0x50 & 7) < 3: AddUSSoldier(
//                                      CalcStrID("team%d"), !recordLoad, ..); otherwise AddSoldier(soldier, 0, ..)
//   CAISoldier::Setup 0x245b28         +0x178 role (TRole), +0x1c side
//   CAIManager::AddUSSoldier 0x2990e0  the squad (CAISquad 0xaf55cd8f, +0x4d4) on first use; team0 / team1 get their
//                                      buddy teams' CRCs (0x95c5b3bf / 0x9104ae08, 0x9c4788d1 / 0x98869566; others
//                                      0x86c1c563 / 0x8200d8d4); then AddSoldier(.., team CRC, buddy CRCs, false, false,
//                                      ..)
//   CAIManager::AddSoldier 0x29ba70    CRC 0: the unteamed actor list (+0x4c4, head first). Else GetTeamByCRC, or
//                                      MakeTeam (US side: added to the squad); a soldier already in the team is left;
//                                      CAITeam::AddSoldier(team, soldier, role == 4); role 5 on the US side: the squad's
//                                      leader (+0x70)
//   CAITeam::AddSoldier 0x24fb90       head of the soldier list (+0x68), count +0x6c; the leader flag: team +0x70 =
//                                      soldier, soldier +0x98 bit 1; CAISoldier::SetTeam
//   CAIManager::GetTeamFromUI 0x29dd80 1 team0 (0x61404271), 2 team1 (0x65815fc6), 3 team2 (0x68c2791f)
//   UIGetTeamID 0x1d3b98               the reverse
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "game/ai_threat.h"
#include "game/projectile.h"
#include "game/target_cursor.h"
#include "render/thing.h"
#include "scene/scene_math.h"

class CSoundController;
struct CSoundSource;
namespace fsw::effects { class ParticleEffect; }

namespace fsw::game {

class CSoldier;
class CHuman;
class CAITeam;
class CAIAction;
class CAIFormation;
class CVehicle;
class CAICellEdge;
class CAICell;
class CAIDynamicCell;
class CProp;


class CAISoldier {
public:
    uint32_t name = 0;
    CSoldier* human = nullptr;  // +0xa4 (the CSoldier, whose node is the soldier's ZeroObject; null: a civilian)
    CHuman* body = nullptr;     // +0xa4 as a CHuman (soldiers and civilians)
    int role = 0;               // +0x178 TRole: 4 team leader, 5 squad leader
    int side = 0;               // +0x1c (0 US)
    uint16_t hostileSides = 2;
    bool leader = false;        // +0x98 bit 1
    CAITeam* team = nullptr;  // root roster for orders, scripts and HUD
    CAITeam* buddy = nullptr;
    CAITeam* ActiveTeam() const { return buddy ? buddy : team; }
    // CAISquad +0x80 has one destination per soldier, including paths waiting to start.
    std::optional<scene::Vec3> squadDestination;
    CAIThreatTracker threatTracker;
    size_t scanRegistration = 0;  // one-based rank in resource zero
    uint16_t slot = 0;          // +0xe0 (the formation slot Setup_Movement assigns)
    // CAISoldier::Setup stores 2 at +0x184 (0x245d30). LoadSave can restore a different value.
    int experience = 2;
    float stress = 0;           // +0x188
    void AddStress(float delta);
    float boredTime = 0;        // +0x194 (Setup: BORED_TIME x (1 + an AI random float))
    bool vehicleAvoidance = true;  // +0x10c, CVehicle::UpdateVehicleAvoidance 0x123f2c
    scene::Vec3 stopFacing;     // +0xf4 (SetPath / SetStopFacing)
    // UpdateCaches 0x247a10: the world position they were made at (+0xa8, from FLT_MAX so the first call runs), its
    // cell (+0xb4) and its GetEdgeDataNearPoint data: the nearest closed edge (+0xb8), the distance to it (+0xbc) and
    // to its nearer vertex (+0xc0), the TPosCode (+0xdc)
    scene::Vec3 cachePos{3.4028235e38f, 3.4028235e38f, 3.4028235e38f};
    CAICell* cacheCell = nullptr;
    CAICellEdge* cacheEdge = nullptr;
    float cacheEdgeDist = 0, cacheVertexDist = 0;
    int cachePosCode = 0;
    scene::Vec3 scanDir;        // CAIScanner (+0x1c4) +0: the direction scanned
    uint32_t scanFlags = 0;     // CAIScanner +0x3c (bit 1: the weapon tweak point)
    int prePosture = 0;         // +0x15c (SetPrePosture 0x24ad68: the TIdlePosture the threat reactions read)
    // CAISoldierCornerFireAction::LateSetup 0x257540: an OPFOR soldier (+0x1c != 0) at a corner sets +0x58 bit 3 and
    // +0x4c the corner edge's normal (dz, -0, -dx) / |v2 - v1|; Finish 0x258670 clears the bit. CAIThreat::Evaluate
    // 0x23dd38 then rates its contacts by direction instead of distance
    bool cornerRating = false;
    scene::Vec3 cornerNormal;
    // +0xc4: the offset UpdateCaches 0x247a10 and CRulesManager::GetOccupiedCover 0x19de28 add to the feet
    // (CAISoldierCornerFireAction::Update 0x258e90 state 8: -0.5 x the corner edge's unit vector, negated on the left
    // side (+0xec bit 1); Finish 0x258670 clears it). +0x104: the radius GetOccupiedCover's cover list and
    // HaveCoverFrom 0x19ded0 add (LateSetup 0x257540: 2 x COVER_PROTECTION_DEPTH; Finish: 0)
    scene::Vec3 coverOffset{};
    float coverRadius = 0;
    // +0x114: the offset GetTargetPos 0x24a938 and GetEyePos(true) 0x24ba08 add to the eye. CAISoldierCornerFireAction
    // SetTargetShift 0x258300 points it at the corner (every update once the soldier stood idle at its corner origin:
    // +0xec bit 12), Finish 0x258670 clears it: observers then see and aim at the corner, not at the walking head
    scene::Vec3 aimOffset{};
    uint64_t flags98 = 0;       // +0x98 (bit 8 "on a path" (path action bit 3), 9 moving, 13 ignored by the avoider,
                                // 16 the move action ran, 17 the self preservation lockout, 26 a fire zone, 29 a
                                // suppress order's fire)
    // ---- the fire orders (combat: game/ai_fire.cpp)
    // SetFireSectorCone 0x2461e0 (a cosine below -1 clears it) / CancelFireSectorCone 0x2462a0: +0x120 the
    // soldier's GetWorldPos when it was set, +0x12c the direction, +0x138 the cosine, +0x13c the owner, +0x140 bit 0
    scene::Vec3 coneOrigin, coneDir;
    float coneCos = 0;
    bool coneOn = false;
    // IsInFireSector 0x248220, +0xa0 bit 0. HUD-only, per local view.
    bool hudInSector[2]{};
    void UpdateHUDSector();
    void SetFireSectorCone(float cosine, const scene::Vec3& dir);
    void CancelFireSectorCone() { coneOn = false; }
    // SetFireZone 0x246060: +0x98 bit 26; the zone (+0x110 -> +4 the feet, +0x10 the direction flattened, normalised,
    // x CAITuning POINTFIRE_FIREZONELEN)
    scene::Vec3 fireZonePos, fireZoneVec;
    float firingRoundDelay = 0;
    void SetFireZone(const scene::Vec3& dir);
    // CAIScanner (+0x1c4): +0x28 / +0x2c the limit arc (SetLimitArc 0x2a1278; ClearLimitArc 0x2a1d40: the
    // SCANNING_MAXSCANANGLE arc), +0x3c bit 3 disabled (Enable 0x2a1260 / Disable 0x2a1230)
    float scanLimitLo = 0, scanLimitHi = 0;
    // ---- the idle update (orders: game/ai_idle.cpp)
    uint32_t actorFlags = 3;      // CAIActor +0x64 (CAIActor::Setup: bits 0, 1; bit 1 active: CSoldier::Activate /
                                  // DeActivate)
    // CAIScanner (+0x1c4) Setup 0x2a10a8: +0xc the facing at setup, +0x18 the scan timer, +0x1c the wait timer, +0x24
    // an object to look at (ZeroObject; never set in this build's training: -1), +0x30 / +0x34 the arc ChooseScanArc
    // chose, +0x38 SCANNING_FOVDISTANCE; +0x3c bits: 0 scanning, 1 the weapon tweak point, 2 the side of the arc, 3
    // disabled, 4 / 5 / 6 the look object's Scan flags
    scene::Vec3 scanFacing;
    float scanTimer = 0, scanWait = 0;
    int scanLookObject = -1;
    float scanArcLo = 0, scanArcHi = 0;
    float scanFov = 0;
    // +0x5c (the constructor: SCANNING_FOVDOT; CHumanScript::SetFOVDot 0x2e1ef0 replaces it)
    std::optional<float> fovDot;
    float timeWithTeam = 0;      // +0x190 (the VO relationship timer)
    float outTime = 0;            // +0x1a8 (Idle, while down)
    float idleTime = 0;           // +0x108 (Idle: += dt)
    // CAIGesticulator (+0x204): queue a trigger, start it, observe it begin, then wait for the idle to return.
    enum class GestureState { Idle, Queued, AwaitingAnimation, Playing };
    std::deque<int> gestures;
    GestureState gestureState = GestureState::Idle;
    void UpdateGesture();
    void AddGesture(int trigger);
    void PointToPoint(const scene::Vec3& destination);
    std::vector<CAIAction*> actions;  // CAIActor +0x20 (NotifyActionAdded / NotifyActionRemoved: the actions whose
                                      // actor this soldier is)
    render::Thing marks;              // (the port: whose the HUD's marks over him are, render::MarkerScope)
    ~CAISoldier();
    void ScannerSetup();                           // CAIScanner::Setup 0x2a10a8
    void ScannerUpdate(float dt);                  // CAIScanner::Update 0x2a2430
    bool ScanningAllowed() const;                  // CAIScanner::ScanningAllowed 0x2a1138
    bool IsSpecialRushing() const;                 // 0x247428
    void ScanNone();                              // CAIScanner::Scan with null direction, 0x2a1904
    void ScannerAbort();                           // CAIScanner::Abort 0x2a11f8
    bool ChooseScanArc(float* lo, float* hi);      // CAIScanner::ChooseScanArc 0x2a1d98
    float CalculateAngularWidth(const CAISoldier& o, bool left) const;  // CAIScanner 0x2a1c10
    bool GesticulatorBusy(bool withQueue) const;   // CAIGesticulator::Busy 0x298bc8
    void NotifyActionAdded(CAIAction* a);          // 0x246cc0 (the scanner aborts)
    void NotifyActionRemoved(CAIAction* a);        // 0x246c90 (+0x98 bit 2 cleared)
    bool IsFinished(const CAIAction* except = nullptr) const;  // CAIActor::IsFinished 0x28f968 (except, false)
    bool IsBusy() const;                           // CAIActor::IsBusy 0x28f9d0
    bool KillActions(bool respectAtomic = true, const CAIAction* except = nullptr, bool preserve = true);  // 0x24cf90
    scene::Vec3 GetCurrFacing() const;             // 0x24bb00 (CHuman::GetCurrOrientation as (sin, 0, cos))
    unsigned incomingProjectile = 0;  // +0x1ac
    void TakeCover();
    void Idle(float dt);                           // vtable slot 6: CAISoldier::Idle 0x248470
    void Panic();                                  // 0x24ddf0
    void Bored(float dt);                          // 0x24d720
    void Mourn(float dt);                          // 0x24d480
    void IdleAtEase();                             // the at-ease block of Idle 0x248470
    void IdleAttackers();                          // the attackers block of Idle 0x248470 (0x248dd0..0x248f80)
    void SelfPreservation();                       // 0x249538
    // The end of an action that locked the reactions (+0x98 bit 17). A scene that has taken the HUD keeps them locked
    void UnlockReactions();
    // ChooseDuckingPosture 0x24a128: the ducking posture, standing or kneeling (the RPG's own; pinned down under
    // suppression; otherwise over the cover)
    int ChooseDuckingPosture(bool standing) const;
    // +0x100: CAISoldierPointFireAction::Update 0x263600 sets it (1) on a fire request of an ammunition-checked point
    // fire (+0x94 bit 5) with a weapon that is not stationary, Finish 0x263438 clears it; Idle's coverage VO waits
    // for 0 (saved by LoadSave 0x24d060)
    int ammoCheckedFire = 0;

    scene::Vec3 GetFeetPos() const;   // vtable slot 12 (0x49a9a0): CHuman::GetCurrPosition
    scene::Vec3 GetWorldPos() const;  // slot 10 (0x49a9e8): CHuman +0x43c
    bool IsLeader() const;            // 0x24ad40
    bool IsSquadLeader() const;       // 0x24ace0
    bool IsCarrying() const;  // 0x24e2b8
    bool IsCarried() const;   // 0x24e2f8 (not a civilian: CSoldier +0x649, the carrier set)
    bool IsPanicked() const;  // 0x24d458 (the panic level +0x18c, STRESS_PANICLEVEL at Setup, <= the stress)
    bool HasExperience();             // 0x24bfe0
    bool ActivateOpponent();          // activation and faction change for a lesson's resolved actor
    void SetSide(int faction);
    bool IsHostileTo(const CAISoldier& target) const;
    bool TakesFireFrom(int sourceSide, scene::Vec3 source, int bulletType, float shortRange) const;
    bool TakesFireFrom(const CAISoldier& shooter, int bulletType, float shortRange) const;
    void QueueTrainingDamageState(int damageState);
    // (scripted: a script's own casualty, also one who is invincible or whom the developer's setting protects)
    void QueueDamageState(int damageState, CAISoldier* source = nullptr, int cause = 0, bool scripted = false);
    bool ShouldEngage() const;        // 0x24cfd8
    // 0x249bd8 (formation type, edge, priority, the bool, the stop position): the TIdlePosture to stop in
    int ChooseStopPosture(int type, CAICellEdge* edge, int priority, bool b, const scene::Vec3& pos);
    // 0x2475f0: the stop facing, then CSoldier::SetPath (vtable 0x194)
    bool SetPath(const std::vector<scene::Vec3>& points, int move, int idle, const scene::Vec3& facing, bool shortMove);
    void SetStopFacing(const scene::Vec3& dir);  // 0x247738: CSoldier::SetOrientation(dir) (the body turns), +0xf4
    // GetStopFacing 0x24bbc0: the human's requested heading (CHuman::GetOrientation +0x1bc) as (sin, 0, cos)
    scene::Vec3 GetStopFacing() const;
    bool HaveRoomForProne(const scene::Vec3& facing) const;  // 0x24b6a0
    bool IsProne() const;                        // 0x24b600 (the human's idle posture 4)
    bool IsDeadOrKnockedOut() const;              // IsDead 0x49aa70, IsKOd 0x49aa40
    void UpdateCaches();                         // 0x247a10
    // 0x2476a0: carrying (with `carry`): posture 0x17; the pre-posture = the posture (`keep`: the human's current
    // idle), then CHuman::SetIdlePosture (vtable 0x150)
    void SetStopPosture(int posture, bool keep, bool carry);
    // ---- line of sight (combat: game/ai_los.cpp)
    // HaveLOS 0x24ad70 (vtable 0xa4; target, from, wide (two more rays 0.5 m to the sides), particles: the
    // CPhysicsManager::TraceLine argument)
    bool HaveLOS(const scene::Vec3& target, const scene::Vec3& from, bool wide, bool particles) const;
    static float GetFratricideDot(const scene::Vec3& a, const scene::Vec3& b);  // 0x246df8
    scene::Vec3 FindTarget(const scene::Vec3& origin, float radius, std::span<const scene::Vec3> predicted = {}) const;
    static bool CloseToPoint(const scene::Vec3& a, const scene::Vec3& b, float r);  // 0x246d08
    bool IsKneeling() const;      // 0x24b130
    bool IsOhCrap() const;        // 0x24b230
    // IsUnderFire 0x24e288 -> UnderFire 0x19d558. Mode 1 tests for a
    // positive defend score, independent of the nearby bullet accumulator.
    bool IsUnderFire() const { return threatTracker.GetPressure().score > 0; }
    // CRulesManager::UnderSuppression 0x19d6c0 for this soldier: no stationary weapon, and an attacker not out (a
    // soldier with ammunition in hand, or a vehicle) fired a suppressive round (type 2), or +0x98 bit 21
    bool UnderSuppression() const;
    bool IsShifting() const;      // 0x24b1e0
    int GetPostureHeight() const;  // 0x24b628 (0 prone, 1 kneeling, 2 standing)
    float CalcDesyncTime() const;  // 0x24e8f0
    // ---- the point fire's checks (combat: game/ai_fire.cpp)
    bool FratricideRisk(bool atEaseSafe) const;  // 0x246ed8: a teammate in the line of fire within 4.5 m
    bool FacingIntoWall() const;                 // 0x247488: a wall 1.2 m along the scan from the eye
    bool IsAtEase() const;                       // 0x2479b8
    void AtEase(bool ease);                      // 0x2477e0: lower the weapon (true) or raise it to engage
    bool IsDucking() const { return IsOhCrap(); }  // 0x24b330
    bool IsInSpecialPosture() const;             // 0x24b3b0
    float ChooseShotDecayTime() const;           // 0x24e3a8 (US: an AI random draw)
    // 0x24c078 (mtc1 zero, f0; jr ra): the rate of fire the fire actions pass to FireGun as its pause, 0.0 for every
    // soldier
    float ChooseROF() const { return 0.0f; }
    // 0x24aad0 (vtable 0x9c): the horizontal direction to `p` against the scan vector (`scan`) or the facing
    bool PointIsForward(const scene::Vec3& p, float cosine, bool scan) const;
    // 0x24e978 (vtable 0xb4, called on the target): the aim height between the target's world position and eye
    void TweakShootPos(scene::Vec3& aim, const CAISoldier* shooter) const;

private:
    float pendingDamageTime = 0;
    int pendingDamageState = 0;
    CAISoldier* pendingSource = nullptr;  // +0x1a4
    int pendingCause = 0;
    bool pendingScripted = false;
};

class CAITeam {
public:
    ~CAITeam();
    bool InWallFormation() const;  // InFormation(1) 0x2527b0
    std::vector<CAIAction*> actions;  // CAIActor +0x20, newest first, including compound children
    uint32_t crc = 0;                   // +0x14
    bool IsAlpha() const;  // 0x250e68 includes both buddy teams
    std::vector<CAISoldier*> soldiers;  // +0x68 (front = the list head: the last added)
    CAISoldier* leader = nullptr;       // +0x70
    int side = 0;                       // +0x1c
    bool hasBuddyTeams = false;         // +0x74 is set on the parent fire team
    CAITeam* buddyParent = nullptr;     // CAIBuddyTeam +0x208
    int moveActionDepth = 0;            // +0xe0
    // 0x24f948 and 0x24f998 use GetParent (slot 0x154) without buddy teams.
    // Ordinary teams return themselves (0x49b420), buddies return +0x208 (0x49a160).
    CAITeam& MoveOwner() { return buddyParent ? *buddyParent : *this; }
    void DeltaMoveActionDepth(int delta) { MoveOwner().moveActionDepth += delta; }
    void SetMoveActionDepth(int depth) { MoveOwner().moveActionDepth = depth; }
    uint32_t flags200 = 0;              // +0x200
    bool radioDistant = false;          // +0x204, distant from the viewed fire team
    uint32_t flags13c = 0;              // +0x13c (bit 2: a CAITeamGetLOSAction with its bit 9 runs)
    scene::Vec3 formationPos, formationDir;  // +0xe8, +0xf4 (CAITeamMoveFormationAction::Finish)
    int formationType = 0;              // +0x100
    CAIThreatPool threatPool;
    // CAIThreatPool (+0x108) SetArc 0x23f510: +0x30 the cosine, +0x34 bit 1 on, +0x18 the direction, +0x24 the
    // position (AssignThreats: with the threat pool)
    struct {
        bool on = false;
        float cosine = 0;
        scene::Vec3 dir, pos;
    } threatArc;
    // CAITeam::SetSelfPreservationLockoutDeep 0x253568: every soldier's +0x98 bit 17
    void SetSelfPreservationLockoutDeep(bool on) {
        for (CAISoldier* s : soldiers) s->flags98 = (s->flags98 & ~uint64_t(0x20000)) | (uint64_t(on) << 17);
    }
    void AddSoldier(CAISoldier& s, bool asLeader);
    CAISoldier* RandomMember(const std::vector<CAISoldier*>& excluded) const;  // 0x2537b8
    bool BoundsWithLeader(const CAISoldier& member) const;
    bool IsCarrying() const;  // IsCarryingDeep 0x2533a8: the buddy teams' men are the team's
    CAISoldier* ChooseCarrier(bool carrying) const;
    // 0x251dc0. The root keeps the combined list for deep queries.
    int GetSoldierCount(bool withBuddies) const {
        return !withBuddies && (flags200 & 4) ? 0 : int(soldiers.size());
    }
    scene::Vec3 GetCentroid() const;    // 0x253658
    float boredTimer = 0;               // +0xe4 (CAISoldier::Bored sets it, Idle counts it down)
    void Idle(float dt);                // vtable slot 6: CAITeam::Idle 0x2519d0
};

// MFireOrder (0x74)
struct MFireOrder {
    int type = 0;        // +0 (0 point: the fire sector, 1 suppress)
    bool busy = false;   // +4 (the team had an order pending or was busy)
    int team = 1;        // +8 (TUICommandTeam)
    CTargetBoxInfo box;  // +0xc
};

// MCommandOrder (CNetCommands::ProcessMoveFast 0x226408 / CHUDCmd::SendCommandOrder's special orders)
struct MCommandOrder {
    bool special = false;          // +0
    int team = 1;                  // +4 (TUICommandTeam)
    bool fast = true;              // +8
    scene::Vec3 pos;               // +0xc
    void* interaction = nullptr;   // +0x18
    bool formOrientSet = false;    // +0x1c
    scene::Vec3 facing{0, 0, 1};   // +0x20
    BoundTarget target;
    bool typeD = false;            // +0x94 (the cursor's type 0xd)
};

class CAIManager {
public:
    static CAIManager* Get();
    bool allowSelfPreservation = true;  // 0x70efb0, Lesson 2 events 11 and 21
    const CProjectile* FindProjectile(unsigned id) const;
    const std::vector<CProjectile>& Released() const { return m_released; }
    void DetectProjectiles(CAISoldier& observer);
    void Reset();
    // new CAISoldier + CAISoldier::Setup's part that is ported; `human` is null for a civilian (`body` = the CHuman)
    CAISoldier* NewSoldier(uint32_t name, CSoldier* human, int role, int side, CHuman* body = nullptr);
    void RemoveCasualty(CAISoldier& soldier);
    void Rejoin(CAISoldier& soldier);
    void UpdateTreatment();
    void NotifySoldierDied(CAISoldier& soldier);  // MAISoldierDied to the CASEVAC actions (HandleMsg 0x26c6e0)
    void AddUSSoldier(CAISoldier* s, uint32_t teamCrc);
    void AddSoldier(CAISoldier* s, uint32_t teamCrc);
    CAITeam* PrepareThirdAsset();
    CAITeam* AddThirdAssetMember(CAISoldier* first, CAISoldier* second = nullptr);
    bool RemoveThirdAssetMember(CAISoldier* member);
    void MakeThirdAsset(CAISoldier* casualty, CAISoldier* member, CAISoldier* leader);
    CAITeam* GetTeamByCRC(uint32_t crc) const;
    CAITeam* GetTeamFromUI(int uiTeam) const;
    CAISoldier* SquadLeader() const { return m_squadLeader; }
    // GetHumanTargetList 0x29d7c0: the actor list's soldiers (an actor that is a team: its soldiers), then the squad's
    // teams' soldiers, each put at the list's head (so the result is that walk reversed). The port keeps the other
    // sides' teams apart from the unteamed soldiers, so their soldiers follow the unteamed ones in the walk.
    std::vector<CAISoldier*> GetHumanTargetList() const;
    // The array overload (0x29d9a0) writes in traversal order.
    void GetHumanTargetList(std::vector<CAISoldier*>& out) const;
    // GetHumanTargetList()'s order without building the list: f(soldier) for each until f returns true (then true).
    template<class F> bool AnyHumanTarget(F&& f) const {
        for (auto t = m_squad.rbegin(); t != m_squad.rend(); ++t)
            for (auto s = (*t)->soldiers.rbegin(); s != (*t)->soldiers.rend(); ++s)
                if (f(*s)) return true;
        for (auto t = m_otherTeams.rbegin(); t != m_otherTeams.rend(); ++t)
            for (auto s = (*t)->soldiers.rbegin(); s != (*t)->soldiers.rend(); ++s)
                if (f(*s)) return true;
        for (auto s = m_unteamed.rbegin(); s != m_unteamed.rend(); ++s)
            if (f(*s)) return true;
        return false;
    }
    // CAIProp::Setup 0x245640 registers a tracker even for stationary props.
    void RegisterPropActor() { ++m_scanRegistrations; }
    void AddVehicle(CVehicle* vehicle);
    bool IsAnyEnemyWithinRadius(const CAISoldier& observer, float distanceSq) const;
    void UpdateThreatScans();
    // RequestResource 0x2a0bc0 for resources 1 and 3 (the soldiers' cursor): every request granted while the
    // original's switch (0x70efe9) is clear (the Faster AI awareness option, taken at the mission's load)
    bool VoiceTurn(const CAISoldier* soldier) const {
        return allResources || (m_voiceTurn && m_soldiers[m_voiceTurn - 1].get() == soldier);
    }
    bool allResources = false;  // !0x70efe9: PcOptions::fasterAiAwareness at Reset
    const std::vector<CVehicle*>& GetVehicleTargetList() const { return m_vehicles; }
    // ---- the orders (C:/FSW/FSW/AI/AIManager.cpp)
    struct ActionData {  // CAIManager::ActionData (0x48c960)
        int special = 0;           // +0
        int one = 1;               // +4
        int distClass = 0;         // +8 (0 short, 1 medium, 2 long: CAITuning +0x84 / +0x88)
        scene::Vec3 pos;           // +0xc
        int posCode = 0;           // +0x18 TPosCode
        CAICellEdge* edge = nullptr;  // +0x1c
        void* interaction = nullptr;  // +0x20
        CAISoldier* casualty = nullptr;
        scene::Vec3 facing;        // +0x24
        BoundTarget target;
        int two = 2;               // +0x30
        uint32_t flags = 0;        // +0x98 (bit 0 fast, 1 TraceWall, 2 indoor, 3 scripted, 4 facing set, 5 type 0xd)
    };
    void HandleCommandOrder(const MCommandOrder& m);  // HandleMsg(MCommandOrder) 0x29e460
    bool HaveQueuedFireAction(const CAITeam& team) const {
        return m_queuedFire && GetTeamFromUI(m_queuedFire->team) == &team;
    }
    void UseQueuedFireAction(const CAITeam& team, bool reacting = false);  // 0x2996f8
    void HandleFireOrder(const MFireOrder& m);   // HandleMsg(MFireOrder) 0x29e038 (game/ai_fire.cpp)
    bool AddAction(std::unique_ptr<CAIAction> a, bool ok);  // AddAction 0x2995b0 (head first) when `ok`
    // HandleMsg(MTurnInPlaceOrder) 0x29f628 (CNetCommands::ProcessTeamReorient 0x226d70: the UI team, the direction):
    // a team with +0x200 bit 9 not under deep suppression drops its actions and gets a CAITeamTurnAction
    void HandleTurnInPlaceOrder(int uiTeam, const scene::Vec3& dir);
    bool IsBounding(int uiTeam) const;
    bool HandleSoldierFireOrder(CAISoldier& soldier, const scene::Vec3& destination, float cosine);
    bool HandleGrenadeOrder(CAISoldier& soldier, const scene::Vec3& destination, int item,
                            int slot, scene::Vec3 velocity);
    unsigned ReleaseCount(int item) const {
        return unsigned(item) < releases.size() ? releases[size_t(item)] : 0;
    }
    void FireScriptedEffect(uint32_t type, scene::Vec3 origin, scene::Vec3 velocity);
    // CProjectileManager::FireRPG 0x191bf8: a scripted RPG round from `start` towards `end`; the scripts pass the
    // shooter and the RPG master's "projectile" object (GetGrenadeMaster(6) +0x11c), which the round clones
    void FireRPG(scene::Vec3 start, scene::Vec3 end, const CAISoldier* owner = nullptr, ZeroWorld* world = nullptr,
                 int model = -1);
    // CProjectileManager::ReleaseRPG 0x191db8: a soldier's RPG round (item 7, 10 s) off the muzzle, its firing cue
    void ReleaseRPG(scene::Vec3 origin, scene::Vec3 velocity, ZeroWorld* world, int model, const CAISoldier* owner);
    void ReleaseGrenade(scene::Vec3 origin, int item, scene::Vec3 velocity, ZeroWorld* world,
                        int model = -1, scene::Vec3 wanted = {}, const CAISoldier* owner = nullptr);
    void CreateSmoke(const scene::Vec3& position);
    void HandleTakeCoverOrder(int uiTeam);  // MTakeCoverOrder 0x29f470
    void HandleFallbackOrder(int uiTeam, const scene::Vec3& direction);  // MFallbackOrder 0x29f810
    void HandleCancelOrder(int uiTeam);  // HandleMsg(MCancelOrder) 0x29e778
    bool IsTeamBusy(const CAITeam& team) const;  // CAITeam::IsBusyDeep 0x252b48
    bool HasAtomicTeamAction(const CAITeam& team) const;
    // CAITeam::IsBusyAtomic 0x252a80: an atomic action (+0x10 bit 3) on the team, its buddy teams or a soldier
    bool IsBusyAtomic(const CAITeam& team) const;
    // CAITeam::KillActions 0x24fa20 (cancel true, no exception, all): false while an action of the team or one of its
    // soldiers is atomic (+0x10 bit 3); else every unfinished action of the team is finished (Finish(false), which
    // finishes their soldiers' sub-actions) and the soldiers lose +0x98 bit 16
    bool KillTeamActions(CAITeam* t, const CAIAction* except = nullptr, bool preserve = false, bool respectAtomic = true);
    std::vector<CAIAction*> TeamActions(const CAITeam& team) const;  // the team actor's list (CAIActor +0x20)
    // Slot positions in role order, before the HUD projects them to the ground.
    struct FormationPreview {
        std::array<scene::Vec3, 5> positions{};
        std::array<bool, 5> occupied{};
    };
    // ComputeLiveFormation 0x2999b8: `casualty` is the cursor's downed soldier (+0x1bec), the ActionData's +0x20
    FormationPreview PreviewFormation(CAITeam* team, const scene::Vec3& pos, const scene::Vec3* facing = nullptr,
                                      bool snap = false, CAISoldier* casualty = nullptr);
    bool SetupAction(CAITeam* t, ActionData* d, CAIFormation* preview = nullptr);  // 0x29bf60
    int SetupAction_ChooseTravelPosture(CAITeam* t, ActionData* d);  // 0x29b240
    bool SetupAction_NeedBound(ActionData* d, CAITeam* t);            // 0x29bdb8
    bool SetupAction_MoveToEdge(CAITeam* t, ActionData* d, int posture, CAIFormation* preview);  // wall / corner
    bool SetupAction_MoveToOpen(CAITeam* t, ActionData* d, int posture, CAIFormation* preview);  // 0x29c6a0
    void SnapSelectionPoint(scene::Vec3* p, CAICellEdge** edge, const scene::Vec3& closest, int code,
                            const scene::Vec3* vertex, const scene::Vec3* leaderPos, CAISoldier* s, CAITeam* t);  // 0x29a388
    void Update(float dt);  // 0x299ed0 (the actors' Idle, the team actions)
    // The moving dynamic cells (+0xb4, count +0xb8): CProp::Update 0x135240 adds the cell of a prop whose Havok body
    // moves (AddMovingDynamicCell 0x29a228: at the tail, once); UpdateMovingDynamicCellStatus 0x29a2c0 (the end of
    // Update) drops the cells active again and moves the others with their prop (SetMatrixFast to its world
    // matrix). CSoldier::Update (DEATHHACK) and the character step (EvolveCharacter) read the list.
    struct MovingCell {
        CAIDynamicCell* cell;
        CProp* prop;  // the cell's +0x7c (the prop with the Havok body that added it)
    };
    void AddMovingDynamicCell(CAIDynamicCell* cell, CProp* prop);
    void UpdateMovingDynamicCellStatus();
    const std::vector<MovingCell>& MovingDynamicCells() const { return m_movingCells; }
    const std::vector<std::unique_ptr<CAIAction>>& Actions() const { return m_actions; }  // +0x4cc (head first)
    const std::vector<CAISoldier*>& Unteamed() const { return m_unteamed; }
    // GetUSSoldierList 0x29b450 (with the unteamed US / side 2 soldiers, no medic rule): the squad's teams' soldiers
    // (teams and soldiers head first), then the unteamed ones (the alive / active checks: nobody dies yet)
    // Resync 0x29fa50: CNetManager::UpdateGameSync's answer to a co-op hash
    // mismatch (once per run, not during a cineractive scene).
    void Resync();
    std::vector<CAISoldier*> USSoldiers() const {
        std::vector<CAISoldier*> r;
        for (const CAITeam* t : m_squad)
            for (CAISoldier* s : t->soldiers) r.push_back(s);
        for (CAISoldier* s : m_unteamed)
            if (s->side == 0 || s->side == 2) r.push_back(s);
        return r;
    }
    int updates = 0;  // (dev: Update calls)
    std::vector<CAISoldier*> AllSoldiers() const {  // every soldier in creation order
        std::vector<CAISoldier*> r;
        for (const auto& s : m_soldiers) r.push_back(s.get());
        return r;
    }

private:
    CAITeam* MakeTeam(int side, uint32_t crc, bool joinSquad = true);
    void RegisterBuddyTeams(CAITeam& team);
    std::vector<std::unique_ptr<CAISoldier>> m_soldiers;
    std::vector<CVehicle*> m_vehicles;  // owned by the current GameSimWorld
    std::vector<std::unique_ptr<CAITeam>> m_teams;
    std::vector<CAITeam*> m_squad;         // CAISquad +0x68 (head first)
    std::vector<CAITeam*> m_otherTeams;    // teams in the actor list outside the squad
    std::vector<CAISoldier*> m_unteamed;   // +0x4c4 (head first)
    CAISoldier* m_squadLeader = nullptr;   // CAISquad +0x70
    std::array<unsigned, 5> releases{};
    unsigned lastProjectileId = 0;
    std::vector<CProjectile> m_released;
    struct Smoke {
        std::weak_ptr<effects::ParticleEffect> effect;
        std::shared_ptr<CSoundController> sound;
        std::shared_ptr<CSoundSource> source;  // CProjectile +0x90
    };
    std::vector<Smoke> m_smoke;
    std::vector<std::unique_ptr<CAIAction>> m_actions;  // +0x4cc
    std::vector<MovingCell> m_movingCells;              // +0xb4 (head first)
    scene::Vec3 m_lastOrder, m_lastOrderUp;            // +0x4d8, +0x4e8
    std::optional<MFireOrder> m_queuedFire;             // +0x504, valid when +0x580 bit 1 is set
    size_t m_scanRegistrations = 0;
    size_t m_scanTurn = 0;
    size_t m_voiceTurn = 0;  // CAIResourceManager slot 3, soldiers only
    bool m_squadRegistered = false;
};

int UIGetTeamID(const CAITeam* t);

constexpr uint32_t kTeam0 = 0x61404271u, kTeam1 = 0x65815fc6u, kTeam2 = 0x68c2791fu;  // CalcStrID("team0".."team2")

}  // namespace fsw::game
