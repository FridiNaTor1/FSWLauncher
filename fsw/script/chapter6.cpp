#include "script/chapter6.h"

#include <string>

#include "effects/particles.h"
#include "game/ai.h"
#include "game/cinematic.h"
#include "game/hud_cmd.h"
#include "game/hud_designators.h"
#include "game/hud_dpad.h"
#include "game/inven.h"
#include "game/movement_cursor.h"
#include "game/objects.h"
#include "game/weapon.h"
#include "interface/crc.h"
#include "managers/random_manager.h"
#include "script/training.h"
#include "script/triggers.h"
#include "sound/sound_engine.h"
#include "ui/profile.h"
#include "ui/shell.h"

namespace fsw::script {
namespace {
class Chapter6_1 final : public CMissionScript {
public:
    const char* Name() const override { return "Chapter6_1Script"; }

    // 0x1e3eb10 (no CMissionScript::Setup): the rangers' D-pad panels (CHUDDPad +0x228 = 2), g_bHACKShowRangerKills,
    // both rangers mortal and NPCSoldier3's BulletProof bit (+0x98 bit 33) cleared (the original clears it twice on
    // NPCSoldier3: NPCSoldier2 keeps his)
    bool Setup() override {
        coop::ForEachView([] { game::CHUDDPad::Get()->teamThreeCount = 2; });
        game::g_bHACKShowRangerKills = true;
        for (auto name : {"NPCSoldier2", "NPCSoldier3"})
            if (auto* actor = FindEntityByName(name); actor && actor->human) actor->human->invincible = false;
        if (auto* actor = FindEntityByName("NPCSoldier3")) actor->flags98 &= ~(uint64_t(1) << 33);
        return true;
    }

    void OnActivate(bool on) override {  // 0x1e3ec68
        if (!on) return;
        CMissionScript::OnActivate(true);
        CreateAction(&Chapter6_1::OnMake3rdAsset, "Chapter6_1::OnMake3rdAsset",
                     CreateManualTrigger(false, true, CalcStrCRC("TR_Man_Rangers_GET")));
        CreateAction(&Chapter6_1::OnHandWaver, "Chapter6_1::OnHandWaver",
                     CreateTrigger<CBoxTrigger>(CalcStrCRC("TR_CASEVAC2_Helpful_Civvie_Spawn")));
        // TR_End_Cinematic_Start (+0x1d0 / +0x1e4): G_CharlieNoGo, the same Charlie-only temporary no-go box as
        // Chapter6_2's (AddTempNoGoTrigger(box, cinematic, true, true)); LoadSave 0x1e3f128 adds it again on a load,
        // here OnActivate runs again with the rebuilt level
        game::CMovementCursor::NoGo charlie{CalcStrCRC("TR_End_Cinematic_Start"), CalcStrCRC("G_CharlieNoGo"), false,
                                            true};
        charlie.charlieOnly = true;
        game::CMovementCursor::Get()->AddNoGo(charlie);
        CreateAction(&Chapter6_1::OnRangerCine, "Chapter6_1::OnRangerCine",
                     CreateTrigger<CBoxTrigger>(CalcStrCRC("TR_Ranger_Cinematic_Start")));
        // RemoveThirdAsset 0x1e3f3c0
        for (auto* actor : {FindEntityByName("NPCSoldier2"), FindEntityByName("NPCSoldier3")})
            game::CAIManager::Get()->RemoveThirdAssetMember(actor);
        coop::ForEachView([] { game::CHUDDesignatorManager::Get()->ClearThirdAssetDesignator(); });
    }

private:
    int OnRangerCine() {  // 0x1e3ef48
        for (auto* actor : {FindEntityByName("NPCSoldier3"), FindEntityByName("NPCSoldier2")})
            if (actor) actor->flags98 |= 0x20000;
        return 0;
    }

    int OnMake3rdAsset() {  // 0x1e3f038
        auto* first = FindEntityByName("NPCSoldier2");
        auto* second = FindEntityByName("NPCSoldier3");
        if (!first || !second || !first->human || !second->human) return 0;
        if (auto* team = game::CAIManager::Get()->AddThirdAssetMember(first, second)) {
            for (auto* actor : {first, second}) actor->human->ShareInven(game::CInvenManager::Get()->GetTeamInven(3));
            coop::ForEachView([&] {
                auto* hud = game::CHUDDesignatorManager::Get();
                hud->SetupThirdAssetDesignator(team);
                for (auto* actor : {first, second}) hud->DynamicCreateDesignator(actor);
            });
        }
        return 0;
    }

