#pragma once
// The training chapter's scripts (training.rel, "Training.elf"; C:/FSW/FSW/Script/Training):
//   Training (Training1Script, the world file's script): Training 0x1e17560 -> SetupScripts 0x1e17670 (creates
//     "TrainingLesson0Script".."TrainingLesson5Script", inactive), OnActivate 0x1e176d0 -> LoadLesson 0x1e175a8
//     ("TrainingLesson<CSettings +0x1008 + 1>Script" SetActive(true), CSettings +0x1014 = 3, Training1Script
//     SetActive(false)).
//   CMissionScript (main program): Setup 0x2e31a0, OnActivate 0x2e3230.
//   LessonBase (0x1e15828..0x1e2eb00): the lessons' shared steps (Setup 0x1e182b8, OnActivate 0x1e19158, the locks,
//     the instructor's lines (Say / PlayCinema), the training icons, the team requirement, PositionCharacters /
//     PositionCamera).
//   Lesson1 (TrainingLesson1Script, MOUT 1: 0x1ddb048..0x1de4f00): Setup 0x1ddc228, OnActivate 0x1ddb068, DoIntro
//     0x1ddc438, OnPart1Start 0x1ddd648 and the Lesson1Event chain.
// The member names keep the original's field offsets (m_334 = this+0x334) so the code reads against the decompile.
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <vector>

#include "scene/scene_math.h"
#include "script/script.h"

namespace fsw::game {
class CAISoldier;
class CAITeam;
struct CHUDIconPanelEx;
struct CTrainingArrow;
}  // namespace fsw::game

namespace fsw::script {

// the module's constructors / destructors (main/dllreg.cpp: training.rel)
void TrainingModuleRegister();
void TrainingModuleUnregister();

// A script action's callback: the original's TScriptCallback<T> found by CalcStrCRC("Class::Method")
struct ScriptCallback {
    uint32_t crc = 0;
    std::function<int()> fn;
    explicit operator bool() const { return bool(fn); }
};

// CBitStream (WriteBit / ReadBit): the bits a script's LoadSave writes into the checkpoint and reads back in order
struct CBitStream {
    std::vector<bool> bits;
    size_t pos = 0;
    void WriteBit(bool bit) { bits.push_back(bit); }
    bool ReadBit() { return pos < bits.size() && bits[pos++]; }
    // WriteBits(v, 32) / Read32Bits: a word, lowest bit first
    void WriteBits(uint32_t v, int n) {
        for (int i = 0; i < n; ++i) WriteBit((v >> i) & 1u);
    }
    uint32_t Read32Bits() {
        uint32_t v = 0;
        for (int i = 0; i < 32; ++i) v |= uint32_t(ReadBit()) << i;
        return v;
    }
};

// CCasualitiesTrigger (0x2fc650..0x2fcd30; CreateTrigger(threshold, side mask, team CRC)): true while more casualties
// than the threshold lie in the script manager's lists. The scripts use side mask 1 (the US casualties, +0xe8) with
// the wildcard team 0xaf55cd8f only; `subject` is the last one counted.
class CCasualitiesTrigger final : public CExpression {
public:
    explicit CCasualitiesTrigger(unsigned limit) : threshold(limit) {}
    const char* Name() const override { return "CCasualitiesTrigger"; }
    bool Update(float) override;
    game::CAISoldier* subject = nullptr;
private:
    unsigned threshold;
};

class CMissionScript : public CScript {
public:
    // LoadSave (vtable; CMissionScript::LoadSave 0x2e2e28 for the base state, which the checkpoint's world record
    // holds): a mission's own bits after it (Chapter3_2 0x1e3e7c8, Chapter6_2 0x1e425c8); `save` false reads them back
    // after the level's actions are restored
    virtual void LoadSave(CBitStream&, bool) {}
    // A mission report can be later than the initial checkpoint. Rebind chapter waits
    // after the manual triggers and ACTS have loaded, including older saves without the station list.
    virtual void ResumeReport(bool /*hasCasevacs*/) {}
    virtual bool Setup();               // vtable 0x13c (0x2e31a0)
    void OnActivate(bool on) override;  // 0x2e3230
    // vtable 0x174 (CMissionScript::OnIntro 0x4cc890 does nothing): the mission's intro, from OnReturnControl
    virtual void OnIntro() {}
    void KillNoAid();
    void KillLose();
    void SetupCasualties();
    // IsReadyToSave 0x2e2e18: +0x188 (set by OnNeedAid, cleared by OnAided) holds every save
    bool NeedsAid() const { return patient != nullptr; }

private:
    int OnReturnControl();
    int OnNeedAid();
    int OnLose();
    int OnAided();
    int OnTreated();
    int OnNoAid();
    game::CAISoldier* patient = nullptr;  // +0x18c
};

class Training : public CScript {
public:
    Training();
    const char* Name() const override { return "Training1Script"; }
    void OnActivate(bool on) override;
    void SetupScripts();
    void LoadLesson();
};

class LessonBase : public CMissionScript {
public:
    LessonBase();
    bool Setup() override;
    void OnActivate(bool on) override;
    virtual void DoIntro() {}          // vtable 0x1f4
    virtual void SetupObjectives() {}  // vtable 0x1fc

