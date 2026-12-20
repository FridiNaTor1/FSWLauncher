#include "script/chapter2.h"

#include <cmath>

#include "game/ai.h"
#include "game/camera.h"
#include "game/cinematic.h"
#include "game/weapon.h"
#include "effects/particles.h"
#include "sound/sound_engine.h"
#include "game/hud_designators.h"
#include "game/hud_cmd.h"
#include "game/inven.h"
#include "game/movement_cursor.h"
#include "game/objects.h"
#include "interface/crc.h"
#include "script/training.h"
#include "script/triggers.h"

namespace fsw::script {
namespace {
class Chapter2_1 final : public CMissionScript {
public:
    const char* Name() const override { return "Chapter2_1Script"; }

    // 0x1e47090
    bool Setup() override {
        SetHumanActive(FindEntityByName("US_PlatoonLdr"), true);
        RemoveThirdAsset();
        aircraft = game::CPropManager::Get()->FindAnimationInstance(CalcStrCRC("VH_BlackHawk01"));
        ropes = game::CPropManager::Get()->FindAnimationInstance(CalcStrCRC("VH_air_blackhawk_01_ropes"));
        recon = dynamic_cast<game::CReconChopper*>(
            game::CPropManager::Get()->FindAnimationInstance(CalcStrCRC("VH_air_Kiowa_Recon")));
        HideAircraft();
        return CMissionScript::Setup();
    }

    // OnActivate 0x1e47f58, SetupTriggers 0x1e47670.
    void OnActivate(bool on) override {
        if (!on) return;
        CMissionScript::OnActivate(true);
        // SetupObjectives 0x1e47e58. The soldier must also have reached cover.
        auto* scripts = CScriptManager::Get();
        if (const auto* cover = scripts->GetSpawnLocator("LCStart2CoverDest"))
            CreateAction(&Chapter2_1::OnPinned, "Chapter2_1::OnPinned",
                         CreateTrigger<CBoxTrigger>(CalcStrCRC("TRApproachFriendlies")) &&
                         CreateTrigger<CLocatorTrigger>(cover, FindEntityByName("NPCSoldier1"), 1.0f));
        const auto area = CalcStrCRC("TRE2SwitchToPlayer");
        if (scripts->GetTriggerBox(area))
            CreateAction(&Chapter2_1::OnStopTargetLock, "Chapter2_1::OnStopTargetLock",
                         CreateTrigger<CBoxTrigger>(area));
        const auto attack = CalcStrCRC("TR_StartHotelAttack");
        if (scripts->FindLevelTrigger(attack))
            CreateAction(&Chapter2_1::OnHelicopterEnter, "Chapter2_1::OnHelicopterEnter",
                         CreateManualTrigger(false, true, attack));
        // (SetupTriggers 0x1e47670 +0x29c..+0x2d8) the alley encounters' boxes set the manual triggers their
        // behaviours wait on
        CreateAction(&Chapter2_1::OnE10E11Start, "Chapter2_1::OnE10E11Start",
                     scripts->CreateNamedTrigger(CalcStrCRC("TRE10E11Start")));
        CreateAction(&Chapter2_1::OnE10E11BackwardsStart, "Chapter2_1::OnE10E11BackwardsStart",
                     scripts->CreateNamedTrigger(CalcStrCRC("TRE10E11BackwardsStart")));
        CreateAction(&Chapter2_1::OnE13Retreat2, "Chapter2_1::OnE13Retreat2",
                     scripts->CreateNamedTrigger(CalcStrCRC("TRE13Retreat2")));
        CreateAction(&Chapter2_1::OnE13E14BackwardsStart, "Chapter2_1::OnE13E14BackwardsStart",
                     scripts->CreateNamedTrigger(CalcStrCRC("TRE13E14BackwardsStart")));
        reconDisabled = false;  // +0x3dd
        CreateAction(&Chapter2_1::OnDisableRecon, "Chapter2_1::OnDisableRecon",
                     scripts->CreateNamedTrigger(CalcStrCRC("TR_DisableRecon")));
        const auto cleared = CalcStrCRC("TRManHotelCleared");
        if (scripts->FindLevelTrigger(cleared))
            CreateAction(&Chapter2_1::OnHotelCleared, "Chapter2_1::OnHotelCleared",
                         CreateManualTrigger(false, true, cleared));
        const auto joined = CalcStrCRC("TRCharlieJoined");
        if (scripts->FindLevelTrigger(joined))
            CreateAction(&Chapter2_1::OnAddUSEngineer, "Chapter2_1::OnAddUSEngineer",
                         CreateManualTrigger(false, true, joined));
        const auto found = CalcStrCRC("TRStingerObjectiveEnd");
        if (scripts->FindLevelTrigger(found))
            CreateAction(&Chapter2_1::OnFoundStingers, "Chapter2_1::OnFoundStingers",
                         CreateManualTrigger(false, true, found));
        CreateAction(&Chapter2_1::OnMGShootPoint, "Chapter2_1::OnMGShootPoint",
                     CreateTrigger<CTimerTrigger>(8.0f, false, true, false) &&
                     !CreateTrigger<CDownTrigger>(FindEntityByName("OFE1")));

        // (OnActivate 0x1e47f58, SetupTriggers 0x1e47670) the end-game airstrike and the hotel blasts
        airstrikeHits = scripts->GetPath("PA_Airstrikehits");
        airstrikeIndex = 0;
        const auto endGame = scripts->CreateNamedTrigger(CalcStrCRC("TR_ManualEndGame"));
        CreateAction(&Chapter2_1::OnStartDistantAirstrike, "Chapter2_1::OnStartDistantAirstrike", endGame);
        CreateAction(&Chapter2_1::OnDistantAirstrike, "Chapter2_1::OnDistantAirstrike", endGame);
        CreateAction(&Chapter2_1::OnHotelExplosion1, "Chapter2_1::OnHotelExplosion1",
                     scripts->CreateNamedTrigger(CalcStrCRC("TR_ManHotelFX1")));
        CreateAction(&Chapter2_1::OnHotelExplosion2, "Chapter2_1::OnHotelExplosion2",
                     scripts->CreateNamedTrigger(CalcStrCRC("TR_ManHotelFX2")));
    }

