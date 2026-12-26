#pragma once
// The leaf triggers the training lessons use (C:/FSW/FSW/Script/Triggers, SLES_531.14). Each is a CExpression whose
// Update recomputes its value; CreateTrigger<T>(...) builds it enabled (script/expression.h).
//   CTimerTrigger 0x2f6530 / Update 0x2f65c0 (+0x14 elapsed, +0x18 time, +0x1c repeat, +0x1d counts during a
//     cineractive cinematic, +0x1e the AI's generic VO micro event): true once the elapsed time (before this
//     Update's step) reaches the time; a repeating one then subtracts it.
//   CCinematicTrigger Update 0x2f6a68 (+0x14 CRC: 0 = the manager's done flag, else IsDone(CRC))
//   CCurrentTeamTrigger Update 0x303040 (+0x14 team: 0 always; else CHUDCmd's current team)
//   CIssueCommandTrigger 0x2ff120 (+0x14 action, +0x18 team, +0x1c "locked"; the constructor calls LockInput(0, 0),
//     which turns the locks on) / Update 0x2ff1b0 (the action matches the manager's last digital (+0xd0) or analog
//     (+0xd8) action, or the locked one tried (+0xd4) for a "locked" trigger; with a team, also the current team)
//   CManualTrigger 0x2f63c0 (+0x14 CRC; the value set by CreateTrigger and SetManualTrigger)
//   CSoldierModeTrigger Update 0x302a88 (CHUDCmd's superstate is 2, the soldier states)
//   CMovementCursorActiveTrigger Update 0x3038a0 (MovementCursor()+0xd8)
//   CBusyTrigger Update 0x2fd3e8 (the actor's IsBusy, vtable 0xec)
//   CLocatorTrigger Update 0x2f7b18 (an entity within the radius of a locator)
//   CBoxTrigger (a BTRG box; CBoxTriggerParser 0x2f4c88)
//   CCameraDirectionTrigger 0x300ec0 / Update 0x300b58 (+0x14 the point, +0x20 the cosine): the video camera's row 0
//     (its view direction) and the direction from its row 3 to the point, both normalised, dot at least the cosine
//   CFacingDirectionTrigger 0x3003a0 / Update 0x3001d8 (+0x14 the entity, +0x18 the direction, +0x24 the threshold):
//     the entity's AI soldier (GetSoldierPtr, vtable 0xbc) not out (IsOut, vtable 0x114) and active (+0x64 bit 1);
//     a threshold of -1 asks nothing more, else GetStopFacing 0x24bbc0 dot the direction (not normalised) at least
//     the threshold
#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include "game/ai_threat.h"
#include "game/level_data.h"
#include "scene/scene_math.h"
#include "script/expression.h"

namespace fsw::game {
class CAISoldier;
class CSoldier;
}

