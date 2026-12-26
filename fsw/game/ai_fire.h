#pragma once
// The fire orders' AI (C:/FSW/FSW/AI/Actions + AIManager.cpp; SLES_531.14), ported:
//
//   CHUDCmd::SendFireOrder 0x1f2998     the target cursor's CTargetBoxInfo, the team's "busy" (order bit 0 or busy
//                                       bit 2) -> CNetCommands::SendFirePoint / SendFireSuppress -> ProcessFirePoint
//                                       0x226518 / ProcessFireSuppress 0x226638 -> MFireOrder (+0 type 0 point / 1
//                                       suppress, +4 busy, +8 the UI team, +0xc the box) to CAIManager
//   CAIManager::HandleMsg(MFireOrder) 0x29e038  a suppress order with the leader's +0x98 bit 21 is refused; corner
//                                       fire (IsCornerFire) skips the suppression refusal; then (no queued order,
//                                       not busy, the team moving: QueueFireAction) the team's actions killed and a
//                                       CAITeamFireAction set up (team, no position, suppress, step 0, the box,
//                                       bit 4 set)
//   CAITeamFireAction (0x330, a CAISequenceAction): Setup 0x271828, LateSetup 0x272020 (the team's threat pool arc,
//                                       Setup_CornerFormation 0x26f8f8, CastTargetRays 0x270fa8, AssignTargetPoints
//                                       0x2714b8, the CAITeamGetLOSAction, a CAISoldierPointFireAction (or a cover
//                                       fire / corner fire action) per engaging soldier at step 1, MAIFireSectorSet),
//                                       Update 0x273540, Finish 0x272cd0, InPosition 0x273740,
//                                       GenerateTargetPointFromRay 0x270998
//   CAISoldierPointFireAction (0x98, a CAISequenceAction): Setup 0x262b88 (an AI-random delay 0..1 s unless the
//                                       soldier has a short-range threat), LateSetup 0x262f60 (the weapon's
//                                       bullet type, CAIScanner::Scan towards the target, the scan limit arc, the
//                                       firing posture (ChooseFiringPosture 0x249f68), SetFireZone 0x246060),
//                                       Update 0x263600 (the fire sector cone (SetFireSectorCone 0x2461e0) and the
//                                       threat in it; state 0 scans the target point), Finish 0x263438
#include <cstdint>

#include "game/ai.h"
#include "game/ai_actions.h"
#include "game/ai_threat.h"
#include "game/target_cursor.h"

namespace fsw::game {

class CAITeam;
class CAISoldier;
class CAISoldierCornerFireAction;
struct CornerFormation;

class CAITeamFireAction : public CAISequenceAction {
public:
    bool IsFire() const override { return true; }  // 0x49c428
    // Setup 0x271828 with the fire order's arguments (team, no position, suppress, start, the box, bit 4)
    bool Setup(CAITeam& t, bool suppress, uint16_t start, const CTargetBoxInfo& box, bool fromOrder);
    void LateSetup() override;
    bool Update(float dt) override;
    void Finish(bool cancelled) override;
    bool SetupCornerFormation(const CornerFormation& corner, const CAIFormation& fitted);
    bool InPosition() const;      // 0x273740
    bool CastTargetRays(scene::Vec3* points, scene::Vec3* dir, bool clampY);  // 0x270fa8
    void AssignTargetPoints(const scene::Vec3& dir, const scene::Vec3* points, int* out) const;  // 0x2714b8
    int ChooseMovePosture(const scene::Vec3& feet) const;  // 0x272264
    void LogAttacksInFrustum();     // 0x272db0
    void LogFriendliesInFrustum();  // LogAttacksInFrustum 0x272db0's second loop
    bool IsSuppress() const { return (bits >> 2) & 1; }