    // LoadSave 0x1e472c0: the third asset (+0x3dc) and the recon (+0x3dd) bits after CMissionScript's; on load the
    // recon flag goes back to CHUDCmd +0x31c and a third asset that was not there is removed
    void LoadSave(CBitStream& stream, bool save) override {
        if (save) {
            stream.WriteBit(thirdAsset);
            stream.WriteBit(reconDisabled);
            return;
        }
        thirdAsset = stream.ReadBit();
        reconDisabled = stream.ReadBit();
        coop::ForEachView([&] { game::CHUDCmd::Get()->reconAlways = reconDisabled; });
        if (!thirdAsset) RemoveThirdAsset();
    }

private:
    bool thirdAsset = false;     // +0x3dc
    bool reconDisabled = false;  // +0x3dd

    int OnE10E11Start() {  // 0x1e49600
        CScriptManager::Get()->SetManualTrigger(true, CalcStrCRC("TRAlleysPart1Forwards"));
        return 0;
    }
    int OnE10E11BackwardsStart() {  // 0x1e49638
        CScriptManager::Get()->SetManualTrigger(true, CalcStrCRC("TRAlleysPart1Backwards"));
        return 0;
    }
    int OnE13Retreat2() {  // 0x1e49670
        CScriptManager::Get()->SetManualTrigger(true, CalcStrCRC("TRAlleysPart2Forwards"));
        return 0;
    }
    int OnE13E14BackwardsStart() {  // 0x1e496a8
        CScriptManager::Get()->SetManualTrigger(true, CalcStrCRC("TRAlleysPart2Backwards"));
        return 0;
    }
    // 0x1e498e0: the recon pass from now on whatever the time stamp (CHUDCmd +0x31c; every view's HUD)
    int OnDisableRecon() {
        reconDisabled = true;
        coop::ForEachView([&] { game::CHUDCmd::Get()->reconAlways = reconDisabled; });
        return 0;
    }

    int OnPinned() {  // 0x1e49058
        auto* scripts = CScriptManager::Get();
        scripts->SetManualTrigger(false, CalcStrCRC("TR_Perm_Objective_1_active"));
        scripts->SetManualTrigger(true, CalcStrCRC("TR_Perm_Objective_2_active"));
        return 0;
    }

    int OnStopTargetLock() {  // 0x1e490a8
        if (auto* actor = FindEntityByName("OFE1")) actor->threatTracker.SetThreatLock(false, nullptr);
        return 0;
    }