    int OnHandWaver() {  // 0x1e3f058
        SetHumanActive(FindEntityByName("CivM1"), true);
        return 0;
    }
};

class Chapter6_2 final : public CMissionScript {
public:
    const char* Name() const override { return "Chapter6_2Script"; }

    // 0x1e3f830: CHUDCmd +0x114 |= 0x8000 (the PC's INDIRECT command), the rangers' D-pad panels (CHUDDPad +0x228 =
    // 2), g_bHACKShowRangerKills, g_HACK_MAX_TARGET_DIST 45
    bool Setup() override {
        coop::ForEachView([] {
            game::CHUDCmd::Get()->flags |= 0x8000u;
            game::CHUDDPad::Get()->teamThreeCount = 2;
            game::CMovementCursor::Get()->targetRadius = 45.0f;
        });
        game::g_bHACKShowRangerKills = true;
        return CMissionScript::Setup();
    }

    void OnActivate(bool on) override {  // 0x1e3f950
        if (!on) return;
        CMissionScript::OnActivate(true);
        // TR_NPC_Deactivate (a named trigger of the level): OnTRCinematic2 takes VH_CASEVAC3 out of play
        CreateAction(&Chapter6_2::OnTRCinematic2, "Chapter6_2::OnTRCinematic2",
                     CScriptManager::Get()->CreateNamedTrigger(CalcStrCRC("TR_NPC_Deactivate")));
        // the two rangers fight here: mortal, inflicting damage, their self preservation lockout (+0x98 bit 17) off
        for (auto name : {"NPCSoldier2", "NPCSoldier3"})
            if (auto* actor = FindEntityByName(name); actor && actor->human) {
                actor->human->invincible = false;
                actor->human->inflictsDamage = true;
                actor->flags98 &= ~uint64_t(0x20000);
            }
        thirdAsset = true;
        auto* scripts = CScriptManager::Get();
        // TR_Cinematic2: G_CharlieNoGo, a temporary no-go box only Charlie's orders see (AddTempNoGoTrigger(box,
        // cinematic, true, true)); the cursor list is rebuilt with the level, so LoadSave does not add it again here
        game::CMovementCursor::NoGo charlie{CalcStrCRC("TR_Cinematic2"), CalcStrCRC("G_CharlieNoGo"), false, true};
        charlie.charlieOnly = true;
        game::CMovementCursor::Get()->AddNoGo(charlie);
        CreateAction(&Chapter6_2::OnFadeOut, "Chapter6_2::OnFadeOut",
                     CreateManualTrigger(false, true, CalcStrCRC("TR_WinGame")));
        paused = CreateTrigger<CCinematicPausedTrigger>(0u);
        CreateAction(&Chapter6_2::OnWaitforCinema2, "Chapter6_2::OnWaitforCinema2",
                     CreateManualTrigger(false, true, CalcStrCRC("TR_HostageCinematic_OPDown")));
        trainStart = scripts->CreateNamedTrigger(CalcStrCRC("TR_Train1_Start"));
        CreateAction(&Chapter6_2::OnTrainCrash, "Chapter6_2::OnTrainCrash", trainStart);
        // the closing airstrike: the level's manual triggers fire the Apache missiles in turn
        static constexpr struct { const char* trigger; int (Chapter6_2::*fn)(); const char* name; } strikes[] = {
            {"TR_EndExplosion", &Chapter6_2::OnExplosion, "Chapter6_2::OnExplosion"},
            {"TR_EndExplosion1", &Chapter6_2::OnExplosion1, "Chapter6_2::OnExplosion1"},
            {"TR_EndExplosion2", &Chapter6_2::OnExplosion2, "Chapter6_2::OnExplosion2"},
            {"TR_EndExplosion3", &Chapter6_2::OnExplosion3, "Chapter6_2::OnExplosion3"},
            {"TR_EndExplosion4", &Chapter6_2::OnExplosion4, "Chapter6_2::OnExplosion4"},
            {"TR_EndExplosion5", &Chapter6_2::OnExplosion5, "Chapter6_2::OnExplosion5"},
        };
        for (const auto& strike : strikes)
            CreateAction(strike.fn, strike.name, scripts->CreateNamedTrigger(CalcStrCRC(strike.trigger)));
        static constexpr struct { const char* trigger; const char* locator; const char* effect; } blasts[6] = {
            {"TR_END1_Explosion_VE", "LOC_END1_Explosion_VE", "Airstrike_cine_11-2_ground_02"},
            {"TR_EndExplosion2(B)", "LOC_EndExplosion2(B)", "Vehicle_explosion_medium"},
            {"TR_EndExplosion5(B)_VE", "LOC_EndExplosion5(B)_VE", "Vehicle_explosion"},
            {"TR_EndExplosion5(C)_VEM", "LOC_EndExplosion5(C)_VEM", "Vehicle_explosion_medium"},
            // (+0x7a0 also names GB_ind48x64_factory_01_hvk_02; OnManExplosion never reads it)
            {"TR_WallExplosion", "LOC_WallExplosion", "Vehicle_explosion"},
            {"TR_WallExplosion_Smoke", "LOC_WallExplosion_Smoke", "smoke_debris_medium"},
        };
        for (size_t i = 0; i < 6; ++i) {
            manual[i] = {CalcStrCRC(blasts[i].trigger), CalcStrCRC(blasts[i].locator), CalcStrCRC(blasts[i].effect),
                         false};
            CreateAction(&Chapter6_2::OnManExplosion, "Chapter6_2::OnManExplosion",
                         scripts->CreateNamedTrigger(manual[i].trigger));
        }
        CreateAction(&Chapter6_2::OnSquish, "Chapter6_2::OnSquish",
                     scripts->CreateNamedTrigger(CalcStrCRC("TR_Op(f)4_Timer")));
        CreateAction(&Chapter6_2::OnDoorSlam1, "Chapter6_2::OnDoorSlam1",
                     scripts->CreateNamedTrigger(CalcStrCRC("TR_(d)CrazyStart")));
        CreateAction(&Chapter6_2::OnDoorSlam2, "Chapter6_2::OnDoorSlam2",
                     scripts->CreateNamedTrigger(CalcStrCRC("TR_(e)Ambush")));
        CreateAction(&Chapter6_2::OnCarWontStart, "Chapter6_2::OnCarWontStart",
                     (scripts->CreateNamedTrigger(CalcStrCRC("TR_GoD_Timer")) ||
                      scripts->CreateNamedTrigger(CalcStrCRC("TR_Airstrike_Start"))) &&
                     scripts->CreateNamedTrigger(CalcStrCRC("TR_AlAfad2_StartCheck")));
    }

