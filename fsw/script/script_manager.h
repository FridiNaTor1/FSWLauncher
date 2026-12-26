#pragma once
// CScriptManager (C:/FSW/FSW/Script/CScriptManager.cpp, SLES_531.14; the instance at DAT_00711220, 0x5c8 bytes):
//   the scripts (+0x100 list: AttachScript 0x2ee2f0, CreateNewScript 0x2ee408, GetScript 0x2ef270, Activate 0x2ee888),
//   the enabled expressions (+0x15c count, +0x160 tail, +0x164 head: CExpression::Enable appends), the script actions
//   (+0x174 count, +0x178 tail, +0x17c head: CreateScriptAction<T> appends, KillScriptAction<T> marks),
//   Update 0x2ee900, the spawn locators (+0x120.. AddSpawnLocator 0x2eed80, GetSpawnLocator 0x2eef68 / 0x2ef000),
//   the paths (+0x12c.. AddPath 0x2eeec0, GetPath 0x2ef178 / 0x2ef210; CMultiPath::ParseAndCreate 0x2e28e0),
//   the control locks: +0x98.. one byte per TUIActionID (33), +0xb9 locks on, +0xbb the "movement locked" text
//   (1 from the constructor), +0xd0 the last digital action, +0xd4 the locked action tried, +0xd8 the last analog
//   action; GetDigitalIndex 0x2ef518, GetAnalogIndex 0x2ef7c0, GetDigitalIsLocked 0x2ef860, GetAnalogIsLocked
//   0x2ef980, LockInput 0x2efa70, IsLocked 0x2efac0, LockAll 0x2efad0; SetLastExpression 0x2ef448.
// The script action (0x14 bytes: +0 new, +1 killed, +4 delay, +8 accumulated, +0xc the condition, +0x10 the callback
// instance; CScriptAction::Process 0x2f4a20). The original finds the callback by the CRC of "Class::Method"
// (ZeroTree at +0x180); the port keeps the CRC for KillScriptAction and a bound member function to call.
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "game/level_data.h"
#include "scene/scene_math.h"
#include "script/expression.h"

namespace fsw::game { class CAISoldier; class CAITeam; }

namespace fsw::script {

class CScript;

// TUIActionID: the HUD's actions the script manager can lock (GetDigitalIndex / GetAnalogIndex)
enum TUIActionID {
    kActNone = 0,
    kActDPadUp = 1, kActDPadDown = 2, kActDPadLeft = 3, kActDPadRight = 4,
    kActTargetPress = 5, kActMoveCursorHold = 6, kActMoveCursor = 7,
    kActSwitchTeam = 8, kActButton10 = 9, kActButton11 = 10, kActMoveCursorRepeat = 11, kActTargetRepeat = 12,
    kActSwitchTeamRepeat = 13, kActButton11Repeat = 14, kActButton10Repeat = 15,
    kActL3 = 0x10, kActR3 = 0x11, kActGrenade1 = 0x12, kActGrenade2 = 0x13, kActGrenade3 = 0x14,
    kActTargetFire = 0x15, kActCursorAtWaypoint = 0x17, kActR2 = 0x18, kActL2 = 0x19,
    kActButton6 = 0x1a, kActLeftStick = 0x1b, kActLeftStickCursor = 0x1c, kActRightStick = 0x1d, kActR1 = 0x1e,
    kActL1 = 0x1f, kActButton6Target = 0x20,
    kActCount = 33
};

struct CSpawnLocator {  // 0x1c: +0 position (the matrix's row 3), +0xc direction (row 0), +0x18 name CRC
    scene::Vec3 pos{}, dir{};
    uint32_t crc = 0;
};

struct CPath {  // CMultiPath (0x1c): +0xc name CRC, the locators ("waypoint%d"), the links (NextNode_AddNodeID)
    uint32_t crc = 0;
    std::vector<CSpawnLocator> locators;
    std::vector<std::pair<int, int>> links;
    const CSpawnLocator* GetLocator(int i) const {  // CPath::GetLocator 0x2e26a8
        return i >= 0 && size_t(i) < locators.size() ? &locators[size_t(i)] : nullptr;
    }
};

class CScriptManager {
public:
    static CScriptManager* Get();
    void Reset();  // a new mission (CScriptManager's constructor state)