    // the steps
    void SetupAllIcons();
    game::CHUDIconPanelEx* AddIcon(const char* name);
    void PositionCharacters(const char* lesson);
    void PositionCamera(const char* lesson);
    void SetupCharacter(int role, uint32_t team, const CPath* path, int locator);
    void SetupCharacter(const CPath* path, const char* name);
    void SetPlayerInvincible(bool on);
    void MakeSafe(bool on);
    void LockAllSoft();
    void SkipAhead();
    void KillSounds();
    void HideAllIcons();
    void HideTank() {}  // 0x1e17468: "L5_Armor_00" (no vehicle in the other lessons)
    void Say(int n);
    void Say(const char* cue);
    CCondition GetZCond(const char* name);
    CTrigger CursorCond(const CSpawnLocator* locator, float radius, std::optional<int> positionCode = {});
    CTrigger GetWCond(const CSpawnLocator* locator, int waypoint, int team, float cursorRadius, float locatorRadius,
                      std::optional<int> positionCode = {});
    // GetWCond 0x1e1c1d0 (waypoint, team CRC, LessonBase::WaypointType): the waypoint of the team's own path (+0x300
    // [1] Alpha / [2] Bravo) or of the lesson path [0], the cursor condition and the leader's arrival by type
    CTrigger GetWCond(int waypoint, uint32_t teamCrc, int type);
    void KillWCond() { Kill("LessonBase::OnAtWaypoint"); }  // 0x1e1cd40
    void PressAndHoldBRemind();                                 // 0x1e15920
    void StopActions();                                         // 0x1e15a58
    void ActivateExit(int lesson);                              // 0x1e1fbe0
    // ActivateOF 0x1e1b990 (name, slot): the opponent's down condition, its actor active and vulnerable, its
    // "L<n>_BH_OF<ab>" behaviour script on
    CTrigger ActivateOF(const char* name, int slot);
    int OnLessonComplete();   // 0x1e1dd10
    int OnLessonOuttro();     // 0x1e1ded0
    void OnMovieDone() override;  // 0x1e176f0
    int OnStartNextLesson();  // 0x1e1df30
    void CatchMoveOrder();
    void KillCatchMoveOrder();
    // the standard step: the next event once the instructor's line is done and the HUD is not in soldier mode
    void NextAfterLine(const ScriptCallback& next);
    void ChangeInvincibility(const char* name, bool on);  // 0x1e1c158
    int OnCursorAtTRWaypoint();
    int OnCursorNotAtTRWaypoint();
    int OnAtWaypoint();
    void PlayCinema(const char* name, game::CAISoldier* actor);
    void RequireTeam(int team, ScriptCallback next);
    void DisplayIconIn(float t);
    static void SetPropsVisible(bool on, const char* prefix);
    void ActivateCharacters(bool on, const char* prefix);
    // 0x1e1e7a8: NPCSoldier1, L5_Charlie_G, NPCSoldier2 and MEDIC1 (all placed in MOUT 1) SetActive(on); (on: lesson
    // 5's wounded Charlie carry set-up, with lesson 5)
    void DeactivateCharlie(bool on);
    void RemoveAmmo();
    // AddTrainingObjective 0x1e1e970: the position of `name` (an entity script's actor, a spawn locator, a prop) into
    // the objective positions (+0x4bc) at `slot`, the objective `obj` there (with both descriptions or none)
    void AddTrainingObjective(int slot, const char* name, const char* obj, const char* desc, const char* shortDesc);
    void AddTrainingObjective(int slot, const scene::Vec3& pos, const char* obj, const char* desc,
                              const char* shortDesc);  // 0x1e1ec90
    // 0x1e197f8: "Objective%d" alone active (ShowObjectiveAlpha 0x1e19860 "ObjectiveA%d", ShowObjectiveBravo 0x1e198c8)
    void ShowObjective(int n, const char* prefix = "Objective");

