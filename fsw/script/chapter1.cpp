// chapter1.rel, opening missions. Script callbacks use the chapter-local CIN table.
#include "script/chapter1.h"
#include "script/checkpoint.h"
#include "sound/sound_engine.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string_view>


#include "game/hud_cmd.h"
#include "game/inven.h"
#include "game/weapon.h"
#include "mmi/system.h"
#include "ui/profile.h"

#include "effects/particles.h"
#include "game/ai.h"
#include "game/ai_actions.h"
#include "game/cinematic.h"
#include "game/objective_manager.h"
#include "game/objects.h"
#include "game/movement_cursor.h"
#include "game/pc_options.h"
#include "interface/crc.h"
#include "script/training.h"
#include "script/triggers.h"
#include "ui/shell.h"

namespace fsw::script {
namespace {
constexpr uint32_t kAlpha = 0x61404271, kBravo = 0x65815fc6;

// CMissionScript::RegisterCasevac 0x2e4298 as Chapter1_1::OnObjective0 0x1e30e80 / OnCinematic 0x1e31230 /
// OnAfterSquadRendezvous 0x1e32870 and Chapter1_2::Setup 0x1e2c518 / OnMedTruck 0x1e2eed8 call it: MEDIC1 and the
// supply prop (Chapter1_1 registers TR_CASEVAC_0 only when its crate exists)
void RegisterCasevac(const char* box, const char* prop) {
    auto* supply = game::CPropManager::Get()->FindGenericProp(CalcStrCRC(prop));
    if (!supply && std::string_view(box) == "TR_CASEVAC_0") return;
    game::CMovementCursor::RegisterCasevac(CalcStrCRC(box), FindEntityByName("MEDIC1"), supply);
}

class Chapter1_1 final : public CMissionScript {
public:
    const char* Name() const override { return "Chapter1_1Script"; }

    // 0x1e2ff98. The first visit offers to save the unlocked Extras entry.
    void OnActivate(bool on) override {
        if (!on) return;
        const bool report = SelectedReportSlot() >= 0;
        if (ResumeCheckpoint(Checkpoint::Kilo)) {
            Setup();
            SetupCasualties();
            if (!report) {
                WatchCover();
                WatchCourtyard();
                RegisterCasevac("TR_CASEVAC_0", "CASEVAC01_Supply_inst");
                BeginHold();
            }
            CScriptManager::Get()->LockAll(false);
            FadeSet(0);
            MMI::BootLog("Chapter1_1: resumed %s", report ? "report" : "Kilo");
            return;
        }
        if (UnlockBonus(6)) SaveProfileWithPrompt(CalcStrCRC("menu.InGame.UnlockBonus"));
        StartMovie("FSWINTRO.stream");
    }

    // Chapter1_1::LoadSave 0x1e30568 delegates to the base. On the PS2 ACTS
    // restores only the live callbacks. These chapter actions were created
    // after activation, so rebind the current wait from the saved manual
    // triggers without replaying the Bradley arrival or the courtyard rewards.
    void ResumeReport(bool hasCasevacs) override {
        if (!hasCasevacs) RegisterCasevac("TR_CASEVAC_0", "CASEVAC01_Supply_inst");
        auto* scripts = CScriptManager::Get();
        const auto* done = scripts->FindLevelTrigger(CalcStrCRC("TR_CourtyardCinemaOver"));
        if (!done || !done->Evaluate()) {
            WatchCourtyard();
            return;
        }
        if (!hasCasevacs) RegisterCasevac("TR_CASEVAC_1", "VH_M923_02_inst");
        const auto* rendezvous = scripts->FindLevelTrigger(CalcStrCRC("TR_Perm_Objective_6_active"));
        if (rendezvous && rendezvous->Evaluate()) WatchBradley();
    }

    bool Setup() override {
        static constexpr struct { const char* locator; const char* key; } objectives[] = {
            {"LC_Objective_0", "FollowPL"}, {"LC_Objective_1", "GetDriver"},
            {"LC_Objective_2", "HoldTheFort"}, {"LC_Objective_3", "Rendezvous"},
            {"LC_Objective_4", "MachineGun"}, {"VH_Bradley_01", "MeetBradley"},
        };
        for (const auto& objective : objectives) {
            const auto* l = CScriptManager::Get()->GetSpawnLocator(objective.locator);
            const auto crc = CalcStrCRC(objective.locator);
            auto* manager = game::CObjectiveManager::Get();
            char description[96], brief[96];
            std::snprintf(description, sizeof description, "script.chapter1_1.OBJ_%s", objective.key);
            std::snprintf(brief, sizeof brief, "script.chapter1_1.OBJ_Short_%s", objective.key);
            if (l) manager->AddObjective(crc, &l->pos, CalcStrCRC(description), CalcStrCRC(brief));
            else manager->AddObjectObjective(crc, nullptr, CalcStrCRC(description), CalcStrCRC(brief));
        }
        leader = FindEntityByName("PlatoonLeader");
        return CMissionScript::Setup();
    }