    // OnAddUSEngineer 0x1e49128, AddThirdAsset 0x1e47360 and
    // CHUDCmd::AddThirdAssetMember 0x1f3cd0.
    int OnAddUSEngineer() {
        thirdAsset = true;  // AddThirdAsset 0x1e47360
        auto* soldier = FindEntityByName("NPCSoldier1");
        if (!soldier || !soldier->human) return 0;
        if (auto* team = game::CAIManager::Get()->AddThirdAssetMember(soldier)) {
            soldier->human->invincible = false;
            soldier->human->inflictsDamage = true;  // AddThirdAsset 0x1e47360: SetInflictsDamage(true)
            soldier->human->ShareInven(game::CInvenManager::Get()->GetTeamInven(3));
            coop::ForEachView([&] {
                auto* hud = game::CHUDDesignatorManager::Get();
                hud->SetupThirdAssetDesignator(team);
                hud->DynamicCreateDesignator(soldier);
            });
        }
        return 0;
    }

    // 0x1e474a0 and CHUDCmd::RemoveThirdAsset 0x1f3d70.
    void RemoveThirdAsset() {
        thirdAsset = false;
        if (!game::CAIManager::Get()->RemoveThirdAssetMember(FindEntityByName("NPCSoldier1"))) return;
        coop::ForEachView([] {
            game::CHUDDesignatorManager::Get()->ClearThirdAssetDesignator();
            auto* hud = game::CHUDCmd::Get();
            if (hud->GetCurrTeam() == 3) hud->SwitchTeams(hud->GetDefaultTeam(), true);
        });
    }

    int OnFoundStingers() {  // 0x1e49148
        if (auto* actor = FindEntityByName("NPCSoldier1"); actor && actor->team) {
            HumanKillAIActions(actor);
            CreateAction(&Chapter2_1::OnTeamIdle, "Chapter2_1::OnTeamIdle",
                         !CreateTrigger<CBusyTrigger>(actor));
        }
        return 0;
    }

    int OnTeamIdle() {  // 0x1e49210
        RemoveThirdAsset();
        MoveAndPath(FindEntityByName("NPCSoldier1"), CScriptManager::Get()->GetSpawnLocator("LCUSStart2StingerDest"),
                    game::MOVE_WLK, 0x27);
        return 0;
    }

    game::CAnimProp* aircraft = nullptr;
    game::CAnimProp* ropes = nullptr;
    game::CReconChopper* recon = nullptr;

    void HideAircraft() {
        for (auto* prop : {aircraft, ropes})
            if (prop) prop->world->NodeAt(prop->node).flags |= 2u;
    }

    static void StartFlightClip(game::CAnimProp* prop) {
        if (!prop) return;
        prop->elapsed = 0;
        prop->world->NodeAt(prop->node).flags &= ~2u;
    }

    int OnHelicopterEnter() {  // 0x1e484b0
        StartFlightClip(aircraft);
        auto ready = CreateManualTrigger(true, true, 0);
        CreateAction(&Chapter2_1::OnDropRanger1, "Chapter2_1::OnDropRanger1",
                     CreateTrigger<CTimerTrigger>(21.566668f, false, true, false));
        CreateAction(&Chapter2_1::OnDropRanger2, "Chapter2_1::OnDropRanger2",
                     CreateTrigger<CTimerTrigger>(21.7f, false, true, false));
        CreateAction(&Chapter2_1::OnRangerLanded, "Chapter2_1::OnRangerLanded", ready, 31.666666f);
        if (aircraft && aircraft->slow)
            CreateAction(&Chapter2_1::OnHelicopterGone, "Chapter2_1::OnHelicopterGone", ready,
                         aircraft->slow->duration);
        CreateAction(&Chapter2_1::OnDropRopes, "Chapter2_1::OnDropRopes", ready, 21);
        CreateAction(&Chapter2_1::OnHelicopterLeaving, "Chapter2_1::OnHelicopterLeaving", ready, 38);
        return 0;
    }

    int OnHelicopterLeaving() { return 0; }  // 0x1e48778
    int OnHelicopterGone() {  // 0x1e48780
        HideAircraft();
        return 0;
    }
    int OnDropRopes() {  // 0x1e487c8
        StartFlightClip(ropes);
        // Get3DSource parented to the aircraft's "transform1|helicopter_root", Play, Release
        if (aircraft) {
            const int root = aircraft->world->Find(aircraft->node, CalcStrID("transform1|helicopter_root"));
            const int at = root >= 0 ? root : aircraft->MotionNode();
            CSoundEngine::Get()->PlayOnReleased3DSource(CalcStrCRC("CinemaFX::ch2_1rangersAttack"), -1,
                                                        aircraft->world->World(at).Translation());
        }
        return 0;
    }