    // the actions
    int OnUnlockControls();
    int OnCorrectTeam();
    int DisplayReminderIcon();
    int OnKillCinemas() { return 0; }
    int OnDisableDeath();
    int OnEnableDeath();
    int OnLessonFailed();
    int OnReloadTraining();
    int OnUnlockUnusedDPad();
    int OnLockUnusedDPad();
    int OnZCondMet();
    void StartFSSequence(scene::Vec3 target, const ScriptCallback& next, int team);
    void FSCleanup();
    int OnFSExpectTargetButton();
    int OnFSExpectTargetFace();
    int OnFSExpectA();
    int OnFSPrematureA();
    int OnFSSuppress();
    void PlayReprimandCue(int cue, float delay);
    int UnlockCue();
    int m_lockedCue = -1;
    int OnFSComplete();
    int OnFSWrongTeam();
    scene::Vec3 m_fsTarget;
    ScriptCallback m_fsNext;
    int m_fsTeam = 0;
    void UnlockLesson();
    CTrigger IsInGPS();

    template <class T>
    ScriptCallback Cb(int (T::*f)(), const char* name) {
        T* self = static_cast<T*>(this);
        return {ActionCRC(name), [self, f]() { return (self->*f)(); }};
    }
    void Kill(const char* name, bool all = true) { CScriptManager::Get()->KillScriptAction(this, ActionCRC(name), all); }

    // ---- the original's fields (this + offset)
    bool m_1c0 = false, m_1c1 = false, m_1c2 = false, m_1c3 = false, m_1c4 = false, m_1c5 = false;
    bool m_31c = false;
    CTrigger m_1c8, m_1dc, m_1f0, m_204, m_218, m_25c, m_270, m_334, m_348, m_35c, m_384, m_4c4, m_4d8, m_4dc, m_4e0,
        m_4e4, m_520, m_55c, m_570, m_5dc, m_5f0, m_618, m_62c, m_640, m_654;
    CTrigger m_cursorAtWaypoint;
    int m_waypointTeam = 0;
    ScriptCallback m_22c;  // RequireTeam's next step
    int m_2a0 = 0;         // the lesson
    float m_378 = 0, m_37c = 0, m_380 = 0, m_398 = 0;
    game::CHUDIconPanelEx* m_39c = nullptr;           // the icon DisplayReminderIcon shows
    std::map<int, game::CHUDIconPanelEx*> m_icon;     // 0x3f8..0x494 by offset
    std::vector<game::CHUDIconPanelEx*> m_498;        // every icon (HideAllIcons)
    std::vector<int> m_670;                           // the D-pad actions the lesson taught (UnlockLesson)
    game::CAISoldier* m_6ec[4] = {};                  // Alpha by role 4, 3, 1, 2 (0x6bc.. their IDs)
    game::CAISoldier* m_6fc[4] = {};                  // Bravo by role 4, 3, 1, 2
    game::CAISoldier *m_70c = nullptr, *m_710 = nullptr, *m_714 = nullptr;  // NPCSoldier1, L5_Charlie_G, NPCSoldier2
    game::CAISoldier* m_718 = nullptr;                // PlatoonLeader
    game::CAITeam *m_71c = nullptr, *m_720 = nullptr; // the Alpha / Bravo teams
    std::vector<scene::Vec3> m_4a4;                   // the lesson path's locator positions (+0x4a8, count +0x4a4)
    std::vector<scene::Vec3> m_4ac, m_4b4;  // Alpha and Bravo objective positions
    std::array<scene::Vec3, 32> m_4bc{};              // the training objectives' positions (+0x4c0, 32)
    std::vector<const char*> m_310, m_318;            // the path objectives' short / long descriptions
    std::array<const CPath*, 3> m_paths{};            // +0x300: [0] the lesson path, [1] Alpha's, [2] Bravo's
    std::array<CTrigger, 4> m_down{};                 // +0x594: ActivateOF's down conditions by slot
    // the compass directions (Setup: 1e9 away) North (0, 0, -1e9), South (0, 0, 1e9), East (1e9, 0, 0), West (-1e9, 0,
    // 0)
    scene::Vec3 m_688{0, 0, -1e9f}, m_694{0, 0, 1e9f}, m_6a0{1e9f, 0, 0}, m_6ac{-1e9f, 0, 0};
};

class Lesson1 : public LessonBase {
public:
    const char* Name() const override { return "TrainingLesson1Script"; }
    bool Setup() override;
    void OnActivate(bool on) override;
    void DoIntro() override;
    void SetupOpfors() { ActivateCharacters(false, "L1_"); }