    // OnMovieDone 0x1e30060, OnIntro 0x1e30588.
    void OnMovieDone() override {
        FadeSet(1);
        FadeIn(0.2f);
        auto* scripts = CScriptManager::Get();
        // the HUD state of every local view (split screen: both cursors)
        coop::ForEachView([&] { game::CMovementCursor::Get()->scriptedCasualty = FindEntityByName("NPCSoldier3"); });
        scripts->LockAll(true);
        for (int id : {0x1d, 0x1e, 0x1f}) scripts->LockInput(id, false);
        CreateAction(&Chapter1_1::OnKillCiv, "Chapter1_1::OnKillCiv",
                     scripts->CreateNamedTrigger(CalcStrCRC("TR_AlleyCiv_heartattack")));
        CMissionScript::OnActivate(true);
        WatchCover();
        MoveAndPath(leader, scripts->GetSpawnLocator("LC_PlatoonLeader_move0"), 1, 3);
        Play("C_ChapterOne_FirstMove", true);
        CreateAction(&Chapter1_1::OnDoneFirstMove, "Chapter1_1::OnDoneFirstMove", !CreateTrigger<CBusyTrigger>(leader));
    }

private:
    game::CAISoldier* leader = nullptr;
    CTrigger barn;
    game::CAISoldier* driver = nullptr;

    // 0x1e33010: the alley civilian's heart attack, cue 0x1ad182d3 on a temporary 3D source at CV_AlleyCiv
    int OnKillCiv() {
        if (auto* civ = FindEntityByName("CV_AlleyCiv"))
            CSoundEngine::Get()->PlayControlledAt(0x1ad182d3u, -1, civ->GetWorldPos());
        return 0;
    }

    void Play(const char* name, bool cinematic) {
        game::CCinematicManager::Get()->StartCinematic(FindCharacterByRole(4, kAlpha), CalcStrCRC(name),
                                                       false, cinematic, nullptr, 1.0f, true, true);
    }

    // 0x1e307c8. Send Bravo on as soon as the platoon leader finishes the first move.
    int OnDoneFirstMove() {
        auto* scripts = CScriptManager::Get();
        scripts->LockAll(false);
        scripts->SetManualTrigger(true, CalcStrCRC("TR_Perm_Objective_1_active"));
        auto* ai = game::CAIManager::Get();
        const auto* dest = scripts->GetSpawnLocator("LC_Bravo_move0");
        auto* team = ai->GetTeamByCRC(kBravo);
        if (team && dest) {
            game::CAIManager::ActionData order;
            order.pos = dest->pos;
            order.flags = 1;
            ai->SetupAction(team, &order);
        }
        game::CObjectiveManager::Get()->ActivateObjective(CalcStrCRC("LC_Objective_0"), true);
        CreateAction(&Chapter1_1::OnSecondMove, "Chapter1_1::OnSecondMove",
                     !CreateTrigger<CBusyTrigger>(FindCharacterByRole(4, kBravo)));
        CreateAction(&Chapter1_1::OnAtBarn, "Chapter1_1::OnAtBarn",
                     CreateTrigger<CBoxTrigger>(CalcStrCRC("TR_Objective_0")));
        Reminder(30);
        Play("I_TemporaryPLOpener", false);
        CreateAction(&Chapter1_1::OnReadyToMove, "Chapter1_1::OnReadyToMove", CreateTrigger<CCinematicTrigger>(0u));
        return 0;
    }

    void Reminder(float seconds) {
        CreateAction(&Chapter1_1::OnBarnIncidental, "Chapter1_1::OnBarnIncidental",
                     CreateTrigger<CTimerTrigger>(seconds, false, true, false));
    }

    int OnBarnIncidental() {
        Play("I_ChapterOne_GetToBarn", false);
        Reminder(180);
        return 0;
    }

    int OnAtBarn() {
        KillAction(&Chapter1_1::OnBarnIncidental, "Chapter1_1::OnBarnIncidental", true);
        return 0;
    }

    int OnReadyToMove() {
        const CPath* path = CScriptManager::Get()->GetPath("PA_PlatoonLeader_move1");
        if (!leader || !path || path->locators.empty()) return 0;
        std::vector<scene::Vec3> points;
        for (const auto& loc : path->locators) points.push_back(loc.pos);
        const auto& dir = path->locators.back().dir;
        HumanKillAIActions(leader);
        auto move = std::make_unique<game::CAISoldierMoveAction>();
        if (move->Setup(*leader, points, {dir.x, 0, dir.z}, 1, 3, nullptr, 0, 0, false))
            game::CAIManager::Get()->AddAction(std::move(move), true);
        return 0;
    }

    int OnSecondMove() {
        CreateAction(&Chapter1_1::AfterSecondMove, "Chapter1_1::AfterSecondMove",
                     !CreateTrigger<CBusyTrigger>(FindCharacterByRole(4, kBravo)));
        return 0;
    }

    int AfterSecondMove() {
        WatchCourtyard();
        const uint32_t box = CalcStrCRC("TR_Objective_0");
        barn = CreateTrigger<CBoxTrigger>(box);
        CreateAction(&Chapter1_1::OnObjective0, "Chapter1_1::OnObjective0", barn);
        game::CMovementCursor::Get()->AddCinemaTrigger(box, [this](int team) {
            // MActionSetupFailed 0x1e32f98. The order itself may trigger the
            // briefing before anyone has physically reached the box.
            KillAction(&Chapter1_1::OnObjective0, "Chapter1_1::OnObjective0", true);
            StartBriefing(team);
        });
        return 0;
    }

    int OnObjective0() {
        StartBriefing(static_cast<CBoxTrigger*>(barn.get())->enteredTeam);
        return 0;
    }