    // 0x1e425c8: the third asset still with the squad (+0x6cd); a save after OnDoneFiring loads without it
    void LoadSave(CBitStream& bits, bool save) override {
        if (save) {
            bits.WriteBit(thirdAsset);
            return;
        }
        thirdAsset = bits.ReadBit();
        if (!thirdAsset) RemoveThirdAsset();
    }

private:
    CTrigger paused, trainStart;
    bool thirdAsset = false;  // +0x6cd
    struct ManExplosion { uint32_t trigger, locator, effect; bool used; };
    ManExplosion manual[6]{};  // +0x744, 0x14 apart
    uint32_t missileEffect = 0, missileLocator = 0, missileProp = 0;  // +0x6d0, +0x6d4, +0x6d8

    // 0x1e42a08
    void RemoveThirdAsset() {
        for (auto name : {"NPCSoldier2", "NPCSoldier3"})
            game::CAIManager::Get()->RemoveThirdAssetMember(FindEntityByName(name));
        coop::ForEachView([] { game::CHUDDesignatorManager::Get()->ClearThirdAssetDesignator(); });
        thirdAsset = false;
    }

    // OnSquish 0x1e40880, OnDoorSlam1 0x1e40920, OnDoorSlam2 0x1e409c0: a released 3D source on the object
    // (CSceneManager::FindByNameStrStr)
    int OnSquish() {
        if (auto* actor = FindEntityByName("OP_(f)4"))
            CSoundEngine::Get()->PlayOnReleased3DSource(CalcStrCRC("Effects::body_squish"), -1, actor->GetWorldPos());
        return 0;
    }
    static void DoorSlam(const char* door) {
        if (auto* prop = game::CPropManager::Get()->FindGenericProp(CalcStrCRC(door)))
            CSoundEngine::Get()->PlayOnReleased3DSource(CalcStrCRC("Effects::metal_door"), -1,
                                                        prop->world->World(prop->node).Translation());
    }
    int OnDoorSlam1() {
        DoorSlam("M6_prp_trainyarddoor_02_hvk(1)");
        return 0;
    }
    int OnDoorSlam2() {
        DoorSlam("M6_prp_trainyarddoor_02_hvk(2)");
        return 0;
    }
    int OnTRCinematic2() {  // 0x1e40f78: CVehicleScript::SetActive(VH_CASEVAC3_inst, false)
        if (auto* car = dynamic_cast<game::CVehicle*>(game::CPropManager::Get()->FindGenericProp(CalcStrCRC("VH_CASEVAC3"))))
            car->SetScriptActive(false);
        return 0;
    }