    // Event10-style: teach a D-pad order (the icon at once or after the reminder time), the next event on the order
    // for `team`; Event11-style: the next event on button 6 (Cancel) or after `t` seconds
    void TeachDPad(int dpad, int iconSlot, int team, bool iconNow, const ScriptCallback& next);
    void AfterOrder(float t, bool flash, const ScriptCallback& next);
    void SayLocked(int n, const ScriptCallback& next);

    int OnPart1Start();
    int Lesson1Event1();
    int Lesson1Event2();
    int Lesson1Event3();
    int Lesson1Event4();
    int Lesson1Event5();
    int Lesson1Event6();
    int Lesson1Event7();
    int Lesson1Event8();
    int Lesson1Event9();
    int Lesson1Event10();
    int Lesson1Event11();
    int Lesson1Event12();
    int Lesson1Event13();
    int Lesson1Event14();
    int Lesson1Event15();
    int Lesson1Event16();
    int Lesson1Event17();
    int Lesson1Event18();
    int Lesson1Event19();
    int Lesson1Event20();
    int Lesson1Event21();
    int Lesson1Event22();
    int Lesson1Event23();
    int Lesson1Event24();
    int Lesson1Event25();
    int Lesson1Event26();
    int Lesson1Event27();
    int Lesson1Event28();
    int Lesson1Event29();
    int Lesson1Event30();
    int Lesson1Event31();
    int Lesson1Event32();
    int Lesson1Event33();
    int Lesson1Event34();
    int Lesson1Event35();
    int Lesson1Event36();
    int Lesson1Event37();
    int OnPart2Start();
    int OnBravoTLLeave();
    int OnBravoARLeave();
    int OnBravoRLeave();
    int OnBravoGLeave();
    int DeactivateBravo();
    int Lesson1Event39();
    int Lesson1Event40();
    int Lesson1Event41();
    int Lesson1Event42();
    int Lesson1Event43();
    int Lesson1Event44();
    int Lesson1Event45();
    int Lesson1Event46();
    int Lesson1Event47();
    int Lesson1Event48();
    int Lesson1Event49();
    int Lesson1Event50();
    int Lesson1Event51();
    int Lesson1Event52();
    int Lesson1Event53();
    int Lesson1Event54();
    int Lesson1Event55();
    int OnPart3Start();
    int Lesson1Event57();
    int Lesson1Event58();
    int Lesson1Event59();
    int Lesson1Event60();
    int Lesson1Event61();
    int Lesson1Event62();
    int Lesson1Event63();
    int Lesson1Event64();
    int Lesson1Event65();
    int Lesson1Event66();
    int Lesson1Event67();
    int Lesson1Event68();
    int Lesson1Event69();
    int Lesson1Event70();
    int Lesson1Event71();
    int Lesson1Event72();
    int Lesson1Event73();
    int Lesson1Event74();
    int Lesson1Event75();
    int Lesson1Event76();
    int Lesson1Event77();
    int Lesson1Event78();
    int Lesson1Event79();
    int Lesson1Event80();
    int Lesson1Event81();
    int Lesson1Event82();
    int Lesson1Event83();
    int OnPart4Start();
    int Lesson1Event85();
    int Lesson1Event86();
    int Lesson1Event87();
    int Lesson1Event88();
    int Lesson1Event89();
    int Lesson1Event90();
    int Lesson1Event91();
    int Lesson1Event92();
    int Lesson1Event93();
    int Lesson1Event94();
    int Lesson1Event95();
    int Lesson1Event96();
    int Lesson1Event97();
    int Lesson1Event98();
    int OnPart5Start();
    int Lesson1Event100();
    int Lesson1Event101();
    int Lesson1Event102();
    int Lesson1Event103();
    int Lesson1Event104();
    int Lesson1Event105();
    int Lesson1Event106();
    int Lesson1Event107();
    int Lesson1Event108();
    int Lesson1Event109();