    // 0x1e30e80
    void StartBriefing(int team) {
        auto* scripts = CScriptManager::Get();
        scripts->SetManualTrigger(false, CalcStrCRC("TR_Perm_Objective_1_active"));
        scripts->SetManualTrigger(true, CalcStrCRC("TR_Perm_Objective_2_active"));
        auto* objectives = game::CObjectiveManager::Get();
        objectives->DeActivateObjective(CalcStrCRC("LC_Objective_0"));
        auto* squad = game::CAIManager::Get()->GetTeamFromUI(team);
        if (squad) game::CCinematicManager::Get()->StartCinematic(squad->leader, CalcStrCRC("C_ChapterOne_PLFirstOrders"),
                                                                  false, true, nullptr, 1.0f, true, true);
        objectives->DeActivateAllObjectives();
        objectives->ActivateObjective(CalcStrCRC("LC_Objective_1"), true);
        game::CMovementCursor::Get()->RemoveCinemaTrigger(CalcStrCRC("TR_Objective_0"));
        driver = FindEntityByName("NPCSoldier3");
        if (driver && driver->human) {
            const auto station = CalcStrCRC("TR_CASEVAC_0");
            RegisterCasevac("TR_CASEVAC_0", "CASEVAC01_Supply_inst");
            auto pickup = CreateTrigger<CPickUpTrigger>(driver->human);
            CreateAction(&Chapter1_1::OnAtDownedDriver, "Chapter1_1::OnAtDownedDriver", pickup);
            CreateAction(&Chapter1_1::OnBackToCasevac, "Chapter1_1::OnBackToCasevac",
                         pickup && CreateTrigger<CBoxTrigger>(station));
            CreateAction(&Chapter1_1::OnCasevacWounded, "Chapter1_1::OnCasevacWounded",
                         CreateTrigger<CCasevacTrigger>(driver));
        }
    }

    // 0x1e316a8
    int OnAtDownedDriver() {
        auto* objectives = game::CObjectiveManager::Get();
        objectives->DeActivateAllObjectives();
        objectives->ActivateObjective(CalcStrCRC("LC_Objective_0"), true);
        // IHateWaiting 0x2ef420 is zero in PAL play. The pickup exchange
        // queues behind any remaining briefing lines with Alpha's leader.
        Play("I_ChapterOne_Driver", false);
        driver->flags98 |= 0x80;  // no longer eligible for the pickup cursor
        const auto* carrier = driver->human->carrier;
        if (carrier && carrier->aiSoldier && carrier->aiSoldier->team) {
            const bool alpha = carrier->aiSoldier->team->crc == kAlpha;
            CScriptManager::Get()->SetManualTrigger(true, CalcStrCRC(alpha ? "TR_AlphaSavedDriver" : "TR_BravoSavedDriver"));
        }
        return 0;
    }

    // 0x1e31560
    int OnBackToCasevac() {
        Play("I_ChapterOne_BravoAllClear", false);
        return 0;
    }

    // 0x1e31988
    int OnCasevacWounded() {
        CScriptManager::Get()->SetManualTrigger(true, CalcStrCRC("TR_DriverSafe"));
        auto* body = driver->human;
        // The CASEVAC action has already put the driver down (MAICASEVAC fired the trigger). The cinematic's actor is
        // the soldier TR_BiggerThanCASEVAC0 last saw: a member of the team that brought him in.
        game::CAITeam* team = nullptr;
        const CBoxTrigger around(CalcStrCRC("TR_BiggerThanCASEVAC0"));
        for (const auto crc : {kAlpha, kBravo}) {
            auto* candidate = game::CAIManager::Get()->GetTeamByCRC(crc);
            if (candidate && !team &&
                std::any_of(candidate->soldiers.begin(), candidate->soldiers.end(),
                            [&](const game::CAISoldier* s) { return around.PointInside(s->GetFeetPos()); }))
                team = candidate;
        }
        if (!team) team = game::CAIManager::Get()->GetTeamByCRC(kAlpha);
        // The patient stays in the world. Approach from the feet, facing
        // along the head axis (0x1e31988).
        auto* medic = FindEntityByName("MEDIC1");
        if (medic && medic->body) {
            auto axis = body->GetHeadPos() - driver->GetFeetPos();
            axis.y = 0;
            const auto facing = scene::Normalize(axis);
            const auto dest = driver->GetWorldPos() - facing * 1.73495f;
            auto path = std::make_unique<game::CAISoldierPathAction>();
            if (path->Setup(0, *medic, dest, facing, 1, game::CCivilian::Stand, 0, 0, false, nullptr, 0))
                game::CAIManager::Get()->AddAction(std::move(path), true);
            CreateAction(&Chapter1_1::OnMedicAid, "Chapter1_1::OnMedicAid", !CreateTrigger<CBusyTrigger>(medic));
        }
        game::CObjectiveManager::Get()->DeActivateAllObjectives();
        game::CCinematicManager::Get()->StartCinematic(team ? team->leader : nullptr, CalcStrCRC("C_ChapterOne_AlphaHoldsFort"),
                                                       false, true, nullptr, 1.0f, true, true);
        CreateAction(&Chapter1_1::OnCinema1Ended, "Chapter1_1::OnCinema1Ended", CreateTrigger<CCinematicTrigger>(0u));
        return 0;
    }

    // 0x1e31ff0, CCivilian::QueueCustomAnim 0x103778, stand to kneel.
    int OnMedicAid() {
        auto* medic = FindEntityByName("MEDIC1");
        if (auto* human = medic ? dynamic_cast<game::CCivilian*>(medic->body) : nullptr)
            human->QueueCustomAnim("civ_std_aid", game::CCivilian::Stand, game::CCivilian::Kneel, true, true);
        coop::ForEachView([] { game::CMovementCursor::Get()->scriptedCasualty = nullptr; });
        return 0;
    }