    int OnCarWontStart() {  // 0x1e40840: CScript::PlaySound (2D)
        CSoundEngine::Get()->Play(CalcStrCRC("CinemaFX::ch6_2carWontStart"));
        return 0;
    }

    game::CVehicle* TrainCar() {
        return dynamic_cast<game::CVehicle*>(game::CPropManager::Get()->FindGenericProp(CalcStrCRC("VH_TrainCar_02")));
    }

    int OnTrainCrash() {  // 0x1e40c48
        if (auto* car = TrainCar()) {
            car->ReleaseBrakes({100000, 0, 0});
            CSoundEngine::Get()->PlayOnReleased3DSource(CalcStrCRC("CinemaFX::ch6_2train_rolls"), -1,
                                                        car->world->World(car->node).Translation());
        }
        CreateAction(&Chapter6_2::OnReturnBrakes, "Chapter6_2::OnReturnBrakes", trainStart, 2.5f);
        return 0;
    }

    int OnReturnBrakes() {  // 0x1e40e78
        if (auto* car = TrainCar()) car->ReturnBrakes();
        return 0;
    }

    // 0x1e42c50: an RPG round from a random missile locator of the Apache VH_air_Apache0<n>_Chp6_AirStrike at
    // `target`, ch6_2missile_by on a released source parented to the RPG master's projectile object
    void FireMissile(char apache, const scene::Vec3& target) {
        static constexpr const char* missiles[6] = {"r0", "r1", "r2", "l1", "l2", "l3"};
        const int pick = int(CRandomManager::Get()->GetMissionRand()->GetRand(6));
        char name[32] = "VH_air_Apache01_Chp6_AirStrike";
        name[14] = apache;
        auto* heli = game::CPropManager::Get()->FindAnimationInstance(CalcStrCRC(name));
        if (!heli) return;
        const int node = heli->world->Find(heli->node, CalcStrCRC((std::string("missile_") + missiles[pick]).c_str()));
        if (node < 0) return;
        const auto at = ScriptFireRPG(heli->world->World(node).Translation(), target);
        CSoundEngine::Get()->PlayOnReleased3DSource(CalcStrCRC("CinemaFX::ch6_2missile_by"), -1, at);
    }

    // 0x1e42e78: the effect, locator and prop the next OnMissileExplosion uses (one set, the last call's), and an
    // OnMissileExplosion on a type 7 (RPG) explosion within 1 m of the locator
    void CreateMissileExplosion(const char* effect, const char* locator, const char* prop) {
        missileEffect = CalcStrCRC(effect);
        missileLocator = CalcStrCRC(locator);
        missileProp = prop ? CalcStrCRC(prop) : 0;
        const auto* at = CScriptManager::Get()->GetSpawnLocator(locator);
        if (!at) return;
        CreateAction(&Chapter6_2::OnMissileExplosion, "Chapter6_2::OnMissileExplosion",
                     CreateTrigger<CExplosionTrigger>(at->pos, 1.0f, 7));
    }

    // 0x1e42fa0: the effect at the locator, the prop's physics hierarchy woken (ActivatePhysicsObject 0x2e73b8)
    int OnMissileExplosion() {
        if (const auto* at = CScriptManager::Get()->GetSpawnLocator(missileLocator))
            if (auto effect = effects::ParticleManager::Get()->CreateEffect(missileEffect, at->pos)) {
                if (missileProp)
                    if (auto* prop = game::CPropManager::Get()->FindGenericProp(missileProp)) prop->ForceActivateHierarchy();
                effect->EnableWinds(0);
            }
        return 0;
    }