    CAITeam* team = nullptr;      // +0x28
    scene::Vec3 points[5];        // +0x30 (0 the centre, 1..4 the four target points)
    scene::Vec3 rayDir;           // +0x6c
    scene::Vec3 pos;              // +0x78 (bit 3: a given position)
    CAIFormation formation;        // +0x120 (bit 7)
    CAICellEdge* savedEdge = nullptr;  // +0x288
    CAIFormation savedFormation;      // +0x28c (bit 8)
    scene::Vec3 pos110;           // +0x110 (bit 5: the position the soldiers measure from)
    CAISoldier* nearest = nullptr;  // +0xa8 (the soldier nearest to the centre point)
    CTargetBoxInfo box;           // +0xac
    float cosine = -1.5f;         // +0x1c0
    float timer = 0;              // +0x1bc
    int bulletType = 0;           // +0x1d0
    CAIAction* losAction = nullptr;  // +0x1d4 (the CAITeamGetLOSAction)
    CAISoldierCornerFireAction* front[2] = {};  // +0x1d8, +0x1dc, owned by subs
    uint32_t bits = 0;            // +0x328 (0 corner fire, 2 suppress, 3 a position, 4 from an order, 5 +0x110 set,
                                  // 9 the soldiers' +0x98 bit 29 cleared, 20 cancelled with the LOS action)
};

// CAISoldierPointFireAction::Setup's arguments after the target and start (0x262b88; EABI order: the float, then the
// soldier, target, start, the two bools, the bullet type, the cone, then the stack arguments)
struct PointFireArgs {
    bool standing = false;      // bit 1 (the firing posture stands)
    bool pointMode = false;     // bit 2 (the weapon's +0x14c = 3)
    int bullet = 1;             // +0x4c TBulletType (2 suppressive)
    const float* cone = nullptr;  // bit 3 + +0x54 (the fire sector cone's cosine)
    bool noScan = false;        // bit 4 (no scan / posture changes; the shooter moves)
    bool ammoCheck = false;     // bit 5 (out of ammunition finishes; fires at the point with no threat)
    bool untilFinished = false;  // bit 6
    bool getLOS = false;        // bit 7 (a CAISoldierGetLOSAction first)
    int firing = 0;             // +0x60 TFiring (1 the grenade launcher)
    bool bit8 = false;          // bit 8
    bool pool = false;          // bit 9 (the threat from the team's pool)
    float refire = 0;           // +0x64 (the wait after a fire request)
    bool returnToStart = false;  // bit 12
    bool takeCover = false;     // bit 13
    int count = -1;             // +0x8c (fire requests until it finishes; -1 unlimited)
    bool fireAtPoint = false;   // bit 14 (fire at the target point even with a threat / without one)
    bool bit15 = false;         // bit 15 (cleared for a prone soldier)
    bool special = false;       // bit 16 (ChooseFiringPosture's special argument)
};

class CAISoldierPointFireAction : public CAISequenceAction {
public:
    bool IsFire() const override { return true; }  // 0x49b9e8
    // Setup 0x262b88 as CAITeamFireAction::LateSetup calls it: soldier, the target point, start, the bullet type
    // (+0x4c), the fire sector cone's cosine (null: no cone), the team action's +0x328 bits; the threat from the
    // team's pool
    bool Setup(CAISoldier& s, const scene::Vec3& target, uint16_t start, int bullet, const float* cone,
               uint32_t teamBits);
    bool Setup(CAISoldier& s, const scene::Vec3& target, uint16_t start, const PointFireArgs& a);
    void LateSetup() override;
    bool Update(float dt) override;
    void Finish(bool cancelled) override;
    void SetPrevPosture();  // 0x262f10