    // OnIntro 0x1e30588 combines the cover box (+0x1ec) with the
    // objective's manual trigger (+0x28c). Entering the area early does not count.
    void WatchCover() {
        auto active = CreateManualTrigger(false, true, CalcStrCRC("TR_Perm_Objective_3_active"));
        CreateAction(&Chapter1_1::OnStartWaitingForBradley, "Chapter1_1::OnStartWaitingForBradley",
                     CreateTrigger<CBoxTrigger>(CalcStrCRC("TR_Objective2_cover")) && active);
    }

    // OnCinema1Ended 0x1e320a0. Restore the same live conditions on
    // deployment from Kilo, without registering the completed save again.
    void BeginHold() {
        auto* scripts = CScriptManager::Get();
        scripts->LockInput(8, false);
        game::CObjectiveManager::Get()->ActivateObjective(CalcStrCRC("LC_Objective_2"), true);
        scripts->SetManualTrigger(false, CalcStrCRC("TR_Perm_Objective_2_active"));
        scripts->SetManualTrigger(true, CalcStrCRC("TR_Perm_Objective_3_active"));
        for (auto* vehicle : game::CAIManager::Get()->GetVehicleTargetList()) {
            if (vehicle->actorName == CalcStrCRC("VH_Bradley_01") || vehicle->actorName == CalcStrCRC("VH_Bradley_04"))
                vehicle->StopEffect();
        }
        scripts->SetManualTrigger(true, CalcStrCRC("TR_DriverSafe"));
        CreateAction(&Chapter1_1::OnBradleyShowUp, "Chapter1_1::OnBradleyShowUp",
                     CreateTrigger<CBoxTrigger>(CalcStrCRC("TR_Bradley01_SideStreet")));
    }

    // 0x1e32408
    int OnStartWaitingForBradley() {
        auto* scripts = CScriptManager::Get();
        scripts->SetManualTrigger(false, CalcStrCRC("TR_Perm_Objective_3_active"));
        scripts->SetManualTrigger(true, CalcStrCRC("TR_Perm_Objective_4_active"));
        return 0;
    }

    // 0x1e32350
    int OnBradleyShowUp() {
        game::CObjectiveManager::Get()->DeActivateAllObjectives();
        CreateAction(&Chapter1_1::OnFireRPG0, "Chapter1_1::OnFireRPG0",
                     !CreateTrigger<CBoxTrigger>(CalcStrCRC("TR_ThroneOfLies")));
        return 0;
    }

    // CMissionScript::FireRPG 0x2e35a8, CProjectileManager::FireRPG 0x191bf8.
    void FireRPG(const char* from, const char* to) {
        auto* scripts = CScriptManager::Get();
        const auto* start = scripts->GetSpawnLocator(from);
        const auto* end = scripts->GetSpawnLocator(to);
        if (start && end) ScriptFireRPG(start->pos, end->pos);
    }

    // 0x1e32458 and 0x1e32578. Both timers count during cinemas.
    int OnFireRPG0() {
        FireRPG("LC_RPG_Start_0", "LC_RPG_End_0");
        CreateAction(&Chapter1_1::OnFireRPG1, "Chapter1_1::OnFireRPG1",
                     CreateTrigger<CTimerTrigger>(3.0f, false, true, false));
        return 0;
    }

    int OnFireRPG1() {
        FireRPG("LC_RPG_Start_1", "LC_RPG_End_1");
        CreateAction(&Chapter1_1::OnStartRendezvousObjective, "Chapter1_1::OnStartRendezvousObjective",
                     CreateTrigger<CTimerTrigger>(3.0f, false, true, false));
        return 0;
    }

    // 0x1e32698
    int OnStartRendezvousObjective() {
        auto* objectives = game::CObjectiveManager::Get();
        objectives->DeActivateAllObjectives();
        objectives->ActivateObjective(CalcStrCRC("LC_Objective_3"), true);
        auto* scripts = CScriptManager::Get();
        scripts->SetManualTrigger(false, CalcStrCRC("TR_Perm_Objective_4_active"));
        scripts->SetManualTrigger(true, CalcStrCRC("TR_Perm_Objective_5_active"));
        RegisterSavePoint(this, CalcStrCRC("TR_SaveGame02"), Checkpoint::Report, "Yankee");
        scripts->SetManualTrigger(true, CalcStrCRC("TR_RocketFire"));
        return 0;
    }

    // AfterSecondMove 0x1e30c48. The second action needs just the
    // cinema's completion, even if the team has since left the box.
    CTrigger courtyard;
    void WatchCourtyard() {
        courtyard = CreateTrigger<CBoxTrigger>(CalcStrCRC("TR_StartCourtyard"));
        auto done = CreateManualTrigger(false, true, CalcStrCRC("TR_CourtyardCinemaOver"));
        CreateAction(&Chapter1_1::OnSquadRendezvous, "Chapter1_1::OnSquadRendezvous", courtyard && done);
        CreateAction(&Chapter1_1::OnAfterSquadRendezvous, "Chapter1_1::OnAfterSquadRendezvous", done);
    }

    // 0x1e32768
    int OnSquadRendezvous() {
        const int team = static_cast<CBoxTrigger*>(courtyard.get())->enteredTeam;
        auto* inventory = game::CInvenManager::Get();
        inventory->GetTeamInven(team)->SetQuantity(0, inventory->Template().GetQuantity(0));
        return 0;
    }