namespace fsw::script {

struct CSpawnLocator;

class CPickUpTrigger final : public CExpression {
public:
    explicit CPickUpTrigger(game::CSoldier* s) : casualty(s) {}
    const char* Name() const override { return "CPickUpTrigger"; }
    PlayerGoal Goal() const override { return {PlayerGoal::Lift}; }
    bool Update(float) override;
private:
    game::CSoldier* casualty;
};

// CCasevacTrigger (0x300580..0x3007e8): latched by MAICASEVAC (HandleMessage 0x3007d0: the message's soldier);
// Update 0x300668 is true while the latched soldier is this trigger's one (another clears the latch).
class CCasevacTrigger final : public CExpression {
public:
    explicit CCasevacTrigger(game::CAISoldier* s) : soldier(s) {}
    const char* Name() const override { return "CCasevacTrigger"; }
    PlayerGoal Goal() const override { return {PlayerGoal::Aid, {}, 0, 0, soldier}; }
    bool Update(float) override;
    void OnCasevac(game::CAISoldier* s) {
        latched = true;
        last = s;
    }
private:
    game::CAISoldier* soldier;  // +0x14
    bool latched = false;       // +0x18
    game::CAISoldier* last = nullptr;  // +0x20
};

class CExplosionTrigger final : public CExpression {
public:
    explicit CExplosionTrigger(const game::LevelExplosionTrigger& descriptor) : event(descriptor) {}
    // CreateTrigger(radius, unit, type) around an actor (CFixedWeapon::OnActivate: 9 m, any type)
    CExplosionTrigger(const game::CAISoldier* actor, float radius, int type) : event{0, 0, radius, type}, unit(actor) {}
    // CreateTrigger(radius, point, type) about a fixed point (Chapter6_2::CreateMissileExplosion: 1 m, type 7)
    CExplosionTrigger(const scene::Vec3& origin, float radius, int type) : event{0, 0, radius, type}, point(origin) {}
    const char* Name() const override { return "CExplosionTrigger"; }
    bool Update(float dt) override;
private:
    game::LevelExplosionTrigger event;
    const game::CAISoldier* unit = nullptr;
    std::optional<scene::Vec3> point;
};

// Faction selectors precede path, locator and actor lookups. Other names return -1.
int ScriptTargetSide(uint32_t selector);

// 0x2f9428 returns contacts in script target list order.
class CSeeTrigger final : public CExpression {
public:
    CSeeTrigger(const game::CAISoldier* actor, uint32_t selector);
    const char* Name() const override { return "CSeeTrigger"; }
    bool Update(float) override;
    const game::CAISoldier* seen = nullptr;
private:
    const game::CAISoldier* observer;
    uint32_t target;
    int group = -1;
};

// CProxTriggerParser selects either a faction or a named entity.
class CProximityTrigger final : public CExpression {
public:
    CProximityTrigger(uint32_t actor, uint32_t selector, float distance);
    const char* Name() const override { return "CProximityTrigger"; }
    bool Update(float) override;
private:
    uint32_t origin, target;
    int group = -1;
    float radius;
};

class CTimerTrigger : public CExpression {
public:
    CTimerTrigger(float t, bool rep, bool always, bool vo) : time(t), repeat(rep), alwaysCount(always), aiVO(vo) {}
    const char* Name() const override { return "CTimerTrigger"; }
    PlayerGoal Goal() const override { return {PlayerGoal::Wait}; }
    bool Update(float dt) override;
    float elapsed = 0, time = 0;
    bool repeat = false, alwaysCount = false, aiVO = false;
};

class CCinematicTrigger : public CExpression {
public:
    explicit CCinematicTrigger(uint32_t c) : crc(c) {}
    const char* Name() const override { return "CCinematicTrigger"; }
    bool Update(float) override;
    uint32_t crc = 0;
};

// 0x2fe270, set by the support order after checking the level's target box.
class CSpecialAssetTrigger final : public CExpression {
public:
    PlayerGoal Goal() const override { return {PlayerGoal::Support}; }
    bool Update(float) override;
};

class CCinematicPausedTrigger : public CExpression {
public:
    explicit CCinematicPausedTrigger(uint32_t c) : crc(c) {}
    const char* Name() const override { return "CCinematicPausedTrigger"; }
    bool Update(float) override;
    uint32_t crc = 0;
};

class CCurrentTeamTrigger : public CExpression {
public:
    explicit CCurrentTeamTrigger(int t) : team(t) {}
    const char* Name() const override { return "CCurrentTeamTrigger"; }
    PlayerGoal Goal() const override { return {PlayerGoal::Team, {}, team}; }
    bool Update(float) override;
    int team = 0;
};

class CIssueCommandTrigger : public CExpression {
public:
    CIssueCommandTrigger(int a, int t, bool l);
    const char* Name() const override { return "CIssueCommandTrigger"; }
    PlayerGoal Goal() const override { return {locked ? PlayerGoal::None : PlayerGoal::Press, {}, action}; }
    bool Update(float) override;
    int action = 0, team = 0;
    bool locked = false;
};

class CManualTrigger : public CExpression {
public:
    explicit CManualTrigger(uint32_t c) : crc(c) {}
    const char* Name() const override { return "CManualTrigger"; }
    uint32_t crc = 0;
};
// CManualTrigger::CreateTrigger 0x2f62f8 (value, enable, CRC)
CTrigger CreateManualTrigger(bool value, bool enable, uint32_t crc);

class CSoldierModeTrigger : public CExpression {
public:
    const char* Name() const override { return "CSoldierModeTrigger"; }
    PlayerGoal Goal() const override { return {PlayerGoal::SoldierView}; }
    bool Update(float) override;
};

// CGPSTrigger (Update 0x3037d8): the HUD in the GPS (CHUDCmd superstate 4, CHUDGPSState)
class CGPSTrigger : public CExpression {
public:
    const char* Name() const override { return "CGPSTrigger"; }
    PlayerGoal Goal() const override { return {PlayerGoal::Gps}; }
    bool Update(float) override;
};

class CM203CursorTrigger : public CExpression {
public:
    const char* Name() const override { return "CM203CursorTrigger"; }
    bool Update(float) override;
};

class CGrenadeCursorTrigger : public CExpression {
public:
    const char* Name() const override { return "CGrenadeCursorTrigger"; }
    PlayerGoal Goal() const override { return {PlayerGoal::GrenadeCursor}; }
    bool Update(float) override;
};

class CMovementCursorActiveTrigger : public CExpression {
public:
    const char* Name() const override { return "CMovementCursorActiveTrigger"; }
    bool Update(float) override;
};

class CIdleTrigger : public CExpression {
public:
    explicit CIdleTrigger(game::CAISoldier* a) : actor(a) {}
    const char* Name() const override { return "CIdleTrigger"; }
    bool Update(float) override;
    game::CAISoldier* actor = nullptr;
};

class CBusyTrigger : public CExpression {
public:
    explicit CBusyTrigger(game::CAISoldier* a) : actor(a) {}
    const char* Name() const override { return "CBusyTrigger"; }
    bool Update(float) override;
    game::CAISoldier* actor = nullptr;
};

class CAIMoveActionDoneTrigger : public CExpression {
public:
    // Zero team or formation matches any. Only -1 disables a radius or cosine test.
    explicit CAIMoveActionDoneTrigger(uint32_t team, int formation = 0, scene::Vec3 goal = {},
                                     float radius = -1.0f, scene::Vec3 direction = {}, float cosine = -1.0f,
                                     bool formationSufficient = false);
    const char* Name() const override { return "CAIMoveActionDoneTrigger"; }
    bool Update(float) override;

private:
    friend class CScriptManager;
    struct Move {
        int formation;
        scene::Vec3 position;
        scene::Vec3 facing;
    };
    void OnMoveDone(uint32_t team, const Move& move);
    void OnActionsKilled(uint32_t actor);