    // 0x1e488b8. The rope locators move with the aircraft.
    void StartRangerAnim(game::CAISoldier* actor, const char* locator, const char* clip) {
        if (!actor || !actor->human || !aircraft) return;
        auto* human = actor->human;
        const int node = aircraft->world->Find(aircraft->node, CalcStrID(locator));
        if (node < 0) return;
        const auto matrix = aircraft->world->World(node);
        human->groundSnap = false;  // StartRangerAnim clears CHuman +0x45c.
        human->curAngle = game::Zero_atan2(matrix.m[2][0], matrix.m[2][2]);
        human->SetCurrPosition(matrix.Translation());
        SetHumanActive(actor, true);
        HumanPlayAnimation(actor, clip, -1, nullptr, true);
    }

    int OnDropRanger1() {  // 0x1e48b10
        auto* scripts = CScriptManager::Get();
        auto* start = scripts->GetSpawnLocator("LCReconStart");
        auto* circle = scripts->GetSpawnLocator("LCReconCircle");
        if (recon && start && circle) recon->FlyIn(start->pos, circle->pos, -1);
        StartRangerAnim(FindEntityByName("NPCSoldier2"), "ranger01_locator", "sld1_rapel01");
        return 0;
    }

    int OnDropRanger2() {  // 0x1e48c80
        auto* first = FindEntityByName("NPCSoldier2");
        auto* second = FindEntityByName("NPCSoldier3");
        StartRangerAnim(second, "ranger02_locator", "sld1_rapel02");
        CreateAction(&Chapter2_1::OnRangersIdle, "Chapter2_1::OnRangersIdle",
                     CreateTrigger<CIdleTrigger>(first) && CreateTrigger<CIdleTrigger>(second));
        return 0;
    }

    int OnRangersIdle() {  // 0x1e48de8
        game::CCinematicManager::Get()->Continue();
        return 0;
    }

    // 0x1e49268. The rappel ends on the roof. Only the hotel clear
    // trigger places the two actors at the start of their street paths.
    int OnHotelCleared() {
        auto* scripts = CScriptManager::Get();
        auto deploy = [scripts](const char* name, const char* route) {
            auto* actor = FindEntityByName(name);
            const auto* path = scripts->GetPath(route);
            if (!actor || !actor->human || !path || path->locators.empty()) return;
            const auto& start = path->locators.front();
            actor->human->curAngle = game::Zero_atan2(start.dir.x, start.dir.z);
            actor->human->SetCurrPosition(start.pos);
            // CHumanScript::MoveAndPath 0x2dfeb8 uses the last locator for both position and facing.
            MoveAndPath(actor, &path->locators.back(), game::MOVE_RUN, game::IDLE_STD);
        };
        deploy("NPCSoldier3", "PARanger1");
        deploy("NPCSoldier2", "PARanger2");
        const auto* circle = scripts->GetSpawnLocator("LCReconCircle");
        const auto* end = scripts->GetSpawnLocator("LCReconEnd");
        if (recon && circle && end) {
            const auto delta = circle->pos - end->pos;
            recon->FlyAway(int(std::sqrt(scene::Dot(delta, delta))));
        }
        return 0;
    }

    int OnRangerLanded() {  // 0x1e48e10
        CreateAction(&Chapter2_1::OnReconRadioStart, "Chapter2_1::OnReconRadioStart",
                     CreateManualTrigger(true, true, 0), 3);
        return 0;
    }

    int OnReconRadioStart() {  // 0x1e48e70
        CSoundEngine::Get()->Play(CalcStrCRC("CinemaFX::ch2_1machineGunInterior"));
        return 0;
    }

    int OnMGShootPoint() { return 0; }  // 0x1e498d8 returns immediately.

    const CPath* airstrikeHits = nullptr;  // +0x3c8
    int airstrikeIndex = 0;                // +0x3c4

    int OnStartDistantAirstrike() {  // 0x1e48eb0 (CScript::PlaySound: 2D)
        CSoundEngine::Get()->Play(CalcStrCRC("CinemaFX::ch2_1distant_expls"));
        return 0;
    }