    // 0x1e32870
    int OnAfterSquadRendezvous() {
        RegisterCasevac("TR_CASEVAC_1", "VH_M923_02_inst");
        auto* objectives = game::CObjectiveManager::Get();
        objectives->DeActivateAllObjectives();
        objectives->ActivateObjective(CalcStrCRC("VH_Bradley_01"), true);
        auto* scripts = CScriptManager::Get();
        scripts->SetManualTrigger(false, CalcStrCRC("TR_Perm_Objective_5_active"));
        scripts->SetManualTrigger(true, CalcStrCRC("TR_Perm_Objective_6_active"));
        RegisterSavePoint(this, CalcStrCRC("TR_SaveGame03"), Checkpoint::Report, "Zulu");
        WatchBradley();
        return 0;
    }

    void WatchBradley() {
        CreateAction(&Chapter1_1::OnAtBradleyAtFirst, "Chapter1_1::OnAtBradleyAtFirst",
                     CScriptManager::Get()->CreateProximityTrigger(CalcStrCRC("TR_Bradley_proximity")));
    }

    // 0x1e32ac8
    int OnAtBradleyAtFirst() {
        auto* objectives = game::CObjectiveManager::Get();
        objectives->DeActivateAllObjectives();
        objectives->ActivateObjective(CalcStrCRC("LC_Objective_4"), true);
        auto* scripts = CScriptManager::Get();
        scripts->SetManualTrigger(false, CalcStrCRC("TR_Perm_Objective_6_active"));
        scripts->SetManualTrigger(true, CalcStrCRC("TR_Perm_Objective_7_active"));
        RegisterSavePoint(this, CalcStrCRC("TR_SaveGame03"), Checkpoint::Report, "Whisky");
        return 0;
    }

    // 0x1e320a0: RegisterSavePoint(TR_SaveGame01, true, "Kilo")
    int OnCinema1Ended() {
        BeginHold();
        RegisterSavePoint(this, CalcStrCRC("TR_SaveGame01"), Checkpoint::Kilo, "Kilo");
        return 0;
    }
};

class Chapter1_2 final : public CMissionScript {
public:
    const char* Name() const override { return "Chapter1_2Script"; }

    // Chapter1_2::Setup 0x1e2c518
    bool Setup() override {
        static constexpr struct { const char* locator; const char* key; } objectives[] = {
            {"LC_Objective01", "InitialCASEVAC"}, {"LC_Objective02a", "KillRPG2"},
            {"LC_Objective02b", "KillRPG3"}, {"LC_Objective02", "KillRPG"},
            {"LC_Objective03", "EstablishCASEVAC"}, {"LC_Objective04a", "Tankyard2"},
            {"LC_Objective4b", "Tankyard2"}, {"LC_Objective04", "Tankyard"},
            {"LC_Objective05", "KillTankyardRPG"},
        };
        for (const auto& objective : objectives) {
            const auto* l = CScriptManager::Get()->GetSpawnLocator(objective.locator);
            if (!l) continue;
            char description[96], brief[96];
            std::snprintf(description, sizeof description, "script.chapter1_2.OBJ_%s", objective.key);
            std::snprintf(brief, sizeof brief, "script.chapter1_2.OBJ_Short_%s", objective.key);
            game::CObjectiveManager::Get()->AddObjective(CalcStrCRC(objective.locator), &l->pos,
                                                         CalcStrCRC(description), CalcStrCRC(brief));
        }
        return CMissionScript::Setup();
    }

    // OnActivate 0x1e2c940
    void OnActivate(bool on) override {
        for (auto& f : fires) f.reset();
        if (!on) return;
        effectIndex = 1;
        firesStarted = false;
        rocketsFired = false;
        const bool resume = ResumeCheckpoint(Checkpoint::Oscar);
        if (resume) {
            Setup();
            SetupCasualties();
        }
        else CMissionScript::OnActivate(true);
        CreateAction(&Chapter1_2::OnBeginTankSequence, "Chapter1_2::OnBeginTankSequence",
                     CreateManualTrigger(false, true, CalcStrCRC("TR_StartShooting")));
        CreateAction(&Chapter1_2::OnBradleyFireRockets, "Chapter1_2::OnBradleyFireRockets",
                     CreateManualTrigger(false, true, CalcStrCRC("TR_BradleyFire")));
        CreateAction(&Chapter1_2::OnOpenDoors, "Chapter1_2::OnOpenDoors",
                     CreateTrigger<CBoxTrigger>(CalcStrCRC("TR_Doors")));
        CreateAction(&Chapter1_2::OnTankCinematic, "Chapter1_2::OnTankCinematic",
                     CreateTrigger<CBoxTrigger>(CalcStrCRC("TR_SendInTheTank")));
        SetObjective("LC_Objective01", nullptr, "TR_Perm_Objective_1_active");
        CreateAction(&Chapter1_2::OnStartObjective2a, "Chapter1_2::OnStartObjective2a",
                     CreateTrigger<CBoxTrigger>(CalcStrCRC("TR_Objective02a")));
        CreateAction(&Chapter1_2::OnStartObjective3, "Chapter1_2::OnStartObjective3",
                     CreateTrigger<CBoxTrigger>(CalcStrCRC("TR_Bradley_moved02")));
        RegisterCasevac("TR_CASEVAC_1", "VH_M923_02_inst");
        CreateAction(&Chapter1_2::OnRemoveCASEVAC, "Chapter1_2::OnRemoveCASEVAC",
                     CreateManualTrigger(false, true, CalcStrCRC("TRMan_CASEVACGoTime")) &&
                     !CreateTrigger<CBoxTrigger>(CalcStrCRC("TR_USNearCASEVAC1")));
        CreateAction(&Chapter1_2::OnMedTruck, "Chapter1_2::OnMedTruck",
                     CreateManualTrigger(false, true, CalcStrCRC("TR_SCR_HerMajesty_CinemaOver")));
        // CScriptManager::CreateTrigger("TR_OpeningOver"): the particles on it, OnWaitASec on its negation.
        // TR_OpeningOver is a manual trigger of the level whose only setter is BH_C_DeathFromAbove's tEndTrigger
        // (the Bradley cinematic C_ChapterTwo_DeathAbove after RPG2 is down). That clip ends in a PAUSE row, and its
        // PauseTrigger TR_DeathFromAbove_pause is BH_MissionSuccess's trigger: CWinBehavior::OnStop 0x2d8f20 loads
        // Chapter2_1 at the pause, so the clip never ends and the burning buildings never appear in a PAL run.
        const CTrigger openingOver = CScriptManager::Get()->CreateNamedTrigger(CalcStrCRC("TR_OpeningOver"));
        CreateAction(&Chapter1_2::OnActivateParticles, "Chapter1_2::OnActivateParticles", openingOver);
        if (resume) {
            OnDeactivateApaches();
            FadeSet(0);
            MMI::BootLog("Chapter1_2: resumed Oscar");
            return;
        }
        CreateAction(&Chapter1_2::OnWaitASec, "Chapter1_2::OnWaitASec",
                     !openingOver, 3.0f);
    }

