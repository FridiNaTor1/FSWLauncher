#include "game/dev_protection.h"
#include "script/training.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>

#include "game/ai.h"
#include "game/rules_manager.h"
#include "game/special_assets.h"
#include "ui/profile.h"
#include "ui/ui_kbm.h"
#include "game/hud_designators.h"
#include "game/hud_gps.h"
#include "game/ai_actions.h"
#include "game/ai_fire.h"
#include "game/ai_cellmap.h"
#include "game/ai_tuning.h"
#include "game/cinematic.h"
#include "game/hud_cmd.h"
#include "game/hud_dpad.h"
#include "game/hud_widgets.h"
#include "game/input_map.h"
#include "effects/particles.h"
#include "effects/effects_manager.h"
#include "game/ai_cellmap.h"
#include "game/movement_cursor.h"
#include "game/target_cursor.h"
#include "game/soldier_tables.h"
#include "game/camera.h"
#include "game/inven.h"
#include "game/objective_manager.h"
#include "game/objects.h"
#include "game/weapon.h"
#include "interface/crc.h"
#include "main/location.h"
#include "main/settings.h"
#include "managers/random_manager.h"
#include "mmi/controller.h"
#include "mmi/system.h"
#include "script/checkpoint.h"
#include "script/triggers.h"
#include "sound/sound_engine.h"
#include "ui/shell.h"