    // the opponent L1_OF_00 and the cancel exercise
    void MoveOF(int locator);   // 0x1ddb398
    void OFFire();              // 0x1ddb440 (the combat entry points: script.h HumanPointFire)
    void KillOfActions();       // 0x1ddb618
    void CancelOrderSection(const ScriptCallback& next);  // 0x1ddc948
    int OnCanceled();           // 0x1ddca70
    int OnFailedToCancel0();    // 0x1ddcb10
    int OnFailedToCancel1();    // 0x1ddcce0
    int ShowCancelIcon();       // 0x1ddceb8
    void StartPHReminder();     // 0x1ddaf90
    int RemindToPressAndHold(); // 0x1ddaf10
    void MarkDemonstrationCursor(int locator, int path);  // 0x1ddafe8
    void L1EndButtonSet();      // 0x1ddc4c0
    ScriptCallback m_794;       // CancelOrderSection's next step

    // the facing sequence: StartFacingSequence 0x1ddcf20 (the direction +0x730, the next step +0x73c)
    void SetupObjectives() override;  // 0x1ddbcc8
    void StartFacingSequence(const scene::Vec3& dir, const ScriptCallback& next);
    void KillFacingActions();
    int OnExpectCameraFace();  // 0x1ddd018
    int OnStartFaceDirOver();  // 0x1ddd290
    int OnExpectFaceA();       // 0x1ddd390
    int OnFaceComplete();      // 0x1ddd560
    scene::Vec3 m_730;
    ScriptCallback m_73c;
    CTrigger m_740;            // the camera direction trigger
    bool m_754 = false;        // the camera faced once (OnExpectFaceA)

    CTrigger m_758, m_76c, m_780, m_79c, m_7b0, m_7c4;
    const CPath* m_300 = nullptr;  // *(this+0x300): L1_Path
    const CPath* m_798 = nullptr;  // L1_OF00_Path
    game::CAISoldier* m_7d8 = nullptr;  // sniper
};

class Lesson2 : public LessonBase {
public:
    const char* Name() const override { return "TrainingLesson2Script"; }
    bool Setup() override;                  // 0x1de9ee0
    void OnActivate(bool on) override;      // 0x1de9388
    void DoIntro() override;                // 0x1dea0f8
    void SetupObjectives() override;        // 0x1de9890
    void SetupObjectivesAlpha();            // 0x1de9a08
    void SetupObjectivesBravo();            // 0x1de9c40
    void SetupOpfors() { ActivateCharacters(true, "L2_"); }  // 0x1de9eb8