    // OnActivateParticles 0x1e2f338 / CreateParticles 0x1e2da90: the burning buildings, fire_structure_large at
    // LC_Fire_Structure_Large_01 and fire_structure_medium at _02 and _03
    int OnActivateParticles() {
        if (firesStarted) return 0;  // (the Burning buildings option may have started them already)
        firesStarted = true;
        char name[32];
        for (int i = 1; i < 4; ++i) {
            std::snprintf(name, sizeof name, "LC_Fire_Structure_Large_0%d", i);
            if (const auto* l = CScriptManager::Get()->GetSpawnLocator(name))
                fires[i - 1] = effects::ParticleManager::Get()->CreateEffect(
                    CalcStrCRC(i == 1 ? "fire_structure_large" : "fire_structure_medium"), l->pos);
        }
        return 0;
    }

    // OnIntro 0x1e2d8b0, from CMissionScript::OnReturnControl after the intro camera is released.
    void OnIntro() override {
        game::CCinematicManager::Get()->StartCinematic(FindCharacterByRole(4, kAlpha),
            CalcStrCRC("C_ChapterTwo_BombsAway"), false, true, nullptr, 1.0f, true, true);
        CreateAction(&Chapter1_2::OnAutosave, "Chapter1_2::OnAutosave", CreateTrigger<CCinematicTrigger>(0u));
    }

    // World19 and earlier saved the two initial one-shot actions but lost the
    // changes they made to the truck's registration. Restore each consumed edge.
    void ResumeReport(bool hasCasevacs) override {
        if (hasCasevacs) return;
        const auto pending = CScriptManager::Get()->PendingActions();
        const auto consumed = [&](const char* name) {
            return std::find(pending.begin(), pending.end(), ActionCRC(name)) == pending.end();
        };
        if (consumed("Chapter1_2::OnRemoveCASEVAC")) OnRemoveCASEVAC();
        if (consumed("Chapter1_2::OnMedTruck")) OnMedTruck();
    }

    // LoadSave 0x1e2efe0 (before CMissionScript's): the Bradley's next missile carriage (+0x368) and whether it
    // fired (+0x5c8, read only by OnStop 0x1e2ed78, which nothing queues), so a save after the rockets does not fire
    // them again when TR_BradleyFire is set once more
    void LoadSave(CBitStream& stream, bool save) override {
        if (save) {
            stream.WriteBits(effectIndex, 32);
            stream.WriteBit(rocketsFired);
            return;
        }
        effectIndex = stream.Read32Bits();
        rocketsFired = stream.ReadBit();
        // Burning buildings: effects are not in a save, and every Chapter 2 save point (the autosave at the end of
        // the BombsAway opening, the Kilos) comes after the opening, so a loaded game burns again
        if (game::Options().burningBuildings) OnActivateParticles();
    }

private:
    void SetObjective(const char* locator, const char* previous = nullptr, const char* next = nullptr) {
        auto* objectives = game::CObjectiveManager::Get();
        objectives->DeActivateAllObjectives();
        objectives->ActivateObjective(CalcStrCRC(locator), true);
        auto* scripts = CScriptManager::Get();
        if (previous) scripts->SetManualTrigger(false, CalcStrCRC(previous));
        if (next) scripts->SetManualTrigger(true, CalcStrCRC(next));
    }

    // 0x1e2e7f0
    int OnStartObjective2a() {
        SetObjective("LC_Objective02a", "TR_Perm_Objective_1_active", "TR_Perm_Objective_2_active");
        CreateAction(&Chapter1_2::OnStartObjective2b, "Chapter1_2::OnStartObjective2b",
                     CreateTrigger<CBoxTrigger>(CalcStrCRC("TR_Objective02b")));
        return 0;
    }

    // 0x1e2e898
    int OnStartObjective2b() {
        SetObjective("LC_Objective02b");
        CreateAction(&Chapter1_2::OnStartObjective2, "Chapter1_2::OnStartObjective2",
                     CreateTrigger<CBoxTrigger>(CalcStrCRC("TR_Objective02")));
        return 0;
    }