    // 0x1e48ef0: air_strike at the path's next point (wrapping), environment collisions on, winds 0.2 of every
    // type; again 2 s later (a new CTimerTrigger each time)
    int OnDistantAirstrike() {
        if (!airstrikeHits || airstrikeHits->locators.empty()) return 0;
        if (airstrikeIndex >= int(airstrikeHits->locators.size())) airstrikeIndex = 0;
        const auto* point = airstrikeHits->GetLocator(airstrikeIndex++);
        if (auto effect = effects::ParticleManager::Get()->CreateEffect(CalcStrCRC("air_strike"), point->pos)) {
            effect->EnableEnvironmentCollisions(1);
            effect->EnableWindsEx(0xffffffffu, .2f);
        }
        CreateAction(&Chapter2_1::OnDistantAirstrike, "Chapter2_1::OnDistantAirstrike",
                     CreateTrigger<CTimerTrigger>(2.0f, false, true, false));
        return 0;
    }

    // DoHotelExplosion 0x1e49808: RPG_explosion_ground at the first locator, pointing at the second
    static void DoHotelExplosion(const char* from, const char* to) {
        auto* scripts = CScriptManager::Get();
        const auto* start = scripts->GetSpawnLocator(from);
        const auto* end = scripts->GetSpawnLocator(to);
        if (!start || !end) return;
        if (auto effect = effects::ParticleManager::Get()->CreateEffect(CalcStrCRC("RPG_explosion_ground"), start->pos,
                                                                       end->pos - start->pos))
            effect->EnableWinds(0);
    }

    int OnHotelExplosion1() {  // 0x1e496e0
        CSoundEngine::Get()->Play(CalcStrCRC("CinemaFX::ch2_1expl_m203Grenade"));
        DoHotelExplosion("LCHotelExp1Start", "LCHotelExp1Start");
        CreateAction(&Chapter2_1::OnHotelExplosion1Delay, "Chapter2_1::OnHotelExplosion1Delay",
                     CreateManualTrigger(true, true, 0), .5f);
        return 0;
    }
    int OnHotelExplosion1Delay() {  // 0x1e49770
        CSoundEngine::Get()->Play(CalcStrCRC("CinemaFX::ch2_1voicesArabic"));
        return 0;
    }
    int OnHotelExplosion2() {  // 0x1e497b0
        CSoundEngine::Get()->Play(CalcStrCRC("CinemaFX::Ch2_1expl_grenade"));
        DoHotelExplosion("LCHotelExp2Start", "LCHotelExp2Start");
        return 0;
    }
};

class Chapter2_2 final : public CMissionScript {
public:
    const char* Name() const override { return "Chapter2_2Script"; }

    // PAL transition load base 0x1e66f00. Setup 0x1e6a098.
    bool Setup() override {
        victory[0] = {CalcStrCRC("I_NPC2GateVictoryIdle"), CalcStrCRC("TRManNPC2VictoryStopped")};
        victory[1] = {CalcStrCRC("I_NPC5GateVictoryIdle"), CalcStrCRC("TRManNPC5VictoryStopped")};
        victory[2] = {CalcStrCRC("I_NPC6GateVictoryIdle"), CalcStrCRC("TRManNPC6VictoryStopped")};
        tank = dynamic_cast<game::CVehicle*>(game::CPropManager::Get()->FindGenericProp(CalcStrCRC("VHT72Gate")));
        missPoints = CScriptManager::Get()->GetPath("PATankMissPoints");
        missIndex = 0;
        // the HUD hacks: CHUDCmd +0x114 |= 0x8000 (the PC's INDIRECT command), g_HACK_MAX_TARGET_DIST 20
        coop::ForEachView([] {
            game::CHUDCmd::Get()->flags |= 0x8000u;
            game::CMovementCursor::Get()->targetRadius = 20.0f;
        });
        return CMissionScript::Setup();
    }