    uint32_t m_team;
    int m_formation;
    scene::Vec3 m_goal;
    float m_radius;
    scene::Vec3 m_direction;
    float m_cosine;
    bool m_formationSufficient;  // +0x60, constructor 0x2ff418
    std::optional<Move> m_move;
};

// 0x3012b8: the four men of a team in their places of the formation a move to this point makes, asked for once at
// creation (ExtractLiveFormationData 0x2998b8). The radius is compared with the squared distance, as the original does.
class CAIMoveFormationDoneTrigger : public CExpression {
public:
    CAIMoveFormationDoneTrigger(uint32_t team, const scene::Vec3& pos, float radius);
    const char* Name() const override { return "CAIMoveFormationDoneTrigger"; }
    bool Update(float) override;

private:
    float m_radius;
    std::array<const game::CAISoldier*, 4> m_men{};  // by role, 1 to 4
    std::array<scene::Vec3, 4> m_places{};
};

class CLocatorTrigger : public CExpression {
public:
    CLocatorTrigger(const CSpawnLocator* locator, const game::CAISoldier* entity, float radius);
    const char* Name() const override { return "CLocatorTrigger"; }
    PlayerGoal Goal() const override { return {m_goal ? PlayerGoal::Stand : PlayerGoal::None, m_goal.value_or(scene::Vec3{}), 0, 0, m_entity}; }
    bool Update(float) override;

private:
    std::optional<scene::Vec3> m_goal;
    const game::CAISoldier* m_entity;
    float m_radiusSquared;
};

class CBoxTrigger : public CExpression {
public:
    explicit CBoxTrigger(uint32_t name);
    int enteredTeam = 0;
    // GetEntity 0x4d1480 (vtable 0xa4): the head of the entity list Update builds, the first actor found inside (a
    // soldier; null when nothing or only a vehicle is inside)
    const game::CAISoldier* entity = nullptr;
    const char* Name() const override { return "CBoxTrigger"; }
    PlayerGoal Goal() const override { return {m_box ? PlayerGoal::Stand : PlayerGoal::None, m_box ? m_box->transform.Translation() : scene::Vec3{}, 0,
                m_box ? m_box->nameCrc : 0}; }
    bool PointInside(const scene::Vec3& p) const;
    bool CircleInside(const scene::Vec3& p, float radius) const;
    bool Update(float) override;

private:
    std::optional<game::LevelTriggerBox> m_box;
};

// Samples four corresponding preview positions on the ground plane every 0.3 seconds.
class CCursorLocatorTrigger : public CExpression {
public:
    CCursorLocatorTrigger(const CSpawnLocator* locator, float radius, std::optional<int> positionCode = {});
    const char* Name() const override { return "CCursorLocatorTrigger"; }
    PlayerGoal Goal() const override { return {m_hasGoal ? PlayerGoal::Cursor : PlayerGoal::None, m_place, 0, 0, nullptr, this}; }
    bool Update(float dt) override;
    // Where the cursor can stand for it: it keeps away from walls, and behind one the team would take other places. The
    // nth place to try, from the waypoint outwards; false where it does not count.
    static constexpr int kCursorPlaces = 61;
    bool CursorPlace(int n, scene::Vec3* at) const;