    float desync = 0;             // +0x28
    CAISoldier* soldier = nullptr;  // +0x2c
    scene::Vec3 target;           // +0x30
    int prevPosture = 3;          // +0x3c
    const CAISoldier* threatActor = nullptr;  // +0x40 (the threat's actor last chosen)
    int state = 0;                // +0x44 (0 scanning, 1 desync wait, 2 firing)
    float delay = 0;              // +0x48
    int bullet = 0;               // +0x4c
    int savedBullet = 0;          // +0x50 (the weapon's +0x150 before)
    float cone = 0;               // +0x54
    CAIAction* sub = nullptr;     // +0x58
    uint32_t round = 0;           // +0x5c (the rules manager's round last seen: NextRound)
    int firing = 0;               // +0x60 TFiring
    float refire = 0;             // +0x64
    float shotDecay = 0;          // +0x68 (ChooseShotDecayTime: how long a US soldier keeps firing at a lost threat)
    scene::Vec3 feet, facing;     // +0x70, +0x7c
    int idlePosture = 0;          // +0x88
    int count = -1;               // +0x8c
    uint32_t bits = 0;            // +0x94 (1 standing, 2 point mode, 3 a cone, 4 no scan / posture, 5 ammo check,
                                  // 6, 7 a GetLOS sub-action, 8 / 9 the pool, 10 the shot decay armed, 11 an item,
                                  // 12 back to the start, 13 take cover, 14 fire at the point, 15, 16 special,
                                  // 17 a short-range threat)
};

// LateSetup builds the diagonal before MoveIntoFiringPosition selects
// the destination. With no contact, the destination depends on the slot.
struct CornerFirePosition {
    scene::Vec3 along, scanStart, scanEnd, destination, facing;
    bool IntersectContact(scene::Vec3 contact, scene::Vec3 vertex, const scene::Vec3& origin,
                          const scene::Vec3& feet);
    static CornerFirePosition FromEdge(const CAICellEdge& edge, scene::Vec3 vertex, scene::Vec3 origin,
                                       scene::Vec3 target, bool standing);
};

class CAISoldierCornerFireAction final : public CAICompoundAction {
public:
    bool IsFire() const override { return true; }  // 0x49b738
    // `suppress`: Setup 0x255718's twelfth argument (+0xec bit 8; CAITeamFireAction passes its suppress bit, the
    // other callers false), `bulletType` its last (+0xc0; the team's +0x1d0, else 0)
    bool Setup(CAISoldier& soldier, const scene::Vec3& point, const CornerFormation* corner = nullptr,
               const scene::Vec3* slot = nullptr, float cone = -1.5f, bool suppress = false, int bulletType = 0);
    bool suppressOrder = false;  // +0xec bit 8
    bool decayArmed = false;     // +0xec bit 9 (the contact was in sight; its loss starts the shot decay)
    float shotDecay = 0;         // +0xd8
    int bullet = 0;              // +0xc0
    CAICellEdge* orderEdge = nullptr;
    CAICellEdge* cornerEdge = nullptr;  // +0x70 (the order's edge, else LateSetup's nearest closed edge)
    bool second = true;
    float cosine = -1.5f;
    void LateSetup() override;
    bool Update(float dt) override;
    void Finish(bool cancelled) override;

    enum Phase { Approach, Moving, Down, BeginRaise, Raise, Recover, BeginDuck, Duck, BeginWatch, Watch };
    Phase phase = Approach;
    int waitUpdates = 0;  // +0x28, independent of the elapsed-time delay
    CornerFirePosition position{};
    scene::Vec3 origin, target;
    scene::Vec3 lastContact{};  // +0x80
    float recheckDelay = 0;     // +0x3c
    bool ChooseCornerPos(const CAICellEdge& edge, const scene::Vec3& contact);
    void SetTargetShift();
    scene::Vec3 cornerVertex{};  // +0x74 (y 0)
    bool targetShift = false;    // +0xec bit 12 (with bit 2): stood idle at the origin once
    float delay = 0, window = 0;
    uint32_t round = 0;                    // +0xd0 (the rules manager's round last seen: NextRound)
    const CAISoldier* lastActor = nullptr;  // +0x54 (the contact's actor last chosen: a soldier or a vehicle)
    const CVehicle* lastVehicle = nullptr;
    bool left = false, ready = false, suppressed = false;
};

// Stationary and team orders, 0x25a570, 0x25a7e8 and 0x25aab8.
class CAISoldierCoverFireAction final : public CAIAction {
public:
    bool IsFire() const override { return true; }  // 0x49b760
    bool Setup(CAISoldier& soldier, const scene::Vec3& point, const scene::Vec3* from = nullptr,
               float cosine = -1.5f, bool moving = false, int bulletType = 0, bool pool = false);
    void LateSetup() override;
    bool Update(float dt) override;
    void Finish(bool cancelled) override;