    void OnActivate(bool on) override {  // 0x1e6a210
        if (!on) return;
        CMissionScript::OnActivate(true);
        auto* scripts = CScriptManager::Get();
        tankDown = scripts->CreateNamedTrigger(CalcStrCRC("TRTankDown"));
        CreateAction(&Chapter2_2::OnTankDown, "Chapter2_2::OnTankDown", tankDown);
        CreateAction(&Chapter2_2::OnCheckAnimTriggers, "Chapter2_2::OnCheckAnimTriggers",
                     CreateManualTrigger(true, true, 0));
        CreateAction(&Chapter2_2::OnVehicleDone, "Chapter2_2::OnVehicleDone",
                     scripts->CreateNamedTrigger(CalcStrCRC("TRTankFire")));
        CreateAction(&Chapter2_2::OnStartSniper, "Chapter2_2::OnStartSniper",
                     scripts->CreateNamedTrigger(CalcStrCRC("TRStartSniper")));
        CreateAction(&Chapter2_2::OnMissileSound1, "Chapter2_2::OnMissileSound1",
                     scripts->CreateNamedTrigger(CalcStrCRC("TRManChopperShoot1")));
        CreateAction(&Chapter2_2::OnMissileSound2, "Chapter2_2::OnMissileSound2",
                     scripts->CreateNamedTrigger(CalcStrCRC("TRManChopperShoot2")));
        CreateAction(&Chapter2_2::OnBradleyDown, "Chapter2_2::OnBradleyDown",
                     CreateTrigger<CDownTrigger>(CalcStrCRC("VH_GateBradley")));
    }

private:
    struct AnimationGate { uint32_t cinematic, stopped; };
    AnimationGate victory[3]{};
    game::CVehicle* tank = nullptr;     // +0x200 (the VHT72Gate CVehicleScript)
    const CPath* missPoints = nullptr;  // +0x204
    int missIndex = 0;                  // +0x208
    CTrigger tankDown;                  // +0x1d4

    // OnTankDown 0x1e4a798 / OnBradleyDown 0x1e4a978: the vehicle's saved particle CRC (CVehicle +0x1ec, which only
    // its LoadSave reads) and ChopperMissileResult on the wreck prop
    static int Wreck(const char* wreck) {
        if (auto* prop = game::CPropManager::Get()->FindGenericProp(CalcStrCRC(wreck)))
            effects::ParticleManager::Get()->CreateEffect(CalcStrCRC("ChopperMissileResult"),
                                                          prop->world->World(prop->node));
        return 0;
    }
    int OnTankDown() { return Wreck("VH_DestroyedTank"); }
    int OnBradleyDown() { return Wreck("VH_bradley_02"); }

    // 0x1e4a868: the tank fires one round (CVehicleScript::PointFire(point, 1 shot, forced)) at the path's next miss
    // point, again 16 s later until the tank is down; past the last point the index starts over the next frame
    int OnVehicleDone() {
        const auto* point = missPoints ? missPoints->GetLocator(missIndex++) : nullptr;
        if (!point) {
            missIndex = 0;
            return 1;
        }
        if (tank) tank->PointFire(point->pos, true, false, 1);
        CreateAction(&Chapter2_2::OnVehicleDone, "Chapter2_2::OnVehicleDone", !tankDown, 16);
        return 0;
    }

    int OnStartSniper() { return 0; }  // 0x1e4a918 only looks OFSniper1 up

    // 0x1e4aa48 / 0x1e4aaf0: a temporary 3D source at the BlackHawk's root
    int OnMissileSound1() {
        if (auto* heli = game::CPropManager::Get()->FindAnimationInstance(CalcStrCRC("VH_air_BlackHawk_02")))
            CSoundEngine::Get()->PlayControlledAt(CalcStrCRC("CinemaFX::ch2_2heliMissileFire"), -1,
                                                  heli->world->World(heli->node).Translation());
        return 0;
    }
    int OnMissileSound2() { return OnMissileSound1(); }

    int OnCheckAnimTriggers() {  // 0x1e6a6e8
        const auto* cinema = game::CCinematicManager::Get();
        const auto playing = cinema->IsDone() ? 0u : cinema->Current();
        for (const auto& gate : victory)
            CScriptManager::Get()->SetManualTrigger(playing != gate.cinematic, gate.stopped);
        return 1;
    }
};
}  // namespace

void Chapter2Register() {
    RegisterScript("Chapter2_2Script", []() -> std::unique_ptr<CScript> { return std::make_unique<Chapter2_2>(); });
    RegisterScript("Chapter2_1Script", []() -> std::unique_ptr<CScript> { return std::make_unique<Chapter2_1>(); });
}
void Chapter2Unregister() {
    UnregisterScript("Chapter2_2Script");
    UnregisterScript("Chapter2_1Script");
}
}  // namespace fsw::script