    const std::vector<game::CAISoldier*>& GetHumanTargetList() const { return m_humanTargets; }  // 0x2ef2d8

    // ---- scripts
    void AttachScript(std::unique_ptr<CScript> s);
    CScript* CreateNewScript(uint32_t crc, bool active);  // CScript::CreateScript(crc, crc, 0, active)
    CScript* GetScript(uint32_t crc) const;
    void Setup();     // 0x2ee4c8 (native producers call the handlers directly)
    void Activate();  // 0x2ee888: every script's SetActive(its descriptor's active flag)
    void Render();    // 0x2eec58 (the scripts' OnRender: their text / borders / fades)
    const std::vector<std::unique_ptr<CScript>>& Scripts() const { return m_scripts; }

    // ---- expressions and actions
    void EnableExpression(CExpression* e);   // CExpression::Enable's list half
    void DisableExpression(CExpression* e);  // CExpression::Disable's
    using Callback = std::function<int()>;
    // CreateScriptAction<T>: an action only for a condition (AddRef, AddUpdateRef); `crc` names the callback
    void CreateScriptAction(CScript* owner, uint32_t crc, Callback fn, const CCondition& cond, float delay = 0.0f);
    // Cursor and station bindings belong to the new HUD. Rebuild their
    // listeners on deployment even if they already registered on the old HUD.
    void CreateRegistration(uint32_t crc, Callback fn, const CCondition& cond, CScript* owner = nullptr);
    struct ActionState {
        uint32_t owner = 0, callback = 0, occurrence = 0;
        bool pending = false;
        bool continuation = false;
        uint32_t behavior = 0;
        int waypoint = -1;
        bool bound = false;  // registration installed, waiting on its release condition
        float accum = 0;
        std::vector<float> timers;
        std::vector<bool> switches;
    };
    std::vector<ActionState> SaveActions() const;
    void TrackBehavior(CScript* host, uint32_t actor, uint32_t key, int waypoint = -1, uint32_t method = 0);
    // developer probe (FSW_DEV_BEHAVIORS): the behaviour started on its unit as its triggers would, or for a name
    // that is no behaviour the manual triggers of that name set; false: none
    bool DevStartBehavior(uint32_t key);
    void QueueRestore(std::function<void()> restore) { m_restore = std::move(restore); }
    // dev only (DevRestoreCheckpoint): the queued restore now, in a level that already activated
    void RunQueuedRestore() {
        auto restore = std::move(m_restore);
        m_restore = {};
        if (restore) restore();
    }
    void RestoreActions(const std::vector<ActionState>& states);
    void KillScriptAction(CScript* owner, uint32_t crc, bool all);  // marks killed (all, else the first)
    void KillAllScriptActions(CScript* owner);                        // KillAllScriptActions<T>: every one of the owner's
    void NotifyMoveActionDone(uint32_t team, int formation, const scene::Vec3& position, const scene::Vec3& facing);
    void NotifyActionsKilled(uint32_t actor);
    // MAICASEVAC {team, soldier} (CAITeamCASEVACAction / CAISoldierTreatAction) to the CCasevacTriggers in use
    // (HandleMsg 0x2ee110)
    void NotifyCasevac(game::CAITeam* team, game::CAISoldier* soldier);
    void Update(float dt);
    float clock = 0;  // the seconds Update has run (the save points' 30 s repeat)
    CExpression* GetLastExpression() const { return m_last; }
    // dev only (game/dev_pupil.h): every waiting action's callback and condition
    void ForEachAction(const std::function<void(uint32_t crc, const CCondition&)>& look) const {
        for (const auto& a : m_actions)
            if (a && !a->killed) look(a->crc, a->cond);
    }
    int ActionCount() const { return int(m_actions.size()); }
    int EnabledCount() const;
    void NotifyExplosion(const scene::Vec3& pos, float radius, int type);
    bool TestExplosions(const scene::Vec3* center, float radius, int type, float dt);
    void BindCursorTriggers(const game::LevelData& data);
    CTrigger ResolveTrigger(const game::LevelTriggerTerm& term) const;
    CCondition CombineTriggers(const std::vector<game::LevelTriggerTerm>& terms) const;
    // the behaviour last started on the unit (0: none)
    uint32_t CurrentBehavior(uint32_t actor) const {
        const auto it = m_behaviors.find(actor);
        return it == m_behaviors.end() ? 0 : it->second.key;
    }
    CTrigger CreateProximityTrigger(uint32_t name) const;
    void BindVehicleTriggers(const game::LevelData& data);
    // One-shot level actions already consumed at the last mission report.
    bool cheatMode = false;  // +0x19d, script cheat gate
    std::set<uint32_t> completedBehaviors;
    // CBehavior +0x122: the behaviour ran its Setup (vtable 0x13c) on its first OnActivate 0x2dd170; saved by
    // CBehavior::LoadSave 0x2dce50 and cleared by OnRecreate 0x2dd0f0
    std::set<uint32_t> setUpBehaviors;
    // RestoreActions is restarting the saved behaviours: their OnActivate already ran before the save (the original
    // restores their script actions instead), so Setup and the activation's one-time state stay as loaded
    bool restoringBehaviors = false;
    // CBehavior::LoadSave 0x2dce50 for every behaviour in script order (the WLD's descriptor order): Setup again
    void SetupAllBehaviors();
    std::vector<game::LevelManualTrigger> ManualStates() const;
    std::vector<std::pair<uint32_t, float>> TimerStates() const;
    void RestoreTimer(uint32_t name, float elapsed);
    void AddManualTrigger(const game::LevelManualTrigger& trigger);
    const CExpression* FindLevelTrigger(uint32_t name) const;
    int SetManualTrigger(bool value, uint32_t name);
    // GetManualTrigger 0x2efc48: the enabled manual triggers named `name`: their count with `value` = how many are
    // set when all agree (0 when none is set), -1 when some are set and some not
    int GetManualTrigger(uint32_t name, int& value) const;
    // CScriptManager::CreateTrigger 0x2ef2f8: the level's trigger of that name (GetScriptTrigger: a box, a level
    // trigger); a name only the scripts set is a manual trigger (CManualTrigger by the name)
    CTrigger CreateNamedTrigger(uint32_t name) const;
    // the actions still waiting (for the logs and the tests): the callbacks' CRCs in list order
    std::vector<uint32_t> PendingActions() const;