    // `item`: Setup's TItem (+0x60, +0x6c bit 7), the firing posture's weapon type (null: the weapon in hand);
    // `shots`: Setup's twelfth argument (+0x64), the bursts until the action finishes (-1 unlimited)
    bool SetupStatic(CAISoldier& soldier, const scene::Vec3& point, const scene::Vec3& origin,
                     bool hold, bool fixedTarget = false, const uint32_t* item = nullptr, int shots = -1);
    bool holdFire = false;     // +0x6c bit 6 (Setup 0x25a570's tenth argument)
    // +0x6c bit 1: Setup's sixth argument (suppressive fire). Every PAL caller passes false (CAITeamFireAction
    // 0x2729e0, CAISoldierFireAction 0x25ce94 only with TFiring 0, LowCoverFire, UseCover, SelfPreservation); with
    // the bullet type (+0x68) it picks the weapon's bullet type and the burst size
    bool suppressOrder = false;
    bool fireAtPoint = false;  // +0x6c bit 9
    enum Phase { Down, Wait, Raise, WaitToDuck, Recover, Duck, StartWindow, Watch };
    Phase phase = Wait;
    float delay = 0, window = 0;

private:
    bool hasCone = false, usePool = false, movingOrder = false;
    float cone = -1.5f;
    int bullet = 0;
    scene::Vec3 target;
    const CAISoldier* contact = nullptr;
    scene::Vec3 position;         // +0x3c
    CAICellEdge* edge = nullptr;  // +0x4c
    bool inPosition = false;      // +0x6c bit 0
    uint32_t sync = 0;
    float decay = 0, refire = 0;
    bool decayArmed = false, suppressed = false;
    bool hasItem = false;  // +0x6c bit 7
    uint32_t item = 0;     // +0x60
    int shots = -1;        // +0x64
};

// CHumanScript::CoverFire uses the explicit target form of
// CAISoldierUseCoverAction (0x268640, 0x268810).
class CAISoldierUseCoverAction final : public CAISequenceAction {
public:
    bool IsFire() const override { return true; }  // 0x49bcd0
    bool Setup(CAISoldier& actor, const scene::Vec3& target, bool fixedTarget = false);
    void LateSetup() override;
    bool Update(float dt) override;
    void Finish(bool cancelled) override;

    int state = 0;                   // +0x2c, wait for idle then select an action
    scene::Vec3 target;              // +0x48, fallback if the actor has no contact
    uint8_t bits = 0;                // +0x54
};

class CStationaryWeapon;

// CAISoldierEquipStationaryAction (0x30; CHumanScript::EquipStationaryWeapon 0x2e1c58): Setup 0x25c500 (the weapon
// by instance name, +0x10 |= 0x20), LateSetup 0x25c590 (the soldier's crew-serve weapon (vtable 0x1b4); walking: a
// CAISoldierPathAction to the gunner position, run, ending in IDLE_GNR; else placed there in IDLE_GNR), Update
// 0x25c728. The weapon changes hands on the IDLE_GNR transition's event (CSoldier::SoldierEqipCrewServe).
class CAISoldierEquipStationaryAction final : public CAICompoundAction {
public:
    bool Setup(CAISoldier& soldier, uint32_t weaponName, bool walk);
    void LateSetup() override;
    bool Update(float dt) override;

    CStationaryWeapon* weapon = nullptr;  // +0x28
    bool walk = false;                    // +0x2c
};

// CAITeamFireAction::IsCornerFire 0x26ff88 for the HUD / the order (soldier = the team leader)
struct CornerFormation {
    enum class Assignment { Formation, First, Second };
    static Assignment Assign(const CAITeam& team, const CAISoldier& member);
    CAICellEdge* edge = nullptr;
    bool left = false;
    scene::Vec3 anchor{}, rayOrigin{};
    bool Fit(CAITeam& team, CAIFormation& result) const;
};
bool IsCornerFire(CAISoldier* s, const CTargetBoxInfo& box, bool suppress, CornerFormation* corner = nullptr);
// CAITeamFireAction::GenerateTargetPointFromRay 0x270998 (from, dir, the out "kept", raw y, characters, length)
scene::Vec3 GenerateTargetPointFromRay(const scene::Vec3& from, const scene::Vec3& dir, bool* kept, bool rawY,
                                       bool characters, float length);
// CAISoldier::ChooseFiringPosture 0x249f68 (standing, crouch, item, special, firing). With an item (a TItem type
// CRC) the posture follows the weapon of that type the soldier carries (CHuman::GetWeaponSlot 0x10a668, the hand,
// launcher or holstered slot), else the weapon in hand.
int ChooseFiringPosture(CAISoldier& s, bool standing, bool crouch, bool special, int firing,
                        const uint32_t* item = nullptr);
// CAISoldier::IsStanding 0x24b070 / IsAtEasePosture 0x247798
bool IsStanding(const CAISoldier& s);
bool IsAtEasePosture(int posture);
bool IsUnderSuppressionDeep(const CAITeam& team);  // 0x253170

// CAITeam::GetFireActionPtr: first unfinished fire action on the team actor list, 0x252f38
CAITeamFireAction* GetFireActionPtr(const CAITeam* t);

}  // namespace fsw::game
