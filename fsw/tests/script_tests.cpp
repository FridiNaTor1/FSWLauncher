// Tests for the script system (fsw/script) and the lesson's speech: the expressions' operators and update references,
// the script actions' order / delay / kill (CScriptManager::Update 0x2ee900, CScriptAction::Process 0x2f4a20), the
// HUD's lockable action ids (GetDigitalIndex 0x2ef6b8 / GetAnalogIndex 0x2ef7c0) and the locks, the CIN / CSV
// readers, the HUD widgets (the table, the fades, the word wrap, the frame, the info text and objective box, the
// training icons' projection), the orator's cue names and Busy rule (CAIOrator 0x29fd20..), the MPAT / SPWN records. `--data` reads
// train1.CIN and Speech.mma from FSW_TEST_INSTALL (exit 77 when not set): Lesson 1's first lines and their cues.
#include "game/pc_options.h"
#include "zero/input.h"
#include "game/dev_protection.h"
#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "game/ai.h"
#include "game/report.h"
#include "game/ai_cellmap.h"
#include "game/ai_actions.h"
#include "game/ai_fire.h"
#include "game/ai_los.h"
#include "game/ai_tuning.h"
#include "game/ai_voice.h"
#include "managers/random_manager.h"
#include "game/cinematic.h"
#include "game/camera.h"
#include "game/hud_cmd.h"
#include "game/kbm_input.h"
#include "ui/ui_kbm.h"
#include "game/hud_dpad.h"
#include "game/movement_cursor.h"
#include "game/target_cursor.h"
#include "render/draw2d.h"
#include "game/hud_compass.h"
#include "game/hud_config.h"
#include "game/hud_designators.h"
#include "game/inven.h"
#include "game/hud_gps.h"
#include "platform/xr_equipment.h"
#include "game/hud_widgets.h"
#include "game/level_data.h"
#include "game/objects.h"
#include "game/objective_manager.h"
#include "game/orator.h"
#include "game/players.h"
#include "game/physics.h"
#include "game/zero_world.h"
#include "game/scene_manager.h"
#include "game/rules_manager.h"
#include "game/ui_config.h"
#include "game/weapon.h"
#include "interface/crc.h"
#include "main/fswfile.h"
#include "main/location.h"
#include "main/pakview.h"
#include "main/settings.h"
#include "main/wld.h"
#include "mmi/system.h"
#include "render/display_list.h"
#include "script/chapter1.h"
#include "script/chapter2.h"
#include "script/chapter3.h"
#include "script/chapter4.h"
#include "script/chapter5.h"
#include "script/chapter6.h"
#include "script/expression.h"
#include "script/player_goals.h"
#include "script/training.h"
#include "ui/shell.h"
#include "script/script.h"
#include <sstream>
#include "script/checkpoint.h"
#include "script/script_manager.h"
#include "script/triggers.h"
#include "import/ps2/mma.h"
#include "sound/sound_engine.h"

using namespace fsw;
using namespace fsw::script;

static int g_failures = 0, g_checks = 0;

// CBehavior::OnActivate leaves its OnDetectGrenade action armed for the behaviour's lifetime
static bool OnlyDetectPending(const game::CAISoldier& soldier) {
    for (const auto crc : CScriptManager::Get()->PendingActions())
        if (crc != CScript::DetectGrenadeKey(&soldier)) return false;
    return true;
}
#define CHECK(cond)                                                                    \
    do {                                                                               \
        ++g_checks;                                                                    \
        if (!(cond)) {                                                                 \
            ++g_failures;                                                              \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                \
        }                                                                              \
    } while (0)

namespace {

// a leaf whose value the test sets (its Update returns it, as a trigger's recomputation would)
class TestLeaf : public CExpression {
public:
    bool next = false;
    int updates = 0;
    bool Update(float) override {
        ++updates;
        return next;
    }
};

void Put32(std::vector<uint8_t>& b, size_t at, uint32_t v) {
    if (b.size() < at + 4) b.resize(at + 4);
    std::memcpy(b.data() + at, &v, 4);
}
void PutF(std::vector<uint8_t>& b, size_t at, float v) {
    uint32_t u;
    std::memcpy(&u, &v, 4);
    Put32(b, at, u);
}

// CNPCScript::Setup 0x2e7f38 / CNPCCinematic::Setup 0x2e7de0: a teamless NPC gets +0x98 bit 17 and loses bit 18;
// a CNPCCinematic one is invincible and inflicts no damage (CHuman +0x209 / +0x208)
void testNPCScriptSetup() {
    auto* sm = CScriptManager::Get();
    sm->Reset();
    game::CSoldier cinematicBody, plainBody, squadBody;
    game::CAISoldier cinematic, plain, squad;
    game::CAITeam team;
    cinematic.name = CalcStrCRC("NPCCinematicTest");
    plain.name = CalcStrCRC("NPCPlainTest");
    squad.name = CalcStrCRC("NPCSquadTest");
    cinematic.body = cinematic.human = &cinematicBody;
    plain.body = plain.human = &plainBody;
    squad.body = squad.human = &squadBody;
    squad.team = &team;
    for (auto* a : {&cinematic, &plain, &squad}) a->flags98 = uint64_t(1) << 18;
    AttachHumanScript(&cinematic, true, CalcStrCRC("CNPCCinematic"));
    AttachHumanScript(&plain, true, CalcStrCRC("CNPCScript"));
    AttachHumanScript(&squad, true, CalcStrCRC("CNPCScript"));
    CHECK(cinematic.flags98 == 0x20000 && cinematicBody.invincible && !cinematicBody.inflictsDamage);
    CHECK(plain.flags98 == 0x20000 && !plainBody.invincible && plainBody.inflictsDamage);
    CHECK(squad.flags98 == (uint64_t(1) << 18) && !squadBody.invincible && squadBody.inflictsDamage);
    sm->Reset();
}

void testHumanActivation() {
    auto* sm = CScriptManager::Get();
    sm->Reset();
    game::CSoldier body;
    game::CAISoldier actor;
    actor.name = CalcStrCRC("Participant");
    actor.human = &body;
    body.aiSoldier = &actor;
    body.DeActivate();
    AttachHumanScript(&actor, false);
    auto* script = sm->GetScript(actor.name);
    // The level script temporarily enables the actor. Its own entry
    // still has to apply the initial state when the walk reaches it.
    SetHumanActive(&actor, true);
    CHECK(script && script->active && body.physicsActive && (actor.actorFlags & 2));
    sm->Activate();
    CHECK(script && !script->active && !body.physicsActive && !(actor.actorFlags & 2));
    SetHumanActive(&actor, true);
    CHECK(body.physicsActive && (actor.actorFlags & 2));
    // Repeating an activation must not restart the fade.
    body.alpha = 0.5f;
    SetHumanActive(&actor, true);
    CHECK(body.alpha == 0.5f);
    sm->Reset();
    CHECK(!sm->GetScript(actor.name));
    SetHumanActive(&actor, false);
    CHECK(!body.physicsActive && !(actor.actorFlags & 2));
}

void testScriptTargets() {
    auto* sm = CScriptManager::Get();
    auto* ai = game::CAIManager::Get();
    sm->Reset();
    ai->Reset();
    game::CSoldier body, firstBody, secondBody;
    game::CAISoldier observer;
    observer.body = observer.human = &body;
    observer.scanDir = {0, 0, 1};
    observer.scanFov = 100;
    firstBody.curPos = {0, 0, 10};
    secondBody.curPos = {0, 0, 20};
    auto* first = ai->NewSoldier(1, &firstBody, 0, 1);
    ai->AddSoldier(first, 0);
    sm->Activate();
    CHECK(sm->GetHumanTargetList().empty());
    sm->Update(0.02f);
    CHECK(sm->GetHumanTargetList().size() == 1 && sm->GetHumanTargetList().front() == first);
    auto* second = ai->NewSoldier(2, &secondBody, 0, 1);
    ai->AddSoldier(second, 0);
    observer.threatTracker.Search(observer, {first, second});
    CSeeTrigger sight(&observer, CalcStrCRC("TF_OPFORS"));
    CHECK(sm->GetHumanTargetList().size() == 1);
    CHECK(sight.Update(0) && sight.seen == first);
    sm->Update(0.02f);
    const auto& targets = sm->GetHumanTargetList();
    CHECK(targets.size() == 2 && targets[0] == second && targets[1] == first);
    CHECK(sight.Update(0) && sight.seen == second);
    CHECK(ai->GetHumanTargetList().front() == first);

    auto* watcher = ai->NewSoldier(200, &body, 0, 0);
    watcher->scanDir = observer.scanDir;
    watcher->scanFov = observer.scanFov;
    game::LevelData level;
    game::CWeapon equipped;
    equipped.typeCrc = 0x215dff0fu;
    body.weapons[0] = &equipped;
    first->hostileSides |= 1;
    first->threatTracker.Incoming(*first, *watcher, 2);
    level.engagedTriggers = {{14, first->name, 0x4ddb9780}, {15, first->name, 0x777caf31},
                             {16, 999, 0x777caf31}};
    level.vehicleMoves.emplace_back().triggers = {{14}, {15}, {16}};
    level.seeTriggers.push_back({27, watcher->name, CalcStrCRC("TF_OPFORS")});
    level.actorMoves.emplace_back().triggers = {{27}};
    sm->BindVehicleTriggers(level);
    CHECK(sm->FindLevelTrigger(27));
    const auto* suppressed = sm->FindLevelTrigger(14);
    const auto* heavy = sm->FindLevelTrigger(15);
    CHECK(suppressed && heavy && !sm->FindLevelTrigger(16));
    if (suppressed && heavy) {
        CHECK(suppressed->Evaluate() && !heavy->Evaluate());
        body.attackScoreModifier = 1;
        first->threatTracker.Incoming(*first, *watcher, 1);
        for (int i = 0; i < 2; ++i) {
            sm->Update(0.02f);
            CHECK(suppressed->Evaluate() && !heavy->Evaluate());
        }
        sm->Update(0.02f);
        CHECK(!suppressed->Evaluate() && heavy->Evaluate());
        first->flags98 |= 1ull << 21;
        CHECK(CEngagedTrigger(first, 0x4ddb9780).Update(0));
        first->flags98 &= ~(1ull << 21);
        first->side = 0;
        CHECK(!CEngagedTrigger(first, 0x777caf31).Update(0));
        first->side = 1;
    }
    body.weapons[0] = nullptr;
    body.attackScoreModifier = 0;
    level.stressTriggers = {{17, watcher->name, 1.5f}};
    level.vehicleEffects.emplace_back().triggers = {{17}};
    sm->BindVehicleTriggers(level);
    const auto* calm = sm->FindLevelTrigger(17);
    CHECK(calm && calm->Evaluate());
    if (calm) {
        auto& detected = game::CAITuning::Get()->stressBulletdetected;
        const float saved = detected;
        detected = 3;
        watcher->hostileSides |= 2;
        watcher->threatTracker.Incoming(*watcher, *first, 1, 0.5f);
        detected = saved;
        sm->Update(0.02f);
        CHECK(watcher->stress == 1.5f && calm->Evaluate());
        watcher->AddStress(100);
        sm->Update(0.02f);
        CHECK(watcher->stress == 100 && !calm->Evaluate());
        watcher->AddStress(-101);
        sm->Update(0.02f);
        CHECK(watcher->stress == 0 && calm->Evaluate());
        first->AddStress(1);
        CHECK(first->stress == 0);
    }
    level.detectedTriggers = {{18, first->name}};
    level.bulletTriggers = {{19, watcher->name, 2, 1, 4}};
    level.vehicleEffects.emplace_back().triggers = {{18}};
    level.permanentTriggers.push_back({21, 22, 0, true, {{19}, {23, 4}}});
    const auto center = watcher->GetWorldPos();
    watcher->threatTracker.Incoming(*watcher, *first, 1, 1, center + scene::Vec3{0, 2, 0});
    sm->BindVehicleTriggers(level);
    const auto* spotted = sm->FindLevelTrigger(18);
    const auto* nearby = sm->FindLevelTrigger(19);
    CHECK(spotted && !spotted->Evaluate() && !firstBody.detected);
    CHECK(nearby && nearby->Evaluate());
    CBulletTrigger wrongSide(watcher, {0, watcher->name, 1, 1, 4});
    CHECK(!wrongSide.Update(0));
    watcher->threatTracker.Incoming(*watcher, *first, 1, 1, center + scene::Vec3{0, 2.1f, 0});
    sm->Update(0.02f);
    CHECK(nearby && !nearby->Evaluate());
    watcher->threatTracker.Incoming(*watcher, *first, 2, 1, {});
    sm->Update(0.02f);
    CHECK(nearby && !nearby->Evaluate());
    level.coverTriggers = {{13, watcher->name, 50}};
    level.vehicleEffects.emplace_back().triggers = {{13}};
    level.seeTriggers = {{10, watcher->name, CalcStrCRC("TF_OPFORS")}, {11, watcher->name, first->name},
                         {12, 999, first->name}};
    level.vehicleMoves = {{42, {{10}, {11, 2}}, "first"}, {43, {{10}, {12, 3}}, "second"}};
    sm->BindVehicleTriggers(level);
    const auto* damaged = sm->FindLevelTrigger(13);
    CHECK(damaged);
    if (damaged) {
        game::CAICellEdge edge;
        game::CCoverZone zone;
        watcher->cacheEdge = &edge;
        sm->Update(0.02f);
        CHECK(!damaged->Evaluate());
        edge.coverZone = &zone;
        zone.health = 0.5f;
        sm->Update(0.02f);
        CHECK(!damaged->Evaluate());
        zone.health = 0.49f;
        sm->Update(0.02f);
        CHECK(damaged->Evaluate());
        watcher->cacheEdge = nullptr;
        sm->Update(0.02f);
        CHECK(!damaged->Evaluate());
    }
    const auto* group = sm->FindLevelTrigger(10);
    const auto* named = sm->FindLevelTrigger(11);
    CHECK(group && named && !sm->FindLevelTrigger(12));
    if (group && named) {
        sm->Update(0.02f);
        CHECK(!group->Evaluate() && !named->Evaluate());
        watcher->threatTracker.Search(*watcher, {second});
        sm->Update(0.02f);
        CHECK(group->Evaluate() && !named->Evaluate());
        watcher->threatTracker.Search(*watcher, {first, second});
        sm->Update(0.02f);
        CHECK(spotted && spotted->Evaluate() && firstBody.detected);
        sm->Update(0.02f);
        CHECK(spotted && !spotted->Evaluate() && !firstBody.detected);
        CHECK(group->Evaluate() && named->Evaluate());
    }
    for (unsigned i = 3; i <= 129; ++i) ai->AddSoldier(ai->NewSoldier(i, nullptr, 0, 1), 0);
    sm->Update(0.02f);
    CHECK(targets.size() == 128 && targets.back() == second);
    sm->Reset();
    CHECK(targets.empty());
    ai->Reset();
}

void testDownTrigger() {
    game::CAISoldier actor;
    game::CSoldier body;
    CDownTrigger down(&actor);
    CFacingDirectionTrigger facing(&actor, {}, -1.0f);
    CHECK(!CDownTrigger(nullptr).Update(0));
    CHECK(!down.Update(0));
    actor.body = actor.human = &body;
    body.physicsActive = true;
    for (int state : {3, 4, 5, 6, 7, 0}) {
        body.bodyState = state;
        const bool out = state == 4 || state == 5 || state == 6;
        CHECK(down.Update(0) == out);
        CHECK(facing.Update(0) == !out);
    }
    actor.actorFlags &= ~2u;
    CHECK(!facing.Update(0));
    actor.actorFlags |= 2;
    body.physicsActive = false;
    CHECK(facing.Update(0));
}

void testLessonFiveProtection() {
    auto* ai = game::CAIManager::Get();
    ai->Reset();
    auto* sm = CScriptManager::Get();
    sm->Reset();
    game::CObjectiveManager::Get()->Initialise();
    game::CSoldier first, second, alpha;
    ai->NewSoldier(CalcStrCRC("NPCSoldier1"), &first, 1, 0);
    ai->NewSoldier(CalcStrCRC("NPCSoldier2"), &second, 2, 0);
    ai->AddUSSoldier(ai->NewSoldier(CalcStrCRC("test_alpha"), &alpha, 4, 0), game::kTeam0);
    alpha.invincible = true;
    Lesson5 lesson;
    lesson.active = true;
    CHECK(lesson.Setup());
    CHECK(first.invincible && second.invincible && !alpha.invincible);
    lesson.MakeThirdAsset();
    CHECK(!first.invincible && !second.invincible);
    sm->Reset();
    ai->Reset();
    game::CObjectiveManager::Get()->Initialise();
}

// CAITeam::LoadSave 0x24f6c0 / CInvenManager::LoadSave 0x13b380: a mission checkpoint taken with the third asset in
// the squad brings its members and its inventory back after the chapter's OnActivate removed them, and a save taken
// with the third asset selected loads into its view.
void testThirdAssetCheckpoint() {
    auto& sm = *CScriptManager::Get();
    sm.Reset();
    sm.Activate();
    auto* ai = game::CAIManager::Get();
    ai->Reset();
    game::CSoldier alpha, bravo, engineer;
    // (bodies without animation tables: the fire teams as bodies only, the engineer outside the active roster)
    ai->AddUSSoldier(ai->NewSoldier(CalcStrCRC("test_alpha"), nullptr, 4, 0, &alpha), game::kTeam0);
    ai->AddUSSoldier(ai->NewSoldier(CalcStrCRC("test_bravo"), nullptr, 4, 0, &bravo), game::kTeam1);
    auto* actor = ai->NewSoldier(CalcStrCRC("NPCSoldier1"), &engineer, 4, 0);
    actor->actorFlags &= ~2u;
    auto* inven = game::CInvenManager::Get()->GetTeamInven(3);
    const int rockets = inven->GetQuantity(1);
    auto* team = ai->AddThirdAssetMember(actor);
    CHECK(team && ai->GetTeamFromUI(3) == team && actor->team == team && team->leader == actor);
    inven->SetQuantity(1, 3);
    auto* hud = game::CHUDCmd::Get();
    const auto snapshot = CaptureCheckpoint(Checkpoint::Oscar);
    CHECK(snapshot.find(" Charlie 1 " + std::to_string(actor->name) + " ") != std::string::npos);
    // what the chapter's OnActivate does on the reloaded level
    CHECK(ai->RemoveThirdAssetMember(actor));
    inven->SetQuantity(1, 7);
    CHECK(!ai->GetTeamFromUI(3) && !actor->team);
    CHECK(DevRestoreCheckpoint(Checkpoint::Oscar, snapshot));
    CHECK(ai->GetTeamFromUI(3) && actor->team == ai->GetTeamFromUI(3) && ai->GetTeamFromUI(3)->leader == actor);
    CHECK(inven->GetQuantity(1) == 3 && engineer.GetInven() == inven);
    // saved with Charlie selected
    if (hud->GetCurrTeam() != 3) hud->SwitchTeams(3, true);
    CHECK(hud->GetCurrTeam() == 3);
    const auto viewing = CaptureCheckpoint(Checkpoint::Oscar);
    CHECK(ai->RemoveThirdAssetMember(actor));
    CHECK(DevRestoreCheckpoint(Checkpoint::Oscar, viewing));
    CHECK(hud->GetCurrTeam() == 3 && ai->GetTeamFromUI(3) && actor->team);
    CHECK(ai->RemoveThirdAssetMember(actor));
    // a third asset view with no third asset in the save is refused
    auto empty = viewing;
    const auto at = empty.find(" Charlie 1 ");
    empty.replace(at, std::string(" Charlie 1 ").size() + std::to_string(actor->name).size(), " Charlie 0");
    CHECK(!DevRestoreCheckpoint(Checkpoint::Oscar, empty));
    hud->SwitchTeams(hud->GetDefaultTeam(), true);
    inven->SetQuantity(1, rockets);
    sm.Reset();
    ai->Reset();
}

void testCameraCheckpoint() {
    using namespace game;
    auto* sm = CScriptManager::Get();
    auto* ai = CAIManager::Get();
    sm->Reset();
    sm->Activate();
    ai->Reset();
    ZeroWorld world;
    auto tables = std::make_unique<SoldierTables>();
    CSoldier alpha, bravo, rifle;
    auto add = [&](CSoldier& s, uint32_t name, uint32_t team, int role) {
        s.world = &world;
        s.node = world.NewObject(name);
        s.tables = tables.get();
        s.aiSoldier = ai->NewSoldier(name, &s, role, 0);
        ai->AddUSSoldier(s.aiSoldier, team);
    };
    add(alpha, 1, kTeam0, 4);
    add(bravo, 2, kTeam1, 4);
    add(rifle, 3, kTeam1, 1);
    auto setup = [&] {
        auto* hud = CHUDCmd::Get();
        hud->Reset();
        hud->world = &world;
        CCameraManager::Get()->Reset();
        CCameraManager::Get()->Setup(nullptr);
        hud->SwitchTeams(hud->GetDefaultTeam(), true);
    };
    setup();
    auto* hud = CHUDCmd::Get();
    hud->SwitchTeams(2, true);
    hud->viewed = rifle.aiSoldier;
    auto* cam = CCameraManager::Get()->Main();
    // Main camera, even during a blend. The control azimuth can differ from the forward row.
    CCameraManager::Get()->SetActiveCamera(kCamBlend);
    CFCamMisc::CalcOrient(-0.2f, 0.1f, &cam->physics.matrix);
    cam->physics.CutTo({-82.18017f, 2.07331f, -41.28867f}, -0.2f, 0.1f);
    cam->azimuth = -0.12936f;
    const auto save = CaptureCheckpoint(Checkpoint::Oscar);
    setup();
    cam->physics.velocity = {1, 2, 3};
    auto previous = save.substr(0, save.find(" Casevacs "));
    previous.replace(previous.find("World20"), 7, "World19");
    const auto at = save.find(" Cameras ");
    CHECK(at != std::string::npos);
    if (at != std::string::npos) {
        CHECK(!DevRestoreCheckpoint(Checkpoint::Oscar, previous.substr(0, previous.rfind(' '))));
        CHECK(!DevRestoreCheckpoint(Checkpoint::Oscar, previous.substr(0, at) + " Cameras 1 99"));
        CHECK(hud->GetCurrTeam() == 1 && cam->physics.velocity.x == 1);
    }
    CHECK(DevRestoreCheckpoint(Checkpoint::Oscar, save));
    CHECK(hud->GetCurrTeam() == 2 && hud->viewed == bravo.aiSoldier && hud->selected == bravo.aiSoldier);
    CHECK(cam->viewed == bravo.node && cam->reference == bravo.node && cam->state == 1);
    const auto p = cam->GetWorldMatrix().Translation();
    CHECK(p.x == -82.18017f && p.y == 2.07331f && p.z == -41.28867f);
    CHECK(cam->azimuth == -0.12936f && cam->physics.velocity.x == 0);
    CHECK(std::fabs(cam->physics.azimuth.value + 0.2f) < 0.001f);
    CHECK(std::fabs(cam->physics.inclination.value - 0.1f) < 0.001f);
    if (at != std::string::npos) {
        setup();
        CHECK(DevRestoreCheckpoint(Checkpoint::Oscar, previous));
        CHECK(cam->azimuth == -0.12936f && hud->viewed == bravo.aiSoldier);
        auto legacy = save.substr(0, at);
        legacy.replace(legacy.find("World20"), 7, "World18");
        setup();
        CHECK(DevRestoreCheckpoint(Checkpoint::Oscar, legacy));
        CHECK(hud->viewed == bravo.aiSoldier && cam->reference == bravo.node);
    }
    coop::Configure(coop::Mode::Online);
    setup();
    CHECK(DevRestoreCheckpoint(Checkpoint::Oscar, save));
    CHECK(hud->GetCurrTeam() == 1 && hud->viewed == alpha.aiSoldier && cam->azimuth != -0.12936f);
    coop::Configure(coop::Mode::Split);
    coop::ForEachView([&] {
        setup();
        CCameraManager::Get()->Main()->azimuth = 0.5f + coop::Index();
    });
    const auto split = CaptureCheckpoint(Checkpoint::Oscar);
    coop::ForEachView(setup);
    CHECK(DevRestoreCheckpoint(Checkpoint::Oscar, split));
    coop::ForEachView([&] {
        CHECK(CCameraManager::Get()->Main()->azimuth == 0.5f + coop::Index());
        CHECK(CHUDCmd::Get()->viewed == (coop::Index() ? bravo.aiSoldier : alpha.aiSoldier));
        CHUDCmd::Get()->Reset();
        CCameraManager::Get()->Reset();
    });
    coop::Configure(coop::Mode::Solo);
    sm->Reset();
    ai->Reset();
}

void testCarryCheckpoint() {
    auto* sm = CScriptManager::Get();
    sm->Reset();
    sm->Activate();
    auto* ai = game::CAIManager::Get();
    ai->Reset();
    game::CSoldier alpha, bravo, patient;
    auto tables = std::make_unique<game::SoldierTables>();
    alpha.tables = patient.tables = tables.get();
    auto* helper = alpha.aiSoldier = ai->NewSoldier(1, &alpha, 4, 0);
    auto* casualty = patient.aiSoldier = ai->NewSoldier(2, &patient, 1, 0);
    ai->AddUSSoldier(helper, game::kTeam0);
    ai->AddUSSoldier(casualty, game::kTeam0);
    ai->AddUSSoldier(ai->NewSoldier(3, nullptr, 4, 0, &bravo), game::kTeam1);
    auto* hud = game::CHUDCmd::Get();
    hud->SwitchTeams(1, true);
    patient.bodyState = 4;
    ai->RemoveCasualty(*casualty);
    casualty->flags98 |= 0x80;
    patient.carrier = &alpha;
    alpha.carried = &patient;
    alpha.idleReq = game::IDLE_KNL_CARRY;
    auto saved = CaptureCheckpoint(Checkpoint::Kilo);
    const auto start = saved.find(" Carry ");
    CHECK(saved.find(" Carry 1 2 0 ") != std::string::npos);
    auto reset = [&] {
        patient.bodyState = 0;
        patient.carrier = alpha.carried = nullptr;
        patient.bodyBlendTime = -1;
        helper->flags98 = 1ull << 31;
        casualty->flags98 = 0;
        ai->Rejoin(*casualty);
        CHECK(hud->GetAISoldier(4) == casualty);
    };
    auto restore = [&](const std::string& snapshot) {
        CHECK(DevRestoreCheckpoint(Checkpoint::Kilo, snapshot));
        CHECK(helper->IsCarrying() && casualty->IsCarried());
        CHECK(alpha.carried == &patient && patient.carrier == &alpha && patient.bodyBlendTime == 1.25f);
        CHECK((helper->flags98 & ((1ull << 31) | (1ull << 35))) == (1ull << 35));
        CHECK(casualty->IsDeadOrKnockedOut() && (casualty->flags98 & 0x80));
        CHECK(casualty->team == helper->team && helper->team->soldiers.size() == 1);
        CHECK(hud->GetAISoldier(4) == helper && helper->team->leader == helper);
    };
    reset();
    if (start != std::string::npos) {
        for (const char* invalid : {"", "1 1", "1 9", "1 2 1 2"}) {
            auto bad = saved;
            bad.replace(start + 7, 3, invalid);
            CHECK(!DevRestoreCheckpoint(Checkpoint::Kilo, bad));
            CHECK(!alpha.carried && !patient.carrier && patient.bodyState == 0);
        }
        auto legacy = saved.substr(0, start);
        legacy.replace(legacy.find("World20"), 7, "World17");
        restore(legacy);
        reset();
    }
    restore(saved);
    sm->Reset();
    ai->Reset();
}

void testLessonCheckpoint() {
    auto& sm = *CScriptManager::Get();
    auto makeLesson = [&]() {
        sm.Reset();
        auto lesson = std::make_unique<Lesson5>();
        auto* ptr = lesson.get();
        ptr->crc = CalcStrCRC(ptr->Name());
        sm.AttachScript(std::move(lesson));
        sm.Activate();
        return ptr;
    };
    auto* lesson = makeLesson();
    lesson->smokeSuggested = true;
    auto* pad = game::CHUDDPad::Get();
    const auto count = pad->teamThreeCount;
    pad->teamThreeCount = 2;
    fsw::script::CBitStream bits;
    lesson->LoadSave(bits, true);
    CHECK(bits.bits.size() == 34);
    lesson->BindWait(ActionCRC("Lesson5::Lesson5Event32"));
    sm.Update(.1f);
    sm.Update(.25f);
    const auto actions = sm.SaveActions();
    CHECK(actions.size() == 1 && actions.front().continuation && actions.front().timers.size() == 1);
    lesson = makeLesson();
    pad->teamThreeCount = 1;
    sm.RestoreActions(actions);
    lesson->LoadSave(bits, false);
    CHECK(pad->teamThreeCount == 2 && lesson->smokeSuggested && !lesson->thirdAsset);
    const auto restored = sm.SaveActions();
    CHECK(restored.size() == 1 && restored.front().callback == ActionCRC("Lesson5::Lesson5Event32") &&
          actions.size() == 1 && !restored.front().timers.empty() &&
          restored.front().timers == actions.front().timers && restored.front().timers.front() > 0);
    // Exercise the persisted world and the queued restore on a fresh
    // script, without a level, cinematics or input playback.
    auto* ai = game::CAIManager::Get();
    ai->Reset();
    game::CSoldier alpha, bravo;
    auto* first = ai->NewSoldier(1, nullptr, 4, 0, &alpha);
    auto* second = ai->NewSoldier(2, nullptr, 4, 0, &bravo);
    ai->AddUSSoldier(first, game::kTeam0);
    ai->AddUSSoldier(second, game::kTeam1);
    alpha.curPos.x = 7;
    first->scanFacing = {.25f, .5f, .75f};
    first->scanLimitLo = .625f;
    first->scanLimitHi = 5.25f;
    first->scanFov = 17.f;
    first->scanFlags = 0x45;
    second->scanFlags = 8;
    first->role = 3, first->slot = 2, first->ammoCheckedFire = 1, first->fovDot = .5f;
    game::CHUDDesignatorManager::Get()->RestoreRecon({{second, {4, 5, 6}}});
    lesson->active = true;
    lesson->m_670 = {2, 9};
    lesson->RestoreReportWait(2, ActionCRC("Lesson5::Lesson5Event43"));
    auto* objectives = game::CObjectiveManager::Get();
    objectives->Initialise();
    objectives->AddObjective(42, nullptr, 0, 0);
    objectives->ActivateObjective(42, false);
    objectives->Update(2.75f);
    const auto snapshot = CaptureCheckpoint(Checkpoint::Training);
    objectives->DeActivateAllObjectives();
    objectives->Update(3.0f);
    CHECK(snapshot.starts_with("FSW-Training-1 "));
    lesson = makeLesson();
    lesson->active = true;
    alpha.curPos.x = 0;
    pad->teamThreeCount = 1;
    CHECK(!DevRestoreCheckpoint(Checkpoint::Oscar, snapshot));
    // The responding leader travels with the snapshot, even on a peer
    // that did not run the local save callback. Reject stale references.
    const auto reply = CaptureCheckpoint(Checkpoint::Training, 1);
    CHECK(snapshot.find(" World20 0 2.25 ") != std::string::npos);
    CHECK(reply.find(" World20 1 ") != std::string::npos);
    CHECK(!DevRestoreCheckpoint(Checkpoint::Training, CaptureCheckpoint(Checkpoint::Training, 9999)));
    first->scanFacing = {};
    first->scanLimitLo = first->scanLimitHi = first->scanFov = 0;
    first->scanFlags = second->scanFlags = 0;
    first->scanDir = {1, 0, 0};
    first->scanTimer = 3;
    first->scanWait = 4;
    first->role = 1, first->slot = 0, first->ammoCheckedFire = 0, first->fovDot.reset();
    game::CHUDDesignatorManager::Get()->RestoreRecon({});
    CHECK(!DevRestoreCheckpoint(Checkpoint::Training, snapshot.substr(0, snapshot.rfind(' '))));
    CHECK(first->scanFlags == 0);
    CHECK(DevRestoreCheckpoint(Checkpoint::Training, snapshot));
    CHECK(first->scanFacing.x == .25f && first->scanFacing.y == .5f && first->scanFacing.z == .75f);
    CHECK(first->scanLimitLo == .625f && first->scanLimitHi == 5.25f && first->scanFov == 17.f);
    CHECK(first->scanFlags == 0x45 && second->scanFlags == 8);
    CHECK(first->scanDir.x == 1 && first->scanTimer == 3 && first->scanWait == 4);
    CHECK(first->role == 3 && first->slot == 2 && first->ammoCheckedFire == 1 && first->fovDot == .5f);
    CHECK(!second->fovDot && second->role == 4);
    const auto& recon = game::CHUDDesignatorManager::Get()->ReconContacts();
    CHECK(recon.size() == 1 && recon[0].soldier == second && recon[0].position.y == 5 && !recon[0].vehicle);
    CHECK(objectives->IsActive(0) && objectives->FlashTime() == 2.25f);
    CHECK(alpha.curPos.x == 7 && pad->teamThreeCount == 2 && lesson->smokeSuggested);
    CHECK(lesson->m_670 == std::vector<int>({2, 9}));
    CHECK(lesson->reportTeam == 2 && lesson->m_22c.crc == ActionCRC("Lesson5::Lesson5Event43"));
    const auto pending = sm.SaveActions();
    CHECK(pending.size() == 1 && pending.front().callback == ActionCRC("Lesson5::Lesson5Event32") &&
          restored.size() == 1 && pending.front().timers == restored.front().timers);
    lesson = makeLesson();
    lesson->active = true;
    CHECK(DevRestoreCheckpoint(Checkpoint::Training, reply));
    const auto callbacks = sm.PendingActions();
    CHECK(std::count(callbacks.begin(), callbacks.end(), ActionCRC("CMissionScript::OnLoadedSavePoint")) == 1);
    const std::string marker = " World20 0 2.25 ";
    if (const auto at = snapshot.find(marker); at != std::string::npos) {
        auto legacy = [&](const char* header) {
            auto saved = snapshot.substr(0, snapshot.find(" Scanners"));
            saved.replace(at, marker.size(), header);
            lesson = makeLesson();
            lesson->active = true;
            return DevRestoreCheckpoint(Checkpoint::Training, saved);
        };
        {
            auto saved = snapshot.substr(0, snapshot.find(" Soldiers"));
            saved.replace(at, marker.size(), " World16 0 2.25 ");
            lesson = makeLesson();
            lesson->active = true;
            first->role = 1;
            CHECK(DevRestoreCheckpoint(Checkpoint::Training, saved));
            CHECK(first->role == 1);
        }
        first->scanFlags = 2;
        CHECK(legacy(" World14 0 2.25 "));
        CHECK(first->scanFlags == 2);
        CHECK(legacy(" World11 "));
        CHECK(objectives->IsActive(0) && objectives->FlashTime() == game::CObjectiveManager::kFlashTime);
        CHECK(legacy(" World12 1 "));
        CHECK(!legacy(" World12 0 "));
        CHECK(legacy(" World13 0 2.25 "));
        CHECK(!legacy(" World13 0 invalid "));
    }
    // The actor keeps its old posture when the civilian is asked to kneel.
    game::CCivilian guest;
    scene::AnimationSet set;
    auto& kneel = set.anims.emplace_back();
    kneel.nameCrc = CalcStrCRC("civ_knl_idle");
    kneel.tracks.resize(2);
    kneel.duration = 1;
    guest.set = &set;
    guest.aiSoldier = ai->NewSoldier(3, nullptr, 0, 2, &guest);
    ai->AddSoldier(guest.aiSoldier, 0);
    guest.aiSoldier->SetStopPosture(game::CCivilian::Kneel, true, false);
    lesson = makeLesson();
    lesson->active = true;
    guest.bodyState = 2;
    alpha.bodyState = 1;
    bravo.bodyState = 3;
    const auto withGuest = CaptureCheckpoint(Checkpoint::Training);
    guest.bodyState = alpha.bodyState = bravo.bodyState = 0;
    guest.idleReq = game::CCivilian::Stand;
    guest.aiSoldier->prePosture = game::CCivilian::Cower;
    lesson = makeLesson();
    lesson->active = true;
    CHECK(DevRestoreCheckpoint(Checkpoint::Training, withGuest));
    CHECK(guest.bodyState == 2 && alpha.bodyState == 1 && bravo.bodyState == 3);
    CHECK(guest.aiSoldier->prePosture == game::CCivilian::Stand);
    CHECK(guest.idleReq == game::CCivilian::Kneel && guest.IsIdle(game::CCivilian::Kneel));
    CHECK(guest.queue.size() == 1 && guest.queue.front().anim.anim == &kneel);
    guest.idleReq = 3;
    const auto invalidIdle = CaptureCheckpoint(Checkpoint::Training);
    guest.idleReq = game::CCivilian::Stand;
    lesson = makeLesson();
    lesson->active = true;
    CHECK(!DevRestoreCheckpoint(Checkpoint::Training, invalidIdle));
    CHECK(guest.idleReq == game::CCivilian::Stand);
    objectives->Initialise();
    pad->teamThreeCount = count;
    // the restored recon contact points at a soldier of this test's roster, which ai->Reset frees
    game::CHUDDesignatorManager::Get()->RestoreRecon({});
    sm.Reset();
    ai->Reset();
}

void testInactiveLessons() {
    // All five PAL Setup overrides return false before LessonBase::Setup.
    CHECK(!Lesson1{}.Setup());
    CHECK(!Lesson2{}.Setup());
    CHECK(!Lesson3{}.Setup());
    CHECK(!Lesson4{}.Setup());
    CHECK(!Lesson5{}.Setup());
}

void testTrainingFailure() {
    auto* sm = CScriptManager::Get();
    sm->Reset();
    Lesson5 lesson;
    game::CAISoldier casualty, leader;
    game::CSoldier wounded, standing;
    casualty.body = &wounded;
    leader.body = &standing;
    lesson.m_710 = &casualty;
    lesson.m_70c = &leader;
    wounded.bodyState = 4;
    CScript::FadeSet(0);
    lesson.OnEnableDeath();
    sm->Update(0.02f);
    sm->Update(0.02f);
    CHECK(CScript::FadeDelta() == 0);
    standing.bodyState = 4;
    sm->Update(0.02f);
    CHECK(CScript::FadeDelta() > 0 && !RebootPending());
    CScript::UpdateFade(4.1f);
    sm->Update(0.02f);
    sm->Update(0.02f);
    char path[128]{};
    int reason = 0;
    CHECK(TakeRebootRequest(path, sizeof path, &reason) && reason == 4);
    CScript::SetBorders(false, false);
    CScript::FadeSet(0);
    sm->Reset();
}

void testExpressions() {
    CScriptManager::Get()->Reset();
    auto a = std::make_shared<TestLeaf>(), b = std::make_shared<TestLeaf>();
    CHECK(!a->enabled && a->IsDisabled());
    a->next = true;
    a->Enable();
    b->Enable();
    CHECK(a->enabled && b->enabled);
    CTrigger ta(a), tb(b);
    // AddUpdateRef: the first reference takes the value from Update(0)
    a->AddUpdateRef();
    CHECK(a->updateRefs == 1 && a->value && a->Evaluate());
    CCondition both = ta && tb, either = ta || tb, nota = !ta;
    CHECK(both.e->enabled && either.e->enabled && nota.e->enabled);
    CHECK(!both.e->Evaluate() && either.e->Evaluate() && !nota.e->Evaluate());
    b->value = true;
    CHECK(both.e->Evaluate());
    // a disabled child: the And is disabled, the Or still enabled through the other
    b->Disable();
    CHECK(!b->IsEnabled() && both.e->IsDisabled() && either.e->IsEnabled());
    CHECK(!b->Evaluate());  // enabled && value
    // CCondition's bool is "assigned", never the expression's value (operator! builds a CExpNot)
    CCondition empty;
    CHECK(!empty && bool(nota));
}

void testSavePointRange() {
    using namespace game;
    auto* scripts = CScriptManager::Get();
    auto* ai = CAIManager::Get();
    scripts->Reset();
    ai->Reset();
    CCinematicManager::Get()->Reset();
    auto* cameras = CCameraManager::Get();
    cameras->Reset();
    cameras->Setup(nullptr);
    cameras->SetActiveCamera(kCamMain);
    LevelTriggerBox box;
    box.nameCrc = 11;
    box.selectorCrc = CalcStrCRC("TF_ALPHA");
    box.halfX = box.halfZ = 1;
    scripts->AddTriggerBox(box);
    CSoldier alpha, bravo;
    auto* first = ai->NewSoldier(1, &alpha, 4, 0);
    auto* second = ai->NewSoldier(2, &bravo, 4, 0);
    ai->AddUSSoldier(first, kTeam0);
    ai->AddUSSoldier(second, kTeam1);
    CHECK(!SavePointInRange(12));
    // PAL ProximityTest accepts exactly 15 m, even with the LOD centre outside.
    alpha.curPos = {9, 0, 12};
    alpha.lodPos = {9, 1, 12};
    CHECK(SavePointInRange(11));
    alpha.curPos.y = 1;
    CHECK(!SavePointInRange(11));
    alpha.curPos = {};
    bravo.curPos = {0, 0, 15.01f};
    CHECK(!SavePointInRange(11));
    bravo.curPos.z = 14.99f;
    CHECK(SavePointInRange(11));

    CAIAction busy;
    busy.flags = 0;
    second->actions.push_back(&busy);
    bravo.physicsActive = true;
    CHECK(IsReadyToSave() == 0);
    bravo.physicsActive = false;
    CHECK(IsReadyToSave() == 5);
    second->actions.clear();
    {
        // Actor readiness 0x28fb58 consults the action even while
        // both groups retain their arrival orders.
        CAITeamMoveFormationAction move;
        CHECK(move.CAISequenceAction::Setup({nullptr, first->team}, 0, 0));
        move.team = first->team;
        move.bound = true;
        CHECK(IsReadyToSave() == 4);
        move.boundArrived = true;
        CHECK(IsReadyToSave() == 5);
    }
    // Enable 0x2e80e0 announces the point once, through Alpha's leader.
    auto* cinema = CCinematicManager::Get();
    const auto available = CalcStrCRC("G_SaveAvailable");
    const std::string csv = "Save,PAUSE,,,,\n,*Root,none,none,1,\n";
    std::vector<uint8_t> cin;
    Put32(cin, 0, 1);
    Put32(cin, 4, 44);
    Put32(cin, 8, 1);
    Put32(cin, 12, available);
    Put32(cin, 16, 48);
    Put32(cin, 20, uint32_t(csv.size()));
    Put32(cin, 44, 0);
    cin.insert(cin.end(), csv.begin(), csv.end());
    CHECK(cinema->CacheCinData(true, cin.data(), cin.size()));
    alpha.lodPos = {};
    first->actorFlags |= 2;
    RegisterSavePoint(nullptr, 11, Checkpoint::Kilo);
    CHECK(cinema->Current() == available && cinema->CurrentActor() == first);
    // Enter during the announcement. The request must wait behind it.
    scripts->Update(.02f);
    CHECK(!cinema->IsDone(CalcStrCRC("S_SaveReportRequest")));
    scripts->aidDisabled = true;
    cinema->Reset();
    for (int i = 0; i < 3; ++i) scripts->Update(.02f);
    // Completing the request while disabled leaves it unanswered. A busy
    // soldier would otherwise elicit the refusal when aid returns.
    Put32(cin, 12, CalcStrCRC("S_SaveReportNoWait"));
    CHECK(cinema->CacheCinData(true, cin.data(), cin.size()));
    second->actions.push_back(&busy);
    bravo.physicsActive = true;
    scripts->aidDisabled = false;
    CHECK(IsReadyToSave() == 0);
    scripts->Update(.02f);
    CHECK(cinema->IsDone());
    second->actions.clear();
    cinema->Reset();
    Put32(cin, 12, available);
    CHECK(cinema->CacheCinData(true, cin.data(), cin.size()));
    RegisterSavePoint(nullptr, 11, Checkpoint::Report);
    CHECK(cinema->IsDone());
    cinema->Reset();
    scripts->Reset();

    // Save in place (Save Replays off). The request can finish without
    // a cue. Hold the answer open so both button edges land in it.
    scripts->AddTriggerBox(box);
    const auto reply = CalcStrCRC("S_SaveReportYes");
    Put32(cin, 12, reply);
    CHECK(cinema->CacheCinData(true, cin.data(), cin.size()));
    auto* hud = CHUDCmd::Get();
    hud->Reset();
    hud->EarlySetup();
    hud->flags |= 1;
    hud->currTeam = 1;
    hud->viewed = hud->selected = first;
    CSoldier gunner;
    CWeapon saw;
    saw.typeCrc = 0xab99537c;
    gunner.weapons[0] = &saw;
    auto* ar = ai->NewSoldier(3, &gunner, 3, 0);
    ai->AddUSSoldier(ar, kTeam0);
    const auto root = std::filesystem::temp_directory_path() /
        ("fsw_save_reply_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const auto previous = CProfileManager::SaveRoot();
    CProfileManager::SetSaveRoot(root);
    MMI::SetVSyncHook([] {
        if (Waiting) {
            UIMessageBoxClose();
            DoYes();
        }
        return true;
    });
    CHECK(CProfileManager::Get()->AddProfile("Test", 0, 0));
    RegisterSavePoint(nullptr, 11, Checkpoint::Kilo);
    for (int i = 0; i < 8 && cinema->IsDone(); ++i) scripts->Update(.02f);
    MMI::SetVSyncHook(nullptr);
    CHECK(!CProfileManager::Get()->ReadCheckpoint(Checkpoint::Kilo, CSettings::Get()->missionIndex1000).empty());
    CProfileManager::Reset();
    CProfileManager::SetSaveRoot(previous);
    std::filesystem::remove_all(root);

    cinema->Update(.02f);
    CHECK(cinema->IsPaused(reply) && cinema->CurrentActor() == first);
    CHECK(cinema->Cineractive() && (hud->flags & 0x1800) == 0x1800);
    const MButtonMsg left{5, 0x13a, 0}, cross{5, 0x140, 0};
    hud->OnButtonDown(left);
    hud->OnButtonDown(cross);
    CHECK(!(hud->flags & 0x4000));
    hud->OnButtonUp(left);
    hud->OnButtonUp(cross);
    hud->PcCommand(0, 18);  // direct take cover bypasses the pad state
    CHECK(hud->viewed == first && hud->selected == first && !hud->teamFlags[1]);
    cinema->Continue();
    for (int i = 0; i < 5 && !cinema->IsDone(); ++i) cinema->Update(.02f);
    CHECK(cinema->IsDone() && !(hud->flags & 0x1800));
    hud->OnButtonDown(left);
    hud->OnButtonUp(left);
    CHECK(hud->viewed == ar && hud->selected == ar);
    hud->Reset();
    CHUDDesignatorManager::Get()->selected = nullptr;
    CAIOratorManager::Get()->Reset();
    cinema->Reset();
    scripts->Reset();
    ai->Reset();
    cameras->Reset();
}

void testCasualties() {
    using namespace game;
    struct Mission : CMissionScript {
        const char* Name() const override { return "Mission"; }
    };
    auto* sm = CScriptManager::Get();
    auto* ai = CAIManager::Get();
    auto* rules = CRulesManager::Get();
    const auto saved = *rules;
    rules->securetimerlowEasy = rules->securetimerhighEasy = 1;
    rules->securetimerlowHard = rules->securetimerhighHard = 1;
    for (int scenario = 0; scenario < 7; ++scenario) {
        infiniteDowns = scenario >= 5;
        sm->Reset();
        ai->Reset();
        CCinematicManager::Get()->Reset();
        CSoldier a, b, carrier;
        auto* first = ai->NewSoldier(1, &a, 4, 0);
        auto* second = ai->NewSoldier(2, &b, 4, 0);
        ai->AddUSSoldier(first, kTeam0);
        ai->AddUSSoldier(second, scenario == 4 ? kTeam0 : kTeam1);
        AttachHumanScript(first, true);
        AttachHumanScript(second, true);
        auto mission = std::make_unique<Mission>();
        auto* owner = mission.get();
        sm->AttachScript(std::move(mission));
        owner->OnActivate(true);
        if (scenario == 0) {
            owner->KillNoAid();
            owner->KillLose();
        }
        sm->Update(.02f);
        sm->SoldierDied(first);
        sm->Update(.02f);
        float time = 0, elapsed = 0;
        auto* pad = CHUDDPad::Get();
        CHECK(!sm->aidDisabled);
        CHECK(pad->GetInjuryStats(first, &time, &elapsed) == (scenario != 0));
        if (scenario != 0) CHECK(time == 1 && elapsed == 0);
        if (scenario == 2) {
            float fill = 0;
            pad->Update(.25f, 1);
            CHECK(pad->IsInjured(0, &fill) && fill == .75f && !pad->IsInjured(1, &fill));
            a.carrier = &carrier;
        }
        if (scenario == 0 || scenario == 1 || scenario == 4 || scenario == 6) sm->SoldierDied(second);
        for (int i = 0; i < 60; ++i) sm->Update(.02f);
        CHECK(sm->aidDisabled == (scenario == 1 || scenario == 3 || scenario == 4));
        if (scenario >= 5) {
            pad->Update(2, 1);
            CHECK(pad->GetInjuryStats(first, &time, &elapsed) && elapsed == 0);
            infiniteDowns = false;
            for (int i = 0; i < (scenario == 6 ? 1 : 60); ++i) sm->Update(.02f);
            CHECK(sm->aidDisabled);
        }
        if (scenario == 2) CHECK(!pad->GetInjuryStats(first, &time, &elapsed));
        sm->SoldierRevived(first);
        CHECK(std::find(sm->Casualties().begin(), sm->Casualties().end(), first) == sm->Casualties().end());
        if (scenario == 2) {
            sm->Update(.02f);
            a.carrier = nullptr;
            sm->SoldierDied(first);
            sm->Update(.02f);  // first pass enables the newly created action
            sm->Update(.02f);
            CHECK(pad->GetInjuryStats(first, &time, &elapsed) && elapsed == 0);
        }
        pad->Healed(first);
        sm->Reset();
        ai->Reset();
    }
    *rules = saved;
    CCinematicManager::Get()->Reset();
}

void testActions() {
    CScriptManager* sm = CScriptManager::Get();
    sm->Reset();
    auto leaf = std::make_shared<TestLeaf>();
    leaf->Enable();
    CTrigger t(leaf);
    std::vector<std::string> calls;
    int keepCount = 0;
    // a delayed action: runs once the condition has held for more than the delay; 0 from the callback removes it
    sm->CreateScriptAction(nullptr, CalcStrCRC("T::Delayed"), [&] { calls.push_back("delayed"); return 0; }, t, 0.1f);
    // one that stays (returns 1) and runs every tick while true
    sm->CreateScriptAction(nullptr, CalcStrCRC("T::Keep"), [&] { ++keepCount; return 1; }, t);
    CHECK(sm->ActionCount() == 2);
    // the leaf is false: no action runs; a fresh action is skipped on its first update
    sm->Update(0.02f);
    CHECK(calls.empty() && keepCount == 0);
    leaf->next = true;
    sm->Update(0.02f);  // the leaf's value updates first (the enabled list), then the actions
    CHECK(leaf->value && keepCount == 1 && calls.empty());
    for (int i = 0; i < 4; ++i) sm->Update(0.02f);  // 0.10 accumulated: not yet past the delay
    CHECK(calls.empty() && keepCount == 5);
    sm->Update(0.02f);
    CHECK(calls.size() == 1 && keepCount == 6 && sm->ActionCount() == 1);
    // once the condition fell, an accumulation that started keeps counting (Process: accum > 0)
    sm->CreateScriptAction(nullptr, CalcStrCRC("T::Delayed2"), [&] { calls.push_back("d2"); return 0; }, t, 0.05f);
    sm->Update(0.02f);  // fresh
    sm->Update(0.02f);  // 0.02
    leaf->next = false;
    sm->Update(0.02f);  // 0.04 (false, but counting)
    CHECK(calls.size() == 1);
    sm->Update(0.02f);  // 0.06 > 0.05
    CHECK(calls.size() == 2 && calls.back() == "d2");
    // KillScriptAction marks; the next update removes it without calling it
    leaf->next = true;
    sm->KillScriptAction(nullptr, CalcStrCRC("T::Keep"), true);
    const int before = keepCount;
    sm->Update(0.02f);
    CHECK(keepCount == before && sm->ActionCount() == 0);
    // an action whose condition is disabled does nothing and stays
    leaf->Disable();
    sm->CreateScriptAction(nullptr, CalcStrCRC("T::Off"), [&] { calls.push_back("off"); return 0; }, t);
    sm->Update(0.02f);
    sm->Update(0.02f);
    CHECK(calls.size() == 2 && sm->ActionCount() == 1);
    sm->Reset();
    CHECK(sm->ActionCount() == 0);
}

void testUnsafeGrenade() {
    using namespace fsw::game;
    auto* ai = CAIManager::Get();
    ai->Reset();
    CSoldier body;
    body.curPos = {-75.35f, 0, 101.05f};
    auto* leader = ai->NewSoldier(1, &body, 4, 0);
    ai->AddUSSoldier(leader, kTeam2);
    auto& preview = CHUDCmd::Get()->grenade;
    auto* target = CTargetCursor::Get();
    CUnsafeGrenadeTrigger trigger;
    CameraInput().grenadeCursorActive = false;
    target->active = false;
    CHECK(!trigger.Update(0));
    target->active = true;
    target->box.dir = body.curPos;
    CHECK(trigger.Update(0));
    CameraInput().grenadeCursorActive = true;
    preview.count = 2;
    preview.points[0] = body.curPos;
    preview.points[1] = body.curPos + scene::Vec3{6.5f, 100, 0};
    CHECK(!trigger.Update(0));
    preview.points[1] = body.curPos + scene::Vec3{6, 100, 0};
    CHECK(trigger.Update(0));
    preview.points[1].z += 2;
    CHECK(!trigger.Update(0));
    CameraInput().grenadeCursorActive = false;
    target->active = false;
    target->box = {};
    preview.count = 0;
    ai->Reset();
}

void testLocks() {
    CScriptManager* sm = CScriptManager::Get();
    sm->Reset();
    // the button events: 0 down (no action), 1 up, 2 repeat
    CHECK(sm->GetDigitalIndex(1, 0) == -1);
    CHECK(sm->GetDigitalIndex(1, 1) == kActDPadUp && sm->GetDigitalIndex(4, 1) == kActDPadRight);
    CHECK(sm->GetDigitalIndex(7, 1) == kActL3 && sm->GetDigitalIndex(8, 1) == kActR3);
    CHECK(sm->GetDigitalIndex(10, 1) == kActButton10 && sm->GetDigitalIndex(10, 2) == kActButton10Repeat);
    CHECK(sm->GetDigitalIndex(12, 1) == kActSwitchTeam && sm->GetDigitalIndex(12, 2) == kActSwitchTeamRepeat);
    CHECK(sm->GetDigitalIndex(13, 1) == kActR2 && sm->GetDigitalIndex(14, 1) == kActL2);
    CHECK(sm->GetDigitalIndex(9, 1) == kActMoveCursor);  // no cursor up
    auto* pad = fsw::game::CHUDDPad::Get();
    const int originalItem = pad->grenadeItem, originalPanel = pad->selectedGrenade;
    fsw::game::CameraInput().grenadeCursorActive = true;
    CGrenadeCursorTrigger open;
    for (int item = 1; item <= 3; ++item) {
        pad->SetSelectedGrenade(item);
        CHECK(open.Update(0));
        CHECK(sm->GetDigitalIndex(9, 1) == kActGrenade1 + item - 1);
        CHECK(sm->GetAnalogIndex(1) == kActLeftStickCursor);
    }
    fsw::game::CameraInput().grenadeCursorActive = false;
    pad->grenadeItem = originalItem;
    pad->selectedGrenade = originalPanel;
    CHECK(!open.Update(0));
    auto* targeting = fsw::game::CTargetCursor::Get();
    targeting->active = true;
    CHECK(sm->GetDigitalIndex(9, 1) == kActTargetPress);
    CHECK(sm->GetDigitalIndex(9, 2) == kActTargetRepeat);
    CHECK(sm->GetDigitalIndex(6, 1) == kActButton6Target);
    CM203CursorTrigger secondary;
    CHECK(!secondary.Update(0));
    auto* movement = game::CMovementCursor::Get();
    movement->state = game::CMovementCursor::kStateActive;
    movement->mode = game::CMovementCursor::kModeTarget;
    CHECK(sm->GetDigitalIndex(9, 1) == kActCursorAtWaypoint);
    CHECK(sm->GetDigitalIndex(9, 2) == kActCursorAtWaypoint);
    targeting->kind = 7;
    CHECK(secondary.Update(0));
    CHECK(sm->GetDigitalIndex(9, 1) == kActTargetFire);
    targeting->kind = 0;
    targeting->active = false;
    sm->locksOn = true;
    sm->LockInput(kActCursorAtWaypoint, true);
    CHECK(sm->GetDigitalIsLocked(9, 1));
    CHECK(sm->lastDigital == kActButton6Target && sm->lockedTried == kActCursorAtWaypoint);
    movement->mode = game::CMovementCursor::kModeMove;
    CHECK(!sm->GetDigitalIsLocked(9, 1) && sm->lastDigital == kActMoveCursorHold);
    movement->state = game::CMovementCursor::kStateOff;
    sm->Reset();
    CHECK(sm->GetDigitalIndex(0, 1) == -1 && sm->GetDigitalIndex(15, 1) == -1);
    CHECK(sm->GetAnalogIndex(1) == kActLeftStick && sm->GetAnalogIndex(2) == kActRightStick &&
          sm->GetAnalogIndex(3) == kActR1 && sm->GetAnalogIndex(4) == kActL1 && sm->GetAnalogIndex(5) == -1);
    // locks only count while the locks are on
    sm->LockInput(kActDPadUp, true);
    CHECK(sm->IsLocked(kActDPadUp) && !sm->IsLocked(kActDPadDown));
    sm->locksOn = false;
    CHECK(!sm->GetDigitalIsLocked(1, 1));
    sm->locksOn = true;
    CHECK(!sm->GetDigitalIsLocked(2, 1));
    sm->LockAll(false);
    CHECK(!sm->IsLocked(kActDPadUp));
    // keyboard and mouse in team view: FACING is the pad's Cross (Lesson 1 waits for it), ACTION the pad's Square
    auto* hud = game::CHUDCmd::Get();
    auto* savedState = hud->state;
    hud->state = &game::CHUDInactiveState::s_Instance;
    game::kbm::SetMissionHud(true);
    ui::kbm::SetFrame({}, 640, 480, 640, 480, ui::kbm::Family::Keyboard);
    CHECK(sm->GetDigitalIndex(8, 1) == kActMoveCursor && sm->GetDigitalIndex(9, 1) == kActButton11);
    sm->LockAll(true);
    sm->LockInput(kActMoveCursor, false);  // Lesson1::OnExpectFaceA
    CHECK(!sm->GetDigitalIsLocked(8, 1) && sm->lastDigital == kActMoveCursor);
    CHECK(sm->GetDigitalIsLocked(9, 1) && sm->lockedTried == kActButton11);  // (would open the fire sector for good)
    // R3 (a controller's Facing row, the FACING key, the VR gesture) goes through the same lock, in team view only
    const uint32_t savedFlags = hud->flags;
    hud->flags |= 1u;
    const game::MButtonMsg r3{5, 0x138 + Input::kR3, 0};
    sm->LockInput(kActMoveCursor, true);
    sm->lockedTried = kActButton11;
    CHECK(hud->OnButtonUp(r3) == 4 && sm->lockedTried == kActMoveCursor);
    for (game::CHUDCmdStateBase* s : {static_cast<game::CHUDCmdStateBase*>(&game::CHUDSoldierInactiveState::s_Instance),
                                      static_cast<game::CHUDCmdStateBase*>(&game::CHUDMoveCursorState::s_Instance)}) {
        hud->state = s;
        sm->lockedTried = kActButton11;
        CHECK(hud->OnButtonDown(r3) == 3 && hud->OnButtonUp(r3) == 3 && hud->OnButtonRepeat({5, r3.button, 1}) == 3);
        CHECK(hud->state == s && sm->lockedTried == kActButton11);
    }
    // The view of one man ends in a lesson when R1 is let go, with the button locked as well (every step of a lesson waits for that); nobody gets into it then, and
    // in a chapter the lock keeps the release, as the original's does
    const auto r1 = [&](float value) { return hud->OnAxisMove({5, 5, value, 0, 0.02f}); };
    const auto savedLevel = CSettings::Get()->levelCRC;
    hud->state = &game::CHUDSoldierInactiveState::s_Instance;
    sm->LockInput(kActR1, true);
    CSettings::Get()->levelCRC = CSettings::s_TrainingCRC + 1;
    CHECK(r1(1) == 4 && r1(0.5f) == 4 && r1(0) == 4 && hud->state->GetSuperstate() == 2);
    CSettings::Get()->levelCRC = CSettings::s_TrainingCRC;
    CHECK(r1(1) == 4 && r1(0.5f) == 4 && hud->state->GetSuperstate() == 2);
    CHECK(r1(0) == 3 && hud->state == &game::CHUDInactiveState::s_Instance && !(hud->flags & 0x20));
    CHECK(r1(1) == 4 && r1(0) == 4 && hud->state == &game::CHUDInactiveState::s_Instance);
    CSettings::Get()->levelCRC = savedLevel;
    hud->state = &game::CHUDInactiveState::s_Instance;
    sm->LockInput(kActMoveCursor, false);
    hud->flags = savedFlags;
    hud->state = &game::CHUDGPSState::s_Instance;
    CHECK(sm->GetDigitalIndex(9, 1) == kActMoveCursor && sm->GetDigitalIndex(8, 1) == kActR3);
    // the PC's keys of their own go through the locks of the pad's buttons, and a step that waits for those sees them:
    // the recon on the GPS (Lesson 5), take cover, the special items' menu and an item in it
    // A lesson's step that locks both ways out of the GPS and waits for what is done without it (lesson 3, the M203) lets
    // it go; while it speaks, or has the recon to ask for, it keeps it
    sm->LockAll(true);
    auto* cinemas = game::CCinematicManager::Get();
    const bool savedDone = cinemas->done;
    for (const bool done : {false, true}) {
        cinemas->done = done;
        for (int button : {10, 13}) CHECK(sm->GetDigitalIsLocked(button, 1) == !done);
        CHECK(sm->GetDigitalIsLocked(9, 1) && sm->GetDigitalIsLocked(12, 1));
    }
    sm->LockInput(kActButton11, false);
    CHECK(sm->GetDigitalIsLocked(10, 1) && sm->GetDigitalIsLocked(13, 1));
    hud->state = &game::CHUDInactiveState::s_Instance;
    sm->LockInput(kActButton11, true);
    CHECK(sm->GetDigitalIsLocked(10, 1) && sm->GetDigitalIsLocked(13, 1));
    hud->state = &game::CHUDGPSState::s_Instance;
    cinemas->done = savedDone;
    sm->LockInput(kActButton11, false);
    sm->lastDigital = 0;
    game::kbm::Player().movementCursorReleased = true;
    hud->Update(0.0f);
    CHECK(sm->lastDigital == kActButton11 && !game::kbm::Player().movementCursorReleased);
    sm->LockAll(true);
    hud->state = &game::CHUDInactiveState::s_Instance;
    for (auto [id, action] : {std::pair{18, int(kActButton10Repeat)}, {19, int(kActButton11Repeat)}, {21, int(kActButton11Repeat)}}) {
        sm->lockedTried = 0;
        hud->PcCommand(id == 18 ? 0 : 1, id);
        CHECK(sm->lockedTried == action && hud->state == &game::CHUDInactiveState::s_Instance);
    }
    hud->state = &game::CHUDGrenadeState::s_Instance;
    for (auto [id, action] : {std::pair{19, int(kActDPadLeft)}, {20, int(kActDPadDown)}, {21, int(kActDPadRight)}, {22, int(kActDPadUp)}}) {
        sm->lockedTried = 0;
        hud->PcCommand(1, id);
        CHECK(sm->lockedTried == action && hud->state == &game::CHUDGrenadeState::s_Instance);
    }
    hud->state = &game::CHUDInactiveState::s_Instance;
    ui::kbm::SetFrame({}, 640, 480, 640, 480, ui::kbm::Family::Xbox);
    CHECK(sm->GetDigitalIndex(9, 1) == kActMoveCursor && sm->GetDigitalIndex(8, 1) == kActMoveCursor);
    game::kbm::SetMissionHud(false);
    hud->state = savedState;
    sm->LockAll(true);
    CHECK(sm->IsLocked(kActL1) && sm->IsLocked(kActDPadUp));
    CHECK(!sm->IsLocked(-1) && !sm->IsLocked(kActCount));
    sm->Reset();
    // What a step wants of the player begins with its team: with the other one chosen none of its buttons counts
    struct Step : CScript { const char* Name() const override { return "Lesson4"; } int Next() { return 0; } } step;
    const int savedTeam = hud->currTeam;
    hud->currTeam = 2;
    step.CreateAction(&Step::Next, "Lesson4::Next", CreateTrigger<CIssueCommandTrigger>(kActButton10, 1, false) && CreateTrigger<CCurrentTeamTrigger>(1));
    const auto tasks = LessonTasks();
    CHECK(tasks.size() == 1 && tasks[0].goals.size() == 2 && tasks[0].goals[0].kind == PlayerGoal::Team && tasks[0].goals[0].number == 1 &&
          tasks[0].goals[1].kind == PlayerGoal::Press && tasks[0].goals[1].number == kActButton10);
    hud->currTeam = savedTeam;
    sm->Reset();
}

void testCin() {
    // version 1, the name list at +0x1c, two entries
    const std::string csv0 = "PlatoonLeader,Lesson1_PL_1\r\n";
    const std::string csv1 = "sound,Thunder\n\nshake,1\n";
    std::vector<uint8_t> b;
    Put32(b, 0, 1);
    Put32(b, 8, 2);
    const size_t names = 12 + 2 * 32;
    Put32(b, 4, uint32_t(names));
    Put32(b, names, 4);
    b.insert(b.end(), {'a', 'b', 'c', 0});
    Put32(b, b.size(), 0);
    const size_t off0 = b.size();
    b.insert(b.end(), csv0.begin(), csv0.end());
    b.push_back(0);
    const size_t off1 = b.size();
    b.insert(b.end(), csv1.begin(), csv1.end());
    Put32(b, 12, CalcStrCRC("Lesson1_PL_1")), Put32(b, 16, uint32_t(off0)), Put32(b, 20, uint32_t(csv0.size() + 1));
    Put32(b, 44, CalcStrCRC("x")), Put32(b, 48, uint32_t(off1)), Put32(b, 52, uint32_t(csv1.size()));
    game::CinFile f;
    std::string err;
    CHECK(game::ParseCin(b.data(), b.size(), &f, &err));
    CHECK(f.version == 1 && f.names.size() == 1 && f.names[0] == "abc" && f.entries.size() == 2);
    CHECK(f.entries[0].crc == CalcStrCRC("Lesson1_PL_1") && f.entries[0].csv == csv0);
    const auto rows = game::ParseCsv(f.entries[0].csv);
    CHECK(rows.size() == 1 && rows[0].size() == 2 && rows[0][0] == "PlatoonLeader" && rows[0][1] == "Lesson1_PL_1");
    const auto rows1 = game::ParseCsv(f.entries[1].csv);
    CHECK(rows1.size() == 3 && rows1[1].empty() && rows1[2][0] == "shake" && rows1[2][1] == "1");
    // broken files
    std::vector<uint8_t> v2 = b;
    Put32(v2, 0, 2);
    CHECK(!game::ParseCin(v2.data(), v2.size(), &f, &err));
    std::vector<uint8_t> past = b;
    Put32(past, 52, 0x10000);
    CHECK(!game::ParseCin(past.data(), past.size(), &f, &err) && !err.empty());
    CHECK(!game::ParseCin(b.data(), 8, &f, &err));
    CHECK(game::SpeechCueName("PlatoonLeader", "Lesson1_PL_1_normal") ==
          "Speech::vo_platoonleader_lesson1_pl_1_normal");
}

void testOrator() {
    using game::CAIOrator;
    game::CAISoldier pl, civ, enemy, alpha;
    pl.name = CalcStrCRC("PlatoonLeader");
    civ.name = CalcStrCRC("Civilian_03");
    enemy.name = CalcStrCRC("OF_Guard"), enemy.side = 1;
    alpha.name = CalcStrCRC("Alpha_TL");
    CSettings::Get()->missionIndex = 1;  // a lesson
    CHECK(CAIOrator::BuildCueName(&pl, "Lesson1_PL_1_normal", true) == "Speech::vo_platoonleader_lesson1_pl_1_normal");
    CHECK(CAIOrator::BuildCueName(&civ, "Help", false) == "vo_civilian_help");
    CHECK(CAIOrator::BuildCueName(&enemy, "Hey", false) == "vo_npcsoldier1_hey");
    CHECK(CAIOrator::BuildCueName(&alpha, "Moving", false) == "vo_alpha_tl_moving");
    CSettings::Get()->missionIndex = -1;  // outside training: the side-1 soldier's own name
    CHECK(CAIOrator::BuildCueName(&enemy, "Hey", false) == "vo_of_guard_hey");
    // SetAnimHead 0x106160's voice set replaces the name (PCSX2 Chapter 3: OFE1 says 297d6684)
    game::CSoldier enemyBody;
    enemyBody.voiceName = "opfor1";
    enemy.human = &enemyBody;
    CHECK(CalcLowerCRC(CAIOrator::BuildCueName(&enemy, "SpotEnemy_normal", true).c_str()) == 0x297d6684u);
    enemy.human = nullptr;
    // the verified CRCs of Lesson 1's first lines (PCSX2: the cue the orator plays)
    CHECK(CalcLowerCRC("Speech::vo_platoonleader_lesson1_pl_1_normal") == 0xf8c68f04u);
    CHECK(CalcLowerCRC("Speech::vo_platoonleader_lesson1_pl_2_normal") == 0x1424ea5au);
    // PAL 0x244a40 (the "Stressed voices" extra off: the PS2 lookup) selects normal when a stressed variant exists.
    game::CAISoldier picoli;
    picoli.name = CalcStrCRC("Picoli");
    picoli.stress = 100;
    game::Options().stressedVoices = false;
    for (int mission : {0, -1}) {
        CSettings::Get()->missionIndex = mission;
        CHECK(CAIOrator::BuildCueName(&picoli, CAIOrator::ChooseStressedCue("USSecuredAlive", &picoli), true) ==
              "Speech::vo_picoli_ussecuredalive_normal");
    }
    // outside training no "_tng" lookup
    CHECK(CAIOrator::ChooseStressedCue("Lesson1_PL_1", &pl) == "Lesson1_PL_1_normal");
    // The PC lookup (FSW.dll 0x10123980 / CSoundBank::FindCueIndex 0x102e3970, the default "Stressed voices"):
    // the training variant when the Speech bank has it, "_normal" outside training (not under fire: no "_underfire")
    game::Options().stressedVoices = true;
    CSettings::Get()->missionIndex = 0;
    CHECK(CAIOrator::ChooseStressedCue("USSecuredAlive", &picoli) == "USSecuredAlive_normal_tng");
    CHECK(CAIOrator::ChooseStressedCue("TakeCover", &picoli) == "TakeCover_normal");  // no _normal_tng recorded
    CSettings::Get()->missionIndex = -1;
    CHECK(CAIOrator::ChooseStressedCue("USSecuredAlive", &picoli) == "USSecuredAlive_normal");
    game::Options() = {};

    // Busy 0x29ff60: below the current priority never; at it the exclusive flag; above it the line's time left
    CAIOrator o(&pl);
    CHECK(o.priority == 10.0f && !o.Busy(FLT_MAX) && !o.Busy(5.0f));
    o.timeLeft = 1.0f, o.priority = 1.0f;
    CHECK(o.Busy(FLT_MAX) && !o.Busy(0.5f) && !o.Busy(1.0f));
    o.exclusive = true;
    CHECK(o.Busy(1.0f));
    game::CHuman body;
    pl.body = &body;
    body.bodyState = 3;
    CHECK(o.Busy(FLT_MAX));
    for (int state : {4, 5, 6}) {
        body.bodyState = state;
        CHECK(!o.Busy(FLT_MAX) && o.Busy(1.0f));
    }
    body.bodyState = 0;
    // Update: the time runs out, the orator returns to rest (priority 10)
    o.exclusive = false;
    o.Update(0.6f);
    CHECK(o.Busy(FLT_MAX) && o.priority == 1.0f);
    o.Update(0.6f);
    CHECK(o.timeLeft == 0.0f && o.priority == 10.0f && !o.Busy(FLT_MAX));
    // AddOration: the priority-sorted queue; the head plays at once (a cue the engine does not have: 1 s)
    CAIOrator q(&pl);
    q.queue.push_back({"", 5.0f, false});
    q.queue.push_back({"", 7.0f, false});
    q.timeLeft = 2.0f, q.priority = 0.5f;  // busy for everything above 0.5
    q.AddOration("Lesson1_PL_1_normal", 1.0f);
    CHECK(q.queue.size() == 3 && q.queue[0].priority == 1.0f && q.queue[2].priority == 7.0f);
    q.timeLeft = 0.0f;
    q.Update(0.0f);  // at rest: the head (1.0) plays
    CHECK(q.queue.size() == 2 && q.priority == 1.0f && q.timeLeft == 1.0f &&
          q.lastCue == "Speech::vo_platoonleader_lesson1_pl_1_normal");
    q.Update(0.5f);  // 0.5 left: the 5.0 line waits (Busy(5) while the time runs)
    CHECK(q.queue.size() == 2);
    q.Update(0.5f);  // done: the empty 5.0 line is taken
    CHECK(q.queue.size() == 1 && q.priority == 5.0f);

    auto* orators = game::CAIOratorManager::Get();
    CAIOrator::Oration signal;
    signal.point = true;
    orators->For(&pl)->queue.push_back(signal);
    CHECK(!pl.GesticulatorBusy(false) && pl.GesticulatorBusy(true));
    pl.gestureState = game::CAISoldier::GestureState::Playing;
    CHECK(pl.GesticulatorBusy(false));
    for (int state : {4, 5, 6}) {
        body.bodyState = state;
        CHECK(!pl.GesticulatorBusy(false) && !pl.GesticulatorBusy(true));
    }
    orators->Reset();
}

void testScriptCoverOrder() {
    using namespace game;
    CSoldier body;
    CAISoldier soldier;
    CWeapon weapon;
    body.weapons[0] = &weapon;
    soldier.human = &body;
    soldier.body = &body;
    CAISoldierUseCoverAction cover;
    CHECK(cover.Setup(soldier, {-72.5f, 1.25f, 104.25f}));
    CHECK(cover.Update(0.02f) && cover.state == 0 && cover.bits == 0x65);
    body.QueueAnim(HumanAnim::IDLE, IDLE_STD, 0, 0, {}, {}, 0, 1, 1);
    CHECK(cover.Update(0.02f) && cover.state == 3 && cover.subs.empty());
    CHECK(cover.Update(0.02f) && cover.bits == 0x45 && cover.subs.size() == 1);
    CHECK((soldier.flags98 & 0x8000) && weapon.fireMode == 3);
    const auto* child = cover.subs.empty() ? nullptr : dynamic_cast<CAISoldierPointFireAction*>(cover.subs[0].get());
    CHECK(child && child->target.x == -72.5f && child->target.y == 1.25f && child->target.z == 104.25f);
    cover.Finish(false);
    CHECK(cover.subs.empty() && !(soldier.flags98 & 0x8000) && weapon.fireMode == 0);

    auto* sm = CScriptManager::Get();
    auto* ai = CAIManager::Get();
    sm->Reset();
    ai->Reset();
    struct TestLesson : LessonBase { const char* Name() const override { return "TestLesson"; } } lesson;
    scene::Mat4 pose{};
    pose.m[3][2] = 20;
    sm->AddSpawnLocator(pose, CalcStrCRC("Lookout"));
    LevelActorMove descriptor;
    descriptor.unit = soldier.name = CalcStrCRC("Watch");
    descriptor.name = CalcStrCRC("WatchAfterDelay");
    descriptor.target = CalcStrCRC("Lookout");
    descriptor.staticDelay = 0.05f;
    descriptor.fireMode = CalcStrCRC("FindCover");
    sm->AddActorMove(descriptor);
    CHECK(lesson.StartActorBehavior(&soldier, descriptor.name));
    sm->Update(0.02f);
    sm->Update(0.02f);
    CHECK(ai->Actions().empty());
    sm->Update(0.02f);
    sm->Update(0.02f);
    const auto* action = ai->Actions().empty() ? nullptr :
        dynamic_cast<CAISoldierUseCoverAction*>(ai->Actions().front().get());
    CHECK(ai->Actions().size() == 1 && action && action->target.z == 20 && action->bits == 0xe5);
    ai->Update(0.02f);
    ai->Update(0.02f);
    CHECK(ai->Actions().size() == 1 && ai->Actions().front().get() == action &&
          action && action->bits == 0xc5 && action->subs.size() == 1);
    // A new movement behavior takes over from a persistent cover order.
    // Its !Busy trigger must not wait on the order it replaces.
    LevelActorMove relief;
    relief.unit = soldier.name;
    relief.name = CalcStrCRC("LeaveWatch");
    relief.locator = CalcStrCRC("Lookout");
    sm->AddActorMove(relief);
    CHECK(!soldier.IsFinished());
    CHECK(lesson.StartActorBehavior(&soldier, relief.name));
    CHECK(soldier.IsFinished());
    sm->Reset();
    ai->Reset();

    // CFixedWeapon::OnActivate 0x2caa40 runs COpforBehavior::OnActivate first: the gunner's avoid proximity is armed
    // even when its crew-serve weapon is missing (the only action left here).
    if (soldier.human) {
        LevelActorMove gun;
        gun.unit = soldier.name;
        gun.name = CalcStrCRC("ManTheGun");
        gun.emplacedWeapon = CalcStrCRC("NoSuchGun");
        gun.opforBehavior = true;
        sm->AddActorMove(gun);
        CHECK(lesson.StartActorBehavior(&soldier, gun.name));
        CHECK(sm->ActionCount() == 1);
        sm->Reset();
        ai->Reset();
    }

    // A path wins over a same-name locator and draws once per expiry.
    CPath path;
    path.crc = descriptor.target;
    path.locators.resize(3);
    for (int i = 0; i < 3; ++i) path.locators[i].pos.z = float(i + 1);
    sm->AddPath(path);
    sm->AddSpawnLocator(pose, descriptor.target);
    sm->AddActorMove(descriptor);
    auto* mission = CRandomManager::Get()->GetMissionRand();
    const auto saved = mission->Seed();
    ZeroRandom expected(saved);
    CHECK(lesson.StartActorBehavior(&soldier, descriptor.name));
    for (int tick = 1; tick <= 7; ++tick) {
        sm->Update(0.02f);
        if (tick == 4 || tick == 7) {
            const auto index = expected.GetRand(3);
            const auto* current = ai->Actions().empty() ? nullptr :
                dynamic_cast<CAISoldierUseCoverAction*>(ai->Actions().front().get());
            CHECK(current && current->bits == 0xe5 && current->target.z == path.locators[index].pos.z);
        }
        CHECK(mission->Seed() == expected.Seed());
    }
    mission->SetSeed(saved);
    sm->Reset();
    ai->Reset();

    // A named actor waits for sight regardless of the locator timer.
    CSoldier targetBody;
    auto* target = ai->NewSoldier(CalcStrCRC("Contact"), &targetBody, 1, 1);
    target->SetSide(1);
    targetBody.curPos = {0, 0, 12};
    soldier.scanDir = {0, 0, 1};
    soldier.scanFov = 100;
    // The preceding path locked out all contacts. The new named order clears it.
    soldier.threatTracker.Search(soldier, {target});
    CHECK(!soldier.threatTracker.Knows(*target));
    descriptor.target = target->name;
    descriptor.staticDelay = 10;
    sm->AddActorMove(descriptor);
    CHECK(lesson.StartActorBehavior(&soldier, descriptor.name));
    sm->Update(0.02f);
    sm->Update(0.02f);
    CHECK(ai->Actions().empty());
    soldier.threatTracker.Search(soldier, {target});
    sm->Update(0.02f);
    action = ai->Actions().empty() ? nullptr :
        dynamic_cast<CAISoldierUseCoverAction*>(ai->Actions().front().get());
    CHECK(action && action->target.z == 12 && action->bits == 0x65);
    CHECK(OnlyDetectPending(soldier));
    sm->Reset();
    descriptor.fireMode = CalcStrCRC("LOWCOVER");
    descriptor.holdFire = true;
    sm->AddActorMove(descriptor);
    CHECK(lesson.StartActorBehavior(&soldier, descriptor.name));
    sm->Update(0.02f);
    sm->Update(0.02f);
    const auto* wall = ai->Actions().empty() ? nullptr :
        dynamic_cast<CAISoldierCoverFireAction*>(ai->Actions().front().get());
    CHECK(wall && wall->start == 0 && wall->holdFire);
    CHECK(OnlyDetectPending(soldier));
    sm->Reset();
    // A group takes priority over a like-named path. It must wait for
    // the script snapshot even when the observer already knows a contact.
    descriptor.target = CalcStrCRC("TF_OPFORS");
    descriptor.targetLock = true;
    descriptor.holdFire = false;
    path.crc = descriptor.target;
    sm->AddPath(path);
    sm->AddActorMove(descriptor);
    CHECK(lesson.StartActorBehavior(&soldier, descriptor.name));
    sm->Update(0.02f);
    sm->Update(0.02f);
    CHECK(!OnlyDetectPending(soldier));
    ai->AddSoldier(target, 0);
    sm->Update(0.02f);
    wall = ai->Actions().empty() ? nullptr :
        dynamic_cast<CAISoldierCoverFireAction*>(ai->Actions().front().get());
    CHECK(wall && !wall->holdFire && !wall->fireAtPoint);
    CHECK(OnlyDetectPending(soldier));
    sm->Reset();
    // Kind 2 uses a sight expression even with a colliding path and
    // TargetLock set. Sample the actor's feet when the expression fires.
    for (const auto mode : {CalcStrCRC("FindCover"), CalcStrCRC("CORNERFIRE")}) {
        soldier.threatTracker.Clear(nullptr);
        descriptor.fireMode = mode;
        sm->AddPath(path);
        sm->AddActorMove(descriptor);
        CHECK(lesson.StartActorBehavior(&soldier, descriptor.name));
        sm->Update(0.02f);
        sm->Update(0.02f);
        CHECK(!OnlyDetectPending(soldier));
        soldier.threatTracker.Search(soldier, {target});
        CHECK(soldier.threatTracker.Knows(*target));
        targetBody.curPos = {-43.843956f, -0.1499f, -39.74812f};
        sm->Update(0.02f);
        CHECK(OnlyDetectPending(soldier));
        const auto* current = ai->Actions().empty() ? nullptr : ai->Actions().front().get();
        const auto atContact = [&](const scene::Vec3& point) {
            return point.x == targetBody.curPos.x && point.y == targetBody.curPos.y && point.z == targetBody.curPos.z;
        };
        if (mode == CalcStrCRC("FindCover")) {
            const auto* use = dynamic_cast<const CAISoldierUseCoverAction*>(current);
            CHECK(use && use->bits == 0x65 && atContact(use->target));
        } else {
            const auto* turn = dynamic_cast<const CAISoldierCornerFireAction*>(current);
            CHECK(turn && turn->start == 0 && turn->waitUpdates == 5 && atContact(turn->target));
        }
        sm->Reset();
        targetBody.curPos = {0, 0, 12};
    }
    descriptor.target = target->name;
    descriptor.targetLock = false;
    descriptor.fireMode = CalcStrCRC("CORNERFIRE");
    sm->AddActorMove(descriptor);
    CHECK(lesson.StartActorBehavior(&soldier, descriptor.name));
    sm->Update(0.02f);
    sm->Update(0.02f);
    const auto* corner = ai->Actions().empty() ? nullptr :
        dynamic_cast<CAISoldierCornerFireAction*>(ai->Actions().front().get());
    CHECK(corner && corner->start == 0 && corner->target.z == 12 && corner->waitUpdates == 5);
    CHECK(OnlyDetectPending(soldier));
    sm->Reset();
    ai->Reset();
}

// CGrenadeDetectTrigger::Update 0x2fac10: a released frag of a hostile thrower within GrenadeRange of the unit;
// COutOfAmmoTrigger::Update 0x2fb8a8: the weapon in hand out of rounds
void testGrenadeDetect() {
    using namespace game;
    auto* ai = CAIManager::Get();
    CSoldier opforBody, usBody;
    const auto setup = [&] {
        ai->Reset();
        auto* o = ai->NewSoldier(CalcStrCRC("Rifleman"), &opforBody, 1, 1);
        auto* u = ai->NewSoldier(CalcStrCRC("Grenadier"), &usBody, 0, 0);
        o->SetSide(1);
        u->SetSide(0);
        return std::pair{o, u};
    };
    auto [opfor, us] = setup();
    opforBody.curPos = {0, 0, 0};
    {
        CGrenadeDetectTrigger near(opfor, 10.0f), far(opfor, 5.0f), own(us, 10.0f);
        CHECK(!near.Update(0));
        ai->ReleaseGrenade({0, 0, 7}, 1, {}, nullptr, -1, {}, us);
        CHECK(near.Update(0) && !far.Update(0) && !own.Update(0));
    }
    std::tie(opfor, us) = setup();
    {
        CGrenadeDetectTrigger near(opfor, 10.0f);
        ai->ReleaseGrenade({0, 0, 3}, 2, {}, nullptr, -1, {}, us);  // smoke
        CHECK(!near.Update(0));
    }
    CWeapon rifle;
    rifle.owner = &opforBody;
    opforBody.weapons[0] = &rifle;
    CInven pouch;
    opforBody.ShareInven(&pouch);
    COutOfAmmoTrigger empty(opfor);
    CHECK(!empty.Update(0));
    rifle.clipEmpty = true;
    CHECK(empty.Update(0));
    opforBody.weapons[0] = nullptr;
    opforBody.ShareInven(nullptr);
    ai->Reset();
}

void testPatrol() {
    using namespace game;
    auto* sm = CScriptManager::Get();
    auto* ai = CAIManager::Get();
    struct Patrol : CScript { const char* Name() const override { return "Patrol"; } } lesson;
    CSoldier body, targetBody;
    CAISoldier soldier;
    soldier.human = &body;
    soldier.body = &body;
    LevelActorMove descriptor;
    descriptor.name = CalcStrCRC("Patrol");
    descriptor.unit = soldier.name = CalcStrCRC("Walker");
    CPath path;
    path.crc = CalcStrCRC("Route");
    path.locators.resize(3);
    for (int i = 0; i < 3; ++i) path.locators[i].pos.z = float(i + 1);

    // Activation waits for !busy. A zero-delay path goes straight to
    // OnFinished even with Loop and WaitAndSee set.
    descriptor.patrolPath = path.crc;
    descriptor.loop = descriptor.waitAndSee = true;
    descriptor.finishedScript = CalcStrCRC("EndPatrol");
    descriptor.posture = MOVE_RSH;
    path.locators.back().dir = {1, 0, 0};
    body.lodPos.z = 3;
    const auto tick = [sm](int count) {
        while (count-- > 0) sm->Update(0.02f);
    };
    const auto start = [&] {
        sm->Reset();
        ai->Reset();
        sm->AddPath(path);
        sm->AddActorMove(descriptor);
        CHECK(lesson.StartActorBehavior(&soldier, descriptor.name));
        CHECK(ai->Actions().empty());
        tick(2);
    };
    start();
    const auto attach = [sm](uint32_t key) {
        auto next = std::make_unique<Patrol>();
        next->crc = key;
        sm->AttachScript(std::move(next));
        return sm->GetScript(key);
    };
    const auto* end = attach(descriptor.finishedScript);
    const auto* patrol = ai->Actions().empty() ? nullptr :
        dynamic_cast<CAISoldierMoveAction*>(ai->Actions().front().get());
    CHECK(patrol && patrol->points.size() == 3 && patrol->points[0].z == 1 && patrol->points[2].z == 3);
    tick(2);
    CHECK(patrol && patrol->Finished() && soldier.stopFacing.x == 1);
    ai->Reset();
    tick(4);
    CHECK(end && end->active && OnlyDetectPending(soldier));

    // Delayed routes advance while still busy, then wrap to point zero.
    path.locators.resize(2);
    path.locators[1].pos.z = 10;
    descriptor.waypointDelay = .05f;
    descriptor.waitAndSee = false;
    descriptor.target = 0;
    body.lodPos.z = 1;
    const auto destination = [&] {
        for (const auto& a : ai->Actions())
            if (const auto* leg = dynamic_cast<CAISoldierPathAction*>(a.get()); leg && !leg->Finished()) {
                CHECK(leg->idle == 1);
                return leg->dest.z;
            }
        return -1.0f;
    };
    start();
    tick(4);
    CHECK(destination() == 1);
    tick(2);
    CHECK(destination() == 10);
    body.lodPos.z = 10;
    tick(6);
    CHECK(destination() == 1);

    // WaitAndSee starts that same delay only after contact.
    descriptor.waitAndSee = true;
    descriptor.fireMode = CalcStrCRC("FindCover");
    body.lodPos.z = 1;
    start();
    tick(15);
    CHECK(destination() == 1);
    CAISoldier attacker;
    attacker.side = 1;
    attacker.body = &targetBody;
    soldier.threatTracker.Incoming(soldier, attacker, 1, 1, body.lodPos);
    tick(1);
    CHECK(destination() == -1);
    CHECK(!ai->Actions().empty() && dynamic_cast<CAISoldierUseCoverAction*>(ai->Actions().front().get()));
    tick(4);
    CHECK(destination() == 10);

    // Reaction changes script on sight en route, cancelling arrival.
    soldier.threatTracker.Clear(nullptr);
    soldier.scanDir = {0, 0, 1};
    soldier.scanFov = 100;
    descriptor.reactionScript = CalcStrCRC("LeavePatrol");
    descriptor.target = attacker.name = CalcStrCRC("Contact");
    descriptor.waitAndSee = false;
    body.lodPos.z = -10;
    targetBody.curPos = {0, 0, 12};
    attacker.SetSide(1);
    attacker.human = &targetBody;
    start();
    const auto* alert = attach(descriptor.reactionScript);
    tick(2);
    CHECK(destination() == 1);
    soldier.threatTracker.Search(soldier, {&attacker});
    tick(1);
    CHECK(alert && alert->active && destination() == -1 && OnlyDetectPending(soldier));
    sm->Reset();
    ai->Reset();
}

void testSelectionGesture() {
    using namespace game;
    auto* ai = CAIManager::Get();
    auto* hud = CHUDCmd::Get();
    auto* orators = CAIOratorManager::Get();
    auto* voice = CAIVOManager::Get();
    auto* sky = CRandomManager::Get()->GetSkyRand();
    const uint32_t seed = sky->Seed();

    scene::Animation acknowledgement;
    auto tables = std::make_unique<SoldierTables>();
    tables->triggers[IDLE_STD][0x17] = {&acknowledgement, 0};
    CSoldier leaderBody, riflemanBody;
    CWeapon rifle;
    riflemanBody.weapons[0] = &rifle;
    leaderBody.tables = tables.get();
    leaderBody.QueueAnim(HumanAnim::IDLE, IDLE_STD, 0, 0, {}, {}, 0, 1, 1);
    auto* leader = ai->NewSoldier(CalcStrCRC("SelectionLeader"), &leaderBody, 4, 0);
    auto* rifleman = ai->NewSoldier(CalcStrCRC("SelectionRifleman"), &riflemanBody, 1, 0);
    ai->AddUSSoldier(leader, kTeam0);
    ai->AddUSSoldier(rifleman, kTeam0);
    hud->Reset();
    hud->currTeam = 1;
    CHECK(voice->Load("MACROEVENT,SIZE,DECAY,DELAY,PRIORITY,PROB,FLAGS\n"
                      "Alert_SelectTL,1,0,0,5,100,0\n"
                      "SUBSCRIBER,MACROEVENT,ANIMATION,CUE,PRI MOD,PROB MOD,FLAGS,CINEMATIC,MAXDIST,PREDELAY,CHAIN\n"
                      "*Soldier,Alert_SelectTL,none,Ready,0,0,0,none,0,0,\n"));
    {
        CAIAction action;
        CHECK(action.Setup({leader, nullptr}, 0, 0));
        hud->viewed = hud->selected = rifleman;
        CHUDInactiveState::s_Instance.DefaultHandleButton(*hud, 1, 1);
        CHECK(hud->viewed == leader && hud->selected == leader);
        CHECK(!leaderBody.IsQueuedTrigger(0x17));
        const auto* orator = orators->Find(leader);
        CHECK(orator && orator->lastCue == "Speech::vo_selectionleader_ready_normal");
    }
    orators->Reset();
    leaderBody.ClearQueue();
    leaderBody.QueueAnim(HumanAnim::IDLE, IDLE_STD, 0, 0, {}, {}, 0, 1, 1);
    hud->viewed = hud->selected = rifleman;
    CHUDInactiveState::s_Instance.DefaultHandleButton(*hud, 1, 1);
    CHECK(leaderBody.IsQueuedTrigger(0x17));

    // In soldier view Cross affects the selection alone. A pending
    // order blocks it, and a third asset cannot enter the grenade view.
    hud->viewed = leader;
    hud->selected = rifleman;
    leader->flags98 |= 0x20000;
    rifleman->flags98 |= 0x20000;
    auto& soldierView = CHUDSoldierInactiveState::s_Instance;
    hud->state = &soldierView;
    hud->teamFlags[1] = 1;
    soldierView.HandleButton(*hud, 1, 9);
    CHECK(rifleman->flags98 & 0x20000);
    hud->teamFlags[1] = 0;
    soldierView.HandleButton(*hud, 1, 9);
    CHECK(!(rifleman->flags98 & 0x20000));
    CHECK(leader->flags98 & 0x20000);
    // MOUT-independent point order. Tapping Square retains the
    // selection. A change of equipment updates the cursor on the next tick.
    soldierView.HandleButton(*hud, 1, 11);
    auto& aim = CHUDSoldierTargetingState::s_Instance;
    auto* cursor = CTargetCursor::Get();
    CHECK(hud->state == &aim && cursor->active && cursor->kind == 3);
    rifle.typeCrc = 0xab99537cu;
    aim.Update(*hud, 0.02f);
    CHECK(cursor->kind == 5);
    rifle.typeCrc = 0;
    aim.HandleButton(*hud, 1, 10);
    CHECK(hud->state == &soldierView && !cursor->active);
    soldierView.HandleButton(*hud, 1, 11);
    cursor->box.cosine = 0.944f;
    aim.HandleButton(*hud, 1, 9);
    CHECK(hud->state == &soldierView && !cursor->active);
    auto* order = ai->Actions().empty() ? nullptr : dynamic_cast<CAISoldierFireAction*>(ai->Actions().front().get());
    CHECK(order && order->Update(0.02f));
    auto* point = order && !order->subs.empty() ? dynamic_cast<CAISoldierPointFireAction*>(order->subs.front().get()) : nullptr;
    CHECK(point && (point->flags & CAIAction::kSuspended));
    CHECK(order && order->Update(0.02f) && order->step == 1);
    CHECK(point && point->soldier == rifleman && point->bits == 0x10c8 && point->cone == 0.944f);
    if (point) {
        point->LateSetup();
        auto* los = dynamic_cast<CAISoldierGetLOSAction*>(point->sub);
        CHECK(los && los->bits == 0xb01 && los->cosine == point->cone);
        point->Finish(true);
    }
    // Private Lesson 1 ref214 and ref215. The aim coordinates pass
    // through unchanged even when a second script replaces the first.
    CHECK(HumanProneFire(rifleman, {-64.125f, 0.75f, 112.625f}));
    auto* previous = ai->Actions().front().get();
    CHECK(HumanProneFire(rifleman, {-72.5f, 1.25f, 104.25f}));
    CHECK(previous->Finished() && rifleman->IsProne());
    auto* prone = dynamic_cast<CAISoldierPointFireAction*>(ai->Actions().front().get());
    CHECK(prone && prone->target.x == -72.5f && prone->target.y == 1.25f && prone->target.z == 104.25f);
    CHECK(prone && prone->bullet == 1 && prone->count == -1 && prone->bits == 0);
    if (prone) prone->Finish(true);
    hud->currTeam = 3;
    soldierView.HandleButton(*hud, 2, 11);
    CHECK(hud->state != &CHUDGrenadeState::s_Instance);
    hud->currTeam = 1;
    soldierView.HandleButton(*hud, 2, 11);
    CHECK(hud->state == &CHUDGrenadeState::s_Instance);
    hud->ChangeToInitialState();

    CHUDDesignatorManager::Get()->Reset();
    hud->Reset();
    orators->Reset();
    voice->Reset();
    ai->Reset();
    sky->SetSeed(seed);
}

void testVoiceSubscribers() {
    using namespace game;
    CAIVOManager voice;
    CHECK(voice.Load("MACROEVENT,SIZE,DECAY,DELAY,PRIORITY,PROB,FLAGS\r\n"
                     "Select,1,0,0.5,5,100,1,\r\n"
                     "\r\nSUBSCRIBER,MACROEVENT,ANIMATION,CUE,PRI MOD,PROB MOD,FLAGS,CINEMATIC,MAXDIST,PREDELAY,CHAIN\r\n"
                     "*Soldier,Select,none,Ready,0,0,1,none,0,0.125,\r\n"
                     "\r\nRELATIONSHIPS,WITH\r\n"));
    CHECK(voice.BucketCount() == 1);
    const uint32_t event = CalcLowerCRC("Select");
    CHECK(voice.SubscriberCount(event) == 1);
    CAISoldier soldier;
    soldier.name = CalcStrCRC("TestSoldier");
    ZeroRandom* sky = CRandomManager::Get()->GetSkyRand();
    const uint32_t saved = sky->Seed();
    ZeroRandom expected(saved);
    voice.Dispatch({event, nullptr, &soldier, nullptr, {}});
    CHECK(sky->Seed() == expected.GetRand());
    CHECK(CAIOratorManager::Get()->Find(&soldier) == nullptr);
    voice.Dispatch({event, nullptr, &soldier, nullptr, {}});  // bucket cooldown
    CHECK(sky->Seed() == expected.Seed());
    voice.Update(0.0625f);
    CHECK(CAIOratorManager::Get()->Find(&soldier) == nullptr);
    voice.Update(0.0625f);
    CHECK(sky->Seed() == expected.GetRand());
    const auto* orator = CAIOratorManager::Get()->Find(&soldier);
    CHECK(orator && orator->lastCue == "Speech::vo_testsoldier_ready_normal" && orator->exclusive);
    CAIOratorManager::Get()->Reset();

    CHECK(voice.Load("MACROEVENT,SIZE,DECAY,DELAY,PRIORITY,PROB,FLAGS,MICROEVENTS\n"
                     "Report,2,2,1,5,100,0,Observed:1\n"
                     "SUBSCRIBER,MACROEVENT,ANIMATION,CUE,PRI MOD,PROB MOD,FLAGS,CINEMATIC,MAXDIST,PREDELAY,CHAIN\n"
                     "*Soldier,Report,none,Report,0,0,0,none,0,0,\n"));
    const uint32_t observed = CalcLowerCRC("Observed");
    voice.MicroEvent(observed, nullptr, &soldier);
    voice.ProcessMessages();
    CHECK(CAIOratorManager::Get()->Find(&soldier) == nullptr);
    voice.MicroEvent(observed, nullptr, &soldier);
    voice.Update(0.25f);  // decay must not erase a threshold crossing already queued
    voice.ProcessMessages();
    orator = CAIOratorManager::Get()->Find(&soldier);
    CHECK(orator && orator->lastCue == "Speech::vo_testsoldier_report_normal");
    CAIOratorManager::Get()->Reset();
    voice.MicroEvent(observed, nullptr, &soldier);  // ignored during cooldown
    voice.Update(1.0f);
    voice.MicroEvent(observed, nullptr, &soldier);
    voice.ProcessMessages();
    CHECK(CAIOratorManager::Get()->Find(&soldier) == nullptr);
    voice.MicroEvent(observed, nullptr, &soldier);
    voice.ProcessMessages();
    CHECK(CAIOratorManager::Get()->Find(&soldier) != nullptr);
    CAIOratorManager::Get()->Reset();
    sky->SetSeed(saved);
}

void testSightingVoice() {
    using namespace game;
    auto* voice = CAIVOManager::Get();
    auto* orators = CAIOratorManager::Get();
    CHECK(voice->Load("MACROEVENT,SIZE,DECAY,DELAY,PRIORITY,PROB,FLAGS\n"
                      "Alert_EnemySighted,1,0,0,2,100,16,\n"
                      "SUBSCRIBER,MACROEVENT,ANIMATION,CUE,PRI MOD,PROB MOD,FLAGS,CINEMATIC,MAXDIST,PREDELAY,CHAIN\n"
                      "*Soldier,Alert_EnemySighted,none,Seen,0,0,0,none,0,0,\n"));
    CAISoldier observer, teammate, target;
    CSoldier observerBody, teammateBody, targetBody;
    observer.name = CalcStrCRC("Observer");
    observer.human = &observerBody;
    observer.body = &observerBody;
    observer.scanDir = {0, 0, 1};
    observer.scanFov = 100;
    teammate.human = &teammateBody;
    teammate.body = &teammateBody;
    teammate.scanDir = observer.scanDir;
    teammate.scanFov = observer.scanFov;
    teammate.experience = 0;
    target.human = &targetBody;
    target.body = &targetBody;
    target.SetSide(1);
    targetBody.curPos = {0, 0, 20};
    CAITeam team;
    team.AddSoldier(observer, true);
    team.AddSoldier(teammate, false);
    target.name = CalcStrCRC("Spotted");
    CSeeTrigger sight(&observer, target.name);
    CHECK(!sight.Update(0));
    observer.threatTracker.Search(observer, {&target});
    CHECK(sight.Update(0) && sight.seen == &target);
    CHECK(!CSeeTrigger(&observer, CalcStrCRC("Other")).Update(0));
    teammate.threatTracker.Search(teammate, {&target});
    CHECK(observer.threatTracker.ChooseThreat() && teammate.threatTracker.ChooseThreat());
    CHECK(orators->Find(&observer) == nullptr);

    ZeroRandom* sky = CRandomManager::Get()->GetSkyRand();
    const uint32_t saved = sky->Seed();
    ZeroRandom expected(saved);
    voice->ProcessMessages();
    const auto* orator = orators->Find(&observer);
    CHECK(orator && orator->lastCue == "Speech::vo_observer_seen_normal");
    CHECK(orators->Find(&teammate) == nullptr && sky->Seed() == expected.GetRand());
    orators->Reset();
    voice->Reset();
    sky->SetSeed(saved);
}

// A free body lets the cinematic tests exercise the full timeout without
// moving the head locator used to check approach direction and flip.
static void BindAidBody(game::CSoldier& patient, game::ZeroWorld& world) {
    using namespace game;
    patient.world = &world;
    LevelData level;
    patient.node = world.NewObject();
    world.Attach(world.NewObject(CalcStrID("test")), patient.node);
    auto& shape = level.havokShapes.emplace_back();
    shape.type = 1;
    shape.radius = .1f;
    auto& body = level.havokBodies.emplace_back();
    body.objectCrc = CalcStrID("rb_test");
    body.mass = 1;
    body.shapes.push_back(shape.nameCrc);
    level.ragdoll.bodies.push_back(0);
    auto& rig = patient.ragdoll;
    CHECK(rig.LoadSetup(patient, level));
    rig.SetRBToBones(world);
}

void testCinemaSeat() {
    using namespace game;
    auto* ai = CAIManager::Get();
    auto* cinema = CCinematicManager::Get();
    auto* props = CPropManager::Get();
    ai->Reset();
    cinema->Reset();
    props->Reset();
    ZeroWorld world;
    CProp vehicle;
    vehicle.world = &world;
    vehicle.node = world.NewObject(CalcStrID("Transport_inst"));
    const int seat = world.NewObject(CalcStrID("RF_EXIT"));
    world.Attach(seat, vehicle.node);
    scene::Mat4 pose;
    pose.m[3][0] = 2;
    world.SetLocal(seat, pose);
    props->AddGenericProp(vehicle);
    const int dummy = world.NewObject(CalcStrID("dummy2"));
    world.Attach(dummy, vehicle.node);
    scene::AnimationSet set;
    auto& exitClip = set.anims.emplace_back();
    exitClip.nameCrc = CalcStrCRC("sld1_exit_soldier_RF");
    exitClip.duration = 2;
    scene::Animation idle;
    idle.duration = 1;
    idle.tracks.resize(2);
    auto tables = std::make_unique<SoldierTables>();
    tables->stdIdles[IDLE_KNL] = CalcLowerCRC("IDLE_KNL");
    tables->transitions[IDLE_KNL][IDLE_KNL][0] = {&idle, 0};
    tables->transitions[IDLE_STD][IDLE_STD][0] = {&idle, 0};
    CSoldier passenger;
    passenger.world = &world;
    passenger.node = world.NewObject(CalcStrID("Passenger"));
    passenger.tables = tables.get();
    passenger.set = &set;
    passenger.QueueAnim(HumanAnim::IDLE, IDLE_STD, 0, 0, {&idle, 0}, {}, 0, 1, 1);
    auto* actor = ai->NewSoldier(CalcStrCRC("Passenger"), &passenger, 4, 0);
    passenger.aiSoldier = actor;
    actor->actorFlags |= 2;
    auto* manager = CSceneManager::Get();
    manager->Reset();
    manager->AddSceneObject(world, passenger.node, 4);
    manager->SyncScene(world);
    auto* scripts = CScriptManager::Get();
    scripts->Reset();
    CCivilian guest;
    guest.aiSoldier = ai->NewSoldier(CalcStrID("Guest"), nullptr, 0, 2, &guest);
    ai->AddSoldier(guest.aiSoldier, 0);
    guest.DeActivate();
    const int door = world.NewObject(CalcStrID("med_passenger_getout_locator"));
    world.Attach(door, vehicle.node);
    world.SetLocal(door, pose);
    // A missing seat still consumes the vehicle column. Its name goes to the orator like any row's (0x17b480: the
    // PAL Chapter 9 exits give each passenger a 1 s oration of the humvee's name), numbered and mixed-case too.
    const std::string csv = "Arrival,Passenger,RB_ENTER1,Transport,0\n"
                            ",Passenger,Center_EnterExit,Transport,0\n"
                            ",Passenger,RF_EXIT,Transport,0\n"
                            ",Guest,med_passenger_getout_locator,Transport,0\n";
    std::vector<uint8_t> cin;
    Put32(cin, 0, 1);
    Put32(cin, 4, 44);
    Put32(cin, 8, 1);
    Put32(cin, 12, 789);
    Put32(cin, 16, 48);
    Put32(cin, 20, uint32_t(csv.size()));
    Put32(cin, 44, 0);
    cin.insert(cin.end(), csv.begin(), csv.end());
    // Empty soldier bank with one entry in each lookup table, then a civilian clip.
    const size_t start = cin.size(), bank = start + 32 + 20 + 12;
    cin.resize(bank + 32 + 68);
    Put32(cin, 24, uint32_t(cin.size() - start));
    Put32(cin, 28, 1);
    Put32(cin, 32, 1);
    for (auto base : {start, bank}) {
        Put32(cin, base, 0x414e494d);
        Put32(cin, base + 24, 0x44415441);
    }
    Put32(cin, start + 32 + 20, exitClip.nameCrc);
    Put32(cin, start + 32 + 28, tables->stdIdles[IDLE_KNL]);
    Put32(cin, bank + 4, 1);
    Put32(cin, bank + 28, 68);
    Put32(cin, bank + 32, CalcStrCRC("sld1_m923_Passenger_GetOut"));
    Put32(cin, bank + 36, 28);
    Put32(cin, bank + 40, 2);
    PutF(cin, bank + 48, 1);
    CHECK(cinema->CacheCinData(true, cin.data(), cin.size()));
    CHECK(cinema->StartCinematic(nullptr, 789));
    pose.m[3][0] = 100;
    world.SetLocal(vehicle.node, pose);
    cinema->Update(.02f);
    // EnterExitHumvee: the exit waits for its 0..3 s timer, then the seat is sampled where the vehicle is then
    CHECK(passenger.curPos.x == 0);
    CHECK(!guest.physicsActive);
    pose.m[3][0] = 200;
    world.SetLocal(vehicle.node, pose);
    scripts->Update(3.1f);
    scripts->Update(.02f);
    // The exit starts seated, without blending from the old pose at the door.
    passenger.SkipIdles();
    CHECK(!passenger.queue.empty() && passenger.queue.front().mode == HumanAnim::CUSTOM && passenger.queue.front().inBlend == 0);
    CHECK(!passenger.queue.empty() && passenger.queue.back().idle == IDLE_KNL && passenger.idleReq == IDLE_KNL);
    passenger.HandleEvent(0xb580183b, 0);
    CHECK((world.NodeAt(dummy).flags & 2) && !(world.NodeAt(passenger.node).flags & 2));
    // The inverse swap must reach culling immediately, even if the cinematic
    // forces full alpha on the same tick and no new props have been added.
    scene::Animation enter;
    enter.nameCrc = CalcStrCRC("sld1_enter_soldier_RF");
    passenger.ClearQueue();
    passenger.QueueAnim(HumanAnim::CUSTOM, IDLE_NONE, 0, 0, {&enter, 0}, {}, 0, 1, 1);
    passenger.HandleEvent(0x67e14fe4, 0);
    CHECK(!passenger.physicsActive && !(world.NodeAt(dummy).flags & 2));
    CHECK(!world.Scene().objects.front().active);
    manager->SyncScene(world);
    SetHumanActive(actor, true);
    CHECK(world.Scene().objects.front().active);
    manager->Reset();
    CHECK(passenger.curPos.x == 202);
    CHECK(guest.physicsActive && guest.curPos.x == 202);
    CHECK(!guest.queue.empty() && guest.queue.front().mode == HumanAnim::CUSTOM);
    scripts->Reset();
    cinema->Reset();
    ai->Reset();
    props->Reset();
}

// S_SaveReportRequest, 0x17b988. The transition holds the block until
// the speaker becomes idle or stops participating in the simulation.
void testCinemaRadioWait() {
    using namespace game;
    auto* ai = CAIManager::Get();
    auto* cinema = CCinematicManager::Get();
    const std::string csv = "Request,Leader,IDLE_KNL_RADIO,none,1\n,Leader,none,SaveRequest,2\n";
    std::vector<uint8_t> cin;
    Put32(cin, 0, 1);
    Put32(cin, 4, 44);
    Put32(cin, 8, 1);
    Put32(cin, 12, 789);
    Put32(cin, 16, 48);
    Put32(cin, 20, uint32_t(csv.size()));
    Put32(cin, 44, 0);
    cin.insert(cin.end(), csv.begin(), csv.end());
    auto tables = std::make_unique<SoldierTables>();
    tables->stdIdles[IDLE_KNL_RADIO] = CalcLowerCRC("IDLE_KNL_RADIO");
    scene::Animation idle;
    tables->transitions[IDLE_KNL][IDLE_KNL_RADIO][0] = {&idle, 0};
    tables->transitions[IDLE_KNL_RADIO][IDLE_KNL_RADIO][0] = {&idle, 0};
    for (bool retire : {false, true}) {
        cinema->Reset();
        CAIOratorManager::Get()->Reset();
        ai->Reset();
        CSoldier body;
        body.tables = tables.get();
        body.QueueAnim(HumanAnim::IDLE, IDLE_KNL, 0, 0, {&idle, 0}, {}, 0, 1, 1);
        auto* actor = ai->NewSoldier(CalcStrCRC("Leader"), &body, 0, 0);
        CHECK(cinema->CacheCinData(true, cin.data(), cin.size()));
        CHECK(cinema->StartCinematic(nullptr, 789));
        cinema->Update(.02f);
        cinema->Update(.02f);
        body.SkipIdles();
        CHECK(body.idleReq == IDLE_KNL_RADIO && !body.IsIdle());
        cinema->Update(.02f);
        CHECK(cinema->lastCue.empty());
        if (retire) actor->actorFlags &= ~2u;
        else while (body.queue.size() > 1) body.queue.pop_front();
        cinema->Update(.02f);
        CHECK(cinema->lastCue == "Speech::vo_leader_saverequest_normal");
        cinema->Reset();
        CAIOratorManager::Get()->Reset();
        ai->Reset();
    }
}

void testCinemaArrival() {
    using namespace game;
    auto* ai = CAIManager::Get();
    auto* cinema = CCinematicManager::Get();
    auto* scripts = CScriptManager::Get();
    cinema->Reset();
    CAIOratorManager::Get()->Reset();
    ai->Reset();
    scripts->Reset();
    const std::string csv = "Rush,First,MOVE_RSH_SIGHT : IDLE_STD_SIGHT,Goal,0\n"
                            ",Second,MOVE_RSH : IDLE_KNL,Goal,0\n";
    std::vector<uint8_t> cin;
    Put32(cin, 0, 1);
    Put32(cin, 4, 44);
    Put32(cin, 8, 1);
    Put32(cin, 12, 789);
    Put32(cin, 16, 48);
    Put32(cin, 20, uint32_t(csv.size()));
    Put32(cin, 44, 0);
    cin.insert(cin.end(), csv.begin(), csv.end());
    scene::Mat4 pose{};
    pose.m[3][2] = 20;
    scripts->AddSpawnLocator(pose, CalcStrCRC("Goal"));
    auto tables = std::make_unique<SoldierTables>();
    tables->stdIdles[IDLE_STD_SIGHT] = CalcLowerCRC("IDLE_STD_SIGHT");
    tables->stdIdles[IDLE_KNL] = CalcLowerCRC("IDLE_KNL");
    scene::Animation idle;
    tables->transitions[IDLE_STD][IDLE_STD_SIGHT][0] = {&idle, 0};
    tables->transitions[IDLE_STD_SIGHT][IDLE_STD_SIGHT][0] = {&idle, 0};
    tables->transitions[IDLE_STD][IDLE_KNL][0] = {&idle, 0};
    tables->transitions[IDLE_KNL][IDLE_KNL][0] = {&idle, 0};
    CSoldier first, second;
    for (auto* body : {&first, &second}) {
        body->tables = tables.get();
        body->QueueAnim(HumanAnim::IDLE, IDLE_STD, 0, 0, {&idle, 0}, {}, 0, 1, 1);
    }
    auto* a = ai->NewSoldier(CalcStrCRC("First"), &first, 0, 0);
    auto* b = ai->NewSoldier(CalcStrCRC("Second"), &second, 0, 0);
    CHECK(cinema->CacheCinData(true, cin.data(), cin.size()));
    CHECK(cinema->StartCinematic(nullptr, 789));
    cinema->Update(.02f);
    const auto path = [](CAISoldier* s) {
        return s->actions.empty() ? nullptr : dynamic_cast<CAISoldierPathAction*>(s->actions.front());
    };
    CHECK(path(a) && path(a)->move == MOVE_RSH && path(a)->idle == IDLE_STD);
    CHECK(path(b) && path(b)->move == MOVE_RSH_LOW && path(b)->idle == IDLE_STD);
    if (path(a)) path(a)->Finish(false);
    cinema->Update(.02f);
    CHECK(!cinema->IsDone() && first.idleReq == IDLE_STD_SIGHT && second.idleReq == IDLE_STD);
    if (path(b)) path(b)->Finish(false);
    cinema->Update(.02f);
    CHECK(cinema->IsDone() && second.idleReq == IDLE_KNL);
    cinema->Reset();
    CAIOratorManager::Get()->Reset();
    ai->Reset();
    scripts->Reset();
}

void testCinemaAid() {
    using namespace game;
    auto* ai = CAIManager::Get();
    auto* cinema = CCinematicManager::Get();
    const std::string csv = "Aid,Helper,MOVE_AID,Patient,0\n,Helper,MOVE_DROP,UnusedLocator,1\n";
    std::vector<uint8_t> cin;
    Put32(cin, 0, 1);
    Put32(cin, 4, 44);
    Put32(cin, 8, 1);
    Put32(cin, 12, 789);
    Put32(cin, 16, 48);
    Put32(cin, 20, uint32_t(csv.size()));
    Put32(cin, 44, 0);
    cin.insert(cin.end(), csv.begin(), csv.end());
    scene::AnimationSet set;
    for (auto name : {"sld1_stdS_toCarrySecure", "sld1_carrySecure_flip", "sld1_aid_death_toSecure",
                      "sld1_aid_toCarryKnl", "sld1_carryKnl_idle", "sld1_carryKnl_toCarrySecure",
                      "sld1_carrySecure_toStd_W", "sld1_carrySecure_toAid", "sld1_aid_lives_toSecure"})
        set.anims.emplace_back().nameCrc = CalcStrCRC(name);
    auto tables = std::make_unique<SoldierTables>();
    for (bool flip : {false, true}) {
        ZeroWorld world;
        CSoldier helper, patient;
        helper.set = patient.set = &set;
        helper.tables = tables.get();
        helper.queue.emplace_back();
        patient.world = &world;
        patient.effectors[0] = world.NewObject();
        scene::Mat4 head;
        head.m[3][2] = 1;
        head.m[0][1] = flip ? 1 : -1;
        world.SetLocal(patient.effectors[0], head);
        auto* actor = ai->NewSoldier(CalcStrCRC("Helper"), &helper, 0, 0);
        ai->NewSoldier(CalcStrCRC("PatientExtra"), nullptr, 0, 0);
        auto* casualty = ai->NewSoldier(CalcStrCRC("Patient"), &patient, 0, 0);
        cinema->Reset();
        CHECK(cinema->CacheCinData(true, cin.data(), cin.size()));
        CHECK(cinema->StartCinematic(nullptr, 789));
        cinema->Update(.02f);
        CHECK(!cinema->IsDone() && ai->Actions().empty());
        patient.bodyState = flip ? 6 : 4;
        cinema->Update(.02f);
        CHECK(!cinema->IsDone() && actor->actions.empty());

        BindAidBody(patient, world);
        auto& rig = patient.ragdoll;
        CHavokManager air;
        for (int i = 0; i < 100; ++i) casualty->Idle(.02f);
        casualty->side = 1;
        casualty->Idle(.02f);
        casualty->side = 0;
        script::CScriptManager::Get()->aidDisabled = true;
        casualty->Idle(.02f);
        script::CScriptManager::Get()->aidDisabled = false;
        for (int i = 0; i < 101; ++i) rig.Step(air);
        CHECK(!rig.CarryReady());
        casualty->Idle(.02f);
        for (int i = 0; i < 100; ++i) rig.Step(air);
        cinema->Update(.02f);
        CHECK(!rig.CarryReady() && actor->actions.empty());
        rig.Step(air);
        // (the port: ready on this machine, ready for the game once the carry pose is published)
        CHECK(!rig.CarryReady());
        UpdateCosmeticRagdolls({&patient}, .02f);
        CHECK(rig.CarryReady() && rig.HasSyncedPose());
        cinema->Update(.02f);
        CHECK(actor->actions.size() == 1);
        if (!actor->actions.empty()) {
            auto* path = dynamic_cast<CAISoldierPathAction*>(actor->actions.front());
            CHECK(path && path->dest.z == -1.73495f && path->facing.z == 1 && path->move == MOVE_RUN);
            if (path) path->Finish(false);
        }
        helper.curPos.z = -1.73495f;
        cinema->Update(.02f);
        CHECK(helper.carried == &patient && patient.carrier == &helper);
        CHECK(helper.curPos.z == -1.73495f && helper.queue.size() == 5);
        if (helper.queue.size() == 5) {
            CHECK(helper.queue.front().anim.anim == &set.anims[0]);
            helper.queue.pop_front();
            CHECK(helper.queue.front().anim.anim == &set.anims[flip ? 1 : 7]);
            helper.queue.pop_front();
            CHECK(helper.queue.front().anim.anim == &set.anims[flip ? 2 : 8]);
            rig.Deactivate();
            cinema->Update(.02f);
            CHECK(!cinema->IsDone() && actor->IsFinished());
            while (helper.queue.size() > 1) helper.queue.pop_front();
            cinema->Update(.02f);
            cinema->Update(.02f);
            CHECK(cinema->IsDone() && cinema->lastCue.empty() && !actor->IsFinished());
            auto* drop = ai->Actions().front().get();
            CHECK(drop->Update(.02f));
            CHECK(helper.queue.size() == 3 && helper.queue.front().anim.anim == &set.anims[5]);
            CHECK(drop->Update(.02f) && patient.carrier == &helper);
            while (helper.queue.size() > 1) helper.queue.pop_front();
            CHECK(!drop->Update(.02f) && !helper.carried && !patient.carrier);
        }
        cinema->Reset();
        ai->Reset();
    }
}

void testCinemaVariants() {
    using namespace game;
    auto* cinema = CCinematicManager::Get();
    cinema->Reset();
    auto* camera = CRandomManager::Get()->GetCameraRand();
    const auto seed = camera->Seed();
    const auto request = CalcStrCRC("FdVariant : 4");
    const auto selected = CalcStrCRC("FdVariant0");
    const std::string csv = "FdVariant0,PAUSE,,,,\n";
    std::vector<uint8_t> cin;
    Put32(cin, 0, 1);
    Put32(cin, 4, 44);
    Put32(cin, 8, 1);
    Put32(cin, 12, selected);
    Put32(cin, 16, 48);
    Put32(cin, 20, uint32_t(csv.size()));
    Put32(cin, 44, 0);
    cin.insert(cin.end(), csv.begin(), csv.end());
    CHECK(cinema->CacheCinData(true, cin.data(), cin.size()));
    camera->SetSeed(0);
    CHECK(cinema->StartCinematic(nullptr, request, false, false, nullptr, .5f));
    CHECK(CPhysicsManager::TimeScale() == .5f);  // no camera selector
    CHECK(camera->Seed() == 0x3c6ef35fu && cinema->Current() == selected);
    CHECK(!cinema->StartCinematic(nullptr, request, false, false, nullptr, 1.f, false, true));
    CHECK(camera->Seed() == 0x3c6ef35fu && !cinema->IsDone(request));
    camera->SetSeed(0);
    cinema->Kill();
    cinema->Update(0.02f);
    CHECK(camera->Seed() == 0x3c6ef35fu && cinema->Current() == selected);
    CHECK(cinema->IsDone(request) && !cinema->IsDone(selected));
    cinema->Reset();
    camera->SetSeed(seed);
}

void testCinemaTracking() {
    using namespace game;
    auto* cinema = CCinematicManager::Get();
    cinema->Reset();
    ZeroWorld world;
    auto* scene = CSceneManager::Get();
    scene->Reset();
    const int target = world.NewObject(CalcStrCRC("Target_BellTower"));
    scene->AddSceneObject(world, target, 0);
    CSoldier body;
    body.world = &world;
    body.node = world.NewObject();
    CAISoldier actor;
    actor.body = actor.human = &body;
    actor.scanFlags = 0x75;
    const std::string csv = "Track,*Root,TRACK,bell,0\n,*Root,TRACK,RESTORE,2\n,*Root,none,none,4\n";
    std::vector<uint8_t> cin;
    Put32(cin, 0, 1);
    Put32(cin, 4, 44);
    Put32(cin, 8, 1);
    Put32(cin, 12, 456);
    Put32(cin, 16, 48);
    Put32(cin, 20, uint32_t(csv.size()));
    Put32(cin, 44, 0);
    cin.insert(cin.end(), csv.begin(), csv.end());
    CHECK(cinema->CacheCinData(true, cin.data(), cin.size()));
    CHECK(cinema->StartCinematic(&actor, 456));
    cinema->Update(0.02f);
    CHECK(actor.scanLookObject == target && actor.scanFlags == 5);
    // PAL holds the block for the missing cue before reaching RESTORE.
    auto* speaker = CAIOratorManager::Get()->For(&actor);
    for (int i = 0; i < 25; ++i) {
        speaker->Update(0.02f);
        cinema->Update(0.02f);
    }
    CHECK(cinema->Block() == 1 && actor.scanLookObject == target);
    for (int i = 0; i < 40 && actor.scanLookObject >= 0; ++i) {
        speaker->Update(0.02f);
        cinema->Update(0.02f);
    }
    CHECK(actor.scanLookObject == -1 && actor.scanFlags == 5);
    cinema->Reset();
    CAIOratorManager::Get()->Reset();
    scene->Reset();
}

void testCinemaConditionalRows() {
    using namespace game;
    auto* cinema = CCinematicManager::Get();
    const std::string csv = "Conditional,*Root,none,none,1,BEGIN\n"
                            ",Report,none,none,9,END\n,Report,none,none,4\n,PAUSE,,,,\n";
    std::vector<uint8_t> cin;
    Put32(cin, 0, 1);
    Put32(cin, 4, 44);
    Put32(cin, 8, 1);
    Put32(cin, 12, 456);
    Put32(cin, 16, 48);
    Put32(cin, 20, uint32_t(csv.size()));
    Put32(cin, 44, 0);
    cin.insert(cin.end(), csv.begin(), csv.end());
    for (int state : {0, 4, 6}) {
        cinema->Reset();
        CSoldier body;
        CAISoldier actor;
        actor.human = &body;
        actor.body = &body;
        body.bodyState = state;
        CCinematicPausedTrigger paused(456);
        CHECK(cinema->CacheCinData(true, cin.data(), cin.size()));
        CHECK(cinema->StartCinematic(&actor, 456));
        // An out actor costs one update at BEGIN and bypasses block 9.
        // END restores timing for block 4. A live speaker reaches block 9.
        const int pauseTick = state ? 6 : 10;
        for (int tick = 1; tick <= pauseTick; ++tick) {
            cinema->Update(.02f);
            CHECK(paused.Update(0) == (tick == pauseTick));
        }
        cinema->Reset();
    }
}

void testCinemaControls() {
    auto* cinema = game::CCinematicManager::Get();
    constexpr uint32_t crc = 456;
    const std::string csv = "Controls,TR_Test,TRUE,,,\n,PAUSE,,,,\n,SHAKE,1,,,\n,TR_Test,False,,,\n"
                            ",CINEMAMODE,,,,\n,NORMALMODE,,,,\n,*Root,none,none,1,,,*Root\n";
    std::vector<uint8_t> cin;
    Put32(cin, 0, 1);
    Put32(cin, 4, 44);
    Put32(cin, 8, 1);
    Put32(cin, 12, crc);
    Put32(cin, 16, 48);
    Put32(cin, 20, uint32_t(csv.size()));
    Put32(cin, 44, 0);
    cin.insert(cin.end(), csv.begin(), csv.end());
    cinema->Reset();
    auto flag = CreateManualTrigger(false, true, CalcStrCRC("TR_Test"));
    CCinematicPausedTrigger any(0), match(crc), other(crc + 1);
    CHECK(cinema->CacheCinData(true, cin.data(), cin.size()));
    CHECK(cinema->StartCinematic(nullptr, crc));
    cinema->Update(.02f);
    CHECK(flag.get()->Evaluate() && !any.Update(0));
    cinema->Update(.02f);
    CHECK(any.Update(0) && match.Update(0) && !other.Update(0));
    cinema->Update(3);
    CHECK(match.Update(0) && flag.get()->Evaluate());
    cinema->Continue();
    cinema->Update(.02f);  // (the SHAKE row takes no update of its own: the trigger row follows at once)
    CHECK(!match.Update(0) && !flag.get()->Evaluate());
    cinema->Update(.02f);
    CHECK(cinema->Cineractive());
    game::CPhysicsManager::SetTimeScale(.5f);
    cinema->Update(.02f);
    CHECK(!cinema->Cineractive() && !cinema->IsDone());
    CHECK(game::CPhysicsManager::TimeScale() == 1.f);
    cinema->Update(.02f);
    CHECK(!cinema->IsDone());
    for (int i = 0; i < 3; ++i) cinema->Update(.02f);
    CHECK(cinema->IsDone());
    cinema->Reset();
}

// CCinematicManager::SetCineractiveMode 0x17e928: a cineractive scene makes the fire teams' role characters
// invincible (StartCinematic's last parameter, +0x68) and mortal again at its end; LessonBase::PlayCinema's scenes
// (the parameter false) leave them as they are
void testCineractiveInvincibleCast() {
    auto* ai = game::CAIManager::Get();
    auto* cinema = game::CCinematicManager::Get();
    constexpr uint32_t crc = 789;
    const std::string csv = "Invincible,*Root,none,none,1\n";
    std::vector<uint8_t> cin;
    Put32(cin, 0, 1);
    Put32(cin, 4, 44);
    Put32(cin, 8, 1);
    Put32(cin, 12, crc);
    Put32(cin, 16, 48);
    Put32(cin, 20, uint32_t(csv.size()));
    Put32(cin, 44, 0);
    cin.insert(cin.end(), csv.begin(), csv.end());
    ai->Reset();
    cinema->Reset();
    CHECK(cinema->CacheCinData(true, cin.data(), cin.size()));
    game::CSoldier body;
    auto* leader = ai->NewSoldier(42, &body, 4, 0);
    ai->AddUSSoldier(leader, game::kTeam0);
    CHECK(cinema->StartCinematic(nullptr, crc, false, true) && body.invincible);
    for (int i = 0; i < 3; ++i) cinema->Update(0.02f);
    CHECK(cinema->IsDone() && !body.invincible);
    body.invincible = true;
    CHECK(cinema->StartCinematic(nullptr, crc, false, false, nullptr, 1.0f, false, false, false) && body.invincible);
    for (int i = 0; i < 3; ++i) cinema->Update(0.02f);
    CHECK(cinema->IsDone() && body.invincible);
    cinema->Reset();
    ai->Reset();
}

// Lesson1Event51 0x1de22f8 and Lesson4Event18 0x1e03ac8 say two lines each. LessonBase::PlayCinema 0x1e1d8d8 queues every
// line: none is lost while another is spoken, one that is asked for twice comes once, and the squad stays invincible through
// all of them and after.
template <class L> void testQueuedLessonLines(int number, int (L::*event)(), const char* first, const char* second) {
    auto* ai = game::CAIManager::Get();
    auto* cinema = game::CCinematicManager::Get();
    auto* sm = CScriptManager::Get();
    const uint32_t lines[] = {CalcStrCRC(first), CalcStrCRC(second), CalcStrCRC("vo_platoonleader_lessonANY_pl_4")};
    const std::string csv = "Line,*Root,none,none,1\n";
    constexpr uint32_t names = 12 + 3 * 32;
    std::vector<uint8_t> cin;
    Put32(cin, 0, 1);
    Put32(cin, 4, names);
    Put32(cin, 8, 3);
    for (uint32_t i = 0; i < 3; ++i) {
        Put32(cin, 12 + i * 32, lines[i]);
        Put32(cin, 16 + i * 32, names + 4);
        Put32(cin, 20 + i * 32, uint32_t(csv.size()));
    }
    Put32(cin, names, 0);
    cin.insert(cin.end(), csv.begin(), csv.end());
    ai->Reset();
    cinema->Reset();
    sm->Reset();
    CHECK(cinema->CacheCinData(false, cin.data(), cin.size()));
    game::CSoldier body;
    auto* leader = ai->NewSoldier(42, &body, 4, 0);
    ai->AddUSSoldier(leader, game::kTeam0);
    body.invincible = true;
    L lesson;
    lesson.m_2a0 = number;
    lesson.m_218 = CreateTrigger<CFadingTrigger>();
    (lesson.*event)();
    // (what he says to an order that the lesson doesn't want, twice)
    lesson.PlayReprimandCue(4, 10);
    lesson.UnlockCue();
    lesson.PlayReprimandCue(4, 10);
    for (const uint32_t line : lines) {
        CHECK(cinema->Current() == line && !cinema->IsDone() && body.invincible);
        for (int i = 0; i < 20 && cinema->Current() == line; ++i) cinema->Update(.02f);
    }
    CHECK(cinema->IsDone() && body.invincible);
    sm->Reset();
    cinema->Reset();
    ai->Reset();
}

// CCinematicManager::SetCineractiveMode 0x17e928 runs its whole body on every call: a scene started without
// cineractive mode still takes the bars down and sets the named actors' +0x98 bits 34 and 16; the ambient VO stops
// for a cineractive scene and comes back only when Update 0x17f118 completes it.
void testCineractiveEveryCall() {
    auto* ai = game::CAIManager::Get();
    auto* cinema = game::CCinematicManager::Get();
    auto* voice = game::CAIVOManager::Get();
    constexpr uint32_t crc = 790;
    const std::string csv = "Every,EveryGunner,none,none,1\n";
    std::vector<uint8_t> cin;
    Put32(cin, 0, 1);
    Put32(cin, 4, 44);
    Put32(cin, 8, 1);
    Put32(cin, 12, crc);
    Put32(cin, 16, 48);
    Put32(cin, 20, uint32_t(csv.size()));
    Put32(cin, 44, 0);
    cin.insert(cin.end(), csv.begin(), csv.end());
    ai->Reset();
    cinema->Reset();
    voice->Reset();
    CHECK(cinema->CacheCinData(true, cin.data(), cin.size()));
    game::CSoldier body;
    auto* gunner = ai->NewSoldier(CalcStrCRC("EveryGunner"), &body, 1, 1);
    ai->AddSoldier(gunner, 0);
    // An actor outside the three player teams retains Play's lock until completion.
    game::CAITeam team;
    game::CAISoldier actor, buddy;
    actor.team = buddy.team = &team;
    team.soldiers = {&actor, &buddy};
    constexpr uint64_t lock = 1ull << 17;
    actor.flags98 = buddy.flags98 = 0;
    CHECK(cinema->StartCinematic(&actor, crc));
    CHECK((actor.flags98 & buddy.flags98 & lock) != 0);
    CHECK(!cinema->StartCinematic(&actor, crc, false, false, nullptr, 1, false, true, true,
                                  {.skipTeamLock = true, .interruptible = true}));
    CHECK(!cinema->killOnStart);
    for (int i = 0; i < 6 && !cinema->killOnStart; ++i) cinema->Update(0.02f);
    CHECK(cinema->killOnStart && !cinema->IsDone());
    CHECK(((actor.flags98 | buddy.flags98) & lock) == 0);
    team.SetSelfPreservationLockoutDeep(true);
    cinema->Kill();
    cinema->Update(0.02f);
    CHECK(cinema->IsDone() && !cinema->killOnStart);
    CHECK(((actor.flags98 | buddy.flags98) & lock) == 0);

    constexpr uint64_t kNamed = (1ull << 34) | (1ull << 16);
    gunner->flags98 &= ~kNamed;
    CScript::SetBorders(true, false);
    CHECK(cinema->StartCinematic(nullptr, crc, false, false));
    CHECK((gunner->flags98 & kNamed) == kNamed && voice->Enabled());
    CScript::UpdateBorders(2.0f);
    CHECK(!CScript::BordersVisible());
    for (int i = 0; i < 3; ++i) cinema->Update(0.02f);
    CHECK(cinema->IsDone());
    CHECK(cinema->StartCinematic(nullptr, crc, false, true));
    CHECK((gunner->flags98 & kNamed) == 0 && !voice->Enabled());
    for (int i = 0; i < 3; ++i) cinema->Update(0.02f);
    CHECK(cinema->IsDone() && (gunner->flags98 & kNamed) == kNamed && voice->Enabled());
    cinema->Reset();
    CScript::SetBorders(false, false);
    voice->Reset();
    ai->Reset();
}

void testMovieBorders() {
    using namespace render;
    auto* cinema = game::CCinematicManager::Get();
    const FrameLayout layout = ComputeFrameLayout(2560, 720);
    DisplayList list;
    constexpr uint32_t crc = 123;
    const std::string csv = "BorderTest,*Root,none,none,1\n";
    std::vector<uint8_t> cin;
    Put32(cin, 0, 1);
    Put32(cin, 4, 44);
    Put32(cin, 8, 1);
    Put32(cin, 12, crc);
    Put32(cin, 16, 48);
    Put32(cin, 20, uint32_t(csv.size()));
    Put32(cin, 44, 0);
    cin.insert(cin.end(), csv.begin(), csv.end());

    cinema->Reset();
    CHECK(cinema->CacheCinData(true, cin.data(), cin.size()));
    game::CHUDCmd::Get()->flags |= 0x4000u;
    CHECK(cinema->StartCinematic(nullptr, crc, false, true));
    CHECK(!(game::CHUDCmd::Get()->flags & 0x4000u));
    CScript::UpdateBorders(0.5f);
    CScript::RenderBorders(list, layout);
    CHECK(CScript::BordersVisible());
    CHECK(list.vertices().size() == 12);
    if (list.vertices().size() == 12) {
        const auto& vertices = list.vertices();
        CHECK(vertices[0].r == 0 && vertices[0].g == 0 && vertices[0].b == 0 && vertices[0].a == 63);
        CHECK(vertices[0].x < 0.0f && vertices[1].x > kFrameWidth);
        CHECK(std::fabs(vertices[2].y - 9.28f) < 0.01f);
        CHECK(std::fabs(vertices[6].y - (kFrameHeight - 9.28f)) < 0.01f);
        CHECK(list.draws()[0].state.wide && list.draws()[0].state.blend.enable);
    }
    list.clear();
    CScript::UpdateBorders(0.75f);
    CScript::RenderBorders(list, layout);
    CHECK(!list.vertices().empty() && list.vertices()[0].a == 127);
    const auto native = ComputeFrameLayout(960, 544);
    const bool oldClip = clipCinematicTiles;
    clipCinematicTiles = true;
    list.clear();
    CScript::RenderBorders(list, native);
    CHECK(list.cinematicBorders == 0 && list.vertices().size() == 12);
    CScript::RenderBorders(list, native);
    CHECK(list.cinematicBorders == 0 && list.draws().size() == 1);
    CHECK(list.vertices().front().x < 320 * (1 - native.hExtend));
    list.clear();
    CHECK(!list.cinematicBorders);
    for (int i = 0; i < 3; ++i) cinema->Update(0.02f);
    CHECK(cinema->IsDone() && !cinema->Cineractive());
    CScript::UpdateBorders(0.5f);
    list.clear();
    CScript::RenderBorders(list, native);
    CHECK(!list.cinematicBorders);
    clipCinematicTiles = oldClip;
    CHECK(!list.vertices().empty() && list.vertices()[0].a == 63);
    CScript::UpdateBorders(0.6f);
    CHECK(!CScript::BordersVisible());
    list.clear();
    CScript::RenderBorders(list, layout);
    CHECK(list.vertices().empty());

    CHECK(cinema->StartCinematic(nullptr, crc, false, true));
    CScript::UpdateBorders(0.75f);
    cinema->Reset();
    CScript::RenderBorders(list, layout);
    CHECK(list.vertices().empty());
}

// CCinematic SHAKE rows (Chapters 3_2, 4_1, 4_2, 6_1, 6_2): no time = CImpactCamFX::Begin(level) on the main and blend
// cameras; a time = both cameras' linear vibration toward the level; the rows take no update of their own.
void testCinemaShake() {
    using namespace game;
    auto* cinema = CCinematicManager::Get();
    auto* cameras = CCameraManager::Get();
    cinema->Reset();
    cameras->Reset();
    cameras->Setup(nullptr);
    const uint32_t crc = CalcStrCRC("ShakeScene");
    const std::string csv = "ShakeScene,*Root,none,none,0,,,\n"
                            ",SHAKE,2,,,\n"
                            ",SHAKE,0.5,1,,\n"
                            ",*Root,none,none,1\n";
    std::vector<uint8_t> cin;
    Put32(cin, 0, 1);
    Put32(cin, 4, 44);
    Put32(cin, 8, 1);
    Put32(cin, 12, crc);
    Put32(cin, 16, 48);
    Put32(cin, 20, uint32_t(csv.size()));
    Put32(cin, 44, 0);
    cin.insert(cin.end(), csv.begin(), csv.end());
    CHECK(cinema->CacheCinData(true, cin.data(), cin.size()));
    CHECK(cinema->StartCinematic(nullptr, crc));
    for (int i = 0; i < 3 && cameras->Main()->impact.level == 0.0f; ++i) cinema->Update(0.02f);
    CHECK(std::fabs(cameras->Main()->impact.level - 0.2f) < 1e-6f);
    CHECK(std::fabs(cameras->Main()->hudShakeTarget - 0.5f) < 1e-6f && std::fabs(cameras->Main()->hudShakeRate - 0.5f) < 1e-6f);
    CHECK(cameras->Blend()->GetVibrationLevel() >= 0.2f);
    cinema->Reset();
    cameras->Reset();
}

void testFixedCinemaCamera() {
    using namespace game;
    auto* cinema = CCinematicManager::Get();
    auto* cameras = CCameraManager::Get();
    cinema->Reset();
    cameras->Reset();
    cameras->Setup(nullptr);

    const uint32_t crc = CalcStrCRC("FixedCamera");
    const std::string csv = "FixedCamera,*Root,none,none,0,,,\n"
                            ",*Root,none,none,1,,POS,4,2,3,LOOKAT,4,2,4,5,2,1\n"
                            ",*Root,none,none,12,,,,,2,1\n"
                            ",*Root,none,none,16,,,*Root\n"
                            ",*Root,none,none,21,,POS,6,2,3,LOOKAT,6,2,4\n"
                            ",*Root,none,none,580,,,,restore\n"
                            ",*Root,none,none,601\n";
    std::vector<uint8_t> cin;
    Put32(cin, 0, 1);
    Put32(cin, 4, 44);
    Put32(cin, 8, 1);
    Put32(cin, 12, crc);
    Put32(cin, 16, 48);
    Put32(cin, 20, uint32_t(csv.size()));
    Put32(cin, 44, 0);
    cin.insert(cin.end(), csv.begin(), csv.end());
    CHECK(cinema->CacheCinData(true, cin.data(), cin.size()));
    // The POS row arms the reset even before it is reached. Starting
    // in normal mode applies it immediately unless argument 10 is off.
    CHECK(cinema->StartCinematic(nullptr, crc, false, false, nullptr, .5f, false, false, true,
                                 {.resetCamera = false}));
    CHECK(CPhysicsManager::TimeScale() == .5f);
    cinema->Kill();
    cinema->Update(.02f);
    CHECK(CPhysicsManager::TimeScale() == .5f);
    CHECK(cinema->StartCinematic(nullptr, crc, false, false, nullptr, .5f));
    CHECK(CPhysicsManager::TimeScale() == 1.f);
    cinema->Update(0.02f);
    CHECK(cameras->Active() == kCamMain);
    cinema->Update(0.02f);
    CHECK(cameras->Active() == kCamBlend);
    CHECK(cameras->Blend()->GetZoom() == 1.0f);
    cameras->SimUpdate(0.02f);
    CHECK(std::fabs(cameras->CurrentMatrix().m[3][0] - 0.005998f) < 1e-6f);
    CHECK(std::fabs(cameras->Blend()->GetZoom() - 1.02f) < 1e-6f);

    for (int i = 0; i < 19; ++i) {
        cinema->Update(0.02f);
        cameras->SimUpdate(0.02f);
    }
    CHECK(cameras->Active() == kCamBlend);  // zoom at block 12 did not release the shot
    const auto before = cameras->CurrentMatrix().Translation();
    cinema->Update(0.02f);
    CHECK(cameras->Active() == kCamBlend);
    CHECK(std::fabs(cameras->Blend()->GetWorldMatrix().m[3][0] - before.x) < 1e-6f);
    CHECK(std::fabs(cameras->Blend()->GetZoom() - 1.4f) < 1e-5f);

    for (int i = 0; i < 550; ++i) {
        cameras->SimUpdate(0.02f);
        cinema->Update(0.02f);
    }
    const auto& final = cameras->CurrentMatrix();
    CHECK(std::fabs(final.m[3][0] - 6.0f) < 1e-4f);
    CHECK(std::fabs(final.m[3][1] - 2.0f) < 1e-4f);
    CHECK(std::fabs(final.m[3][2] - 3.0f) < 1e-4f);
    CHECK(std::fabs(final.m[0][2] - 1.0f) < 1e-4f);
    CHECK(cameras->Blend()->GetZoom() == 2.0f);
    for (int i = 0; i < 10; ++i) cinema->Update(0.02f);
    CHECK(!cinema->IsDone() && cameras->Active() == kCamMain);  // follow restore
    for (int i = 0; i < 40 && !cinema->IsDone(); ++i) cinema->Update(0.02f);
    CHECK(cinema->IsDone());
    CHECK(cameras->Active() == kCamMain);
    CHECK(std::fabs(cameras->Main()->GetWorldMatrix().m[3][0] - final.m[3][0]) < 1e-6f);

    // A reference following POS sets only the reference. A fresh initial
    // CutTo would also replace the viewed object.
    ZeroWorld world;
    CHuman body;
    body.world = &world;
    body.node = world.NewObject();
    CAISoldier actor;
    actor.body = &body;
    const int viewed = world.NewObject();
    cameras->Main()->SetViewedObject(world, viewed, true);
    CHECK(cinema->StartCinematic(&actor, crc));
    for (int i = 0; i < 16; ++i) cinema->Update(0.02f);
    CHECK(cameras->Active() == kCamBlend);
    cinema->Update(0.02f);
    CHECK(cameras->Active() == kCamMain);
    CHECK(cameras->Main()->reference == body.node && cameras->Main()->viewed == viewed);
    for (int i = 0; i < 5; ++i) cinema->Update(0.02f);
    CHECK(cameras->Active() == kCamBlend);
    cinema->Reset();
    CHECK(cameras->Active() == kCamMain);
    cameras->Reset();

    LevelCollision collision;
    collision.vertices = {{2, -10, -10}, {2, 10, -10}, {2, 0, 10}};
    collision.triangles = {{{0, 1, 2}, 0}};
    CHavokManager::Get()->Setup(collision);
    cameras->Setup(nullptr);
    cameras->BlendCamMoveTo({4, 0, 0}, {4, 0, 1}, 1.0f, 0.0f, 0.0f, true);
    CHECK(cameras->Active() == kCamBlend);
    CHECK(std::fabs(cameras->Blend()->GetWorldMatrix().m[3][0] - 2.05f) < 1e-6f);
    CHavokManager::Get()->Reset();
    cameras->Reset();
}

void testVoiceSubscriberCinematic() {
    using namespace game;
    auto* cinema = CCinematicManager::Get();
    auto* orators = CAIOratorManager::Get();
    auto* hud = CHUDCmd::Get();
    auto* aiManager = CAIManager::Get();
    auto* voice = CAIVOManager::Get();
    CAISoldier selected, leader, other, background;
    CHuman body;
    selected.body = &body;
    selected.name = CalcStrCRC("Selected");
    leader.name = CalcStrCRC("Leader");
    other.name = CalcStrCRC("Other");
    background.name = CalcStrCRC("Background");
    selected.role = 3;
    leader.role = 4;
    aiManager->AddUSSoldier(&selected, kTeam0);
    aiManager->AddUSSoldier(&leader, kTeam0);
    auto* team = aiManager->GetTeamFromUI(1);
    constexpr uint64_t kFireTeamFlags = (1ull << 34) | (1ull << 18);
    selected.flags98 = leader.flags98 = kFireTeamFlags;
    hud->teamFlags[1] = 1;

    const uint32_t crc = CalcStrCRC("TestCinematic");
    const std::string csv = "TestCinematic,*Root,none,none,0,,,*Root\n"
                            ",*TeamLeader,IDLE_KNL_RADIO,Report,1\n"
                            ",&,none,Ack,2\n";
    std::vector<uint8_t> cin;
    Put32(cin, 0, 1);
    Put32(cin, 4, 44);
    Put32(cin, 8, 1);
    Put32(cin, 12, crc);
    Put32(cin, 16, 48);
    Put32(cin, 20, uint32_t(csv.size()));
    Put32(cin, 44, 0);
    cin.insert(cin.end(), csv.begin(), csv.end());
    cinema->Reset();
    CHECK(cinema->CacheCinData(true, cin.data(), cin.size()));

    CHECK(voice->Load("MACROEVENT,SIZE,DECAY,DELAY,PRIORITY,PROB,FLAGS\n"
                      "Report,1,0,0,5,100,0\n"
                      "Ambient,1,0,0,5,100,0\n"
                      "Delayed,1,0,0,5,100,0\n"
                      "SUBSCRIBER,MACROEVENT,ANIMATION,CUE,PRI MOD,PROB MOD,FLAGS,CINEMATIC,MAXDIST,PREDELAY,CHAIN\n"
                      "*Soldier,Report,none,none,0,0,0,TestCinematic,0,0,\n"
                      "*Soldier,Ambient,none,Ambient,0,0,0,none,0,0,\n"
                      "*Soldier,Delayed,none,Delayed,0,0,0,none,0,0.125,\n"));
    ZeroRandom* ai = CRandomManager::Get()->GetAIRand();
    ZeroRandom* sky = CRandomManager::Get()->GetSkyRand();
    const uint32_t savedAI = ai->Seed(), savedSky = sky->Seed();
    voice->Dispatch({CalcLowerCRC("Delayed"), nullptr, &background, nullptr, {}});
    voice->Dispatch({CalcLowerCRC("Report"), team, &selected, &other, {}});
    CHECK(cinema->Current() == crc && cinema->Cineractive());
    CHECK(CPhysicsManager::TimeScale() == 0.1f);
    CHECK((hud->flags & 0x1800) == 0x1800 && (hud->teamFlags[1] & 1) == 0);
    CHECK(selected.flags98 == 0x20000 && leader.flags98 == 0x20000);
    const MVOMacroEvent ambient{CalcLowerCRC("Ambient"), nullptr, &background, nullptr, {}};
    const uint32_t skyBeforeBackground = sky->Seed();
    voice->Send(ambient);
    voice->ProcessMessages();
    voice->Update(0.125f);
    CHECK(sky->Seed() == skyBeforeBackground && !orators->Find(&background));
    const uint32_t aiBeforeRoot = ai->Seed(), skyBeforeRoot = sky->Seed();
    cinema->Update(0.02f);
    CHECK(ai->Seed() == aiBeforeRoot && sky->Seed() == skyBeforeRoot && !orators->Find(&selected));
    CHECK(!orators->Find(&leader) && !orators->Find(&other));
    cinema->Update(0.02f);
    CHECK(orators->Find(&leader) && orators->Find(&leader)->lastCue == "Speech::vo_leader_report_normal");
    CHECK(!orators->Find(&other));
    orators->For(&leader)->Update(1.0f);
    cinema->Update(0.02f);
    CHECK(orators->Find(&other) && orators->Find(&other)->lastCue == "Speech::vo_other_ack_normal");
    CHECK(!orators->Find(&selected));
    orators->For(&leader)->AddOration("Ambient_normal", 5.0f);
    CHECK(orators->Find(&leader)->Busy(FLT_MAX));
    cinema->Update(0.02f);
    CHECK(!cinema->IsDone() && CPhysicsManager::TimeScale() == 0.1f);
    orators->For(&other)->Update(1.0f);
    cinema->Update(0.02f);
    CHECK(orators->Find(&leader)->Busy(FLT_MAX));
    CHECK(cinema->IsDone() && !cinema->Cineractive());
    CHECK(CPhysicsManager::TimeScale() == 1.0f);
    CHECK((hud->flags & 0x1800) == 0 && selected.flags98 == kFireTeamFlags && leader.flags98 == kFireTeamFlags);
    voice->Update(0.125f);
    CHECK(orators->Find(&background) && orators->Find(&background)->lastCue == "Speech::vo_background_delayed_normal");
    orators->Reset();

    body.bodyState = 6;
    hud->teamFlags[1] = 1;
    CHECK(cinema->StartCinematic(&selected, crc, false, true, &other, 0.1f));
    CHECK((hud->flags & 0x1800) == 0x1800 && (hud->teamFlags[1] & 1) == 1);
    voice->Dispatch(ambient);
    CHECK(orators->Find(&background) && orators->Find(&background)->lastCue == "Speech::vo_background_ambient_normal");
    cinema->Reset();
    CHECK(CPhysicsManager::TimeScale() == 1.0f);
    CHECK((hud->flags & 0x1800) == 0 && selected.flags98 == kFireTeamFlags && leader.flags98 == kFireTeamFlags);
    hud->Reset();
    aiManager->Reset();
    voice->Reset();
    orators->Reset();
    ai->SetSeed(savedAI);
    sky->SetSeed(savedSky);
}

void testLevelRecords() {
    // a world file: version, 1 name, then SPWN and MPAT records
    std::vector<uint8_t> b;
    Put32(b, 0, 7);
    Put32(b, 4, 1);
    b.insert(b.end(), {'n', 0});
    Put32(b, b.size(), 0);
    // SPWN (0x50): the matrix, the name CRC
    const size_t s = b.size();
    Put32(b, s, game::LevelTag("SPWN"));
    Put32(b, s + 4, 0x50);
    for (int i = 0; i < 16; ++i) PutF(b, s + 8 + size_t(i) * 4, float(i));
    Put32(b, s + 8 + 0x40, CalcStrCRC("Spawn1"));
    Put32(b, s + 8 + 0x4c, 0);
    // MPAT: name, 2 waypoints, 1 link
    const size_t m = b.size();
    const uint32_t len = 0xc + 2 * 0x40 + 8;
    Put32(b, m, game::LevelTag("MPAT"));
    Put32(b, m + 4, len);
    Put32(b, m + 8, CalcStrCRC("Path1"));
    Put32(b, m + 12, 2);
    Put32(b, m + 16, 1);
    for (int w = 0; w < 2; ++w)
        for (int i = 0; i < 16; ++i) PutF(b, m + 20 + size_t(w) * 0x40 + size_t(i) * 4, float(w * 100 + i));
    Put32(b, m + 20 + 0x80, 0);
    Put32(b, m + 24 + 0x80, 1);
    WldFile f;
    CHECK(ParseWld(b.data(), b.size(), &f));
    CHECK(f.version == 7 && f.names.size() == 1 && f.records.size() == 2);
    game::LevelData d;
    DecodeLevel(f, &d);
    CHECK(d.entries.size() == 2 && d.entries[0].kind == game::LevelEntry::Spawn &&
          d.entries[1].kind == game::LevelEntry::Path);
    CHECK(d.spawns.size() == 1 && d.spawns[0].nameCrc == CalcStrCRC("Spawn1") && d.spawns[0].matrix.m[3][0] == 12.0f);
    CHECK(d.paths.size() == 1 && d.paths[0].nameCrc == CalcStrCRC("Path1") && d.paths[0].waypoints.size() == 2 &&
          d.paths[0].waypoints[1].m[3][2] == 114.0f && d.paths[0].links.size() == 1 &&
          d.paths[0].links[0] == std::make_pair(0, 1));
    // the script manager's locators: the position is row 3, the direction row 0; paths name theirs "waypoint%d"
    CScriptManager* sm = CScriptManager::Get();
    sm->Reset();
    sm->AddSpawnLocator(d.spawns[0].matrix, d.spawns[0].nameCrc);
    CPath p;
    p.crc = d.paths[0].nameCrc;
    for (size_t i = 0; i < d.paths[0].waypoints.size(); ++i) {
        CSpawnLocator l;
        const auto& w = d.paths[0].waypoints[i];
        l.pos = {w.m[3][0], w.m[3][1], w.m[3][2]};
        l.dir = {w.m[0][0], w.m[0][1], w.m[0][2]};
        l.crc = CalcStrCRC(("waypoint" + std::to_string(i + 1)).c_str());
        p.locators.push_back(l);
    }
    sm->AddPath(p);
    const CPath* got = sm->GetPath(CalcStrCRC("Path1"));
    CHECK(got && got->GetLocator(1) && got->GetLocator(1)->pos.z == 114.0f && got->GetLocator(0)->dir.x == 0.0f);
    sm->Reset();
}

// a font with every printable character 8 wide, line height 16 (the header's byte 5)
Font TestFont() {
    std::vector<uint8_t> f(Font::kFileHeader + 96 * Font::kGlyphSize, 0);
    Put32(f, 0, Font::kMagic);
    f[4] = 96;
    f[5] = 16;
    for (int i = 0; i < 96; ++i) {
        uint8_t* g = &f[Font::kFileHeader + size_t(i) * Font::kGlyphSize];
        g[0] = uint8_t(32 + i), g[1] = 8, g[2] = 0, g[3] = 0, g[4] = 8, g[5] = 16;
    }
    Font font;
    font.Read(f.data(), f.size());
    return font;
}

void testHud() {
    using namespace fsw::game;
    // the table's defaults: the original's THUDConfigInt / Float / Color values
    const CHUDConfig& k = CHUDConfig::Defaults();
    CHECK(k.Int(kHciInfoTextX) == 320 && k.Int(kHciInfoTextY) == 430 && k.Int(kHciInfoFrameX) == 8 &&
          k.Int(kHciObjectiveX) == 580 && k.Int(kHciObjectiveWrap) == 160 && k.Int(kHciGPSWrap) == 310);
    CHECK(k.Float(kHcfInfoFade) == 0.25f && k.Float(kHcfFrameCornerX) == 6.0f && k.Float(kHcfFrameLine) == 2.0f &&
          k.floats[88] == 1.0f);
    CHECK(k.Colour(kHccTeamText) == 0xffff9c0eu && k.Colour(kHccFrameFill) == 0x40000000u &&
          k.Colour(kHccFrameLine) == 0xc0ffff00u && k.Colour(kHccShadow) == 0xff000000u);
    CHECK(k.AnchorOf(kHwTrainingIcons) == render::Anchor::Left && k.AnchorOf(kHwObjectiveBox) == render::Anchor::Right);
    HUDConfigSetupUsingDefaults();

    // HUDLinearSetup / Update: 0 -> 1 in 0.25 s
    float v = 0, t = 0, sp = 0;
    HUDLinearSetup(v, 1.0f, t, sp, 0.25f);
    CHECK(t == 1.0f && sp == 4.0f && v == 0.0f);
    HUDLinearUpdate(v, t, sp, 0.1f);
    CHECK(std::fabs(v - 0.4f) < 1e-5f);
    HUDLinearUpdate(v, t, sp, 0.2f);
    CHECK(v == 1.0f);
    HUDLinearSetup(v, 0.0f, t, sp, 0.0f);  // no time: at once
    CHECK(v == 0.0f && sp == 0.0f);
    // GetHUDAlpha: 1 without a flash, (cos(4 pi t) + 1) / 2 while flashing
    g_HUDFlash[4] = 0;
    CHECK(GetHUDAlpha(4) == 1.0f);
    g_HUDFlash[4] = 0.25f;
    CHECK(GetHUDAlpha(4) < 1e-5f);
    UpdateHUDFlash(0.5f);
    CHECK(g_HUDFlash[4] == 0.0f);

    // static: the HUD widgets below keep pointing at it after this test (testCompass draws the objective box)
    static const Font font = TestFont();
    // HUDCalcTextArea: "Alpha team" (10 x 8) centred on (320, 430)
    const HUDArea a = HUDCalcTextArea(u"Alpha team", &font, 320, 430);
    CHECK(a.x0 == 280 && a.x1 == 360 && a.y0 == 422 && a.y1 == 438);
    const HUDArea none = HUDCalcTextArea(u"", &font, 5, 6);
    CHECK(none.x0 == 5 && none.x1 == 5 && none.y0 == 6);

    // HUDWordWrap: 40 pixels = 5 characters per line, breaks at spaces, leading spaces dropped
    char16_t out[64];
    unsigned used = 0;
    CHECK(HUDWordWrap(&font, u"go to the  door now", 40, out, 64, &used));
    std::vector<std::u16string> lines;
    for (unsigned i = 0; i < used;) {
        lines.emplace_back(out + i);
        i += unsigned(lines.back().size()) + 1;
    }
    CHECK(lines.size() == 4 && lines[0] == u"go to" && lines[1] == u"the" && lines[2] == u"door" && lines[3] == u"now");
    CHECK(HUDWordWrap(&font, u"abcdefghij", 40, out, 64, &used));  // a long word is cut
    CHECK(std::u16string(out) == u"abcde" && std::u16string(out + 6) == u"fghij");
    CHECK(!HUDWordWrap(&font, u"go to the door", 40, out, 6, &used));  // no room
    CHECK(!HUDWordWrap(nullptr, u"x", 40, out, 64, &used) && !HUDWordWrap(&font, u"x", 0, out, 64, &used));

    // CHUDFrame::Submit: the inside (6 vertices) and eight corner pieces (48)
    render::DisplayList list;
    HUDCanvas c;
    c.list = &list;
    CHUDFrame fr;
    fr.SetArea({100, 100, 200, 150}, 0.0f);
    fr.alpha = 1.0f;
    fr.SubmitDefault(c);
    CHECK(list.vertices().size() == 54);
    fr.alpha = 0.0f;  // faded out: nothing
    const size_t before = list.vertices().size();
    fr.SubmitDefault(c);
    CHECK(list.vertices().size() == before);
    // SetArea with a time: the edges move at |target - current| / time
    fr.SetArea({0, 0, 300, 250}, 0.5f);
    CHECK(fr.speed[0] == 200.0f && fr.speed[3] == 200.0f);
    fr.Update(0.25f);
    CHECK(fr.cur[0] == 50.0f && fr.cur[2] == 250.0f);

    // CHUDInfoText: the team line, a fore line for 0.5 s, back to the team line
    FontRef ref;
    ref.font = &font;
    CHUDInfoText& it = HUDInfoText();
    it.Reset();
    it.font = ref;
    it.SetBackText(u"Alpha team");
    CHECK(it.state == 1 && it.back == 1 && it.lines[1].x == 280 && it.lines[1].y == 422);
    CHECK(it.target[0] == 272.0f && it.target[1] == 418.0f && it.target[2] == 368.0f && it.target[3] == 442.0f);
    it.Update(0.25f);
    CHECK(it.lines[1].alpha == 1.0f && it.alpha == 1.0f);
    {
        const auto savedFlags = CHUDCmd::Get()->flags;
        const auto savedOptions = UIConfig::Get()->uiOpt;
        for (int test = 0; test < 5; ++test) {
            CHUDCmd::Get()->flags = test == 2 ? 0x800 : 0;
            UIConfig::Get()->uiOpt = test == 3 ? 0x4000 : 0;
            CRulesManager::SetLoadedDifficulty(test == 1 ? 2 : 1);
            fsw::render::DisplayList info;
            SubmitHUD(info);
            CHECK(info.vertices().empty() == (test >= 1 && test <= 3));
        }
        CRulesManager::SetLoadedDifficulty(-1);
        UIConfig::Get()->uiOpt = savedOptions;
        CHUDCmd::Get()->flags = savedFlags;
    }
    it.SetForeText(u"Button locked", 0.5f);
    CHECK(it.state == 2 && it.lines[2].alphaTarget == 1.0f && it.lines[1].alphaTarget == 0.0f);
    it.Update(0.3f);
    CHECK(it.state == 2);
    it.Update(0.3f);  // the time ran out: the fore line fades over 1 s, the team line returns
    CHECK(it.state == 1 && it.lines[2].alphaTarget == 0.0f && it.lines[1].alphaTarget == 1.0f);
    it.HideAll();
    CHECK(it.state == 0 && it.target[0] == 320.0f && it.target[2] == 320.0f);
    it.Show();
    CHECK(it.state == 1);
    it.Reset();

    // CHUDObjectiveBox: right-justified at (580, 100), 160 wide; opens, shows, hides
    CHUDObjectiveBox& ob = HUDObjectiveBox();
    ob.Reset();
    ob.text.font = ref;
    ob.Setup();
    CHECK(ob.state == 1 && ob.cur[0] == 590.0f && ob.cur[1] == 90.0f);
    ob.ShowText(u"Move Alpha team to the wall");
    CHECK(ob.state == 2 && ob.text.Lines().size() == 2 && ob.text.width == 144 && ob.text.height == 32);
    CHECK(ob.text.area.x0 == 436 && ob.text.area.x1 == 580 && ob.target[0] == 426.0f && ob.target[3] == 142.0f);
    ob.Update(0.25f);
    CHECK(ob.state == 3 && ob.text.alphaTarget == 1.0f);
    ob.Hide();
    CHECK(ob.state == 4);
    ob.Update(0.25f);
    CHECK(ob.state == 1 && ob.target[0] == 590.0f && ob.alphaTarget == 0.0f);
    ob.Reset();

    // the training icons' camera-relative quad: the lesson's corners at depth 2 land at the top left of the frame
    // (PCSX2 mout1_start + 1700: the Triangle icon's frame from x 36 to 140, y 31 to 126 of the 640 x 448 frame; the
    // port's right edge is 2 pixels further out: unexplained)
    float x0, y0, x1, y1;
    CamRelToFrame(k.iconCorners[0], k.iconCorners[3] * k.iconYScale, k.iconDepth, &x0, &y0);
    CamRelToFrame(k.iconCorners[2], k.iconCorners[1] * k.iconYScale, k.iconDepth, &x1, &y1);
    CHECK(std::fabs(x0 - 36.0f) < 2.0f && std::fabs(x1 - 140.0f) < 2.5f && std::fabs(y0 - 31.0f) < 2.0f &&
          std::fabs(y1 - 126.0f) < 2.0f);
}

// Run the single-row Chapter 2 aid scene with the common cinematic clips.
void testCinemaAidData() {
    using namespace game;
    auto* cinema = CCinematicManager::Get();
    auto* ai = CAIManager::Get();
    cinema->Reset();
    CHECK(cinema->CacheCinFiles(true, nullptr));
    CHECK(cinema->CacheCinFiles(false, "Chapter1_2"));
    cinema->useCommon = false;
    scene::AnimationSet set;
    set.anims.emplace_back().nameCrc = CalcStrCRC("sld1_carryKnl_idle");
    CSoldier helper, patient;
    helper.set = patient.set = &set;
    helper.queue.emplace_back();
    patient.bodyState = 6;
    ai->NewSoldier(CalcStrCRC("BritSoldier1"), &helper, 0, 0);
    auto* casualty = ai->NewSoldier(CalcStrCRC("US_Deadguy"), &patient, 0, 0);
    ZeroWorld world;
    BindAidBody(patient, world);
    CHavokManager air;
    CHECK(cinema->StartCinematic(nullptr, CalcStrCRC("C_ChapterTwo_HerMajesty_Aid")));
    cinema->Update(.02f);
    CHECK(!helper.carried);
    cinema->Update(.02f);
    CHECK(!helper.carried && !cinema->IsDone());
    for (int tick = 0; tick < 201; ++tick) {
        casualty->Idle(.02f);
        patient.ragdoll.Step(air);
        UpdateCosmeticRagdolls({&patient}, .02f);  // the port: publishes the carry pose once ready
        cinema->Update(.02f);
        if (tick == 199) CHECK(!helper.carried && !cinema->IsDone());
    }
    CHECK(patient.ragdoll.CarryReady());
    CHECK(helper.carried == &patient && helper.queue.size() == 5 && cinema->lastCue.empty());
    for (const auto& node : helper.queue)
        if (node.mode == HumanAnim::CUSTOM) CHECK(node.anim && node.duration > 0);
    while (helper.queue.size() > 1) helper.queue.pop_front();
    cinema->Update(.02f);
    CHECK(cinema->IsDone());
    cinema->Reset();
    ai->Reset();
}

void testDriverPickupData() {
    using namespace game;
    auto* cinema = CCinematicManager::Get();
    auto* scripts = CScriptManager::Get();
    auto* ai = CAIManager::Get();
    cinema->Reset();
    scripts->Reset();
    ai->Reset();
    CObjectiveManager::Get()->Initialise();
    Chapter1Register();
    CSoldier alpha, bravo, driver;
    ai->AddUSSoldier(ai->NewSoldier(CalcStrID("Mendez"), &alpha, 4, 0), kTeam0);
    ai->AddUSSoldier(ai->NewSoldier(CalcStrID("Williams"), &bravo, 4, 0), kTeam1);
    ai->NewSoldier(CalcStrID("NPCSoldier3"), &driver, 1, 0);
    LevelTriggerBox barn;
    barn.nameCrc = CalcStrCRC("TR_Objective_0");
    barn.selectorCrc = CalcStrCRC("TF_ALPHA");
    barn.halfX = barn.halfZ = 2;
    scripts->AddTriggerBox(barn);
    auto* mission = CreateScript(CalcStrCRC("Chapter1_1Script"), false);
    CHECK(mission);
    if (mission) {
        mission->OnMovieDone();
        for (int n = 0; n < 8; ++n) scripts->Update(.02f);
        cinema->Reset();
        CHECK(cinema->CacheCinFiles(false, "Chapter1_1"));
        driver.carrier = &alpha;
        for (int n = 0; n < 3; ++n) scripts->Update(.02f);
        CHECK(cinema->Current() == CalcStrCRC("I_ChapterOne_Driver") && !cinema->IsDone());
        driver.carrier = nullptr;
    }
    cinema->Reset();
    scripts->Reset();
    ai->Reset();
    CObjectiveManager::Get()->Initialise();
    CMovementCursor::Get()->scriptedCasualty = nullptr;
    Chapter1Unregister();
}

void testCinemaCast() {
    using namespace game;
    auto* cinema = CCinematicManager::Get();
    auto* scripts = CScriptManager::Get();
    auto* ai = CAIManager::Get();
    ZeroWorld world;
    CHUDCmd::Get()->world = &world;
    CSoldier bodies[9];
    const char* actors[] = {"Mendez", "Devereux", "Silverman", "Shehadi", "Alvarez",
                            "Williams", "Picoli", "Shimenski", "Ota"};
    const char* starts[] = {"ParkingLotStart0", "ParkingLotStart1", "ParkingLotStart2", "ParkingLotStart3",
                            "AlvarezStart", "Cinema0", "Cinema1", "Cinema2", "Cinema3"};
    for (int i = 0; i < 9; ++i) {
        ai->NewSoldier(CalcStrCRC(actors[i]), &bodies[i], 0, 0);
        bodies[i].groundSnap = false;
        bodies[i].idleReq = IDLE_KNL;
        scene::Mat4 pose;
        pose.m[3][0] = float(i + 1);
        scripts->AddSpawnLocator(pose, CalcStrID(starts[i]));
    }
    CHECK(cinema->CacheCinFiles(false, "Chapter4_1"));
    for (bool place : {false, true}) {
        for (const char* name : {"C_ChapterSeven_ParkingLot_Alpha", "C_ChapterSeven_ParkingLot_Bravo"}) {
            cinema->Reset();
            cinema->useCommon = false;
            CHECK(cinema->StartCinematic(nullptr, CalcStrCRC(name), place));
        }
        for (int i = 0; i < 9; ++i) {
            CHECK(bodies[i].curPos.x == (place ? float(i + 1) : 0.0f));
            CHECK(bodies[i].idleReq == (place ? IDLE_STD : IDLE_KNL));
            if (place) CHECK(bodies[i].targetDir.x > 0.999f);
        }
    }
    cinema->Reset();
    ai->Reset();
    scripts->Reset();
    CHUDCmd::Get()->world = nullptr;
}

void testSubtitles() {
    using namespace game;
    HUDConfigSetupUsingDefaults();
    static const Font font = TestFont();  // (the info text keeps pointing at it after this test)
    HUDInfoText().font.font = &font;
    std::vector<uint8_t> lip(16);
    Put32(lip, 0, 1);
    Put32(lip, 4, 42);
    for (int i = 0; i < 80; ++i) {
        lip.push_back(i % 5 == 4 ? ' ' : 'a');
        lip.push_back(0);
    }
    lip.resize(lip.size() + 2);
    LoadLipData(lip.data(), lip.size());
    CHUDSubtitleManager subs;
    render::DisplayList list;
    subs.AddSubtitle(CalcStrCRC("Subtitles.Report"), 42, 0.5f);
    subs.Update(0.25f);
    HUDSubtitleManager = false;
    subs.Submit({&list});
    CHECK(list.vertices().empty());
    HUDSubtitleManager = true;
    subs.Submit({&list});
    CHECK(!list.vertices().empty());
    // Two lines of 16-pixel text plus shadows.
    float low = 480, high = 0;
    for (const auto& v : list.vertices()) {
        low = std::min(low, v.y);
        high = std::max(high, v.y);
    }
    CHECK(high - low >= 32 && high - low <= 35);
    list.clear();
    subs.Update(0.65f);
    subs.Submit({&list});
    CHECK(!list.vertices().empty());  // minimum two seconds on screen
    list.clear();
    for (int i = 0; i < 80; ++i) subs.Update(0.02f);
    subs.Submit({&list});
    CHECK(list.vertices().empty());
    HUDSubtitleManager = false;
    HUDInfoText().font = {};
    LoadLipData(lip.data(), 0);
}

int dataTests() {
    const char* inst = std::getenv("FSW_TEST_INSTALL");
    if (!inst || !*inst) {
        std::printf("script_tests --data: FSW_TEST_INSTALL not set: skipped\n");
        return 77;
    }
    MMI::SetBOLTPath(inst);
    ResetFSWFileSystem();
    MMI::BOLTLib* audio = nullptr;
    CHECK(MMI::OpenBOLTLib(&audio, MMI::DefaultBOLTProcs(), MMI::MakePlatformFilePath("Bolt/fswaudio.blt").string()));
    testDriverPickupData();
    testCinemaCast();
    testCinemaAidData();
    // train1.CIN: the version 1 file the level caches (302 cinematics), Lesson 1's first line spoken by the PL
    const std::vector<uint8_t> cin = ReadFSWFile("Cinemati\\train1.CIN");
    game::CinFile f;
    std::string err;
    CHECK(game::ParseCin(cin.data(), cin.size(), &f, &err));
    CHECK(f.entries.size() == 302);
    {
        auto common = ReadFSWFile("Cinemati\\common.CIN");
        game::CinFile table;
        CHECK(game::ParseCin(common.data(), common.size(), &table, &err));
        bool paired = false;
        for (const auto& entry : table.entries) {
            if (entry.crc != CalcStrCRC("E_SoldierAid")) continue;
            CHECK(entry.animations.size() == 13);
            for (const auto& clip : entry.animations)
                if (clip.nameCrc == CalcStrCRC("sld1_aid_toCarryKnl_body"))
                    paired = clip.tracks.size() == 35 && std::fabs(clip.duration - 3.9f) < 0.001f;
        }
        CHECK(paired);
    }
    {
        auto chapter = ReadFSWFile("Cinemati\\chap1_2.CIN");
        game::CinFile table;
        CHECK(game::ParseCin(chapter.data(), chapter.size(), &table, &err));
        bool aid = false;
        for (const auto& entry : table.entries) {
            if (entry.csv.find(",MEDIC1,civ_std_aid,") == std::string::npos) continue;
            CHECK(entry.soldierIdles.size() == 51 && entry.soldierTriggers.size() == 269);
            CHECK(entry.civilianIdles.size() == 1 && entry.civilianTriggers.size() == 18);
            for (const auto& rule : entry.civilianTriggers)
                if (rule.key == CalcStrCRC("civ_std_aid"))
                    aid = rule.from == CalcStrCRC("IDLE_STD") && rule.to == rule.from;
        }
        CHECK(aid);
    }
    // The Chapter 1 opening has its own turn clip, stored after the CSV.
    {
        auto chapter = ReadFSWFile("Cinemati\\chap1_1.CIN");
        game::CinFile table;
        CHECK(game::ParseCin(chapter.data(), chapter.size(), &table, &err));
        bool found = false;
        for (const auto& entry : table.entries) {
            if (entry.crc != CalcStrCRC("C_ChapterOne_FirstMove")) continue;
            CHECK(entry.animations.size() == 1);
            if (entry.animations.empty()) continue;
            const auto& turn = entry.animations.front();
            CHECK(turn.nameCrc == CalcStrCRC("1_1Williams_runAndTurn"));
            CHECK(turn.tracks.size() == 35);
            CHECK(std::fabs(turn.duration - 68.0f / 30) < 0.0001f);
            CHECK(!turn.tracks.empty() && turn.tracks.front().PosKeys() == 17);
            found = true;
        }
        CHECK(found);
    }
    mma::Bank speech;
    CHECK(LoadMMABank("Speech", &speech));
    const char* lines[] = {"Lesson1_PL_1", "Lesson1_PL_2", "Lesson1_PL_3", "Lesson1_PL_4"};
    const uint32_t crcs[] = {0xf8c68f04u, 0x1424ea5au, 0x4f853690u, 0xc9213d51u};
    for (int i = 0; i < 4; ++i) {
        const game::CinEntry* e = nullptr;
        // LessonBase::Say 0x1e1d858: "vo_tutorial_lesson%d_pl_%d"
        const std::string cinName = "vo_tutorial_lesson1_pl_" + std::to_string(i + 1);
        for (const auto& c : f.entries)
            if (c.crc == CalcStrCRC(cinName.c_str())) e = &c;
        CHECK(e != nullptr);
        if (!e) continue;
        const auto rows = game::ParseCsv(e->csv);
        bool pl = false;
        for (const auto& r : rows)
            for (const auto& cell : r)
                if (cell == lines[i]) pl = true;
        if (!pl) std::printf("%s: %s\n", cinName.c_str(), e->csv.c_str());
        CHECK(pl);
        const std::string name = game::SpeechCueName("platoonleader", std::string(lines[i]) + "_normal");
        CHECK(CalcLowerCRC(name.c_str()) == crcs[i]);
        CHECK(speech.Find(crcs[i]) >= 0);
    }
    // the cinematics Lesson1Event43..57 start (LessonBase::Say(n) / Say(cue), PlayCinema)
    const char* later[] = {"vo_tutorial_lesson1_pl_28", "vo_tutorial_lesson1_pl_30", "vo_tutorial_lesson1_pl_32",
                           "vo_tutorial_lesson1_pl_34", "vo_tutorial_lesson1_pl_35", "vo_tutorial_lesson1_pl_36",
                           "vo_tutorial_lesson1_pl_37", "vo_tutorial_lesson1_pl_39", "I_LessonOne_ThereHeIs",
                           "vo_Tutorial_Lesson1_PL_200"};
    for (const char* n : later) {
        bool found = false;
        for (const auto& c : f.entries) found = found || c.crc == CalcStrCRC(n);
        if (!found) std::printf("not in train1.CIN: %s\n", n);
        CHECK(found);
    }
    // the objectives' texts (Lesson1::SetupObjectives): in the English text table
    CHECK(SetupLanguage(kLanguageEnglish));
    testSubtitles();
    const char* keys[] = {"script.training1_0.L1_OBJ_FaceWest", "script.training1_0.L1_OBJ_Short_FaceWest",
                          "script.training1_0.L1_OBJ_Short_FaceSouth", "script.training1_0.L1_OBJ_Short_ZoomSniper",
                          "script.training1_0.L1_OBJ_Short_WPCorner", "script.training1_0.L1_OBJ_Short_CornerIcon",
                          "script.generic.Lesson1_Overall", "script.generic.Lesson2_Overall"};
    for (const char* k : keys) {
        const bool ok = LocationStringExists(CalcStrCRC(k));
        if (!ok) std::printf("not in the English text: %s\n", k);
        CHECK(ok);
    }
    LocationCleanup();
    std::printf("script_tests --data: %zu cinematics, %u speech cues\n", f.entries.size(), speech.Count());
    return 0;
}

}  // namespace

// CObjectiveManager 0x158268..: the list rules, the exclusive activation, the flash time, the positions; the facing
// triggers' tests (CCameraDirectionTrigger 0x300b58, CFacingDirectionTrigger 0x3001d8 / GetStopFacing 0x24bbc0)
void testObjectives() {
    game::CObjectiveManager* om = game::CObjectiveManager::Get();
    om->Initialise();
    const scene::Vec3 a{1, 2, 3}, b{4, 5, 6};
    CHECK(om->AddObjective(1, &a, 11, 12));
    CHECK(!om->AddObjective(1, &b, 0, 0));  // the CRC is listed
    CHECK(om->AddObjectObjective(2, &b, 21, 22));
    CHECK(om->AddObjective(3, &b, 31, 32));
    CHECK(om->GetCount() == 3 && om->FindObjective(2) == 1 && om->FindObjective(9) == -1);
    CHECK(om->GetObjectiveDescription(0) == 11 && om->GetObjectiveShortDescription(1) == 22);
    CHECK(om->GetObjectiveDescription(3) == 0 && !om->IsActive(3));
    CHECK(om->GetObjectivePosition(0).z == 3.0f && om->GetObjectivePosition(1).x == 4.0f);
    CHECK(om->GetObjectivePosition(7).x == 0.0f);
    game::g_HUDFlash[3] = 0.0f;
    om->ActivateObjective(1, false);
    om->ActivateObjective(2, false);
    CHECK(om->IsActive(0) && om->IsActive(1) && !om->IsActive(2));
    CHECK(om->FlashTime() == 5.0f && game::g_HUDFlash[3] == 5.0f);
    om->Update(0.02f);
    CHECK(std::fabs(om->FlashTime() - 4.98f) < 1e-5f);
    const uint32_t active[] = {1};
    om->RestoreObjectives(active, 2.25f);
    CHECK(om->IsActive(0) && !om->IsActive(1));
    CHECK(om->FlashTime() == 2.25f && game::g_HUDFlash[3] == 2.25f);
    game::g_HUDFlash[3] = 0;
    om->RestoreObjectives(active, -0.25f);
    CHECK(om->IsActive(0) && om->FlashTime() == -0.25f && game::g_HUDFlash[3] == 0);
    om->ActivateObjective(3, true);  // exclusive: every entry before it off
    CHECK(!om->IsActive(0) && !om->IsActive(1) && om->IsActive(2));
    om->DeActivateObjective(3);
    CHECK(!om->IsActive(2));
    om->ActivateObjective(1, false);
    om->DeActivateAllObjectives();
    CHECK(!om->IsActive(0) && om->GetCount() == 3);
    for (uint32_t i = 3; i < 32; ++i) CHECK(om->AddObjective(100 + i, &a, 0, 0));
    CHECK(om->GetCount() == 32 && !om->AddObjective(999, &a, 0, 0));
    om->Initialise();
    CHECK(om->GetCount() == 0 && om->FlashTime() == 0.0f);

    // the camera trigger: the view's row 0 against the direction to the point, both normalised
    const scene::Vec3 eye{10, 5, 10}, west{-1e9f, 0, 0};
    CHECK(CameraFaces({-2, 0, 0}, eye, west, 0.97f));
    const float r = 10.0f * 3.14159265f / 180.0f, r2 = 20.0f * 3.14159265f / 180.0f;
    CHECK(CameraFaces({-std::cos(r), 0, std::sin(r)}, eye, west, 0.97f));     // 10 degrees off: cos 0.985
    CHECK(!CameraFaces({-std::cos(r2), 0, std::sin(r2)}, eye, west, 0.97f));  // 20 degrees off: cos 0.940
    CHECK(!CameraFaces({0, 0, 0}, eye, west, 0.0001f));                       // no view: 0
    // the facing trigger: no soldier, false; the stop facing is (sin, 0, cos) of the orientation
    CFacingDirectionTrigger none(nullptr, west, 1.0f);
    CHECK(!none.Update(0.0f));
    const scene::Vec3 f = GetStopFacing(nullptr);
    CHECK(f.x == 0.0f && f.z == 1.0f);
}

// CUICompass (MapOnCompass 0x1d13a8, AddtoSideLists 0x1d17b0, the distance text) and CHUDCompassBox (SetState
// 0x1fff90, SetPrimaryText 0x200368, CalcFrameArea 0x200438)
void testCompass() {
    using namespace fsw::game;
    HUDConfigSetupUsingDefaults();
    CUICompass c;
    c.width = 640.0f - 80.0f;  // Render: 2 x 320 less 80
    scene::Mat4 view;          // row 0 the view: +z (heading 0)
    view.m[0][0] = 0, view.m[0][2] = 1;
    float x = 560.0f, y = 0.0f;
    CHECK(c.MapOnCompass(view, 320.0f, 240.0f, {0, 0, 10}, &x, &y));  // straight ahead: the strip's centre, its dip
    CHECK(x == 320.0f && y == 57.0f);                                // y 32 + 25 x cos(0)
    // 20 degrees to the left of +z is towards +x (atan2(x, z) grows): angle -20, x = 320 - 20 x 560 / 80 = 180
    const float r = 20.0f * 3.14159265f / 180.0f;
    CHECK(c.MapOnCompass(view, 320.0f, 240.0f, {std::sin(r), 0, std::cos(r)}, &x, &y));
    CHECK(x == 180.0f && y == float(int(32.0f + 25.0f * std::cos(-20.0f * 3.14159265f / 80.0f))));
    x = 560.0f;
    CHECK(!c.MapOnCompass(view, 320.0f, 240.0f, {1, 0, 0}, &x, &y) && x == 0.0f);   // 90 left of the strip: x 0
    x = 560.0f;
    CHECK(!c.MapOnCompass(view, 320.0f, 240.0f, {-1, 0, 0}, &x, &y) && x == 560.0f);  // right of it: x kept
    // near the edge the icon is kept 64 inside: angle 39 -> 320 + 273 = 593 -> 576
    const float r39 = -39.0f * 3.14159265f / 180.0f;
    CHECK(c.MapOnCompass(view, 320.0f, 240.0f, {std::sin(r39), 0, std::cos(r39)}, &x, &y) && x == 576.0f);
    c.AddtoSideLists(0, 3);
    c.AddtoSideLists(0, 1);
    c.AddtoSideLists(0, 1);  // the type is listed
    CHECK(c.sides[0][0].used && c.sides[0][0].type == 1 && c.sides[0][1].used && c.sides[0][1].type == 3);
    CHECK(!c.sides[0][2].used && !c.sides[1][0].used);
    char16_t t[16];
    CompassDistanceText(7.25f, t, 16);
    CHECK(std::u16string(t) == u"007.2m" || std::u16string(t) == u"007.3m");
    CompassDistanceText(123.45f, t, 16);
    CHECK(std::u16string(t) == u"123.5m" || std::u16string(t) == u"123.4m");

    // RenderObjective 0x1d0a90 tests each camera against the same objective.
    // Bravo can see the strip icon at 20 degrees, but only gets the box
    // when looking within acos(0.99) of the marker.
    auto* objectives = CObjectiveManager::Get();
    objectives->Initialise();
    const scene::Vec3 target{0, 0, 10};
    objectives->AddObjective(1, &target, 2, 3);
    objectives->ActivateObjective(1, true);
    CSoldier body;
    CAISoldier actor;
    actor.human = &body;
    view.m[3][0] = view.m[3][1] = view.m[3][2] = 0;
    auto look = [&](float angle, bool centered) {
        auto* compass = CUICompass::Get();
        CHUDCmd::Get()->viewed = &actor;
        view.m[0][0] = std::sin(angle);
        view.m[0][2] = std::cos(angle);
        compass->Update(view, 320, 240);
        CHECK(!compass->icons.empty() && compass->icons.front().type == 1);
        CHECK(compass->shownDesc == (centered ? 3u : 0u));
        CHECK(HUDCompassBox().state == (centered ? 3 : 2));
        CHUDCmd::Get()->viewed = nullptr;
    };
    for (auto mode : {coop::Mode::Online, coop::Mode::Split}) {
        coop::Configure(mode);
        look(0, true);
        {
            coop::PlayerScope bravo(coop::Player::Two);
            look(r, false);
            look(0, true);
            look(-r, false);
        }
        CHECK(CUICompass::Get()->shownDesc == 3 && HUDCompassBox().state == 3);
        look(r, false);
    }
    coop::Configure(coop::Mode::Solo);
    objectives->Initialise();

    // the compass box: state 2 the small empty box around (320, 100), 3 the text's area plus (8, 4)
    CHUDCompassBox b;
    b.SetState(2);
    CHECK(b.state == 2 && b.frame.target[0] == 310.0f && b.frame.target[1] == 95.0f && b.frame.target[2] == 330.0f &&
          b.frame.target[3] == 105.0f);
    CHECK(std::fabs(b.frame.alphaTarget - 0.3f) < 1e-6f);
    const HUDAreaF fa = b.CalcFrameArea({300, 90, 340, 110});
    CHECK(fa.x0 == 292.0f && fa.y0 == 86.0f && fa.x1 == 348.0f && fa.y1 == 114.0f);
    b.SetState(2);  // the same state: nothing
    b.SetState(1);
    CHECK(b.frame.target[0] == 320.0f && b.frame.target[3] == 100.0f && b.frame.alphaTarget == 0.0f);
}

// the designators: FUN_00211310's projection (4:3 and widened), CHUDDesignatorAnim's fades, the team status
void testDesignators() {
    using namespace fsw::game;
    HUDConfigSetupUsingDefaults();
    DesignatorView v;  // rows: forward +z, up +y, side +x, at the origin
    v.world.m[0][0] = 0, v.world.m[0][1] = 0, v.world.m[0][2] = 1;
    v.world.m[1][0] = 0, v.world.m[1][1] = 1, v.world.m[1][2] = 0;
    v.world.m[2][0] = 1, v.world.m[2][1] = 0, v.world.m[2][2] = 0;
    v.world.m[3][0] = v.world.m[3][1] = v.world.m[3][2] = 0;
    float x = 0, y = 0;
    {
        CSoldier body;
        CAISoldier subject;
        subject.human = &body;
        CHUDDesignatorManager::Enemy mark{&subject};
        mark.team[1].coverage = 4;
        mark.team[1].visible = true;
        mark.fireStatus = 1;
        CHECK(mark.WorldIcon(1, true) == 0);
        subject.flags98 = 1ull << 20;
        CHECK(mark.WorldIcon(1, true) == 4 && mark.WorldIcon(1, false) == 0);
        subject.flags98 = 0;
        mark.fireStatus = 2;
        CHECK(mark.WorldIcon(1, true) == 3);
        subject.flags98 = 1ull << 24;
        CHECK(mark.WorldIcon(1, true) == 4);
        subject.flags98 = 0;
        mark.fireStatus = 3;
        CHECK(mark.WorldIcon(1, true) == 4);
        CWeapon fixed;
        fixed.stationary = true;
        body.weapons[0] = &fixed;
        CHECK(mark.WorldIcon(1, true) == 0);
        mark.deathRemaining = 1;
        CHECK(mark.WorldIcon(1, true) == 5 && mark.WorldIcon(2, true) == 2);
    }
    CHECK(EnemyIconAlpha(0, 0, 12) == 1);
    CHECK(EnemyIconAlpha(4, 0, 5) == 0.25f);
    CHECK(EnemyIconAlpha(9, 0, 15) == 0);
    CHECK(EnemyIconAlpha(0, 2.5f, 20) == 0.5f);
    CHECK(EnemyIconAlpha(0, 1.25f, 20) == 0.25f);
    {
        CTargetBoxInfo box{};
        box.dir = {0, 0, 1};
        box.cosine = 1;
        fsw::render::DisplayList lines;
        SubmitEnemyBracket({&lines}, v, box, {0, 0, 40}, true);
        CHECK(lines.vertices().empty());  // strict boundary
        box.cosine = 0.9f;
        for (bool zoom : {true, false}) {
            lines.clear();
            SubmitEnemyBracket({&lines}, v, box, {0, 0, 40}, zoom);
            CHECK(lines.vertices().size() == 12);
            if (lines.vertices().size() != 12) continue;
            const auto& verts = lines.vertices();
            const float width = zoom ? 25.0f : 6.25f;
            CHECK(verts[0].x == fsw::render::OrthoToFrame(320 - width, 0).x);
            CHECK(verts[1].x == fsw::render::OrthoToFrame(320 + width, 0).x);
            CHECK(verts[0].r == 160 && !verts[0].g && !verts[0].b);
            CHECK(verts[0].y < verts[3].y && verts[6].y > verts[9].y);
        }
        lines.clear();
        SubmitEnemyBracket({&lines}, v, box, {0, 0, 10}, true);
        CHECK(lines.vertices().size() == 12 && lines.vertices()[0].x == fsw::render::OrthoToFrame(270, 0).x);
    }
    {
        auto unit = v;
        unit.projUp = unit.projSide = 1;
        CHECK(ProjectEnemyIcon(unit, {0, -1, 0.05f}, 32, x, y) && x == 320 && y == 240);
        CHECK(!ProjectEnemyIcon(unit, {0, -1, -1}, 32, x, y));
        CHECK(ProjectEnemyIcon(unit, {1.05f, -1, 1}, 32, x, y) && x == 656);
        CHECK(ProjectEnemyIcon(unit, {-1.05f, -1, 1}, 32, x, y) && x == -16);
        CHECK(!ProjectEnemyIcon(unit, {1.11f, -1, 1}, 32, x, y));
        CHECK(ProjectEnemyIcon(unit, {0, -2.1f, 1}, 32, x, y) && y > 480);
        CHECK(!ProjectEnemyIcon(unit, {0, -2.15f, 1}, 32, x, y));
        unit.hExtend = 1.5f;
        CHECK(ProjectEnemyIcon(unit, {1.55f, -1, 1}, 32, x, y));
    }
    CHECK(ProjectHUDIcon(v, {0, 0, 10}, x, y) && x == 320 && y == 240);
    CHECK(!ProjectHUDIcon(v, {0, 0, 0.09f}, x, y));
    CHECK(!ProjectHUDIcon(v, {10, 0, 10}, x, y));
    v.hExtend = 2.6666667f;
    CHECK(ProjectHUDIcon(v, {10, 0, 10}, x, y) && x > 640);
    v.hExtend = 1;
    CHECK(DesignatorProject(v, {0, 0, 10}, &x, &y) == 4 && x == 320.0f && y == 240.0f);
    CHECK(DesignatorProject(v, {100, 0, 10}, &x, &y) == 1 && std::fabs(x - 576.0f) < 1e-3f && y == 240.0f);
    CHECK(DesignatorProject(v, {-100, 0, 10}, &x, &y) == 3 && std::fabs(x - 64.0f) < 1e-3f);
    CHECK(DesignatorProject(v, {0, 100, 10}, &x, &y) == 0 && std::fabs(y - 48.0f) < 1e-3f);
    CHECK(DesignatorProject(v, {0, -100, 10}, &x, &y) == 2 && std::fabs(y - 432.0f) < 1e-3f);
    // both out: the vertical clamp first scales both, then the horizontal one: (2, 2) at depth 1 -> up 3.18 -> 0.8,
    // side 2.38 x 0.8 / 3.18 = 0.6 (inside): the top
    CHECK(DesignatorProject(v, {2, 2, 1}, &x, &y) == 0);
    // behind the camera: the depth's floor 0.1
    CHECK(DesignatorProject(v, {0.01f, 0, -10}, &x, &y) == 4 && std::fabs(x - (320.0f + 320.0f * 0.1191754f)) < 0.01f);
    // widened (32:9): a point on screen in 4:3 lands where it did; the edge is the wide output's (0.8 x 2.667)
    float x43 = 0;
    DesignatorProject(v, {5, 0, 10}, &x43, &y);
    v.hExtend = 2.6666667f;
    CHECK(DesignatorProject(v, {5, 0, 10}, &x, &y) == 4 && std::fabs(x - x43) < 1e-3f);
    CHECK(DesignatorProject(v, {100, 0, 10}, &x, &y) == 1 && std::fabs(x - 320.0f * (1.0f + 0.8f * 2.6666667f)) < 1e-2f);
    v.hExtend = 1.0f;

    // the anim: shown again -> a 5 s fade from 1, 0.01 per update; kShown keeps it at 1
    CHUDDesignator d;
    d.SetFlag(CHUDDesignator::kHidden, true);
    d.Update(0.02f);
    CHECK(d.Alpha() == 0);
    d.ClearFlag(CHUDDesignator::kHidden);
    CHECK(d.fadeTime == 5.0f && d.fadeAlpha == 1.0f);
    d.Update(0.02f);
    CHECK(std::fabs(d.fadeAlpha - 0.99f) < 1e-5f && d.Alpha() == uint8_t(int(0.99f * 255.5f)));
    for (int i = 0; i < 100; ++i) d.Update(0.02f);
    CHECK(d.Alpha() == 0 && 0.0f < d.fadeTime);
    d.SetFlag(CHUDDesignator::kShown, true);
    d.Update(0.02f);
    CHECK(d.Alpha() == 255);
    // the blink: the alpha follows the phase at 4 per second
    CHUDDesignator b;
    b.SetFlag(CHUDDesignator::kBlink, true);
    b.SetFlag(CHUDDesignator::kBlinkOn, true);
    b.blinkTime = 0.15f;
    b.Update(0.1f);
    CHECK(std::fabs(b.blinkAlpha - 0.4f) < 1e-5f && b.Alpha() == uint8_t(int(b.blinkAlpha * 255.5f)));
    b.Update(0.1f);  // the phase ends: off, its time 0.25 again, the alpha going back down
    CHECK(!b.IsFlag(CHUDDesignator::kBlinkOn) && b.blinkTime == 0.25f && std::fabs(b.blinkAlpha) < 1e-5f);

    // teams: the current team's designator hidden, the other one named and with its arrow, at its leader
    CAIManager* ai = CAIManager::Get();
    ai->Reset();
    CAISoldier* a = ai->NewSoldier(1, nullptr, 4, 0);
    CAISoldier* a2 = ai->NewSoldier(2, nullptr, 0, 0);
    CAISoldier* bl = ai->NewSoldier(3, nullptr, 4, 0);
    CAISoldier* enemy = ai->NewSoldier(4, nullptr, 0, 1);
    ai->AddUSSoldier(a, kTeam0);
    ai->AddUSSoldier(a2, kTeam0);
    ai->AddUSSoldier(bl, kTeam1);
    ai->AddSoldier(enemy, 0);
    const std::vector<CAISoldier*> list = ai->GetHumanTargetList();
    CHECK(list.size() == 4 && list.back() == enemy);
    {
        CHuman body;
        enemy->body = &body;
        a->coneOn = bl->coneOn = true;
        a->coneCos = bl->coneCos = 1;
        a->coneDir = {1, 0, 0};
        bl->coneDir = {-1, 0, 0};
        coop::Configure(coop::Mode::Split);
        int teams[2]{};
        coop::ForEachView([&] {
            teams[coop::Index()] = CHUDCmd::Get()->currTeam;
            CHUDCmd::Get()->currTeam = 0;
        });
        body.curPos = {1, 0, 0};
        body.lodPos = {-1, 0, 0};
        enemy->UpdateHUDSector();
        body.curPos.x = -1;
        CHECK(enemy->hudInSector[0] && !enemy->hudInSector[1]);
        enemy->UpdateHUDSector();
        CHECK(!enemy->hudInSector[0] && enemy->hudInSector[1]);
        body.curPos.x = 0;
        enemy->UpdateHUDSector();
        CHECK(!enemy->hudInSector[0] && !enemy->hudInSector[1]);
        coop::ForEachView([&] { CHUDCmd::Get()->currTeam = teams[coop::Index()]; });
        coop::Configure(coop::Mode::Solo);
        a->coneOn = bl->coneOn = false;
        enemy->body = nullptr;
    }
    CHUDDesignatorManager* m = CHUDDesignatorManager::Get();
    m->Reset();
    m->Setup();
    CHECK(m->Count() == 3 + 2);  // the US soldiers, teams 1 and 2
    m->uiTeam = 1;
    for (int t = 0; t < 3; ++t) {
        m->PerFrameUpdate(v);
        m->Update(0.02f);
    }
    m->PerFrameUpdate(v);
    const CHUDDesignator& alpha = m->At(3);
    const CHUDDesignator& bravo = m->At(4);
    const HUDDesignatorLook& k = HUDConfig().designators;
    CHECK(alpha.team && alpha.Alpha() == 0 && alpha.IsFlag(CHUDDesignator::kHidden));
    CHECK(bravo.team && bravo.Alpha() == 255 && bravo.text == k.teamNames[1] && bravo.soldier == bl &&
          (bravo.arrowColour >> 24) == 255);
    // the leader at the origin + 0.5 up, the camera there too: straight ahead at the depth floor, 0.5 up -> the top
    CHECK(bravo.dir == 0);
    for (int difficulty : {0, 1, 2, 0}) {
        CRulesManager::SetLoadedDifficulty(difficulty);
        fsw::render::DisplayList markers;
        m->Submit({&markers});
        CHECK(markers.vertices().empty() == (difficulty == 2));
    }
    CRulesManager::SetLoadedDifficulty(-1);
    m->IncomingFire(2);
    CHECK(bravo.incoming && bravo.incomingColour == HUDConfig().Colour(kHccIncomingFire));
    m->Update(0.3f);
    CHECK(!bravo.incoming);
    // MBulletDetected (CHUDCmd::HandleMsg 0x1f4e38): a soldier of the viewed team turns the info line red and lights
    // the side marker of a shooter off screen (0x200f88); another US team's designator flashes; an OPFOR soldier: none
    {
        const int savedTeam = CHUDCmd::Get()->currTeam;
        CHUDCmd::Get()->currTeam = 1;
        CHUDIncomingFireIndMgr* fire = CHUDIncomingFireIndMgr::Get();
        fire->Reset();
        HUDInfoText().flashTime = 0;
        CHUDCmd::Get()->HandleBulletDetected(*a, {0, 0, 10});  // in view
        CHECK(fire->alpha[0] == 0 && fire->alpha[1] == 0 && !bravo.incoming);
        CHECK(HUDInfoText().flashTime == HUDConfig().Float(kHcfIncomingFireTime) &&
              HUDInfoText().flashColour == HUDConfig().Colour(kHccIncomingFire));
        CHUDCmd::Get()->HandleBulletDetected(*a2, {100, 0, 10});  // off to the right
        CHECK(fire->alpha[0] == 0 && fire->alpha[1] == 1);
        CHUDCmd::Get()->HandleBulletDetected(*a, {-1, 0, -10});  // behind, left
        CHECK(fire->alpha[0] == 1);
        fire->Update(0.375f);  // 1 / 0.75 per second
        CHECK(std::fabs(fire->alpha[0] - 0.5f) < 1e-5f);
        fsw::render::DisplayList marks;
        fire->Submit({&marks});
        CHECK(marks.vertices().size() == 6);
        fire->Update(1);
        CHECK(fire->alpha[0] == 0 && fire->alpha[1] == 0);
        marks.clear();
        fire->Submit({&marks});
        CHECK(marks.vertices().empty());
        CHUDCmd::Get()->HandleBulletDetected(*bl, {100, 0, 10});
        CHECK(bravo.incoming && fire->alpha[1] == 0);
        m->Update(0.3f);
        HUDInfoText().flashTime = 0;
        CHUDCmd::Get()->HandleBulletDetected(*enemy, {100, 0, 10});
        CHECK(!bravo.incoming && HUDInfoText().flashTime == 0 && fire->alpha[1] == 0);
        CHUDCmd::Get()->currTeam = savedTeam;
    }
    // the soldiers: no human (bodyState 0), on screen only when in front; the role names (no weapons: 4, TL)
    CHECK(m->At(0).text == 0 || m->At(0).text == k.roleNames[3]);
    m->Reset();
    ai->Reset();
}

// CHUDGPS (0x216f80 View, 0x2170b8 SetWorldViewDims, 0x217168 HandleAxes): the view clamps into the map area, at most
// 0.9 of it; L1 zooms to 94.29 x 64.29 with the 0.55 / 0.45 hysteresis; the page buttons of CHUDGPSState
void testGPS() {
    using namespace fsw::game;
    CHUDGPS g;
    // 0x217328 / 0x219e38: a level without map locators still has a usable view.
    CHECK(g.areaMin[0] == -1000 && g.areaMin[1] == -1000 && g.areaMax[0] == 1000 && g.areaMax[1] == 1000);
    g.SetWorldViewDims(251.43f, 171.43f);
    CHECK(g.dims[0] == 251.43f && g.dims[1] == 171.43f);
    CHUDGPSPanels panels{};
    g.flags = 1;
    g.dims[0] = 94.29f;
    CHECK(!g.Setup(panels) && g.dims[0] == 94.29f);
    g.areaMin[0] = -100, g.areaMin[1] = -50, g.areaMax[0] = 300, g.areaMax[1] = 250;
    g.SetWorldViewDims(HUDConfig().gps.view[0], HUDConfig().gps.view[1]);
    CHECK(std::fabs(g.dims[0] - 251.43f) < 1e-3f && std::fabs(g.dims[1] - 171.43f) < 1e-3f);
    g.View({-1000, 0, 1000});
    CHECK(std::fabs(g.centre[0] - (-100 + 251.43f * 0.5001f)) < 1e-2f);
    CHECK(std::fabs(g.centre[1] - (250 - 171.43f * 0.5001f)) < 1e-2f);
    g.SetWorldViewDims(1000, 1000);  // at most 0.9 of the area (the HUD table's +0x14c)
    CHECK(std::fabs(g.dims[0] - 360.0f) < 1e-3f && std::fabs(g.dims[1] - 270.0f) < 1e-3f);
    CHUDCmd* h = CHUDCmd::Get();
    g.HandleAxes(*h, 4, 0.6f, 0, 0.02f);
    CHECK(g.zoomed && std::fabs(g.dims[0] - 94.29f) < 1e-3f);
    g.HandleAxes(*h, 4, 0.5f, 0, 0.02f);
    CHECK(g.zoomed);
    g.HandleAxes(*h, 4, 0.4f, 0, 0.02f);
    CHECK(!g.zoomed && std::fabs(g.dims[0] - 251.43f) < 1e-3f);
    // the right stick past DeadzoneHelper (0.75 -> 0.5): 3 view widths per second
    g.View({100, 0, 100});
    g.HandleAxes(*h, 2, 0.75f, 0, 0.1f);
    CHECK(std::fabs(g.centre[0] - (100.0f + 3.0f * 251.43f * 0.5f * 0.1f)) < 1e-2f && g.centre[1] == 100.0f);
    // a finger on a headset's map takes the spot under it along, only while the map is shown
    g.View({100, 0, 100});
    g.Drag({fsw::xr::Receiver::wide, fsw::xr::Receiver::high, 0});
    CHECK(std::fabs(g.centre[0] - std::max(100.0f - 251.43f * 0.5f, -100 + 251.43f * 0.5001f)) < 1e-2f &&
          std::fabs(g.centre[1] - std::min(100.0f + 171.43f * 0.5f, 250 - 171.43f * 0.5001f)) < 1e-2f);
    g.View({100, 0, 100});
    g.page = 1;
    g.Drag({.05f, 0, 0});
    CHECK(g.centre[0] == 100.0f);
    g.page = 0;
    CHECK(CHUDGPSManager::Index(1) == 0 && CHUDGPSManager::Index(2) == 1 && CHUDGPSManager::Index(3) == 2);
    CHECK(CHUDGPSState::s_Instance.GetSuperstate() == 4);
    // CalcMat / CalcTextMat: rows normalised and scaled, the translation kept
    fsw::scene::Mat4 m;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) m.m[i][j] = 0;
    m.m[0][0] = 2, m.m[1][1] = 3, m.m[2][2] = 4, m.m[3][0] = 5, m.m[3][1] = 6, m.m[3][2] = 7, m.m[3][3] = 1;
    const fsw::scene::Mat4 a = CHUDGPS::CalcMat(m, 0.5f, 0.25f), t = CHUDGPS::CalcTextMat(m, 0.5f, 0.25f);
    CHECK(a.m[0][0] == 0.5f && a.m[1][1] == 1.0f && a.m[2][2] == 0.25f && a.m[3][0] == 5 && a.m[3][2] == 7);
    CHECK(t.m[0][1] == 1.0f && t.m[1][2] == -0.5f && t.m[2][0] == 0.25f && t.m[3][1] == 6);
    // the view transform: the shown part onto -1..1, the area onto the texture's 0..1
    g.areaMin[0] = 0, g.areaMin[1] = 0, g.areaMax[0] = 200, g.areaMax[1] = 100;
    g.viewArea[0] = 50, g.viewArea[1] = 25, g.viewArea[2] = 150, g.viewArea[3] = 75;
    g.CalcTransforms();
    CHECK(g.viewT[0] == 0.02f && g.viewT[1] == 0.04f && g.viewT[2] == -2.0f && g.viewT[3] == -2.0f);
    CHECK(g.uvT[0] == 0.005f && g.uvT[1] == 0.01f && g.uvT[2] == 0.0f);
    CHECK(g.IsVisible({100, 0, 50}) && !g.IsVisible({0, 0, 50}));
}

void testActorActions() {
    using namespace fsw::game;
    CAISoldier actor;
    CAISoldier otherActor;
    CIdleTrigger idle(&actor);
    CHECK(!idle.Update(0));
    CSoldier body;
    actor.human = &body;
    body.queue.emplace_front().mode = HumanAnim::MOVE;
    CHECK(!idle.Update(0));
    body.queue.front().mode = HumanAnim::IDLE;
    CHECK(idle.Update(0));
    actor.human = nullptr;
    CBusyTrigger busy(&actor);
    CBusyTrigger missing(nullptr);
    CHECK(!busy.Update(0.0f) && !missing.Update(0.0f));

    CAIAction background;
    CHECK(background.Setup({&actor, nullptr}, 0, 0));
    background.flags |= CAIAction::kBackground | CAIAction::kPreserveOnCancel;
    CHECK(!busy.Update(0.0f));

    CAIAction other;
    CHECK(other.Setup({&otherActor, nullptr}, 0, 0));
    auto& orators = *CAIOratorManager::Get();
    orators.Reset();
    auto* orator = orators.For(&actor);
    orator->priority = 1.0f;
    orator->timeLeft = 1.0f;
    orator->AddOration("test_cue", 2.0f);
    {
        CAICompoundAction action;
        CHECK(action.Setup({&actor, nullptr}, 0, 0));
        auto child = std::make_unique<CAIAction>();
        CHECK(child->Setup({&actor, nullptr}, 0, 0));
        action.AddSubAction(std::move(child));
        actor.gestures.push_back(1);
        actor.gestureState = CAISoldier::GestureState::Queued;
        action.flags |= CAIAction::kAtomic;
        CHECK(busy.Update(0.0f));
        CHECK(!actor.KillActions());
        CHECK(!action.Finished() && !action.subs.empty() && !actor.gestures.empty());
        CHECK(!orator->queue.empty());

        action.flags &= ~CAIAction::kAtomic;
        CHECK(actor.KillActions());
        CHECK(action.Finished() && action.subs.empty());
        CHECK(!background.Finished() && !other.Finished());
        CHECK(actor.gestures.empty() && actor.gestureState == CAISoldier::GestureState::Idle);
        CHECK(orator->queue.empty());
        CHECK(busy.Update(0.0f));  // The owner still holds the finished action.
    }
    CHECK(!busy.Update(0.0f));
    orators.Reset();
}

void testMoveActionDoneTrigger() {
    using namespace fsw::game;
    auto& scripts = *CScriptManager::Get();
    auto& ai = *CAIManager::Get();
    scripts.Reset();
    ai.Reset();
    CAITeam team;
    team.crc = CalcStrCRC("test_team");
    CAITeam other;
    other.crc = CalcStrCRC("other_team");

    const auto goal = scene::Vec3{1, 2, 3};
    const auto direction = scene::Vec3{0, 0, 2};
    const auto arrived = CreateTrigger<CAIMoveActionDoneTrigger>(team.crc, 2, goal, 0.5f, direction, 0.9f);
    const auto any = CreateTrigger<CAIMoveActionDoneTrigger>(0u, 2);
    const auto wrongFormation = CreateTrigger<CAIMoveActionDoneTrigger>(team.crc, 1);
    const auto wrongFacing = CreateTrigger<CAIMoveActionDoneTrigger>(team.crc, 2, goal, 0.5f,
                                                                     scene::Vec3{0, 0, -1}, 0.9f);
    const auto sufficient = CreateTrigger<CAIMoveActionDoneTrigger>(team.crc, 2, goal, 0.5f, direction, 0.9f, true);
    const auto wildcard = CreateTrigger<CAIMoveActionDoneTrigger>(team.crc, 0, goal, 0.5f, direction, 0.9f, true);
    const auto negative = CreateTrigger<CAIMoveActionDoneTrigger>(team.crc, 2, goal, -0.5f);
    for (const auto* trigger : {&sufficient, &wildcard, &negative}) trigger->e->AddUpdateRef();
    const auto unused = CreateTrigger<CAIMoveActionDoneTrigger>(team.crc);
    for (const auto* trigger : {&arrived, &any, &wrongFormation, &wrongFacing}) trigger->e->AddUpdateRef();
    int completions = 0;
    scripts.CreateScriptAction(nullptr, 0, [&] {
        ++completions;
        return 0;
    }, arrived);
    const auto queueReadyToFinish = [&ai](CAITeam& mover, scene::Vec3 position) {
        auto action = std::make_unique<CAITeamMoveFormationAction>();
        // The finished soldier paths have already been removed from the compound action.
        CHECK(action->CAISequenceAction::Setup({nullptr, &mover}, 0, 0));
        action->team = &mover;
        action->flags = CAIAction::kLateSetupDone;
        action->step = 1;
        action->formation.type = 2;
        action->pos = position;
        action->facing = {0, 0, 1};
        ++mover.moveActionDepth;
        ai.AddAction(std::move(action), true);
    };
    scripts.Update(0.02f);
    CHECK(!arrived.e->Evaluate() && !any.e->Evaluate());
    // A bound shares the native class but does not post MAIMoveActionDone.
    CAITeamMoveFormationAction bound;
    CHECK(bound.CAISequenceAction::Setup({nullptr, &team}, 0, 0));
    bound.team = &team;
    bound.bound = true;
    bound.formation.type = 2;
    bound.pos = goal;
    bound.facing = {0, 0, 1};
    team.SetMoveActionDepth(1);
    bound.Finish(true);
    scripts.Update(0.02f);
    CHECK(!arrived.e->Evaluate() && !any.e->Evaluate() && completions == 0);
    queueReadyToFinish(other, goal);
    ai.Update(0.02f);
    scripts.Update(0.02f);
    CHECK(!arrived.e->Evaluate() && any.e->Evaluate() && completions == 0);
    queueReadyToFinish(team, {1.6f, 2, 3});
    ai.Update(0.02f);
    scripts.Update(0.02f);
    CHECK(!arrived.e->Evaluate());
    CHECK(sufficient.e->Evaluate() && !wildcard.e->Evaluate() && !negative.e->Evaluate());
    queueReadyToFinish(team, {1.5f, 12, 3});
    ai.Update(0.02f);
    CHECK(!arrived.e->Evaluate());
    scripts.Update(0.02f);
    CHECK(arrived.e->Evaluate() && completions == 1);
    CHECK(wildcard.e->Evaluate() && negative.e->Evaluate());
    CHECK(!wrongFormation.e->Evaluate() && !wrongFacing.e->Evaluate());
    unused.e->AddUpdateRef();
    CHECK(!unused.e->Evaluate());
    CHECK(ai.KillTeamActions(&other));
    scripts.Update(0.02f);
    CHECK(arrived.e->Evaluate());
    queueReadyToFinish(team, goal);
    CHECK(ai.KillTeamActions(&team));
    scripts.Update(0.02f);
    CHECK(!arrived.e->Evaluate() && !unused.e->Evaluate() && team.moveActionDepth == 0);
    ai.Reset();
    scripts.Reset();
}

void testTakeCoverButton() {
    using namespace fsw::game;
    auto& ai = *CAIManager::Get();
    auto& hud = *CHUDCmd::Get();
    auto& voice = *CAIVOManager::Get();
    auto& orators = *CAIOratorManager::Get();
    ai.Reset();
    hud.Reset();
    orators.Reset();
    CHECK(voice.Load("MACROEVENT,SIZE,DECAY,DELAY,PRIORITY,PROB,FLAGS\n"
                     "Command_TakeCover,1,0,0,1,100,16,\n"
                     "SUBSCRIBER,MACROEVENT,ANIMATION,CUE,PRI MOD,PROB MOD,FLAGS,CINEMATIC,MAXDIST,PREDELAY,CHAIN\n"
                     "*TeamLeader,Command_TakeCover,none,TakeCover,0,0,5,none,0,0,\n"));
    CSoldier leaderBody, memberBody;
    auto* leader = ai.NewSoldier(CalcStrCRC("CoverLeader"), &leaderBody, 4, 0);
    auto* member = ai.NewSoldier(CalcStrCRC("CoverMember"), &memberBody, 1, 0);
    ai.AddUSSoldier(leader, kTeam0);
    ai.AddUSSoldier(member, kTeam0);
    hud.EarlySetup();
    hud.flags |= 1;
    hud.currTeam = 1;
    hud.viewed = member;
    const MButtonMsg held{0, 0x141, 1};
    hud.teamFlags[1] = 4;
    hud.OnButtonRepeat(held);
    CHECK(ai.Actions().empty());
    hud.teamFlags[1] = 1;
    hud.OnButtonRepeat(held);
    hud.OnButtonUp(held);
    CHECK(ai.Actions().size() == 1 && hud.teamFlags[1] == 2 && hud.cancelTimer == 0);
    voice.ProcessMessages();
    auto* speaker = orators.Find(leader);
    CHECK(speaker && speaker->lastCue == "Speech::vo_coverleader_takecover_normal");
    orators.Reset();
    voice.Reset();
    hud.Reset();
    ai.Reset();
}

void testCancelMoveSignal() {
    using namespace fsw::game;
    auto& voice = *CAIVOManager::Get();
    auto& ai = *CAIManager::Get();
    auto& orators = *CAIOratorManager::Get();
    ai.Reset();
    orators.Reset();
    CHECK(voice.Load("MACROEVENT,SIZE,DECAY,DELAY,PRIORITY,PROB,FLAGS\n"
                     "Command_CancelMove,1,0,0,2,100,0,\n"
                     "SUBSCRIBER,MACROEVENT,ANIMATION,CUE,PRI MOD,PROB MOD,FLAGS,CINEMATIC,MAXDIST,PREDELAY,CHAIN\n"
                     "*TeamLeader,Command_CancelMove,hold,CancelMove,0,0,5,none,0,0,\n"));
    scene::Animation hold;
    auto tables = std::make_unique<SoldierTables>();
    tables->holdTriggers[1] = {&hold, 0};
    CSoldier leaderBody, memberBody;
    auto* leader = ai.NewSoldier(CalcStrCRC("TestLeader"), &leaderBody, 4, 0);
    auto* member = ai.NewSoldier(CalcStrCRC("TestMember"), &memberBody, 1, 0);
    ai.AddUSSoldier(leader, kTeam0);
    ai.AddUSSoldier(member, kTeam0);
    leaderBody.tables = tables.get();
    leaderBody.queue.emplace_front().mode = HumanAnim::MOVE;
    leaderBody.moveReq = 1;
    auto finish = [&](unsigned flags, bool complete) {
        CAITeamMoveFormationAction move;
        move.flags = 1;
        move.mflags = flags;
        move.team = leader->team;
        move.team->moveActionDepth = 1;
        move.Finish(complete);
    };
    finish(0, true);
    finish(8, false);
    finish(16, false);
    CHECK(!leaderBody.shootAnim && !orators.Find(leader));
    finish(0, false);
    auto* speaker = orators.Find(leader);
    CHECK(speaker && speaker->lastCue == "Speech::vo_testleader_cancelmove_normal");
    CHECK(leaderBody.shootAnim == &hold && !memberBody.shootAnim);
    orators.Reset();
    voice.Reset();
    ai.Reset();
}

void testHaltOrder() {
    using namespace fsw::game;
    auto& ai = *CAIManager::Get();
    auto& hud = *CHUDCmd::Get();
    auto& scripts = *CScriptManager::Get();
    ai.Reset();
    hud.Reset();
    scripts.Reset();
    CSoldier firstBody, secondBody;
    auto* first = ai.NewSoldier(CalcStrCRC("halt_first"), &firstBody, 4, 0);
    auto* second = ai.NewSoldier(CalcStrCRC("halt_second"), &secondBody, 4, 0);
    ai.AddUSSoldier(first, kTeam0);
    ai.AddUSSoldier(second, kTeam1);
    hud.EarlySetup();
    hud.flags |= 1;
    hud.currTeam = 1;
    hud.viewed = first;
    const MButtonMsg circle{0, 0x141, 0};
    hud.OnButtonUp(circle);
    CHECK(ai.Actions().empty() && hud.cancelTimer == 0.0f);

    auto move = std::make_unique<CAITeamMoveFormationAction>();
    auto* selectedMove = move.get();
    move->team = first->team;
    CHECK(move->CAIAction::Setup({nullptr, first->team}, 0, 0));
    move->flags = CAIAction::kAtomic | CAIAction::kSuspended;
    first->team->moveActionDepth = 1;
    ai.AddAction(std::move(move), true);
    auto otherOrder = std::make_unique<CAIAction>();
    auto* unselectedOrder = otherOrder.get();
    otherOrder->Setup({nullptr, second->team}, 0, 0);
    ai.AddAction(std::move(otherOrder), true);

    hud.teamFlags[1] = 1;
    hud.UpdateTeamsInfo(0.02f);
    hud.OnButtonUp(circle);
    CHECK(ai.Actions().size() == 2 && !selectedMove->Finished());
    CHECK((hud.teamFlags[1] & 7u) == 7u && hud.cancelTimer == 0.0f);

    selectedMove->flags &= ~CAIAction::kAtomic;
    hud.UpdateTeamsInfo(0.02f);
    firstBody.bodyState = 4;
    hud.OnButtonUp(circle);
    CHECK(ai.Actions().size() == 2 && hud.cancelTimer == 0.0f);
    firstBody.bodyState = 0;
    hud.OnButtonUp(circle);
    CHECK(ai.Actions().size() == 3 && !selectedMove->Finished());
    CHECK((hud.teamFlags[1] & 7u) == 2u && hud.cancelTimer == 2.0f);
    CHECK(!hud.RequestGPSMode());
    const float syncTime = CRulesManager::Get()->syncTime;
    CRulesManager::Get()->syncTime = 1.0f;
    firstBody.SetIdlePosture(5);
    auto& orators = *CAIOratorManager::Get();
    orators.Reset();
    CAIOrator* speaker = orators.For(first);
    speaker->timeLeft = 0.5f;
    ai.Update(0.02f);
    CHECK(first->team->moveActionDepth == 1 && !selectedMove->Finished());
    speaker->timeLeft = 0.0f;
    ai.Update(0.02f);
    CHECK(first->team->moveActionDepth == 0 && ai.Actions().size() == 2);
    CHECK(!ai.Actions().front()->Finished() && !unselectedOrder->Finished());
    CHECK(firstBody.GetIdlePosture() == 3);
    hud.Update(0.02f);
    CHECK(std::fabs(hud.cancelTimer - 1.98f) < 0.00001f);
    ai.Update(1.0f);
    auto* halt = dynamic_cast<CAITeamHaltAction*>(ai.Actions().front().get());
    CHECK(halt && !halt->Finished() && halt->subs.empty());
    firstBody.queue.emplace_front();
    firstBody.queue.front().mode = HumanAnim::IDLE;
    ai.Update(0.02f);
    CHECK(halt && halt->subs.size() == 1 && !unselectedOrder->Finished());
    if (halt && !halt->subs.empty()) {
        auto* regroup = dynamic_cast<CAITeamMoveFormationAction*>(halt->subs.front().get());
        CHECK(regroup && regroup->formation.type == 4 && regroup->movePosture == 1);
        halt->Finish(false);
    }
    CRulesManager::Get()->syncTime = syncTime;

    // A previous individual action must not take the leader out of the GPS.
    auto reaction = std::make_unique<CAIAction>();
    auto* pending = reaction.get();
    reaction->Setup({first, nullptr}, 0, 0);
    ai.AddAction(std::move(reaction), true);
    hud.gpsSoldier = first;
    hud.SendSoldierGPSOrder(true);
    CHECK(pending->Finished() && firstBody.GetIdlePosture() == IDLE_KNL_GPS);
    hud.SendSoldierGPSOrder(false);
    CHECK(firstBody.GetIdlePosture() == IDLE_KNL);
    orators.Reset();
    hud.Reset();
    ai.Reset();
    scripts.Reset();
}

void testCinemaTeamVariant(bool active, bool event) {
    game::CAITeam team;
    for (auto crc : {game::kTeam0, 0x95c5b3bfu, 0x9104ae08u}) {
        team.crc = crc;
        CHECK(team.IsAlpha());
    }
    for (auto crc : {game::kTeam1, 0x9c4788d1u, 0x98869566u}) {
        team.crc = crc;
        CHECK(!team.IsAlpha());
    }
    // Only the secondary clip is cached. Completion must wait for it.
    auto* ai = game::CAIManager::Get();
    auto* cinema = game::CCinematicManager::Get();
    auto* scripts = CScriptManager::Get();
    scripts->Reset();
    cinema->Reset();
    ai->Reset();
    game::CSoldier leader;
    auto* actor = ai->NewSoldier(CalcStrID("BravoLeader"), &leader, 4, 0);
    ai->AddUSSoldier(actor, game::kTeam1);
    const std::string csv = "Exchange,PAUSE,,,,\n,TR_Last,TRUE,,,\n";
    std::vector<uint8_t> cin;
    Put32(cin, 0, 1);
    Put32(cin, 4, 44);
    Put32(cin, 8, 1);
    Put32(cin, 12, 456);
    Put32(cin, 16, 48);
    Put32(cin, 20, uint32_t(csv.size()));
    Put32(cin, 44, 0);
    cin.insert(cin.end(), csv.begin(), csv.end());
    // Reset preserves both caches. Give the other table a distinct clip.
    CHECK(cinema->CacheCinData(event, cin.data(), cin.size()));
    Put32(cin, 12, 789);
    CHECK(cinema->CacheCinData(!event, cin.data(), cin.size()));
    game::LevelData level;
    auto& desc = level.triggeredCinemas.emplace_back();
    desc.name = CalcStrCRC("Exchange");
    desc.active = active;
    desc.cursor = false;
    desc.root = game::kTeam1;
    desc.cinematic = 123;
    desc.bravoCinematic = 456;
    desc.event = event;
    desc.reset = !event;
    desc.end = CalcStrCRC("ExchangeOver");
    desc.reactivate = true;
    const auto ready = CalcStrCRC("ExchangeReady");
    desc.triggers.push_back({ready});
    scripts->AddManualTrigger({ready, true});
    scripts->AddManualTrigger({desc.end, false});
    scripts->BindCursorTriggers(level);
    scripts->Activate();
    auto advance = [&] {
        for (int i = 0; i < 6; ++i) {
            cinema->Update(.02f);
            scripts->Update(.02f);
        }
    };
    if (!active) {
        advance();
        CHECK(!cinema->IsPaused(456) && !scripts->FindLevelTrigger(desc.end)->Evaluate());
        auto* script = scripts->GetScript(desc.name);
        CHECK(script && !script->active);
        if (script) script->SetActive(true);
    }
    advance();
    CHECK(cinema->IsPaused(456) && !scripts->FindLevelTrigger(desc.end)->Evaluate());
    cinema->Continue();
    advance();
    CHECK(scripts->FindLevelTrigger(desc.end)->Evaluate());
    advance();
    CHECK(!cinema->IsPaused(456) && !scripts->completedBehaviors.contains(desc.name));
    scripts->SetManualTrigger(false, ready);
    advance();
    CHECK(!cinema->IsPaused(456));
    scripts->SetManualTrigger(true, ready);
    advance();
    CHECK(cinema->IsPaused(456));
    cinema->Reset();
    scripts->Reset();
    ai->Reset();
}

void testCheckpointActions() {
    auto& sm = *CScriptManager::Get();
    int once = 0, delayed = 0, timed = 0, registered = 0;
    auto setup = [&](bool ready) {
        sm.Reset();
        const auto gate = CreateManualTrigger(ready, true, 11);
        sm.CreateScriptAction(nullptr, 1, [&] { ++once; return 0; }, gate);
        sm.CreateScriptAction(nullptr, 1, [&] { ++delayed; return 0; }, gate, .25f);
        sm.CreateScriptAction(nullptr, 2, [&] { ++timed; return 0; },
                              gate && CreateTrigger<CTimerTrigger>(.25f, false, true, false));
        sm.CreateRegistration(3, [&] { ++registered; return 0; }, gate);
    };
    setup(true);
    sm.Activate();
    sm.Update(.1f);
    sm.Update(.1f);
    CHECK(once == 1 && !delayed && !timed && registered == 1);
    const auto actions = sm.SaveActions();
    CHECK(actions.size() == 4 && !actions[0].pending && actions[1].pending && actions[3].bound);
    setup(false);
    sm.QueueRestore([&] { sm.RestoreActions(actions); });
    sm.Activate();
    CHECK(sm.ActionCount() == 2 && registered == 2);
    sm.Update(.1f);
    CHECK(once == 1 && !delayed && !timed);
    sm.Update(.1f);
    CHECK(once == 1 && delayed == 1 && timed == 1 && registered == 2);
    CHECK(sm.ActionCount() == 0);
    sm.Reset();
}

void testTechnicalCrew() {
    auto* sm = CScriptManager::Get();
    auto* ai = game::CAIManager::Get();
    sm->Reset();
    ai->Reset();
    game::CSoldier body, contact;
    auto* crew = ai->NewSoldier(11, &body, 0, 1);
    body.aiSoldier = crew;
    crew->scanDir = {0, 0, 1};
    crew->scanFov = 100;
    contact.curPos = {0, 0, 10};
    auto* other = ai->NewSoldier(12, &contact, 0, 0);
    game::LevelData level;
    auto& behavior = level.actorMoves.emplace_back();
    behavior.name = 13;
    behavior.unit = crew->name;
    behavior.target = other->name;
    behavior.technicalCrew = true;
    sm->BindCursorTriggers(level);
    sm->Activate();
    sm->Update(.02f);
    CHECK(body.invincible && body.physicsActive && !crew->vehicleAvoidance);
    for (int pass = 0; pass < 2; ++pass) {
        crew->threatTracker.Search(*crew, {other});
        sm->Update(.02f);
        sm->Update(.02f);
        const auto* fire = ai->Actions().empty() ? nullptr :
            dynamic_cast<game::CAISoldierPointFireAction*>(ai->Actions().front().get());
        CHECK(fire && fire->cone == .75f && (fire->bits & 8));
        const auto actions = sm->SaveActions();
        CHECK(std::any_of(actions.begin(), actions.end(), [&](const auto& state) {
            return state.owner == behavior.name && state.continuation &&
                   state.callback == ActionCRC("CTechnicalVehicle::OnNoEnemy");
        }));
        crew->threatTracker.Clear(nullptr);
        sm->Update(.02f);
        sm->Update(.02f);
        CHECK(fire && fire->Finished());
    }
    sm->Reset();
    ai->Reset();
}

void testTeleport() {
    auto& sm = *CScriptManager::Get();
    auto* ai = game::CAIManager::Get();
    sm.Reset();
    ai->Reset();
    game::CSoldier body;
    auto* actor = ai->NewSoldier(12, &body, 0, 1);
    body.aiSoldier = actor;
    body.physicsActive = true;
    game::LevelData level;
    auto& move = level.actorMoves.emplace_back();
    move.unit = 12;
    move.name = 13;
    move.teleport = true;
    move.locator = 14;
    move.triggers = {{11}};
    move.finishedScript = 15;
    sm.AddActorMove(move);
    game::LevelActorMove end;
    end.name = 15;
    end.unit = 12;
    end.deactivate = true;
    sm.AddActorMove(end);
    scene::Mat4 goal{};
    goal.m[0][0] = 1;
    goal.m[3][2] = 20;
    sm.AddSpawnLocator(goal, 14);
    sm.AddManualTrigger({11, false});
    sm.BindCursorTriggers(level);
    // Like a live level, keep an action after the trigger so newly
    // scheduled callbacks lose their fresh flag in the same update.
    sm.CreateScriptAction(nullptr, 17, [] { return 1; }, CreateManualTrigger(false, true, 0));
    sm.Activate();
    sm.Update(.02f);
    CHECK(body.curPos.z == 0);
    sm.SetManualTrigger(true, 11);
    sm.Update(.02f);
    CHECK(body.curPos.z == 0);
    sm.Update(.02f);
    CHECK(body.curPos.z == 20 && body.targetDir.x > .99f && (actor->actorFlags & 2));
    sm.Update(.02f);
    sm.Update(.02f);  // OnTeleport was last in the list, so OnChange spent one update fresh.
    CHECK(!(actor->actorFlags & 2));
    sm.Reset();
    ai->Reset();
}

void testCheckpointListeners() {
    auto& sm = *CScriptManager::Get();
    auto* ai = game::CAIManager::Get();
    game::CSoldier body;
    game::LevelData level;
    game::LevelActorMove move;
    move.unit = 12;
    move.name = 13;
    move.triggers = {{11}};
    move.target = 14;
    move.staticDelay = .25f;
    move.fireMode = CalcStrCRC("FindCover");
    level.actorMoves.push_back(move);
    level.permanentTriggers.push_back({15, 16, .25f, true, {{11}}, true, true, true});
    const auto setup = [&] {
        sm.Reset();
        ai->Reset();
        ai->NewSoldier(12, &body, 0, 1);
        sm.AddManualTrigger({11, false});
        sm.AddManualTrigger({16, false});
        scene::Mat4 goal;
        goal.m[3][2] = 20;
        sm.AddSpawnLocator(goal, 14);
        sm.AddActorMove(move);
        sm.BindCursorTriggers(level);
        sm.Activate();
    };
    setup();
    sm.Update(.1f);
    sm.Update(.1f);
    sm.SetManualTrigger(true, 11);
    sm.Update(.1f);
    sm.Update(.1f);
    sm.Update(.1f);
    CHECK(!sm.FindLevelTrigger(16)->Evaluate() && ai->Actions().empty());
    const auto saved = sm.SaveActions();
    setup();
    sm.SetManualTrigger(true, 11);
    sm.RestoreActions(saved);
    CHECK(!sm.FindLevelTrigger(16)->Evaluate() && ai->Actions().empty());
    sm.Update(.1f);
    sm.Update(.1f);
    CHECK(sm.FindLevelTrigger(16)->Evaluate() && ai->Actions().size() == 1);
    const auto second = sm.SaveActions();
    setup();
    sm.SetManualTrigger(true, 11);
    sm.SetManualTrigger(true, 16);
    sm.RestoreActions(second);
    sm.SetManualTrigger(false, 11);
    sm.Update(.1f);
    CHECK(!sm.FindLevelTrigger(16)->Evaluate());
    sm.Reset();
    ai->Reset();
}

void testCheckpointPatrol() {
    auto& sm = *CScriptManager::Get();
    auto* ai = game::CAIManager::Get();
    game::CSoldier body;
    body.lodPos.z = 1;
    CPath path;
    path.crc = 42;
    path.locators.resize(2);
    path.locators[0].pos.z = 1;
    path.locators[1].pos.z = 10;
    game::LevelActorMove move;
    move.unit = 12;
    move.name = 13;
    move.triggers = {{11}};
    move.patrolPath = path.crc;
    move.waypointDelay = .25f;
    const auto setup = [&] {
        sm.Reset();
        ai->Reset();
        ai->NewSoldier(12, &body, 0, 1);
        sm.AddManualTrigger({11, true});
        sm.AddPath(path);
        sm.AddActorMove(move);
        game::LevelData level;
        level.actorMoves.push_back(move);
        sm.BindCursorTriggers(level);
        sm.Activate();
    };
    setup();
    auto saved = sm.SaveActions();
    bool waiting = false;
    for (int i = 0; i < 12 && !waiting; ++i) {
        sm.Update(.1f);
        saved = sm.SaveActions();
        for (const auto& state : saved)
            if (state.behavior == move.name && state.accum > .09f) waiting = true;
    }
    CHECK(waiting);
    setup();
    sm.RestoreActions(saved);
    CHECK(ai->Actions().empty());
    sm.Update(.1f);
    CHECK(ai->Actions().empty());
    sm.Update(.1f);
    const auto* leg = ai->Actions().empty() ? nullptr :
        dynamic_cast<game::CAISoldierPathAction*>(ai->Actions().back().get());
    CHECK(leg && leg->dest.z == 10);

    move.waypointDelay = 0;
    setup();
    for (int i = 0; i < 12 && ai->Actions().empty(); ++i) sm.Update(.1f);
    body.curWaypoint = 1;
    saved = sm.SaveActions();
    body.curWaypoint = -1;
    setup();
    sm.RestoreActions(saved);
    const auto* remaining = ai->Actions().empty() ? nullptr :
        dynamic_cast<game::CAISoldierMoveAction*>(ai->Actions().back().get());
    CHECK(remaining && remaining->points.size() == 1 && remaining->points.front().z == 10);
    sm.Reset();
    ai->Reset();
}

void testCheckpointInventory() {
    int items[8]{};
    std::istringstream saved("2000000000 1999999999 6 0 2000000000 0 0 0");
    CHECK(ReadCheckpointInventory(saved, items));
    CHECK(items[0] == 2000000000 && items[1] == 1999999999 && items[4] == 2000000000);
    for (const char* bad : {"1 2 3", "-1 0 0 0 0 0 0 0", "2000000001 0 0 0 0 0 0 0", "1 2 2000000000 0 0 0 0 0"}) {
        std::istringstream input(bad);
        CHECK(!ReadCheckpointInventory(input, items));
    }
}

void testCompletedScenes() {
    std::set<uint32_t> scenes;
    std::istringstream old("");
    CHECK(ReadCompletedScenes(old, scenes) && scenes.empty());
    std::istringstream saved(" Scenes 123 4294967295 0");
    CHECK(ReadCompletedScenes(saved, scenes) && scenes.size() == 2 && scenes.contains(123) && scenes.contains(0xffffffff));
    for (const char* bad : {"Broken 0", "Scenes 2", "Scenes 0 3", "Scenes 4294967296 0"}) {
        std::istringstream input(bad);
        CHECK(!ReadCompletedScenes(input, scenes) && scenes.size() == 2);
    }
}

void testConditionalDeactivate() {
    auto& scripts = *CScriptManager::Get();
    scripts.Reset();
    auto& ai = *game::CAIManager::Get();
    ai.Reset();
    game::CSoldier npc, other;
    auto* actor = ai.NewSoldier(10, &npc, 1, 0);
    npc.aiSoldier = actor;
    other.aiSoldier = ai.NewSoldier(11, &other, 1, 0);
    npc.physicsActive = other.physicsActive = true;
    actor->actorFlags |= 2;
    ai.AddUSSoldier(actor, game::kTeam2);
    ai.AddUSSoldier(other.aiSoldier, game::kTeam2);
    game::LevelData data;
    auto& hide = data.actorMoves.emplace_back();
    hide.name = 12;
    hide.unit = actor->name;
    hide.deactivate = true;
    hide.triggers = {{13, 0, other.aiSoldier->name}, {14, 3}};
    scripts.AddActorMove(hide);
    scripts.AddManualTrigger({14, false});
    scripts.BindCursorTriggers(data);
    scripts.Activate();
    scripts.Update(.02f);
    CHECK(actor->actorFlags & 2);
    scripts.SetManualTrigger(true, 14);
    other.bodyState = 4;
    scripts.Update(.02f);
    CHECK(actor->actorFlags & 2);
    scripts.SetManualTrigger(false, 14);
    scripts.Update(.02f);
    CHECK(!(actor->actorFlags & 2));
    scripts.Reset();
    ai.Reset();
}

void testActorChange() {
    auto& scripts = *CScriptManager::Get();
    scripts.Reset();
    auto& ai = *game::CAIManager::Get();
    ai.Reset();
    game::CSoldier npc;
    auto* actor = ai.NewSoldier(10, &npc, 1, 0);
    npc.aiSoldier = actor;
    npc.physicsActive = true;
    actor->actorFlags |= 2;
    ai.AddUSSoldier(actor, game::kTeam2);
    game::LevelData data;
    auto& change = data.actorMoves.emplace_back();
    change.name = 11;
    change.changeTargets = {12};
    change.changeDelay = .05f;
    change.triggers = {{13, 0}, {14, 2}};
    auto& target = data.actorMoves.emplace_back();
    target.name = 12;
    target.unit = actor->name;
    target.deactivate = true;
    for (const auto& move : data.actorMoves) scripts.AddActorMove(move);
    scripts.AddManualTrigger({13, true});
    scripts.AddManualTrigger({14, false});
    scripts.BindCursorTriggers(data);
    scripts.Activate();
    for (int i = 0; i < 5; ++i) scripts.Update(.02f);
    CHECK(actor->actorFlags & 2);
    scripts.SetManualTrigger(true, 14);
    scripts.Update(.02f);
    scripts.SetManualTrigger(false, 14);
    for (int i = 0; i < 5; ++i) scripts.Update(.02f);
    CHECK(actor->actorFlags & 2);
    const auto pending = scripts.SaveActions();
    CHECK(pending.size() == 1 && pending.front().bound && pending.front().accum == 0);
    scripts.SetManualTrigger(true, 14);
    scripts.Update(.02f);
    scripts.SetManualTrigger(false, 14);
    scripts.Update(.02f);
    CHECK(actor->actorFlags & 2);
    scripts.Update(.02f);
    CHECK(!(actor->actorFlags & 2));
    scripts.Reset();
    ai.Reset();
}

void testLossOverride() {
    auto& scripts = *CScriptManager::Get();
    scripts.Reset();
    scripts.AddManualTrigger({102, false});
    scripts.AddManualTrigger({103, false});
    game::LevelData data;
    data.losses.push_back({101, .05f, {{102, 0}}, false});
    data.losses.push_back({104, 1.f, {{103, 0}}, true});
    scripts.BindCursorTriggers(data);
    scripts.Activate();
    scripts.Update(.02f);
    scripts.SetManualTrigger(true, 102);
    scripts.Update(.02f);
    CHECK(!scripts.aidDisabled && scripts.lossCinematic == 101 && scripts.lossDelay == .05f);
    scripts.SetManualTrigger(false, 102);
    scripts.Update(.02f);
    CHECK(scripts.lossCinematic == 101);
    const auto saved = scripts.SaveActions();
    scripts.Reset();
    scripts.AddManualTrigger({102, false});
    scripts.AddManualTrigger({103, false});
    scripts.BindCursorTriggers(data);
    scripts.Activate();
    scripts.RestoreActions(saved);
    CHECK(scripts.lossCinematic == 101);
    scripts.Update(.02f);
    CHECK(scripts.lossCinematic == 101);
    scripts.Update(.02f);
    CHECK(!scripts.aidDisabled && scripts.lossCinematic == 0 && scripts.lossDelay == 10.f);
    game::infiniteDowns = true;
    scripts.SetManualTrigger(true, 103);
    scripts.Update(.02f);
    CHECK(scripts.aidDisabled && scripts.lossCinematic == 104);
    game::infiniteDowns = false;
    game::CCinematicManager::Get()->Reset();
    scripts.Reset();
}

// Direct mission registrations have no CActivateCasevac action to reinstall them.
void testCasevacCheckpoint() {
    using namespace game;
    auto* sm = CScriptManager::Get();
    auto* ai = CAIManager::Get();
    auto* cursor = CMovementCursor::MissionAreas();
    auto* props = CPropManager::Get();
    sm->Reset();
    ai->Reset();
    props->Reset();
    cursor->stations.clear();
    LevelTriggerBox box;
    box.halfX = box.halfZ = 2;
    box.nameCrc = 101;
    sm->AddTriggerBox(box);
    box.nameCrc = 102;
    box.transform.m[3][0] = 10;
    sm->AddTriggerBox(box);
    CSoldier alpha, bravo;
    ai->AddUSSoldier(ai->NewSoldier(1, nullptr, 4, 0, &alpha), kTeam0);
    ai->AddUSSoldier(ai->NewSoldier(2, nullptr, 4, 0, &bravo), kTeam1);
    auto* medic = ai->NewSoldier(3, nullptr, 0, 2);
    ZeroWorld world;
    CProp truck;
    truck.world = &world;
    truck.node = world.NewObject(4);
    props->AddGenericProp(truck);
    sm->Activate();
    CHUDCmd::Get()->SwitchTeams(1, true);
    const auto empty = CaptureCheckpoint(Checkpoint::Report);
    CMovementCursor::RegisterCasevac(101, medic, nullptr);
    CMovementCursor::RegisterCasevac(102, medic, &truck, true, true, 37);
    CHECK(cursor->stations.size() == 2);
    const int first = cursor->stations.front().id, second = cursor->stations.back().id;
    cursor->stations.back().inven.SetQuantity(7, 9);
    const auto saved = CaptureCheckpoint(Checkpoint::Report);
    const auto prefix = saved.substr(0, saved.find(" Casevacs "));
    CHECK(!DevRestoreCheckpoint(Checkpoint::Report, saved.substr(0, saved.rfind(' '))));
    CHECK(!DevRestoreCheckpoint(Checkpoint::Report, prefix + " Casevacs 10 9"));
    CHECK(!DevRestoreCheckpoint(Checkpoint::Report, prefix + " Casevacs 1 1 0 102 0 2 0 0 37 0 0 0 0 0 0 0"));
    CHECK(cursor->stations.size() == 2 && cursor->stations.back().prop == &truck);
    CMovementCursor::UnregisterCasevac(102);
    CMovementCursor::RegisterCasevac(101, nullptr, nullptr);
    const int next = cursor->stations.back().id;
    CHECK(DevRestoreCheckpoint(Checkpoint::Report, saved));
    const auto* atTruck = CMovementCursor::FindCasevac({10, 0, 0});
    CHECK(cursor->stations.size() == 2 && cursor->stations.front().id == first);
    CHECK(atTruck && atTruck == CMovementCursor::GetCasevac(second) && atTruck->medic == medic &&
          atTruck->prop == &truck && atTruck->autoHeal && atTruck->autoRefill &&
          atTruck->inven.GetQuantity(0) == 37 && atTruck->inven.GetQuantity(7) == 9);
    CHECK(atTruck && CMovementCursor::FindNearestCasevac({9, 0, 0}) == atTruck);
    CMovementCursor::UnregisterCasevac(101);
    const auto one = CaptureCheckpoint(Checkpoint::Report);
    CHECK(DevRestoreCheckpoint(Checkpoint::Report, empty));
    CHECK(cursor->stations.empty());
    CHECK(DevRestoreCheckpoint(Checkpoint::Report, one));
    CHECK(cursor->stations.size() == 1 && CMovementCursor::GetCasevac(second));
    CMovementCursor::RegisterCasevac(101, medic, nullptr);
    CHECK(!cursor->stations.empty() && cursor->stations.back().id == next);
    cursor->stations.clear();

    // A Zulu report from before World20, after the courtyard callback is gone.
    CProp crate;
    crate.world = &world;
    crate.node = world.NewObject(CalcStrCRC("CASEVAC01_Supply_inst"));
    props->AddGenericProp(crate);
    box.nameCrc = CalcStrCRC("TR_CASEVAC_0");
    box.transform.m[3][0] = 0;
    sm->AddTriggerBox(box);
    Chapter1Register();
    auto* mission = CreateScript(CalcStrCRC("Chapter1_1Script"), false);
    CHECK(mission);
    if (mission) {
        mission->active = true;
        box.nameCrc = CalcStrCRC("TR_CASEVAC_1");
        sm->AddTriggerBox(box);
        sm->AddManualTrigger({CalcStrCRC("TR_CourtyardCinemaOver"), true});
        sm->AddManualTrigger({CalcStrCRC("TR_Perm_Objective_6_active"), true});
        LevelData data;
        data.proximityTriggers.push_back({CalcStrCRC("TR_Bradley_proximity"), 1, CalcStrCRC("TF_SOLDIERS"), 10});
        sm->BindVehicleTriggers(data);
        auto legacy = CaptureCheckpoint(Checkpoint::Report);
        legacy.resize(legacy.find(" Casevacs "));
        legacy.replace(legacy.find("World20"), 7, "World19");
        sm->SetManualTrigger(false, CalcStrCRC("TR_CourtyardCinemaOver"));
        CHECK(DevRestoreCheckpoint(Checkpoint::Report, legacy));
        CHECK(cursor->stations.size() == 2 && cursor->stations.front().prop == &crate &&
              cursor->stations.back().box == box.nameCrc);
        const auto waits = sm->PendingActions();
        CHECK(std::count(waits.begin(), waits.end(), ActionCRC("Chapter1_1::OnAtBradleyAtFirst")) == 1);
        CHECK(std::count(waits.begin(), waits.end(), ActionCRC("Chapter1_1::OnAfterSquadRendezvous")) == 0);
    }
    cursor->stations.clear();
    props->Reset();
    sm->Reset();
    ai->Reset();
    Chapter1Unregister();
}

void testStationActivation() {
    auto& scripts = *CScriptManager::Get();
    auto* ai = game::CAIManager::Get();
    auto* cursor = game::CMovementCursor::Get();
    scripts.Reset();
    ai->Reset();
    auto* medic = ai->NewSoldier(3, nullptr, 0, 2);
    game::LevelTriggerBox region;
    region.nameCrc = 101;
    region.halfX = region.halfZ = 2;
    game::LevelData data;
    data.stations.push_back({101, 3, false, {103}, {{102, 0}}});
    auto setup = [&] {
        scripts.Reset();
        scripts.AddTriggerBox(region);
        scripts.AddManualTrigger({102, false});
        scripts.AddManualTrigger({103, false});
        scripts.BindCursorTriggers(data);
        scripts.Activate();
    };
    setup();
    scripts.Update(.02f);
    CHECK(!cursor->FindStation({}));
    scripts.SetManualTrigger(true, 102);
    scripts.Update(.02f);
    scripts.Update(.02f);
    const auto* station = cursor->FindStation({});
    CHECK(station && station->medic == medic && !station->autoHeal);
    CHECK(!cursor->FindStation({3, 0, 0}));
    const auto installed = scripts.SaveActions();
    cursor->stations.clear();
    setup();
    scripts.RestoreActions(installed);
    CHECK(cursor->FindStation({}) && cursor->stations.size() == 1);
    scripts.SetManualTrigger(true, 103);
    scripts.Update(.02f);
    CHECK(!cursor->FindStation({}));
    const auto closed = scripts.SaveActions();
    setup();
    scripts.RestoreActions(closed);
    scripts.SetManualTrigger(true, 102);
    scripts.Update(.02f);
    scripts.Update(.02f);
    CHECK(!cursor->FindStation({}));
    scripts.Reset();
    ai->Reset();
}

void testPhysicsTrigger() {
    auto& scripts = *CScriptManager::Get();
    scripts.Reset();
    auto* props = game::CPropManager::Get();
    auto* physics = game::CHavokManager::Get();
    props->Reset();
    physics->Reset();
    game::ZeroWorld world;
    game::CProp prop;
    prop.world = &world;
    prop.node = world.NewObject(CalcStrCRC("Arch_inst"));
    props->AddGenericProp(prop);
    const int group = world.NewObject(CalcStrCRC("p_havok_inactive"));
    const int child = world.NewObject(22);
    world.Attach(group, prop.node);
    world.Attach(child, group);
    game::LevelData data;
    auto& body = data.havokBodies.emplace_back();
    body.objectCrc = 22;
    body.templateCrc = 23;
    body.shapes = {24};
    body.mass = 10;
    auto& box = data.havokShapes.emplace_back();
    box.nameCrc = 24;
    box.bodyCrc = 23;
    box.mass = 10;
    box.halfExtents = {1, 1, 1};
    physics->SetDescriptors(&data.havokBodies, &data.havokShapes);
    physics->CreateHKFromObject(world, prop.node, 23);
    data.physicsActivations.push_back({210, CalcStrCRC("Arch"), false, 1, {{212}}});
    scripts.AddManualTrigger({212, false});
    scripts.BindCursorTriggers(data);
    scripts.Activate();
    scripts.Update(.02f);
    scripts.Update(.02f);
    CHECK(physics->Bodies().empty());
    scripts.SetManualTrigger(true, 212);
    scripts.Update(.02f);
    CHECK(physics->Bodies().size() == 1);
    scripts.Reset();
    props->Reset();
    physics->Reset();
    physics->SetDescriptors(nullptr, nullptr);
}

void testAnimatedPropGate() {
    auto& scripts = *CScriptManager::Get();
    scripts.Reset();
    auto* props = game::CPropManager::Get();
    props->Reset();
    game::ZeroWorld world;
    game::CAnimProp prop;
    prop.world = &world;
    prop.node = world.NewObject(211);
    prop.helicopter = true;
    props->RegisterAnimation(prop);
    game::LevelData data;
    data.animationActivations.push_back({210, 211, true, {{212}}});
    scripts.AddManualTrigger({211, false});
    scripts.AddManualTrigger({212, false});
    scripts.BindCursorTriggers(data);
    scripts.Activate();
    scripts.Update(.02f);
    CHECK(!prop.playing && (world.NodeAt(prop.node).flags & 2));
    scripts.SetManualTrigger(true, 212);
    scripts.Update(.02f);
    CHECK(prop.playing && !(world.NodeAt(prop.node).flags & 2));
    CHECK(!scripts.FindLevelTrigger(211)->Evaluate());
    scripts.Update(.02f);
    scripts.Update(.02f);
    CHECK(scripts.FindLevelTrigger(211)->Evaluate());
    props->DeactivateAnimProp(211);
    CHECK(!prop.playing && (world.NodeAt(prop.node).flags & 2));
    scripts.Reset();
    props->Reset();
}

void testScriptedFlights() {
    auto& scripts = *CScriptManager::Get();
    auto* ai = game::CAIManager::Get();
    auto* random = CRandomManager::Get()->GetMissionRand();
    const auto seed = random->Seed();
    for (bool shuffle : {false, true}) {
        scripts.Reset();
        ai->Reset();
        game::LevelData level;
        auto& series = level.scriptedFlights.emplace_back();
        series.name = 20;
        series.end = 21;
        series.type = CalcStrCRC("MORTARSHELL");
        series.count = 2;
        series.interval = .05f;
        series.randomized = shuffle;
        series.triggers = {{22}};
        scripts.AddManualTrigger({22, false});
        scripts.AddPath({21, {{{1, 5, 0}}, {{2, 6, 0}}}, {}});
        scripts.BindCursorTriggers(level);
        scripts.Activate();
        scripts.Update(.02f);
        scripts.Update(.02f);
        CHECK(!ai->FindProjectile(1));
        ZeroRandom expected(random->Seed());
        scripts.SetManualTrigger(true, 22);
        scripts.Update(.02f);
        for (unsigned i = 1; i <= 2; ++i) {
            auto* p = ai->FindProjectile(i);
            const auto point = shuffle ? expected.GetRand(2) : i - 1;
            CHECK(p && p->item == 8 && p->position.x == float(point + 1) &&
                  p->velocity.y == -1 && p->remaining == 10);
            CHECK(random->Seed() == expected.Seed());
            // The series was the last action, so its new listener first clears fresh.
            scripts.Update(.02f);
            scripts.Update(.02f);
            scripts.Update(.02f);
            CHECK(!ai->FindProjectile(i + 1));
            scripts.Update(.02f);
        }
        CHECK(!ai->FindProjectile(3));
    }
    random->SetSeed(seed);
    scripts.Reset();
    ai->Reset();
}

void testCursorCinemaGate() {
    auto& scripts = *CScriptManager::Get();
    scripts.Reset();
    game::CAIManager::Get()->Reset();
    auto* cursor = game::CMovementCursor::Get();
    game::LevelTriggerBox region;
    region.nameCrc = CalcStrCRC("Entry");
    region.halfX = region.halfZ = 1;
    scripts.AddTriggerBox(region);
    const auto occupied = CalcStrCRC("Occupied");
    scripts.AddManualTrigger({occupied, true});
    game::LevelData level;
    level.triggeredCinemas.push_back({CalcStrCRC("Scene"), region.nameCrc, CalcStrCRC("Greeting"),
                                   CalcStrCRC("Done"), false, true, false, {{occupied, 1}}});
    scripts.BindCursorTriggers(level);
    scripts.Activate();
    for (bool blocked : {true, false, true, false, true}) {
        scripts.SetManualTrigger(blocked, occupied);
        scripts.Update(.02f);
        scripts.Update(.02f);
        // No team is present. Only test whether a cursor order is intercepted.
        CHECK(cursor->StartCinemaAt({}, 1) == !blocked);
    }
    scripts.SetManualTrigger(false, occupied);
    scripts.Update(.02f);
    scripts.Update(.02f);
    const auto armed = scripts.SaveActions();
    cursor->RemoveCinemaTrigger(region.nameCrc);
    scripts.Reset();
    scripts.AddTriggerBox(region);
    scripts.AddManualTrigger({occupied, false});
    scripts.BindCursorTriggers(level);
    scripts.Activate();
    scripts.RestoreActions(armed);
    CHECK(cursor->StartCinemaAt({}, 1));
    scripts.SetManualTrigger(true, occupied);
    scripts.Update(.02f);
    scripts.Update(.02f);
    CHECK(!cursor->StartCinemaAt({}, 1));
    scripts.Reset();

    const auto ready = CalcStrCRC("Ready");
    scripts.AddManualTrigger({occupied, false});
    scripts.AddManualTrigger({ready, false});
    level = {};
    level.permanentTriggers.push_back({CalcStrCRC("SetReady"), ready, 0, true, {{occupied, 0}}});
    scripts.BindCursorTriggers(level);
    scripts.Update(.02f);
    CHECK(!scripts.FindLevelTrigger(ready)->Evaluate());
    scripts.SetManualTrigger(true, occupied);
    scripts.Update(.02f);
    scripts.SetManualTrigger(false, occupied);
    scripts.Update(.02f);
    CHECK(scripts.FindLevelTrigger(ready)->Evaluate());
    scripts.Reset();

    // Update=1 with Set=0 starts inverted and rearms on each falling edge.
    scripts.AddManualTrigger({occupied, false});
    scripts.AddManualTrigger({ready, false});
    level = {};
    level.permanentTriggers.push_back({CalcStrCRC("UpdateReady"), ready, .02f, false, {{occupied}}, true, true, true});
    scripts.BindCursorTriggers(level);
    scripts.Activate();
    for (bool inside : {false, true, false, true, false}) {
        scripts.SetManualTrigger(inside, occupied);
        for (int i = 0; i < 6; ++i) scripts.Update(.02f);
        CHECK(scripts.FindLevelTrigger(ready)->Evaluate() == !inside);
    }
    scripts.Reset();

    scripts.AddManualTrigger({occupied, false});
    scripts.AddManualTrigger({ready, false});
    level = {};
    level.permanentTriggers.push_back({CalcStrCRC("EasyOnly"), ready, 0, true, {}, true, false});
    level.permanentTriggers.push_back({CalcStrCRC("HardOnly"), occupied, 0, true, {}, false, true});
    scripts.BindCursorTriggers(level);
    scripts.Activate();
    scripts.Update(.02f);
    scripts.Update(.02f);
    CHECK(scripts.FindLevelTrigger(ready)->Evaluate());
    CHECK(!scripts.FindLevelTrigger(occupied)->Evaluate());
    scripts.Reset();

    scripts.AddTriggerBox(region);
    scripts.AddManualTrigger({occupied, false});
    scripts.AddManualTrigger({ready, false});
    level = {};
    level.savePoints.push_back({region.nameCrc, {occupied}, "Echo", true, true, {{ready}, {occupied, 3}}});
    scripts.BindCursorTriggers(level);
    scripts.Activate();
    scripts.Update(.02f);
    CHECK(!cursor->SavePointBox());
    scripts.SetManualTrigger(true, ready);
    scripts.Update(.02f);
    scripts.Update(.02f);
    CHECK(cursor->SavePointBox() == region.nameCrc);
    scripts.SetManualTrigger(true, occupied);
    scripts.Update(.02f);
    scripts.Update(.02f);
    CHECK(!cursor->SavePointBox());
    scripts.Reset();

    scripts.AddTriggerBox(region);
    scripts.AddManualTrigger({occupied, false});
    scripts.AddManualTrigger({ready, false});
    level = {};
    level.strikeCursors.push_back({region.nameCrc, ready, {{occupied, 0}}});
    scripts.BindCursorTriggers(level);
    scripts.Update(.02f);
    CHECK(!cursor->supportAvailable);
    scripts.SetManualTrigger(true, occupied);
    scripts.Update(.02f);
    CHECK(cursor->supportAvailable && cursor->supportArea == region.nameCrc);
    CHECK(!scripts.FindLevelTrigger(ready)->Evaluate());
    cursor->supportRequested = true;
    scripts.Update(.02f);
    scripts.Update(.02f);
    CHECK(scripts.FindLevelTrigger(ready)->Evaluate());
    scripts.Reset();
    cursor->Reset();

    // Only a resolved pause trigger can register a level transition.
    level = {};
    scripts.AddManualTrigger({occupied, false});
    level.wins.push_back({CalcStrCRC("Next"), {{CalcStrCRC("Unknown"), 0}}});
    scripts.BindCursorTriggers(level);
    CHECK(scripts.ActionCount() == 0);
    level.wins.front().triggers.front().name = occupied;
    scripts.BindCursorTriggers(level);
    scripts.Update(.02f);
    CHECK(scripts.ActionCount() == 1);
    scripts.Reset();
}

void testChapterOneCover() {
    auto& scripts = *CScriptManager::Get();
    auto& ai = *game::CAIManager::Get();
    scripts.Reset();
    ai.Reset();
    game::LevelTriggerBox cover;
    cover.nameCrc = CalcStrCRC("TR_Objective2_cover");
    cover.selectorCrc = CalcStrCRC("TF_SOLDIERS");
    cover.halfX = cover.halfZ = 1;
    scripts.AddTriggerBox(cover);
    const auto hold = CalcStrCRC("TR_Perm_Objective_3_active");
    const auto waiting = CalcStrCRC("TR_Perm_Objective_4_active");
    scripts.AddManualTrigger({hold, false});
    scripts.AddManualTrigger({waiting, false});
    game::CSoldier alpha;
    auto* actor = ai.NewSoldier(CalcStrCRC("test_alpha"), &alpha, 4, 0);
    actor->actorFlags |= 2;
    ai.AddUSSoldier(actor, game::kTeam0);
    Chapter1Register();
    auto* mission = CreateScript(CalcStrCRC("Chapter1_1Script"), false);
    CHECK(mission);
    if (mission) {
        mission->OnMovieDone();
        scripts.Update(.02f);
        scripts.Update(.02f);
        CHECK(!scripts.FindLevelTrigger(waiting)->Evaluate());
        alpha.lodPos.x = 10;
        scripts.SetManualTrigger(true, hold);
        scripts.Update(.02f);
        CHECK(!scripts.FindLevelTrigger(waiting)->Evaluate());
        alpha.lodPos.x = 0;
        scripts.Update(.02f);
        CHECK(!scripts.FindLevelTrigger(hold)->Evaluate());
        CHECK(scripts.FindLevelTrigger(waiting)->Evaluate());
    }
    scripts.Reset();
    ai.Reset();
    Chapter1Unregister();
    CScript::ResetPresentation();
}

void testChapterTwoOpening() {
    auto& scripts = *CScriptManager::Get();
    auto* objectives = game::CObjectiveManager::Get();
    scripts.Reset();
    objectives->Initialise();
    Chapter1Register();
    const auto active = CalcStrCRC("TR_Perm_Objective_1_active");
    scripts.AddManualTrigger({active, false});
    const auto second = CalcStrCRC("TR_Perm_Objective_2_active");
    scripts.AddManualTrigger({second, false});
    scripts.AddSpawnLocator({}, CalcStrCRC("LC_Objective01"));
    scripts.AddSpawnLocator({}, CalcStrCRC("LC_Objective02a"));
    auto& ai = *game::CAIManager::Get();
    ai.Reset();
    game::CSoldier alpha;
    auto* actor = ai.NewSoldier(CalcStrCRC("test_alpha"), &alpha, 4, 0);
    actor->actorFlags |= 2;
    ai.AddUSSoldier(actor, game::kTeam0);
    game::LevelTriggerBox region;
    region.nameCrc = CalcStrCRC("TR_Objective02a");
    region.selectorCrc = CalcStrCRC("TF_SOLDIERS");
    region.halfX = region.halfZ = 1;
    scripts.AddTriggerBox(region);
    for (const auto* name : {"TR_Objective02b", "TR_Objective02", "TR_NATO_atCASEVAC",
                             "TRCinematicTrigger", "TR_Objective04", "TR_Tankyard_spawn", "TR_SendInTheTank"}) {
        region.nameCrc = CalcStrCRC(name);
        scripts.AddTriggerBox(region);
    }
    game::CSoldier opponent;
    ai.NewSoldier(CalcStrID("OP_Checkpoint_RPG"), &opponent, 0, 1);
    for (const auto* name : {"LC_Objective02b", "LC_Objective02", "LC_Objective03", "LC_Objective04a",
                             "LC_Objective4b", "LC_Objective04", "LC_Objective05"})
        scripts.AddSpawnLocator({}, CalcStrCRC(name));
    region.nameCrc = CalcStrCRC("TRSafeZone1");
    scripts.AddTriggerBox(region);
    const auto ending = CalcStrCRC("TR_BMP_Ready_To_Die");
    scripts.AddManualTrigger({ending, false});
    auto* mission = CreateScript(0x7e1bd045, false);
    CHECK(mission);
    if (mission) {
        mission->OnActivate(true);
        CHECK(scripts.FindLevelTrigger(active)->Evaluate());
        CHECK(objectives->FindObjective(0x3254ac31) == 0 && objectives->IsActive(0));
        CHECK(objectives->GetObjectiveDescription(0) == 0xece2edcc);
        CHECK(objectives->GetObjectiveShortDescription(0) == 0xe039e619);
        CHECK(scripts.ActionCount() == 13);  // with OnActivateParticles (TR_OpeningOver not set)
        scripts.KillScriptAction(mission, CalcStrCRC("Chapter1_2::OnAutosave"), true);
        scripts.Update(.02f);
        scripts.Update(.02f);
        CHECK(!scripts.FindLevelTrigger(active)->Evaluate());
        CHECK(scripts.FindLevelTrigger(second)->Evaluate());
        CHECK(!objectives->IsActive(0) && objectives->IsActive(1));
        CHECK(objectives->FindObjective(0xe264a346) == 1);
        for (int i = 0; i < 6; ++i) scripts.Update(.02f);
        CHECK(objectives->IsActive(3) && !objectives->IsActive(4));
        opponent.bodyState = 4;
        scripts.Update(.02f);
        CHECK(!objectives->IsActive(3) && objectives->IsActive(4));
        CHECK(objectives->FindObjective(0x3bd6975f) == 4);
        for (int i = 0; i < 10; ++i) scripts.Update(.02f);
        CHECK(objectives->FindObjective(0x02a40046) == 6);
        CHECK(objectives->FindObjective(0x2591c75a) == 7);
        CHECK(objectives->FindObjective(0x2150daed) == 8);
        CHECK(!objectives->IsActive(7) && objectives->IsActive(8));
        scripts.SetManualTrigger(true, CalcStrCRC("TR_StartShooting"));
        scripts.SetManualTrigger(true, CalcStrCRC("TR_BradleyFire"));
        for (int i = 0; i < 65; ++i) scripts.Update(.02f);
        CHECK(!scripts.FindLevelTrigger(ending)->Evaluate());
        const auto pending = scripts.PendingActions();
        CHECK(std::find(pending.begin(), pending.end(), ActionCRC("Chapter1_2::OnLeaveSafeZone")) != pending.end());
        for (int i = 0; i < 80; ++i) scripts.Update(.02f);
        CHECK(scripts.FindLevelTrigger(ending)->Evaluate());
    }
    scripts.Reset();
    ai.Reset();
    objectives->Initialise();
    Chapter1Unregister();
    game::CCinematicManager::Get()->Reset();
    CScript::ResetPresentation();
}

void testRadioReports() {
    auto* scripts = CScriptManager::Get();
    auto* ai = game::CAIManager::Get();
    auto* cinema = game::CCinematicManager::Get();
    auto* reports = game::CAIVOReportManager::Get();
    auto* hud = game::CHUDCmd::Get();
    scripts->Reset();
    ai->Reset();
    hud->Reset();
    cinema->Reset();
    reports->Load("REPORT,News\nFirst,\nREMINDER,Next\nSecond,\nThird,\n");
    CHECK(reports->Count() == 2);
    const std::string csv = "Exchange,PAUSE,,,,\n,TR_Last,TRUE,,,\n";
    std::vector<uint8_t> cin;
    Put32(cin, 0, 1);
    Put32(cin, 4, 108);
    Put32(cin, 8, 3);
    for (unsigned i = 0; i < 3; ++i) {
        Put32(cin, 12 + 32 * i, CalcStrCRC(i == 0 ? "First" : i == 1 ? "Second" : "Third"));
        Put32(cin, 16 + 32 * i, 112 + i * uint32_t(csv.size()));
        Put32(cin, 20 + 32 * i, uint32_t(csv.size()));
    }
    Put32(cin, 108, 0);
    for (int i = 0; i < 3; ++i) cin.insert(cin.end(), csv.begin(), csv.end());
    CHECK(cinema->CacheCinData(false, cin.data(), cin.size()));
    game::CSoldier body;
    auto* leader = ai->NewSoldier(42, &body, 4, 0);
    ai->AddUSSoldier(leader, game::kTeam0);
    auto* team = ai->GetTeamByCRC(game::kTeam0);
    game::LevelData data;
    data.reports.push_back({100, CalcStrCRC("News"), CalcStrCRC("Next"), {{101}}});
    scripts->AddManualTrigger({101, false});
    scripts->BindCursorTriggers(data);
    scripts->Activate();
    scripts->Update(.02f);
    CHECK(!reports->Pending() && !hud->radioLit);
    scripts->SetManualTrigger(true, 101);
    scripts->Update(.02f);
    CHECK(reports->Pending() == CalcStrCRC("News") && hud->radioDuration == 30);
    CHECK(reports->Reminder() == CalcStrCRC("Next"));
    reports->AbortReport();
    CHECK(!hud->radioLit && !hud->radioDuration && reports->Pending() == CalcStrCRC("News"));
    for (const char* name : {"First", "Second", "Third", "Second"}) {
        CHECK(reports->PlayReport(team));
        CHECK(cinema->Current() == CalcStrCRC(name));
        CHECK(!reports->Pending() && !reports->PlayReport(team));
        reports->AbortReport();
        CHECK(!cinema->IsDone() && !cinema->IsDone(CalcStrCRC(name)));
        CHECK(!hud->radioLit && !hud->radioDuration);
        cinema->Update(.02f);
        CHECK(cinema->IsDone());
        CHECK(!hud->radioLit && !hud->radioDuration);
    }
    reports->Load({});
    scripts->Reset();
    cinema->Reset();
    ai->Reset();
    hud->Reset();
}

void testDormantBehaviors() {
    auto* scripts = CScriptManager::Get();
    auto* objectives = game::CObjectiveManager::Get();
    scripts->Reset();
    objectives->Initialise();
    scripts->AddSpawnLocator({}, 1);
    scripts->AddManualTrigger({2, false});
    scripts->AddManualTrigger({3, false});
    game::LevelData data;
    data.objectives.push_back({21, 1, 0, 0, 0, true, {}, false});
    auto& point = data.savePoints.emplace_back();
    point.name = 22;
    point.box = 11;
    point.easy = point.hard = true;
    point.active = false;
    game::LevelTriggerBox box;
    for (auto id : {11u, 12u, 13u, 14u}) {
        box.nameCrc = id;
        scripts->AddTriggerBox(box);
    }
    auto& setter = data.permanentTriggers.emplace_back();
    setter.name = 24;
    setter.target = 2;
    setter.value = true;
    setter.active = false;
    auto& cheat = data.permanentTriggers.emplace_back();
    cheat.name = 25;
    cheat.target = 3;
    cheat.value = cheat.cheat = true;
    scripts->BindCursorTriggers(data);
    scripts->Activate();
    auto advance = [&] { for (int n = 0; n < 4; ++n) scripts->Update(.02f); };
    advance();
    CHECK(!objectives->GetCount() && !scripts->FindLevelTrigger(2)->Evaluate());
    CHECK(!scripts->FindLevelTrigger(3)->Evaluate());
    for (auto id : {21u, 22u, 24u, 25u}) CHECK(scripts->GetScript(id));
    for (auto id : {21u, 22u, 24u})
        if (auto* script = scripts->GetScript(id)) script->SetActive(true);
    advance();
    CHECK(objectives->IsActive(0) && scripts->FindLevelTrigger(2)->Evaluate());
    CHECK(game::CMovementCursor::Get()->SavePointBox() == 11);
    scripts->cheatMode = true;
    if (auto* script = scripts->GetScript(25)) {
        script->SetActive(false);
        script->SetActive(true);
    }
    advance();
    CHECK(scripts->FindLevelTrigger(3)->Evaluate());
    // A later box replaces the active point. A repeated ID cannot steal it back.
    auto* cursor = game::CMovementCursor::Get();
    auto* owner = scripts->GetScript(21);
    game::CRulesManager::SetLoadedDifficulty(2);
    RegisterSavePoint(owner, 12, Checkpoint::Report);
    CHECK(cursor->SavePointBox() == 11);
    game::CRulesManager::SetLoadedDifficulty(-1);
    coop::Configure(coop::Mode::Split);
    {
        coop::PlayerScope bravo(coop::Player::Two);
        RegisterSavePoint(owner, 12, Checkpoint::Report, "Zulu");
    }
    coop::Configure(coop::Mode::Solo);
    CHECK(cursor->SavePointBox() == 12);
    RegisterSavePoint(owner, 11, Checkpoint::Kilo);
    DisableSavePoint(11);
    CHECK(cursor->SavePointBox() == 12);
    DisableSavePoint(12);
    RegisterSavePoint(owner, 12, Checkpoint::Report, "Whisky");
    CHECK(cursor->SavePointBox() == 0);
    RegisterSavePoint(owner, 13, Checkpoint::Kilo);
    CHECK(cursor->SavePointBox() == 13);
    DisableSavePoints();
    CHECK(cursor->SavePointBox() == 0);
    RegisterSavePoint(owner, 14, Checkpoint::Kilo);
    CHECK(cursor->SavePointBox() == 0);
    ResetSavePoints();
    RegisterSavePoint(owner, 11, Checkpoint::Kilo);
    CHECK(cursor->SavePointBox() == 11);
    scripts->Reset();
    objectives->Initialise();
}

// Chapter3_2 has two exclusive objectives on the same box. The earlier
// visit consumes Objective2a even when the general is still standing.
void testCrashApproach() {
    auto* scripts = CScriptManager::Get();
    auto* objectives = game::CObjectiveManager::Get();
    for (bool outbound : {false, true}) {
        scripts->Reset();
        objectives->Initialise();
        game::LevelData data;
        scripts->AddSpawnLocator({}, 1);
        const auto box = CalcStrCRC("Cinematic_Start_2");
        const auto down = CalcStrCRC("TR_General_down");
        const auto approach = CalcStrCRC("TR_(g)Op2");
        for (auto trigger : {box, down, approach}) scripts->AddManualTrigger({trigger, false});
        data.objectives.push_back({0x3c32a9d1, 1, 0, 0, 0, true, {{down}, {box, 2}}});
        data.objectives.push_back({0x38f3b466, 1, 0, 0, 0, true, {{down}, {approach, 2}}});
        data.objectives.push_back({0x32a7a01e, 1, 0, 0, 0, true, {{box}}});
        scripts->BindCursorTriggers(data);
        scripts->Activate();
        scripts->Update(.02f);
        scripts->SetManualTrigger(outbound, box);
        scripts->Update(.02f);
        CHECK(objectives->IsActive(2) == outbound);
        scripts->SetManualTrigger(false, box);
        scripts->SetManualTrigger(true, down);
        scripts->SetManualTrigger(true, approach);
        scripts->Update(.02f);
        CHECK(objectives->IsActive(1));
        scripts->SetManualTrigger(false, approach);
        scripts->SetManualTrigger(true, box);
        scripts->Update(.02f);
        CHECK(objectives->IsActive(0) == outbound);
        CHECK(!objectives->IsActive(1));
        CHECK(objectives->IsActive(2) != outbound);
    }
    scripts->Reset();
    objectives->Initialise();
}

void testSilentObjective() {
    auto* scripts = CScriptManager::Get();
    auto* objectives = game::CObjectiveManager::Get();
    scripts->Reset();
    objectives->Initialise();
    game::LevelData data;
    scripts->AddSpawnLocator({}, 1);
    scripts->AddManualTrigger({11, false});
    scripts->AddManualTrigger({12, false});
    scripts->AddManualTrigger({13, false});
    data.objectives.push_back({21, 1, 31, 32, 11, false, {}});
    data.objectives.push_back({22, 1, 0, 0, 12, true, {{13}}});
    scripts->BindCursorTriggers(data);
    scripts->Activate();
    scripts->Update(.02f);  // Newly registered actions wait one tick.
    scripts->Update(.02f);
    CHECK(objectives->IsActive(0) && !objectives->IsActive(1));
    CHECK(scripts->FindLevelTrigger(11)->Evaluate());
    scripts->SetManualTrigger(true, 13);
    scripts->Update(.02f);
    CHECK(!objectives->IsActive(0) && objectives->IsActive(1));
    CHECK(!scripts->FindLevelTrigger(11)->Evaluate() && scripts->FindLevelTrigger(12)->Evaluate());
    scripts->Reset();
    objectives->Initialise();
}

void testChapterFiveOpening() {
    auto* scripts = CScriptManager::Get();
    auto* objectives = game::CObjectiveManager::Get();
    scripts->Reset();
    objectives->Initialise();
    game::CCinematicManager::Get()->Reset();
    Chapter3Register();
    scripts->AddSpawnLocator({}, CalcStrCRC("Obj_MassGrave"));
    scripts->AddSpawnLocator({}, CalcStrCRC("Obj_CASEVAC"));
    auto* ai = game::CAIManager::Get();
    ai->Reset();
    game::CSoldier leader, other;
    auto* alpha = ai->NewSoldier(CalcStrCRC("test_leader"), &leader, 4, 0);
    alpha->actorFlags |= 2;
    ai->AddUSSoldier(alpha, game::kTeam0);
    auto* npc = ai->NewSoldier(CalcStrCRC("test_npc"), &other, 1, 1);
    npc->actorFlags |= 2;
    ai->AddSoldier(npc, 0);
    game::LevelTriggerBox zone;
    zone.halfX = zone.halfZ = 2;
    zone.nameCrc = CalcStrCRC("TR_MassGraveAmbushCall2");
    zone.selectorCrc = CalcStrCRC("TF_SOLDIERS");
    scripts->AddTriggerBox(zone);
    zone.nameCrc = CalcStrCRC("TR_MGAmb_OpforCheck");
    zone.selectorCrc = CalcStrCRC("TF_OPFORS");
    scripts->AddTriggerBox(zone);
    const auto cleared = CalcStrCRC("MTR_Mass_Grave_Complete");
    scripts->AddManualTrigger({cleared, false});
    zone.nameCrc = CalcStrCRC("TR_CASEVACAmb_EnemyDeathCheck");
    zone.transform.m[3][0] = 20;
    scripts->AddTriggerBox(zone);
    const auto saved = CalcStrCRC("MTR_CASEVAC_Saved");
    scripts->AddManualTrigger({saved, false});
    leader.lodPos.x = other.lodPos.x = 10;
    game::ZeroWorld world;
    game::CVehicle convoy;
    convoy.world = &world;
    convoy.node = world.NewObject();
    convoy.actorName = CalcStrCRC("DoomedTank");
    world.NodeAt(convoy.node).nameCrc = CalcStrCRC("DoomedTank_inst");
    game::CPropManager::Get()->AddGenericProp(convoy);
    auto* mission = CreateScript(0x4f22210d, false);
    CHECK(mission);
    if (mission) mission->OnActivate(true);
    CHECK(objectives->GetCount() == 2);
    CHECK(!objectives->IsActive(0) && objectives->IsActive(1));
    CHECK(objectives->FindObjective(0xf415044f) == 1);
    CHECK(objectives->GetObjectiveDescription(1) == 0x08edf7f0);
    CHECK(objectives->GetObjectiveShortDescription(1) == 0x9765aa99);
    scripts->Update(.02f);
    CHECK(!scripts->FindLevelTrigger(cleared)->Evaluate());
    leader.lodPos.x = other.lodPos.x = 0;
    scripts->Update(.02f);
    scripts->Update(.02f);
    CHECK(objectives->IsActive(0) && !objectives->IsActive(1));
    CHECK(!scripts->FindLevelTrigger(cleared)->Evaluate());
    other.lodPos.x = 10;
    scripts->Update(.02f);
    CHECK(scripts->FindLevelTrigger(cleared)->Evaluate());
    CHECK(!scripts->FindLevelTrigger(saved)->Evaluate());
    other.lodPos.x = 20;
    scripts->Update(.02f);
    scripts->Update(.02f);
    CHECK(!scripts->FindLevelTrigger(saved)->Evaluate());
    other.lodPos.x = 10;
    scripts->Update(.02f);
    CHECK(scripts->FindLevelTrigger(saved)->Evaluate());
    convoy.grenadeHits = 3;
    convoy.artilleryHits = 1;
    scripts->Update(.02f);
    CHECK(!convoy.out);
    convoy.artilleryHits = 2;
    scripts->Update(.02f);
    CHECK(convoy.out);
    game::CPropManager::Get()->Reset();
    ai->Reset();
    objectives->Initialise();
    game::CCinematicManager::Get()->Reset();
    scripts->Reset();
    Chapter3Unregister();
}

void testGeneralPickup() {
    auto* scripts = CScriptManager::Get();
    auto* ai = game::CAIManager::Get();
    auto* cursor = game::CMovementCursor::Get();
    scripts->Reset();
    ai->Reset();
    Chapter3Register();
    game::CSoldier general, carrier;
    auto* actor = ai->NewSoldier(CalcStrID("OPFOR1"), &general, 1, 0);
    ai->AddSoldier(actor, 0);
    const auto pickedUp = CalcStrCRC("MTR_General_PickedUp");
    scripts->AddManualTrigger({pickedUp, false});
    scripts->AddManualTrigger({CalcStrCRC("TR_PlaneCrashStart"), false});
    game::LevelTriggerBox area;
    area.nameCrc = CalcStrCRC("CASEVAC2_deactivate");
    area.selectorCrc = CalcStrCRC("TF_SOLDIERS");
    area.halfX = area.halfZ = 2;
    scripts->AddTriggerBox(area);
    area.nameCrc = CalcStrCRC("Cinematic_Start_3");
    area.transform.m[3][0] = 20;
    scripts->AddTriggerBox(area);
    auto* leader = ai->NewSoldier(CalcStrID("Leader"), &carrier, 4, 0);
    leader->actorFlags |= 2;
    ai->AddUSSoldier(leader, game::kTeam0);
    auto* mission = CreateScript(CalcStrCRC("Chapter3_2Script"), false);
    CHECK(mission);
    if (mission) mission->OnActivate(true);
    CHECK(cursor->scriptedCasualty == actor);
    auto* cinema = game::CCinematicManager::Get();
    cinema->Reset();
    const auto clip = CalcStrCRC("C_ChapterSix_Lieutenant");
    const std::string csv = "Meeting,PAUSE,,,,\n,*Root,none,none,60,\n";
    std::vector<uint8_t> cin;
    Put32(cin, 0, 1);
    Put32(cin, 4, 44);
    Put32(cin, 8, 1);
    const auto crash = CalcStrCRC("C_ChapterSix_Crash_Alpha");
    Put32(cin, 12, crash);
    Put32(cin, 16, 48);
    Put32(cin, 20, uint32_t(csv.size()));
    Put32(cin, 44, 0);
    cin.insert(cin.end(), csv.begin(), csv.end());
    CHECK(cinema->CacheCinData(true, cin.data(), cin.size()));
    CHECK(cinema->StartCinematic(nullptr, crash));
    auto advance = [&](int count) {
        while (count--) {
            cinema->Update(.02f);
            scripts->Update(.02f);
        }
    };
    // The crash scene has its own pause listener, armed by its cinematic row.
    scripts->SetManualTrigger(true, CalcStrCRC("TR_PlaneCrashStart"));
    advance(8);
    CHECK(!cinema->IsPaused());
    cinema->Reset();
    Put32(cin, 12, clip);
    CHECK(cinema->CacheCinData(true, cin.data(), cin.size()));
    CHECK(cinema->StartCinematic(leader, clip));
    CHECK(cinema->CurrentActor() == leader);
    advance(2);
    CHECK(cinema->IsPaused());
    advance(185);
    CHECK(!cinema->IsPaused());
    auto* hud = game::CHUDCmd::Get();
    const auto oldTeam = hud->currTeam;
    const auto oldFlags = hud->teamFlags[1];
    CHECK(cinema->CurrentActor() == nullptr);  // clip ended, so the order falls back to Bravo
    game::CSoldier bravo;
    ai->AddUSSoldier(ai->NewSoldier(CalcStrID("OtherLeader"), &bravo, 4, 0), game::kTeam1);
    hud->currTeam = 1;
    hud->teamFlags[1] = 5;
    general.bodyState = 5;
    advance(30);
    CHECK(hud->teamFlags[1] == 5);
    advance(15);
    CHECK(hud->teamFlags[1] == 6);
    hud->teamFlags[1] = oldFlags;
    hud->currTeam = oldTeam;
    CHECK(!scripts->FindLevelTrigger(pickedUp)->Evaluate());
    general.carrier = &carrier;
    advance(2);
    CHECK(scripts->FindLevelTrigger(pickedUp)->Evaluate());
    cinema->Reset();
    const auto ending = CalcStrCRC("C_ChapterSix_End");
    Put32(cin, 12, ending);
    CHECK(cinema->CacheCinData(false, cin.data(), cin.size()));
    carrier.lodPos.x = 20;
    advance(3);
    CHECK(cinema->IsDone());  // squad member inside without the general
    carrier.carried = &general;
    carrier.lodPos.x = 10;
    advance(3);
    CHECK(cinema->IsDone());
    carrier.lodPos.x = 20;
    advance(4);
    CHECK(cinema->Current() == ending && cinema->IsPaused());
    cinema->Reset();
    cursor->Reset();
    scripts->Reset();
    ai->Reset();
    Chapter3Unregister();
}

void testCivilianDown() {
    auto* scripts = CScriptManager::Get();
    auto* ai = game::CAIManager::Get();
    scripts->Reset();
    ai->Reset();
    game::CCivilian civilian;
    auto* actor = ai->NewSoldier(CalcStrID("Guest"), nullptr, 0, 2, &civilian);
    civilian.aiSoldier = actor;
    ai->AddSoldier(actor, 0);
    civilian.DeActivate();
    game::LevelData level;
    auto& move = level.actorMoves.emplace_back();
    move.name = CalcStrCRC("ScriptedLoss");
    move.unit = actor->name;
    move.scriptedDown = true;
    const auto breach = CalcStrCRC("Breach");
    move.triggers.push_back({breach});
    scripts->AddManualTrigger({breach, false});
    scripts->BindCursorTriggers(level);
    scripts->Update(.02f);
    CHECK(!actor->IsDeadOrKnockedOut());
    scripts->SetManualTrigger(true, breach);
    scripts->Update(.02f);
    actor->Idle(.02f);
    CHECK(civilian.physicsActive && civilian.bodyState == 6 && actor->IsDeadOrKnockedOut());
    scripts->Reset();
    ai->Reset();
}

// CDeadBehavior on soldiers: an enemy is killed, one of ours knocked out, whoever lies there already is left alone
void testScriptedDown() {
    auto* scripts = CScriptManager::Get();
    auto* ai = game::CAIManager::Get();
    scripts->Reset();
    ai->Reset();
    game::CSoldier enemy, shot, ours;
    game::LevelData level;
    const auto gate = CalcStrCRC("Gate");
    const auto add = [&](const char* name, int side, game::CSoldier& body) {
        body.aiSoldier = ai->NewSoldier(CalcStrID(name), &body, 0, side);
        body.aiSoldier->actorFlags |= 2;
        ai->AddSoldier(body.aiSoldier, 0);
        auto& move = level.actorMoves.emplace_back();
        move.name = CalcStrCRC((std::string("HeartAttack_") + name).c_str());
        move.unit = body.aiSoldier->name;
        move.scriptedDown = true;
        move.triggers.push_back({gate});
    };
    add("Alive", 1, enemy);
    add("Shot", 1, shot);
    add("Ours", 0, ours);
    shot.bodyState = 6;
    shot.aiSoldier->outTime = 9;
    scripts->AddManualTrigger({gate, false});
    scripts->BindCursorTriggers(level);
    const int lesson = std::exchange(CSettings::Get()->missionIndex, -1);
    scripts->Update(.02f);
    const bool guarded = std::exchange(game::soldiersCantDie, true);  // (a script's casualty all the same)
    enemy.invincible = true;
    // a body part for the living enemy and for the dead one, none for ours
    auto expected = *CRandomManager::Get()->GetAIRand();
    game::CRulesManager::ChooseBodyPart(6, expected);
    game::CRulesManager::ChooseBodyPart(6, expected);
    scripts->SetManualTrigger(true, gate);
    scripts->Update(.02f);
    auto drawn = *CRandomManager::Get()->GetAIRand();
    CHECK(drawn.GetRandFloat() == expected.GetRandFloat());
    CHECK(enemy.bodyState == 0 && ours.bodyState == 0);  // the next Idle does it, and tells the squads
    for (auto* body : {&enemy, &shot, &ours}) body->aiSoldier->Idle(.02f);
    game::soldiersCantDie = guarded;
    CSettings::Get()->missionIndex = lesson;
    CHECK(enemy.bodyState == 6 && ours.bodyState == 4);
    CHECK(scripts->Casualties().size() == 1 && scripts->Casualties()[0] == ours.aiSoldier);
    CHECK(shot.bodyState == 6 && shot.aiSoldier->outTime == 9);
    scripts->Reset();
    ai->Reset();
}

void testCivilianSpawn() {
    auto* scripts = CScriptManager::Get();
    auto* ai = game::CAIManager::Get();
    scripts->Reset();
    ai->Reset();
    Chapter6Register();
    game::CCivilian civilian;
    civilian.aiSoldier = ai->NewSoldier(CalcStrID("CivM1"), nullptr, 0, 2, &civilian);
    ai->AddSoldier(civilian.aiSoldier, 0);
    civilian.DeActivate();
    game::CSoldier leader;
    auto* actor = ai->NewSoldier(CalcStrID("Leader"), &leader, 4, 0);
    actor->actorFlags |= 2;
    ai->AddUSSoldier(actor, game::kTeam0);
    game::LevelTriggerBox box;
    box.nameCrc = CalcStrCRC("TR_CASEVAC2_Helpful_Civvie_Spawn");
    box.selectorCrc = CalcStrCRC("TF_SOLDIERS");
    box.halfX = box.halfZ = 1;
    scripts->AddTriggerBox(box);
    auto* mission = CreateScript(0x7863042a, false);
    CHECK(mission);
    if (mission) mission->OnActivate(true);
    leader.lodPos.x = 10;
    scripts->Update(.02f);
    scripts->Update(.02f);
    CHECK(!(civilian.aiSoldier->actorFlags & 2));
    leader.lodPos.x = 0;
    scripts->Update(.02f);
    CHECK((civilian.aiSoldier->actorFlags & 2) && civilian.physicsActive);
    scripts->Reset();
    ai->Reset();
    Chapter6Unregister();
}

void testHostagePauses() {
    auto* scripts = CScriptManager::Get();
    auto* cinema = game::CCinematicManager::Get();
    scripts->Reset();
    cinema->Reset();
    Chapter6Register();
    auto* mission = CreateScript(0xa99abc19, false);
    CHECK(mission);
    if (mission) mission->OnActivate(true);
    const std::string csv = "Hostages,PAUSE,,,,\n,*Root,none,none,60,\n,PAUSE,,,,\n,TR_Second,TRUE,,,\n";
    std::vector<uint8_t> cin;
    Put32(cin, 0, 1);
    Put32(cin, 4, 44);
    Put32(cin, 8, 1);
    Put32(cin, 12, 0x0c70b2b3);
    Put32(cin, 16, 48);
    Put32(cin, 20, uint32_t(csv.size()));
    Put32(cin, 44, 0);
    cin.insert(cin.end(), csv.begin(), csv.end());
    CHECK(cinema->CacheCinData(true, cin.data(), cin.size()));
    CHECK(cinema->StartCinematic(nullptr, 0x0c70b2b3));
    auto advance = [&](int count) {
        while (count--) {
            cinema->Update(.02f);
            scripts->Update(.02f);
        }
    };
    advance(5);
    CHECK(cinema->IsPaused());
    scripts->SetManualTrigger(true, CalcStrCRC("TR_HostageCinematic_OPDown"));
    advance(30);
    CHECK(!cinema->IsPaused() && !cinema->IsDone());
    advance(70);
    CHECK(cinema->IsPaused());
    advance(240);
    CHECK(cinema->IsDone());
    CScript::FadeSet(0);
    scripts->SetManualTrigger(true, CalcStrCRC("TR_WinGame"));
    advance(2);
    CHECK(CScript::FadeDelta() == 1);
    CScript::FadeSet(0);
    cinema->Reset();
    scripts->Reset();
    Chapter6Unregister();
}

void testBridgePauses() {
    auto* scripts = CScriptManager::Get();
    auto* cinema = game::CCinematicManager::Get();
    scripts->Reset();
    cinema->Reset();
    Chapter5Register();
    CScript::FadeSet(0);
    auto* mission = CreateScript(0x6aa3e737, false);
    CHECK(mission);
    if (mission) mission->OnActivate(true);
    const std::string csv = "Bridge,PAUSE,,,,\n,TR_First,TRUE,,,\n,PAUSE,,,,\n,TR_Second,TRUE,,,\n";
    std::vector<uint8_t> cin;
    Put32(cin, 0, 1);
    Put32(cin, 4, 44);
    Put32(cin, 8, 1);
    Put32(cin, 12, 123);
    Put32(cin, 16, 48);
    Put32(cin, 20, uint32_t(csv.size()));
    Put32(cin, 44, 0);
    cin.insert(cin.end(), csv.begin(), csv.end());
    CHECK(cinema->CacheCinData(true, cin.data(), cin.size()));
    CHECK(cinema->StartCinematic(nullptr, 123));
    auto advance = [&](int count) {
        while (count--) {
            cinema->Update(.02f);
            scripts->Update(.02f);
        }
    };
    advance(5);
    CHECK(cinema->IsPaused() && CScript::FadeDelta() == 0);
    cinema->Continue();
    advance(10);
    CHECK(cinema->IsPaused() && CScript::FadeDelta() == 1);
    advance(105);
    CHECK(cinema->IsDone() && CScript::FadeDelta() == 1);
    advance(55);
    CHECK(CScript::FadeDelta() == -1);
    CScript::FadeSet(0);
    cinema->Reset();
    scripts->Reset();
    Chapter5Unregister();
}

void testCampaignExit() {
    auto* scripts = CScriptManager::Get();
    auto* objectives = game::CObjectiveManager::Get();
    auto* cursor = game::CMovementCursor::Get();
    auto* ai = game::CAIManager::Get();
    scripts->Reset();
    cursor->Reset();
    objectives->Initialise();
    ai->Reset();
    game::ZeroWorld world;
    game::CVehicle vehicle;
    vehicle.world = &world;
    vehicle.node = world.NewObject();
    vehicle.actorName = CalcStrCRC("Car");
    ai->AddVehicle(&vehicle);
    game::LevelTriggerBox box;
    box.nameCrc = CalcStrCRC("Gate");
    box.halfX = box.halfZ = 1;
    scripts->AddTriggerBox(box);
    const auto open = CalcStrCRC("Open"), hide = CalcStrCRC("Hide");
    scripts->AddManualTrigger({open, false});
    scripts->AddManualTrigger({hide, false});
    game::LevelData level;
    level.noGo.push_back({box.nameCrc, 0, false, true, {{open}}, {hide}, CalcStrCRC("ExitGate")});
    level.objectives.push_back({CalcStrCRC("Follow"), vehicle.actorName, 1, 2, 0, true, {}});
    scripts->BindCursorTriggers(level);
    scripts->Update(.02f);
    scripts->Update(.02f);
    CHECK(objectives->IsActive(0) && objectives->At(0).vehicle == vehicle.actorName);
    scene::Mat4 pose;
    for (float z : {-20.f, -42.f}) {
        pose.m[3][2] = z;
        world.SetLocal(vehicle.node, pose);
        CHECK(objectives->GetObjectivePosition(0).z == z);
    }
    CHECK(!cursor->IsLevelExit({}));
    scripts->SetManualTrigger(true, open);
    scripts->Update(.02f);
    CHECK(cursor->levelComplete && cursor->IsLevelExit({}) && !cursor->IsLevelExit({5, 0, 0}));
    scripts->SetManualTrigger(true, hide);
    scripts->Update(.02f);
    scripts->Update(.02f);
    CHECK(!cursor->IsLevelExit({}));
    scripts->Reset();
    cursor->Reset();
    objectives->Initialise();
    ai->Reset();
}

void testConvoyOpening() {
    auto* scripts = CScriptManager::Get();
    auto* objectives = game::CObjectiveManager::Get();
    auto* ai = game::CAIManager::Get();
    scripts->Reset();
    objectives->Initialise();
    ai->Reset();
    Chapter4Register();
    game::CSoldier medic;
    ai->NewSoldier(CalcStrCRC("Alvarez"), &medic, 1, 0);
    game::CSoldier leader;
    leader.lodPos.x = 10;
    auto* bravo = ai->NewSoldier(CalcStrCRC("test_bravo"), &leader, 4, 0);
    ai->AddUSSoldier(bravo, game::kTeam1);
    bravo->flags98 |= 1u << 18;
    game::LevelTriggerBox courtyard;
    courtyard.halfX = courtyard.halfZ = 2;
    courtyard.nameCrc = CalcStrCRC("TRCourtyardEnter");
    courtyard.selectorCrc = CalcStrCRC("TF_SOLDIERS");
    scripts->AddTriggerBox(courtyard);
    game::CSoldier crew;
    ai->NewSoldier(CalcStrCRC("truck_dude"), &crew, 1, 1);
    auto* cursor = game::CMovementCursor::Get();
    cursor->Reset();
    game::LevelTriggerBox target = courtyard;
    target.nameCrc = CalcStrCRC("TRStrike1");
    target.transform.m[3][0] = 20;
    scripts->AddTriggerBox(target);
    target.nameCrc = CalcStrCRC("TRStrike2");
    target.transform.m[3][0] = 30;
    scripts->AddTriggerBox(target);
    target.nameCrc = CalcStrCRC("TREndGame");
    target.transform.m[3][0] = 40;
    scripts->AddTriggerBox(target);
    scripts->AddSpawnLocator(target.transform, CalcStrCRC("LCFourthObjective"));
    auto* mission = CreateScript(0x98a34d51, false);
    CHECK(mission);
    if (mission) mission->OnActivate(true);
    CHECK(cursor->supportAvailable && !cursor->IsTargetPos());
    cursor->loc.pos.x = 20;
    CHECK(cursor->IsTargetPos());
    cursor->loc.pos.x = 30;
    CHECK(cursor->IsTargetPos());
    cursor->loc.pos.x = 40;
    CHECK(!cursor->IsTargetPos() && cursor->IsLevelExit(cursor->loc.pos));
    CHECK(!cursor->IsCurrentlyOverExitBox());
    CHECK(objectives->FindObjective(0x7b2a16eb) == 3 && !objectives->IsActive(3));
    CHECK(objectives->GetObjectivePosition(3).x == 40);
    CHECK(objectives->FindObjective(0xd9c0cc22) == 0 && objectives->IsActive(0));
    CHECK(objectives->GetObjectiveDescription(0) == 0x69b8578e);
    CHECK(objectives->GetObjectiveShortDescription(0) == 0x9102dd53);
    medic.curPos.x = 12;
    CHECK(objectives->GetObjectivePosition(0).x == 12);
    CHECK(objectives->FindObjective(0x1899207d) == 1 && !objectives->IsActive(1));
    CHECK(objectives->GetObjectiveDescription(1) == 0x03ac8704);
    CHECK(objectives->GetObjectiveShortDescription(1) == 0xe7f6267b);
    auto* cinema = game::CCinematicManager::Get();
    cinema->Reset();
    scripts->Update(.02f);
    leader.lodPos.x = 0;
    cinema->done = false;
    scripts->Update(.02f);
    scripts->Update(.02f);
    CHECK(!(bravo->flags98 & (1u << 18)) && objectives->IsActive(0));
    cinema->Reset();
    scripts->Update(.02f);
    CHECK((bravo->flags98 & (1u << 18)) && !objectives->IsActive(0) && objectives->IsActive(1));
    CHECK(objectives->FindObjective(0x47850597) == 2 && !objectives->IsActive(2));
    crew.bodyState = 4;
    scripts->Update(.02f);
    CHECK(!objectives->IsActive(1) && objectives->IsActive(2));
    CHECK(objectives->GetObjectiveDescription(2) == 0xa2ddafd1);
    CHECK(objectives->GetObjectiveShortDescription(2) == 0xe29e32c0);
    scripts->Reset();
    objectives->Initialise();
    ai->Reset();
    game::CSoldier rescued;
    auto* actor = ai->NewSoldier(CalcStrCRC("NPCSoldier2"), &rescued, 1, 0);
    ai->AddUSSoldier(actor, game::kTeam2);
    CHECK(actor->team && actor->team == ai->GetTeamFromUI(3));
    auto* rescue = CreateScript(CalcStrCRC("Chapter4_2Script"), true);
    CHECK(rescue);
    scripts->Activate();
    CHECK(!actor->team && !ai->GetTeamFromUI(3));
    scripts->SetManualTrigger(true, CalcStrCRC("TRManualQuadCineDone"));
    scripts->Update(.02f);
    scripts->Update(.02f);
    CHECK(actor->team && actor->team == ai->GetTeamFromUI(3) && actor->team->leader == actor);
    scripts->SetManualTrigger(true, CalcStrCRC("TR_RemoveCharlie"));
    scripts->Update(.02f);
    scripts->Update(.02f);
    CHECK(!actor->team && !ai->GetTeamFromUI(3));
    scripts->Reset();
    ai->Reset();
    cursor->Reset();
    Chapter4Unregister();
}

void testPalaceOpening() {
    auto* scripts = CScriptManager::Get();
    scripts->Reset();
    Chapter3Register();
    auto* mission = CreateScript(0x9edb993e, false);
    CHECK(mission);
    if (mission) mission->OnActivate(true);
    scripts->Update(.02f);
    // OnGetRidOfSUV, OnLose, OnNeedAid, OnDoorOpen, CMissionScript::OnReturnControl, OnSUVDeactivate
    CHECK(scripts->ActionCount() == 6);
    for (int i = 0; i < 7; ++i) scripts->Update(.02f);
    CHECK(scripts->ActionCount() == 4);
    scripts->Reset();
    Chapter3Unregister();
}

void testHangarAnimationGates() {
    auto* cinema = game::CCinematicManager::Get();
    auto* scripts = CScriptManager::Get();
    scripts->Reset();
    cinema->Reset();
    Chapter2Register();
    const auto gate = CalcStrCRC("TRManNPC2VictoryStopped");
    const auto other = CalcStrCRC("TRManNPC5VictoryStopped");
    scripts->AddManualTrigger({gate, false});
    scripts->AddManualTrigger({other, false});
    auto* mission = CreateScript(0x6cdb3358, false);
    CHECK(mission);
    if (mission) mission->OnActivate(true);
    scripts->Update(.02f);
    scripts->Update(.02f);
    CHECK(scripts->FindLevelTrigger(gate)->Evaluate());
    cinema->current = CalcStrCRC("I_NPC2GateVictoryIdle");
    cinema->done = false;
    scripts->Update(.02f);
    CHECK(!scripts->FindLevelTrigger(gate)->Evaluate() && scripts->FindLevelTrigger(other)->Evaluate());
    cinema->done = true;
    scripts->Update(.02f);
    CHECK(scripts->FindLevelTrigger(gate)->Evaluate());
    cinema->Reset();
    scripts->Reset();
    Chapter2Unregister();
}

void testAircraftAnimAction() {
    auto* ai = game::CAIManager::Get();
    ai->Reset();
    game::CSoldier soldier;
    soldier.idleReq = game::IDLE_STD;
    auto* actor = ai->NewSoldier(CalcStrCRC("ranger"), &soldier, 1, 0);
    CHECK(HumanPlayAnimation(actor, "sld1_rapel01", -1, nullptr, true));
    auto check = [&](const char* name, int posture) {
        CHECK(!ai->Actions().empty());
        if (ai->Actions().empty()) return;
        const auto* action = dynamic_cast<game::CAISoldierAnimAction*>(ai->Actions().front().get());
        CHECK(action && action->clip == name && action->from == game::IDLE_STD && action->to == posture);
    };
    check("sld1_rapel01", game::IDLE_STD);
    CHECK(HumanPlayAnimation(actor, "Heli_Scene_Soldier01", game::IDLE_KNL_SIGHT, nullptr, true));
    check("Heli_Scene_Soldier01", game::IDLE_KNL_SIGHT);
    CHECK(HumanPlayAnimation(actor, "Heli_Scene_Soldier02", game::IDLE_KNL, nullptr, true));
    check("Heli_Scene_Soldier02", game::IDLE_KNL);
    ai->Reset();
}

void testRangerLanding() {
    auto* cinema = game::CCinematicManager::Get();
    auto* ai = game::CAIManager::Get();
    auto* scripts = CScriptManager::Get();
    scripts->Reset();
    ai->Reset();
    cinema->Reset();
    Chapter2Register();
    game::CSoldier first, second;
    ai->NewSoldier(CalcStrCRC("NPCSoldier2"), &first, 1, 0);
    ai->NewSoldier(CalcStrCRC("NPCSoldier3"), &second, 1, 0);
    first.queue.emplace_back().mode = game::HumanAnim::IDLE;
    scripts->AddManualTrigger({CalcStrCRC("TR_StartHotelAttack"), false});
    const auto cleared = CalcStrCRC("TRManHotelCleared");
    scripts->AddManualTrigger({cleared, false});
    scripts->AddPath({CalcStrID("PARanger1"), {{{1, 2, 3}, {0, 0, 1}}, {{4, 2, 5}, {1, 0, 0}}}, {}});
    scripts->AddPath({CalcStrID("PARanger2"), {{{6, 2, 7}, {1, 0, 0}}, {{8, 2, 9}, {0, 0, 1}}}, {}});
    auto* mission = CreateScript(0xbd228b6b, false);
    CHECK(mission);
    if (mission) mission->OnActivate(true);
    const std::string csv = "Drop,TR_StartHotelAttack,TRUE,,,\n,PAUSE,,,,\n,*Root,none,none,1\n";
    std::vector<uint8_t> cin;
    Put32(cin, 0, 1);
    Put32(cin, 4, 44);
    Put32(cin, 8, 1);
    Put32(cin, 12, 456);
    Put32(cin, 16, 48);
    Put32(cin, 20, uint32_t(csv.size()));
    Put32(cin, 44, 0);
    cin.insert(cin.end(), csv.begin(), csv.end());
    CHECK(cinema->CacheCinData(true, cin.data(), cin.size()));
    CHECK(cinema->StartCinematic(nullptr, 456));
    cinema->Update(.02f);
    cinema->Update(.02f);
    for (int i = 0; i < 1150; ++i) scripts->Update(.02f);
    cinema->Update(.02f);
    CHECK(cinema->IsPaused());
    second.queue.emplace_back().mode = game::HumanAnim::IDLE;
    for (int i = 0; i < 3; ++i) scripts->Update(.02f);
    cinema->Update(.02f);
    CHECK(!cinema->IsPaused());
    CHECK(first.curPos.x == 0 && second.curPos.x == 0);
    scripts->SetManualTrigger(true, cleared);
    scripts->Update(.02f);
    CHECK(first.curPos.x == 6 && first.curPos.y == 2 && second.curPos.x == 1 && second.curPos.y == 2);
    int paths = 0;
    for (const auto& action : ai->Actions()) {
        auto* move = dynamic_cast<game::CAISoldierPathAction*>(action.get());
        if (!move) continue;
        ++paths;
        CHECK(move->move == game::MOVE_RUN && move->idle == game::IDLE_STD);
        CHECK(move->soldier->human == &first ? move->dest.x == 8 && move->facing.z == 1
                                              : move->dest.x == 4 && move->facing.x == 1);
    }
    CHECK(paths == 2);
    cinema->Reset();
    scripts->Reset();
    ai->Reset();
    Chapter2Unregister();
}

void testChapterThreeOpening() {
    auto& scripts = *CScriptManager::Get();
    scripts.Reset();
    auto* objectives = game::CObjectiveManager::Get();
    objectives->Initialise();
    Chapter2Register();
    auto& ai = *game::CAIManager::Get();
    ai.Reset();
    game::CSoldier npc, alpha;
    auto* team = ai.NewSoldier(CalcStrCRC("test_alpha"), &alpha, 4, 0);
    team->actorFlags |= 2;
    ai.AddUSSoldier(team, game::kTeam0);
    auto* engineer = ai.NewSoldier(CalcStrCRC("NPCSoldier1"), &npc, 1, 0);
    ai.AddUSSoldier(engineer, game::kTeam2);
    auto* originalTeam = ai.GetTeamFromUI(3);
    CHECK(originalTeam && engineer->team == originalTeam);
    const auto found = CalcStrCRC("TRStingerObjectiveEnd");
    scripts.AddManualTrigger({found, false});
    npc.invincible = true;
    const auto joined = CalcStrCRC("TRCharlieJoined");
    scripts.AddManualTrigger({joined, false});
    npc.lodPos.x = 2;
    game::LevelTriggerBox area;
    area.selectorCrc = CalcStrCRC("TF_SOLDIERS");
    area.nameCrc = CalcStrCRC("TRApproachFriendlies");
    area.halfX = area.halfZ = 1;
    scripts.AddTriggerBox(area);
    scripts.AddSpawnLocator({}, CalcStrCRC("LCStart2CoverDest"));
    const auto before = CalcStrCRC("TR_Perm_Objective_1_active");
    const auto after = CalcStrCRC("TR_Perm_Objective_2_active");
    scripts.AddManualTrigger({before, true});
    scripts.AddManualTrigger({after, false});
    game::LevelData level;
    const auto first = CalcStrCRC("LCObjective1");
    const auto state = CalcStrCRC("TRObjective1");
    scripts.AddSpawnLocator({}, first);
    scripts.AddManualTrigger({state, false});
    level.objectives.push_back({CalcStrCRC("BHObjStart"), first, 0x13e398fe, 0xad5bec85, state, true, {}});
    scripts.BindCursorTriggers(level);
    auto* mission = CreateScript(0xbd228b6b, false);
    CHECK(mission);
    if (mission) mission->OnActivate(true);
    scripts.Update(.02f);
    scripts.Update(.02f);
    CHECK(objectives->FindObjective(0xf3280554) == 0 && objectives->IsActive(0));
    CHECK(scripts.FindLevelTrigger(state)->Evaluate());
    CHECK(scripts.FindLevelTrigger(before)->Evaluate() && !scripts.FindLevelTrigger(after)->Evaluate());
    npc.lodPos.x = 0.5f;
    scripts.Update(.02f);
    scripts.Update(.02f);
    CHECK(!scripts.FindLevelTrigger(before)->Evaluate() && scripts.FindLevelTrigger(after)->Evaluate());
    CHECK(!ai.GetTeamFromUI(3) && !engineer->team);
    scripts.SetManualTrigger(true, joined);
    scripts.Update(.02f);
    scripts.Update(.02f);
    auto* charlie = ai.GetTeamFromUI(3);
    CHECK(charlie && charlie->leader == engineer && charlie->soldiers.size() == 1);
    CHECK(charlie == originalTeam && engineer->team == charlie && !npc.invincible);
    CHECK(npc.GetInven() == game::CInvenManager::Get()->GetTeamInven(3));
    const auto targets = ai.GetHumanTargetList();
    CHECK(std::count(targets.begin(), targets.end(), engineer) == 1);
    scripts.SetManualTrigger(true, found);
    for (int i = 0; i < 4; ++i) scripts.Update(.02f);
    CHECK(!ai.GetTeamFromUI(3) && !engineer->team);
    const auto released = ai.GetHumanTargetList();
    CHECK(std::count(released.begin(), released.end(), engineer) == 1);
    // + OnStartDistantAirstrike, OnDistantAirstrike, OnHotelExplosion1, OnHotelExplosion2, OnE10E11Start,
    // OnE10E11BackwardsStart, OnE13Retreat2, OnE13E14BackwardsStart, OnDisableRecon (named triggers not set)
    CHECK(scripts.ActionCount() == 12);
    for (int i = 0; i < 405; ++i) scripts.Update(.02f);
    CHECK(scripts.ActionCount() == 11);
    scripts.Reset();
    objectives->Initialise();
    game::CHUDDesignatorManager::Get()->Reset();
    ai.Reset();
    Chapter2Unregister();
}

// CScriptManager::GetManualTrigger 0x2efc48 and CreateTrigger 0x2ef2f8 (the chapter scripts' named triggers)
void testNamedTriggers() {
    auto& scripts = *CScriptManager::Get();
    scripts.Reset();
    const uint32_t name = CalcStrCRC("TR_EndExplosion2(B)");
    int value = 7;
    CHECK(scripts.GetManualTrigger(name, value) == 0 && value == 0);
    // a name the level does not define becomes a manual trigger the scripts set
    auto first = scripts.CreateNamedTrigger(name);
    auto second = scripts.CreateNamedTrigger(name);
    CHECK(first.e && second.e);
    int fired = 0;
    scripts.CreateScriptAction(nullptr, 1, [&fired] { ++fired; return 0; }, first);
    scripts.CreateScriptAction(nullptr, 2, [] { return 1; }, second);
    scripts.Activate();
    scripts.Update(.02f);
    CHECK(scripts.GetManualTrigger(name, value) == 2 && value == 0 && fired == 0);
    CHECK(scripts.SetManualTrigger(true, name) == 2);
    CHECK(scripts.GetManualTrigger(name, value) == 2 && value == 2);
    scripts.Update(.02f);
    scripts.Update(.02f);
    CHECK(fired == 1);
    // a level trigger of the name resolves to the level's own
    scripts.AddManualTrigger({CalcStrCRC("TR_Level"), true});
    auto level = scripts.CreateNamedTrigger(CalcStrCRC("TR_Level"));
    CHECK(level.e && level.e->Evaluate());
    scripts.Reset();
}

void testBoxTrigger() {
    auto& scripts = *CScriptManager::Get();
    auto& ai = *fsw::game::CAIManager::Get();
    scripts.Reset();
    ai.Reset();

    fsw::game::LevelTriggerBox region;
    region.nameCrc = CalcStrCRC("test_exit");
    region.selectorCrc = CalcStrCRC("BOTH_FIRE_TEAMS");
    region.halfX = 1.0f;
    region.halfZ = 2.0f;
    region.transform.m[0][0] = 0.0f;
    region.transform.m[0][2] = 1.0f;
    region.transform.m[2][0] = -1.0f;
    region.transform.m[2][2] = 0.0f;
    region.transform.m[3][0] = 10.0f;
    region.transform.m[3][2] = -5.0f;
    scripts.AddTriggerBox(region);

    CBoxTrigger trigger(region.nameCrc);
    CHECK(trigger.PointInside({12.0f, 50.0f, -4.0f}));
    CHECK(!trigger.PointInside({10.0f, 0.0f, -3.9f}));
    CHECK(trigger.CircleInside({12.2f, 0.0f, -5.0f}, 0.3f));
    CHECK(!trigger.CircleInside({12.25f, 0.0f, -3.75f}, 0.3f));
    CHECK(!CBoxTrigger(0).Update(0.02f));
    auto* cursor = game::CMovementCursor::Get();
    cursor->SetWorld(nullptr);
    auto* hud = game::CHUDCmd::Get();
    const int oldTeam = hud->currTeam;
    hud->currTeam = 1;
    game::CMovementCursor move;
    move.loc.pos = {10, 0, -5};
    scripts.movementRestricted = true;
    CHECK(!move.IsAtValidPos());
    move.valid = true;
    CHECK(move.IsAtValidPos());
    scripts.movementRules[0] = {move.type, 0};
    CHECK(!move.IsAtValidPos());
    scripts.movementRules[0].box = region.nameCrc;
    CHECK(move.IsAtValidPos());
    move.loc.pos.z = -3;
    CHECK(!move.IsAtValidPos());
    hud->currTeam = 2;
    CHECK(move.IsAtValidPos());
    scripts.movementRules[1] = {move.type + 1, region.nameCrc};
    move.loc.pos.z = -5;
    CHECK(!move.IsAtValidPos());
    hud->currTeam = 3;
    CHECK(!move.IsAtValidPos());
    scripts.movementRestricted = false;
    CHECK(move.IsAtValidPos());
    hud->currTeam = oldTeam;
    cursor->SetSavePoint(region.nameCrc);
    CHECK(cursor->SavePointBox() == region.nameCrc);
    CHECK(cursor->AtSavePoint({12, 0, -5}));
    CHECK(!cursor->AtSavePoint({13, 0, -5}));
    cursor->saveExpansion = 2;
    CHECK(cursor->AtSavePoint({24.9f, 90, -5}));
    CHECK(!cursor->AtSavePoint({25, 0, -5}));
    cursor->SetSavePoint(0);
    CHECK(cursor->SavePointBox() == 0);
    CHECK(!cursor->AtSavePoint({10, 0, -5}));
    CHECK(cursor->saveExpansion == 0);
    int entered = 0;
    cursor->AddCinemaTrigger(region.nameCrc, [&](int team) {
        entered = team;
        cursor->RemoveCinemaTrigger(region.nameCrc);
    });
    CHECK(!cursor->StartCinemaAt({13, 0, -5}, 1));
    CHECK(cursor->StartCinemaAt({10, 0, -5}, 2));
    CHECK(entered == 2);
    CHECK(!cursor->StartCinemaAt({10, 0, -5}, 1));

    fsw::game::CSoldier alpha, bravo;
    alpha.lodPos = {10.0f, 0.0f, -5.0f};
    bravo.lodPos = {13.0f, 0.0f, -5.0f};
    alpha.collBones[0].radius = bravo.collBones[0].radius = 0.3f;
    auto* first = ai.NewSoldier(CalcStrCRC("test_alpha"), &alpha, 4, 0);
    auto* second = ai.NewSoldier(CalcStrCRC("test_bravo"), &bravo, 4, 0);
    first->actorFlags |= 2;
    second->actorFlags |= 2;
    ai.AddUSSoldier(first, fsw::game::kTeam0);
    ai.AddUSSoldier(second, fsw::game::kTeam1);
    const uint32_t start = CalcStrCRC("Start"), stop = CalcStrCRC("Stop");
    scripts.AddManualTrigger({start, false});
    scripts.AddManualTrigger({stop, false});
    game::LevelData zones;
    zones.noGo.push_back({region.nameCrc, 0, true, true, {}, {}});
    zones.noGo.push_back({region.nameCrc, 0, false, false, {{start}, {stop, 3}}, {stop}});
    zones.noGo.push_back({region.nameCrc, 1, false, true, {{CalcStrCRC("Missing"), 1}}, {}});
    scripts.BindCursorTriggers(zones);
    cursor->loc.pos = alpha.lodPos;
    scripts.Update(0.02f);
    CHECK(!cursor->NoGoAt(alpha.lodPos));
    scripts.Update(0.02f);
    cursor->DetermineEnviron();
    CHECK(cursor->type == game::CMovementCursor::kTypePermNoGo && !cursor->NoGoAt(bravo.lodPos));
    scripts.SetManualTrigger(true, start);
    scripts.Update(0.02f);
    cursor->DetermineEnviron();
    CHECK(cursor->type == game::CMovementCursor::kTypeTempNoGo);
    game::MCommandOrder blocked;
    blocked.pos = alpha.lodPos;
    hud->teamFlags[1] = 5;
    ai.HandleCommandOrder(blocked);
    CHECK(hud->teamFlags[1] == 4 && ai.Actions().empty());
    hud->teamFlags[1] = 0;
    scripts.SetManualTrigger(true, stop);
    scripts.Update(0.02f);
    scripts.Update(0.02f);
    cursor->DetermineEnviron();
    CHECK(cursor->type == game::CMovementCursor::kTypePermNoGo);
    cursor->RemoveNoGo(region.nameCrc, true);
    CHECK(!cursor->NoGoAt(alpha.lodPos));
    // An online guest's scripts register in the local (player two) context; the host's order, dispatched in player
    // one's scope, meets the same zone (one set of mission areas per machine, as the host's own machine has).
    coop::Configure(coop::Mode::Online, coop::Player::Two);
    game::CMovementCursor::Get()->AddNoGo({region.nameCrc, 0, true, false});
    {
        coop::PlayerScope host(coop::Player::One);
        CHECK(game::CMovementCursor::Get()->NoGoAt(alpha.lodPos));
        hud->teamFlags[1] = 5;
        ai.HandleCommandOrder(blocked);
        CHECK(ai.Actions().empty());
        hud->teamFlags[1] = 0;
    }
    game::CMovementCursor::Get()->RemoveNoGo(region.nameCrc, true);
    coop::Configure(coop::Mode::Solo);
    CHECK(!cursor->NoGoAt(alpha.lodPos));
    // Chapter6_2's G_CharlieNoGo: AddTempNoGoTrigger(box, cinematic, true, true) stops only team 3's orders
    game::CMovementCursor::NoGo charlie{region.nameCrc, CalcStrCRC("G_CharlieNoGo"), false, true};
    charlie.charlieOnly = true;
    cursor->AddNoGo(charlie);
    CHECK(!cursor->NoGoAt(alpha.lodPos) && !cursor->NoGoAt(alpha.lodPos, false));
    CHECK(cursor->NoGoAt(alpha.lodPos, true) && cursor->NoGoAt(alpha.lodPos, true)->cinematic == charlie.cinematic);
    cursor->team = 3;
    cursor->DetermineEnviron();
    CHECK(cursor->type == game::CMovementCursor::kTypeTempNoGo);
    cursor->team = 1;
    cursor->DetermineEnviron();
    CHECK(cursor->type != game::CMovementCursor::kTypeTempNoGo);
    cursor->RemoveNoGo(region.nameCrc, false);
    CHECK(!trigger.Update(0.02f));
    bravo.lodPos.x = 11.0f;
    CHECK(trigger.Update(0.02f));
    bravo.bodyState = 4;
    CHECK(!trigger.Update(0.02f));

    // Two boxes with the same selector use different geometry. The
    // first only contains Alpha, the second can contain both teams.
    auto narrow = region;
    narrow.nameCrc = CalcStrCRC("test_narrow");
    narrow.halfZ = 0.5f;
    scripts.AddTriggerBox(narrow);
    auto small = CreateTrigger<CBoxTrigger>(narrow.nameCrc);
    auto wide = CreateTrigger<CBoxTrigger>(region.nameCrc);
    auto* smallBox = static_cast<CBoxTrigger*>(small.get());
    auto* wideBox = static_cast<CBoxTrigger*>(wide.get());
    smallBox->AddUpdateRef();
    wideBox->AddUpdateRef();
    scripts.Update(.02f);
    CHECK(!wideBox->Evaluate() && wideBox->entity == first && wideBox->enteredTeam == 1);
    bravo.bodyState = 0;
    scripts.Update(.02f);
    CHECK(!smallBox->Evaluate() && smallBox->entity == first && smallBox->enteredTeam == 1);
    CHECK(wideBox->Evaluate() && wideBox->entity == first && wideBox->enteredTeam == 2);
    first->actorFlags &= ~2u;
    scripts.Update(.02f);
    CHECK(!smallBox->Evaluate() && !smallBox->entity && smallBox->enteredTeam == 0);
    CHECK(!wideBox->Evaluate() && wideBox->entity == second && wideBox->enteredTeam == 2);
    first->actorFlags |= 2;
    // Direct updates after the pass must immediately see the live roster.
    CHECK(wideBox->Update(0) && wideBox->entity == first && wideBox->enteredTeam == 2);
    smallBox->RemUpdateRef();
    wideBox->RemUpdateRef();
    bravo.bodyState = 4;
    game::CMovementCursor medical;
    auto* previous = hud->viewed;
    hud->viewed = first;
    medical.loc.pos = bravo.lodPos;
    medical.DetermineCursorType();
    CHECK(medical.deadOrInjured == second);
    auto* root = second->team;
    second->team = nullptr;
    medical.DetermineCursorType();
    CHECK(!medical.deadOrInjured);
    medical.scriptedCasualty = second;
    medical.DetermineCursorType();
    CHECK(medical.deadOrInjured == second);
    second->team = root;
    second->flags98 |= 0x80;
    medical.DetermineCursorType();
    CHECK(!medical.deadOrInjured);
    hud->viewed = previous;
    ai.Reset();
    scripts.Reset();
}

// Compare the expression pass with live scans, including an unteamed
// actor beyond the sight list limit and selectors that match no one.
void testBoxTargets() {
    auto& scripts = *CScriptManager::Get();
    auto& ai = *game::CAIManager::Get();
    scripts.Reset();
    ai.Reset();
    game::CSoldier body;
    body.lodPos = {0, 0, 0};
    body.collBones[0].radius = .3f;
    const auto named = CalcStrCRC("named_target");
    auto* actor = ai.NewSoldier(named, &body, 0, 1);
    actor->actorFlags |= 2;
    ai.AddSoldier(actor, 0);
    for (unsigned i = 0; i < 128; ++i) ai.AddSoldier(ai.NewSoldier(i, nullptr, 0, 1), 0);

    std::vector<CTrigger> boxes;
    for (auto selector : {named, CalcStrCRC("TF_OPFORS"), CalcStrCRC("TF_CIVILIANS"), CalcStrCRC("missing")}) {
        for (float x : {0.f, 10.f}) {
            game::LevelTriggerBox region;
            region.nameCrc = uint32_t(boxes.size() + 1);
            region.selectorCrc = selector;
            region.halfX = region.halfZ = 1;
            region.transform.m[3][0] = x;
            scripts.AddTriggerBox(region);
            boxes.push_back(CreateTrigger<CBoxTrigger>(region.nameCrc));
            boxes.back().get()->AddUpdateRef();
        }
    }
    for (float x : {0.f, 10.f}) {
        body.lodPos.x = x;
        scripts.Update(.02f);
        CHECK(scripts.GetHumanTargetList().size() == 128);
        CHECK(boxes[0].get()->Evaluate() == (x == 0));
        CHECK(boxes[3].get()->Evaluate() == (x == 10));
        CHECK(!boxes[4].get()->Evaluate() && !boxes[5].get()->Evaluate());
        for (const auto& handle : boxes) {
            auto* box = static_cast<CBoxTrigger*>(handle.get());
            const auto* entity = box->entity;
            const int team = box->enteredTeam;
            const bool inside = box->Evaluate();
            CHECK(box->Update(0) == inside && box->entity == entity && box->enteredTeam == team);
        }
    }
    scripts.Reset();
    ai.Reset();
}

void testCursorLocator() {
    using Trigger = fsw::script::CCursorLocatorTrigger;
    const Trigger::Slots goal{{{0, 0, 0}, {1, 0, 0}, {2, 0, 0}, {3, 0, 0}}};
    auto preview = goal;
    preview[2].y = 10;
    preview[3].z = 0.25f;
    CHECK(Trigger::Matches(goal, preview, 0.0625f));
    preview[3].z = 0.26f;
    CHECK(!Trigger::Matches(goal, preview, 0.0625f));
    preview = goal;
    std::swap(preview[0], preview[1]);
    CHECK(!Trigger::Matches(goal, preview, 0.0625f));
    Trigger missing(nullptr, 1.0f);
    CHECK(!missing.Update(0.3f));
}

void testActorLocator() {
    using namespace fsw::game;
    CSpawnLocator locator;
    locator.pos = {1.0f, 2.0f, 3.0f};
    CSoldier soldier;
    soldier.curPos = {8.0f, 2.0f, 3.0f};
    soldier.lodPos = {1.5f, 12.0f, 3.0f};
    CAISoldier actor;
    actor.body = actor.human = &soldier;
    CLocatorTrigger arrived(&locator, &actor, 0.5f);

    auto* settings = CSettings::Get();
    const uint32_t savedLevel = settings->levelCRC;
    settings->levelCRC = CalcStrCRC("locator_test");
    CHECK(arrived.Update(0.0f));
    locator.pos = {};
    CHECK(arrived.Update(0.0f));
    soldier.lodPos.z += 0.1f;
    CHECK(!arrived.Update(0.0f));
    soldier.lodPos.z = 3.0f;
    soldier.bodyState = 4;
    CHECK(!arrived.Update(0.0f));
    settings->levelCRC = CSettings::s_TrainingCRC;
    CHECK(arrived.Update(0.0f));
    actor.body = nullptr;
    CHECK(!arrived.Update(0.0f));
    settings->levelCRC = savedLevel;
}

int main(int argc, char** argv) {
    if (argc > 1 && std::strcmp(argv[1], "--data") == 0) {
        const int r = dataTests();
        if (r == 77) return 77;
        std::printf("script_tests --data: %d checks, %d failures\n", g_checks, g_failures);
        return g_failures;
    }
    testExpressions();
    testHumanActivation();
    testScriptTargets();
    testDownTrigger();
    testLessonFiveProtection();
    testLessonCheckpoint();
    testCarryCheckpoint();
    testCameraCheckpoint();
    testThirdAssetCheckpoint();
    testInactiveLessons();
    testTrainingFailure();
    testActions();
    testSavePointRange();
    testCasualties();
    testUnsafeGrenade();
    testLocks();
    testCin();
    testOrator();
    testScriptCoverOrder();
    testPatrol();
    testGrenadeDetect();
    testSelectionGesture();
    testVoiceSubscribers();
    testSightingVoice();
    testVoiceSubscriberCinematic();
    testFixedCinemaCamera();
    testCinemaShake();
    testCinemaVariants();
    testCinemaTracking();
    testCinemaConditionalRows();
    testCinemaControls();
    testCinemaSeat();
    testCinemaRadioWait();
    testCinemaArrival();
    testCinemaAid();
    testMovieBorders();
    testCineractiveInvincibleCast();
    testQueuedLessonLines(1, &Lesson1::Lesson1Event51, "vo_tutorial_lesson1_pl_35", "vo_tutorial_lesson1_pl_36");
    testQueuedLessonLines(4, &Lesson4::Lesson4Event18, "vo_tutorial_lesson4_pl_8", "vo_tutorial_lesson4_pl_9");
    testCineractiveEveryCall();
    testNPCScriptSetup();
    testLevelRecords();
    testHud();
    testObjectives();
    testCompass();
    testDesignators();
    testGPS();
    testActorActions();
    testMoveActionDoneTrigger();
    testTakeCoverButton();
    testCancelMoveSignal();
    testHaltOrder();
    testCursorLocator();
    testActorLocator();
    testBoxTrigger();
    testBoxTargets();
    testNamedTriggers();
    for (bool event : {false, true}) {
        testCinemaTeamVariant(true, event);
        testCinemaTeamVariant(false, event);
    }
    testCheckpointActions();
    testTechnicalCrew();
    testTeleport();
    testCheckpointListeners();
    testCheckpointPatrol();
    testCheckpointInventory();
    testCompletedScenes();
    testPhysicsTrigger();
    testAnimatedPropGate();
    testScriptedFlights();
    testCursorCinemaGate();
    testConditionalDeactivate();
    testActorChange();
    testLossOverride();
    testStationActivation();
    testCasevacCheckpoint();
    testChapterOneCover();
    testChapterTwoOpening();
    testChapterThreeOpening();
    testAircraftAnimAction();
    testRangerLanding();
    testRadioReports();
    testDormantBehaviors();
    testSilentObjective();
    testCrashApproach();
    testChapterFiveOpening();
    testGeneralPickup();
    testCivilianDown();
    testScriptedDown();
    testCivilianSpawn();
    testHostagePauses();
    testBridgePauses();
    testCampaignExit();
    testConvoyOpening();
    testPalaceOpening();
    testHangarAnimationGates();
    std::printf("script_tests: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures;
}