    // ---- control locks
    int GetDigitalIndex(int button, int event);
    int GetAnalogIndex(int axes) const;
    bool GetDigitalIsLocked(int button, int event);
    bool GetAnalogIsLocked(int axes, bool outsideDeadZone);
    bool KeepsGPSForNothing() const;
    void LockInput(int id, bool locked);
    bool IsLocked(int id) const { return id >= 0 && id < kActCount && m_lock[id]; }
    void LockAll(bool locked);

    // ---- level data
    void AddSpawnLocator(const scene::Mat4& m, uint32_t crc);
    void AddPath(CPath p);
    void AddActorMove(const game::LevelActorMove& move) { m_actorMoves.push_back(move); }
    const auto& ActorMoves() const { return m_actorMoves; }
    const game::LevelActorMove* GetActorMove(uint32_t crc) const;
    const game::LevelActorMove* GetDownChange(uint32_t unit) const;
    void AddTriggerBox(const game::LevelTriggerBox& box);
    const game::LevelTriggerBox* GetTriggerBox(uint32_t crc) const;
    void BlockEdge(uint32_t point, bool block);
    const auto& BlockedEdges() const { return m_blockedEdges; }
    const CSpawnLocator* GetSpawnLocator(const char* name) const;
    const CSpawnLocator* GetSpawnLocator(uint32_t crc) const;
    const CPath* GetPath(const char* name) const;
    const CPath* GetPath(uint32_t crc) const;