    // 0x1e43048: the first entry whose name still has manual triggers and has not gone off yet
    int OnManExplosion() {
        for (auto& entry : manual) {
            int value = 0;
            if (!CScriptManager::Get()->GetManualTrigger(entry.trigger, value) || entry.used) continue;
            entry.used = true;
            if (const auto* at = CScriptManager::Get()->GetSpawnLocator(entry.locator))
                if (auto effect = effects::ParticleManager::Get()->CreateEffect(entry.effect, at->pos))
                    effect->EnableWinds(0);
            break;
        }
        return 0;
    }

    // OnExplosion 0x1e42690 also clears every human target's actor flag bit 1 (+0x64) first
    int Strike(const char* locator, char apache, const char* effect, const char* prop = nullptr) {
        if (const auto* at = CScriptManager::Get()->GetSpawnLocator(locator)) FireMissile(apache, at->pos);
        CreateMissileExplosion(effect, locator, prop);
        return 0;
    }
    int OnExplosion() {
        for (auto* actor : CScriptManager::Get()->GetHumanTargetList()) actor->actorFlags &= ~2u;
        return Strike("LOC_EndExplosion", '1', "airstrike_cine_11-2_ground_01");
    }
    int OnExplosion1() { return Strike("LOC_EndExplosion1", '2', "airstrike_cine_11-2_ground_01"); }  // 0x1e42760
    int OnExplosion2() {  // 0x1e427e8
        return Strike("LOC_EndExplosion2", '3', "Airstrike_cine_11-2_air", "GB_ind48x64_factory_01_hvk");
    }
    int OnExplosion3() { return Strike("LOC_EndExplosion3", '1', "Airstrike_cine_11-2_air_fuel"); }  // 0x1e42870
    int OnExplosion4() { return Strike("LOC_EndExplosion4", '2', "airstrike_cine_11-2_ground_01"); }  // 0x1e428f8
    int OnExplosion5() {  // 0x1e42980
        return Strike("LOC_EndExplosion5", '1', "air_strike", "GB_ind16x32_chemicalboiler_03_hvk");
    }

    int OnFadeOut() {  // 0x1e40a60
        FadeOut(1);
        CreateAction(&Chapter6_2::OnOutroMovie, "Chapter6_2::OnOutroMovie",
                     CreateTrigger<CTimerTrigger>(.5f, false, true, false));
        return 0;
    }

    int OnOutroMovie() {  // 0x1e40b48
        CInteractiveMusic::Get()->Stop();
        StartMovie("FSWOUTRO.stream");
        return 0;
    }

    void OnMovieDone() override {  // 0x1e40ba8
        UnlockBonus(5);
        UnlockBonus(7);
        CProfileManager::Get()->UnlockEpilogueChapters();
        LoadNextCampaignMission(CalcStrCRC("none"));
    }

    int OnWaitforCinema2() {  // 0x1e41028
        for (auto name : {"Bodyguard1", "Bodyguard2", "AlAfad", "NPCSoldier1", "NPCSoldier4"})
            if (auto* actor = FindEntityByName(name); actor && actor->human) actor->human->invincible = true;
        CreateAction(&Chapter6_2::OnCinema2, "Chapter6_2::OnCinema2", paused);
        return 0;
    }

    int OnCinema2() {  // 0x1e41520
        auto* cinema = game::CCinematicManager::Get();
        if (cinema->IsDone() || cinema->Current() != 0x0c70b2b3) return 1;
        cinema->Continue();
        auto place = [](game::CAISoldier* actor, const char* name) {
            if (const auto* loc = CScriptManager::Get()->GetSpawnLocator(name); actor && loc) {
                SetInitialPosition(actor, loc->pos);
                SetInitialOrientation(actor, loc->dir);
            }
        };
        for (auto team : {0x61404271u, 0x65815fc6u}) {
            place(FindCharacterByRole(4, team), "LC_Spawn1");
            place(FindCharacterByRole(2, team), "LC_Spawn2");
            place(FindCharacterByRole(1, team), "LC_Spawn3");
            place(FindCharacterByRole(3, team), "LC_Spawn4");
        }
        place(FindEntityByName("NPCSoldier2"), "LC_Spawn5");
        place(FindEntityByName("NPCSoldier3"), "LC_Spawn6");
        CreateAction(&Chapter6_2::OnCinema2FireWait, "Chapter6_2::OnCinema2FireWait", !paused, 1);
        return 0;
    }