    // 0x1e2e908
    int OnStartObjective2() {
        SetObjective("LC_Objective02", "TR_Perm_Objective_2_active", "TR_Perm_Objective_3_active");
        CreateAction(&Chapter1_2::OnStartObjective3, "Chapter1_2::OnStartObjective3",
                     CreateTrigger<CDownTrigger>(FindEntityByName("OP_Checkpoint_RPG")));
        return 0;
    }

    // 0x1e2e9b0. The vehicle may arrive before the team reaches the
    // last two boxes. Cancel those actions but keep the other arrival.
    int OnStartObjective3() {
        KillAction(&Chapter1_2::OnStartObjective2b, "Chapter1_2::OnStartObjective2b", true);
        KillAction(&Chapter1_2::OnStartObjective2, "Chapter1_2::OnStartObjective2", true);
        SetObjective("LC_Objective03", "TR_Perm_Objective_3_active", "TR_Perm_Objective_4_active");
        // 0x1e2ea38..40 pairs the two box handles at +0x470 and +0x5a0.
        CreateAction(&Chapter1_2::OnStartObjective4a, "Chapter1_2::OnStartObjective4a",
                     CreateTrigger<CBoxTrigger>(CalcStrCRC("TR_NATO_atCASEVAC")) &&
                     CreateTrigger<CBoxTrigger>(CalcStrCRC("TRCinematicTrigger")));
        return 0;
    }

    // 0x1e2c4e0 and 0x1e2eed8
    int OnRemoveCASEVAC() {
        game::CMovementCursor::UnregisterCasevac(CalcStrCRC("TR_CASEVAC_1"));
        return 0;
    }

    int OnMedTruck() {
        RegisterCasevac("TR_CASEVAC_2", "VH_M923_02_inst");
        return 0;
    }

    // 0x1e2ea70
    int OnStartObjective4a() {
        SetObjective("LC_Objective04a", "TR_Perm_Objective_4_active", "TR_Perm_Objective_5_active");
        CreateAction(&Chapter1_2::OnStartObjective4b, "Chapter1_2::OnStartObjective4b",
                     CreateTrigger<CBoxTrigger>(CalcStrCRC("TR_Objective04")));
        return 0;
    }

    // 0x1e2eb18
    int OnStartObjective4b() {
        SetObjective("LC_Objective4b", "TR_Perm_Objective_4_active", "TR_Perm_Objective_5_active");
        CreateAction(&Chapter1_2::OnStartObjective4, "Chapter1_2::OnStartObjective4",
                     CreateTrigger<CBoxTrigger>(CalcStrCRC("TR_Tankyard_spawn")));
        return 0;
    }

    // 0x1e2ec28 uses the stored +0x498 trigger, not the temporary
    // TR_RPG2Down handle created in the same routine.
    int OnStartObjective4() {
        SetObjective("LC_Objective04");
        CreateAction(&Chapter1_2::OnStartObjective6, "Chapter1_2::OnStartObjective6",
                     CreateTrigger<CBoxTrigger>(CalcStrCRC("TR_SendInTheTank")));
        return 0;
    }

    // 0x1e2f2a0
    int OnTankCinematic() {
        auto* prop = game::CPropManager::Get()->FindGenericProp(CalcStrCRC("VH_Tank_inst"));
        if (prop) prop->world->NodeAt(prop->node).flags &= ~2u;
        return 0;
    }

    // 0x1e2ed08
    int OnStartObjective6() {
        SetObjective("LC_Objective05", "TR_Perm_Objective_5_active", "TR_Perm_Objective_6_active");
        return 0;
    }

    game::CVehicle* Tank() const {
        return dynamic_cast<game::CVehicle*>(game::CPropManager::Get()->FindGenericProp(CalcStrCRC("VH_Tank_inst")));
    }

    uint32_t currentZone = 0;
    const game::CAISoldier* lastActor = nullptr;
    unsigned effectIndex = 1;  // +0x368
    bool rocketsFired = false;  // +0x5c8
    bool firesStarted = false;  // (port: OnActivateParticles once, with or without the Burning buildings option)
    // the fires are held like the original's handles: CParticleManager::Update kills an unheld effect whose stop time
    // is past 900 s, and these burn for 100000 s
    std::shared_ptr<effects::ParticleEffect> fires[3];

    // 0x1e2e500. The eleven independent boxes can overlap.
    int OnBeginTankSequence() {
        WatchExplosions();
        for (int i = 1; i <= 11; ++i) {
            char name[32];
            std::snprintf(name, sizeof name, "TRSafeZone%d", i);
            const auto zone = CalcStrCRC(name);
            if (CScriptManager::Get()->GetTriggerBox(zone)) WatchZone(zone);
        }
        return 0;
    }

    // OnEnterSafeZone 0x1e2dd40 and OnLeaveSafeZone 0x1e2e008.
    void WatchZone(uint32_t zone) {
        auto entered = CreateTrigger<CBoxTrigger>(zone);
        CScriptManager::Get()->CreateScriptAction(this, ActionCRC("Chapter1_2::OnEnterSafeZone"),
            [this, zone, entered] {
                currentZone = zone;
                if (auto* vehicle = Tank()) vehicle->StopEffect();
                CreateAction(&Chapter1_2::OnFireAtPlayer, "Chapter1_2::OnFireAtPlayer",
                             CreateTrigger<CTimerTrigger>(2.0f, false, true, false));
                CScriptManager::Get()->CreateScriptAction(this, ActionCRC("Chapter1_2::OnLeaveSafeZone"),
                    [this, zone] {
                        WatchZone(zone);
                        return 0;
                    }, !entered);
                return 0;
            }, entered);
    }