    uint8_t m_lock[kActCount] = {};  // +0x98
    void SoldierDied(game::CAISoldier* actor);
    void SoldierRevived(game::CAISoldier* actor);
    const auto& Casualties() const { return m_casualties; }
    void LoseMission(game::CAISoldier* actor, uint32_t clip, float delay, bool noAid = false);
    uint32_t lossCinematic = 0;
    float lossDelay = 10.f;
    bool aidDisabled = false;      // +0xe0, CMissionScript::OnLose / OnNoAid
    bool locksOn = false;            // +0xb9
    bool GetMovementIsValid(const scene::Vec3& position, int cursorType) const; // 0x2ef458
    bool movementRestricted = false; // +0xba
    struct MovementRule {
        int type = 0x12; // +0xbc, unrestricted
        uint32_t box = 0; // +0xc4, trigger box name
    };
    MovementRule movementRules[2]; // Alpha, then all other teams
    bool movementLockedText = true;  // +0xbb
    int lastDigital = 0;             // +0xd0
    int lockedTried = 0;             // +0xd4
    int lastAnalog = 0;              // +0xd8
    scene::Vec3 targetPos{};         // +0x8c (GetDigitalIndex: the grenade / target cursor's position)

private:
    std::vector<game::CAISoldier*> m_humanTargets;

    // Box triggers walk the full target list backwards, including entries
    // beyond the 128 available to the sight triggers. Only share the
    // selection during the expression pass, never across action callbacks.
    friend class CBoxTrigger;
    struct BoxTarget {
        const game::CAISoldier* actor;
        int team;
        bool alpha, bravo;
    };
    struct BoxGroup {
        uint32_t selector;
        std::vector<BoxTarget> targets;
    };
    std::vector<BoxGroup> m_boxGroups;
    size_t m_usedBoxGroups = 0;
    bool m_updatingExpressions = false;
    struct Action {
        bool fresh = true;   // +0
        bool killed = false; // +1
        float delay = 0;     // +4
        float accum = 0;     // +8
        CCondition cond;     // +0xc
        CScript* owner = nullptr;
        uint32_t crc = 0;
        Callback fn;
        bool registration = false;
        bool release = false;
        size_t slot = 0;
    };
    Action* Install(Action& a);
    bool Process(Action& a, float dt);  // CScriptAction::Process 0x2f4a20: false = remove
    void Remove(Action& a);

    std::vector<std::unique_ptr<CScript>> m_scripts;  // +0x100
    std::multimap<uint32_t, std::weak_ptr<CExpression>> m_manual;
    std::vector<std::weak_ptr<CExpression>> m_enabled; // +0x15c.. (an expression that dies leaves the list)
    std::vector<game::CAISoldier*> m_casualties;  // +0xe8 US casualties, oldest first
    std::vector<std::unique_ptr<Action>> m_actions;   // +0x174..
    std::vector<ActionState> m_initial;
    CScript* m_behaviorHost = nullptr;
    struct BehaviorState {
        uint32_t key;
        int waypoint;
        uint32_t method;
    };
    std::map<uint32_t, BehaviorState> m_behaviors;
    std::function<void()> m_restore;
    CExpression* m_last = nullptr;
    std::vector<game::LevelActorMove> m_actorMoves;
    struct ExplosionEvent {
        scene::Vec3 pos;
        float radius;
        int type;
        float remaining;
    };
    std::vector<ExplosionEvent> m_explosions;
    std::vector<std::pair<uint32_t, CTrigger>> m_levelTriggers;
    std::vector<game::LevelProximityTrigger> m_proximityTriggers;
    std::vector<game::LevelTriggerBox> m_triggerBoxes;
    std::vector<uint32_t> m_blockedEdges;  // +0x1a0, in activation order
    std::vector<CSpawnLocator> m_spawns;  // +0x120..
    std::vector<CPath> m_paths;           // +0x12c..
};

}  // namespace fsw::script