    int OnCinema2FireWait() {  // 0x1e41ec0
        CreateAction(&Chapter6_2::OnCinema2Fire, "Chapter6_2::OnCinema2Fire",
                     !CreateTrigger<CBusyTrigger>(FindEntityByName("NPCSoldier2")) &&
                     !CreateTrigger<CBusyTrigger>(FindEntityByName("NPCSoldier3")), 5);
        return 0;
    }

    int OnCinema2Fire() {  // 0x1e42098
        if (auto* loc = CScriptManager::Get()->GetSpawnLocator("LC_Afad_Hostages_1"))
            for (auto name : {"NPCSoldier2", "NPCSoldier3"})
                HumanSuppressiveFire(FindEntityByName(name), loc->pos);  // 0x1e4219c, 0x1e421bc (t0 = 0)
        game::CCinematicManager::Get()->Continue();
        CreateAction(&Chapter6_2::OnDoneFiring, "Chapter6_2::OnDoneFiring", !paused, 5);
        return 0;
    }

    int OnDoneFiring() {  // 0x1e42228, RemoveThirdAsset 0x1e42a08
        for (auto name : {"NPCSoldier2", "NPCSoldier3"}) {
            auto* actor = FindEntityByName(name);
            HumanKillAIActions(actor);
            game::CAIManager::Get()->RemoveThirdAssetMember(actor);
        }
        coop::ForEachView([] { game::CHUDDesignatorManager::Get()->ClearThirdAssetDesignator(); });
        thirdAsset = false;
        return 0;
    }
};
// HandWaver (chapter6.rel, a CNPCScript subclass the level gives CivM1): the helpful civilian goes to the street and
// waves the team on until they see him, then walks back; a down civilian stops it all
class HandWaver final : public CHumanScript {
public:
    using CHumanScript::CHumanScript;
    const char* Name() const override { return "HandWaver"; }

    void OnActivate(bool on) override {  // 0x1e44778 (CNPCScript::OnActivate: nothing of its own)
        if (!on) return;
        busy = CreateTrigger<CBusyTrigger>(Actor());  // +0xf0
        MoveAndPath(Actor(), CScriptManager::Get()->GetSpawnLocator("Loc_Helpful_Civvie_MoveToStreet"), 1, 0);
        CreateAction(&HandWaver::OnWave, "HandWaver::OnWave", !busy);
        CreateAction(&HandWaver::OnMoveBack, "HandWaver::OnMoveBack",
                     CScriptManager::Get()->CreateNamedTrigger(CalcStrCRC("TR_CASEVAC2_Helpful_Civvie_Sight")));
        down = CreateTrigger<CDownTrigger>(Actor());  // +0x104
        CreateAction(&HandWaver::OnDown, "HandWaver::OnDown", down);
    }

private:
    CTrigger busy, down;

    // 0x1e44998: CHumanScript::PlayAnimation("civ_std_Wave", the current posture, no facing, the AI actions killed):
    // a CAISoldierAnimAction (CCivilian::QueueCustomAnim 0x103778), so the civilian is busy for the clip; again 15 s
    // after he is free
    int OnWave() {
        HumanPlayAnimation(Actor(), "civ_std_Wave", -1, nullptr, true);
        CreateAction(&HandWaver::OnWave, "HandWaver::OnWave", !busy, 15);
        return 0;
    }
    int OnMoveBack() {  // 0x1e44a00
        KillAction(&HandWaver::OnWave, "HandWaver::OnWave", true);
        MoveAndPath(Actor(), CScriptManager::Get()->GetSpawnLocator("Loc_Helpful_Civvie_Start"), 1, 0);
        return 0;
    }
    int OnDown() {  // 0x1e44a70
        CScriptManager::Get()->KillAllScriptActions(this);
        HumanKillAIActions(Actor());
        return 0;
    }
};
}  // namespace

void Chapter6Register() {
    RegisterScript("Chapter6_2Script", []() -> std::unique_ptr<CScript> { return std::make_unique<Chapter6_2>(); });
    RegisterScript("Chapter6_1Script", []() -> std::unique_ptr<CScript> { return std::make_unique<Chapter6_1>(); });
    RegisterHumanScript("HandWaver", [](game::CAISoldier* actor) -> std::unique_ptr<CHumanScript> {
        return std::make_unique<HandWaver>(actor);
    });
}
void Chapter6Unregister() {
    UnregisterScript("Chapter6_2Script");
    UnregisterScript("Chapter6_1Script");
    UnregisterHumanScript("HandWaver");
}
}  // namespace fsw::script