    int OnPart1Start();
    int Lesson2Event1();
    int Lesson2Event2();
    int Lesson2Event3();
    int Lesson2Event4();
    int Lesson2Event5();
    int Lesson2Event6();
    int Lesson2Event7();
    int Lesson2Event8();
    int Lesson2Event9();
    int Lesson2Event10();
    int Lesson2Event11();
    int Lesson2Event12();
    int Lesson2Event13();
    int Lesson2Event14();
    int Lesson2Event15();
    int Lesson2Event16();
    int Lesson2Event17();
    int Lesson2Event18();
    int Lesson2Event19();
    int Lesson2Event20();
    int Lesson2Event21();
    int Lesson2Event22();
    int OnPart2Start();
    int Lesson2Event24();
    int Lesson2Event25();
    int Lesson2Event26();
    int Lesson2Event27();
    int Lesson2Event28();
    int Lesson2Event29();
    int Lesson2Event30();
    int Lesson2Event31();
    int Lesson2Event32();
    int Lesson2Event33();
    int Lesson2Event34();
    int Lesson2Event35();
    int Lesson2Event36();
    int Lesson2Event37();
    int Lesson2Event38();
    int Lesson2Event39();
    int Lesson2Event40();
    int Lesson2Event41();
    int Lesson2Event42();
    int Lesson2Event43();
    int Lesson2Event44();
    int OnPart3Start();
    int Lesson2Event46();
    int Lesson2Event47();
    int Lesson2Event48();
    int Lesson2Event49();
    int Lesson2Event50();
    int Lesson2Event51();
    int Lesson2Event52();
    int Lesson2Event53();
    int Lesson2Event54();
    int Lesson2Event55();
    int Lesson2Event56();
    int Lesson2Event57();
    int Lesson2Event58();
    int Lesson2Event59();
    int Lesson2Event60();
    int Lesson2Event61();
    int Lesson2Event62();
    int Lesson2Event63();
    int Lesson2Event64();
    int ActivateTimedOf();