    using Slots = std::array<scene::Vec3, 4>;
    static bool Matches(const Slots& expected, const Slots& current, float radiusSquared);

private:
    bool Fits(const scene::Vec3& pos) const;
    Slots m_goal{};
    scene::Vec3 m_place{};
    float m_radiusSquared;
    std::optional<int> m_positionCode;
    float m_elapsed = 0;
    bool m_hasGoal = false;
    bool m_match = false;
};

class CCameraDirectionTrigger : public CExpression {
public:
    CCameraDirectionTrigger(const scene::Vec3& p, float c) : point(p), cosine(c) {}
    const char* Name() const override { return "CCameraDirectionTrigger"; }
    PlayerGoal Goal() const override { return {PlayerGoal::Look, point}; }
    bool Update(float) override;
    scene::Vec3 point;
    float cosine = 0;
};

class CFacingDirectionTrigger : public CExpression {
public:
    CFacingDirectionTrigger(game::CAISoldier* e, const scene::Vec3& d, float t) : entity(e), dir(d), threshold(t) {}
    const char* Name() const override { return "CFacingDirectionTrigger"; }
    bool Update(float) override;
    game::CAISoldier* entity = nullptr;
    scene::Vec3 dir;
    float threshold = 0;
};
// CAISoldier::GetStopFacing 0x24bbc0: a virtual soldier's (+0x60 bit 34, SetVirtual) stored facing; otherwise
// (sin, 0, cos) of the human's orientation (CHuman::GetOrientation 0x108818: _CurAngle)
scene::Vec3 GetStopFacing(const game::CAISoldier* s);
// The pure part of CCameraDirectionTrigger::Update: `view` the camera's row 0, `eye` its row 3
bool CameraFaces(const scene::Vec3& view, const scene::Vec3& eye, const scene::Vec3& point, float cosine);

class CDetectedTrigger final : public CExpression {
public:
    explicit CDetectedTrigger(bool& flag) : detected(flag) {}
    const char* Name() const override { return "CDetectedTrigger"; }
    bool Update(float) override;
private:
    bool& detected;
};

class CBulletTrigger final : public CExpression {
public:
    CBulletTrigger(const game::CAISoldier* actor, const game::LevelBulletTrigger& event)
        : soldier(actor), filter(event) {}
    const char* Name() const override { return "CBulletTrigger"; }
    bool Update(float) override;
    std::vector<game::CAIThreatTracker::Attacker> sources;
private:
    const game::CAISoldier* soldier;
    game::LevelBulletTrigger filter;
};

class CStressLevelTrigger final : public CExpression {
public:
    CStressLevelTrigger(const game::CAISoldier* actor, float limit) : soldier(actor), threshold(limit) {}
    const char* Name() const override { return "CStressLevelTrigger"; }
    bool Update(float) override;
private:
    const game::CAISoldier* soldier;
    float threshold;
};

class CEngagedTrigger final : public CExpression {
public:
    CEngagedTrigger(const game::CAISoldier* actor, uint32_t selector) : soldier(actor), mode(selector) {}
    const char* Name() const override { return "CEngagedTrigger"; }
    bool Update(float) override;
private:
    const game::CAISoldier* soldier;
    uint32_t mode;
    int remaining = 0;
    bool sampled = false;
};

class CCoverTrigger final : public CExpression {
public:
    CCoverTrigger(const game::CAISoldier* actor, float percent) : soldier(actor), threshold(percent) {}
    const char* Name() const override { return "CCoverTrigger"; }
    bool Update(float) override;
private:
    const game::CAISoldier* soldier;
    float threshold;
};

// CEquippedTrigger 0x2fc378 / Update 0x2fc488: the actor holds the named weapon in slot 0 or 1 (the weapon's +4: a
// stationary weapon's instance name, the type otherwise).
class CEquippedTrigger final : public CExpression {
public:
    CEquippedTrigger(const game::CAISoldier* actor, uint32_t weapon) : soldier(actor), name(weapon) {}
    const char* Name() const override { return "CEquippedTrigger"; }
    bool Update(float) override;
private:
    const game::CAISoldier* soldier = nullptr;
    uint32_t name = 0;
};

// CDownTrigger 0x2fb380 / 0x2fb410 accepts an entity or a named prop.
class CDownTrigger : public CExpression {
public:
    explicit CDownTrigger(const game::CAISoldier* actor) : soldier(actor) {}
    explicit CDownTrigger(uint32_t instance) : instanceName(instance) {}
    const char* Name() const override { return "CDownTrigger"; }
    PlayerGoal Goal() const override { return {PlayerGoal::Down, {}, 0, instanceName, soldier}; }
    bool Update(float) override;
private:
    const game::CAISoldier* soldier = nullptr;
    uint32_t instanceName = 0;
};

// CTrainingExitTrigger Update 0x303218: the movement cursor over a lesson exit box (IsCurrentlyOverExitBox 0x206f50,
// only once ActivateExit marked the level complete) and the manager's last digital action the move order (6)
class CTrainingExitTrigger : public CExpression {
public:
    const char* Name() const override { return "CTrainingExitTrigger"; }
    bool Update(float) override;
};

// CFadingTrigger Update 0x2fd020: a script fade is running (CScript::_FadeDelta not 0)
class CFadingTrigger : public CExpression {
public:
    const char* Name() const override { return "CFadingTrigger"; }
    bool Update(float) override;
};

// CGrenadeDetectTrigger::Update 0x2fac10: a released frag (item 1 or 3) whose thrower is hostile to the unit, closer
// than `range` to the unit's world position (the behaviours' GrenadeRange)
class CGrenadeDetectTrigger final : public CExpression {
public:
    CGrenadeDetectTrigger(const game::CAISoldier* actor, float r) : unit(actor), range(r) {}
    const char* Name() const override { return "CGrenadeDetectTrigger"; }
    bool Update(float) override;
private:
    const game::CAISoldier* unit;
    float range;
};

// COutOfAmmoTrigger::Update 0x2fb8a8: the unit's soldier is out of ammunition for the weapon in hand (vtable 0x1c4
// with slot 0: CWeapon::OutOfAmmo 0x139d98)
class COutOfAmmoTrigger final : public CExpression {
public:
    explicit COutOfAmmoTrigger(const game::CAISoldier* actor) : unit(actor) {}
    const char* Name() const override { return "COutOfAmmoTrigger"; }
    bool Update(float) override;
private:
    const game::CAISoldier* unit;
};

class CUnsafeGrenadeTrigger : public CExpression {
public:
    const char* Name() const override { return "CUnsafeGrenadeTrigger"; }
    bool Update(float) override;
};

}  // namespace fsw::script