namespace fsw::script {

#define CB(C, f) Cb<C>(&C::f, #C "::" #f)

namespace {
// 0x3011e8 and 0x302ab8. Both rays originate at the camera.
class CFireSectorCursorTrigger final : public CExpression {
public:
    PlayerGoal Goal() const override { return {PlayerGoal::TargetCursor}; }
    bool Update(float) override { return game::CTargetCursor::Get()->active; }
};
class CFireSectorTargetTrigger final : public CExpression {
public:
    explicit CFireSectorTargetTrigger(scene::Vec3 p, float threshold = 0.94f) : target(p), cosine(threshold) {}
    PlayerGoal Goal() const override { return {PlayerGoal::Aim, target}; }
    bool Update(float) override {
        const auto* cursor = game::CTargetCursor::Get();
        const auto* camera = game::GetVideoCamera();
        if (!camera) return false;
        const auto eye = camera->local.Translation();
        return CameraFaces(cursor->GetTargetPos() - eye, eye, target, cosine);
    }
private:
    scene::Vec3 target;
    float cosine;
};

// 0x2ffe00. The lesson passes -1 for the optional direction check.
// Only releases after the expression is created count.
class CAIGrenadeThrownTrigger final : public CExpression {
public:
    explicit CAIGrenadeThrownTrigger(int id)
        : item(id), initial(game::CAIManager::Get()->ReleaseCount(id)) {}
    bool Update(float) override { return game::CAIManager::Get()->ReleaseCount(item) != initial; }
private:
    int item;
    unsigned initial;
};

class CBoundingTrigger final : public CExpression {
public:
    explicit CBoundingTrigger(int id) : team(id) {}
    PlayerGoal Goal() const override { return {PlayerGoal::Bound, {}, team}; }
    bool Update(float) override { return game::CAIManager::Get()->IsBounding(team); }
private:
    int team;
};

constexpr uint32_t kAlpha = 0x61404271;  // the Alpha team's CRC (FindCharacterIDByRole's team argument)
constexpr uint32_t kBravo = 0x65815fc6;

// CHumanScript::SetIdlePosture(id, posture, false) 0x2e23f0 -> CAISoldier::SetStopPosture(posture, 0, 1)
void SetIdlePosture(game::CAISoldier* s, int posture) {
    if (s) s->SetStopPosture(posture, false, true);
}

// CHumanScript::SetInvincibility 0x2e2588
void SetInvincibility(game::CAISoldier* soldier, bool on) {
    if (soldier && soldier->body) soldier->body->invincible = on;
}

}  // namespace

// ---- the module (training.rel's .ctors: the script factories)
void TrainingModuleRegister() {
    RegisterScript("Training1Script", []() -> std::unique_ptr<CScript> { return std::make_unique<Training>(); });
    RegisterScript("TrainingLesson1Script", []() -> std::unique_ptr<CScript> { return std::make_unique<Lesson1>(); });
    RegisterScript("TrainingLesson2Script", []() -> std::unique_ptr<CScript> { return std::make_unique<Lesson2>(); });
    RegisterScript("TrainingLesson3Script", []() -> std::unique_ptr<CScript> { return std::make_unique<Lesson3>(); });
    RegisterScript("TrainingLesson4Script", []() -> std::unique_ptr<CScript> { return std::make_unique<Lesson4>(); });
    RegisterScript("TrainingLesson5Script", []() -> std::unique_ptr<CScript> { return std::make_unique<Lesson5>(); });
}

void TrainingModuleUnregister() {
    UnregisterScript("Training1Script");
    UnregisterScript("TrainingLesson1Script");
    UnregisterScript("TrainingLesson2Script");
    UnregisterScript("TrainingLesson3Script");
    UnregisterScript("TrainingLesson4Script");
    UnregisterScript("TrainingLesson5Script");
}

// ---- CMissionScript

// 0x2e31a0 also stores LCCHOPPER_START via SetChopperStart 0x1a1778.
// Omitted with its only consumer, the unused PAL airstrike chopper (0x1a1000).
bool CMissionScript::Setup() { return true; }


// CCasualitiesTrigger::Update 0x2fc820 for side mask 1 and the wildcard team 0xaf55cd8f: the threshold is exclusive
// across the squad.
bool CCasualitiesTrigger::Update(float) {
    auto* sm = CScriptManager::Get();
    unsigned count = 0;
    subject = nullptr;
    for (auto* actor : sm->Casualties()) {
        if (!actor->team || !sm->GetScript(actor->name)) continue;
        subject = actor;
        ++count;
    }
    return count > threshold && !(threshold && game::infiniteDowns);
}

// 0x2e3230: Setup (vtable 0x13c), the intro camera ("CAM_INTROPOS" / "CAM_INTROTARGET"), the casualty actions,
// OnReturnControl on the negated lose condition (true on the next script pass), OnIntroText (vtable 0x16c).
// LessonBase cancels both casualty actions immediately.
void CMissionScript::OnActivate(bool) {
    Setup();
    CScriptManager* sm = CScriptManager::Get();
    const CSpawnLocator* pos = sm->GetSpawnLocator("CAM_INTROPOS");
    const CSpawnLocator* tgt = pos ? sm->GetSpawnLocator("CAM_INTROTARGET") : nullptr;
    if (pos && tgt) PositionEventCamera(pos->pos, tgt->pos, 0.0f);
    SetupCasualties();
    CreateAction(&CMissionScript::OnReturnControl, "CMissionScript::OnReturnControl",
                 !CreateTrigger<CCasualitiesTrigger>(1));
}

// 0x2e4028: with no cinematic playing the intro camera is popped (the main camera starts from its matrix), then the
// mission's OnIntro (vtable 0x174) starts its intro.
int CMissionScript::OnReturnControl() {
    if (game::CCinematicManager::Get()->done) RestoreCamera(true);
    OnIntro();
    return 0;
}

// 0x2e33e8: the lose action's condition is the casualties trigger or the manual trigger DEATHHACK (CSoldier::Update
// sets it when a US soldier's ragdoll has lain a second inside one of the AI manager's moving dynamic cells). (The
// original builds both actions only while the byte gp-0x6708 (0x70f3e8, 1 in the image) is set and clears it
// after: the port builds them for every mission, as before.)
void CMissionScript::SetupCasualties() {
    CreateAction(&CMissionScript::OnLose, "CMissionScript::OnLose",
                 CreateTrigger<CCasualitiesTrigger>(1) || CreateManualTrigger(false, true, CalcStrCRC("DEATHHACK")));
    CreateAction(&CMissionScript::OnNeedAid, "CMissionScript::OnNeedAid", CreateTrigger<CCasualitiesTrigger>(0));
}

void CMissionScript::KillLose() {
    KillAction(&CMissionScript::OnLose, "CMissionScript::OnLose", true);
}

void CMissionScript::KillNoAid() {
    KillAction(&CMissionScript::OnNoAid, "CMissionScript::OnNoAid", true);
    KillAction(&CMissionScript::OnNeedAid, "CMissionScript::OnNeedAid", true);
}

int CMissionScript::OnLose() {
    auto* sm = CScriptManager::Get();
    auto* last = sm->GetLastExpression();
    if (auto* either = dynamic_cast<CExpOr*>(last)) last = either->left.get();  // (casualties || DEATHHACK)
    auto* trigger = dynamic_cast<CCasualitiesTrigger*>(last);
    sm->LoseMission(trigger ? trigger->subject : nullptr, sm->lossCinematic, sm->lossDelay);
    return 0;
}

// Pause the injury clock and its reminders together. Turning the
// override off resumes the same remaining duration.
class CAidTimer final : public CTimerTrigger {
public:
    CAidTimer(float duration, bool always) : CTimerTrigger(duration, false, always, false) {}
    bool Update(float dt) override { return !game::infiniteDowns && CTimerTrigger::Update(dt); }
};

class CTreatedTrigger final : public CExpression {
public:
    explicit CTreatedTrigger(game::CAISoldier* s) : actor(s) {}
    const char* Name() const override { return "CTreatedTrigger"; }
    bool Update(float) override {
        const auto& list = CScriptManager::Get()->Casualties();
        return std::find(list.begin(), list.end(), actor) == list.end();
    }
private:
    game::CAISoldier* actor;
};

// OnNeedAid 0x2e62f8. The secure timer stops during cinematics,
// the three reminder timers use the always-count flag.
int CMissionScript::OnNeedAid() {
    auto* sm = CScriptManager::Get();
    auto* last = sm->GetLastExpression();
    if (auto* either = dynamic_cast<CExpOr*>(last)) last = either->left.get();  // (casualties || DEATHHACK)
    auto* trigger = dynamic_cast<CCasualitiesTrigger*>(last);
    if (!trigger || !trigger->subject || sm->aidDisabled || patient) return 0;
    patient = trigger->subject;
    CreateAction(&CMissionScript::OnAided, "CMissionScript::OnAided",
                 CreateTrigger<CPickUpTrigger>(patient->human) || CreateTrigger<CTreatedTrigger>(patient));
    const auto* rules = game::CRulesManager::Get();
    const bool hard = game::CRulesManager::CurrentDifficulty() != game::CRulesManager::Difficulty::easy;
    const float low = hard ? rules->securetimerlowHard : rules->securetimerlowEasy;
    const float high = hard ? rules->securetimerhighHard : rules->securetimerhighEasy;
    // CRulesManager::GetSecureTime 0x19ecd0
    const float time = low + CRandomManager::Get()->GetAIRand()->GetRandFloat() * (high - low);
    game::CHUDDPad::Get()->Injured(patient, time, 0);
    CreateAction(&CMissionScript::OnNoAid, "CMissionScript::OnNoAid", CreateTrigger<CAidTimer>(time, false));
    constexpr float fractions[] = {.25f, .4f, .7f};
    for (int i = 0; i < 3; ++i) {
        const auto suffix = std::to_string(i + 1);
        const auto clip = CalcStrCRC(("I_DyingReminder" + suffix).c_str());
        sm->CreateScriptAction(this, ActionCRC(("CMissionScript::OnInjuredReminder" + suffix).c_str()), [this, clip] {
            if (patient && patient->team && patient->team->leader)
                game::CCinematicManager::Get()->StartCinematic(patient->team->leader, clip, false, false, nullptr, 1.f, false, true);
            return 0;
        }, CreateTrigger<CAidTimer>(time * fractions[i], true));
    }
    return 0;
}

// OnTreated 0x2e6988
int CMissionScript::OnTreated() {
    KillAction(&CMissionScript::OnNeedAid, "CMissionScript::OnNeedAid", true);
    CreateAction(&CMissionScript::OnNeedAid, "CMissionScript::OnNeedAid", CreateTrigger<CCasualitiesTrigger>(0));
    return 0;
}

// OnAided 0x2e67e0
int CMissionScript::OnAided() {
    if (!patient) return 0;
    game::CHUDDPad::Get()->Healed(patient);
    CreateAction(&CMissionScript::OnTreated, "CMissionScript::OnTreated", CreateTrigger<CTreatedTrigger>(patient));
    patient = nullptr;
    KillAction(&CMissionScript::OnNoAid, "CMissionScript::OnNoAid", true);
    for (int i = 1; i <= 3; ++i)
        CScriptManager::Get()->KillScriptAction(this, CalcStrCRC(("CMissionScript::OnInjuredReminder" + std::to_string(i)).c_str()), true);
    return 0;
}

int CMissionScript::OnNoAid() {
    if (patient) CScriptManager::Get()->LoseMission(patient, 0, 5.f, true);
    return 0;
}

// ---- Training

// 0x1e17560
Training::Training() { SetupScripts(); }

// 0x1e17670
void Training::SetupScripts() {
    char name[128];
    for (int i = 0; i < 6; ++i) {
        std::snprintf(name, sizeof name, "TrainingLesson%dScript", i);
        CScriptManager::Get()->CreateNewScript(CalcStrCRC(name), false);
    }
}

// 0x1e176d0
void Training::OnActivate(bool on) {
    if (on) LoadLesson();
}

// 0x1e175a8
void Training::LoadLesson() {
    CSettings* s = CSettings::Get();
    char name[128];
    s->saveType = 3;
    auto& training = *game::CTrainingManager::Get();
    training.ClearTrainingProps();
    std::snprintf(name, sizeof name, "TrainingLesson%dScript", s->missionIndex + 1);
    CScriptManager* sm = CScriptManager::Get();
    if (CScript* l = sm->GetScript(CalcStrCRC(name))) l->SetActive(true);
    if (CScript* t = sm->GetScript(CalcStrCRC("Training1Script"))) t->SetActive(false);
}

// ---- LessonBase

// 0x1e177a8 (the triggers start empty; SetupAllIcons)
LessonBase::LessonBase() { SetupAllIcons(); }

void CScript::Action(const ScriptCallback& cb, const CCondition& cond, float delay) {
    CScriptManager::Get()->CreateScriptAction(this, cb.crc, cb.fn, cond, delay);
}

// 0x1e182b8
bool LessonBase::Setup() {
    m_1c0 = true;
    m_218 = CreateTrigger<CSoldierModeTrigger>();
    m_1dc = CreateTrigger<CMovementCursorActiveTrigger>();
    m_1c4 = m_1c5 = false;
    m_31c = false;
    game::CMovementCursor::Get()->targetRadius = 29.0f;
    m_1c3 = true;
    m_398 = 3.0f, m_378 = 0.1f, m_37c = 0.97f, m_380 = 3.5f;
    m_1c1 = true;
    m_1c2 = false;
    m_39c = nullptr;
    KillSounds();  // (the sound queue +0x3e8 emptied, +0x3e4 = 0)
    // (the +0x590 / +0x598 arrays: the lesson's waypoint IDs; L4_FirePoint (+0x2e0): lesson 4)
    game::CAIManager* ai = game::CAIManager::Get();
    // (CAIManager::DrawVisibleOnly(false), KillLose: no effect here)
    static const int kRoles[4] = {4, 3, 1, 2};
    for (int i = 0; i < 4; ++i) m_6ec[i] = FindCharacterByRole(kRoles[i], kAlpha);
    for (int i = 0; i < 4; ++i) m_6fc[i] = FindCharacterByRole(kRoles[i], kBravo);
    m_718 = FindEntityByName("PlatoonLeader");
    m_70c = FindEntityByName("NPCSoldier1");
    m_710 = FindEntityByName("L5_Charlie_G");
    m_714 = FindEntityByName("NPCSoldier2");
    m_71c = ai->GetTeamByCRC(kAlpha);
    m_720 = ai->GetTeamByCRC(kBravo);
    OnUnlockUnusedDPad();
    return CMissionScript::Setup();
}

// 0x1e18d38: "p<NAME>Icon.tga" on the training manager, its corners, into the icon list
game::CHUDIconPanelEx* LessonBase::AddIcon(const char* name) {
    char tex[128];
    std::snprintf(tex, sizeof tex, "%s%s%s", "p", name, "Icon.tga");
    game::CHUDIconPanelEx* i = game::CTrainingManager::Get()->AddTrainingIcon(tex);
    const float* c = game::HUDConfig().iconCorners;  // (the HUD table: -1.8, 0.9, -1.125, 1.8)
    i->SetCorners(c[0], c[1], c[2], c[3]);
    m_498.push_back(i);
    return i;
}

// 0x1e18e80
void LessonBase::SetupAllIcons() {
    static const struct {
        const char* name;
        int slot;
    } kIcons[] = {
        {"BUTTON_BOUND", 0x3fc}, {"BUTTON_THIRDASSET", 0x3f8}, {"BUTTON_GRENADECURSOR", 0x404},
        {"BUTTON_ACTION", 0x408}, {"BUTTON_CANCEL", 0x40c}, {"BUTTON_REPORT", 0x410}, {"BUTTON_GPS", 0x414},
        {"BUTTON_SWITCH", 0x418}, {"BUTTON_TAKECOVER", 0x420}, {"BUTTON_TARGET", 0x41c}, {"DPAD_DOWN", 0x440},
        {"DPAD_RIGHT", 0x444}, {"DPAD_LEFT", 0x43c}, {"DPAD_UP", 0x438}, {"TRIGGER_SECONDARY", 0x424},
        {"TRIGGER_PRIMARY", 0x428}, {"ANALOG_CAMERA", 0x42c}, {"ANALOG_MOVEMENT", 0x430}, {"FaceNorth", 0x448},
        {"FaceSouth", 0x44c}, {"FaceEast", 0x450}, {"FaceWest", 0x454}, {"HUD_OBJECTIVE_TRIANGLE", 0x46c},
        {"HUD_SHIELD", 0x470}, {"HUD_SHIELD_DEGRADING", 0x474}, {"HUD_OBJECTIVE_DIAMOND", 0x478},
        {"HUD_OPFOR_COVER", 0x47c}, {"HUD_OPFOR_ENGAGED", 0x480}, {"HUD_OPFOR_PINNED", 0x484},
        {"HUD_FRAG_GRENADE", 0x488}, {"HUD_M203_GRENADE", 0x48c}, {"HUD_SMOKE_GRENADE", 0x490},
        {"HUD_CASEVAC", 0x494},
    };
    for (const auto& i : kIcons) m_icon[i.slot] = AddIcon(i.name);
    m_icon[0x464] = m_icon[0x458] = m_icon[0x460] = m_icon[0x45c] = m_icon[0x468] = m_icon[0x408];
    m_icon[0x400] = m_icon[0x3fc];
    m_icon[0x434] = m_icon[0x430];
}

// 0x1e19158
void LessonBase::OnActivate(bool) {
    for (const auto& move : CScriptManager::Get()->ActorMoves()) {
        if (!move.startStatic) continue;
        for (auto* actor : game::CAIManager::Get()->AllSoldiers())
            if (actor->name == move.unit) StartActorBehavior(actor, move.name);
    }
    m_4e4 = CreateManualTrigger(true, true, 0);
    m_334 = CreateTrigger<CCinematicTrigger>(0u);
    m_1f0 = CreateTrigger<CUnsafeGrenadeTrigger>();
    m_204 = CreateTrigger<CIssueCommandTrigger>(18, 0, true);
    m_618 = CreateTrigger<CIssueCommandTrigger>(6, 0, false);
    m_62c = CreateTrigger<CIssueCommandTrigger>(26, 0, false);
    m_640 = CreateTrigger<CIssueCommandTrigger>(5, 0, false);
    m_654 = CreateTrigger<CFireSectorCursorTrigger>();
    m_1c8 = CreateTrigger<CTrainingExitTrigger>();
    m_25c = CreateTrigger<CGrenadeCursorTrigger>();
    m_270 = CreateTrigger<CM203CursorTrigger>();
    m_5dc = CreateTrigger<CCurrentTeamTrigger>(1);
    m_5f0 = CreateTrigger<CCurrentTeamTrigger>(2);
    m_348 = CreateManualTrigger(true, true, 0);
    m_35c = CreateTrigger<CGPSTrigger>();
    CMissionScript::OnActivate(true);
    KillNoAid();
    KillLose();
    CScriptManager::Get()->Update(0.0f);
    m_520 = CreateTrigger<CTimerTrigger>(m_380, false, true, false);
    Action(CB(LessonBase, OnUnlockControls), m_520);
    // (CAIManager::DrawVisibleOnly(false))
    game::CHUDCmd* hud = game::CHUDCmd::Get();
    if (hud->GetCurrTeam() != 1) hud->SwitchTeams(1, false);
    // (CScript::DisableBorders(true): no borders are up)
    char prefix[16];
    for (int i = 1; i <= 5; ++i) {
        std::snprintf(prefix, sizeof prefix, "L%d_", i);
        SetPropsVisible(false, prefix);
    }
    Action(CB(LessonBase, OnKillCinemas), m_62c);
    // (CatchFOW on +0x228: only lessons that set it)
    DoIntro();
}

// 0x1e1a530
void LessonBase::PositionCharacters(const char* lesson) {
    char name[64];
    std::snprintf(name, sizeof name, "%s%s", lesson, "_StartPos");
    const CPath* p = CScriptManager::Get()->GetPath(name);
    SetupCharacter(4, kAlpha, p, 1);
    SetupCharacter(3, kAlpha, p, 2);
    SetupCharacter(2, kAlpha, p, 3);
    SetupCharacter(1, kAlpha, p, 4);
    SetupCharacter(4, kBravo, p, 5);
    SetupCharacter(3, kBravo, p, 6);
    SetupCharacter(2, kBravo, p, 7);
    SetupCharacter(1, kBravo, p, 8);
    SetupCharacter(p, "PlatoonLeader");
}

// 0x1e1a680: the locator's position and direction (vtable 0xdc / 0xe4: SetInitialPosition / SetInitialOrientation),
// the idle posture 0, the AI's actions killed, the actor's +0x98 bit 0x10000
void LessonBase::SetupCharacter(int role, uint32_t team, const CPath* path, int locator) {
    game::CAISoldier* s = FindCharacterByRole(role, team);
    const CSpawnLocator* l = path ? path->GetLocator(locator) : nullptr;
    if (!s || !l) return;
    SetInitialPosition(s, l->pos);
    SetInitialOrientation(s, l->dir);
    SetIdlePosture(s, 0);
    s->KillActions();
    // (CAISoldier +0x98 |= 0x10000: an AI flag, with the AI task)
}

// 0x1e1aae8 (the named one: locator 0, no actor flag)
void LessonBase::SetupCharacter(const CPath* path, const char* name) {
    game::CAISoldier* s = FindEntityByName(name);
    const CSpawnLocator* l = path ? path->GetLocator(0) : nullptr;
    if (!s || !l) return;
    SetInitialPosition(s, l->pos);
    SetInitialOrientation(s, l->dir);
    SetIdlePosture(s, 0);
    s->KillActions();
}

// 0x1e1b1d8
void LessonBase::PositionCamera(const char* lesson) {
    char name[64];
    std::snprintf(name, sizeof name, "%s%s", lesson, "_CAMERA_POS");
    const CPath* p = CScriptManager::Get()->GetPath(name);
    const CSpawnLocator* a = p ? p->GetLocator(0) : nullptr;
    const CSpawnLocator* b = p ? p->GetLocator(1) : nullptr;
    if (a && b) PositionEventCamera(a->pos, b->pos, 0.0f);
}

// 0x1e1abe0
void LessonBase::SetPlayerInvincible(bool on) {
    for (game::CAISoldier* s : m_6ec) SetInvincibility(s, on);
    for (game::CAISoldier* s : m_6fc) SetInvincibility(s, on);
}

// 0x1e1ac68
void LessonBase::MakeSafe(bool on) {
    if (!on) {
        SetPlayerInvincible(false);
        OnEnableDeath();
        return;
    }
    SetPlayerInvincible(true);
    OnDisableDeath();
}

// 0x1e16e38. Both fire teams and the two standing Charlie actors.
// L5_Charlie_G begins this exercise down and must not trigger a restart.
int LessonBase::OnEnableDeath() {
    Kill("LessonBase::OnLessonFailed");
    SetPlayerInvincible(false);
    CCondition down = CreateTrigger<CDownTrigger>(m_70c) ||
                      CreateTrigger<CDownTrigger>(m_714);
    for (auto* soldier : m_6ec) down = down || CreateTrigger<CDownTrigger>(soldier);
    for (auto* soldier : m_6fc) down = down || CreateTrigger<CDownTrigger>(soldier);
    Action(CB(LessonBase, OnLessonFailed), down);
    return 0;
}

// 0x1e1df78
int LessonBase::OnLessonFailed() {
    auto* sm = CScriptManager::Get();
    sm->KillAllScriptActions(this);
    sm->LockAll(true);
    SetBorders(true, false);
    FadeOut(0.25f);
    CSoundEngine::Get()->PlayControlled(CalcLowerCRC("speech::vo_report_DefaultEndGame_PL"), 0.76f, true);
    Action(CB(LessonBase, OnReloadTraining), !CreateTrigger<CFadingTrigger>());
    return 0;
}

// 0x1e1e3b0: LoadLastSavedTrainingFromTraining 0x1d2a20 when the profile has a save.
int LessonBase::OnReloadTraining() {
    const int lesson = CSettings::Get()->missionIndex;
    ReloadTrainingLesson(lesson >= 0 && CProfileManager::Get()->LastTrainingSave(lesson) >= 0);
    return 0;
}

// 0x1e16de0
int LessonBase::OnDisableDeath() {
    SetPlayerInvincible(true);
    Kill("LessonBase::OnEnableDeath");
    Kill("LessonBase::OnLessonFailed");
    return 0;
}

// 0x1e1ce78
void LessonBase::LockAllSoft() {
    CScriptManager* sm = CScriptManager::Get();
    sm->LockAll(true);
    sm->LockInput(29, false);
    sm->LockInput(31, false);
    if (!m_31c) sm->LockInput(30, false);
    sm->LockInput(28, false);
    sm->LockInput(26, false);
    if (m_1c3) sm->LockInput(7, false);
    m_1c2 = false;
}

// 0x1e1cf58 (GrenadeCursorNotTooClose: the grenade cursor's minimum, with the cursor task)
int LessonBase::OnUnlockControls() {
    RestoreCamera(true);
    game::CInput::SetEnable(true);  // CScript::EnableInput 0x2ea500
    if (m_2a0 != 5) {
        DeactivateCharlie(false);
        HideTank();
    }
    if (m_2a0 != 1) SetHumanActive(FindEntityByName("sniper"), false);
    return 0;
}

// 0x1e16128 (lesson 5 keeps its D-pad; lesson 3 or a lesson without +0x1c0 unlocks all four)
int LessonBase::OnUnlockUnusedDPad() {
    if (m_2a0 == 5) return 0;
    Kill("LessonBase::OnUnlockUnusedDPad");
    m_25c = CreateTrigger<CGrenadeCursorTrigger>();
    m_270 = CreateTrigger<CM203CursorTrigger>();
    CScriptManager* sm = CScriptManager::Get();
    if (m_2a0 == 3 || !m_1c0) {
        sm->LockInput(2, false), sm->LockInput(1, false), sm->LockInput(3, false), sm->LockInput(4, false);
    } else {
        sm->LockInput(2, true), sm->LockInput(4, true), sm->LockInput(3, true), sm->LockInput(1, true);
    }
    sm->LockInput(25, false);
    Action(CB(LessonBase, OnLockUnusedDPad), m_25c || m_270);
    return 0;
}

// 0x1e15e40: a grenade cursor up: the D-pad picks the grenade (the ones the HUD has not locked), L2 locked
int LessonBase::OnLockUnusedDPad() {
    if (m_2a0 == 5) return 0;
    Kill("LessonBase::OnLockUnusedDPad");
    m_25c = CreateTrigger<CGrenadeCursorTrigger>();
    m_270 = CreateTrigger<CM203CursorTrigger>();
    CScriptManager* sm = CScriptManager::Get();
    sm->LockInput(2, sm->IsLocked(21));
    sm->LockInput(4, sm->IsLocked(19));
    sm->LockInput(3, sm->IsLocked(18));
    sm->LockInput(1, sm->IsLocked(23));
    sm->LockInput(25, true);
    Action(CB(LessonBase, OnUnlockUnusedDPad), !m_25c && !m_270);
    return 0;
}

// 0x1e1d010: every D-pad action the lesson taught (m_670) and the four order buttons unlocked; with a grenade cursor
// up the D-pad picks a grenade (OnLockUnusedDPad's locks), lesson 3 without one keeps the four locked; L2 locked
// until no cursor is up (OnUnlockUnusedDPad); +0x1c2 when frag (18) or smoke (21) grenades are unlocked
void LessonBase::UnlockLesson() {
    CScriptManager* sm = CScriptManager::Get();
    for (int a : m_670) sm->LockInput(a, false);
    sm->LockInput(2, false), sm->LockInput(1, false), sm->LockInput(3, false), sm->LockInput(4, false);
    m_25c = CreateTrigger<CGrenadeCursorTrigger>();
    m_270 = CreateTrigger<CM203CursorTrigger>();
    if ((m_25c && m_25c.get()->Evaluate()) || (m_270 && m_270.get()->Evaluate())) {
        if (m_2a0 == 3) {
            if (sm->IsLocked(21)) sm->LockInput(2, true);
            if (sm->IsLocked(19)) sm->LockInput(4, true);
            if (sm->IsLocked(18)) sm->LockInput(3, true);
            if (sm->IsLocked(23)) sm->LockInput(1, true);
        }
    } else if (m_2a0 == 3) {
        sm->LockInput(2, true), sm->LockInput(1, true), sm->LockInput(3, true), sm->LockInput(4, true);
    }
    sm->LockInput(25, true);
    Action(CB(LessonBase, OnUnlockUnusedDPad), !m_25c && !m_270);
    if (!sm->IsLocked(18)) m_1c2 = true;
    if (!sm->IsLocked(21)) m_1c2 = true;
}

// 0x1e15ad0: Select (24) unlocked, the GPS button icon up; the condition: in the GPS (m_35c)
CTrigger LessonBase::IsInGPS() {
    CScriptManager::Get()->LockInput(24, false);
    m_icon[0x414]->SetVisible(true);
    return m_35c;
}

// 0x1e1d4a8
void LessonBase::HideAllIcons() {
    for (game::CHUDIconPanelEx* i : m_498) i->SetVisible(false);
}

// 0x1e1aef0 (the sound queue +0x3e8 and the playing queue sound +0x3f4: no lesson ported yet queues one)
void LessonBase::KillSounds() { Kill("LessonBase::OnDoSound"); }

// 0x1e1d510
void LessonBase::SkipAhead() {
    Kill("LessonBase::DisplayReminderIcon");
    KillSounds();
    HideAllIcons();
    SetIdlePosture(m_718, 37);
    CScriptManager* sm = CScriptManager::Get();
    sm->lastDigital = 0;
    sm->lastAnalog = 0;
    sm->lockedTried = 0;
}

// 0x1e1d858
void LessonBase::Say(int n) {
    char name[128];
    std::snprintf(name, sizeof name, "%s%d%s%d", "vo_tutorial_lesson", m_2a0, "_pl_", n);
    PlayCinema(name, m_718);
}

// 0x1e1d7e0 (the "%s%s" name it builds is not used: the cue is the argument)
void LessonBase::Say(const char* cue) { PlayCinema(cue, m_718); }

// 0x1e1da08: zoom on an entity: the reminder icon L1 (0x424) after the reminder time; +0x55c a zoom order (31),
// +0x570 the camera within 0.99 of the entity's position; OnZCondMet on both; the same condition returned
CCondition LessonBase::GetZCond(const char* name) {
    CScriptManager::Get()->LockInput(8, true);
    m_39c = m_icon[0x424];
    DisplayIconIn(m_398);
    game::CAISoldier* e = FindEntityByName(name);
    const scene::Vec3 p = e && e->human ? e->human->curPos : scene::Vec3{};
    m_55c = CreateTrigger<CIssueCommandTrigger>(31, 0, false);
    m_570 = CreateTrigger<CCameraDirectionTrigger>(p, 0.99f);
    Action(CB(LessonBase, OnZCondMet), m_55c && m_570);
    return m_55c && m_570;
}

// 0x1e1dc10: bit 33 of the flags (+0x18) of the object +4 of the first entry of +0x308; no lesson 1 code fills
// +0x308 (SetupPaths / SetupObjNames leave it empty), so the PS2 writes through a null list: nothing here
int LessonBase::OnZCondMet() { return 0; }

// 0x1e1e970 (an entity script found by name: its actor's position at this moment; else a spawn locator; else a
// prop)
void LessonBase::AddTrainingObjective(int slot, const char* name, const char* obj, const char* desc,
                                      const char* shortDesc) {
    scene::Vec3& p = m_4bc[size_t(slot)];
    if (game::CAISoldier* e = FindEntityByName(name)) {
        p = e->human ? e->human->curPos : scene::Vec3{};
    } else if (const CSpawnLocator* l = CScriptManager::Get()->GetSpawnLocator(CalcStrCRC(name))) {
        p = l->pos;
    } else if (const game::CProp* prop = game::CPropManager::Get()->FindGenericProp(CalcStrCRC(name))) {
        p = prop->world->World(prop->node).Translation();
    } else if (game::CPropManager::Get()->FindAnimProp(CalcStrCRC(name)) ||
               game::CTrainingManager::Get()->FindTrainingProp(name)) {
        // 0x1e1e970 accepts either lookup but copies the generic prop's
        // translation. Without a generic prop the measured vector is zero.
        p = {};
    } else {
        MMI::BootLog("LessonBase::AddTrainingObjective: no entity, locator or prop named \"%s\"", name);
        return;
    }
    game::CObjectiveManager* om = game::CObjectiveManager::Get();
    if (!desc || !shortDesc) om->AddObjective(CalcStrCRC(obj), &p, 0, 0);
    else om->AddObjective(CalcStrCRC(obj), &p, CalcStrCRC(desc), CalcStrCRC(shortDesc));
}

void LessonBase::AddTrainingObjective(int slot, const scene::Vec3& pos, const char* obj, const char* desc,
                                      const char* shortDesc) {
    m_4bc[size_t(slot)] = pos;
    game::CObjectiveManager::Get()->AddObjective(CalcStrCRC(obj), &m_4bc[size_t(slot)], CalcStrCRC(desc),
                                                 CalcStrCRC(shortDesc));
}

void LessonBase::ShowObjective(int n, const char* prefix) {
    char name[128];
    std::snprintf(name, sizeof name, "%s%d", prefix, n);
    game::CObjectiveManager* om = game::CObjectiveManager::Get();
    om->DeActivateAllObjectives();
    om->ActivateObjective(CalcStrCRC(name), false);
}

// 0x1e1d8d8
void LessonBase::PlayCinema(const char* name, game::CAISoldier* actor) {
    // A line waits behind the one before it, once in the queue. (The one caller with the last parameter false: the cast
    // keeps its invincibility.)
    game::CCinematicManager::Get()->StartCinematic(actor, CalcStrCRC(name), false, false, nullptr, 1.0f, true, true,
                                                   false, {.resetCamera = false});
    m_334 = CreateTrigger<CCinematicTrigger>(0u);
    SetIdlePosture(m_718, 36);
}

// 0x1e1d9d8
int LessonBase::DisplayReminderIcon() {
    if (m_39c) m_39c->SetVisible(true);
    return 0;
}

// 0x1e1ed68
void LessonBase::DisplayIconIn(float t) {
    m_384 = CreateTrigger<CTimerTrigger>(t, false, true, false);
    Action(CB(LessonBase, DisplayReminderIcon), m_384);
}

// 0x1e1fa78
void LessonBase::RequireTeam(int team, ScriptCallback next) {
    m_22c = std::move(next);
    if (game::CHUDCmd::Get()->GetCurrTeam() == team) {
        OnCorrectTeam();
        return;
    }
    m_icon[0x418]->SetVisible(true);
    CScriptManager::Get()->LockInput(8, false);
    Action(CB(LessonBase, OnCorrectTeam), CreateTrigger<CCurrentTeamTrigger>(team));
}

// 0x1e1fb80
int LessonBase::OnCorrectTeam() {
    HideAllIcons();
    if (m_348) Action(m_22c, m_348);
    return 0;
}

CTrigger LessonBase::CursorCond(const CSpawnLocator* locator, float radius, std::optional<int> positionCode) {
    return CreateTrigger<CCursorLocatorTrigger>(locator, radius, positionCode);
}

CTrigger LessonBase::GetWCond(const CSpawnLocator* locator, int waypoint, int team, float cursorRadius,
                             float locatorRadius, std::optional<int> positionCode) {
    m_1c4 = true;
    m_waypointTeam = team;
    CScriptManager::Get()->LockInput(kActSwitchTeam, true);
    (void)waypoint;  // (the objective: the typed GetWCond shows it)
    auto& cursor = game::CTrainingManager::Get()->Cursor();
    cursor.SetActive(false);
    if (locator && game::CHUDCmd::Get()->world)
        cursor.MarkFormation(*game::CHUDCmd::Get()->world, locator->pos, false);
    m_cursorAtWaypoint = CursorCond(locator, cursorRadius, positionCode);

    const game::CAITeam* fireteam = game::CAIManager::Get()->GetTeamFromUI(team);
    const CTrigger arrived =
        CreateTrigger<CLocatorTrigger>(locator, fireteam ? fireteam->leader : nullptr, locatorRadius);
    Action(CB(LessonBase, OnAtWaypoint), arrived);
    return arrived;
}

// 0x1e1c1d0. The waypoint types: 0 the cursor within 0.1 m of the slots, the leader within 1 m; 1 both 3 m; 2 (+0x1c5
// set) the cursor 0.1 m on a corner, the leader 1 m; 3 (+0x1c5 cleared) the cursor 0.25 m, the leader 0.5 m. The
// cursor condition's OnCursorAtTRWaypoint / OnCursorNotAtTRWaypoint actions (CursorCond 0x1e1a778) are CatchMoveOrder's.
// (type 2 also builds both teams' CAIMoveActionDoneTrigger, which the Alpha / Bravo waypoint does not use)
CTrigger LessonBase::GetWCond(int waypoint, uint32_t teamCrc, int type) {
    m_1c1 = false;
    const int team = teamCrc == kAlpha ? 1 : teamCrc == kBravo ? 2 : 0;
    const CSpawnLocator* locator = nullptr;
    if (team != 0 && m_paths[size_t(team)]) {
        locator = m_paths[size_t(team)]->GetLocator(waypoint);
        ShowObjective(waypoint, team == 1 ? "ObjectiveA" : "ObjectiveB");  // ShowObjectiveAlpha / Bravo
    } else {
        ShowObjective(waypoint);
    }
    if (!locator && m_paths[0]) locator = m_paths[0]->GetLocator(waypoint);
    // the demonstration formation at Bravo's waypoint 1 in lesson 2 and Alpha's waypoint 6 in lesson 4
    if (locator && game::CHUDCmd::Get()->world &&
        ((team == 2 && waypoint == 1 && m_2a0 == 2) || (team == 1 && waypoint == 6 && m_2a0 == 4))) {
        auto& cursor = game::CTrainingManager::Get()->Cursor();
        cursor.MarkFormation(*game::CHUDCmd::Get()->world, locator->pos, true);
        cursor.MarkFormation(*game::CHUDCmd::Get()->world, locator->pos, false);
    }
    float cursorRadius = 0.1f, locatorRadius = 1.0f;
    std::optional<int> code;
    if (type == 1) {
        cursorRadius = locatorRadius = 3.0f;
    } else if (type == 2) {
        m_1c5 = true;
        code = game::CAICellmap::kPosCorner;
    } else if (type == 3) {
        m_1c5 = false;
        cursorRadius = 0.25f;
        locatorRadius = 0.5f;
    }
    const CTrigger arrived = GetWCond(locator, waypoint, team, cursorRadius, locatorRadius, code);
    CatchMoveOrder();
    return arrived;
}

void LessonBase::KillCatchMoveOrder() {
    Kill("LessonBase::OnCursorAtTRWaypoint");
    Kill("LessonBase::OnCursorNotAtTRWaypoint");
}

void LessonBase::CatchMoveOrder() {
    KillCatchMoveOrder();
    CScriptManager::Get()->LockInput(kActMoveCursorHold, true);
    Action(CB(LessonBase, OnCursorAtTRWaypoint), m_cursorAtWaypoint && CreateTrigger<CCurrentTeamTrigger>(m_waypointTeam));
}

int LessonBase::OnCursorAtTRWaypoint() {
    KillCatchMoveOrder();
    if (m_1c4) game::CTrainingManager::Get()->Cursor().SetActive(true);
    CScriptManager::Get()->LockInput(kActMoveCursorHold, false);
    Action(CB(LessonBase, OnCursorNotAtTRWaypoint),
           !m_cursorAtWaypoint || !CreateTrigger<CCurrentTeamTrigger>(m_waypointTeam));
    return 0;
}

int LessonBase::OnCursorNotAtTRWaypoint() {
    game::CTrainingManager::Get()->Cursor().SetActive(false);
    CatchMoveOrder();
    return 0;
}

int LessonBase::OnAtWaypoint() {
    m_1c4 = false;
    KillCatchMoveOrder();
    m_cursorAtWaypoint = {};
    game::CObjectiveManager::Get()->DeActivateAllObjectives();
    auto& cursor = game::CTrainingManager::Get()->Cursor();
    cursor.SetVisible(false);
    cursor.SetActive(false);
    KillSounds();
    return 0;
}

// 0x1e18bb8: the props whose name contains the prefix shown or hidden (CPropManager's list, the prop's +0xa0)
void LessonBase::SetPropsVisible(bool on, const char* prefix) {
    for (const auto* prop : game::CPropManager::Get()->GenericProps()) {
        auto& node = prop->world->NodeAt(prop->node);
        const char* name = InvertCRC(node.nameCrc);
        if (!name || !std::strstr(name, prefix)) continue;
        // Only change visibility. SetActive also changes the dynamic cell.
        if (on) node.flags &= ~2u;
        else node.flags |= 2u;
    }
}

void LessonBase::DeactivateCharlie(bool on) {
    for (const char* n : {"NPCSoldier1", "L5_Charlie_G", "NPCSoldier2", "MEDIC1"}) SetHumanActive(FindEntityByName(n), on);
    if (on) {
        auto* patient = FindEntityByName("L5_Charlie_G");
        game::CMovementCursor::Get()->scriptedCasualty = patient;  // 0x1e1e7a8, cursor +0x2ee8
        if (patient && patient->human) patient->human->Down();
    }
}

// 0x1e18c68: the AI's human targets whose name contains the prefix: their script's SetActive(on)
void LessonBase::ActivateCharacters(bool on, const char* prefix) {
    for (game::CAISoldier* s : CScriptManager::Get()->GetHumanTargetList()) {
        const char* n = InvertCRC(s->name);
        if (n && std::strstr(n, prefix)) SetHumanActive(s, on);
    }
}

namespace {
// RemoveBullets 0x1e1d698 / 0x1e1d6e0: the soldier's weapon 0 (CHuman::GetWeapon) with an empty clip (+0x160)
void RemoveBullets(game::CAISoldier* s) {
    if (s && s->human && s->human->weapons[0]) s->human->weapons[0]->clip = 0;
}
}  // namespace

// 0x1e1d580: the rounds of the Alpha and Bravo inventories, the clips of both teams' four soldiers and the platoon
// leader's
void LessonBase::RemoveAmmo() {
    game::CInvenManager::Get()->GetTeamInven(1)->SetQuantity(0, 0);
    game::CInvenManager::Get()->GetTeamInven(2)->SetQuantity(0, 0);
    for (uint32_t team : {kAlpha, kBravo})
        for (int role : {4, 3, 1, 2}) RemoveBullets(FindCharacterByRole(role, team));
    RemoveBullets(FindEntityByName("PlatoonLeader"));
}

// ---- Lesson1

// 0x1ddc228
bool Lesson1::Setup() {
    if (!active) return false;
    LessonBase::Setup();
    // (SetupPaths / SetupObjNames: the lesson's waypoint names) the grenades (items 1..4) of Alpha and Bravo
    for (int team = 1; team <= 2; ++team)
        for (int item = 1; item <= 4; ++item) game::CInvenManager::Get()->GetTeamInven(team)->SetQuantity(item, 0);
    RemoveAmmo();
    CScriptManager* sm = CScriptManager::Get();
    m_300 = sm->GetPath("L1_Path");
    m_paths[0] = m_300;
    m_798 = sm->GetPath("L1_OF00_Path");
    SetupObjectives();
    m_7d8 = FindEntityByName("sniper");
    SetPlayerInvincible(true);
    m_4c4 = CreateTrigger<CBoxTrigger>(CalcStrCRC("L1_TR_Exit"));
    m_2a0 = 1;
    return true;
}

// 0x1ddb068
void Lesson1::OnActivate(bool on) {
    LessonBase::OnActivate(on);
    PositionCharacters("L1");
    PositionCamera("L1");
    SetPropsVisible(true, "L1_");
    SetupOpfors();
    LockAllSoft();
    m_79c = CreateTrigger<CBusyTrigger>(FindEntityByName("L1_OF_00"));
    m_7b0 = CreateTrigger<CTimerTrigger>(1.0f, false, true, false);
    m_7c4 = CreateTrigger<CTimerTrigger>(1.0f, false, true, false);
    game::g_bHACKTrainingFillAmmo = true;  // (the D-pad shows 100 %)
    m_758 = CreateTrigger<CIssueCommandTrigger>(9, 0, false);
    game::CAISoldier* alphaLeader = m_6ec[0];
    m_780 = CreateTrigger<CLocatorTrigger>(m_300 ? m_300->GetLocator(8) : nullptr, alphaLeader, 1.0f);
    m_76c = CreateTrigger<CLocatorTrigger>(m_300 ? m_300->GetLocator(7) : nullptr, alphaLeader, 1.0f);
    game::CHUDGPSManager::Get()->title = CalcStrCRC("script.generic.Lesson1_Overall");
}

// 0x1ddc438 (the cinematic manager's +0x69 = 0: the lines come from the level's CIN)
void Lesson1::DoIntro() {
    HideTank();
    game::CCinematicManager::Get()->useCommon = false;
    SetPlayerInvincible(true);
    OnPart1Start();
}

void LessonBase::NextAfterLine(const ScriptCallback& next) {
    if (m_334) m_4d8 = m_334;
    Action(next, m_4d8 && !m_218);
}

void Lesson1::SayLocked(int n, const ScriptCallback& next) {
    SkipAhead();
    Say(n);
    LockAllSoft();
    CScriptManager::Get()->LockInput(7, true);
    NextAfterLine(next);
}

// Event10 / 13 / 16 / 19 (team 1: the icon at once) and 24 / 27 / 30 / 33 (team 2: the icon after the reminder time)
void Lesson1::TeachDPad(int dpad, int iconSlot, int team, bool iconNow, const ScriptCallback& next) {
    SkipAhead();
    m_670.push_back(dpad);
    m_39c = m_icon[iconSlot];
    CScriptManager* sm = CScriptManager::Get();
    if (iconNow) {
        sm->LockInput(dpad, false);
        m_39c->SetVisible(true);
    } else {
        DisplayIconIn(m_398);
        sm->LockInput(dpad, false);
    }
    sm->LockInput(8, true);
    m_4d8 = CreateTrigger<CIssueCommandTrigger>(dpad, team, false) && CreateTrigger<CCurrentTeamTrigger>(team);
    Action(next, m_4d8 && !m_218);
}

// Event11 / 14 / 17 / 20 (with the D-pad flash) and 25 / 28 / 31 / 34
void Lesson1::AfterOrder(float t, bool flash, const ScriptCallback& next) {
    SkipAhead();
    if (flash) game::HUDFlash(4, 1.5f);
    m_4dc = CreateTrigger<CIssueCommandTrigger>(26, 0, false);
    m_4e0 = CreateTrigger<CTimerTrigger>(t, false, true, false);
    Action(next, (m_4e0 || m_4dc) && !m_218);
}

// 0x1ddd648
int Lesson1::OnPart1Start() {
    SkipAhead();
    CScriptManager* sm = CScriptManager::Get();
    sm->movementLockedText = false;
    Say(1);
    MakeSafe(true);
    m_31c = true;
    LockAllSoft();
    sm->LockInput(7, true);
    m_1c3 = false;
    NextAfterLine(CB(Lesson1, Lesson1Event1));
    return 0;
}

int Lesson1::Lesson1Event1() {
    SkipAhead();
    Say(2);
    NextAfterLine(CB(Lesson1, Lesson1Event2));
    return 0;
}

int Lesson1::Lesson1Event2() {
    SkipAhead();
    Say(3);
    NextAfterLine(CB(Lesson1, Lesson1Event3));
    return 0;
}

int Lesson1::Lesson1Event3() {
    SkipAhead();
    Say(4);
    NextAfterLine(CB(Lesson1, Lesson1Event4));
    return 0;
}

// 0x1dddb08: switch to Bravo
int Lesson1::Lesson1Event4() {
    SkipAhead();
    RequireTeam(2, CB(Lesson1, Lesson1Event5));
    CScriptManager::Get()->LockInput(7, true);
    return 0;
}

int Lesson1::Lesson1Event5() {
    SayLocked(6, CB(Lesson1, Lesson1Event6));
    return 0;
}

int Lesson1::Lesson1Event6() {
    SkipAhead();
    Say(7);
    game::HUDFlash(4, 3.0f);
    NextAfterLine(CB(Lesson1, Lesson1Event7));
    return 0;
}

// 0x1ddddd0: back to Alpha
int Lesson1::Lesson1Event7() {
    SkipAhead();
    RequireTeam(1, CB(Lesson1, Lesson1Event8));
    CScriptManager::Get()->LockInput(7, true);
    return 0;
}

int Lesson1::Lesson1Event8() {
    SkipAhead();
    Say(8);
    LockAllSoft();
    CScriptManager::Get()->LockInput(7, true);
    game::HUDFlash(4, 3.0f);
    NextAfterLine(CB(Lesson1, Lesson1Event9));
    return 0;
}

int Lesson1::Lesson1Event9() {
    SkipAhead();
    Say(10);
    game::HUDFlash(5, 2.0f);
    NextAfterLine(CB(Lesson1, Lesson1Event10));
    return 0;
}

// the D-pad for Alpha: up (assault), left, down, right
int Lesson1::Lesson1Event10() {
    TeachDPad(1, 0x438, 1, true, CB(Lesson1, Lesson1Event11));
    return 0;
}
int Lesson1::Lesson1Event11() {
    AfterOrder(3.0f, true, CB(Lesson1, Lesson1Event12));
    return 0;
}
int Lesson1::Lesson1Event12() {
    SayLocked(11, CB(Lesson1, Lesson1Event13));
    return 0;
}
int Lesson1::Lesson1Event13() {
    TeachDPad(3, 0x43c, 1, true, CB(Lesson1, Lesson1Event14));
    return 0;
}
int Lesson1::Lesson1Event14() {
    AfterOrder(2.0f, true, CB(Lesson1, Lesson1Event15));
    return 0;
}
int Lesson1::Lesson1Event15() {
    SayLocked(12, CB(Lesson1, Lesson1Event16));
    return 0;
}
int Lesson1::Lesson1Event16() {
    TeachDPad(2, 0x440, 1, true, CB(Lesson1, Lesson1Event17));
    return 0;
}
int Lesson1::Lesson1Event17() {
    AfterOrder(4.0f, true, CB(Lesson1, Lesson1Event18));
    return 0;
}
int Lesson1::Lesson1Event18() {
    SayLocked(13, CB(Lesson1, Lesson1Event19));
    return 0;
}
int Lesson1::Lesson1Event19() {
    TeachDPad(4, 0x444, 1, true, CB(Lesson1, Lesson1Event20));
    return 0;
}
int Lesson1::Lesson1Event20() {
    AfterOrder(2.0f, true, CB(Lesson1, Lesson1Event21));
    return 0;
}
int Lesson1::Lesson1Event21() {
    SayLocked(14, CB(Lesson1, Lesson1Event22));
    return 0;
}

// 0x1ddf948: Bravo's turn
int Lesson1::Lesson1Event22() {
    SkipAhead();
    RequireTeam(2, CB(Lesson1, Lesson1Event23));
    return 0;
}

int Lesson1::Lesson1Event23() {
    SkipAhead();
    Say(16);
    LockAllSoft();
    CScriptManager::Get()->LockInput(7, true);
    CScriptManager::Get()->LockInput(8, true);
    NextAfterLine(CB(Lesson1, Lesson1Event24));
    return 0;
}

int Lesson1::Lesson1Event24() {
    TeachDPad(1, 0x438, 2, false, CB(Lesson1, Lesson1Event25));
    return 0;
}
int Lesson1::Lesson1Event25() {
    AfterOrder(3.0f, false, CB(Lesson1, Lesson1Event26));
    return 0;
}
int Lesson1::Lesson1Event26() {
    SayLocked(17, CB(Lesson1, Lesson1Event27));
    return 0;
}
int Lesson1::Lesson1Event27() {
    TeachDPad(3, 0x43c, 2, false, CB(Lesson1, Lesson1Event28));
    return 0;
}
int Lesson1::Lesson1Event28() {
    AfterOrder(2.0f, false, CB(Lesson1, Lesson1Event29));
    return 0;
}
int Lesson1::Lesson1Event29() {
    SayLocked(18, CB(Lesson1, Lesson1Event30));
    return 0;
}
int Lesson1::Lesson1Event30() {
    TeachDPad(2, 0x440, 2, false, CB(Lesson1, Lesson1Event31));
    return 0;
}
int Lesson1::Lesson1Event31() {
    AfterOrder(3.0f, false, CB(Lesson1, Lesson1Event32));
    return 0;
}
int Lesson1::Lesson1Event32() {
    SayLocked(19, CB(Lesson1, Lesson1Event33));
    return 0;
}
int Lesson1::Lesson1Event33() {
    TeachDPad(4, 0x444, 2, false, CB(Lesson1, Lesson1Event34));
    return 0;
}
int Lesson1::Lesson1Event34() {
    AfterOrder(2.0f, false, CB(Lesson1, Lesson1Event35));
    return 0;
}
int Lesson1::Lesson1Event35() {
    SayLocked(20, CB(Lesson1, Lesson1Event36));
    return 0;
}

int Lesson1::Lesson1Event36() {
    SkipAhead();
    RequireTeam(1, CB(Lesson1, Lesson1Event37));
    return 0;
}

// 0x1de1380 (the taught D-pad list emptied)
int Lesson1::Lesson1Event37() {
    SkipAhead();
    Say(22);
    LockAllSoft();
    CScriptManager::Get()->LockInput(7, true);
    m_670.clear();
    NextAfterLine(CB(Lesson1, OnPart2Start));
    return 0;
}

// 0x1de1538
int Lesson1::OnPart2Start() {
    SkipAhead();
    Say(23);
    // BravoLeaves 0x1ddb680. The four timers run concurrently with the instructor.
    Action(CB(Lesson1, OnBravoTLLeave), CreateTrigger<CTimerTrigger>(2.0f, false, true, false));
    Action(CB(Lesson1, OnBravoARLeave), CreateTrigger<CTimerTrigger>(2.4f, false, true, false));
    Action(CB(Lesson1, OnBravoRLeave), CreateTrigger<CTimerTrigger>(3.0f, false, true, false));
    Action(CB(Lesson1, OnBravoGLeave), CreateTrigger<CTimerTrigger>(2.6f, false, true, false));
    m_7b0 = CreateTrigger<CIdleTrigger>(m_6fc[0]);
    m_4e0 = CreateTrigger<CTimerTrigger>(20.0f, false, true, false);
    Action(CB(Lesson1, DeactivateBravo), m_7b0 && m_4e0);
    NextAfterLine(CB(Lesson1, Lesson1Event39));
    return 0;
}

// 0x1ddba20..0x1ddbbdf
static int LeaveAtBravoExit(game::CAISoldier* soldier) {
    MoveAndPath(soldier, CScriptManager::Get()->GetSpawnLocator(CalcStrCRC("L1_BravoExit")), 1, 0);
    return 0;
}

int Lesson1::OnBravoTLLeave() { return LeaveAtBravoExit(m_6fc[0]); }
int Lesson1::OnBravoARLeave() { return LeaveAtBravoExit(m_6fc[1]); }
int Lesson1::OnBravoRLeave() { return LeaveAtBravoExit(m_6fc[2]); }
int Lesson1::OnBravoGLeave() { return LeaveAtBravoExit(m_6fc[3]); }

// 0x1ddbbe0
int Lesson1::DeactivateBravo() {
    game::g_HACKGPSNoBravo = true;
    for (int i : {0, 1, 3, 2}) {
        SetHumanActive(m_6fc[i], false);
        HumanKillAIActions(m_6fc[i]);
    }
    return 0;
}

int Lesson1::Lesson1Event39() {
    SkipAhead();
    Say(24);
    NextAfterLine(CB(Lesson1, Lesson1Event40));
    return 0;
}

int Lesson1::Lesson1Event40() {
    SkipAhead();
    Say(25);
    game::HUDFlash(0, 10.0f);
    NextAfterLine(CB(Lesson1, Lesson1Event41));
    return 0;
}

int Lesson1::Lesson1Event41() {
    SkipAhead();
    Say(26);
    game::HUDFlash(0, 10.0f);
    NextAfterLine(CB(Lesson1, Lesson1Event42));
    return 0;
}

// ---- the objectives

// 0x1ddbcc8: an objective "Objective<i>" at each of the lesson path's locators (their positions copied: +0x4a4), the
// facing / sniper / save point / exit objectives (+0x4bc), "blank0" and "cursor" at the path's first locator
void Lesson1::SetupObjectives() {
    const int n = m_300 ? int(m_300->locators.size()) : 0;
    m_4a4.assign(size_t(n + 1), scene::Vec3{});  // (count + 1 entries, as the original allocates)
    m_310.assign(32, nullptr);
    m_318.assign(32, nullptr);
    static const char* const kShort[9] = {
        "script.training1_0.L1_OBJ_Short_WPCorner", "script.training1_0.L1_OBJ_Short_WP",
        "script.training1_0.L1_OBJ_Short_WPCorner", "script.training1_0.L1_OBJ_Short_WP2x2",
        "script.training1_0.L1_OBJ_Short_WPCorner", "script.training1_0.L1_OBJ_Short_WP",
        "script.training1_0.L1_OBJ_Short_WP",       "script.training1_0.L1_OBJ_Short_MoveCancel",
        "script.training1_0.L1_OBJ_Short_MoveCancel"};
    static const char* const kLong[9] = {
        "script.training1_0.L1_OBJ_WPCorner", "script.training1_0.L1_OBJ_WP",
        "script.training1_0.L1_OBJ_WPCorner", "script.training1_0.L1_OBJ_WP2x2",
        "script.training1_0.L1_OBJ_WPCorner", "script.training1_0.L1_OBJ_WP",
        "script.training1_0.L1_OBJ_WP",       "script.training1_0.L1_OBJ_MoveCancel",
        "script.training1_0.L1_OBJ_MoveCancel"};
    for (int i = 0; i < 9; ++i) m_310[size_t(i)] = kShort[i], m_318[size_t(i)] = kLong[i];
    game::CObjectiveManager* om = game::CObjectiveManager::Get();
    for (int i = 0; i < n; ++i) {
        m_4a4[size_t(i)] = m_300->locators[size_t(i)].pos;
        char name[128];
        std::snprintf(name, sizeof name, "%s%d", "Objective", i);
        // (the description tables hold 32 entries, 9 set: a longer path gets CalcStrCRC of null, 0 here)
        const char* l = i < 32 ? m_318[size_t(i)] : nullptr;
        const char* sh = i < 32 ? m_310[size_t(i)] : nullptr;
        om->AddObjective(CalcStrCRC(name), &m_4a4[size_t(i)], l ? CalcStrCRC(l) : 0, sh ? CalcStrCRC(sh) : 0);
    }
    AddTrainingObjective(0, "sniper", "friendly", "script.training1_0.L1_OBJ_ZoomSniper",
                         "script.training1_0.L1_OBJ_Short_ZoomSniper");
    AddTrainingObjective(1, "L1_West", "_vWest", "script.training1_0.L1_OBJ_FaceWest",
                         "script.training1_0.L1_OBJ_Short_FaceWest");
    AddTrainingObjective(2, "L1_East", "_vEast", "script.training1_0.L1_OBJ_FaceEast",
                         "script.training1_0.L1_OBJ_Short_FaceEast");
    AddTrainingObjective(3, "L1_North", "_vNorth", "script.training1_0.L1_OBJ_FaceNorth",
                         "script.training1_0.L1_OBJ_Short_FaceNorth");
    AddTrainingObjective(4, "L1_South", "_vSouth", "script.training1_0.L1_OBJ_FaceSouth",
                         "script.training1_0.L1_OBJ_Short_FaceSouth");
    AddTrainingObjective(5, "L1_SavePoint", "savePoint", "script.training1_0.L1_OBJ_SavePoint",
                         "script.training1_0.L1_OBJ_Short_SavePoint");
    AddTrainingObjective(6, "L1_Exit", "exit", "script.training1_0.L1_OBJ_Exit", "script.training1_0.L1_OBJ_Short_Exit");
    const CSpawnLocator* first = m_300 ? m_300->GetLocator(0) : nullptr;
    m_4bc[7] = first ? first->pos : scene::Vec3{};
    om->AddObjective(CalcStrCRC("blank0"), &m_4bc[7], 0, 0);
    om->AddObjective(CalcStrCRC("cursor"), &m_4bc[7], CalcStrCRC("script.training1_0.L1_OBJ_CornerIcon"),
                     CalcStrCRC("script.training1_0.L1_OBJ_Short_CornerIcon"));
}

// ---- the facing sequence

// the five KillScriptAction calls of each step (OnExpectCameraFace, OnStartFaceDirOver twice, OnExpectFaceA,
// OnFaceComplete)
void Lesson1::KillFacingActions() {
    Kill("Lesson1::OnExpectCameraFace");
    Kill("Lesson1::OnStartFaceDirOver");
    Kill("Lesson1::OnExpectFaceA");
    Kill("Lesson1::OnFaceComplete");
    Kill("Lesson1::OnStartFaceDirOver");
}

// 0x1ddcf20 (the manager's last digital / analog actions cleared, the move cursor locked)
void Lesson1::StartFacingSequence(const scene::Vec3& dir, const ScriptCallback& next) {
    CScriptManager* sm = CScriptManager::Get();
    sm->lastAnalog = 0;
    sm->lastDigital = 0;
    KillFacingActions();
    m_73c = next;
    m_730 = dir;
    sm->LockInput(7, true);
    OnExpectCameraFace();
}

// 0x1ddd018: the icon of the direction (North / South / East, else West), then OnExpectFaceA once the camera looks
// within the face cosine (+0x37c, 0.97) of it
int Lesson1::OnExpectCameraFace() {
    CScriptManager* sm = CScriptManager::Get();
    sm->lastAnalog = 0;
    sm->lastDigital = 0;
    KillFacingActions();
    sm->LockInput(7, true);
    m_754 = false;
    HideAllIcons();
    auto same = [](const scene::Vec3& a, const scene::Vec3& b) { return a.x == b.x && a.y == b.y && a.z == b.z; };
    int slot = 0x454;  // FaceWest
    if (same(m_730, m_688)) slot = 0x448;       // FaceNorth
    else if (same(m_730, m_694)) slot = 0x44c;  // FaceSouth
    else if (same(m_730, m_6a0)) slot = 0x450;  // FaceEast
    m_icon[slot]->SetVisible(true);
    m_740 = CreateTrigger<CCameraDirectionTrigger>(m_730, m_37c);
    Action(CB(Lesson1, OnExpectFaceA), m_740);
    return 0;
}

// 0x1ddd290: the camera turned away again: the icons off, back to OnExpectCameraFace (the always-true +0x348)
int Lesson1::OnStartFaceDirOver() {
    CScriptManager* sm = CScriptManager::Get();
    sm->lastAnalog = 0;
    sm->lastDigital = 0;
    KillFacingActions();
    sm->LockInput(7, true);
    HideAllIcons();
    Action(CB(Lesson1, OnExpectCameraFace), m_348);
    m_754 = false;
    return 0;
}

// 0x1ddd390: the camera faces: the move cursor unlocked, the Action icon; the first time also OnStartFaceDirOver once
// the camera turns away; OnFaceComplete on a move order (7) with the team leader facing the direction (the
// threshold is the byte +0x754 as a float: 1)
int Lesson1::OnExpectFaceA() {
    CScriptManager* sm = CScriptManager::Get();
    sm->lastAnalog = 0;
    sm->lastDigital = 0;
    KillFacingActions();
    sm->LockInput(7, false);
    HideAllIcons();
    m_icon[0x408]->SetVisible(true);
    if (!m_754) {
        m_754 = true;
        Action(CB(Lesson1, OnStartFaceDirOver), !m_740);
    }
    const CTrigger order = CreateTrigger<CIssueCommandTrigger>(7, 0, false);
    const CTrigger facing = CreateTrigger<CFacingDirectionTrigger>(m_6ec[0], m_730, float(m_754 ? 1 : 0));
    Action(CB(Lesson1, OnFaceComplete), order && facing);
    return 0;
}

// 0x1ddd560: every objective off, the sequence's next step (the always-true +0x348)
int Lesson1::OnFaceComplete() {
    CScriptManager::Get()->LockInput(7, false);
    KillFacingActions();
    game::CObjectiveManager::Get()->DeActivateAllObjectives();
    Action(m_73c, m_348);
    return 0;
}

// 0x1de19e0: face west
int Lesson1::Lesson1Event42() {
    SkipAhead();
    game::CObjectiveManager::Get()->ActivateObjective(CalcStrCRC("_vWest"), false);
    StartFacingSequence(m_6ac, CB(Lesson1, Lesson1Event43));
    return 0;
}

// 0x1de1a68 / 0x1de1c10 / 0x1de1db8: the next direction's objective and line
int Lesson1::Lesson1Event43() {
    SkipAhead();
    game::CObjectiveManager::Get()->ActivateObjective(CalcStrCRC("_vSouth"), false);
    Say(28);
    LockAllSoft();
    NextAfterLine(CB(Lesson1, Lesson1Event44));
    return 0;
}

// 0x1de1bb8 / 0x1de1d60 / 0x1de1f08
int Lesson1::Lesson1Event44() {
    SkipAhead();
    StartFacingSequence(m_694, CB(Lesson1, Lesson1Event45));
    return 0;
}

int Lesson1::Lesson1Event45() {
    SkipAhead();
    game::CObjectiveManager::Get()->ActivateObjective(CalcStrCRC("_vNorth"), false);
    Say(30);
    LockAllSoft();
    NextAfterLine(CB(Lesson1, Lesson1Event46));
    return 0;
}

int Lesson1::Lesson1Event46() {
    SkipAhead();
    StartFacingSequence(m_688, CB(Lesson1, Lesson1Event47));
    return 0;
}

int Lesson1::Lesson1Event47() {
    SkipAhead();
    game::CObjectiveManager::Get()->ActivateObjective(CalcStrCRC("_vEast"), false);
    Say(32);
    LockAllSoft();
    NextAfterLine(CB(Lesson1, Lesson1Event48));
    return 0;
}

int Lesson1::Lesson1Event48() {
    SkipAhead();
    StartFacingSequence(m_6a0, CB(Lesson1, Lesson1Event49));
    return 0;
}

// 0x1de1f60 (+0x1c3 = 1)
int Lesson1::Lesson1Event49() {
    SkipAhead();
    Say(34);
    LockAllSoft();
    m_1c3 = true;
    NextAfterLine(CB(Lesson1, Lesson1Event50));
    return 0;
}

// 0x1de2090: L1 (31, the zoom) taught like the D-pad orders, its icon at once
int Lesson1::Lesson1Event50() {
    TeachDPad(31, 0x424, 1, true, CB(Lesson1, Lesson1Event51));
    return 0;
}

// 0x1de22f8: two lines, the objective box flash, the sniper ("friendly") objective
int Lesson1::Lesson1Event51() {
    SkipAhead();
    Say(35);
    Say(36);
    LockAllSoft();
    game::HUDFlash(3, 2.0f);
    game::CObjectiveManager::Get()->ActivateObjective(CalcStrCRC("friendly"), false);
    NextAfterLine(CB(Lesson1, Lesson1Event52));
    return 0;
}

// 0x1de2468: zoom (L1) on the sniper
int Lesson1::Lesson1Event52() {
    SkipAhead();
    game::HUDFlash(3, 2.0f);
    m_4d8 = GetZCond("sniper");
    Action(CB(Lesson1, Lesson1Event53), m_4d8 && !m_218);
    return 0;
}

// 0x1de2580: the Alpha leader's line
int Lesson1::Lesson1Event53() {
    SkipAhead();
    PlayCinema("I_LessonOne_ThereHeIs", m_6ec[0]);
    LockAllSoft();
    NextAfterLine(CB(Lesson1, Lesson1Event54));
    return 0;
}

// 0x1de26b0
int Lesson1::Lesson1Event54() {
    SkipAhead();
    Say(37);
    LockAllSoft();
    game::CObjectiveManager::Get()->DeActivateAllObjectives();
    NextAfterLine(CB(Lesson1, Lesson1Event55));
    return 0;
}

// 0x1de27e8
int Lesson1::Lesson1Event55() {
    SkipAhead();
    Say(39);
    NextAfterLine(CB(Lesson1, OnPart3Start));
    return 0;
}

// 0x1de2908
int Lesson1::OnPart3Start() {
    SkipAhead();
    game::HUDFlash(1, 0.0f);
    NextAfterLine(CB(Lesson1, Lesson1Event57));
    return 0;
}

// 0x1de2a30: the soldier mode condition (+0x218) replaced by a never-true manual trigger
int Lesson1::Lesson1Event57() {
    SkipAhead();
    Say("vo_Tutorial_Lesson1_PL_200");
    m_218 = CreateManualTrigger(false, true, 0);
    NextAfterLine(CB(Lesson1, Lesson1Event58));
    return 0;
}

// 0x1de2bb0: R1 (30) into the soldier view (CSoldierModeTrigger: CHUDCmd superstate 2, CHUDSoldierState)
int Lesson1::Lesson1Event58() {
    SkipAhead();
    m_icon[0x428]->SetVisible(true);
    // Keyboard addition: the same timed reminder as LessonBase::PressAndHoldBRemind (0x1e15920).
    // The shipped PC lesson still names the controller trigger in this line.
    if (ui::kbm::PromptFamily() == ui::kbm::Family::Keyboard) {
        game::HUDFlash(4, 2.0f);
        game::HUDInfoText().SetForeText(LocationGetString(0xbb26e6b2), 2.0f);
    }
    CScriptManager::Get()->LockInput(30, false);
    m_31c = false;
    m_4d8 = CreateTrigger<CSoldierModeTrigger>();
    Action(CB(Lesson1, Lesson1Event59), m_4d8 && !m_218);
    return 0;
}

// 0x1de2d28 (m_218 is still Event57's manual trigger: the line plays inside the soldier view)
int Lesson1::Lesson1Event59() {
    SkipAhead();
    Say("vo_Tutorial_Lesson1_PL_201");
    NextAfterLine(CB(Lesson1, Lesson1Event60));
    return 0;
}

// 0x1de2e48: out of the soldier view again
int Lesson1::Lesson1Event60() {
    SkipAhead();
    m_4d8 = !CreateTrigger<CSoldierModeTrigger>();
    Action(CB(Lesson1, Lesson1Event61), m_4d8 && !m_218);
    return 0;
}

// 0x1de2f88: from here the lines wait outside the soldier view again (m_218 back to CSoldierModeTrigger)
int Lesson1::Lesson1Event61() {
    SkipAhead();
    Say(40);
    m_218 = CreateTrigger<CSoldierModeTrigger>();
    NextAfterLine(CB(Lesson1, Lesson1Event62));
    return 0;
}

// 0x1de30f8: the lesson's D-pad unlocked, then the GPS (R2: CHUDCmd::RequestGPSMode -> CHUDGPSState)
int Lesson1::Lesson1Event62() {
    SkipAhead();
    UnlockLesson();
    m_4d8 = IsInGPS();
    Action(CB(Lesson1, Lesson1Event63), m_4d8 && !m_218);
    return 0;
}

// 0x1de3258: in the GPS: everything locked again (R2 too: the GPS stays up), the "blank0" objective
int Lesson1::Lesson1Event63() {
    SkipAhead();
    LockAllSoft();
    CScriptManager::Get()->LockInput(24, true);
    game::CObjectiveManager::Get()->ActivateObjective(CalcStrCRC("blank0"), false);
    NextAfterLine(CB(Lesson1, Lesson1Event64));
    return 0;
}

// 0x1de33b8
int Lesson1::Lesson1Event64() {
    SkipAhead();
    Say(41);
    LockAllSoft();
    CScriptManager::Get()->LockInput(24, true);
    NextAfterLine(CB(Lesson1, Lesson1Event65));
    return 0;
}

// 0x1de34f8: Cross (7: the GPS's objectives page), the BUTTON_ACTION icon; switch, R2 and Circle locked
int Lesson1::Lesson1Event65() {
    SkipAhead();
    m_670.push_back(7);
    m_39c = m_icon[0x408];
    CScriptManager* sm = CScriptManager::Get();
    sm->LockInput(7, false);
    m_39c->SetVisible(true);
    sm->LockInput(8, true);
    sm->LockInput(24, true);
    sm->LockInput(9, true);
    m_4d8 = CreateTrigger<CIssueCommandTrigger>(7, 1, false) && CreateTrigger<CCurrentTeamTrigger>(1);
    Action(CB(Lesson1, Lesson1Event66), m_4d8 && !m_218);
    return 0;
}

// 0x1de3790
int Lesson1::Lesson1Event66() {
    SkipAhead();
    m_670.push_back(7);
    NextAfterLine(CB(Lesson1, Lesson1Event67));
    return 0;
}

// 0x1de3930
int Lesson1::Lesson1Event67() {
    SkipAhead();
    Say("vo_tutorial_lesson1_pl_42a");
    NextAfterLine(CB(Lesson1, Lesson1Event68));
    return 0;
}

// 0x1de3a50: Circle (9) out of the GPS, the BUTTON_CANCEL icon
int Lesson1::Lesson1Event68() {
    SkipAhead();
    m_670.push_back(9);
    m_39c = m_icon[0x40c];
    CScriptManager* sm = CScriptManager::Get();
    sm->LockInput(9, false);
    m_39c->SetVisible(true);
    sm->LockInput(8, true);
    UnlockLesson();
    sm->LockInput(24, true);
    m_4d8 = CreateTrigger<CIssueCommandTrigger>(9, 1, false) && CreateTrigger<CCurrentTeamTrigger>(1);
    Action(CB(Lesson1, Lesson1Event69), m_4d8 && !m_218);
    return 0;
}

// 0x1de3cd8
int Lesson1::Lesson1Event69() {
    SkipAhead();
    Say(44);
    LockAllSoft();
    NextAfterLine(CB(Lesson1, Lesson1Event70));
    return 0;
}

// 0x1de3e00
int Lesson1::Lesson1Event70() {
    SkipAhead();
    Say(45);
    NextAfterLine(CB(Lesson1, Lesson1Event71));
    return 0;
}

// 0x1de3f20: the left stick (27: the movement cursor), the ANALOG_MOVEMENT icon
int Lesson1::Lesson1Event71() {
    SkipAhead();
    m_670.push_back(27);
    m_39c = m_icon[0x430];
    CScriptManager* sm = CScriptManager::Get();
    sm->LockInput(27, false);
    m_39c->SetVisible(true);
    sm->LockInput(8, true);
    UnlockLesson();
    m_4d8 = CreateTrigger<CIssueCommandTrigger>(27, 1, false) && CreateTrigger<CCurrentTeamTrigger>(1);
    Action(CB(Lesson1, Lesson1Event72), m_4d8 && !m_218);
    return 0;
}

// 0x1de4190: the cursor line with the movement cursor flashed; the stick and Cross stay unlocked
int Lesson1::Lesson1Event72() {
    SkipAhead();
    Say(47);
    game::HUDFlash(1, 3.5f);
    LockAllSoft();
    CScriptManager* sm = CScriptManager::Get();
    sm->LockInput(27, false);
    sm->LockInput(7, false);
    NextAfterLine(CB(Lesson1, Lesson1Event73));
    return 0;
}

// 0x1de42f8: show the destination from the loaded path and wait for a matching formation.
int Lesson1::Lesson1Event73() {
    SkipAhead();
    KillCatchMoveOrder();
    const CSpawnLocator* locator = m_300 ? m_300->GetLocator(0) : nullptr;
    if (locator && game::CHUDCmd::Get()->world)
        game::CTrainingManager::Get()->Cursor().MarkFormation(*game::CHUDCmd::Get()->world, locator->pos, false);
    UnlockLesson();
    CScriptManager* sm = CScriptManager::Get();
    sm->LockInput(kActMoveCursorHold, true);
    sm->LockInput(kActR1, true);
    auto* objectives = game::CObjectiveManager::Get();
    objectives->DeActivateAllObjectives();
    objectives->ActivateObjective(CalcStrCRC("cursor"), false);
    m_4d8 = CursorCond(locator, 1.0f);
    m_cursorAtWaypoint = m_4d8;
    m_waypointTeam = 0;
    CatchMoveOrder();
    Action(CB(Lesson1, Lesson1Event74), m_4d8 && !m_218);
    return 0;
}

// 0x1de44a0: explain the match while movement is locked.
int Lesson1::Lesson1Event74() {
    SkipAhead();
    LockAllSoft();
    CScriptManager::Get()->LockInput(kActR1, true);
    Say(50);
    game::HUDFlash(1, 3.5f);
    NextAfterLine(CB(Lesson1, Lesson1Event75));
    return 0;
}

int Lesson1::Lesson1Event75() {
    SkipAhead();
    RequireTeam(1, CB(Lesson1, Lesson1Event76));
    m_1c4 = false;
    return 0;
}

int Lesson1::Lesson1Event76() {
    SkipAhead();
    UnlockLesson();
    game::HUDFlash(3, 4.0f);
    CScriptManager::Get()->movementLockedText = true;
    m_4d8 = GetWCond(0, kAlpha, 2);
    Action(CB(Lesson1, Lesson1Event77), m_4d8 && !m_218);
    return 0;
}

// 0x1ddb440: L1_OF_00 fires towards the Alpha leader: the point from the opponent's feet along the direction to the
// leader's feet (HumanGenerateTargetPointFromRay), then HumanPointFire(point, false, false, 0, no cone, -1). (The
// last bool, fire at the point, is not set by the call: the register is left from the previous call; false here.)
void Lesson1::OFFire() {
    game::CAISoldier* opponent = FindEntityByName("L1_OF_00");
    game::CAISoldier* leader = FindCharacterByRole(4, kAlpha);
    if (!opponent || !leader) return;
    const scene::Vec3 from = opponent->GetFeetPos();  // CHumanScript::GetPosition (the actor's GetFeetPos)
    const scene::Vec3 d = leader->GetFeetPos() - from;
    const float l = std::sqrt(scene::Dot(d, d));
    const float inv = l != 0.0f ? 1.0f / l : 0.0f;
    HumanPointFire(opponent, HumanGenerateTargetPointFromRay(from, d * inv), false, false, 0.0f, nullptr, -1, false);
}

// 0x1ddb618
void Lesson1::KillOfActions() { HumanKillAIActions(FindEntityByName("L1_OF_00")); }

// 0x1de4770: activate the first opponent and wait for the instructor's line.
int Lesson1::Lesson1Event77() {
    SkipAhead();
    ActivateOF("L1_OF_00", 0);
    Say(52);
    LockAllSoft();
    NextAfterLine(CB(Lesson1, Lesson1Event78));
    return 0;
}

// 0x1de48d0: the opponent fires at Alpha; the next step on Cancel (26) or after a second
int Lesson1::Lesson1Event78() {
    SkipAhead();
    OFFire();
    m_4dc = CreateTrigger<CIssueCommandTrigger>(kActButton6, 0, false);
    m_4e0 = CreateTrigger<CTimerTrigger>(1.0f, false, true, false);
    Action(CB(Lesson1, Lesson1Event79), (m_4e0 || m_4dc) && !m_218);
    return 0;
}

// 0x1de4b48: the Alpha leader's "shooting at us" line
int Lesson1::Lesson1Event79() {
    SkipAhead();
    PlayCinema("I_LessonOne_ShootingAtUs", m_6ec[0]);
    LockAllSoft();
    NextAfterLine(CB(Lesson1, Lesson1Event80));
    return 0;
}

// 0x1de4c78
int Lesson1::Lesson1Event80() {
    SkipAhead();
    LockAllSoft();
    m_4dc = CreateTrigger<CIssueCommandTrigger>(kActButton6, 0, false);
    m_4e0 = CreateTrigger<CTimerTrigger>(4.0f, false, true, false);
    Action(CB(Lesson1, Lesson1Event81), (m_4e0 || m_4dc) && !m_218);
    return 0;
}

// 0x1de4ef0: the cover shield icon, the HUD part 2 flashed for 5 s
int Lesson1::Lesson1Event81() {
    SkipAhead();
    Say(53);
    LockAllSoft();
    m_icon[0x470]->SetVisible(true);
    game::HUDFlash(2, 5.0f);
    NextAfterLine(CB(Lesson1, Lesson1Event82));
    return 0;
}

// 0x1de5030
int Lesson1::Lesson1Event82() {
    SkipAhead();
    MoveOF(1);
    LockAllSoft();
    NextAfterLine(CB(Lesson1, Lesson1Event83));
    return 0;
}

// 0x1de5158
int Lesson1::Lesson1Event83() {
    SkipAhead();
    LockAllSoft();
    Say(54);
    NextAfterLine(CB(Lesson1, OnPart4Start));
    return 0;
}

// 0x1de5280: the sniper's script off, the second waypoint
int Lesson1::OnPart4Start() {
    SkipAhead();
    UnlockLesson();
    SetHumanActive(m_7d8, false);
    m_4d8 = GetWCond(1, kAlpha, 0);
    Action(CB(Lesson1, Lesson1Event85), m_4d8 && !m_218);
    return 0;
}

// 0x1de53b8
int Lesson1::Lesson1Event85() {
    SkipAhead();
    LockAllSoft();
    OFFire();
    NextAfterLine(CB(Lesson1, Lesson1Event86));
    return 0;
}

// 0x1de54d8
int Lesson1::Lesson1Event86() {
    SkipAhead();
    Say(59);
    LockAllSoft();
    NextAfterLine(CB(Lesson1, Lesson1Event87));
    return 0;
}

// 0x1de5600: a corner waypoint
int Lesson1::Lesson1Event87() {
    SkipAhead();
    UnlockLesson();
    MoveOF(2);
    game::HUDFlash(3, 4.0f);
    m_4d8 = GetWCond(2, kAlpha, 2);
    Action(CB(Lesson1, Lesson1Event88), m_4d8 && !m_218);
    return 0;
}

// 0x1de5738
int Lesson1::Lesson1Event88() {
    SkipAhead();
    OFFire();
    LockAllSoft();
    m_4dc = CreateTrigger<CIssueCommandTrigger>(kActButton6, 0, false);
    m_4e0 = CreateTrigger<CTimerTrigger>(5.0f, false, true, false);
    Action(CB(Lesson1, Lesson1Event89), (m_4e0 || m_4dc) && !m_218);
    return 0;
}

// 0x1de59b8
int Lesson1::Lesson1Event89() {
    SkipAhead();
    MoveOF(3);
    LockAllSoft();
    m_4dc = CreateTrigger<CIssueCommandTrigger>(kActButton6, 0, false);
    m_4e0 = CreateTrigger<CTimerTrigger>(2.0f, false, true, false);
    Action(CB(Lesson1, Lesson1Event90), (m_4e0 || m_4dc) && !m_218);
    return 0;
}

// 0x1de5c40
int Lesson1::Lesson1Event90() {
    SkipAhead();
    Say(64);
    LockAllSoft();
    NextAfterLine(CB(Lesson1, Lesson1Event91));
    return 0;
}

// 0x1de5d68
int Lesson1::Lesson1Event91() {
    SkipAhead();
    UnlockLesson();
    game::HUDFlash(3, 4.0f);
    m_4d8 = GetWCond(3, kAlpha, 0);
    Action(CB(Lesson1, Lesson1Event92), m_4d8 && !m_218);
    return 0;
}

// 0x1de5e90
int Lesson1::Lesson1Event92() {
    SkipAhead();
    Say(69);
    LockAllSoft();
    OFFire();
    NextAfterLine(CB(Lesson1, Lesson1Event93));
    return 0;
}

// 0x1de5fc0
int Lesson1::Lesson1Event93() {
    SkipAhead();
    UnlockLesson();
    MoveOF(4);
    game::HUDFlash(3, 4.0f);
    m_4d8 = GetWCond(4, kAlpha, 2);
    Action(CB(Lesson1, Lesson1Event94), m_4d8 && !m_218);
    return 0;
}

// 0x1de60f8 (the line condition is still the last cinematic's)
int Lesson1::Lesson1Event94() {
    SkipAhead();
    OFFire();
    NextAfterLine(CB(Lesson1, Lesson1Event95));
    return 0;
}

// 0x1de6210
int Lesson1::Lesson1Event95() {
    SkipAhead();
    Say(74);
    LockAllSoft();
    NextAfterLine(CB(Lesson1, Lesson1Event96));
    return 0;
}

// 0x1de6338
int Lesson1::Lesson1Event96() {
    SkipAhead();
    UnlockLesson();
    MoveOF(5);
    game::HUDFlash(3, 4.0f);
    m_4d8 = GetWCond(5, kAlpha, 0);
    Action(CB(Lesson1, Lesson1Event97), m_4d8 && !m_218);
    return 0;
}

// 0x1de6470
int Lesson1::Lesson1Event97() {
    SkipAhead();
    Say(84);
    LockAllSoft();
    OFFire();
    NextAfterLine(CB(Lesson1, Lesson1Event98));
    return 0;
}

// 0x1de65a0: the Alpha leader's "middle of the road" line
int Lesson1::Lesson1Event98() {
    SkipAhead();
    PlayCinema("I_LessonOne_MiddleRoad", m_6ec[0]);
    LockAllSoft();
    NextAfterLine(CB(Lesson1, OnPart5Start));
    return 0;
}

// 0x1de66d0 (+0x374 set: CatchMoveOrder's cursor condition becomes a 3 m CCursorLocatorTrigger on the waypoint, the
// same one this type 1 waypoint already builds)
int Lesson1::OnPart5Start() {
    SkipAhead();
    UnlockLesson();
    OFFire();
    m_4d8 = GetWCond(6, kAlpha, 1);
    Action(CB(Lesson1, Lesson1Event100), m_4d8 && !m_218);
    return 0;
}

// 0x1de67f8
int Lesson1::Lesson1Event100() {
    SkipAhead();
    Say(86);
    LockAllSoft();
    OFFire();
    NextAfterLine(CB(Lesson1, Lesson1Event101));
    return 0;
}

// 0x1de6928: take cover (15, press and hold), the cover search distance 10 m
int Lesson1::Lesson1Event101() {
    SkipAhead();
    game::CAITuning::Get()->takecoverSearchdistance = 10.0f;
    m_670.push_back(kActButton10Repeat);
    m_39c = m_icon[0x420];
    CScriptManager* sm = CScriptManager::Get();
    sm->LockInput(kActButton10Repeat, false);
    m_39c->SetVisible(true);
    sm->LockInput(kActSwitchTeam, true);
    UnlockLesson();
    OFFire();
    StartPHReminder();
    m_4d8 = CreateTrigger<CIssueCommandTrigger>(kActButton10Repeat, 1, false) && CreateTrigger<CCurrentTeamTrigger>(1);
    Action(CB(Lesson1, Lesson1Event102), m_4d8 && !m_218);
    return 0;
}

// 0x1de6bc0
int Lesson1::Lesson1Event102() {
    SkipAhead();
    LockAllSoft();
    Say(88);
    MoveOF(6);
    Kill("Lesson1::RemindToPressAndHold");
    NextAfterLine(CB(Lesson1, Lesson1Event103));
    return 0;
}

// 0x1de6d08 (the waypoint's arrival condition is dropped: only its objective, cursor and OnAtWaypoint stay)
int Lesson1::Lesson1Event103() {
    SkipAhead();
    Say(90);
    LockAllSoft();
    GetWCond(7, kAlpha, 0);
    NextAfterLine(CB(Lesson1, Lesson1Event104));
    return 0;
}

// 0x1de6e68: the demonstration formation at waypoint 7, the cursor there (1 m)
int Lesson1::Lesson1Event104() {
    SkipAhead();
    UnlockLesson();
    MarkDemonstrationCursor(7, 0);
    const CSpawnLocator* locator = m_paths[0] ? m_paths[0]->GetLocator(7) : nullptr;
    m_4d8 = CursorCond(locator, 1.0f);
    m_cursorAtWaypoint = m_4d8;
    m_waypointTeam = 0;
    CatchMoveOrder();
    Action(CB(Lesson1, Lesson1Event105), m_4d8 && !m_218);
    return 0;
}

// 0x1de6f98: the move order (6) taught, its icon after the reminder time
int Lesson1::Lesson1Event105() {
    SkipAhead();
    m_670.push_back(kActMoveCursorHold);
    m_39c = m_icon[0x464];
    DisplayIconIn(m_398);
    CScriptManager* sm = CScriptManager::Get();
    sm->LockInput(kActMoveCursorHold, false);
    sm->LockInput(kActSwitchTeam, true);
    m_4d8 = CreateTrigger<CIssueCommandTrigger>(kActMoveCursorHold, 0, false);
    Action(CB(Lesson1, Lesson1Event106), m_4d8 && !m_218);
    return 0;
}

// 0x1de71c8
int Lesson1::Lesson1Event106() {
    SkipAhead();
    CancelOrderSection(CB(Lesson1, Lesson1Event107));
    return 0;
}

// 0x1de7200
int Lesson1::Lesson1Event107() {
    SkipAhead();
    Say(92);
    LockAllSoft();
    KillWCond();
    NextAfterLine(CB(Lesson1, Lesson1Event108));
    return 0;
}

// 0x1de7330: the exit: its objective, every taught button, the exit box on the cursor; the lesson ends with the
// cursor over the exit after a move order (CTrainingExitTrigger, +0x1c8) and a soldier in the box (+0x4c4)
int Lesson1::Lesson1Event108() {
    SkipAhead();
    UnlockLesson();
    OnAtWaypoint();
    game::CObjectiveManager::Get()->ActivateObjective(CalcStrCRC("exit"), false);
    L1EndButtonSet();
    ActivateExit(1);
    game::HUDFlash(3, 4.0f);
    m_4d8 = m_1c8 && m_4c4;
    Action(CB(Lesson1, Lesson1Event109), m_4d8 && !m_218);
    return 0;
}

// 0x1de7498
int Lesson1::Lesson1Event109() {
    SkipAhead();
    OnLessonComplete();
    return 0;
}

// ---- the opponent and the cancel exercise

// 0x1ddb398: L1_OF_00 along L1_OF00_Path to the locator (move posture 1, idle 0)
void Lesson1::MoveOF(int locator) {
    MoveAndPath(FindEntityByName("L1_OF_00"), m_798 ? m_798->GetLocator(locator) : nullptr, 1, 0);
}

// 0x1ddc948: the cancel icon once a soldier enters L1_OF01_Fire, a failed cancel once the leader reaches waypoint 7
void Lesson1::CancelOrderSection(const ScriptCallback& next) {
    m_794 = next;
    Action(CB(Lesson1, ShowCancelIcon), CreateTrigger<CBoxTrigger>(CalcStrCRC("L1_OF01_Fire")));
    Action(CB(Lesson1, OnFailedToCancel0), m_76c);
}

// 0x1ddceb8: Circle (the always-made +0x758) cancels
int Lesson1::ShowCancelIcon() {
    m_icon[0x40c]->SetVisible(true);
    Action(CB(Lesson1, OnCanceled), m_758);
    return 0;
}

// 0x1ddca70
int Lesson1::OnCanceled() {
    OnAtWaypoint();
    HideAllIcons();
    Kill("Lesson1::OnFailedToCancel0");
    Kill("Lesson1::OnFailedToCancel1");
    Kill("Lesson1::ShowCancelIcon");
    Action(m_794, m_348);
    return 0;
}

// 0x1ddcb10: the team reached waypoint 7 without a cancel: back to waypoint 8, the exercise again
int Lesson1::OnFailedToCancel0() {
    CScriptManager* sm = CScriptManager::Get();
    sm->LockInput(kActMoveCursorHold, true);
    m_1c5 = m_1c4 = false;
    sm->lastAnalog = 0;
    sm->lastDigital = 0;
    OnAtWaypoint();
    HideAllIcons();
    Kill("Lesson1::OnCanceled");
    Kill("Lesson1::OnFailedToCancel0");
    Kill("Lesson1::OnFailedToCancel1");
    Kill("Lesson1::ShowCancelIcon");
    Action(CB(Lesson1, ShowCancelIcon), CreateTrigger<CBoxTrigger>(CalcStrCRC("L1_OF01_Fire")));
    GetWCond(8, kAlpha, 1);
    Action(CB(Lesson1, OnFailedToCancel1), m_780);
    return 0;
}

// 0x1ddcce0: the same from waypoint 8 back to waypoint 7
int Lesson1::OnFailedToCancel1() {
    CScriptManager* sm = CScriptManager::Get();
    sm->LockInput(kActMoveCursorHold, true);
    m_1c5 = m_1c4 = false;
    sm->lastAnalog = 0;
    sm->lastDigital = 0;
    OnAtWaypoint();
    HideAllIcons();
    Kill("Lesson1::OnCanceled");
    Kill("Lesson1::OnFailedToCancel0");
    Kill("Lesson1::OnFailedToCancel1");
    Kill("Lesson1::ShowCancelIcon");
    Action(CB(Lesson1, ShowCancelIcon), CreateTrigger<CBoxTrigger>(CalcStrCRC("L1_OF01_Fire")));
    OnAtWaypoint();
    GetWCond(7, kAlpha, 1);
    Action(CB(Lesson1, OnFailedToCancel0), m_76c);
    return 0;
}

// 0x1ddaf90: the press-and-hold reminder on every Circle press (+0x758)
void Lesson1::StartPHReminder() { Action(CB(Lesson1, RemindToPressAndHold), m_758); }

// 0x1ddaf10
int Lesson1::RemindToPressAndHold() {
    CScriptManager* sm = CScriptManager::Get();
    sm->lastDigital = 0;
    sm->lastAnalog = 0;
    sm->lockedTried = 0;
    PressAndHoldBRemind();
    Action(CB(Lesson1, RemindToPressAndHold), m_758);
    return 0;
}

// 0x1ddafe8: the training cursor's formation at a locator of the lesson path `path`
void Lesson1::MarkDemonstrationCursor(int locator, int path) {
    const CPath* p = m_paths[size_t(path)];
    const CSpawnLocator* l = p ? p->GetLocator(locator) : nullptr;
    if (l && game::CHUDCmd::Get()->world)
        game::CTrainingManager::Get()->Cursor().MarkFormation(*game::CHUDCmd::Get()->world, l->pos, false);
}

// 0x1ddc4c0: the lesson's buttons (Cross, the stick, Circle, take cover, the move order, R2), L1_OF_00 activated
// again and then switched off with its actions killed
void Lesson1::L1EndButtonSet() {
    m_670 = {kActMoveCursor, kActLeftStick, kActButton10, kActButton10Repeat, kActMoveCursorHold, kActR2};
    UnlockLesson();
    KillCatchMoveOrder();
    ActivateOF("L1_OF_00", 0);
    game::CAISoldier* of = FindEntityByName("L1_OF_00");
    SetHumanActive(of, false);
    if (of) of->KillActions();
}

// ---- the lesson's end (LessonBase)

// 0x1e15920: the info line flashed with "press and hold"
void LessonBase::PressAndHoldBRemind() {
    game::HUDFlash(4, 2.0f);
    game::HUDInfoText().SetForeText(LocationGetString(CalcStrCRC("code.info.pressAndHoldB")), 2.0f);
}

// 0x1e15a58: both teams' soldiers' AI actions killed (the IDs +0x6bc..: the Alpha / Bravo arrays)
void LessonBase::StopActions() {
    for (game::CAISoldier* s : m_6ec)
        if (s) s->KillActions();
    for (game::CAISoldier* s : m_6fc)
        if (s) s->KillActions();
}

// 0x1e1fbe0: the cursor's level complete, the "L<n>_TR_Exit" box (+0x4c4) its exit
void LessonBase::ActivateExit(int lesson) {
    game::CMovementCursor* cursor = game::CMovementCursor::Get();
    cursor->LevelComplete(true);
    char name[64];
    std::snprintf(name, sizeof name, "%s%d%s", "L", lesson, "_TR_Exit");
    m_4c4 = CreateTrigger<CBoxTrigger>(CalcStrCRC(name));
    const ExprPtr box = m_4c4.e;
    cursor->AddExitTrigger([box](const scene::Vec3& p) {
        return box && static_cast<const CBoxTrigger*>(box.get())->PointInside(p);
    });
}

CTrigger LessonBase::ActivateOF(const char* name, int slot) {
    game::CAISoldier* of = FindEntityByName(name);
    m_down[size_t(slot)] = CreateTrigger<CDownTrigger>(of);
    if (of) {
        SetHumanActive(of, true);
        of->ActivateOpponent();  // (the actor's +0x1c side 1, its threat lock off)
        SetInvincibility(of, false);
        // CChangeBehavior::OnActivate 0x2d91a0 and OnChange 0x2d92b0.
        // Keep this callback separate from the current movement script.
        if (const auto* change = CScriptManager::Get()->GetDownChange(of->name)) {
            const uint32_t id = change->name, next = change->finishedScript;
            // CreateScriptAction (0x4c2f30) accumulates the descriptor delay
            // from the first true update, even if the down condition clears.
            Action({id, [this, of, next]() {
                StartActorBehavior(of, next);
                return 0;
            }}, m_down[size_t(slot)], change->downDelay);
        }
    }
    char script[64];
    std::snprintf(script, sizeof script, "%s%c%s%c%c", "L", name[1], "_BH_OF", name[6], name[7]);
    if (!StartActorBehavior(of, CalcStrCRC(script)))
        MMI::BootLog("LessonBase::ActivateOF: missing behaviour %s", script);
    return m_down[size_t(slot)];
}

// CMoveAlongPath::OnFinished 0x2cd858 and OnChange 0x2cd970.
void CScript::FinishPatrol(game::CAISoldier* actor, const game::LevelActorMove& move, const CPath& path) {
    CScriptManager::Get()->TrackBehavior(this, actor->name, move.name, int(path.locators.size()) - 1,
                                        ActionCRC("CMoveAlongPath::OnChange"));
    if (move.posture == game::MOVE_RSH) {
        HumanKillAIActions(actor);
        actor->SetStopFacing(path.locators.back().dir);
    }
    CScriptManager::Get()->KillScriptAction(this, actor->name, true);
    Action({actor->name, [this, actor, next = move.finishedScript] {
        if (actor->IsDeadOrKnockedOut()) return 0;
        HumanKillAIActions(actor);
        if (next) StartActorBehavior(actor, next);
        return 0;
    }}, !CreateTrigger<CBusyTrigger>(actor) || CreateTrigger<CTimerTrigger>(5.0f, false, true, false));
}

// OnArrived and OnSeeThreat use !busy || busy. The descriptor delay
// runs from arrival (or contact for WaitAndSee), including animation time.
void CScript::AdvancePatrol(game::CAISoldier* actor, uint32_t key, int index, float delay) {
    const auto busy = CreateTrigger<CBusyTrigger>(actor);
    Action({actor->name, [this, actor, key, index] {
        NextPatrolPoint(actor, key, index + 1);
        return 0;
    }}, !busy || busy, delay);
}

// OnSeeThreat 0x2cd9b0. Reaction interrupts movement. Otherwise
// the actor only watches for contact while stopped at a locator.
void CScript::WatchPatrol(game::CAISoldier* actor, const game::LevelActorMove& move, int index) {
    const auto sight = CreateTrigger<CSeeTrigger>(actor, move.target);
    const game::LevelBulletTrigger filter{0, actor->name, actor->side == 0 ? 2 : 1, 0, 15.0f};
    const auto incoming = CreateTrigger<CBulletTrigger>(actor, filter);
    Action({actor->name, [this, actor, &move, index, sight, incoming] {
        if (actor->IsDeadOrKnockedOut()) return 0;
        HumanKillAIActions(actor);
        if (move.reactionScript) {
            CScriptManager::Get()->KillScriptAction(this, actor->name, true);
            StartActorBehavior(actor, move.reactionScript);
            return 0;
        }
        if (move.waitAndSee) {
            CScriptManager::Get()->TrackBehavior(this, actor->name, move.name, index,
                                                ActionCRC("CMoveAlongPath::OnNextPoint"));
            AdvancePatrol(actor, move.name, index, move.waypointDelay);
        }
        const auto* seen = static_cast<CSeeTrigger*>(sight.get())->seen;
        const auto& sources = static_cast<CBulletTrigger*>(incoming.get())->sources;
        if (!seen && !sources.empty()) seen = sources.front().source;
        if (!seen) return 0;
        const auto point = seen->GetFeetPos();
        // CMoveAlongPath::EnumFireType 0x2cdc08 (+0x34c): an unknown name is FINDCOVER
        int mode = 0;
        static const char* const kModes[] = {"FINDCOVER", "CORNERFIRE", "LOWCOVER", "SUPPRESS", "POINTFIRE"};
        for (int i = 0; i < 5; ++i)
            if (move.fireMode == CalcStrCRC(kModes[i])) mode = i;
        switch (mode) {
        case 0: {  // CHumanScript::CoverFire 0x2e1128
            HumanKillAIActions(actor);
            auto action = std::make_unique<game::CAISoldierUseCoverAction>();
            if (action->Setup(*actor, point, false)) game::CAIManager::Get()->AddAction(std::move(action), true);
            break;
        }
        case 1: {  // CHumanScript::CornerFire 0x2e0b80
            HumanKillAIActions(actor);
            auto action = std::make_unique<game::CAISoldierCornerFireAction>();
            action->second = game::IsStanding(*actor);  // (his clips: up or on a knee, as he is now)
            if (action->Setup(*actor, point)) game::CAIManager::Get()->AddAction(std::move(action), true);
            break;
        }
        case 2:
            HumanLowCoverFire(actor, point, false, -1, false);
            break;
        case 3:
            HumanSuppressiveFire(actor, point);
            break;
        default:
            HumanPointFire(actor, point);
            break;
        }
        return 0;
    }}, sight || incoming);
}

// CMoveAlongPath::increment 0x2cd3a8 and OnNextPoint 0x2cd3e0.
void CScript::NextPatrolPoint(game::CAISoldier* actor, uint32_t key, int index) {
    if (actor->IsDeadOrKnockedOut()) return;
    auto* sm = CScriptManager::Get();
    const auto* move = sm->GetActorMove(key);
    const auto* path = move ? sm->GetPath(move->patrolPath) : nullptr;
    if (!path || path->locators.empty()) return;
    sm->KillScriptAction(this, actor->name, true);
    HumanKillAIActions(actor);
    if (index >= int(path->locators.size())) {
        if (!move->loop) return FinishPatrol(actor, *move, *path);
        index = 0;
    }
    // CMoveAlongPath::LoadSave 0x2cd1b0 retains the current locator.
    sm->TrackBehavior(this, actor->name, key, index, ActionCRC("CMoveAlongPath::OnArrived"));
    // MoveAndPath(CPath*) 0x2dfeb8 watches the last point with
    // OnFinished directly, bypassing increment even when Loop is set.
    if (move->waypointDelay <= 0) {
        std::vector<scene::Vec3> points;
        for (size_t i = size_t(index); i < path->locators.size(); ++i) points.push_back(path->locators[i].pos);
        const auto& dir = path->locators.back().dir;
        auto action = std::make_unique<game::CAISoldierMoveAction>();
        if (!action->Setup(*actor, points, {dir.x, 0, dir.z}, move->posture, 1, nullptr, 0, 0, false)) return;
        game::CAIManager::Get()->AddAction(std::move(action), true);
        index = int(path->locators.size()) - 1;
    } else if (!MoveAndPath(actor, path->GetLocator(index), move->posture, move->posture == game::MOVE_RSH)) {
        return;
    }
    if (move->reactionScript) WatchPatrol(actor, *move, index);
    Action({actor->name, [this, actor, index, move, path] {
        if (actor->IsDeadOrKnockedOut()) return 0;
        if (move->waypointDelay <= 0) {
            FinishPatrol(actor, *move, *path);
            return 0;
        }
        ArrivedOnPatrol(actor, *move, index);
        return 0;
    }}, CreateTrigger<CLocatorTrigger>(path->GetLocator(index), actor, 1.0f));
}

// OnArrived 0x2cd738. Loading while stopped must restore the wait
// at this point without submitting another movement to the same spot.
void CScript::ArrivedOnPatrol(game::CAISoldier* actor, const game::LevelActorMove& move, int index) {
    CScriptManager::Get()->TrackBehavior(this, actor->name, move.name, index,
                                        ActionCRC("CMoveAlongPath::OnSeeThreat"));
    if (move.animatedStop)
        Action({actor->name, [this, actor, key = move.name, index] {
            NextPatrolPoint(actor, key, index + 1);
            return 0;
        }}, !CreateTrigger<CBusyTrigger>(actor));
    if (!move.waitAndSee) AdvancePatrol(actor, move.name, index, move.waypointDelay);
    if (!move.reactionScript) WatchPatrol(actor, move, index);
}

// CBehavior::OnActivate 0x2dd170 and CMoveAndFire::OnActivate 0x2cbb78.
// Keep each unit's pending actions separate even when several share a lesson slot.
// CFixedWeapon (CFireAndRetreat; constructor 0x2ca740, ParseLine 0x2cb630): OnActivate 0x2caa40 mans the emplaced
// weapon (CHumanScript::EquipStationaryWeapon: walk to the gunner position, IDLE_GNR) and arms OnEquipped on
// CEquippedTrigger, OnRunAway on a 9 m CExplosionTrigger and OnFixedDown on CDownTrigger; OnEquipped 0x2cb190 waits
// for a CSeeTrigger on the target; OnFireWeapon 0x2cb2f8 fires once at the FirePoint locator (point fire, or
// suppression) inside a 36 degree field (SetFOVDot cos(pi / 5)); OnRunAway 0x2cafb8 with the <Default> reaction
// plays sld1_gnr_duckAndCover and fires again after 5 s. OnOutOfAmmo has nothing to do for the crew-serve types
// (unlimited ammunition), and no level uses the mortar mode or another reaction.
void CScript::StartFixedWeapon(game::CAISoldier* actor, const game::LevelActorMove& move) {
    auto* weapon = game::CPropManager::Get()->FindStationaryWeapon(move.emplacedWeapon);
    if (!weapon || !actor->human) return;
    static constexpr float kFovDot = 0.809017f;  // cos(0x3f20d97c = pi / 5)
    const auto* mark = CScriptManager::Get()->GetSpawnLocator(move.firePoint);
    if (!mark && move.firePoint != CalcStrCRC("<none>"))
        MMI::BootLog("FixedWeapon %s behavior has no fire point", InvertCRC(move.name) ? InvertCRC(move.name) : "?");
    // KillScriptAction<CFixedWeapon>(OnFireWeapon): a newer request retires the pending one
    auto generation = std::make_shared<int>(0);
    const auto fire = [this, actor, weapon, mark, generation, target = move.target, suppress =
                       move.fireMode == CalcStrCRC("Suppress")](float delay) {
        const int mine = ++*generation;
        const ScriptCallback onFire{actor->name, [actor, weapon, mark, generation, mine, suppress] {
            if (*generation != mine || actor->IsDeadOrKnockedOut()) return 0;
            scene::Vec3 point = mark ? mark->pos : scene::Vec3{};
            if (!mark) {
                if (!weapon->world || weapon->root < 0) return 0;
                point = weapon->world->World(weapon->root).Translation() + scene::Vec3{1, 0, 0};
            }
            actor->fovDot = kFovDot;
            float cone = kFovDot;
            MMI::BootLog("CFixedWeapon::OnFireWeapon %08x v=%u", actor->name, unsigned(MMI::BOLTVBlankCount));
            HumanPointFire(actor, point, true, true, 0, &cone, -1, false, suppress);
            return 0;
        }};
        if (delay > 0) Action(onFire, CreateTrigger<CTimerTrigger>(delay, false, true, false));
        else Action(onFire, CreateTrigger<CSeeTrigger>(actor, target));
    };
    // OnEquipped
    const ScriptCallback equipped{actor->name, [actor, fire] {
        MMI::BootLog("CFixedWeapon::OnEquipped %08x v=%u", actor->name, unsigned(MMI::BOLTVBlankCount));
        actor->fovDot = kFovDot;
        fire(0);
        return 0;
    }};
    if (!(actor->human->weapons[0] == weapon)) {
        HumanKillAIActions(actor);
        auto action = std::make_unique<game::CAISoldierEquipStationaryAction>();
        if (action->Setup(*actor, move.emplacedWeapon, true)) game::CAIManager::Get()->AddAction(std::move(action), true);
    }
    Action(equipped, CreateTrigger<CEquippedTrigger>(actor, move.emplacedWeapon));
    actor->fovDot = kFovDot;
    // OnRunAway (OnDetectGrenade the same), re-armed by OnExplosionDone
    auto runAway = std::make_shared<std::function<void()>>();
    *runAway = [this, actor, fire, generation, runAway] {
        Action({actor->name, [actor, fire, generation, runAway] {
            if (actor->IsDeadOrKnockedOut()) return 0;
            ++*generation;
            if (actor->human) actor->human->QueueCustomAnim("sld1_gnr_duckAndCover", game::IDLE_GNR, game::IDLE_GNR, true, true);
            (*runAway)();
            fire(5.0f);
            return 0;
        }}, CreateTrigger<CExplosionTrigger>(actor, 9.0f, -1));
    };
    (*runAway)();
}

namespace {
constexpr uint32_t kRPGType = 0xb9e462c8u;  // the RPG weapon type (CStatic::SetupRPG, OnActivate, OnStatic)

bool HoldsRPG(const game::CAISoldier* actor) {
    const auto* human = actor ? actor->human : nullptr;
    return human && human->weapons[0] && human->weapons[0]->typeCrc == kRPGType;
}

// CHumanScript::AimProjectile 0x2e1528: from the actor's world position, the horizontal direction times
// s = sqrt(1.5 x the horizontal distance), s upwards
scene::Vec3 AimProjectile(const scene::Vec3& from, const scene::Vec3& to) {
    const float dx = to.x - from.x, dz = to.z - from.z;
    const float d = std::sqrt(dx * dx + dz * dz);
    const float inv = d != 0.0f ? 1.0f / d : 0.0f;
    const float s = std::sqrt(d * 3.0f * 0.5f);
    return {dx * inv * s, s, dz * inv * s};
}

// CHumanScript::AimAndThrowGrenade 0x2e1758 / ThrowGrenade 0x2e17a8: the actor's actions killed, a
// CAISoldierGrenadeAction with no release point (the hand at the toss event), the side offset 0. CSoldier::ThrowGrenade
// 0x11d380 refuses without the item in the inventory.
bool AimAndThrowGrenade(game::CAISoldier* actor, const scene::Vec3& point, int item) {
    auto* human = actor->human;
    if (!human || !human->GetInven() || human->GetInven()->GetQuantity(item) < 1) return false;
    const auto velocity = AimProjectile(actor->GetWorldPos(), point);
    HumanKillAIActions(actor);
    auto action = std::make_unique<game::CAISoldierGrenadeAction>();
    action->velocity = velocity;
    action->item = item;
    action->slot = 4;
    action->fromHand = true;
    const float h = std::sqrt(velocity.x * velocity.x + velocity.z * velocity.z);
    action->direction = h > 0 ? scene::Vec3{velocity.x / h, 0, velocity.z / h} : actor->GetCurrFacing();
    if (!action->Setup({actor, nullptr}, 0, 0)) return false;
    return game::CAIManager::Get()->AddAction(std::move(action), true);
}

// CStatic::SetupRPG 0x2cea08: the RPG in hand reused (empty), else a new one (SetShooter, SetDynamic); its
// rounds into the inventory; onto the back (CSoldier::SetupRPG); IDLE_STD_RPG. RPGLoaded: a round from the RPG
// master onto the muzzle (CProjectileManager::GrabGrenade), the clip full, IDLE_KNL_RPG.
void SetupStaticRPG(game::CAISoldier* actor, const game::LevelActorMove& move) {
    auto* human = actor->human;
    if (!human || !human->world) return;
    game::CWeapon* rpg = nullptr;
    // (the original's second test reads weapon slot 1, the grenade launcher's; the port reuses a holstered RPG,
    // whose new copy the original would load and leave unattached)
    if (HoldsRPG(actor)) rpg = human->weapons[0];
    else if (human->holstered && human->holstered->typeCrc == kRPGType) rpg = human->holstered;
    else if ((rpg = game::CPropManager::Get()->CreateWeapon(*human->world, kRPGType))) rpg->owner = human;
    if (!rpg) return;
    rpg->clip = 0;
    if (auto* inv = human->GetInven()) inv->SetQuantity(rpg->ammoKind, move.rpgAmmo);
    human->SetupRPG(rpg);
    human->SetIdlePosture(game::IDLE_STD_RPG);
    if (move.rpgLoaded && game::CPropManager::Get()->grenadeMaster[3]) {
        if (rpg->loaded < 0) rpg->loaded = human->GrabRPGRound(rpg->muzzle, &rpg->loadedModel);
        rpg->clip = rpg->clipSize;
        human->SetIdlePosture(game::IDLE_KNL_RPG);
    }
}
}  // namespace

uint32_t CScript::DetectGrenadeKey(const game::CAISoldier* actor) {
    return actor->name ^ ActionCRC("CBehavior::OnDetectGrenade");
}

// COpforBehavior::Setup 0x2db170 / SwapWeapon 0x2dbc90: a new weapon of WeaponType (SetShooter, the clip full),
// WeaponAmmo clips of its ammunition, the weapon in hand unequipped, the new one equipped.
void CScript::SetupOpforWeapon(game::CAISoldier* actor, const game::LevelActorMove& move) {
    auto* human = actor->human;
    if (!move.swapWeapon || !human || !human->world) return;
    auto* weapon = game::CPropManager::Get()->CreateWeapon(*human->world, move.weaponType);
    if (!weapon) return;
    weapon->owner = human;
    weapon->clip = weapon->clipSize;
    if (auto* inv = human->GetInven()) inv->SetQuantity(weapon->ammoKind, move.weaponAmmo * weapon->clipSize);
    if (human->weapons[0]) human->UnEquipWeapon(human->weapons[0]);
    human->EquipWeapon(weapon);
}

void CScript::SetupBehavior(game::CAISoldier* actor, const game::LevelActorMove& move) {
    if (!move.opforBehavior) return;
    // (no test of the unit's state: a downed unit is set up too)
    SetupOpforWeapon(actor, move);
    actor->flags98 |= 0x20000;
    if (move.threatMask >= 0) actor->hostileSides = uint16_t(move.threatMask);
    if (move.useRPG) SetupStaticRPG(actor, move);
}

uint32_t CScript::AvoidProximityKey(const game::CAISoldier* actor) {
    return actor->name ^ ActionCRC("COpforBehavior::OnAvoidProximity");
}

// COpforBehavior::OnActivate 0x2db2a0 arms OnAvoidProximity 0x2db618 on a CProximityTrigger of RANGE_SHORT (rules
// +0xe4) around the unit for the other side (an OPFOR: the soldiers' group, entity 1). OnAvoidProximity: done for a
// unit standing above 1.5 m (GetCurrPosition y) or down; it waits while none of the units the trigger found has a
// team (GetTeam, vtable 0x124). Then: the RPG in hand takes IDLE_STD_SIGHT (CSoldier vtable 0x154), another weapon than
// the AK47, RPG grenade or RPK74 (outside training, an OPFOR) is swapped for an AK47 with 200 clips (SwapWeapon
// 0x2dbc90); the behaviour's script actions and the AI actions killed, the unit invincible, inflicting damage, its
// threat lock off, a point fire (CHumanScript::PointFire 0x2e0698) at the first unit found (CHumanScript::
// GetPosition); OnDoneAvoiding on !busy (+0x1d4) || 5 s: OnInternalDoneAvoiding (vtable 0x14c), COpforBehavior's
// 0x2dba78 turns the invincibility off, CStatic's 0x2cf8d8 re-arms OnStatic (`done`).
void CScript::ArmAvoidProximity(game::CAISoldier* actor, const game::LevelActorMove& move, std::function<void()> done) {
    if (!actor->human || !move.opforBehavior) return;
    auto* sm = CScriptManager::Get();
    const uint32_t key = AvoidProximityKey(actor);
    sm->KillScriptAction(this, key, true);
    const int side = actor->side == 0 ? 1 : 0;
    const float radius = game::CRulesManager::Get()->rangeShort;
    const auto near = CreateTrigger<CProximityTrigger>(actor->name,
                                                       CalcStrCRC(side == 0 ? "TF_SOLDIERS" : "TF_OPFORS"), radius);
    const auto busy = CreateTrigger<CBusyTrigger>(actor);
    Action({key, [this, actor, key, side, radius, busy, swap = move.swapWeapon, done] {
        auto* human = actor->human;
        if (!human || actor->GetFeetPos().y > 1.5f || actor->IsDeadOrKnockedOut()) return 0;
        // the units the trigger found (CProximityTrigger::Update 0x2f8700, the group branch: the human target list
        // in order, flat distance), the first one the target
        const auto feet = actor->GetWorldPos();
        const game::CAISoldier* first = nullptr;
        bool teamed = false;
        for (const auto* other : game::CAIManager::Get()->GetHumanTargetList()) {
            if (other == actor || other->side != side || !other->body ||
                (side == 0 && (!other->team || !other->body->inflictsDamage)) || other->IsDeadOrKnockedOut())
                continue;
            const auto d = other->GetWorldPos() - feet;
            if (d.x * d.x + d.z * d.z >= radius * radius) continue;
            if (!first) first = other;
            teamed = teamed || other->team;
        }
        if (!teamed) return 1;
        MMI::BootLog("COpforBehavior::OnAvoidProximity %08x target=%08x v=%u", actor->name, first->name,
                     unsigned(MMI::BOLTVBlankCount));
        if (HoldsRPG(actor)) {
            human->SetIdlePosture(game::IDLE_STD_SIGHT);
        } else {
            static const uint32_t kKeep[] = {CalcStrCRC("AK47"), CalcStrCRC("RPGGRENADE"), CalcStrCRC("RPK74")};
            const auto* weapon = human->weapons[0];
            const uint32_t type = weapon ? weapon->typeCrc : 0;
            if (std::find(std::begin(kKeep), std::end(kKeep), type) == std::end(kKeep) &&
                CSettings::Get()->missionIndex < 0 && actor->side != 0) {
                // SwapWeapon reuses the behaviour's WeaponType weapon (+0x2bc, the one in hand) or makes an AK47
                game::CWeapon* next = swap ? human->weapons[0] : nullptr;
                if (!next && human->world && (next = game::CPropManager::Get()->CreateWeapon(*human->world, kKeep[0]))) {
                    next->owner = human;
                    next->clip = next->clipSize;
                }
                if (next) {
                    if (auto* inv = human->GetInven()) inv->SetQuantity(next->ammoKind, 200 * next->clipSize);
                    if (human->weapons[0]) human->UnEquipWeapon(human->weapons[0]);
                    human->EquipWeapon(next);
                }
            }
        }
        auto* manager = CScriptManager::Get();
        manager->KillScriptAction(this, actor->name, true);
        manager->KillScriptAction(this, DetectGrenadeKey(actor), true);
        HumanKillAIActions(actor);
        SetInvincibility(actor, true);
        human->inflictsDamage = true;  // CHumanScript::SetInflictsDamage(true)
        actor->threatTracker.SetThreatLock(false, nullptr);
        HumanPointFire(actor, first->GetFeetPos(), false, false, 0, nullptr, -1, false);
        Action({key, [actor, done] {
            SetInvincibility(actor, false);
            if (done && !actor->IsDeadOrKnockedOut()) done();
            return 0;
        }}, !busy || CreateTrigger<CTimerTrigger>(5.0f, false, true, false));
        return 0;
    }}, near);
}

// CBehavior::OnActivate 0x2dd170 arms OnDetectGrenade 0x2dd6a0 on the CGrenadeDetectTrigger (GrenadeRange) after
// GrenadeDelay; once. With the RPG in hand nothing happens; else the GrenadeRunaway behaviour, or without one the
// human ducks (IDLE_KNL_SIGHT_OC) and OnInternalDoneAvoiding runs after 3 s (`done`: CStatic's re-arms OnStatic).
void CScript::ArmDetectGrenade(game::CAISoldier* actor, const game::LevelActorMove& move, std::function<void()> done) {
    if (!actor->human) return;
    auto* sm = CScriptManager::Get();
    const uint32_t key = DetectGrenadeKey(actor);
    sm->KillScriptAction(this, key, true);
    Action({key, [this, actor, key, runaway = move.grenadeRunaway, done] {
        if (actor->IsDeadOrKnockedOut() || HoldsRPG(actor)) return 0;
        MMI::BootLog("CBehavior::OnDetectGrenade %08x v=%u", actor->name, unsigned(MMI::BOLTVBlankCount));
        if (runaway && CScriptManager::Get()->GetActorMove(runaway)) {
            StartActorBehavior(actor, runaway);
            return 0;
        }
        actor->human->SetIdlePosture(game::IDLE_KNL_SIGHT_OC);
        if (done) Action({key, [actor, done] {
            if (!actor->IsDeadOrKnockedOut()) done();
            return 0;
        }}, CreateTrigger<CTimerTrigger>(3.0f, false, true, false));
        return 0;
    }}, CreateTrigger<CGrenadeDetectTrigger>(actor, move.grenadeRange), move.grenadeDelay);
}

// CStatic (Setup 0x2ce1e8, OnActivate 0x2ce238, OnStatic 0x2ceda0, OnLurk 0x2cf4b8, OnThrowGrenade 0x2cf400,
// OnOutOfAmmo 0x2cebd8, OnInternalDoneAvoiding 0x2cf8d8). GetTargetType 0x2cec38: a group (2), a path (1), a spawn
// locator (0), a named actor (3), else -1.
bool CScript::StartStatic(game::CAISoldier* actor, const game::LevelActorMove& move) {
    auto* sm = CScriptManager::Get();
    static const char* const kModes[] = {"FINDCOVER", "CORNERFIRE", "LOWCOVER", "SUPPRESS", "POINTFIRE", "PRONE",
                                         "NOFIRE"};
    int mode = -1;  // EnumFireType 0x2cf560
    for (int i = 0; i < 7; ++i)
        if (move.fireMode == CalcStrCRC(kModes[i])) mode = i;
    const bool group = ScriptTargetSide(move.target) >= 0;
    const auto* path = group ? nullptr : sm->GetPath(move.target);
    const auto* mark = group || path ? nullptr : sm->GetSpawnLocator(move.target);
    game::CAISoldier* named = nullptr;
    if (!group && !path && !mark)
        for (auto* candidate : game::CAIManager::Get()->AllSoldiers())
            if (candidate->name == move.target) named = candidate;
    const int type = group ? 2 : path ? 1 : mark ? 0 : named ? 3 : -1;
    if (path && path->locators.empty()) return false;
    const auto* grenadePath = sm->GetPath(move.grenadePath);

    struct State {
        bool throwGrenades = false;  // +0x2ee
        bool thrown = false;         // +0x2ed (OnThrowGrenade ran; OnStatic waits for the throw)
        bool sequential = false;     // +0x35c (UseRPG with ThrowGrenades: the path's points in order)
        int next = 0;                // +0x358
        int generation = 0;          // CreateScriptAction<CStatic>(OnStatic): the newest arming is the live one
    };
    auto st = std::make_shared<State>();
    st->throwGrenades = move.throwGrenades;

    // OnActivate: without UseRPG an RPG in hand is put away first (IDLE_STD_SIGHT, OnStatic gated on CIdleTrigger)
    CCondition gate;
    if (!move.useRPG && HoldsRPG(actor)) {
        actor->human->SetIdlePosture(game::IDLE_STD_SIGHT);
        gate = CreateTrigger<CIdleTrigger>(actor);
    }
    if (mode == 6) {
        HumanKillAIActions(actor);
        if (actor->human) actor->human->SetIdlePosture(actor->IsKneeling() ? game::IDLE_KNL : game::IDLE_STD);
    }
    // the threat lock: TargetLock locks onto a named actor, a group stays free, anything else locks out the
    // contacts; without TargetLock only a path locks
    actor->threatTracker.SetThreatLock(false, nullptr);
    if (!move.targetLock) {
        if (type == 1) actor->threatTracker.SetThreatLock(true, nullptr);
    } else if (type == 3) {
        actor->threatTracker.SetThreatLock(true, named);
    } else if (type != 2) {
        actor->threatTracker.SetThreatLock(true, nullptr);
    }
    const CTrigger sight = type == 2 || type == 3 ? CreateTrigger<CSeeTrigger>(actor, move.target) : CTrigger{};
    // COpforBehavior::OnActivate 0x2db2a0: the CBulletTrigger at +0x220 (expression +0x230): rounds of the other side
    // (a US soldier: side 1, else side 0) whose detection point is within 15 (compared with the squared distance)
    const game::LevelBulletTrigger shotAt{0, actor->name, actor->side == 0 ? 2 : 1, 0, 15.0f};
    const CTrigger incoming = CreateTrigger<CBulletTrigger>(actor, shotAt);
    const CTrigger busy = CreateTrigger<CBusyTrigger>(actor);

    auto onStatic = std::make_shared<std::function<void(CCondition)>>();
    auto onThrow = std::make_shared<std::function<void()>>();
    // OnThrowGrenade: a random point of GrenadePath (the mission stream), AimAndThrowGrenade with the frag, OnStatic
    // once the throw is done
    *onThrow = [this, actor, st, grenadePath, busy, onStatic] {
        st->thrown = true;
        if (!grenadePath || grenadePath->locators.empty()) return;
        auto* random = CRandomManager::Get()->GetMissionRand();
        const auto point = grenadePath->locators[random->GetRand(uint32_t(grenadePath->locators.size()))].pos;
        MMI::BootLog("CStatic::OnThrowGrenade %08x v=%u", actor->name, unsigned(MMI::BOLTVBlankCount));
        AimAndThrowGrenade(actor, point, 1);
        (*onStatic)(!busy);
    };
    // OnStatic. Only a path repeats (the action stays on the repeating timer: the original re-arms it on the reset
    // timer); a locator fires once after Delay; a seen target once.
    *onStatic = [this, actor, st, path, mark, sight, incoming, busy, mode, type, hold = move.holdFire,
                 useRPG = move.useRPG, outOfAmmo = move.outOfAmmo, grenadeTimer = move.grenadeTimer,
                 weakStatic = std::weak_ptr<std::function<void(CCondition)>>(onStatic),
                 weakThrow = std::weak_ptr<std::function<void()>>(onThrow)](CCondition cond) {
        const int mine = ++st->generation;
        // the live action keeps both closures (they hold each other weakly)
        Action({actor->name, [this, actor, st, mine, path, mark, sight, incoming, busy, mode, type, hold, useRPG, outOfAmmo,
                              grenadeTimer, self = weakStatic.lock(), thrower = weakThrow.lock()] {
            if (st->generation != mine || actor->IsDeadOrKnockedOut()) return 0;
            // the RPG statics wait for the RPG in hand
            if (useRPG && actor->human && actor->human->weapons[0] && !HoldsRPG(actor)) return 1;
            if (st->thrown && actor->IsBusy()) return 1;
            st->thrown = false;
            scene::Vec3 point;
            if (type == 0) {
                point = mark->pos;
            } else if (type == 1) {
                if (!st->sequential) {
                    auto* random = CRandomManager::Get()->GetMissionRand();
                    point = path->locators[random->GetRand(uint32_t(path->locators.size()))].pos;
                } else {
                    if (st->next >= int(path->locators.size())) {
                        if (outOfAmmo && CScriptManager::Get()->GetActorMove(outOfAmmo)) StartActorBehavior(actor, outOfAmmo);
                        return 0;
                    }
                    point = path->locators[size_t(st->next++)].pos;
                }
            } else {
                // the seen target (+0x31c), else the source of a round at him (+0x230, GetEntity), else OnLurk
                const game::CAISoldier* seen = nullptr;
                if (sight && sight.get()->Evaluate()) seen = static_cast<CSeeTrigger*>(sight.get())->seen;
                if (!seen && incoming.get()->Evaluate()) {
                    const auto& sources = static_cast<CBulletTrigger*>(incoming.get())->sources;
                    if (!sources.empty()) seen = sources.front().source;
                }
                if (!seen) {
                    // OnLurk: OnStatic again on the sight or bullet trigger
                    if (self) (*self)(sight || incoming);
                    return 0;
                }
                MMI::BootLog("CStatic::OnStatic %08x target=%08x v=%u", actor->name, seen->name,
                             unsigned(MMI::BOLTVBlankCount));
                point = seen->GetFeetPos();
            }
            const bool fromPath = type == 1;
            auto* ai = game::CAIManager::Get();
            switch (mode) {
            case 0: {  // CHumanScript::CoverFire 0x2e1128
                HumanKillAIActions(actor);
                auto action = std::make_unique<game::CAISoldierUseCoverAction>();
                if (action->Setup(*actor, point, path || mark)) ai->AddAction(std::move(action), true);
                break;
            }
            case 1: {  // CHumanScript::CornerFire 0x2e0b80
                HumanKillAIActions(actor);
                auto action = std::make_unique<game::CAISoldierCornerFireAction>();
                action->second = game::IsStanding(*actor);  // (his clips: up or on a knee, as he is now)
                if (action->Setup(*actor, point)) ai->AddAction(std::move(action), true);
                break;
            }
            case 2:  // CHumanScript::LowCoverFire 0x2e0cd0
                HumanLowCoverFire(actor, point, hold, -1, fromPath);
                break;
            case 3:  // CHumanScript::SuppressiveFire 0x2e0918 (0x2cf2b8)
                HumanSuppressiveFire(actor, point, true, 0.0f, -1, fromPath);
                break;
            case 4:  // CHumanScript::PointFire 0x2e0698
                HumanPointFire(actor, point, false, false, 0, nullptr, -1, fromPath, false);
                break;
            case 5:  // CHumanScript::ProneFire 0x2e1210
                HumanProneFire(actor, point);
                break;
            case 6:
                HumanKillAIActions(actor);
                break;
            default:
                break;
            }
            // the next frag after GrenadeTimer while there are frags
            if (st->throwGrenades) {
                const auto* inv = actor->human ? actor->human->GetInven() : nullptr;
                if (!inv || inv->GetQuantity(1) < 1) {
                    st->throwGrenades = false;
                } else if (thrower) {
                    Action({actor->name, [actor, thrower] {
                        if (actor->IsDeadOrKnockedOut()) return 0;
                        (*thrower)();
                        return 0;
                    }}, CreateTrigger<CTimerTrigger>(grenadeTimer, false, true, false));
                }
            }
            return type == 1 ? 1 : 0;
        }}, cond);
    };
    // ThrowGrenades: an RPG static walks its path in order instead (and changes to OutOfAmmo at the end); else
    // GrenadeAmmo frags, the first one at once with ThrowImmediately
    if (st->throwGrenades) {
        if (move.useRPG) {
            st->throwGrenades = false;
            st->sequential = true;
        } else {
            // (OnActivate; a restored static keeps the saved frags and its pending throw)
            if (!CScriptManager::Get()->restoringBehaviors) {
                if (actor->human && actor->human->GetInven()) actor->human->GetInven()->SetQuantity(1, move.grenadeAmmo);
                if (move.throwImmediately) (*onThrow)();
            }
        }
    }
    const auto armOnStatic = [type, sight, incoming, gate, staticDelay = move.staticDelay, onStatic] {
        if (type == 2 || type == 3) {
            // (+0x30c || +0x220) && the activation gate
            (*onStatic)(gate ? (sight || incoming) && gate : sight || incoming);
        } else if (type >= 0) {
            const auto timer = CreateTrigger<CTimerTrigger>(staticDelay, type == 1, true, false);
            (*onStatic)(gate ? timer && gate : timer);
        }
    };
    armOnStatic();
    // OnOutOfAmmo on the COutOfAmmoTrigger: the OutOfAmmo behaviour
    if (move.outOfAmmo)
        Action({actor->name, [this, actor, next = move.outOfAmmo] {
            if (CScriptManager::Get()->GetActorMove(next)) StartActorBehavior(actor, next);
            return 0;
        }}, CreateTrigger<COutOfAmmoTrigger>(actor));
    ArmDetectGrenade(actor, move, armOnStatic);
    ArmAvoidProximity(actor, move, armOnStatic);
    return true;
}

bool CScript::StartActorBehavior(game::CAISoldier* actor, uint32_t key, int waypoint, uint32_t method) {
    if (!StartBehaviorBody(actor, key, waypoint, method)) return false;
    // armed after the behaviour's own actions (RestoreActions matches those by order)
    const auto* move = CScriptManager::Get()->GetActorMove(key);
    if (move && move->unit == actor->name && !move->deactivate && !move->teleport && !move->emplacedWeapon &&
        (move->locator || move->patrolPath)) {
        ArmDetectGrenade(actor, *move, nullptr);
        ArmAvoidProximity(actor, *move, nullptr);
    }
    // CFixedWeapon::OnActivate 0x2caa40 starts with COpforBehavior::OnActivate 0x2db2a0, so the gunner's
    // OnAvoidProximity is armed too (its own OnDetectGrenade is StartFixedWeapon's run-away). Its
    // OnInternalDoneAvoiding (vtable slot 41) is COpforBehavior's: the invincibility off, nothing re-armed.
    if (move && move->unit == actor->name && !move->deactivate && !move->teleport && move->emplacedWeapon)
        ArmAvoidProximity(actor, *move, nullptr);
    // CBehavior::OnActivate 0x2dd3dc: Reactivation arms OnRecreate 0x2dd0f0 on ReactTrigger. The action is the
    // behaviour's own (keyed by its unit here), so the next behaviour's Kill 0x2dd650 drops it. The behaviour's script
    // is not active (wld keeps Reactivation for those only): OnRecreate clears +0x122 and goes to OnPreActivate
    // 0x2dcf50, which waits on the behaviour's own UseTrigger terms again before OnActivate starts it anew
    if (move && move->reactivation && move->unit == actor->name && !move->deactivate) {
        auto* sm = CScriptManager::Get();
        if (const auto react = sm->ResolveTrigger({move->reactTrigger}); react.e)
            Action({actor->name, [this, actor, key, terms = move->preActivate] {
                auto* manager = CScriptManager::Get();
                const auto gate = manager->CombineTriggers(terms);
                if (!gate.e) return 0;
                // OnRecreate clears +0x122: the next OnActivate runs Setup again
                manager->setUpBehaviors.erase(key);
                manager->CreateScriptAction(nullptr, key, [this, actor, key] {
                    if (!(actor->actorFlags & 2)) SetHumanActive(actor, true);
                    StartActorBehavior(actor, key);
                    return 0;
                }, gate);
                return 0;
            }}, CCondition(react));
    }
    return true;
}

bool CScript::StartBehaviorBody(game::CAISoldier* actor, uint32_t key, int waypoint, uint32_t method) {
    auto* sm = CScriptManager::Get();
    if (CScript* script = sm->GetScript(key)) {
        script->SetActive(true);
        return true;
    }
    const auto* move = sm->GetActorMove(key);
    if (!actor || !move || move->unit != actor->name) return false;
    sm->TrackBehavior(this, actor->name, key);
    sm->KillScriptAction(this, DetectGrenadeKey(actor), true);
    sm->KillScriptAction(this, AvoidProximityKey(actor), true);
    if (move->deactivate) {
        sm->KillScriptAction(this, actor->name, true);
        SetHumanActive(actor, false);
        return true;
    }
    const bool tagged = move->posture == game::MOVE_WLK_TAGGED;
    if (!tagged && !move->teleport && actor->IsDeadOrKnockedOut()) return false;
    const auto* goal = move->locator ? sm->GetSpawnLocator(move->locator) : nullptr;
    if (move->locator && !goal) return false;
    sm->KillScriptAction(this, actor->name, true);
    // CBehavior::OnActivate 0x2dd1b8 cancels the previous behavior's
    // actions before the replacement creates its busy trigger.
    HumanKillAIActions(actor);
    SetInvincibility(actor, move->invincible);
    // BulletProof (+0x217) into the soldier's +0x98 bit 33 (0x2dd594). In SLES_531.14 only CAISoldier::LoadSave
    // 0x24d060 reads that bit back: it changes nothing else (checked over every ld 0x98 / lw 0x9c of the program)
    actor->flags98 = (actor->flags98 & ~(uint64_t(1) << 33)) | (uint64_t(move->bulletProof) << 33);
    // CTeleport::OnActivate 0x2dc3c8, OnTeleport 0x2dc410, OnChange 0x2dc618.
    if (move->teleport) {
        if (!goal || !actor->body) return false;
        const auto ready = !CreateTrigger<CBusyTrigger>(actor);
        const ScriptCallback change{actor->name, [this, actor, next = move->finishedScript] {
            if (next) StartActorBehavior(actor, next);
            return 0;
        }};
        if (method == ActionCRC("CTeleport::OnChange")) {
            sm->TrackBehavior(this, actor->name, key, -1, method);
            Action(change, ready);
            return true;
        }
        Action({actor->name, [this, actor, goal, key, change, ready] {
            // CHumanScript::SetPosition 0x2df8e0 resets the animation queue
            // and uses the same ground projection as a new spawn.
            auto& body = *actor->body;
            if (auto* soldier = actor->human) {
                soldier->Init();
                soldier->SetIdlePosture(0);
                if (body.world) soldier->SetInitialPosition(*body.world, goal->pos);
                else body.SetCurrPosition(goal->pos);
                SetInitialOrientation(actor, goal->dir);
            } else if (auto* civilian = dynamic_cast<game::CCivilian*>(&body)) {
                // CCivilian::SetInitialPosition 0x102de0 retains the authored height.
                civilian->Posture(game::CCivilian::Stand);
                civilian->curAngle = game::Zero_atan2(goal->dir.x, goal->dir.z);
                civilian->SetCurrPosition(goal->pos);
            }
            if (body.world && !body.ragdoll.parts.empty() && body.ragdoll.motion.empty())
                body.ragdoll.SetRBToBones(*body.world);
            if (actor->side == 1)
                for (auto* observer : game::CAIManager::Get()->USSoldiers())
                    observer->threatTracker.RemoveContact(*observer, *actor);
            CScriptManager::Get()->TrackBehavior(this, actor->name, key, -1, ActionCRC("CTeleport::OnChange"));
            Action(change, ready);
            return 0;
        }}, ready);
        return true;
    }
    // CBehavior::OnActivate 0x2dd170: Setup (COpforBehavior::Setup 0x2db170: SwapWeapon, SetThreatMask) on the first
    // activation; OnDetectGrenade on the grenade-detect triggers. The emplaced gunners have their own runaway
    // (OnRunAway) and the static arms its own (OnInternalDoneAvoiding re-arms OnStatic).
    // (+0x122: once; a restored behaviour was set up before the save and again by the load's Setup pass)
    if (waypoint < 0 && !method && !sm->restoringBehaviors && sm->setUpBehaviors.insert(key).second)
        SetupBehavior(actor, *move);
    if (move->patrolPath) {
        if (waypoint >= 0) {
            const auto* path = sm->GetPath(move->patrolPath);
            if (!path || !path->GetLocator(waypoint)) return false;
            if (method == ActionCRC("CMoveAlongPath::OnChange")) FinishPatrol(actor, *move, *path);
            else if (method == ActionCRC("CMoveAlongPath::OnNextPoint")) {
                sm->TrackBehavior(this, actor->name, key, waypoint, method);
                AdvancePatrol(actor, key, waypoint, move->waypointDelay);
            } else if (method == ActionCRC("CMoveAlongPath::OnSeeThreat")) {
                if (move->reactionScript) WatchPatrol(actor, *move, waypoint);
                ArrivedOnPatrol(actor, *move, waypoint);
            } else NextPatrolPoint(actor, key, waypoint);
            return true;
        }
        // OnActivate 0x2cd220 waits for the previous action to clear.
        Action({actor->name, [this, actor, key] {
            NextPatrolPoint(actor, key, 0);
            return 0;
        }}, !CreateTrigger<CBusyTrigger>(actor));
        return true;
    }
    if (move->emplacedWeapon) {
        StartFixedWeapon(actor, *move);
        return true;
    }
    if (!goal) return StartStatic(actor, *move);
    // CMoveToPoint::OnActivate / OnMove / OnAnimate (0x2daaa0, 0x2dab28, 0x2dac38).
    // Without prefix or destination clips, both transitions wait on !Busy.
    if (move->moveToPoint) {
        const auto busy = CreateTrigger<CBusyTrigger>(actor);
        Action({actor->name, [this, actor, goal, busy, stay = move->stayActive, next = move->finishedScript] {
            MoveAndPath(actor, goal, 1, 0);
            MMI::BootLog("CMoveToPoint::OnMove %08x v=%u", actor->name, unsigned(MMI::BOLTVBlankCount));
            Action({actor->name, [this, actor, stay, next] {
                if (stay && next) StartActorBehavior(actor, next);
                if (!stay && !actor->IsDeadOrKnockedOut()) SetHumanActive(actor, false);
                return 0;
            }}, !busy);
            return 0;
        }}, !busy);
        return true;
    }
    // OnSeeThreat 0x2cc1d8 replaces this unit's pending change on sight.
    if (move->reactionScript) {
        Action({actor->name, [this, actor, reaction = move->reactionScript]() {
            StartActorBehavior(actor, reaction);
            return 0;
        }}, CreateTrigger<CSeeTrigger>(actor, move->target));
    }
    const auto busy = CreateTrigger<CBusyTrigger>(actor);
    const auto arrived = CreateTrigger<CLocatorTrigger>(goal, actor, 1.0f);
    const auto next = move->finishedScript;
    // OnChange 0x2cc170
    const bool coverFire = move->coverFireStride > 0;
    const ScriptCallback change{actor->name, [this, actor, next, coverFire]() {
        if (next && StartActorBehavior(actor, next))
            MMI::BootLog("CMoveAndFire::OnChange %08x v=%u", actor->name, unsigned(MMI::BOLTVBlankCount));
        else if (coverFire) SetHumanActive(actor, false);
        return 0;
    }};
    // OnArrived 0x2cc038 waits for the path to finish, bounded by five seconds.
    const ScriptCallback finish{actor->name, [this, actor, busy, next, change, tagged, coverFire]() {
        if ((!next && !coverFire) || (!tagged && actor->IsDeadOrKnockedOut())) return 0;
        if (coverFire) CScriptManager::Get()->KillScriptAction(this, actor->name, true);
        MMI::BootLog("CMoveAndFire::OnArrived %08x v=%u", actor->name, unsigned(MMI::BOLTVBlankCount));
        Action(change, !busy || CreateTrigger<CTimerTrigger>(5.0f, false, true, false));
        return 0;
    }};
    // OnMoving 0x2cbd30
    Action({actor->name, [this, actor, goal, arrived, finish, tagged, posture = move->posture,
                          clip = move->coverFireClip, stride = move->coverFireStride]() {
        if (!tagged && actor->IsDeadOrKnockedOut()) return 0;
        if (stride > 0) {
            // 0x2cbe00: face the destination, start point fire and let the
            // root motion of whole custom clips carry the actor past it.
            if (!actor->human) return 0;
            const auto delta = goal->pos - actor->GetFeetPos();
            SetInitialOrientation(actor, delta);
            game::PointFireArgs args;
            args.standing = args.pointMode = args.noScan = true;
            auto fire = std::make_unique<game::CAISoldierPointFireAction>();
            if (fire->Setup(*actor, goal->pos, 0, args))
                game::CAIManager::Get()->AddAction(std::move(fire), true);
            actor->human->coverFire = true;
            const float distance = std::sqrt(scene::Dot(delta, delta));
            for (float d = 0; d < distance; d += stride)
                if (!actor->human->QueueCustomAnim(clip.c_str(), 0, 0, false, false)) break;
        } else if (!MoveAndPath(actor, goal, posture, 0)) return 0;
        MMI::BootLog("CMoveAndFire::OnMoving %08x v=%u", actor->name, unsigned(MMI::BOLTVBlankCount));
        Action(finish, arrived);
        return 0;
    }}, !busy);
    return true;
}

// 0x1e1dd10: the borders, the "lesson success" text, a 4 s fade (FadeOut 0.25 / s), then OnLessonOuttro; input off,
// both teams' actions stopped. Lesson 5 unlocks the five bonuses with a
// profile save and clears training checkpoints.
int LessonBase::OnLessonComplete() {
    SetBorders(true);
    ShowText(LocationGetString(CalcStrCRC("script.generic.mission_success")), 5.0f, 0xffffffffu);
    MMI::BootLog("script: lesson success");
    if (CSettings::Get()->missionIndex > 3) {
        CProfileManager::Get()->DeleteTrainingSaves(CSettings::Get()->missionIndex);
        for (unsigned i = 0; i < 5; ++i) UnlockBonus(i);
        SaveProfileWithPrompt(CalcStrCRC("menu.InGame.UnlockBonus"));
    }
    FadeOut(0.25f);
    Action(CB(LessonBase, OnLessonOuttro), !CreateTrigger<CFadingTrigger>());
    game::CInput::SetEnable(false);  // CScript::DisableInput 0x2ea520
    StopActions();
    return 0;
}

// 0x1e1ded0
int LessonBase::OnLessonOuttro() {
    StopActions();
    Action(CB(LessonBase, OnStartNextLesson), m_348);
    return 0;
}

// 0x1e1df30: every action of the lesson killed, the music stopped, CScript::StartMovie(null): the outro movie menu.
int LessonBase::OnStartNextLesson() {
    CScriptManager::Get()->KillAllScriptActions(this);
    CInteractiveMusic::Get()->Stop();
    StartMovie();
    return 0;
}

// LessonBase::OnMovieDone 0x1e176f0
void LessonBase::OnMovieDone() {
    LoadNextTrainingLesson();
}

// ---- Lesson2 (fire sectors)

// 0x1de9ee0: the team paths L2_Alpha / L2_Bravo (+0x300 [1] / [2], no lesson path), the two opponents, the exit box
bool Lesson2::Setup() {
    if (!active) return false;
    LessonBase::Setup();
    m_paths = {};  // SetupPaths 0x1e18188
    CScriptManager* sm = CScriptManager::Get();
    m_738 = CreateTrigger<CBoxTrigger>(CalcStrCRC("L2_TR_Exit"));
    m_paths[1] = sm->GetPath("L2_Alpha");
    m_paths[2] = sm->GetPath("L2_Bravo");
    SetupObjectives();
    m_2a0 = 2;
    m_730 = FindEntityByName("L2_OF_00");
    m_734 = FindEntityByName("L2_OF_03");
    m_738 = CreateTrigger<CBoxTrigger>(CalcStrCRC("L2_TR_Exit"));
    return true;
}

// 0x1de9388: the taught buttons (Cross, the stick, the D-pad, Circle), plenty of rounds for both teams
void Lesson2::OnActivate(bool on) {
    LessonBase::OnActivate(on);
    PositionCamera("L2");
    SetPropsVisible(true, "L2_");
    PositionCharacters("L2");
    LockAllSoft();
    SetupOpfors();
    for (int a : {kActMoveCursor, kActLeftStick, kActDPadUp, kActDPadDown, kActDPadLeft, kActDPadRight, kActButton10})
        m_670.push_back(a);
    game::CInvenManager::Get()->GetTeamInven(1)->SetQuantity(0, 1000000);
    game::CInvenManager::Get()->GetTeamInven(2)->SetQuantity(0, 10000000);
    m_74c = CreateTrigger<CSoldierModeTrigger>();
    m_2a0 = 2;
    game::CHUDGPSManager::Get()->title = CalcStrCRC("script.generic.Lesson2_Overall");
}

// 0x1dea0f8
void Lesson2::DoIntro() {
    OnAtWaypoint();
    HideTank();
    SetPlayerInvincible(true);
    game::CCinematicManager::Get()->useCommon = false;
    OnPart1Start();
}

// 0x1de9890 (SetupObjNames: both description tables 32 empty entries)
void Lesson2::SetupObjectives() {
    m_310.assign(32, nullptr);
    m_318.assign(32, nullptr);
    SetupObjectivesAlpha();
    SetupObjectivesBravo();
    AddTrainingObjective(0, "L2_Exit", "exit", "script.training1_1.L2_OBJ_Exit", "script.training1_1.L2_OBJ_Short_Exit");
    AddTrainingObjective(1, "L2_OF00", "firesector00", "script.training1_1.L2_OBJ_FireSector",
                         "script.training1_1.L2_OBJ_Short_FireSector");
    AddTrainingObjective(2, "L2_OF03", "firesector03", "script.training1_1.L2_OBJ_FireSector",
                         "script.training1_1.L2_OBJ_Short_FireSector");
    AddTrainingObjective(3, "L2_OF03", "zoom00", "script.trainingAll.OBJ_ZoomHere",
                         "script.trainingAll.OBJ_Short_ZoomHere");
}

namespace {
// SetupObjectivesAlpha / Bravo: "ObjectiveA<i>" / "ObjectiveB<i>" at each locator of the team's path (positions
// copied), with the description tables' entry i (null: no description)
void AddPathObjectives(const CPath* path, const char* prefix, std::vector<scene::Vec3>& positions,
                       const std::vector<const char*>& longs, const std::vector<const char*>& shorts) {
    const size_t n = path ? path->locators.size() : 0;
    positions.assign(n, scene::Vec3{});
    game::CObjectiveManager* om = game::CObjectiveManager::Get();
    for (size_t i = 0; i < n; ++i) {
        positions[i] = path->locators[i].pos;
        char name[128];
        std::snprintf(name, sizeof name, "%s%d", prefix, int(i));
        const char* l = i < longs.size() ? longs[i] : nullptr;
        const char* sh = i < shorts.size() ? shorts[i] : nullptr;
        om->AddObjective(CalcStrCRC(name), &positions[i], l ? CalcStrCRC(l) : 0, sh ? CalcStrCRC(sh) : 0);
    }
}
}  // namespace

void Lesson2::SetupObjectivesAlpha() {
    m_310[0] = "script.training1_1.L2_OBJ_Short_WPWall";
    m_310[1] = "script.training1_1.L2_OBJ_Short_WPCorner";
    m_318[0] = "script.training1_1.L2_OBJ_WPWall";
    m_318[1] = "script.training1_1.L2_OBJ_WPCorner";
    AddPathObjectives(m_paths[1], "ObjectiveA", m_4ac, m_318, m_310);
}

void Lesson2::SetupObjectivesBravo() {
    static const char* const kShort[5] = {
        "script.training1_1.L2_OBJ_Short_WP2x2", "script.training1_1.L2_OBJ_Short_WPWall",
        "script.training1_1.L2_OBJ_Short_WPCorner", "script.training1_1.L2_OBJ_Short_WPCorner",
        "script.training1_1.L2_OBJ_Short_WPCorner"};
    static const char* const kLong[5] = {"script.training1_1.L2_OBJ_WP2x2", "script.training1_1.L2_OBJ_WPWall",
                                         "script.training1_1.L2_OBJ_WPCorner", "script.training1_1.L2_OBJ_WPCorner",
                                         "script.training1_1.L2_OBJ_WPCorner"};
    for (int i = 0; i < 5; ++i) m_310[size_t(i)] = kShort[i], m_318[size_t(i)] = kLong[i];
    AddPathObjectives(m_paths[2], "ObjectiveB", m_4b4, m_318, m_310);
}

// 0x1debf30
int Lesson2::OnPart1Start() {
    SkipAhead();
    Say("vo_Tutorial_Lesson2_PL_1");
    LockAllSoft();
    MakeSafe(true);
    NextAfterLine(CB(Lesson2, Lesson2Event1));
    return 0;
}

// 0x1dec068
int Lesson2::Lesson2Event1() {
    SkipAhead();
    Say("I_LessonTwo_SirYesSir");
    NextAfterLine(CB(Lesson2, Lesson2Event2));
    return 0;
}

// 0x1dec188
int Lesson2::Lesson2Event2() {
    SkipAhead();
    Say("vo_tutorial_lesson2_pl_2");
    NextAfterLine(CB(Lesson2, Lesson2Event3));
    return 0;
}

// 0x1dec2a8
int Lesson2::Lesson2Event3() {
    SkipAhead();
    RequireTeam(1, CB(Lesson2, Lesson2Event4));
    return 0;
}

// 0x1dec2e8: Alpha to its first waypoint (3 m)
int Lesson2::Lesson2Event4() {
    SkipAhead();
    UnlockLesson();
    m_4d8 = GetWCond(0, kAlpha, 1);
    Action(CB(Lesson2, Lesson2Event5), m_4d8 && !m_218);
    return 0;
}

// 0x1dec400
int Lesson2::Lesson2Event5() {
    SkipAhead();
    Say("vo_tutorial_lesson2_pl_3");
    LockAllSoft();
    NextAfterLine(CB(Lesson2, Lesson2Event6));
    return 0;
}

// 0x1dec528
int Lesson2::Lesson2Event6() {
    SkipAhead();
    UnlockLesson();
    RequireTeam(2, CB(Lesson2, Lesson2Event7));
    return 0;
}

// 0x1dec570
int Lesson2::Lesson2Event7() {
    SkipAhead();
    Say("vo_tutorial_lesson2_pl_3a");
    LockAllSoft();
    NextAfterLine(CB(Lesson2, Lesson2Event8));
    return 0;
}

// 0x1dec698
int Lesson2::Lesson2Event8() {
    SkipAhead();
    RequireTeam(2, CB(Lesson2, Lesson2Event9));
    return 0;
}

// 0x1dec6d8: Bravo to its first waypoint, switching teams locked
int Lesson2::Lesson2Event9() {
    SkipAhead();
    UnlockLesson();
    CScriptManager::Get()->LockInput(kActSwitchTeam, true);
    m_4d8 = GetWCond(0, kBravo, 0);
    Action(CB(Lesson2, Lesson2Event10), m_4d8 && !m_218);
    return 0;
}

// 0x1dec808
int Lesson2::Lesson2Event10() {
    SkipAhead();
    Say("vo_tutorial_lesson2_pl_3b");
    LockAllSoft();
    NextAfterLine(CB(Lesson2, Lesson2Event11));
    return 0;
}

// 0x1dec930: back to Alpha, g_AIAllowSelfPreservation = 0
int Lesson2::Lesson2Event11() {
    SkipAhead();
    RequireTeam(1, CB(Lesson2, Lesson2Event12));
    UnlockLesson();
    ActivateOF("L2_OF_00", 0);
    game::CAIManager::Get()->allowSelfPreservation = false;
    return 0;
}

// 0x1dec9b8
int Lesson2::Lesson2Event12() {
    SkipAhead();
    Say("vo_tutorial_lesson2_pl_3c");
    LockAllSoft();
    NextAfterLine(CB(Lesson2, Lesson2Event13));
    return 0;
}

// 0x1decae0: the Alpha leader's "why no fire" line
int Lesson2::Lesson2Event13() {
    SkipAhead();
    PlayCinema("I_LessonTwo_WhyNoFire", m_6ec[0]);
    LockAllSoft();
    NextAfterLine(CB(Lesson2, Lesson2Event14));
    return 0;
}

// 0x1decc10: the cover shield icon
int Lesson2::Lesson2Event14() {
    SkipAhead();
    Say("vo_tutorial_lesson2_pl_4");
    LockAllSoft();
    m_icon[0x470]->SetVisible(true);
    NextAfterLine(CB(Lesson2, Lesson2Event15));
    return 0;
}

// 0x1decd48: the target button (10) taught with its icon, the fire sector objective, R1 locked
int Lesson2::Lesson2Event15() {
    SkipAhead();
    m_670.push_back(kActButton11);
    m_39c = m_icon[0x41c];
    CScriptManager* sm = CScriptManager::Get();
    sm->LockInput(kActButton11, false);
    m_39c->SetVisible(true);
    sm->LockInput(kActSwitchTeam, true);
    m_670.push_back(kActButton11);
    game::CObjectiveManager::Get()->ActivateObjective(CalcStrCRC("firesector00"), false);
    sm->LockInput(kActR1, true);
    m_4d8 = CreateTrigger<CIssueCommandTrigger>(kActButton11, 1, false) && CreateTrigger<CCurrentTeamTrigger>(1);
    Action(CB(Lesson2, Lesson2Event16), m_4d8 && !m_218);
    return 0;
}

// 0x1ded078
int Lesson2::Lesson2Event16() {
    SkipAhead();
    Say("vo_tutorial_lesson2_pl_4a");
    LockAllSoft();
    ChangeInvincibility("L2_OF_00", true);
    CScriptManager::Get()->LockInput(kActR1, true);
    NextAfterLine(CB(Lesson2, Lesson2Event17));
    return 0;
}

// 0x1e1ee20. A player may already have the cursor open when the voice finishes.
void LessonBase::StartFSSequence(scene::Vec3 target, const ScriptCallback& next, int team) {
    m_fsTarget = target;
    m_fsNext = next;
    m_fsTeam = team;
    auto* sm = CScriptManager::Get();
    sm->LockInput(kActTargetPress, true);
    sm->LockInput(kActButton11, false);
    sm->LockInput(kActButton10, false);
    sm->LockInput(kActSwitchTeam, true);
    sm->LockInput(kActR1, true);
    Action(CB(LessonBase, OnFSExpectTargetFace), m_654);
    Action(CB(LessonBase, OnFSExpectTargetButton), m_348);
}

// 0x1e1ef98
void LessonBase::FSCleanup() {
    SkipAhead();
    Kill("LessonBase::OnFSExpectTargetFace");
    Kill("LessonBase::OnFSExpectTargetButton");
    Kill("LessonBase::OnFSWrongTeam");
    Kill("LessonBase::OnFSExpectA");
    Kill("LessonBase::OnFSPrematureA");
    Kill("LessonBase::OnFSComplete");
    Kill("LessonBase::OnFSSuppress");
}

// 0x1e1f078
int LessonBase::OnFSExpectTargetButton() {
    FSCleanup();
    CScriptManager::Get()->LockInput(kActTargetPress, true);
    CScriptManager::Get()->LockInput(kActSwitchTeam, true);
    if (!game::CTargetCursor::Get()->active) m_icon[0x41c]->SetVisible(true);
    Action(CB(LessonBase, OnFSExpectTargetFace), m_654);
    return 0;
}

// 0x1e1f148
int LessonBase::OnFSExpectTargetFace() {
    SkipAhead();
    CScriptManager::Get()->LockInput(kActTargetPress, false);
    CScriptManager::Get()->LockInput(kActSwitchTeam, true);
    Action(CB(LessonBase, OnFSExpectA), CreateTrigger<CFireSectorTargetTrigger>(m_fsTarget));
    Action(CB(LessonBase, OnFSPrematureA), !m_654);
    return 0;
}

// 0x1e1f308
int LessonBase::OnFSPrematureA() {
    if (!CFireSectorTargetTrigger(m_fsTarget).Update(0)) {
        PlayReprimandCue(0, 20.0f);
        return OnFSExpectTargetButton();
    }
    return 0;
}

// 0x1e1f418
int LessonBase::OnFSWrongTeam() {
    FSCleanup();
    m_icon[0x418]->SetVisible(true);
    Action(CB(LessonBase, OnFSExpectTargetButton), CreateTrigger<CCurrentTeamTrigger>(m_fsTeam));
    return 0;
}

// 0x1e1f4e8
int LessonBase::OnFSExpectA() {
    auto* sm = CScriptManager::Get();
    sm->LockInput(kActTargetPress, false);
    sm->LockInput(kActSwitchTeam, true);
    HideAllIcons();
    m_icon[0x468]->SetVisible(true);
    Action(CB(LessonBase, OnFSWrongTeam), !CreateTrigger<CCurrentTeamTrigger>(m_fsTeam));
    Action(CB(LessonBase, OnFSComplete), CreateTrigger<CIssueCommandTrigger>(kActTargetPress, m_fsTeam, false)
           && CreateTrigger<CFireSectorTargetTrigger>(m_fsTarget));
    Action(CB(LessonBase, OnFSExpectTargetButton), !m_654);
    for (bool locked : {true, false})
        Action(CB(LessonBase, OnFSSuppress), CreateTrigger<CIssueCommandTrigger>(kActTargetRepeat, 0, locked));
    return 0;
}

// 0x1e1f7e8
int LessonBase::OnFSSuppress() {
    PlayReprimandCue(7, 15.0f);
    return 0;
}

// 0x1e1fce8 / 0x1e1fd68. Only the most recent reminder is locked.
// The cue table is at LessonBase +0x324, its lock index at +0x330.
void LessonBase::PlayReprimandCue(int cue, float delay) {
    if (m_2a0 == 5 || cue == m_lockedCue) return;
    const char* name = nullptr;
    switch (cue) {
    case 0: name = "vo_platoonleader_lessonANY_pl_5"; break;
    case 1: name = "vo_Tutorial_Lesson3_P08"; break;
    case 4: name = "vo_platoonleader_lessonANY_pl_4"; break;
    case 7: name = "vo_platoonleader_lessonANY_pl_7"; break;
    default: return;
    }
    PlayCinema(name, m_718);
    m_lockedCue = cue;
    Kill("LessonBase::UnlockCue");
    Action(CB(LessonBase, UnlockCue), CreateTrigger<CTimerTrigger>(delay, false, true, false));
}

// 0x1e1fcb0
int LessonBase::UnlockCue() {
    m_lockedCue = -1;
    return 0;
}

// 0x1e1f810
int LessonBase::OnFSComplete() {
    FSCleanup();
    CScriptManager::Get()->LockInput(kActTargetPress, false);
    Action(m_fsNext, CreateTrigger<CTimerTrigger>(0.01f, false, true, false));
    return 0;
}

// 0x1ded1d0
int Lesson2::Lesson2Event17() {
    SkipAhead();
    if (m_730) StartFSSequence(m_730->GetFeetPos(), CB(Lesson2, Lesson2Event18), 1);
    return 0;
}

// 0x1ded230
int Lesson2::Lesson2Event18() {
    ChangeInvincibility("L2_OF_00", false);
    FSCleanup();
    game::CObjectiveManager::Get()->DeActivateAllObjectives();
    CScriptManager::Get()->LockInput(kActButton11, false);
    CScriptManager::Get()->LockInput(kActTargetPress, false);
    m_4d8 = CreateTrigger<CDownTrigger>(m_730);
    Action(CB(Lesson2, Lesson2Event19), m_4d8 && !m_218);
    return 0;
}

// 0x1ded398
int Lesson2::Lesson2Event19() {
    SkipAhead();
    Say("vo_tutorial_lesson2_pl_4b");
    LockAllSoft();
    NextAfterLine(CB(Lesson2, Lesson2Event20));
    return 0;
}

// 0x1ded4c0
int Lesson2::Lesson2Event20() {
    SkipAhead();
    UnlockLesson();
    RequireTeam(2, CB(Lesson2, Lesson2Event21));
    return 0;
}


// 0x1e1c040, the timed activation in Lesson 2.
int Lesson2::ActivateTimedOf() {
    ActivateOF("L2_OF_01", 1);
    return 0;
}

// 0x1ded508
int Lesson2::Lesson2Event21() {
    SkipAhead();
    Say("vo_tutorial_lesson2_pl_4c");
    game::CAIManager::Get()->allowSelfPreservation = true;
    Action(CB(Lesson2, ActivateTimedOf), CreateTrigger<CTimerTrigger>(5.0f, false, true, false));
    LockAllSoft();
    NextAfterLine(CB(Lesson2, Lesson2Event22));
    return 0;
}

// 0x1ded680
int Lesson2::Lesson2Event22() {
    SkipAhead();
    m_4d8 = CreateTrigger<CDownTrigger>(FindEntityByName("L2_OF_01"));
    Action(CB(Lesson2, OnPart2Start), m_4d8 && !m_218);
    return 0;
}

// 0x1ded790
int Lesson2::OnPart2Start() {
    SkipAhead();
    Say("vo_tutorial_lesson2_pl_4d");
    LockAllSoft();
    NextAfterLine(CB(Lesson2, Lesson2Event24));
    return 0;
}

// 0x1ded8b8
int Lesson2::Lesson2Event24() {
    SkipAhead();
    RequireTeam(2, CB(Lesson2, Lesson2Event25));
    return 0;
}

// 0x1ded8f8
int Lesson2::Lesson2Event25() {
    SkipAhead();
    UnlockLesson();
    m_4d8 = GetWCond(1, kBravo, 0);
    Action(CB(Lesson2, Lesson2Event26), m_4d8 && !m_218);
    return 0;
}

// 0x1deda10
int Lesson2::Lesson2Event26() {
    SkipAhead();
    Say("vo_tutorial_lesson2_pl_4e");
    LockAllSoft();
    NextAfterLine(CB(Lesson2, Lesson2Event27));
    return 0;
}

// 0x1dedb38
int Lesson2::Lesson2Event27() {
    SkipAhead();
    UnlockLesson();
    RequireTeam(1, CB(Lesson2, Lesson2Event28));
    return 0;
}

// 0x1dedb80
int Lesson2::Lesson2Event28() {
    SkipAhead();
    Say("vo_tutorial_lesson2_pl_4f");
    LockAllSoft();
    NextAfterLine(CB(Lesson2, Lesson2Event29));
    return 0;
}

// 0x1dedca8
int Lesson2::Lesson2Event29() {
    SkipAhead();
    RequireTeam(1, CB(Lesson2, Lesson2Event30));
    return 0;
}

// 0x1dedce8
int Lesson2::Lesson2Event30() {
    SkipAhead();
    UnlockLesson();
    ActivateOF("L2_OF_03", 3);
    ChangeInvincibility("L2_OF_03", true);
    m_4d8 = GetWCond(1, kAlpha, 2);
    Action(CB(Lesson2, Lesson2Event31), m_4d8 && !m_218);
    return 0;
}

// 0x1dede50
int Lesson2::Lesson2Event31() {
    SkipAhead();
    Say("vo_tutorial_lesson2_pl_4g");
    LockAllSoft();
    NextAfterLine(CB(Lesson2, Lesson2Event32));
    return 0;
}

// 0x1dedf78
int Lesson2::Lesson2Event32() {
    SkipAhead();
    if (m_734) StartFSSequence(m_734->GetFeetPos(), CB(Lesson2, Lesson2Event33), 1);
    game::CObjectiveManager::Get()->ActivateObjective(CalcStrCRC("firesector03"), false);
    return 0;
}

// 0x1dee000
int Lesson2::Lesson2Event33() {
    SkipAhead();
    Say("vo_tutorial_lesson2_pl_4h");
    LockAllSoft();
    game::CObjectiveManager::Get()->DeActivateAllObjectives();
    NextAfterLine(CB(Lesson2, Lesson2Event34));
    return 0;
}

// 0x1dee138
int Lesson2::Lesson2Event34() {
    SkipAhead();
    Say("vo_tutorial_lesson2_pl_4i");
    CScriptManager::Get()->LockInput(kActButton10, false);
    m_icon[0x47c]->SetVisible(true);
    NextAfterLine(CB(Lesson2, Lesson2Event35));
    return 0;
}

// 0x1dee280
int Lesson2::Lesson2Event35() {
    SkipAhead();
    Say("vo_tutorial_lesson2_pl_13");
    m_icon[0x47c]->SetVisible(true);
    NextAfterLine(CB(Lesson2, Lesson2Event36));
    return 0;
}

// 0x1dee3b0
int Lesson2::Lesson2Event36() {
    SkipAhead();
    m_670.push_back(kActButton10);
    m_39c = m_icon[0x40c];
    DisplayIconIn(m_398);
    CScriptManager::Get()->LockInput(kActButton10, false);
    CScriptManager::Get()->LockInput(kActSwitchTeam, true);
    m_4d8 = CreateTrigger<CIssueCommandTrigger>(kActButton10, 0, false);
    Action(CB(Lesson2, Lesson2Event37), m_4d8 && !m_218);
    return 0;
}

// 0x1dee5e0
int Lesson2::Lesson2Event37() {
    SkipAhead();
    Say("vo_tutorial_lesson2_pl_13a");
    LockAllSoft();
    NextAfterLine(CB(Lesson2, Lesson2Event38));
    return 0;
}

// 0x1dee708
int Lesson2::Lesson2Event38() {
    SkipAhead();
    PlayCinema("I_LessonTwo_Grenade", m_6ec[0]);
    LockAllSoft();
    NextAfterLine(CB(Lesson2, Lesson2Event39));
    return 0;
}

// 0x1dee838
int Lesson2::Lesson2Event39() {
    SkipAhead();
    Say("vo_tutorial_lesson2_pl_13b");
    LockAllSoft();
    NextAfterLine(CB(Lesson2, Lesson2Event40));
    return 0;
}

// 0x1dee960
int Lesson2::Lesson2Event40() {
    SkipAhead();
    m_4d8 = IsInGPS();
    Action(CB(Lesson2, Lesson2Event41), m_4d8 && !m_218);
    return 0;
}

// 0x1deeab8
int Lesson2::Lesson2Event41() {
    SkipAhead();
    Say("vo_tutorial_lesson2_pl_14");
    for (int a : {kActR2, kActButton11, kActButton10}) CScriptManager::Get()->LockInput(a, true);
    NextAfterLine(CB(Lesson2, Lesson2Event42));
    return 0;
}

// 0x1deec20
int Lesson2::Lesson2Event42() {
    SkipAhead();
    m_4d8 = !IsInGPS();
    Action(CB(Lesson2, Lesson2Event43), m_4d8 && !m_218);
    return 0;
}

// 0x1deed68
int Lesson2::Lesson2Event43() {
    SkipAhead();
    Say("vo_tutorial_lesson2_pl_15");
    NextAfterLine(CB(Lesson2, Lesson2Event44));
    return 0;
}

// 0x1deee90
int Lesson2::Lesson2Event44() {
    SkipAhead();
    RequireTeam(1, CB(Lesson2, OnPart3Start));
    return 0;
}

// 0x1deeed0
int Lesson2::OnPart3Start() {
    SkipAhead();
    if (m_734) StartFSSequence(m_734->GetFeetPos(), CB(Lesson2, Lesson2Event46), 1);
    return 0;
}

// 0x1deef30
int Lesson2::Lesson2Event46() {
    SkipAhead();
    Say("vo_tutorial_lesson2_pl_16");
    LockAllSoft();
    NextAfterLine(CB(Lesson2, Lesson2Event47));
    return 0;
}

// 0x1def058
int Lesson2::Lesson2Event47() {
    SkipAhead();
    game::CObjectiveManager::Get()->ActivateObjective(CalcStrCRC("zoom00"), false);
    m_4d8 = GetZCond("L2_OF_03");
    Action(CB(Lesson2, Lesson2Event48), m_4d8 && !m_218);
    return 0;
}

// 0x1def190
int Lesson2::Lesson2Event48() {
    SkipAhead();
    Say("vo_tutorial_lesson2_pl_17");
    LockAllSoft();
    game::CObjectiveManager::Get()->DeActivateAllObjectives();
    NextAfterLine(CB(Lesson2, Lesson2Event49));
    return 0;
}

// 0x1def2d8
int Lesson2::Lesson2Event49() {
    SkipAhead();
    RequireTeam(2, CB(Lesson2, Lesson2Event50));
    return 0;
}

// 0x1def318
int Lesson2::Lesson2Event50() {
    SkipAhead();
    UnlockLesson();
    m_4d8 = GetWCond(2, kBravo, 2);
    Action(CB(Lesson2, Lesson2Event51), m_4d8 && !m_218);
    return 0;
}

// 0x1def430
int Lesson2::Lesson2Event51() {
    SkipAhead();
    Say("vo_tutorial_lesson2_pl_18");
    LockAllSoft();
    NextAfterLine(CB(Lesson2, Lesson2Event52));
    return 0;
}

// 0x1def558
int Lesson2::Lesson2Event52() {
    SkipAhead();
    RequireTeam(2, CB(Lesson2, Lesson2Event53));
    return 0;
}

// 0x1def598
int Lesson2::Lesson2Event53() {
    SkipAhead();
    UnlockLesson();
    m_4d8 = GetWCond(3, kBravo, 2);
    Action(CB(Lesson2, Lesson2Event54), m_4d8 && !m_218);
    return 0;
}

// 0x1def6b0
int Lesson2::Lesson2Event54() {
    SkipAhead();
    Say("vo_tutorial_lesson2_pl_24");
    LockAllSoft();
    NextAfterLine(CB(Lesson2, Lesson2Event55));
    return 0;
}

// 0x1def7d8
int Lesson2::Lesson2Event55() {
    SkipAhead();
    RequireTeam(2, CB(Lesson2, Lesson2Event56));
    return 0;
}

// 0x1def818
int Lesson2::Lesson2Event56() {
    SkipAhead();
    UnlockLesson();
    m_4d8 = GetWCond(4, kBravo, 2);
    Action(CB(Lesson2, Lesson2Event57), m_4d8 && !m_218);
    return 0;
}

// 0x1def930
int Lesson2::Lesson2Event57() {
    SkipAhead();
    Say("vo_tutorial_lesson2_pl_28");
    LockAllSoft();
    NextAfterLine(CB(Lesson2, Lesson2Event58));
    return 0;
}

// 0x1defa58
int Lesson2::Lesson2Event58() {
    SkipAhead();
    Say("vo_tutorial_lesson2_pl_29");
    LockAllSoft();
    NextAfterLine(CB(Lesson2, Lesson2Event59));
    return 0;
}

// 0x1defb80
int Lesson2::Lesson2Event59() {
    SkipAhead();
    if (m_734) StartFSSequence(m_734->GetFeetPos(), CB(Lesson2, Lesson2Event60), 2);
    return 0;
}

// 0x1defbe0
int Lesson2::Lesson2Event60() {
    SkipAhead();
    ChangeInvincibility("L2_OF_03", false);
    UnlockLesson();
    game::CObjectiveManager::Get()->ActivateObjective(CalcStrCRC("firesector03"), false);
    m_4d8 = CreateTrigger<CDownTrigger>(m_734);
    Action(CB(Lesson2, Lesson2Event61), m_4d8 && !m_218);
    return 0;
}

// 0x1defd40
int Lesson2::Lesson2Event61() {
    SkipAhead();
    Say("vo_tutorial_lesson2_pl_46");
    game::CObjectiveManager::Get()->DeActivateAllObjectives();
    NextAfterLine(CB(Lesson2, Lesson2Event62));
    return 0;
}

// 0x1defe70
int Lesson2::Lesson2Event62() {
    SkipAhead();
    PlayCinema("I_LessonTwo_GrenadesNext", m_6ec[0]);
    LockAllSoft();
    NextAfterLine(CB(Lesson2, Lesson2Event63));
    return 0;
}

// 0x1deffa0
int Lesson2::Lesson2Event63() {
    SkipAhead();
    game::CObjectiveManager::Get()->ActivateObjective(CalcStrCRC("exit"), false);
    // L2EndButtonSet 0x1deb760
    m_670 = {kActMoveCursor, kActLeftStick, kActR2, kActSwitchTeam, kActDPadUp, kActDPadDown,
             kActDPadLeft, kActDPadRight, kActButton10, kActMoveCursorHold, kActButton11, kActR1};
    UnlockLesson();
    KillCatchMoveOrder();
    ActivateExit(2);
    game::HUDFlash(3, 4.0f);
    m_4d8 = m_1c8 && m_4c4;
    Action(CB(Lesson2, Lesson2Event64), m_4d8 && !m_218);
    return 0;
}

// 0x1df00f8
int Lesson2::Lesson2Event64() {
    SkipAhead();
    OnLessonComplete();
    return 0;
}

// 0x1e1c158
void LessonBase::ChangeInvincibility(const char* name, bool on) { SetInvincibility(FindEntityByName(name), on); }

// ---- Lesson3

// 0x1df5230. SetupTargets (0x1df3700) starts the nine instances below the floor.
bool Lesson3::Setup() {
    if (!active) return false;
    LessonBase::Setup();
    m_paths = {};
    m_paths[0] = CScriptManager::Get()->GetPath("L3_Path");
    m_744 = CreateTrigger<CBoxTrigger>(CalcStrCRC("L3_TR_Exit"));
    auto* training = game::CTrainingManager::Get();
    for (int i = 0; i < 9; ++i) {
        char name[32];
        std::snprintf(name, sizeof name, "L3_Target%d", i);
        training->AddTrainingProp(name);
        std::snprintf(name, sizeof name, "L3_Target%d_inst", i);
        m_down[size_t(i)] = CreateTrigger<CDownTrigger>(CalcStrCRC(name));
    }
    training->UpdateProps();
    ActivateCharacters(true, "L3_");
    SetupObjectives();
    auto* inventory = game::CInvenManager::Get();
    for (int item = 1; item <= 4; ++item) {
        inventory->GetTeamInven(1)->SetQuantity(item, 1000000);
        inventory->GetTeamInven(2)->SetQuantity(item, 0);
    }
    RemoveAmmo();
    // the smoke grenade's target: a GB_region circle on L3_SmokeTarget, hidden until Lesson3Event40
    m_818 = nullptr;
    if (auto* world = game::CHUDCmd::Get()->world) {
        m_818 = training->AddTrainingCircle(*world, {}, CalcStrCRC("GB_region"));
        m_818->base = {4.0f, 2.0f, 4.0f};
        m_818->rate = {1.0f, 1.01f, 1.0f};
        m_818->CalculatateContraction();
        m_818->hidden = true;
        if (const auto* l = CScriptManager::Get()->GetSpawnLocator("L3_SmokeTarget")) m_818->position = l->pos;
    }
    m_2a0 = 3;
    return true;
}

// 0x1df30c0
void Lesson3::SetupObjectives() {
    m_310.assign(32, nullptr);
    m_318.assign(32, nullptr);
    m_310[0] = "script.training1_2.L3_OBJ_Short_WPCorner";
    m_310[1] = "script.training1_2.L3_OBJ_Short_WPWall";
    m_318[0] = "script.training1_2.L3_OBJ_WPCorner";
    m_318[1] = "script.training1_2.L3_OBJ_WPWall";
    AddPathObjectives(m_paths[0], "Objective", m_4a4, m_318, m_310);
    for (int i = 0; i < 9; ++i) {
        char name[32];
        std::snprintf(name, sizeof name, "target%d", i);
        const char* desc = i < 6 ? "script.training1_2.L3_OBJ_Blank" :
                           i < 8 ? "script.training1_2.L3_OBJ_M203" : "script.training1_2.L3_OBJ_Frag";
        const char* brief = i < 4 || i == 8 ? "script.training1_2.L3_OBJ_Short_Frag" :
                                               "script.training1_2.L3_OBJ_Short_M203";
        AddTrainingObjective(i, scene::Vec3{}, name, desc, brief);
    }
    AddTrainingObjective(9, "L3_SmokeTarget", "smokeObj", "script.training1_2.L3_OBJ_Smoke",
                         "script.training1_2.L3_OBJ_Short_Smoke");
    AddTrainingObjective(10, "L3_Exit", "exit", "script.training1_2.L3_OBJ_Exit",
                         "script.training1_2.L3_OBJ_Short_Exit");
}

// 0x1df1678
void Lesson3::OnActivate(bool on) {
    LessonBase::OnActivate(on);
    m_7b4 = CreateTrigger<CBoxTrigger>(CalcStrCRC("L3_GrenadeRange"));
    PositionCamera("L3");
    SetPropsVisible(true, "L3_");
    PositionCharacters("L3");
    LockAllSoft();
    m_670 = {kActMoveCursor, kActButton10, kActR2};
    CScriptManager::Get()->LockInput(kActR1, true);
    m_31c = true;
    game::CHUDGPSManager::Get()->title = CalcStrCRC("script.generic.Lesson3_Overall");
    game::g_HACKGPSNoBravo = true;
    game::g_bHACKTrainingFillAmmo = true;
}

// 0x1df5620
void Lesson3::DoIntro() {
    HideTank();
    HideWhenDead();
    SetPlayerInvincible(true);
    game::CCinematicManager::Get()->useCommon = false;
    OnPart1Start();
}

// 0x1df5d88
int Lesson3::OnPart1Start() {
    SkipAhead();
    Say("vo_tutorial_lesson3_p01");
    LockAllSoft();
    MakeSafe(true);
    NextAfterLine(CB(Lesson3, Lesson3Event1));
    return 0;
}

// 0x1df5ec8
int Lesson3::Lesson3Event1() {
    SkipAhead();
    Say("vo_tutorial_lesson3_p02");
    NextAfterLine(CB(Lesson3, Lesson3Event2));
    return 0;
}

// 0x1df5fe8
int Lesson3::Lesson3Event2() {
    SkipAhead();
    m_670.push_back(kActButton11Repeat);
    m_39c = m_icon[0x404];
    m_39c->SetVisible(true);
    CScriptManager::Get()->LockInput(kActButton11Repeat, false);
    CScriptManager::Get()->LockInput(kActSwitchTeam, true);
    UnlockLesson();
    m_4d8 = CreateTrigger<CGrenadeCursorTrigger>() && CreateTrigger<CCurrentTeamTrigger>(1);
    Action(CB(Lesson3, Lesson3Event3), m_4d8 && !m_218);
    return 0;
}

// 0x1df62d8
int Lesson3::Lesson3Event3() {
    SkipAhead();
    Say("vo_tutorial_lesson3_p04");
    LockAllSoft();
    CScriptManager::Get()->LockInput(kActR1, true);
    NextAfterLine(CB(Lesson3, Lesson3Event4));
    return 0;
}

// 0x1df6428
int Lesson3::Lesson3Event4() {
    SkipAhead();
    m_39c = m_icon[0x430];
    DisplayIconIn(5.0f);
    m_4dc = CreateTrigger<CIssueCommandTrigger>(kActButton6, 0, false);
    m_4e0 = CreateTrigger<CTimerTrigger>(0.05f, false, true, false);
    Action(CB(Lesson3, Lesson3Event5), (m_4e0 || m_4dc) && !m_218);
    return 0;
}

// 0x1df66b8
int Lesson3::Lesson3Event5() {
    SkipAhead();
    Say("vo_tutorial_lesson3_p05");
    LockAllSoft();
    CScriptManager::Get()->LockInput(kActR1, true);
    NextAfterLine(CB(Lesson3, Lesson3Event6));
    return 0;
}

// 0x1df67f8
int Lesson3::Lesson3Event6() {
    SkipAhead();
    Say("vo_tutorial_lesson3_p06");
    LockAllSoft();
    ShowTarget(true, 0);
    CScriptManager::Get()->LockInput(kActR1, true);
    NextAfterLine(CB(Lesson3, Lesson3Event7));
    return 0;
}

// 0x1df1d70. The indicator follows the target by one second.
void Lesson3::ShowTarget(bool show, int index) {
    char name[64];
    std::snprintf(name, sizeof name, "L3_Target%d_inst", index);
    auto* training = game::CTrainingManager::Get();
    training->SetTrainingPropRaised(name, show);
    if (!show) return;
    std::snprintf(name, sizeof name, "Lesson3::ShowIndicator%d", index);
    Action({CalcStrCRC(name), [this, index]() { return ShowIndicator(index); }},
           CreateTrigger<CTimerTrigger>(1.0f, false, true, false));
}

// 0x1df2328..0x1df25b0 and 0x1df1c30
int Lesson3::ShowIndicator(int index) {
    char name[64];
    std::snprintf(name, sizeof name, "L3_Target%d_inst", index);
    if (const auto* p = game::CTrainingManager::Get()->FindTrainingProp(name))
        m_4bc[size_t(index)] = p->world->World(p->node).Translation();
    m_visible[size_t(index)] = true;
    std::snprintf(name, sizeof name, "target%d", index);
    game::CObjectiveManager::Get()->ActivateObjective(CalcStrCRC(name), false);
    return 0;
}

// 0x1df6948
int Lesson3::Lesson3Event7() {
    SkipAhead();
    m_670.push_back(kActGrenade1);
    m_39c = m_icon[0x458];
    m_39c->SetVisible(true);
    auto* sm = CScriptManager::Get();
    sm->LockInput(kActSwitchTeam, true);
    sm->LockInput(kActGrenade1, false);
    sm->LockInput(kActR1, true);
    m_4d8 = CreateTrigger<CIssueCommandTrigger>(kActGrenade1, 1, false) && CreateTrigger<CCurrentTeamTrigger>(1);
    Action(CB(Lesson3, Lesson3Event8), m_4d8 && !m_218);
    return 0;
}

// 0x1df25b0. Each target gets its own watcher, keyed by the script action name.
int Lesson3::HideWhenDead() {
    for (int i = 0; i < 9; ++i) {
        if (m_watching[size_t(i)]) continue;
        char name[48];
        std::snprintf(name, sizeof name, "Lesson3::OnHide%d", i);
        Action({ActionCRC(name), [this, i]() { return OnHide(i); }}, m_down[size_t(i)]);
        m_watching[size_t(i)] = true;
    }
    Kill("Lesson3::HideWhenDead");
    Action(CB(Lesson3, HideWhenDead), CreateTrigger<CTimerTrigger>(1.0f, false, true, false));
    return 0;
}

// 0x1df2a90..0x1df30c0
int Lesson3::OnHide(int index) {
    if (m_visible[size_t(index)]) {
        char name[32];
        std::snprintf(name, sizeof name, "target%d", index);
        game::CObjectiveManager::Get()->DeActivateObjective(CalcStrCRC(name));
        m_visible[size_t(index)] = false;
        ++m_hidden;
    }
    return 0;
}

// 0x1df14e0
int Lesson3::OnDetectShot() {
    m_lastHidden = m_hidden;
    Action(CB(Lesson3, OnDetectMiss), CreateTrigger<CTimerTrigger>(9.0f, false, true, false));
    return 0;
}

// 0x1df13d0
int Lesson3::OnDetectMiss() {
    if (m_lastHidden == m_hidden) PlayReprimandCue(1, 10.0f);
    Action(CB(Lesson3, OnDetectShot), CreateTrigger<CIssueCommandTrigger>(kActTargetFire, 0, false) ||
           CreateTrigger<CIssueCommandTrigger>(kActGrenade1, 0, false));
    return 0;
}

// 0x1df6be0
int Lesson3::Lesson3Event8() {
    SkipAhead();
    UnlockLesson();
    OnDetectShot();
    Action(CB(Lesson3, Lesson3Event9), m_down[0] && !m_218);
    return 0;
}

// 0x1df6d90
int Lesson3::Lesson3Event9() {
    SkipAhead();
    Say("vo_tutorial_lesson3_p09");
    LockAllSoft();
    HideWhenDead();
    NextAfterLine(CB(Lesson3, Lesson3Event10));
    return 0;
}

// 0x1df6ec0
int Lesson3::Lesson3Event10() {
    SkipAhead();
    m_39c = m_icon[0x404];
    DisplayIconIn(m_398);
    auto* sm = CScriptManager::Get();
    sm->LockInput(kActButton11Repeat, false);
    sm->LockInput(kActSwitchTeam, true);
    UnlockLesson();
    for (int i : {1, 2, 3}) ShowTarget(true, i);
    sm->LockInput(kActR1, true);
    Action(CB(Lesson3, Lesson3Event11), CreateTrigger<CGrenadeCursorTrigger>() && !m_218);
    return 0;
}

// 0x1df7130
int Lesson3::Lesson3Event11() {
    SkipAhead();
    m_39c = m_icon[0x458];
    DisplayIconIn(m_398);
    auto* sm = CScriptManager::Get();
    sm->LockInput(kActGrenade1, false);
    sm->LockInput(kActSwitchTeam, true);
    UnlockLesson();
    sm->LockInput(kActR1, true);
    Action(CB(Lesson3, Lesson3Event12), CreateTrigger<CIssueCommandTrigger>(kActGrenade1, 0, false) && !m_218);
    return 0;
}

// 0x1df7380
int Lesson3::Lesson3Event12() {
    SkipAhead();
    UnlockLesson();
    m_4d8 = m_down[1] || m_down[2] || m_down[3];
    Action(CB(Lesson3, Lesson3Event13), m_4d8 && !m_218);
    return 0;
}

// 0x1df74d8
int Lesson3::Lesson3Event13() {
    SkipAhead();
    PlayCinema("I_LessonThree_FragAgain", m_6ec[0]);
    LockAllSoft();
    NextAfterLine(CB(Lesson3, Lesson3Event14));
    return 0;
}

// 0x1df7608
int Lesson3::Lesson3Event14() {
    SkipAhead();
    UnlockLesson();
    m_4d8 = m_down[1] && m_down[2] && m_down[3];
    Action(CB(Lesson3, Lesson3Event15), m_4d8 && !m_218);
    return 0;
}

// 0x1df7760
int Lesson3::Lesson3Event15() {
    SkipAhead();
    Say("vo_tutorial_lesson3_p11");
    LockAllSoft();
    HideWhenDead();
    NextAfterLine(CB(Lesson3, OnPart2Start));
    return 0;
}

// 0x1df7890
int Lesson3::OnPart2Start() {
    SkipAhead();
    Say("vo_tutorial_lesson3_p12");
    LockAllSoft();
    m_670 = {kActMoveCursor, kActButton10, kActR2, kActTargetFire};
    MakeSafe(true);
    NextAfterLine(CB(Lesson3, Lesson3Event17));
    return 0;
}

// 0x1df79d0
int Lesson3::Lesson3Event17() {
    SkipAhead();
    auto* sm = CScriptManager::Get();
    m_670.push_back(kActButton11Repeat);
    m_39c = m_icon[0x404];
    DisplayIconIn(m_398);
    sm->LockInput(kActButton11Repeat, false);
    sm->LockInput(kActSwitchTeam, true);
    UnlockLesson();
    Action(CB(Lesson3, Lesson3Event18), CreateTrigger<CGrenadeCursorTrigger>() && !m_218);
    return 0;
}

// 0x1df7bf8
int Lesson3::Lesson3Event18() {
    SkipAhead();
    auto* sm = CScriptManager::Get();
    Say("vo_tutorial_lesson3_p13");
    LockAllSoft();
    for (int a : {kActButton11Repeat, kActButton10, kActR1}) sm->LockInput(a, true);
    NextAfterLine(CB(Lesson3, Lesson3Event19));
    return 0;
}

// 0x1df7d88
int Lesson3::Lesson3Event19() {
    SkipAhead();
    auto* sm = CScriptManager::Get();
    m_670.push_back(kActDPadDown);
    m_39c = m_icon[0x440];
    sm->LockInput(kActDPadDown, false);
    m_39c->SetVisible(true);
    sm->LockInput(kActSwitchTeam, true);
    UnlockLesson();
    for (int a : {kActGrenade1, kActTargetFire, kActButton11Repeat, kActButton10, kActR2, kActR1}) sm->LockInput(a, true);
    m_4d8 = CreateTrigger<CIssueCommandTrigger>(kActDPadDown, 1, false) && CreateTrigger<CCurrentTeamTrigger>(1);
    Action(CB(Lesson3, Lesson3Event20), m_4d8 && !m_218);
    return 0;
}

// 0x1df8110
int Lesson3::Lesson3Event20() {
    SkipAhead();
    auto* sm = CScriptManager::Get();
    Say("vo_tutorial_lesson3_p14");
    LockAllSoft();
    for (int a : {kActDPadDown, kActButton11Repeat, kActButton10, kActR2, kActR1}) sm->LockInput(a, true);
    NextAfterLine(CB(Lesson3, Lesson3Event21));
    return 0;
}

// 0x1df82c8
int Lesson3::Lesson3Event21() {
    SkipAhead();
    auto* sm = CScriptManager::Get();
    ShowTarget(true, 4);
    Say("vo_tutorial_lesson3_p15");
    for (int a : {kActR2, kActR1}) sm->LockInput(a, true);
    NextAfterLine(CB(Lesson3, Lesson3Event22));
    return 0;
}

// 0x1df8428
int Lesson3::Lesson3Event22() {
    SkipAhead();
    auto* sm = CScriptManager::Get();
    m_670.push_back(kActTargetFire);
    m_39c = m_icon[0x460];
    DisplayIconIn(m_398);
    sm->LockInput(kActTargetFire, false);
    sm->LockInput(kActSwitchTeam, true);
    UnlockLesson();
    for (int a : {kActButton11Repeat, kActButton10, kActR2, kActR1}) sm->LockInput(a, true);
    Action(CB(Lesson3, Lesson3Event23), CreateTrigger<CIssueCommandTrigger>(kActTargetFire, 0, false) && !m_218);
    return 0;
}

// 0x1df86c0
int Lesson3::Lesson3Event23() {
    SkipAhead();
    UnlockLesson();
    Action(CB(Lesson3, Lesson3Event24), m_down[4] && !m_218);
    return 0;
}

// 0x1df8868
int Lesson3::Lesson3Event24() {
    SkipAhead();
    PlayCinema("I_LessonThree_Whooie", m_6ec[0]);
    LockAllSoft();
    NextAfterLine(CB(Lesson3, Lesson3Event25));
    return 0;
}

// 0x1df8998
int Lesson3::Lesson3Event25() {
    SkipAhead();
    Say("vo_tutorial_lesson3_p17");
    LockAllSoft();
    HideWhenDead();
    NextAfterLine(CB(Lesson3, Lesson3Event26));
    return 0;
}

// 0x1df8ac8
int Lesson3::Lesson3Event26() {
    SkipAhead();
    PlayCinema("I_LessonThree_AskTwice", m_6ec[0]);
    LockAllSoft();
    NextAfterLine(CB(Lesson3, Lesson3Event27));
    return 0;
}

// 0x1df8bf8
int Lesson3::Lesson3Event27() {
    SkipAhead();
    Say("vo_tutorial_lesson3_p18");
    LockAllSoft();
    NextAfterLine(CB(Lesson3, Lesson3Event28));
    return 0;
}

// 0x1df8d20
int Lesson3::Lesson3Event28() {
    SkipAhead();
    auto* sm = CScriptManager::Get();
    ShowTarget(true, 5);
    ShowTarget(true, 6);
    sm->LockInput(kActR1, true);
    M203ExpectTarget();
    Action(CB(Lesson3, M203ExpectFire), CreateTrigger<CFireSectorCursorTrigger>());
    return 0;
}

// 0x1df58d8
int Lesson3::M203ExpectTarget() {
    auto* sm = CScriptManager::Get();
    M203Cleanup();
    m_icon[0x404]->SetVisible(true);
    sm->LockInput(kActButton11Repeat, false);
    Action(CB(Lesson3, M203ExpectDown), CreateTrigger<CGrenadeCursorTrigger>());
    return 0;
}

// 0x1df59a8
int Lesson3::M203ExpectDown() {
    auto* sm = CScriptManager::Get();
    M203Cleanup();
    m_icon[0x440]->SetVisible(true);
    sm->LockInput(kActDPadDown, false);
    Action(CB(Lesson3, M203ExpectFire), CreateTrigger<CFireSectorCursorTrigger>());
    Action(CB(Lesson3, M203ExpectTarget), !CreateTrigger<CGrenadeCursorTrigger>());
    return 0;
}

// 0x1df5ae8
int Lesson3::M203ExpectFire() {
    auto* sm = CScriptManager::Get();
    M203Cleanup();
    m_icon[0x460]->SetVisible(true);
    LockAllSoft();
    sm->LockInput(kActR1, true);
    sm->LockInput(kActTargetFire, false);
    Action(CB(Lesson3, M203Complete), CreateTrigger<CIssueCommandTrigger>(kActTargetFire, 0, false));
    return 0;
}

// 0x1df5be0
int Lesson3::M203Complete() {
    auto* sm = CScriptManager::Get();
    M203Cleanup();
    for (int a : {kActR2, kActButton10, kActDPadLeft, kActDPadRight}) sm->LockInput(a, false);
    UnlockLesson();
    Action(CB(Lesson3, Lesson3Event29), m_348);
    return 0;
}

// 0x1df5cb0
int Lesson3::M203Cleanup() {
    auto* sm = CScriptManager::Get();
    Kill("Lesson3::M203ExpectTarget");
    Kill("Lesson3::M203ExpectFire");
    Kill("Lesson3::M203Complete");
    Kill("Lesson3::M203ExpectDown");
    HideAllIcons();
    for (int a : {kActR2, kActButton10, kActDPadLeft, kActDPadRight}) sm->LockInput(a, true);
    return 0;
}

// 0x1df8d78
int Lesson3::Lesson3Event29() {
    SkipAhead();
    UnlockLesson();
    m_4d8 = m_down[5] || m_down[6];
    Action(CB(Lesson3, Lesson3Event30), m_4d8 && !m_218);
    return 0;
}

// 0x1df8e88
int Lesson3::Lesson3Event30() {
    SkipAhead();
    Say("vo_tutorial_lesson3_p19");
    LockAllSoft();
    NextAfterLine(CB(Lesson3, Lesson3Event31));
    return 0;
}

// 0x1df8fb0
int Lesson3::Lesson3Event31() {
    SkipAhead();
    UnlockLesson();
    m_4d8 = m_down[5] && m_down[6];
    Action(CB(Lesson3, Lesson3Event32), m_4d8 && !m_218);
    return 0;
}

// 0x1df90c0
int Lesson3::Lesson3Event32() {
    SkipAhead();
    Say("vo_tutorial_lesson3_p21");
    LockAllSoft();
    HideWhenDead();
    Kill("Lesson3::OnDetectShot");
    Kill("Lesson3::OnDetectMiss");
    NextAfterLine(CB(Lesson3, OnPart3Start));
    return 0;
}

// 0x1df91f8
int Lesson3::OnPart3Start() {
    SkipAhead();
    Say("vo_tutorial_lesson3_p22");
    LockAllSoft();
    m_670 = {kActMoveCursor, kActButton10, kActR2, kActGrenade2, kActLeftStick};
    MakeSafe(true);
    NextAfterLine(CB(Lesson3, Lesson3Event34));
    return 0;
}

// 0x1df9338
int Lesson3::Lesson3Event34() {
    SkipAhead();
    game::HUDFlash(3, 5.0f);
    UnlockLesson();
    m_4d8 = GetWCond(0, kAlpha, 2);
    Action(CB(Lesson3, Lesson3Event35), m_4d8 && !m_218);
    return 0;
}

// 0x1df9460
int Lesson3::Lesson3Event35() {
    SkipAhead();
    Say("vo_tutorial_lesson3_p25");
    LockAllSoft();
    NextAfterLine(CB(Lesson3, Lesson3Event36));
    return 0;
}

// 0x1df9588
int Lesson3::Lesson3Event36() {
    SkipAhead();
    auto* sm = CScriptManager::Get();
    m_670.push_back(kActButton11Repeat);
    m_39c = m_icon[0x404];
    DisplayIconIn(m_398);
    sm->LockInput(kActButton11Repeat, false);
    sm->LockInput(kActSwitchTeam, true);
    UnlockLesson();
    Action(CB(Lesson3, Lesson3Event37), CreateTrigger<CGrenadeCursorTrigger>() && !m_218);
    return 0;
}

// 0x1df97b0
int Lesson3::Lesson3Event37() {
    SkipAhead();
    auto* sm = CScriptManager::Get();
    Say("vo_tutorial_lesson3_p26");
    LockAllSoft();
    sm->LockInput(kActR1, true);
    NextAfterLine(CB(Lesson3, Lesson3Event38));
    return 0;
}

// 0x1df98f0
int Lesson3::Lesson3Event38() {
    SkipAhead();
    auto* sm = CScriptManager::Get();
    m_670.push_back(kActDPadRight);
    m_39c = m_icon[0x444];
    sm->LockInput(kActDPadRight, false);
    sm->LockInput(kActSwitchTeam, true);
    m_39c->SetVisible(true);
    sm->LockInput(kActR1, true);
    m_4d8 = CreateTrigger<CIssueCommandTrigger>(kActDPadRight, 1, false) && CreateTrigger<CCurrentTeamTrigger>(1);
    Action(CB(Lesson3, Lesson3Event39), m_4d8 && !m_218);
    return 0;
}

// 0x1df9c10
int Lesson3::Lesson3Event39() {
    SkipAhead();
    auto* sm = CScriptManager::Get();
    Say("vo_tutorial_lesson3_p27");
    LockAllSoft();
    for (int a : {kActDPadRight, kActR1}) sm->LockInput(a, true);
    NextAfterLine(CB(Lesson3, Lesson3Event40));
    return 0;
}

// 0x1df9d78
int Lesson3::Lesson3Event40() {
    SkipAhead();
    auto* sm = CScriptManager::Get();
    Say("vo_tutorial_lesson3_p28");
    if (m_818) m_818->hidden = false;
    game::CObjectiveManager::Get()->ActivateObjective(CalcStrCRC("smokeObj"), false);
    sm->LockInput(kActR1, true);
    NextAfterLine(CB(Lesson3, Lesson3Event41));
    return 0;
}

// 0x1df9f00
int Lesson3::Lesson3Event41() {
    SkipAhead();
    UnlockLesson();
    m_4d8 = CreateTrigger<CIssueCommandTrigger>(kActGrenade2, 0, false) && CreateTrigger<CAIGrenadeThrownTrigger>(2);
    Action(CB(Lesson3, Lesson3Event42), m_4d8 && !m_218);
    return 0;
}

// 0x1dfa008
int Lesson3::Lesson3Event42() {
    SkipAhead();
    Say("vo_tutorial_lesson3_p30");
    LockAllSoft();
    if (m_818) m_818->hidden = true;
    game::CObjectiveManager::Get()->DeActivateObjective(CalcStrCRC("smokeObj"));
    NextAfterLine(CB(Lesson3, Lesson3Event43));
    return 0;
}

// 0x1dfa188
int Lesson3::Lesson3Event43() {
    SkipAhead();
    m_4dc = CreateTrigger<CIssueCommandTrigger>(kActButton6, 0, false);
    m_4e0 = CreateTrigger<CTimerTrigger>(5.0f, false, true, false);
    m_4d8 = m_4dc || m_4e0;
    Action(CB(Lesson3, Lesson3Event44), m_4d8 && !m_218);
    return 0;
}

// 0x1dfa3f8
int Lesson3::Lesson3Event44() {
    SkipAhead();
    PlayCinema("I_LessonThree_SmokeNotDone1", m_6ec[0]);
    LockAllSoft();
    NextAfterLine(CB(Lesson3, Lesson3Event45));
    return 0;
}

// 0x1dfa528
int Lesson3::Lesson3Event45() {
    SkipAhead();
    m_4dc = CreateTrigger<CIssueCommandTrigger>(kActButton6, 0, false);
    m_4e0 = CreateTrigger<CTimerTrigger>(4.0f, false, true, false);
    m_4d8 = m_4dc || m_4e0;
    Action(CB(Lesson3, Lesson3Event46), m_4d8 && !m_218);
    return 0;
}

// 0x1dfa798
int Lesson3::Lesson3Event46() {
    SkipAhead();
    PlayCinema("I_LessonThree_SmokeNotDone2", m_6ec[0]);
    LockAllSoft();
    NextAfterLine(CB(Lesson3, Lesson3Event47));
    return 0;
}

// 0x1dfa8c8
int Lesson3::Lesson3Event47() {
    SkipAhead();
    m_4dc = CreateTrigger<CIssueCommandTrigger>(kActButton6, 0, false);
    m_4e0 = CreateTrigger<CTimerTrigger>(4.0f, false, true, false);
    m_4d8 = m_4dc || m_4e0;
    Action(CB(Lesson3, Lesson3Event48), m_4d8 && !m_218);
    return 0;
}

// 0x1dfab38
int Lesson3::Lesson3Event48() {
    SkipAhead();
    UnlockLesson();
    PlayCinema("I_LessonThree_SmokeDone", m_6ec[0]);
    m_4d8 = GetWCond(1, kAlpha, 0);
    Action(CB(Lesson3, Lesson3Event49), m_4d8 && !m_218);
    return 0;
}

// 0x1dfac68
int Lesson3::Lesson3Event49() {
    SkipAhead();
    NextAfterLine(CB(Lesson3, Lesson3Event50));
    return 0;
}

// 0x1dfad78
int Lesson3::Lesson3Event50() {
    SkipAhead();
    Say("vo_tutorial_lesson3_p34");
    LockAllSoft();
    ShowTarget(true, 7);
    m_670 = {kActMoveCursor, kActButton10, kActR2, kActTargetFire, kActLeftStick, kActButton11Repeat};
    NextAfterLine(CB(Lesson3, Lesson3Event51));
    return 0;
}

// 0x1dfaeb8
int Lesson3::Lesson3Event51() {
    SkipAhead();
    UnlockLesson();
    Action(CB(Lesson3, Lesson3Event52), m_down[7] && !m_218);
    return 0;
}

// 0x1dfafd8
int Lesson3::Lesson3Event52() {
    SkipAhead();
    Say("vo_tutorial_lesson3_p36");
    LockAllSoft();
    ShowTarget(true, 8);
    HideWhenDead();
    NextAfterLine(CB(Lesson3, Lesson3Event53));
    return 0;
}

// 0x1dfb118
int Lesson3::Lesson3Event53() {
    SkipAhead();
    Say("vo_tutorial_lesson3_p37");
    NextAfterLine(CB(Lesson3, Lesson3Event54));
    return 0;
}

// 0x1dfb238
int Lesson3::Lesson3Event54() {
    SkipAhead();
    m_670 = {kActMoveCursor, kActButton10, kActR2, kActGrenade1, kActLeftStick, kActButton11Repeat};
    UnlockLesson();
    Action(CB(Lesson3, Lesson3Event55), m_down[8] && !m_218);
    return 0;
}

// 0x1dfb360
int Lesson3::Lesson3Event55() {
    SkipAhead();
    Say("vo_tutorial_lesson3_p39");
    LockAllSoft();
    HideWhenDead();
    NextAfterLine(CB(Lesson3, Lesson3Event56));
    return 0;
}

// 0x1dfb490
int Lesson3::Lesson3Event56() {
    SkipAhead();
    Say("vo_tutorial_lesson3_p40");
    NextAfterLine(CB(Lesson3, Lesson3Event57));
    return 0;
}

// 0x1dfb5b0
int Lesson3::Lesson3Event57() {
    SkipAhead();
    UnlockLesson();
    game::CObjectiveManager::Get()->ActivateObjective(CalcStrCRC("exit"), false);
    // L3EndButtonSet replaces the range locks before enabling the exit.
    auto* sm = CScriptManager::Get();
    Kill("LessonBase::OnUnlockUnusedDPad");
    Kill("LessonBase::OnLockUnusedDPad");
    for (int a : {kActDPadUp, kActDPadDown, kActDPadLeft, kActDPadRight}) sm->LockInput(a, true);
    m_670 = {kActMoveCursor, kActR2, kActLeftStick, kActButton10, kActMoveCursorHold,
             kActGrenade1, kActButton11Repeat, kActTargetFire, kActGrenade2};
    UnlockLesson();
    KillCatchMoveOrder();
    sm->LockInput(kActDPadLeft, false);
    ActivateExit(3);
    m_4d8 = m_1c8 && m_744;
    Action(CB(Lesson3, Lesson3Event58), m_4d8 && !m_218);
    return 0;
}

// 0x1dfb700
int Lesson3::Lesson3Event58() {
    SkipAhead();
    OnLessonComplete();
    return 0;
}

// ---- Lesson4

// 0x1dfff00
bool Lesson4::Setup() {
    if (!active) return false;
    LessonBase::Setup();
    m_2a0 = 4;
    m_paths = {};
    auto* sm = CScriptManager::Get();
    m_paths[1] = sm->GetPath("L4_Alpha");
    m_paths[2] = sm->GetPath("L4_Bravo");
    SetupObjectives();
    return true;
}

// 0x1dfd5c8
void Lesson4::OnActivate(bool on) {
    LessonBase::OnActivate(on);
    PositionCamera("L4");
    SetPropsVisible(true, "L4_");
    PositionCharacters("L4");
    Action(CB(Lesson4, OnL4OF02Dead), CreateTrigger<CDownTrigger>(FindEntityByName("L4_OF_02")));
    Action(CB(Lesson4, ActivateSecondOF), CreateTrigger<CBoxTrigger>(CalcStrCRC("L4_Activate_OpFor")));
    LockAllSoft();
    m_670 = {kActDPadUp, kActDPadDown, kActDPadLeft, kActDPadRight, kActMoveCursor, kActTargetPress,
             kActButton10, kActButton11Repeat, kActL2, kActButton6, kActLeftStick, kActR1, kActLeftStickCursor};
    for (int team : {1, 2}) {
        auto* inv = game::CInvenManager::Get()->GetTeamInven(team);
        inv->SetQuantity(0, team == 1 ? 1000000 : 10000000);
        for (int item = 1; item <= 4; ++item) inv->SetQuantity(item, 0);
    }
    game::CHUDGPSManager::Get()->title = CalcStrCRC("script.generic.Lesson4_Overall");
    game::g_HACKGPSNoBravo = false;
}

// 0x1dff880
void Lesson4::SetupObjectives() {
    m_310.assign(32, nullptr);
    m_318.assign(32, nullptr);
    m_310[0] = "script.training1_3.L4_OBJ_Short_BoundCorner";
    m_318[0] = "script.training1_3.L4_OBJ_BoundCorner";
    m_310[1] = "script.training1_3.L4_OBJ_Short_WP2x2";
    m_318[1] = "script.training1_3.L4_OBJ_WP2x2";
    m_310[2] = "script.training1_3.L4_OBJ_Short_WPCorner";
    m_318[2] = "script.training1_3.L4_OBJ_WPCorner";
    m_310[3] = "script.training1_3.L4_OBJ_Short_WPWall";
    m_318[3] = "script.training1_3.L4_OBJ_WPWall";
    m_310[4] = "script.training1_3.L4_OBJ_Short_WP2x2";
    m_318[4] = "script.training1_3.L4_OBJ_WP2x2";
    m_310[5] = "script.training1_3.L4_OBJ_Short_WPTForm";
    m_318[5] = "script.training1_3.L4_OBJ_WPTForm";
    m_310[6] = "script.training1_3.L4_OBJ_Short_WPTForm";
    m_318[6] = "script.training1_3.L4_OBJ_WPTForm";
    AddPathObjectives(m_paths[1], "ObjectiveA", m_4ac, m_318, m_310);
    m_310[0] = "script.training1_3.L4_OBJ_Short_BoundWall";
    m_318[0] = "script.training1_3.L4_OBJ_BoundWall";
    m_310[1] = "script.training1_3.L4_OBJ_Short_BoundWall";
    m_318[1] = "script.training1_3.L4_OBJ_BoundWall";
    m_310[2] = "script.training1_3.L4_OBJ_Short_RushMove";
    m_318[2] = "script.training1_3.L4_OBJ_RushMove";
    m_310[3] = "script.training1_3.L4_OBJ_Short_RushMove";
    m_318[3] = "script.training1_3.L4_OBJ_RushMove";
    AddPathObjectives(m_paths[2], "ObjectiveB", m_4b4, m_318, m_310);
    AddTrainingObjective(0, "L4_Exit", "exit", "script.training1_3.L4_OBJ_Exit", "script.training1_3.L4_OBJ_Short_Exit");
    AddTrainingObjective(1, "L4_FireSector", "fsObj0", "script.training1_3.L4_OBJ_FireSector",
                         "script.training1_3.L4_OBJ_Short_FireSector");
    AddTrainingObjective(1, "L4_FireSector", "fsObj1", "script.training1_3.L4_OBJ_FireSectorEast",
                         "script.training1_3.L4_OBJ_Short_FireSectorEast");
    AddTrainingObjective(2, "L4_Suppress", "suppress", "script.training1_3.L4_OBJ_Suppress",
                         "script.training1_3.L4_OBJ_Short_Suppress");
}

// 0x1e002c0
void Lesson4::DoIntro() {
    game::CCinematicManager::Get()->useCommon = false;
    HideTank();
    SetPlayerInvincible(true);
    OnPart1Start();
}

// 0x1e02890
int Lesson4::OnPart1Start() {
    SkipAhead();
    Say("vo_tutorial_lesson4_pl_0");
    LockAllSoft();
    MakeSafe(true);
    NextAfterLine(CB(Lesson4, Lesson4Event1));
    return 0;
}

// 0x1e029c8
int Lesson4::Lesson4Event1() {
    SkipAhead();
    Say("vo_tutorial_lesson4_pl_1");
    NextAfterLine(CB(Lesson4, Lesson4Event2));
    return 0;
}

// 0x1e02ae8
int Lesson4::Lesson4Event2() {
    SkipAhead();
    PlayCinema("I_LessonFour_EnemiesUnknown", m_6ec[0]);
    LockAllSoft();
    NextAfterLine(CB(Lesson4, Lesson4Event3));
    return 0;
}

// 0x1e02c18
int Lesson4::Lesson4Event3() {
    SkipAhead();
    Say("vo_tutorial_lesson4_pl_1a");
    LockAllSoft();
    NextAfterLine(CB(Lesson4, Lesson4Event4));
    return 0;
}

// 0x1e02d40
int Lesson4::Lesson4Event4() {
    SkipAhead();
    Say("vo_tutorial_lesson4_pl_2");
    NextAfterLine(CB(Lesson4, Lesson4Event5));
    return 0;
}

// 0x1e02e60
int Lesson4::Lesson4Event5() {
    SkipAhead();
    UnlockLesson();
    StartBoundSequence(0, 1, CB(Lesson4, Lesson4Event6));
    return 0;
}

// 0x1dfe4a8, OnExpectCursorAtW 0x1dfe5d8 and CursorCondCRC 0x1dfe028
void Lesson4::StartBoundSequence(int waypoint, int team, ScriptCallback next) {
    boundWaypoint = waypoint;
    boundTeam = team;
    boundNext = next;
    auto* sm = CScriptManager::Get();
    for (int a : {kActR1, kActButton11, kActSwitchTeam}) sm->LockInput(a, true);
    ShowObjective(waypoint, team == 1 ? "ObjectiveA" : "ObjectiveB");
    auto* path = m_paths[size_t(team)];
    if (path && path->GetLocator(waypoint) && game::CHUDCmd::Get()->world) {
        auto& cursor = game::CTrainingManager::Get()->Cursor();
        cursor.MarkFormation(*game::CHUDCmd::Get()->world, path->GetLocator(waypoint)->pos, false);
    }
    boundCursor = CursorCond(path ? path->GetLocator(waypoint) : nullptr, 1.0f) &&
                  CreateTrigger<CCurrentTeamTrigger>(team);
    Action(CB(Lesson4, OnCursorNotInPlace), !boundCursor);
    Action(CB(Lesson4, OnExpectBoundButton), boundCursor);
}

// 0x1e00ac8
int Lesson4::OnCursorNotInPlace() {
    Kill("Lesson4::OnCursorInPlace");
    Action(CB(Lesson4, OnCursorInPlace), boundCursor);
    Kill("Lesson4::OnTriedToBoundElsewhere");
    Action(CB(Lesson4, OnTriedToBoundElsewhere),
           CreateTrigger<CIssueCommandTrigger>(kActMoveCursorRepeat, 0, true) &&
           CreateTrigger<CCurrentTeamTrigger>(boundTeam));
    game::CTrainingManager::Get()->Cursor().SetActive(false);
    CScriptManager::Get()->LockInput(kActMoveCursorRepeat, true);
    CScriptManager::Get()->LockInput(kActTargetPress, true);
    return 0;
}

// 0x1e008c8
int Lesson4::OnCursorInPlace() {
    Kill("Lesson4::OnTriedToBoundElsewhere");
    game::CTrainingManager::Get()->Cursor().SetActive(true);
    CScriptManager::Get()->LockInput(kActMoveCursorRepeat, false);
    Action(CB(Lesson4, OnCursorNotInPlace), !boundCursor);
    return 0;
}

// 0x1e00df0
int Lesson4::OnTriedToBoundElsewhere() {
    PlayReprimandCue(4, 10.0f);
    CScriptManager::Get()->lockedTried = 0;
    Action(CB(Lesson4, OnTriedToBoundElsewhere),
           CreateTrigger<CIssueCommandTrigger>(kActMoveCursorRepeat, 0, true) &&
           CreateTrigger<CCurrentTeamTrigger>(boundTeam));
    return 0;
}

// 0x1dfe860
int Lesson4::OnExpectBoundButton() {
    auto* sm = CScriptManager::Get();
    sm->LockInput(kActButton10, true);
    sm->LockInput(kActMoveCursorRepeat, false);
    m_icon[0x3fc]->SetVisible(true);
    Action(CB(Lesson4, OnExpectBoundFacing), CreateTrigger<CFireSectorCursorTrigger>());
    return 0;
}

// 0x1dfea38
int Lesson4::OnExpectBoundFacing() {
    Kill("Lesson4::OnCursorNotInPlace");
    Kill("Lesson4::OnTriedToBoundElsewhere");
    HideAllIcons();
    m_icon[0x454]->SetVisible(true);
    CScriptManager::Get()->LockInput(kActMoveCursor, true);
    CScriptManager::Get()->LockInput(kActButton11, true);
    CScriptManager::Get()->LockInput(kActTargetPress, true);
    // +0x7ca selects the fixed scene marker at Bravo's second stop.
    const auto* mark = boundTeam == 2 && boundWaypoint == 1
        ? CScriptManager::Get()->GetSpawnLocator("L4_BravoFireSector") : nullptr;
    Action(CB(Lesson4, OnExpectActionButton),
           CreateTrigger<CFireSectorTargetTrigger>(mark ? mark->pos : m_6ac, mark ? 0.99f : m_37c));
    return 0;
}

// 0x1dff040
int Lesson4::OnExpectActionButton() {
    HideAllIcons();
    Action(CB(Lesson4, OnExpectBoundWaypoint), CreateTrigger<CBoundingTrigger>(boundTeam));
    m_icon[0x408]->SetVisible(true);
    CScriptManager::Get()->LockInput(kActTargetPress, false);
    return 0;
}

// 0x1e02eb8
int Lesson4::Lesson4Event6() {
    SkipAhead();
    Say("vo_tutorial_lesson4_pl_3");
    LockAllSoft();
    NextAfterLine(CB(Lesson4, Lesson4Event7));
    return 0;
}

// 0x1dff458
int Lesson4::OnExpectBoundWaypoint() {
    HideAllIcons();
    auto* sm = CScriptManager::Get();
    sm->LockInput(kActButton11, true);
    sm->LockInput(kActTargetPress, true);
    const auto* path = m_paths[size_t(boundTeam)];
    const auto* loc = path ? path->GetLocator(boundWaypoint) : nullptr;
    if (!loc) return 0;
    // AllAtWaypoint 0x1dfe150: a bound ends without MAIMoveActionDone, so the men's places tell
    auto done = CreateTrigger<CAIMoveFormationDoneTrigger>(boundTeam == 1 ? kAlpha : kBravo,
                                                          loc->pos + scene::Vec3{0, 2, 0}, 4.0f);
    Action(CB(Lesson4, OnAllAtWaypoint), done);
    Action(CB(Lesson4, OnExpectStopMoving), done);
    return 0;
}

int Lesson4::OnAllAtWaypoint() {
    game::CObjectiveManager::Get()->DeActivateAllObjectives();
    game::CTrainingManager::Get()->Cursor().SetVisible(false);
    return 0;
}

int Lesson4::OnExpectStopMoving() {
    Action(CB(Lesson4, OnBoundCondMet), CreateTrigger<CTimerTrigger>(0.1f, false, true, false));
    return 0;
}

int Lesson4::OnBoundCondMet() {
    game::CObjectiveManager::Get()->DeActivateAllObjectives();
    HideAllIcons();
    game::CTrainingManager::Get()->Cursor().SetVisible(false);
    auto* sm = CScriptManager::Get();
    for (int a : {kActTargetPress, kActButton10, kActR1}) sm->LockInput(a, false);
    sm->LockInput(kActButton11, true);
    UnlockLesson();
    Action(boundNext, m_348);
    return 0;
}

// 0x01e02fe0
int Lesson4::Lesson4Event7() {
    SkipAhead();
    if (const auto* mark = CScriptManager::Get()->GetSpawnLocator("L4_FireSector"))
        StartFSSequence(mark->pos, CB(Lesson4, Lesson4Event8), 1);
    game::CObjectiveManager::Get()->ActivateObjective(CalcStrCRC("fsObj0"), false);
    return 0;
}

// 0x01e03098
int Lesson4::Lesson4Event8() {
    game::CObjectiveManager::Get()->DeActivateAllObjectives();
    SkipAhead();
    PlayCinema("I_LessonFour_AlphaReady", m_6ec[0]);
    LockAllSoft();
    NextAfterLine(CB(Lesson4, Lesson4Event9));
    return 0;
}

// 0x01e031d8
int Lesson4::Lesson4Event9() {
    SkipAhead();
    Say("vo_tutorial_lesson4_pl_4");
    LockAllSoft();
    NextAfterLine(CB(Lesson4, Lesson4Event10));
    return 0;
}

// 0x01e03300
int Lesson4::Lesson4Event10() {
    SkipAhead();
    RequireTeam(2, CB(Lesson4, Lesson4Event11));
    UnlockLesson();
    return 0;
}

// 0x01e03348
int Lesson4::Lesson4Event11() {
    SkipAhead();
    Say("vo_tutorial_lesson4_pl_5");
    LockAllSoft();
    NextAfterLine(CB(Lesson4, Lesson4Event12));
    return 0;
}

// 0x01e03470
int Lesson4::Lesson4Event12() {
    SkipAhead();
    UnlockLesson();
    StartBoundSequence(0, 2, CB(Lesson4, Lesson4Event13));
    return 0;
}

// 0x01e034c8
int Lesson4::Lesson4Event13() {
    SkipAhead();
    PlayCinema("I_LessonFour_BravoReady", m_6fc[0]);
    LockAllSoft();
    NextAfterLine(CB(Lesson4, Lesson4Event14));
    return 0;
}

// 0x01e035f8
int Lesson4::Lesson4Event14() {
    SkipAhead();
    Say("vo_tutorial_lesson4_pl_6");
    LockAllSoft();
    ShowObjective(1, "ObjectiveB");
    if (m_paths[2] && m_paths[2]->GetLocator(1) && game::CHUDCmd::Get()->world)
        game::CTrainingManager::Get()->Cursor().MarkFormation(*game::CHUDCmd::Get()->world,
                                                            m_paths[2]->GetLocator(1)->pos, false);
    NextAfterLine(CB(Lesson4, Lesson4Event15));
    return 0;
}

// 0x01e03738
int Lesson4::Lesson4Event15() {
    SkipAhead();
    UnlockLesson();
    StartBoundSequence(1, 2, CB(Lesson4, Lesson4Event16));
    return 0;
}

// 0x01e03790
int Lesson4::Lesson4Event16() {
    SkipAhead();
    // KillFirstTwo 0x1e02758 calls CHumanScript::Kill for both actors.
    // SetDamageState uses the tagged animation path during training.
    for (auto* actor : {FindEntityByName("L4_OF_00"), FindEntityByName("L4_OF_01")})
        if (actor && actor->human && !actor->IsDeadOrKnockedOut()) actor->QueueTrainingDamageState(6);
    Say("vo_tutorial_lesson4_pl_7");
    LockAllSoft();
    NextAfterLine(CB(Lesson4, OnPart2Start));
    return 0;
}

// 0x1dfd0c0
int Lesson4::OnL4OF02Dead() {
    Action(CB(Lesson4, OnL4OF02DonePausing), CreateTrigger<CTimerTrigger>(5.0f, false, true, false));
    return 0;
}

// 0x1dfd178
int Lesson4::OnL4OF02DonePausing() {
    auto* actor = FindEntityByName("L4_OF_02");
    if (actor) MoveAndPath(actor, CScriptManager::Get()->GetSpawnLocator("L4_DeadSoldiers"), game::MOVE_WLK_TAGGED, 0);
    Action(CB(Lesson4, OnL4OF02Deactivate), !CreateTrigger<CBusyTrigger>(actor));
    return 0;
}

// 0x1dfd2a0
int Lesson4::OnL4OF02Deactivate() {
    auto* actor = FindEntityByName("L4_OF_02");
    SetHumanActive(actor, false);
    if (actor) actor->KillActions();
    return 0;
}

// 0x1dfdf88
int Lesson4::ActivateSecondOF() {
    ActivateOF("L4_OF_01", 1);
    ActivateOF("L4_OF_00", 0);
    return 0;
}

// 0x1e038c0
int Lesson4::OnPart2Start() {
    SkipAhead();
    LockAllSoft();
    ActivateOF("L4_OF_02", 0);
    ActivateOF("L4_OF_03", 1);
    ActivateOF("L4_OF_04", 2);
    ActivateOF("L4_OF_05", 3);
    Action(CB(Lesson4, Lesson4Event18), m_348);
    return 0;
}

// 0x1e01fb0
int Lesson4::OnSupExpectTargetButton() {
    ClearSupActions();
    auto* sm = CScriptManager::Get();
    sm->LockInput(kActTargetRepeat, true);
    sm->LockInput(kActTargetPress, true);
    sm->LockInput(kActSwitchTeam, true);
    m_icon[0x41c]->SetVisible(true);
    Action(CB(Lesson4, OnSupExpectTargetFace), m_654);
    return 0;
}

// 0x1e020b8
int Lesson4::OnSupExpectTargetFace() {
    ClearSupActions();
    Action(CB(Lesson4, OnSupExpectPHA), CreateTrigger<CFireSectorTargetTrigger>(m_fsTarget, 0.995f));
    Action(CB(Lesson4, OnSupExpectTargetButton), !m_654);
    return 0;
}

// 0x1e02360
int Lesson4::OnSupExpectPHA() {
    ClearSupActions();
    auto* sm = CScriptManager::Get();
    sm->lockedTried = 0;
    sm->lastDigital = 0;
    sm->LockInput(kActTargetRepeat, false);
    m_icon[0x400]->SetVisible(true);
    Action(CB(Lesson4, OnSupComplete), CreateTrigger<CIssueCommandTrigger>(kActTargetRepeat, m_fsTeam, false));
    Action(CB(Lesson4, OnSupExpectTargetButton), !m_654);
    return 0;
}

// 0x1e025d8
int Lesson4::OnSupComplete() {
    ClearSupActions();
    auto* sm = CScriptManager::Get();
    for (int button : {kActTargetRepeat, kActTargetPress, kActButton10}) sm->LockInput(button, false);
    game::CObjectiveManager::Get()->DeActivateAllObjectives();
    Action(m_fsNext, m_348);
    return 0;
}

// SupCleanup and StartSupSequence
void Lesson4::ClearSupActions() {
    HideAllIcons();
    Kill("Lesson4::OnSupExpectTargetButton");
    Kill("Lesson4::OnSupExpectTargetFace");
    Kill("Lesson4::OnSupExpectPHA");
    Kill("Lesson4::OnSupComplete");
}

void Lesson4::StartSupSequence(int team, ScriptCallback next) {
    const auto* mark = CScriptManager::Get()->GetSpawnLocator("L4_Suppress");
    if (!mark) return;
    m_fsTeam = team;
    m_fsTarget = mark->pos;
    m_fsNext = next;
    for (int button : {kActButton10, kActButton11}) CScriptManager::Get()->LockInput(button, false);
    OnSupExpectTargetButton();
}

// 0x1e03ac8
int Lesson4::Lesson4Event18() {
    SkipAhead();
    Say("vo_tutorial_lesson4_pl_8");
    Say("vo_tutorial_lesson4_pl_9");
    NextAfterLine(CB(Lesson4, Lesson4Event19));
    return 0;
}

// 0x1e03bf8
int Lesson4::Lesson4Event19() {
    SkipAhead();
    UnlockLesson();
    RequireTeam(2, CB(Lesson4, Lesson4Event20));
    return 0;
}

// 0x1e03c40
int Lesson4::Lesson4Event20() {
    SkipAhead();
    Say("vo_tutorial_lesson4_pl_9a");
    LockAllSoft();
    NextAfterLine(CB(Lesson4, Lesson4Event21));
    return 0;
}

// 0x1e03d68
int Lesson4::Lesson4Event21() {
    SkipAhead();
    PlayCinema("I_LessonFour_Engagement", m_6fc[0]);
    LockAllSoft();
    NextAfterLine(CB(Lesson4, Lesson4Event22));
    return 0;
}

// 0x1e03e98
int Lesson4::Lesson4Event22() {
    SkipAhead();
    Say("vo_tutorial_lesson4_pl_10");
    LockAllSoft();
    NextAfterLine(CB(Lesson4, Lesson4Event23));
    return 0;
}

// 0x1e03fc0
int Lesson4::Lesson4Event23() {
    SkipAhead();
    m_670.push_back(kActButton11);
    game::CObjectiveManager::Get()->ActivateObjective(CalcStrCRC("suppress"), false);
    StartSupSequence(2, CB(Lesson4, Lesson4Event24));
    return 0;
}

// 0x1e040c8
int Lesson4::Lesson4Event24() {
    SkipAhead();
    game::CObjectiveManager::Get()->DeActivateAllObjectives();
    Say("vo_tutorial_lesson4_pl_11");
    LockAllSoft();
    m_icon[0x484]->SetVisible(true);
    NextAfterLine(CB(Lesson4, Lesson4Event25));
    return 0;
}

// 0x1e04210
int Lesson4::Lesson4Event25() {
    SkipAhead();
    UnlockLesson();
    CScriptManager::Get()->LockInput(kActButton10, true);
    RequireTeam(1, CB(Lesson4, Lesson4Event26));
    return 0;
}

// 0x1e04270
int Lesson4::Lesson4Event26() {
    SkipAhead();
    game::CObjectiveManager::Get()->DeActivateAllObjectives();
    CScriptManager::Get()->LockInput(kActButton10, true);
    Say("vo_tutorial_lesson4_pl_12");
    LockAllSoft();
    m_icon[0x484]->SetVisible(true);
    NextAfterLine(CB(Lesson4, Lesson4Event27));
    return 0;
}

// 0x1e043c0
int Lesson4::Lesson4Event27() {
    SkipAhead();
    CScriptManager::Get()->LockInput(kActButton10, true);
    RequireTeam(1, CB(Lesson4, Lesson4Event28));
    return 0;
}

// 0x1e04418
int Lesson4::Lesson4Event28() {
    SkipAhead();
    UnlockLesson();
    m_670.push_back(kActGrenade2);
    m_4d8 = GetWCond(1, kAlpha, 0);
    Action(CB(Lesson4, Lesson4Event29), m_4d8 && !m_218);
    return 0;
}

// 0x1e045c0
int Lesson4::Lesson4Event29() {
    SkipAhead();
    Say("vo_tutorial_lesson4_pl_13");
    LockAllSoft();
    NextAfterLine(CB(Lesson4, Lesson4Event30));
    return 0;
}

// 0x1e046e8
int Lesson4::Lesson4Event30() {
    SkipAhead();
    UnlockLesson();
    RequireTeam(2, CB(Lesson4, Lesson4Event31));
    return 0;
}

// 0x1e04730
int Lesson4::Lesson4Event31() {
    SkipAhead();
    Say("vo_tutorial_lesson4_pl_14");
    LockAllSoft();
    NextAfterLine(CB(Lesson4, Lesson4Event32));
    return 0;
}

// 0x1e04858
int Lesson4::Lesson4Event32() {
    SkipAhead();
    m_670.push_back(kActButton10);
    m_39c = m_icon[0x40c];
    DisplayIconIn(m_398);
    auto* sm = CScriptManager::Get();
    sm->LockInput(kActButton10, false);
    sm->LockInput(kActSwitchTeam, true);
    Action(CB(Lesson4, Lesson4Event33), CreateTrigger<CIssueCommandTrigger>(kActButton10, 2, false) &&
           CreateTrigger<CCurrentTeamTrigger>(2));
    return 0;
}

// 0x1e04ac0
int Lesson4::Lesson4Event33() {
    SkipAhead();
    UnlockLesson();
    RequireTeam(1, CB(Lesson4, Lesson4Event34));
    return 0;
}

// 0x1e04b08
int Lesson4::Lesson4Event34() {
    SkipAhead();
    PlayCinema("I_LessonFour_OKRabbit", m_6ec[0]);
    LockAllSoft();
    NextAfterLine(CB(Lesson4, Lesson4Event35));
    return 0;
}

// 0x1e04c38
int Lesson4::Lesson4Event35() {
    SkipAhead();
    Say("vo_tutorial_lesson4_pl_15");
    LockAllSoft();
    NextAfterLine(CB(Lesson4, Lesson4Event36));
    return 0;
}

// 0x1e04d60
int Lesson4::Lesson4Event36() {
    SkipAhead();
    UnlockLesson();
    game::CObjectiveManager::Get()->ActivateObjective(CalcStrCRC("suppress"), false);
    StartSupSequence(1, CB(Lesson4, Lesson4Event37));
    return 0;
}

// 0x1e04de0
int Lesson4::Lesson4Event37() {
    SkipAhead();
    game::CObjectiveManager::Get()->DeActivateAllObjectives();
    CScriptManager::Get()->LockInput(kActButton10, true);
    Say("vo_tutorial_lesson4_pl_16");
    LockAllSoft();
    NextAfterLine(CB(Lesson4, Lesson4Event38));
    return 0;
}

// 0x1e04f30
int Lesson4::Lesson4Event38() {
    SkipAhead();
    UnlockLesson();
    CScriptManager::Get()->LockInput(kActButton10, true);
    RequireTeam(2, CB(Lesson4, Lesson4Event39));
    return 0;
}

// 0x1e04f90
int Lesson4::Lesson4Event39() {
    SkipAhead();
    game::CObjectiveManager::Get()->DeActivateAllObjectives();
    Say("vo_tutorial_lesson4_pl_17");
    LockAllSoft();
    NextAfterLine(CB(Lesson4, Lesson4Event40));
    return 0;
}

// 0x1e050b8
int Lesson4::Lesson4Event40() {
    SkipAhead();
    RequireTeam(2, CB(Lesson4, Lesson4Event41));
    return 0;
}

// 0x1e050f8
int Lesson4::Lesson4Event41() {
    SkipAhead();
    UnlockLesson();
    CScriptManager::Get()->LockInput(kActButton10, true);
    m_4d8 = GetWCond(2, kBravo, 1);
    Action(CB(Lesson4, Lesson4Event42), m_4d8 && !m_218);
    return 0;
}

// 0x1e05228
int Lesson4::Lesson4Event42() {
    SkipAhead();
    Say("vo_tutorial_lesson4_pl_18");
    LockAllSoft();
    NextAfterLine(CB(Lesson4, Lesson4Event43));
    return 0;
}

// 0x1e05350
int Lesson4::Lesson4Event43() {
    SkipAhead();
    UnlockLesson();
    CScriptManager::Get()->LockInput(kActButton10, true);
    m_4d8 = GetWCond(3, kBravo, 1);
    Action(CB(Lesson4, Lesson4Event44), m_4d8 && !m_218);
    return 0;
}

// 0x1e05480
int Lesson4::Lesson4Event44() {
    SkipAhead();
    game::CObjectiveManager::Get()->DeActivateAllObjectives();
    Say("vo_tutorial_lesson4_pl_20");
    LockAllSoft();
    NextAfterLine(CB(Lesson4, Lesson4Event45));
    return 0;
}

// 0x1e055a8
int Lesson4::Lesson4Event45() {
    SkipAhead();
    if (const auto* mark = CScriptManager::Get()->GetSpawnLocator("L4_FireSector"))
        StartFSSequence(mark->pos, CB(Lesson4, Lesson4Event46), 2);
    game::CObjectiveManager::Get()->ActivateObjective(CalcStrCRC("fsObj1"), false);
    return 0;
}

// 0x1e05660
int Lesson4::Lesson4Event46() {
    SkipAhead();
    UnlockLesson();
    CScriptManager::Get()->LockInput(kActSwitchTeam, true);
    Action(CB(Lesson4, Lesson4Event47), m_down[0] && m_down[1] && m_down[2] && m_down[3]);
    return 0;
}

// 0x1e05908
int Lesson4::Lesson4Event47() {
    SkipAhead();
    UnlockLesson();
    CScriptManager::Get()->LockInput(kActSwitchTeam, true);
    Say("vo_tutorial_lesson4_pl_301");
    NextAfterLine(CB(Lesson4, Lesson4Event48));
    return 0;
}

// 0x1e05a48
int Lesson4::Lesson4Event48() {
    SkipAhead();
    CScriptManager::Get()->LockInput(kActSwitchTeam, true);
    RequireTeam(2, CB(Lesson4, Lesson4Event49));
    return 0;
}

// 0x1e05aa0
int Lesson4::Lesson4Event49() {
    SkipAhead();
    UnlockLesson();
    m_670.push_back(kActButton10);
    m_39c = m_icon[0x40c];
    DisplayIconIn(m_398);
    auto* sm = CScriptManager::Get();
    sm->LockInput(kActButton10, false);
    sm->LockInput(kActSwitchTeam, true);
    Action(CB(Lesson4, Lesson4Event50), CreateTrigger<CIssueCommandTrigger>(kActButton10, 2, false) &&
           CreateTrigger<CCurrentTeamTrigger>(2));
    return 0;
}

// 0x1e05d28
int Lesson4::Lesson4Event50() {
    SkipAhead();
    CScriptManager::Get()->LockInput(kActSwitchTeam, true);
    CScriptManager::Get()->LockInput(kActButton10, true);
    Say("vo_Tutorial_Lesson1_PL_301");
    NextAfterLine(CB(Lesson4, Lesson4Event51));
    return 0;
}

// 0x1e05e78
int Lesson4::Lesson4Event51() {
    SkipAhead();
    UnlockLesson();
    CScriptManager::Get()->LockInput(kActButton10, true);
    RequireTeam(1, CB(Lesson4, Lesson4Event52));
    return 0;
}

// 0x1e05ed8
int Lesson4::Lesson4Event52() {
    SkipAhead();
    CScriptManager::Get()->LockInput(kActSwitchTeam, false);
    Say("vo_tutorial_lesson2_pl_21");
    NextAfterLine(CB(Lesson4, Lesson4Event53));
    return 0;
}

// 0x1e06010
int Lesson4::Lesson4Event53() {
    SkipAhead();
    m_670.push_back(kActButton10);
    m_39c = m_icon[0x40c];
    DisplayIconIn(m_398);
    auto* sm = CScriptManager::Get();
    sm->LockInput(kActButton10, false);
    sm->LockInput(kActSwitchTeam, false);
    Action(CB(Lesson4, Lesson4Event54), CreateTrigger<CIssueCommandTrigger>(kActButton10, 1, false) &&
           CreateTrigger<CCurrentTeamTrigger>(1));
    return 0;
}

// 0x1e06278
int Lesson4::Lesson4Event54() {
    SkipAhead();
    Say("vo_tutorial_lesson4_pl_21");
    LockAllSoft();
    NextAfterLine(CB(Lesson4, Lesson4Event55));
    return 0;
}

// 0x1e063a0
int Lesson4::Lesson4Event55() {
    SkipAhead();
    RequireTeam(1, CB(Lesson4, Lesson4Event56));
    return 0;
}

// 0x1e063e0
int Lesson4::Lesson4Event56() {
    SkipAhead();
    UnlockLesson();
    m_4d8 = GetWCond(2, kAlpha, 2);
    Action(CB(Lesson4, Lesson4Event57), m_4d8 && !m_218);
    return 0;
}

// 0x1e064f8
int Lesson4::Lesson4Event57() {
    SkipAhead();
    Say("vo_tutorial_lesson4_pl_22");
    LockAllSoft();
    NextAfterLine(CB(Lesson4, Lesson4Event58));
    return 0;
}

// 0x1e06620
int Lesson4::Lesson4Event58() {
    SkipAhead();
    Say("vo_tutorial_lesson4_pl_23");
    NextAfterLine(CB(Lesson4, Lesson4Event59));
    return 0;
}

// 0x1e06740
int Lesson4::Lesson4Event59() {
    SkipAhead();
    RequireTeam(1, CB(Lesson4, Lesson4Event60));
    return 0;
}

// 0x1e06780
int Lesson4::Lesson4Event60() {
    SkipAhead();
    UnlockLesson();
    m_4d8 = GetWCond(3, kAlpha, 1);
    Action(CB(Lesson4, Lesson4Event61), m_4d8 && !m_218);
    return 0;
}

// 0x1e06898
int Lesson4::Lesson4Event61() {
    SkipAhead();
    Say("vo_tutorial_lesson4_pl_24");
    LockAllSoft();
    NextAfterLine(CB(Lesson4, Lesson4Event62));
    return 0;
}

// 0x1e069c0
int Lesson4::Lesson4Event62() {
    SkipAhead();
    PlayCinema("I_LessonFour_PissBlood", m_6ec[0]);
    LockAllSoft();
    NextAfterLine(CB(Lesson4, Lesson4Event63));
    return 0;
}

// 0x1e06af0
int Lesson4::Lesson4Event63() {
    SkipAhead();
    DegradeCover0();
    ActivateOF("L4_OF_06", 0);
    SetLastOpponentActive(true);
    SetInvincibility(FindEntityByName("L4_OF_06"), true);
    Say("vo_tutorial_lesson4_pl_25");
    LockAllSoft();
    NextAfterLine(CB(Lesson4, Lesson4Event64));
    return 0;
}

// 0x1e06c80
int Lesson4::Lesson4Event64() {
    SkipAhead();
    Say("vo_tutorial_lesson4_pl_26");
    NextAfterLine(CB(Lesson4, Lesson4Event65));
    return 0;
}

// 0x1e06da0
int Lesson4::Lesson4Event65() {
    SkipAhead();
    RequireTeam(1, CB(Lesson4, Lesson4Event66));
    return 0;
}

// 0x1e06de0
int Lesson4::Lesson4Event66() {
    SkipAhead();
    SetLastOpponentActive(false);
    UnlockLesson();
    m_4d8 = GetWCond(4, kAlpha, 1);
    Action(CB(Lesson4, Lesson4Event67), m_4d8 && !m_218);
    return 0;
}

// 0x1e06f08
int Lesson4::Lesson4Event67() {
    SkipAhead();
    SetLastOpponentActive(true);
    DegradeCover1();
    Say("vo_tutorial_lesson4_pl_27");
    LockAllSoft();
    m_icon[0x474]->SetVisible(true);
    NextAfterLine(CB(Lesson4, Lesson4Event68));
    return 0;
}

// 0x1e07050
int Lesson4::Lesson4Event68() {
    SkipAhead();
    RequireTeam(1, CB(Lesson4, Lesson4Event69));
    return 0;
}

// 0x1e07090
int Lesson4::Lesson4Event69() {
    SkipAhead();
    SetLastOpponentActive(false);
    UnlockLesson();
    m_4d8 = GetWCond(5, kAlpha, 3);
    Action(CB(Lesson4, Lesson4Event70), m_4d8 && !m_218);
    return 0;
}

// 0x1e071b8
int Lesson4::Lesson4Event70() {
    SkipAhead();
    SetLastOpponentActive(true);
    DegradeCover2();
    Say("vo_tutorial_lesson4_pl_28");
    LockAllSoft();
    m_icon[0x474]->SetVisible(true);
    NextAfterLine(CB(Lesson4, Lesson4Event71));
    return 0;
}

// 0x1e07300
int Lesson4::Lesson4Event71() {
    SkipAhead();
    RequireTeam(1, CB(Lesson4, Lesson4Event72));
    return 0;
}

// 0x1e07340
int Lesson4::Lesson4Event72() {
    SkipAhead();
    SetLastOpponentActive(false);
    UnlockLesson();
    m_4d8 = GetWCond(6, kAlpha, 0);
    Action(CB(Lesson4, Lesson4Event73), m_4d8 && !m_218);
    return 0;
}

// 0x1e07468
int Lesson4::Lesson4Event73() {
    SkipAhead();
    SetLastOpponentActive(true);
    DegradeCover3();
    Action(CB(Lesson4, Lesson4Event74), CreateTrigger<CIssueCommandTrigger>(kActButton6, 0, false) ||
           CreateTrigger<CTimerTrigger>(2.0f, false, true, false));
    return 0;
}

// 0x1e076f0
int Lesson4::Lesson4Event74() {
    Kill("Lesson4::DegradeCover3");
    DamageLessonCover(3, 10);
    SkipAhead();
    SetLastOpponentActive(false);
    Say("vo_tutorial_lesson4_pl_29");
    LockAllSoft();
    NextAfterLine(CB(Lesson4, Lesson4Event75));
    Action(CB(Lesson4, LastGuyLeave), CreateTrigger<CTimerTrigger>(5.0f, false, true, false));
    return 0;
}

// 0x1e078f0
int Lesson4::Lesson4Event75() {
    SkipAhead();
    game::CObjectiveManager::Get()->DeActivateAllObjectives();
    game::CObjectiveManager::Get()->ActivateObjective(CalcStrCRC("exit"), false);
    // L4EndButtonSet
    m_670 = {kActMoveCursor, kActLeftStick, kActSwitchTeam, kActDPadUp, kActDPadDown, kActDPadLeft,
             kActDPadRight, kActButton10, kActR2, kActMoveCursorHold, kActGrenade1, kActButton11Repeat,
             kActTargetFire, kActMoveCursorRepeat, kActButton11, kActTargetPress, kActR1, kActTargetRepeat};
    UnlockLesson();
    KillCatchMoveOrder();
    ActivateExit(4);
    game::HUDFlash(3, 4.0f);
    m_4d8 = m_1c8 && m_4c4;
    Action(CB(Lesson4, Lesson4Event76), m_4d8 && !m_218);
    return 0;
}

// 0x1e07a48
int Lesson4::Lesson4Event76() {
    SkipAhead();
    OnLessonComplete();
    return 0;
}

// 0x1dfd330
int Lesson4::LastGuyLeave() {
    auto* actor = FindEntityByName("L4_OF_06");
    SetInvincibility(actor, true);
    if (actor) MoveAndPath(actor, CScriptManager::Get()->GetSpawnLocator("zLC_ghost_wall_13"), game::MOVE_WLK, 0);
    Action(CB(Lesson4, LastGuyDeactivate), CreateTrigger<CTimerTrigger>(20.0f, false, true, false));
    return 0;
}

// 0x1dfd4e0
int Lesson4::LastGuyDeactivate() {
    SetHumanActive(FindEntityByName("L4_OF_06"), false);
    return 0;
}

// 0x1e00680. The last actor alternates between the scripted
// animation and idle while the player changes waypoints.
void Lesson4::SetLastOpponentActive(bool activeScene) {
    auto* actor = FindEntityByName("L4_OF_06");
    if (!actor) return;
    if (!activeScene) {
        HumanKillAIActions(actor);
        SetIdlePosture(actor, 0);
        return;
    }
    if (!m_6ec[0]) return;
    const auto origin = actor->GetFeetPos();
    const auto delta = m_6ec[0]->GetFeetPos() - origin;
    const float length = std::sqrt(scene::Dot(delta, delta));
    if (length == 0.0f) return;
    const auto point = HumanGenerateTargetPointFromRay(origin, delta * (1.0f / length));
    HumanSuppressiveFire(actor, point);  // 0x1e00880
}

// 0x1dfcc68..0x1dfcfa0. The script calls the prop's damage slot,
// then rearms a 0.3 second timer.
void Lesson4::DamageLessonCover(int index, int amount) {
    static constexpr const char* names[] = {"VH_lnd_buick_01(6)", "GB_prp_crateMed_dsthvk_01",
                                            "GB_prp_table_dsthvk_01", "GB_prp_couch_dsthvk_02"};
    if (auto* prop = game::CPropManager::Get()->FindGenericProp(CalcStrCRC(names[index])))
        prop->TakeHit(amount);
}

int Lesson4::DegradeCover0() {
    DamageLessonCover(0, 3);
    Action(CB(Lesson4, DegradeCover0), CreateTrigger<CTimerTrigger>(0.3f, false, true, false));
    return 0;
}

int Lesson4::DegradeCover1() {
    DamageLessonCover(0, 10);
    Kill("Lesson4::DegradeCover0");
    DamageLessonCover(1, 3);
    Action(CB(Lesson4, DegradeCover1), CreateTrigger<CTimerTrigger>(0.3f, false, true, false));
    return 0;
}

int Lesson4::DegradeCover2() {
    DamageLessonCover(1, 10);
    Kill("Lesson4::DegradeCover1");
    DamageLessonCover(2, 1);
    Action(CB(Lesson4, DegradeCover2), CreateTrigger<CTimerTrigger>(0.3f, false, true, false));
    return 0;
}

int Lesson4::DegradeCover3() {
    DamageLessonCover(2, 10);
    Kill("Lesson4::DegradeCover2");
    DamageLessonCover(3, 4);
    Action(CB(Lesson4, DegradeCover3), CreateTrigger<CTimerTrigger>(0.3f, false, true, false));
    return 0;
}

// ---- Lesson5

// 0x1e0a690
bool Lesson5::Setup() {
    if (!active) return false;
    LessonBase::Setup();
    m_2a0 = 5;
    m_paths = {};
    SetupObjectives();
    // Lesson5::Setup 0x1e0a690 protects Charlie until MakeThirdAsset.
    SetInvincibility(m_70c, true);
    SetInvincibility(m_714, true);
    MakeSafe(false);
    game::CAIManager::Get()->PrepareThirdAsset();
    return true;
}

void Lesson5::SetupObjectives() {
    AddTrainingObjective(0, "L5_Objective0", "L5_Objective0", "script.training1_4.L5_OBJ_Charlie",
                         "script.training1_4.L5_OBJ_Short_Charlie");
    AddTrainingObjective(1, "L5_Objective2", "L5_Objective2", "script.training1_4.L5_OBJ_CASEVAC",
                         "script.training1_4.L5_OBJ_Short_CASEVAC");
    AddTrainingObjective(1, "L5_Objective2", "L5_needAid", "script.training1_4.L5_OBJ_MoveCASEVAC",
                         "script.training1_4.L5_OBJ_Short_MoveCASEVAC");
    AddTrainingObjective(2, "L5_AirstrikePoint", "L5_Tank", "script.training1_4.L5_OBJ_Mortar",
                         "script.training1_4.L5_OBJ_Short_Mortar");
    AddTrainingObjective(3, "L5_Objective1", "L5_Objective1", "script.training1_4.L5_OBJ_MortarMove",
                         "script.training1_4.L5_OBJ_Short_MortarMove");
    AddTrainingObjective(4, "L5_Exit", "exit", "script.training1_4.L5_OBJ_Exit",
                         "script.training1_4.L5_OBJ_Short_Exit");
}

// 0x1e09c70
void Lesson5::OnActivate(bool on) {
    smokeSuggested = thirdAsset = resuming = false;
    LessonBase::OnActivate(on);
    PositionCamera("L5");
    SetPropsVisible(true, "L5_");
    if (!resuming) PositionCharacters("L5");
    ActivateCharacters(true, "L5_");
    LockAllSoft();
    game::g_HACKGPSNoBravo = false;
    game::CHUDGPSManager::Get()->title = CalcStrCRC("script.generic.Lesson5_Overall");
    m_670 = {kActMoveCursor, kActLeftStick, kActButton10, kActR2, kActMoveCursorHold,
             kActTargetPress, kActLeftStickCursor, kActR1};
    Action(CB(Lesson5, OnSuggestSmoke), CreateTrigger<CBoxTrigger>(CalcStrCRC("L5_TR_Smoke_1")) ||
           CreateTrigger<CBoxTrigger>(CalcStrCRC("L5_TR_Smoke_2")));
    Action(CB(Lesson5, OnBoxTrigger), CreateTrigger<CBoxTrigger>(CalcStrCRC("L5_Trigger_01")));
    for (int i = 0; i < 8; ++i) WatchActor(i);
    if (resuming) {
        // The saved OnUnlockControls timer has already fired. Pop the
        // newly created intro camera before applying the saved view.
        OnUnlockControls();
        delivered = CreateManualTrigger(false, true, 0);
        game::CMovementCursor::Get()->scriptedCasualty = m_710;
        return;
    }
    Action(CB(Lesson5, LateSetup), CreateTrigger<CTimerTrigger>(3.0f, false, true, false));
}

// 0x1e0a8c0
void Lesson5::DoIntro() {
    // Unlike Lessons 1–4, leave the manager's common table enabled.
    // PlayCinema explicitly selects the level table for lesson lines.
    KillCatchMoveOrder();
    resuming = ResumeCheckpoint(Checkpoint::Training);
    if (!resuming) OnPart1Start();
}

void Lesson5::FreeMovement() {
    auto* sm = CScriptManager::Get();
    sm->LockAll(false);
    sm->LockInput(kActSwitchTeamRepeat, true);
    sm->LockInput(kActCursorAtWaypoint, true);
}

// 0x1e09b58
int Lesson5::LateSetup() {
    DeactivateCharlie(true);
    return 0;
}

// 0x1e0e218
int Lesson5::OnPart1Start() {
    SkipAhead();
    Say("vo_tutorial_lesson5_pl_1");
    LockAllSoft();
    NextAfterLine(CB(Lesson5, Lesson5Event1));
    return 0;
}

// 0x1e0e350
int Lesson5::Lesson5Event1() {
    SkipAhead();
    PlayCinema("I_LessonFive_YesSir", m_6ec[0]);
    LockAllSoft();
    NextAfterLine(CB(Lesson5, Lesson5Event2));
    return 0;
}

// 0x1e0e480
int Lesson5::Lesson5Event2() {
    SkipAhead();
    Say("vo_tutorial_lesson5_pl_2");
    for (const char* name : {"L5_OF_00", "L5_OF_01", "L5_OF_02", "L5_OF_03", "L5_OF_04", "L5_OF_05"})
        ActivateOF(name, 0);
    NextAfterLine(CB(Lesson5, Lesson5Event3));
    return 0;
}

// 0x1e0e738
int Lesson5::Lesson5Event3() {
    SkipAhead();
    PlayCinema("I_LessonFive_Squawk", m_6ec[0]);
    LockAllSoft();
    NextAfterLine(CB(Lesson5, Lesson5Event4));
    return 0;
}

// 0x1e0e868
int Lesson5::Lesson5Event4() {
    SkipAhead();
    Say("vo_tutorial_lesson5_pl_2a");
    auto* om = game::CObjectiveManager::Get();
    om->DeActivateAllObjectives();
    om->ActivateObjective(CalcStrCRC("L5_Objective0"), false);
    NextAfterLine(CB(Lesson5, Lesson5Event5));
    return 0;
}

// 0x1e0e998
int Lesson5::Lesson5Event5() {
    SkipAhead();
    Say("vo_tutorial_lesson5_pl_3");
    NextAfterLine(CB(Lesson5, Lesson5Event6));
    return 0;
}

// 0x1e0eab8
int Lesson5::Lesson5Event6() {
    SkipAhead();
    MakeSafe(false);
    m_4d8 = IsInGPS();
    Action(CB(Lesson5, Lesson5Event7), m_4d8 && !m_218);
    return 0;
}

// 0x1e0ec18
int Lesson5::Lesson5Event7() {
    SkipAhead();
    LockAllSoft();
    CScriptManager::Get()->LockInput(kActR2, true);
    Action(CB(Lesson5, Lesson5Event8), m_348);
    return 0;
}

// 0x1e0ed48
int Lesson5::Lesson5Event8() {
    SkipAhead();
    m_670.push_back(kActButton11);
    m_39c = m_icon[0x41c];
    DisplayIconIn(m_398);
    auto* sm = CScriptManager::Get();
    sm->LockInput(kActButton11, false);
    sm->LockInput(kActSwitchTeam, true);
    Action(CB(Lesson5, Lesson5Event9), CreateTrigger<CIssueCommandTrigger>(kActButton11, 0, false));
    return 0;
}

// 0x1e0ef50
int Lesson5::Lesson5Event9() {
    SkipAhead();
    Action(CB(Lesson5, Lesson5Event10), CreateTrigger<CIssueCommandTrigger>(kActButton6, 0, false) ||
           CreateTrigger<CTimerTrigger>(4.0f, false, true, false));
    return 0;
}

// 0x1e0f1c0
int Lesson5::Lesson5Event10() {
    SkipAhead();
    Say("vo_tutorial_lesson5_pl_4");
    NextAfterLine(CB(Lesson5, Lesson5Event11));
    return 0;
}

// 0x1e0f2e0
int Lesson5::Lesson5Event11() {
    SkipAhead();
    PlayCinema("I_LessonFive_BoysAndGirls", m_6ec[0]);
    LockAllSoft();
    NextAfterLine(CB(Lesson5, Lesson5Event12));
    return 0;
}

// 0x1e0f418
int Lesson5::Lesson5Event12() {
    SkipAhead();
    Say("vo_tutorial_lesson5_pl_4a");
    NextAfterLine(CB(Lesson5, Lesson5Event13));
    return 0;
}

// 0x1e0f538
int Lesson5::Lesson5Event13() {
    SkipAhead();
    CScriptManager::Get()->LockInput(kActR2, false);
    Action(CB(Lesson5, Lesson5Event14), CreateTrigger<CIssueCommandTrigger>(kActButton6, 0, false) ||
           CreateTrigger<CTimerTrigger>(3.0f, false, true, false));
    return 0;
}

// 0x1e0f7c0
int Lesson5::Lesson5Event14() {
    SkipAhead();
    UnlockLesson();
    auto* sm = CScriptManager::Get();
    sm->LockInput(kActSwitchTeamRepeat, true);
    sm->LockInput(kActCursorAtWaypoint, true);
    m_4d8 = IsInGPS();
    Action(CB(Lesson5, Lesson5Event15), m_4d8 && !m_218);
    return 0;
}

// 0x1e0f950
int Lesson5::Lesson5Event15() {
    SkipAhead();
    Say("vo_tutorial_lesson5_pl_5");
    LockAllSoft();
    NextAfterLine(CB(Lesson5, Lesson5Event16));
    return 0;
}

// 0x1e0faa8
int Lesson5::Lesson5Event16() {
    SkipAhead();
    UnlockLesson();
    auto* sm = CScriptManager::Get();
    sm->LockInput(kActSwitchTeamRepeat, true);
    sm->LockInput(kActCursorAtWaypoint, true);
    sm->LockInput(kActButton11, true);
    m_4d8 = !IsInGPS();
    Action(CB(Lesson5, Lesson5Event17), m_4d8 && !m_218);
    return 0;
}

// 0x1e0fc40
int Lesson5::Lesson5Event17() {
    SkipAhead();
    Say("vo_tutorial_lesson5_pl_6");
    LockAllSoft();
    NextAfterLine(CB(Lesson5, Lesson5Event18));
    return 0;
}

// 0x1e0fd68
int Lesson5::Lesson5Event18() {
    SkipAhead();
    FreeMovement();
    Action(CB(Lesson5, Lesson5Event19), CreateTrigger<CBoxTrigger>(CalcStrCRC("L5_TR_PLSaveDialogue")));
    return 0;
}

// 0x1e0ff10
int Lesson5::Lesson5Event19() {
    SkipAhead();
    StopActions();
    LockAllSoft();
    Say("vo_tutorial_lesson5_pl_7A");
    NextAfterLine(CB(Lesson5, Lesson5Event20));
    return 0;
}

// 0x1e10058
int Lesson5::Lesson5Event20() {
    RegisterSavePoint(this, CalcStrCRC("L5_Save_0"), Checkpoint::Training);
    SkipAhead();
    m_670.push_back(kActL2);
    m_39c = m_icon[0x410];
    DisplayIconIn(m_398);
    auto* sm = CScriptManager::Get();
    sm->LockInput(kActL2, false);
    sm->LockInput(kActSwitchTeam, true);
    BindWait(ActionCRC("Lesson5::Lesson5Event21"));
    return 0;
}

// 0x1e102d8
int Lesson5::Lesson5Event21() {
    SkipAhead();
    Say("vo_tutorial_lesson5_pl_7B");
    NextAfterLine(CB(Lesson5, Lesson5Event22));
    return 0;
}

// 0x1e104e8
int Lesson5::Lesson5Event22() {
    SkipAhead();
    FreeMovement();
    BindWait(ActionCRC("Lesson5::OnExpectReport"));
    BindWait(ActionCRC("Lesson5::Lesson5Event23"));
    return 0;
}

// 0x1e09b78
int Lesson5::OnSuggestSmoke() {
    KillAction(&Lesson5::OnSuggestSmoke, "Lesson5::OnSuggestSmoke", true);
    if (!smokeSuggested) {
        game::CCinematicManager::Get()->StartCinematic(m_718, CalcStrCRC("G_UseSmoke"), false, true, nullptr, 1, false,
                                                      true);
        smokeSuggested = true;
    }
    return 0;
}

void Lesson5::LoadSave(CBitStream& stream, bool save) {
    CMissionScript::LoadSave(stream, save);
    auto* dpad = game::CHUDDPad::Get();
    if (save) {
        stream.WriteBits(dpad->teamThreeCount, 32);
        stream.WriteBit(smokeSuggested);
        stream.WriteBit(thirdAsset);
        return;
    }
    dpad->teamThreeCount = stream.Read32Bits();
    smokeSuggested = stream.ReadBit();
    thirdAsset = stream.ReadBit();
    if (thirdAsset) MakeThirdAsset();
}

// 0x1e0a8f0: Charlie (L5_Charlie_G) made of NPCSoldier2 and its leader NPCSoldier1, both mortal; the D-pad shows
// team three's two panels
void Lesson5::MakeThirdAsset() {
    auto* member = FindEntityByName("NPCSoldier2");
    auto* leader = FindEntityByName("NPCSoldier1");
    game::CAIManager::Get()->MakeThirdAsset(FindEntityByName("L5_Charlie_G"), member, leader);
    SetInvincibility(member, false);
    SetInvincibility(leader, false);
    thirdAsset = true;
    game::CHUDDPad::Get()->teamThreeCount = 2;
}

// 0x1e09608
int Lesson5::OnBoxTrigger() {
    StartActorBehavior(FindEntityByName("L5_OF_00"), CalcStrCRC("L5_BH_OF00_01"));
    return 0;
}

// OnExpectReport and Events 23 and 41 request the common line from
// the platoon leader (+0x6e8), independently of which team entered the box.
void Lesson5::RequestReport() {
    game::CCinematicManager::Get()->StartCinematic(m_718, CalcStrCRC("I_ReportIn"), false, false,
                                                  nullptr, 1, false, true);
}

// 0x1e09858
int Lesson5::OnExpectReport() {
    m_icon[0x410]->SetVisible(true);
    RequestReport();
    FreeMovement();
    BindWait(ActionCRC("Lesson5::OnTheReport"));
    return 0;
}

// 0x1e099f8
int Lesson5::OnTheReport() {
    HideAllIcons();
    Say("vo_tutorial_lesson5_pl_7");
    return 0;
}

// 0x1e0c900..0x1e0dce0. Each actor has separate action IDs in the training DLL.
void Lesson5::WatchActor(int index, uint32_t pending) {
    char name[48];
    std::snprintf(name, sizeof name, "L5_OF_%02d", index);
    auto* actor = FindEntityByName(name);
    if (!actor) return;
    auto callback = [&](const char* suffix, std::function<int()> fn) {
        std::snprintf(name, sizeof name, "Lesson5::OnL5OF%02d%s", index, suffix);
        return ScriptCallback{ActionCRC(name), std::move(fn)};
    };
    auto deactivate = callback("Deactivate", [actor]() {
        SetHumanActive(actor, false);
        actor->KillActions();
        return 0;
    });
    auto leave = callback("DonePausing", [this, actor, deactivate]() {
        MoveAndPath(actor, CScriptManager::Get()->GetSpawnLocator("L5_DeadSoldiers"), game::MOVE_WLK_TAGGED, 0);
        Action(deactivate, !CreateTrigger<CBusyTrigger>(actor));
        return 0;
    });
    auto down = callback("Dead", [this, leave]() {
        Action(leave, CreateTrigger<CTimerTrigger>(5.0f, false, true, false));
        return 0;
    });
    if (!pending) Action(down, CreateTrigger<CDownTrigger>(actor));
    else if (pending == leave.crc) down.fn();
    else if (pending == deactivate.crc) Action(deactivate, !CreateTrigger<CBusyTrigger>(actor));
}

void Lesson5::ShowL5Objective(const char* name) {
    auto* om = game::CObjectiveManager::Get();
    om->DeActivateAllObjectives();
    om->ActivateObjective(CalcStrCRC(name), false);
}

// 0x1e10678
int Lesson5::Lesson5Event23() {
    SkipAhead();
    RequestReport();
    m_39c = m_icon[0x410];
    DisplayIconIn(m_398);
    CScriptManager::Get()->LockInput(kActL2, false);
    CScriptManager::Get()->LockInput(kActSwitchTeam, true);
    BindWait(ActionCRC("Lesson5::Lesson5Event24"));
    return 0;
}

// 0x1e10940
int Lesson5::Lesson5Event24() {
    SkipAhead();
    Kill("Lesson5::OnExpectReport");
    Kill("Lesson5::OnTheReport");
    MakeSafe(false);
    Say("vo_tutorial_lesson5_pl_8");
    NextAfterLine(CB(Lesson5, Lesson5Event25));
    return 0;
}

// 0x1e10aa8
int Lesson5::Lesson5Event25() {
    SkipAhead();
    Say("vo_tutorial_lesson5_pl_8A");
    NextAfterLine(CB(Lesson5, Lesson5Event26));
    return 0;
}

// 0x1e10bc8
int Lesson5::Lesson5Event26() {
    SkipAhead();
    FreeMovement();
    BindWait(ActionCRC("Lesson5::Lesson5Event27"));
    return 0;
}

// 0x1e10d60
int Lesson5::Lesson5Event27() {
    SkipAhead();
    CScriptManager::Get()->LockInput(kActR2, true);
    CScriptManager::Get()->LockInput(kActButton11, true);
    CScriptManager::Get()->LockInput(kActButton10, true);
    Say("vo_tutorial_lesson5_pl_10");
    NextAfterLine(CB(Lesson5, Lesson5Event28));
    return 0;
}

// 0x1e10ee0
int Lesson5::Lesson5Event28() {
    SkipAhead();
    FreeMovement();
    CScriptManager::Get()->LockInput(kActButton11, true);
    BindWait(ActionCRC("Lesson5::Lesson5Event29"));
    return 0;
}

// 0x1e11080
int Lesson5::Lesson5Event29() {
    SkipAhead();
    CScriptManager::Get()->LockInput(kActR2, true);
    Say("vo_tutorial_lesson5_pl_11");
    NextAfterLine(CB(Lesson5, Lesson5Event30));
    return 0;
}

// 0x1e111b8
int Lesson5::Lesson5Event30() {
    SkipAhead();
    FreeMovement();
    BindWait(ActionCRC("Lesson5::Lesson5Event31"));
    return 0;
}

// 0x1e113a0
int Lesson5::Lesson5Event31() {
    SkipAhead();
    RegisterSavePoint(this, CalcStrCRC("L5_Save_1"), Checkpoint::Training);
    BindWait(ActionCRC("Lesson5::Lesson5Event32"));
    return 0;
}

// 0x1e11638
int Lesson5::Lesson5Event32() {
    SkipAhead();
    ShowL5Objective("L5_Objective2");
    Say("vo_tutorial_lesson5_pl_12");
    NextAfterLine(CB(Lesson5, Lesson5Event33));
    return 0;
}

// 0x1e11768
int Lesson5::Lesson5Event33() {
    SkipAhead();
    m_670.push_back(kActSwitchTeamRepeat);
    m_39c = m_icon[0x3f8];
    DisplayIconIn(m_398);
    MakeThirdAsset();
    CScriptManager::Get()->LockAll(false);
    CScriptManager::Get()->LockInput(kActCursorAtWaypoint, true);
    BindWait(ActionCRC("Lesson5::Lesson5Event34"));
    return 0;
}

// 0x1e119d0
int Lesson5::Lesson5Event34() {
    SkipAhead();
    Say("vo_tutorial_lesson5_pl_13");
    NextAfterLine(CB(Lesson5, Lesson5Event35));
    return 0;
}

// 0x1e11b08
int Lesson5::Lesson5Event35() {
    SkipAhead();
    CScriptManager::Get()->LockAll(false);
    CScriptManager::Get()->LockInput(kActCursorAtWaypoint, true);
    BindWait(ActionCRC("Lesson5::TankFire0"));
    BindWait(ActionCRC("Lesson5::TankFire1"));
    BindWait(ActionCRC("Lesson5::Lesson5Event36"));
    return 0;
}

static game::CVehicle* TrainingArmor() {
    const auto id = CalcStrCRC("L5_Armor_00");
    for (auto* vehicle : game::CAIManager::Get()->GetVehicleTargetList())
        if (vehicle->actorName == id) return vehicle;
    return nullptr;
}

static void TrainingVehicleEffect(const char* name) {
    auto* vehicle = TrainingArmor();
    const auto* point = CScriptManager::Get()->GetSpawnLocator(name);
    if (vehicle && point) vehicle->PointFire(point->pos, false);
}

// 0x1e0b0e8
int Lesson5::TankFire0() {
    TrainingVehicleEffect("L5_ArmorTarget_00");
    return 0;
}

// 0x1e0b208
int Lesson5::TankFire1() {
    TrainingVehicleEffect("L5_ArmorTarget_01");
    return 0;
}

// 0x1e11c38
int Lesson5::Lesson5Event36() {
    SkipAhead();
    ShowL5Objective("L5_Objective1");
    Say("vo_tutorial_lesson5_pl_14");
    NextAfterLine(CB(Lesson5, Lesson5Event37));
    return 0;
}

// 0x1e11d68
int Lesson5::Lesson5Event37() {
    SkipAhead();
    CScriptManager::Get()->LockAll(false);
    CScriptManager::Get()->LockInput(kActCursorAtWaypoint, true);
    BindWait(ActionCRC("Lesson5::Lesson5Event38"));
    return 0;
}

// 0x1e11ee8
int Lesson5::Lesson5Event38() {
    SkipAhead();
    CScriptManager::Get()->LockInput(kActR2, true);
    CScriptManager::Get()->LockInput(kActButton11, true);
    CScriptManager::Get()->LockInput(kActButton10, true);
    Say("vo_tutorial_lesson5_pl_15");
    NextAfterLine(CB(Lesson5, Lesson5Event39));
    return 0;
}

// 0x1e12050
int Lesson5::Lesson5Event39() {
    SkipAhead();
    CScriptManager::Get()->LockAll(false);
    CScriptManager::Get()->LockInput(kActCursorAtWaypoint, true);
    CScriptManager::Get()->LockInput(kActButton11, true);
    BindWait(ActionCRC("Lesson5::Lesson5Event40"));
    return 0;
}

// 0x1e121c0
int Lesson5::Lesson5Event40() {
    SkipAhead();
    CScriptManager::Get()->LockAll(false);
    CScriptManager::Get()->LockInput(kActCursorAtWaypoint, true);
    BindWait(ActionCRC("Lesson5::Lesson5Event41"));
    return 0;
}

// 0x1e123a0
int Lesson5::Lesson5Event41() {
    SkipAhead();
    reportTeam = CBoxTrigger(CalcStrCRC("L5_mendezAirstrike")).Update(0) ? 1 : 2;
    ShowL5Objective("L5_Tank");
    RequestReport();
    m_39c = m_icon[0x410];
    DisplayIconIn(m_398);
    CScriptManager::Get()->LockInput(kActL2, false);
    CScriptManager::Get()->LockInput(kActSwitchTeam, true);
    BindWait(ActionCRC("Lesson5::Lesson5Event42"));
    return 0;
}

// 0x1e12700
int Lesson5::Lesson5Event42() {
    SkipAhead();
    Say("vo_tutorial_lesson5_pl_16");
    NextAfterLine(CB(Lesson5, Lesson5Event43a));
    return 0;
}

// 0x1e12860
int Lesson5::Lesson5Event43() {
    SkipAhead();
    m_670.push_back(kActButton11Repeat);
    m_39c = m_icon[0x404];
    DisplayIconIn(m_398);
    BindWait(ActionCRC("Lesson5::Lesson5Event44"));
    CScriptManager::Get()->LockAll(false);
    CScriptManager::Get()->LockInput(kActCursorAtWaypoint, true);
    return 0;
}

// 0x1e12838
int Lesson5::Lesson5Event43a() {
    RequireTeam(reportTeam, CB(Lesson5, Lesson5Event43));
    return 0;
}

class CSupportCursorTrigger final : public CExpression {
public:
    PlayerGoal Goal() const override { return {PlayerGoal::SupportCursor}; }
    bool Update(float) override {
        const auto* mc = game::CMovementCursor::Get();
        return mc->state != game::CMovementCursor::kStateOff && mc->mode == game::CMovementCursor::kModeTarget;
    }
};

// 0x1e12b38
int Lesson5::Lesson5Event44() {
    SkipAhead();
    PlayCinema("I_LessonFive_IndirectFire", m_6ec[0]);
    NextAfterLine(CB(Lesson5, Lesson5Event45));
    return 0;
}

// 0x1e12c60
int Lesson5::Lesson5Event45() {
    SkipAhead();
    Say("vo_tutorial_lesson5_pl_17");
    NextAfterLine(CB(Lesson5, Lesson5Event46));
    return 0;
}

// 0x1e12d80
int Lesson5::Lesson5Event46() {
    SkipAhead();
    game::CMovementCursor::Get()->supportAvailable = true;
    CScriptManager::Get()->LockInput(kActCursorAtWaypoint, false);
    RequireTeam(reportTeam, CB(Lesson5, OnRequestMS_UP));
    return 0;
}

// 0x1e0df98
int Lesson5::OnRequestMS_UP() {
    game::CHUDCmd::Get()->flags |= 0x8000u;
    Kill("Lesson5::OnGotMSCursor");
    HideAllIcons();
    m_icon[0x438]->SetVisible(true);
    CScriptManager::Get()->LockInput(kActDPadUp, false);
    BindWait(ActionCRC("Lesson5::OnRequestMS_X"));
    return 0;
}

// 0x1e0de00
int Lesson5::OnRequestMS_X() {
    HideAllIcons();
    m_icon[0x404]->SetVisible(true);
    auto* sm = CScriptManager::Get();
    sm->LockInput(kActButton11Repeat, false);
    sm->LockInput(kActSwitchTeam, true);
    sm->LockInput(kActSwitchTeamRepeat, true);
    BindWait(ActionCRC("Lesson5::OnGotMSCursor"));
    BindWait(ActionCRC("Lesson5::OnRequestMS_UP"));
    return 0;
}

// 0x1e0e138
int Lesson5::OnGotMSCursor() {
    HideAllIcons();
    Kill("Lesson5::OnRequestMS_UP");
    CScriptManager::Get()->LockAll(false);
    BindWait(ActionCRC("Lesson5::Lesson5Event47"));
    return 0;
}

// 0x1e12db8
int Lesson5::Lesson5Event47() {
    SkipAhead();
    // AllowAirstrike 0x1e0c290: CHUDCmd +0x114 |= 0x8000, L5_AirStrike the support target box
    game::CHUDCmd::Get()->flags |= 0x8000u;
    game::CMovementCursor::Get()->supportArea = CalcStrCRC("L5_AirStrike");
    BindWait(ActionCRC("Lesson5::Lesson5Event48"));
    return 0;
}

// 0x1e12ed0
int Lesson5::Lesson5Event48() {
    SkipAhead();
    Say("vo_tutorial_lesson5_pl_18");
    NextAfterLine(CB(Lesson5, Lesson5Event49));
    return 0;
}

// 0x1e12ff0
int Lesson5::Lesson5Event49() {
    SkipAhead();
    CScriptManager::Get()->LockAll(false);
    BindWait(ActionCRC("Lesson5::Lesson5Event50"));
    return 0;
}

// 0x1e0b3c0: the barrage on L5_AirstrikePoint (SetupAirstrike 0x1e0b328 made it the actual attack point) and the
// level's L5_explosion series (five MORTARSHELL explosions at L5_MortarParticles).
void Lesson5::CallAirstrike() {
    const auto* point = CScriptManager::Get()->GetSpawnLocator("L5_AirstrikePoint");
    if (point) game::CSpecialAssetManager::Get()->CreateMortarAttack(point->pos);
    CScriptManager::Get()->SetManualTrigger(true, CalcStrCRC("L5_explosionStart"));
}

// 0x1e13158
int Lesson5::Lesson5Event50() {
    SkipAhead();
    Say("vo_tutorial_lesson5_pilot_1");
    CallAirstrike();
    BindWait(ActionCRC("Lesson5::Lesson5Event51"));
    return 0;
}

// 0x1e13280
int Lesson5::Lesson5Event51() {
    SkipAhead();
    BindWait(ActionCRC("Lesson5::OnDestroyTank"));
    BindWait(ActionCRC("Lesson5::Lesson5Event52"));
    return 0;
}

// 0x1e0ac08
int Lesson5::OnDestroyTank() {
    Kill("Lesson5::TankFire0");
    Kill("Lesson5::TankFire1");
    // CVehicleScript::Kill, then SetActive(false): out, hidden and its AI cell off. Whoever it had under fire knows it.
    if (auto* vehicle = TrainingArmor()) {
        vehicle->Kill();
        vehicle->SetScriptActive(false);
    }
    const auto* target = CScriptManager::Get()->GetSpawnLocator("L5_AirstrikePoint");
    if (!target) return 0;
    auto pos = target->pos;
    pos.y += 0.5f;
    auto* props = game::CPropManager::Get();
    if (const auto* wreck = props->FindGenericProp(CalcStrCRC("L5_Armor_00Dead"))) {
        auto& world = *wreck->world;
        auto matrix = world.World(wreck->node);
        matrix.m[3][0] = pos.x;
        matrix.m[3][1] = pos.y;
        matrix.m[3][2] = pos.z;
        world.SetLocal(wreck->node, matrix);
        world.NodeAt(wreck->node).flags &= ~2u;
        if (wreck->aiCell) {
            wreck->aiCell->ClearFootprint();
            wreck->aiCell->SetMatrix(matrix);
            wreck->aiCell->CalcFootprint();
        }
    }
    effects::ParticleManager::Get()->CreateEffect(CalcStrCRC("ChopperMissileExplosion"), pos);
    return 0;
}

// 0x1e134f8
int Lesson5::Lesson5Event52() {
    SkipAhead();
    Say("vo_tutorial_lesson5_pl_19");
    ShowL5Objective("L5_Objective2");
    NextAfterLine(CB(Lesson5, Lesson5Event53));
    return 0;
}

// 0x1e13628
int Lesson5::Lesson5Event53() {
    SkipAhead();
    CScriptManager::Get()->LockAll(false);
    BindWait(ActionCRC("Lesson5::Lesson5Event54"));
    return 0;
}

// 0x1e137a0
int Lesson5::Lesson5Event54() {
    SkipAhead();
    Say("vo_tutorial_lesson5_pl_20");
    delivered = CreateManualTrigger(false, true, 0);
    BindWait(ActionCRC("Lesson5::OnCarryTeamHome"));
    BindWait(ActionCRC("Lesson5::OnAnyOneTeamHome"));
    NextAfterLine(CB(Lesson5, Lesson5Event55));
    return 0;
}

// 0x1e0b698
int Lesson5::OnAnyOneTeamHome() {
    Say("vo_tutorial_lesson5_pl_22");
    return 0;
}

// 0x1e0b6d0
int Lesson5::OnCarryTeamHome() {
    // The CASEVAC action has put the patient down and the station's medic has treated him (MAICASEVAC).
    delivered.get()->Set(true);
    return 0;
}

// 0x1e138c8
int Lesson5::Lesson5Event55() {
    SkipAhead();
    CScriptManager::Get()->LockAll(false);
    BindWait(ActionCRC("Lesson5::Lesson5Event56"));
    return 0;
}

// 0x1e13b20
int Lesson5::Lesson5Event56() {
    SkipAhead();
    ShowL5Objective("L5_needAid");
    BindWait(ActionCRC("Lesson5::Lesson5Event57"));
    return 0;
}

// 0x1e13c78
int Lesson5::Lesson5Event57() {
    SkipAhead();
    game::CHUDDPad::Get()->teamThreeCount = 3;  // CHUDDPad +0x228
    Say("vo_tutorial_lesson5_pl_23");
    NextAfterLine(CB(Lesson5, Lesson5Event58));
    return 0;
}

// 0x1e13db8
int Lesson5::Lesson5Event58() {
    SkipAhead();
    ShowL5Objective("exit");
    UnlockLesson();
    ActivateExit(5);
    BindWait(ActionCRC("Lesson5::Lesson5Event59"));
    return 0;
}

void Lesson5::RestoreReportWait(int team, uint32_t next) {
    reportTeam = team;
    m_22c = {};
    if (next == ActionCRC("Lesson5::Lesson5Event43")) m_22c = CB(Lesson5, Lesson5Event43);
    if (next == ActionCRC("Lesson5::OnRequestMS_UP")) m_22c = CB(Lesson5, OnRequestMS_UP);
}

// CScriptManager::Load 0x2ed738 reinstates pending actions. Use the same
// conditions when a wait starts and when loading it, without replaying
// the line, pickup or team change that started it.
void Lesson5::BindWait(uint32_t callback, bool immediate) {
    // OnCorrectTeam uses the always-true manual condition. OnRequestMS_X
    // arms the same callback on the two cursor conditions instead.
    if (immediate && callback == ActionCRC("Lesson5::OnRequestMS_UP")) {
        Action(CB(Lesson5, OnRequestMS_UP), m_348);
        return;
    }
    if (callback == ActionCRC("LessonBase::OnLessonFailed")) {
        OnEnableDeath();
        return;
    }
    if (callback == ActionCRC("LessonBase::OnCorrectTeam")) {
        Action(CB(LessonBase, OnCorrectTeam), CreateTrigger<CCurrentTeamTrigger>(reportTeam));
        return;
    }
#define WAIT(method, condition)                         \
    if (callback == ActionCRC("Lesson5::" #method)) {   \
        Action(CB(Lesson5, method), condition);          \
        return;                                         \
    }
    WAIT(Lesson5Event21, CreateTrigger<CIssueCommandTrigger>(kActL2, 0, false));
    WAIT(Lesson5Event22, m_334 && !m_218);
    WAIT(OnExpectReport, CreateTrigger<CBoxTrigger>(CalcStrCRC("L5_Trigger_01")));
    WAIT(Lesson5Event23, CreateTrigger<CBoxTrigger>(CalcStrCRC("L5_Trigger_Cinema_00")));
    WAIT(OnTheReport, CreateTrigger<CIssueCommandTrigger>(kActL2, 0, false));
    WAIT(Lesson5Event24, CreateTrigger<CIssueCommandTrigger>(kActL2, 0, false));
    WAIT(Lesson5Event25, m_334 && !m_218);
    WAIT(Lesson5Event26, m_334 && !m_218);
    WAIT(Lesson5Event27, IsInGPS());
    WAIT(Lesson5Event28, m_334 && !m_218);
    WAIT(Lesson5Event29, !IsInGPS());
    WAIT(Lesson5Event30, m_334 && !m_218);
    WAIT(Lesson5Event31, CreateTrigger<CPickUpTrigger>(m_710 ? m_710->human : nullptr));
    WAIT(Lesson5Event32, CreateTrigger<CIssueCommandTrigger>(kActButton6, 0, false) ||
          CreateTrigger<CTimerTrigger>(2.0f, false, true, false));
    WAIT(Lesson5Event33, m_334 && !m_218);
    WAIT(Lesson5Event34, CreateTrigger<CIssueCommandTrigger>(kActSwitchTeamRepeat, 0, false));
    WAIT(Lesson5Event35, m_334 && !m_218);
    WAIT(TankFire0, CreateTrigger<CBoxTrigger>(CalcStrCRC("L5_Trigger_02")));
    WAIT(TankFire1, CreateTrigger<CBoxTrigger>(CalcStrCRC("L5_Trigger_03")));
    WAIT(Lesson5Event36, CreateTrigger<CBoxTrigger>(CalcStrCRC("L5_Trigger_02")) || CreateTrigger<CBoxTrigger>(CalcStrCRC("L5_Trigger_03")));
    WAIT(Lesson5Event37, m_334 && !m_218);
    WAIT(Lesson5Event38, IsInGPS());
    WAIT(Lesson5Event39, m_334 && !m_218);
    WAIT(Lesson5Event40, !IsInGPS());
    WAIT(Lesson5Event41, CreateTrigger<CBoxTrigger>(CalcStrCRC("L5_mendezAirstrike")) ||
          CreateTrigger<CBoxTrigger>(CalcStrCRC("L5_williamsAirstrike")));
    WAIT(Lesson5Event42, CreateTrigger<CIssueCommandTrigger>(kActL2, 0, false));
    WAIT(Lesson5Event43a, m_334 && !m_218);
    WAIT(Lesson5Event44, CreateTrigger<CGrenadeCursorTrigger>());
    WAIT(Lesson5Event45, m_334 && !m_218);
    WAIT(Lesson5Event46, m_334 && !m_218);
    WAIT(OnRequestMS_X, CreateTrigger<CGrenadeCursorTrigger>() || CreateTrigger<CSupportCursorTrigger>());
    WAIT(OnGotMSCursor, CreateTrigger<CSupportCursorTrigger>());
    WAIT(OnRequestMS_UP, !CreateTrigger<CSupportCursorTrigger>() && !CreateTrigger<CGrenadeCursorTrigger>());
    WAIT(Lesson5Event47, m_348);
    WAIT(Lesson5Event48, m_348);
    WAIT(Lesson5Event49, m_334 && !m_218);
    WAIT(Lesson5Event50, CreateTrigger<CSpecialAssetTrigger>());
    WAIT(Lesson5Event51, m_348);
    WAIT(OnDestroyTank, CreateTrigger<CTimerTrigger>(7.0f, false, true, false));
    WAIT(Lesson5Event52, CreateTrigger<CIssueCommandTrigger>(kActButton6, 0, false) ||
          CreateTrigger<CTimerTrigger>(23.5f, false, true, false));
    WAIT(Lesson5Event53, m_334 && !m_218);
    WAIT(Lesson5Event54, CreateTrigger<CBoxTrigger>(CalcStrCRC("L5_Trigger_05")));
    WAIT(OnCarryTeamHome, CreateTrigger<CCasevacTrigger>(m_710));
    WAIT(OnAnyOneTeamHome, CreateTrigger<CBoxTrigger>(CalcStrCRC("L5_AlphaCASEVAC")) ||
          CreateTrigger<CBoxTrigger>(CalcStrCRC("L5_BravoCASEVAC")) || CreateTrigger<CBoxTrigger>(CalcStrCRC("L5_CharlieCASEVAC")));
    WAIT(Lesson5Event55, m_334 && !m_218);
    WAIT(Lesson5Event56, CreateTrigger<CBoxTrigger>(CalcStrCRC("L5_AlphaCASEVAC")) &&
          CreateTrigger<CBoxTrigger>(CalcStrCRC("L5_BravoCASEVAC")) && CreateTrigger<CBoxTrigger>(CalcStrCRC("L5_CharlieCASEVAC")));
    WAIT(Lesson5Event57, delivered);
    WAIT(Lesson5Event58, m_334 && !m_218);
    WAIT(Lesson5Event59, m_4c4);
    WAIT(Lesson5Event43, m_348);
#undef WAIT
    for (int i = 0; i < 8; ++i) WatchActor(i, callback);
}

// 0x1e13f00
int Lesson5::Lesson5Event59() {
    SkipAhead();
    OnLessonComplete();
    return 0;
}

}  // namespace fsw::script