    game::CAISoldier *m_730 = nullptr, *m_734 = nullptr;  // L2_OF_00, L2_OF_03
    CTrigger m_738, m_74c;                  // the L2_TR_Exit box, the soldier mode
};

class Lesson3 : public LessonBase {
public:
    const char* Name() const override { return "TrainingLesson3Script"; }
    bool Setup() override;
    void OnActivate(bool on) override;
    void DoIntro() override;
    void SetupObjectives() override;
    int OnPart1Start();
    int Lesson3Event1();
    int Lesson3Event2();
    int Lesson3Event3();
    int Lesson3Event4();
    int Lesson3Event5();
    int Lesson3Event6();
    int Lesson3Event7();
    int Lesson3Event8();
    int Lesson3Event9();
    int Lesson3Event10();
    int Lesson3Event11();
    int Lesson3Event12();
    int Lesson3Event13();
    int Lesson3Event14();
    int Lesson3Event15();
    int Lesson3Event17();
    int Lesson3Event18();
    int Lesson3Event19();
    int Lesson3Event20();
    int Lesson3Event21();
    int Lesson3Event22();
    int Lesson3Event23();
    int Lesson3Event24();
    int Lesson3Event25();
    int Lesson3Event26();
    int Lesson3Event27();
    int Lesson3Event28();
    int M203ExpectTarget();
    int M203ExpectDown();
    int M203ExpectFire();
    int M203Complete();
    int M203Cleanup();
    int Lesson3Event29();
    int Lesson3Event30();
    int Lesson3Event31();
    int Lesson3Event32();
    int Lesson3Event34();
    int Lesson3Event35();
    int Lesson3Event36();
    int Lesson3Event37();
    int Lesson3Event38();
    int Lesson3Event39();
    int Lesson3Event40();
    int Lesson3Event41();
    int Lesson3Event42();
    int Lesson3Event43();
    int Lesson3Event44();
    int Lesson3Event45();
    int Lesson3Event46();
    int Lesson3Event47();
    int Lesson3Event48();
    int Lesson3Event49();
    int Lesson3Event50();
    int Lesson3Event51();
    int Lesson3Event52();
    int Lesson3Event53();
    int Lesson3Event54();
    int Lesson3Event55();
    int Lesson3Event56();
    int Lesson3Event57();
    int Lesson3Event58();
    int OnPart3Start();
    int OnPart2Start();
    int HideWhenDead();
    int OnHide(int index);
    int OnDetectShot();
    int OnDetectMiss();
    std::array<CTrigger, 9> m_down;
    std::array<bool, 9> m_watching{}, m_visible{};
    int m_hidden = 0, m_lastHidden = 0;
    void ShowTarget(bool show, int index);
    int ShowIndicator(int index);
    CTrigger m_744, m_7b4;
    game::CTrainingArrow* m_818 = nullptr;  // the smoke target's circle
};

class Lesson4 : public LessonBase {
public:
    const char* Name() const override { return "TrainingLesson4Script"; }
    bool Setup() override;
    void OnActivate(bool on) override;
    void DoIntro() override;
    void SetupObjectives() override;
    int OnPart1Start();
    int Lesson4Event1();
    int Lesson4Event2();
    int Lesson4Event3();
    int Lesson4Event4();
    int Lesson4Event5();
    void StartBoundSequence(int waypoint, int team, ScriptCallback next);
    int OnCursorInPlace();
    int OnCursorNotInPlace();
    int OnTriedToBoundElsewhere();
    int OnExpectBoundButton();
    int OnExpectBoundFacing();
    int OnExpectActionButton();
    int OnExpectBoundWaypoint();
    int OnAllAtWaypoint();
    int OnExpectStopMoving();
    int OnBoundCondMet();
    int Lesson4Event6();
    int Lesson4Event7();
    int Lesson4Event8();
    int Lesson4Event9();
    int Lesson4Event10();
    int Lesson4Event11();
    int Lesson4Event12();
    int Lesson4Event13();
    int Lesson4Event14();
    int Lesson4Event15();
    int Lesson4Event16();
    int OnL4OF02Dead();
    int OnL4OF02DonePausing();
    int OnL4OF02Deactivate();
    int ActivateSecondOF();
    int OnPart2Start();
    int OnSupExpectTargetButton();
    int OnSupExpectTargetFace();
    int OnSupExpectPHA();
    int OnSupComplete();
    int Lesson4Event18();
    int Lesson4Event19();
    int Lesson4Event20();
    int Lesson4Event21();
    int Lesson4Event22();
    int Lesson4Event23();
    int Lesson4Event24();
    int Lesson4Event25();
    int Lesson4Event26();
    int Lesson4Event27();
    int Lesson4Event28();
    int Lesson4Event29();
    int Lesson4Event30();
    int Lesson4Event31();
    int Lesson4Event32();
    int Lesson4Event33();
    int Lesson4Event34();
    int Lesson4Event35();
    int Lesson4Event36();
    int Lesson4Event37();
    int Lesson4Event38();
    int Lesson4Event39();
    int Lesson4Event40();
    int Lesson4Event41();
    int Lesson4Event42();
    int Lesson4Event43();
    int Lesson4Event44();
    int Lesson4Event45();
    int Lesson4Event46();
    int Lesson4Event47();
    void ClearSupActions();
    void StartSupSequence(int team, ScriptCallback next);
    int Lesson4Event48();
    int Lesson4Event49();
    int Lesson4Event50();
    int Lesson4Event51();
    int Lesson4Event52();
    int Lesson4Event53();
    int Lesson4Event54();
    int Lesson4Event55();
    int Lesson4Event56();
    int Lesson4Event57();
    int Lesson4Event58();
    int Lesson4Event59();
    int Lesson4Event60();
    int Lesson4Event61();
    int Lesson4Event62();
    int Lesson4Event63();
    int Lesson4Event64();
    int Lesson4Event65();
    int Lesson4Event66();
    int Lesson4Event67();
    int Lesson4Event68();
    int Lesson4Event69();
    int Lesson4Event70();
    int Lesson4Event71();
    int Lesson4Event72();
    int Lesson4Event73();
    int Lesson4Event74();
    int Lesson4Event75();
    int Lesson4Event76();
    int LastGuyLeave();
    int LastGuyDeactivate();
    void SetLastOpponentActive(bool activeScene);
    void DamageLessonCover(int index, int amount);
    int DegradeCover0();
    int DegradeCover1();
    int DegradeCover2();
    int DegradeCover3();
    int boundTeam = 0;
    int boundWaypoint = 0;
    ScriptCallback boundNext;
    CTrigger boundCursor;
};

class Lesson5 : public LessonBase {
public:
    const char* Name() const override { return "TrainingLesson5Script"; }
    bool Setup() override;
    void OnActivate(bool on) override;
    void DoIntro() override;
    void SetupObjectives() override;
    void FreeMovement();
    int LateSetup();
    int OnPart1Start();
    int Lesson5Event1();
    int Lesson5Event2();
    int Lesson5Event3();
    int Lesson5Event4();
    int Lesson5Event5();
    int Lesson5Event6();
    int Lesson5Event7();
    int Lesson5Event8();
    int Lesson5Event9();
    int Lesson5Event10();
    int Lesson5Event11();
    int Lesson5Event12();
    int Lesson5Event13();
    int Lesson5Event14();
    int Lesson5Event15();
    int Lesson5Event16();
    int Lesson5Event17();
    int Lesson5Event18();
    int Lesson5Event19();
    int Lesson5Event20();
    int Lesson5Event21();
    int Lesson5Event22();
    int OnSuggestSmoke();
    int OnBoxTrigger();
    // 0x1e0a108: CMissionScript's bits, then the D-pad's team three panel count (CHUDDPad +0x228, 32 bits), +0x738,
    // +0x7c8; a load puts them back and makes Charlie again when it was made (the original also writes the Charlie
    // team's and its two soldiers' save IDs (+0x7cc..+0x7d4) for CLoadSave::SetSaveID: the port's checkpoint keeps
    // no save IDs)
    void LoadSave(CBitStream& stream, bool save) override;
    void MakeThirdAsset();       // 0x1e0a8f0
    void BindWait(uint32_t callback, bool immediate = false);
    void RestoreReportWait(int team, uint32_t next);
    bool resuming = false;
    bool smokeSuggested = false;  // +0x738 (G_UseSmoke played: OnSuggestSmoke plays it once)
    bool thirdAsset = false;      // +0x7c8 (MakeThirdAsset ran)
    void RequestReport();
    int OnExpectReport();
    int OnTheReport();
    void WatchActor(int index, uint32_t pending = 0);
    void ShowL5Objective(const char* name);
    int reportTeam = 1;
    int Lesson5Event23();
    int Lesson5Event24();
    int Lesson5Event25();
    int Lesson5Event26();
    int Lesson5Event27();
    int Lesson5Event28();
    int Lesson5Event29();
    int Lesson5Event30();
    int Lesson5Event31();
    int Lesson5Event32();
    int Lesson5Event33();
    int Lesson5Event34();
    int Lesson5Event35();
    int TankFire0();
    int TankFire1();
    int Lesson5Event36();
    int Lesson5Event37();
    int Lesson5Event38();
    int Lesson5Event39();
    int Lesson5Event40();
    int Lesson5Event41();
    int Lesson5Event42();
    int Lesson5Event43();
    int Lesson5Event43a();
    int Lesson5Event44();
    int Lesson5Event45();
    int Lesson5Event46();
    int OnRequestMS_UP();
    int OnRequestMS_X();
    int OnGotMSCursor();
    int Lesson5Event47();
    int Lesson5Event48();
    int Lesson5Event49();
    int Lesson5Event50();
    void CallAirstrike();  // 0x1e0b3c0
    int Lesson5Event51();
    int OnDestroyTank();
    int Lesson5Event52();
    int Lesson5Event53();
    CTrigger delivered;
    int Lesson5Event54();
    int OnAnyOneTeamHome();
    int OnCarryTeamHome();
    int Lesson5Event55();
    int Lesson5Event56();
    int Lesson5Event57();
    int Lesson5Event58();
    int Lesson5Event59();
};

}  // namespace fsw::script