    // 0x1e2e1a0. The timer samples the most recently entered box.
    int OnFireAtPlayer() {
        CBoxTrigger area(currentZone);
        if (!area.Update(0)) return 0;
        auto* team = game::CAIManager::Get()->GetTeamFromUI(area.enteredTeam);
        if (!team) return 0;
        for (const auto* actor : team->soldiers) {
            if (!actor->body || actor->IsDeadOrKnockedOut() ||
                !area.CircleInside(actor->GetWorldPos(), actor->body->collBones[0].radius)) continue;
            lastActor = actor;
            if (auto* vehicle = Tank()) vehicle->PointFire(actor->GetWorldPos(), false);
            break;
        }
        return 0;
    }

    void WatchExplosions() {
        const auto origin = CalcStrCRC("VH_Tank");
        CreateAction(&Chapter1_2::OnReactToGrenade, "Chapter1_2::OnReactToGrenade",
                     CreateTrigger<CExplosionTrigger>(game::LevelExplosionTrigger{0, origin, 5, 2}) ||
                     CreateTrigger<CExplosionTrigger>(game::LevelExplosionTrigger{0, origin, 5, 0}));
    }

    // 0x1e2e730 and 0x1e2e670
    int OnReactToGrenade() {
        if (auto* vehicle = Tank()) vehicle->StopEffect();
        CreateAction(&Chapter1_2::OnResumeBMPAttack, "Chapter1_2::OnResumeBMPAttack",
                     CreateTrigger<CTimerTrigger>(7.0f, false, true, false));
        return 0;
    }

    int OnResumeBMPAttack() {
        if (auto* vehicle = Tank(); vehicle && lastActor) vehicle->PointFire(lastActor->GetWorldPos(), false);
        WatchExplosions();
        return 0;
    }

    // 0x1e2f0d0. The two positional cues originate on the vehicle.
    int OnOpenDoors() {
        auto* vehicle = Tank();
        auto* door = game::CPropManager::Get()->FindGenericProp(CalcStrCRC("M1_prp_RepairYardDoor_01_hvk_inst"));
        if (!vehicle || !door) return 0;
        door->ActivateDoorSprings(1000.f);
        const auto pos = vehicle->world->World(vehicle->node).Translation();
        for (const auto* cue : {"CinemaFX::ch1_2doorBlownOpen", "CinemaFX::ch1_2tankHitsDoor"})
            CSoundEngine::Get()->PlayControlledAt(CalcStrCRC(cue), -1, pos);
        return 0;
    }

    // 0x1e2e2f0. The third effect signals the level behavior.
    int OnBradleyFireRockets() {
        if (effectIndex >= 5) return 0;
        if (effectIndex == 3) CScriptManager::Get()->SetManualTrigger(true, CalcStrCRC("TR_BMP_Ready_To_Die"));
        auto* prop = game::CPropManager::Get()->FindGenericProp(CalcStrCRC("VH_bradley_01_inst"));
        auto* vehicle = Tank();
        if (prop && vehicle) {
            char name[32];
            std::snprintf(name, sizeof name, "MissileCarriage0%u", effectIndex);
            const int child = prop->world->Find(prop->node, CalcStrCRC(name));
            if (child >= 0)
                ScriptFireRPG(prop->world->World(child).Translation(),
                              vehicle->world->World(vehicle->node).Translation());
        }
        ++effectIndex;
        CreateAction(&Chapter1_2::OnBradleyFireRockets, "Chapter1_2::OnBradleyFireRockets",
                     CreateTrigger<CTimerTrigger>(1.3f, false, true, false));
        rocketsFired = true;
        return 0;
    }

    // 0x1e2d6c0
    int OnWaitASec() {
        CreateAction(&Chapter1_2::OnDeactivateApaches, "Chapter1_2::OnDeactivateApaches",
                     CreateTrigger<CCinematicTrigger>(0u));
        return 0;
    }

    // 0x1e2d9f8. QueueSaveRebootLoad 0x1ac9f0 runs after the script pass.
    int OnAutosave() {
        if (CurrentChapterUnlocked())
            CreateAction(&Chapter1_2::SaveOscar, "Chapter1_2::SaveOscar", CreateManualTrigger(true, true, 0));
        return 0;
    }

    int SaveOscar() {
        if (SaveCheckpoint(Checkpoint::Oscar)) MMI::BootLog("Chapter1_2: saved Oscar");
        return 0;
    }

    // 0x1e2f358
    int OnDeactivateApaches() {
        auto* props = game::CPropManager::Get();
        props->DeactivateAnimProp(CalcStrCRC("VH_air_Apache02_Chp2BombsAway"));
        props->DeactivateAnimProp(CalcStrCRC("VH_air_Apache01_Chp2BombsAway"));
        // Burning buildings (better than the original, game/pc_options.h): the opening (the Apache strike) is over
        // here, on its cinematic's end or on the Oscar resume, so the fires TR_OpeningOver was named for start now
        if (game::Options().burningBuildings) {
            MMI::BootLog("Chapter1_2: burning buildings after the opening");
            OnActivateParticles();
        }
        return 0;
    }
};
}  // namespace

void Chapter1Register() {
    RegisterScript("Chapter1_2Script", []() -> std::unique_ptr<CScript> { return std::make_unique<Chapter1_2>(); });
    RegisterScript("Chapter1_1Script", []() -> std::unique_ptr<CScript> { return std::make_unique<Chapter1_1>(); });
}
void Chapter1Unregister() {
    UnregisterScript("Chapter1_1Script");
    UnregisterScript("Chapter1_2Script");
}
}  // namespace fsw::script
