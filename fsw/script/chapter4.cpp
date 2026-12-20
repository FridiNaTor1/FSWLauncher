#include "script/chapter4.h"

#include <cstdio>

#include "effects/effects_manager.h"
#include "effects/particles.h"
#include "game/ai.h"
#include "game/ai_cellmap.h"
#include "game/cinematic.h"
#include "game/hud_cmd.h"
#include "game/hud_designators.h"
#include "game/inven.h"
#include "game/movement_cursor.h"
#include "game/objective_manager.h"
#include "game/objects.h"
#include "game/weapon.h"
#include "interface/crc.h"
#include "managers/random_manager.h"
#include "script/training.h"
#include "script/triggers.h"
#include "sound/sound_engine.h"

namespace fsw::script {
namespace {
class CVehicleStreamTrigger final : public CExpression {
public:
    explicit CVehicleStreamTrigger(uint32_t name) : vehicle(name) {}
    bool Update(float) override {
        auto* prop = game::CPropManager::Get()->FindGenericProp(vehicle);
        auto* car = dynamic_cast<game::CVehicle*>(prop);
        return car && car->StreamPlaying();
    }
private:
    uint32_t vehicle;
};

// CVehicleDamageTrigger::Update 0x2fd770. The chapter combines three
// single-counter triggers with OR, at the first stop.
class CVehicleDamageTrigger final : public CExpression {
public:
    explicit CVehicleDamageTrigger(const game::CVehicle* car, bool relative = false)
        : vehicle(car), grenades(relative ? car->grenadeHits : 0),
          artillery(relative ? car->artilleryHits : 0), bullets(relative ? car->bulletHits : 0) {}
    bool Update(float) override {
        return vehicle->grenadeHits > grenades || vehicle->artilleryHits > artillery ||
               vehicle->bulletHits >= bullets + 50;
    }
private:
    const game::CVehicle* vehicle;
    uint32_t grenades, artillery, bullets;
};

// Addresses from the Chapter 6 transition (chapter4.rel at 0x1e5c780).
class Chapter4 final : public CMissionScript {
public:
    const char* Name() const override { return "Chapter4_1Script"; }

    bool Setup() override {  // 0x1e5cb88
        // the tanks' wrecks start hidden (+0x18 bit 33) until OnTankDestroyed puts them where the tanks are
        for (auto& wreck : wrecks) {
            wreck = game::CPropManager::Get()->FindGenericProp(CalcStrCRC(&wreck == &wrecks[0]
                ? "VH_lnd_T72dmg_01_inst" : "VH_lnd_T72dmg_01(1)_inst"));
            if (wreck && wreck->world && wreck->node >= 0) wreck->world->NodeAt(wreck->node).flags |= 2u;
        }
        // +0x30c: true while more than three US soldiers are down; the tank scene's chain waits on its negation
        casualties = CreateTrigger<CCasualitiesTrigger>(3);
        destroyBuilding = CScriptManager::Get()->GetSpawnLocator("LCDestroyBuilding") != nullptr;  // +0x1c8
        // the HUD hack flag 0x8000 (CHUDCmd +0x114): the PC's INDIRECT command needs it
        coop::ForEachView([] { game::CHUDCmd::Get()->flags |= 0x8000u; });
        // the smoke CVehicle::Kill leaves on the technical and the tanks
        for (auto [name, smoke] : {std::pair{"VH_Technical_01", "vehicle_engine_smoke"},
                                   std::pair{"FarTank", "ChopperMissileResult"},
                                   std::pair{"CloseTank", "ChopperMissileResult"}})
            if (auto* car = dynamic_cast<game::CVehicle*>(game::CPropManager::Get()->FindGenericProp(CalcStrCRC(name))))
                car->LoadParticles(CalcStrCRC(smoke));
        const bool ready = CMissionScript::Setup();
        const auto target = CalcStrCRC("Alvarez");
        if (const auto* actor = FindEntityByName("Alvarez"); actor && actor->body) {
            game::CObjectiveManager::Get()->AddObjectObjective(target, &actor->body->curPos,
                CalcStrCRC("script.chapter4_1.OBJ_First"), CalcStrCRC("script.chapter4_1.OBJ_Short_First"));
        }
        game::CObjectiveManager::Get()->AddObjectObjective(CalcStrCRC("VH_Technical_01"), nullptr,
            CalcStrCRC("script.chapter4_1.OBJ_EliminateTechnical"),
            CalcStrCRC("script.chapter4_1.OBJ_Short_EliminateTechnical"));
        game::CObjectiveManager::Get()->AddObjectObjective(CalcStrCRC("FarTank"), nullptr,
            CalcStrCRC("script.chapter4_1.OBJ_StrikeTanks"), CalcStrCRC("script.chapter4_1.OBJ_Short_StrikeTanks"));
        auto* cursor = game::CMovementCursor::Get();
        auto* scripts = CScriptManager::Get();
        for (auto name : {"TRStrike1", "TRStrike2"}) {
            const auto crc = CalcStrCRC(name);
            if (scripts->GetTriggerBox(crc)) {
                cursor->targetTriggers.push_back(crc);
            }
        }
        cursor->supportAvailable = !cursor->targetTriggers.empty();
        const auto exit = CalcStrCRC("TREndGame");
        if (scripts->GetTriggerBox(exit))
            cursor->AddExitTrigger([exit](const scene::Vec3& p) { return CBoxTrigger(exit).PointInside(p); }, exit);
        if (const auto* loc = scripts->GetSpawnLocator("LCFourthObjective"))
            game::CObjectiveManager::Get()->AddObjective(CalcStrCRC("LCFourthObjective"), &loc->pos,
                CalcStrCRC("script.chapter4_1.OBJ_End"), CalcStrCRC("script.chapter4_1.OBJ_Short_End"));
        return ready;
    }

    void OnActivate(bool on) override {  // 0x1e5d5a0
        if (!on) return;
        CMissionScript::OnActivate(true);
        parkingTeam = game::kTeam0;  // +0x6cc
        saved6d0 = 0;                // +0x6d0
        technicalFiring = false;     // +0x6e9
        game::CObjectiveManager::Get()->ActivateObjective(CalcStrCRC("Alvarez"), false);
        auto* scripts = CScriptManager::Get();
        CreateAction(&Chapter4::OnActivateCourtyardSniper, "Chapter4::OnActivateCourtyardSniper",
                     scripts->CreateNamedTrigger(CalcStrCRC("TRActivateSWBalcony")));  // +0x690
        CreateAction(&Chapter4::OnChangeCourtyardSniper, "Chapter4::OnChangeCourtyardSniper",
                     scripts->CreateNamedTrigger(CalcStrCRC("TRStartNearTankPt2")));  // +0x6a4
        CreateAction(&Chapter4::OnTechnicalDestroyed, "Chapter4::OnTechnicalDestroyed",
                     CreateTrigger<CDownTrigger>(CalcStrCRC("VH_Technical_01")));
        CreateAction(&Chapter4::OnTechnicalGunnerKilled, "Chapter4::OnTechnicalGunnerKilled",
                     CreateTrigger<CDownTrigger>(FindEntityByName("truck_dude")));
        tankScene = CreateTrigger<CBoxTrigger>(CalcStrCRC("TRStartTankScene"));  // +0x550
        CreateAction(&Chapter4::OnTankStart, "Chapter4::OnTankStart", tankScene);
        CreateAction(&Chapter4::OnStartTechnical, "Chapter4::OnStartTechnical",
                     CreateTrigger<CBoxTrigger>(CalcStrCRC("TRActivateTechnical")) ||
                     CreateTrigger<CBoxTrigger>(CalcStrCRC("ZoneA")));
        attacking = CreateManualTrigger(false, true, CalcStrCRC("TRMortarAttacking"));
        CreateAction(&Chapter4::OnTankDestroyed, "Chapter4::OnTankDestroyed",
                     CreateTrigger<CDownTrigger>(CalcStrCRC("FarTank")) &&
                     CreateTrigger<CDownTrigger>(CalcStrCRC("CloseTank")));
        CreateAction(&Chapter4::OnIndirectAttackCall, "Chapter4::OnIndirectAttackCall",
                     CreateTrigger<CSpecialAssetTrigger>());
        courtyard = CreateTrigger<CBoxTrigger>(CalcStrCRC("TRCourtyardEnter"));
        CreateAction(&Chapter4::OnCourtyard, "Chapter4::OnCourtyard", courtyard);
        auto down = CreateTrigger<CDownTrigger>(CalcStrCRC("VH_HMMV1"));
        CreateAction(&Chapter4::OnHumveeDestroyed, "Chapter4::OnHumveeDestroyed", down);
        CreateAction(&Chapter4::OnDoomedHumvee, "Chapter4::OnDoomedHumvee",
                     CreateTrigger<CBoxTrigger>(CalcStrCRC("TR_HMMV2_Start")));
        CreateAction(&Chapter4::OnHMMVDown, "Chapter4::OnHMMVDown", down);
    }

    // LoadSave 0x1e5c910 (before CMissionScript's): the parking-lot team (+0x6cc), +0x6d0 (only zeroed by OnActivate
    // and kept here) and whether the technical fires from ZoneB (+0x6e9). A load with that bit gives the technical
    // the same CAIVehiclePointFireAction OnAtZoneB starts (the AI actions are not in the save).
    void LoadSave(CBitStream& stream, bool save) override {
        if (save) {
            stream.WriteBits(parkingTeam, 32);
            stream.WriteBits(saved6d0, 32);
            stream.WriteBit(technicalFiring);
            return;
        }
        parkingTeam = stream.Read32Bits();
        saved6d0 = stream.Read32Bits();
        technicalFiring = stream.ReadBit();
        // (a destroyed technical's actor is out: CAIManager does not run its actions, so it is not given one here)
        if (technicalFiring)
            if (auto* car = Technical(); car && !car->out) car->PointFire({}, false, true);
    }

private:
    // 0x1e41a38: the balcony gunner (+0x1c0, OFSWBalcony1 from Setup) active, five suppressive bursts at
    // LC_CourtSniper (SuppressiveFire's bool false: no point mode), OnChangeCourtyardSniper 2 s later
    int OnActivateCourtyardSniper() {
        auto* gunner = FindEntityByName("OFSWBalcony1");
        SetHumanActive(gunner, true);
        if (const auto* mark = CScriptManager::Get()->GetSpawnLocator("LC_CourtSniper"))
            HumanSuppressiveFire(gunner, mark->pos, false, 0.0f, 5);
        CreateAction(&Chapter4::OnChangeCourtyardSniper, "Chapter4::OnChangeCourtyardSniper",
                     CreateTrigger<CTimerTrigger>(2.0f, false, true, false));
        return 0;
    }
    // 0x1e41b38: his behaviour's manual trigger, both waits killed
    int OnChangeCourtyardSniper() {
        CScriptManager::Get()->SetManualTrigger(true, CalcStrCRC("TR_ActivateCourtyardSniper"));
        KillAction(&Chapter4::OnActivateCourtyardSniper, "Chapter4::OnActivateCourtyardSniper", true);
        KillAction(&Chapter4::OnChangeCourtyardSniper, "Chapter4::OnChangeCourtyardSniper", true);
        return 0;
    }

    CTrigger courtyard, casualties, tankScene;
    game::CProp* wrecks[2] = {};  // +0x6d4, +0x6d8
    bool destroyBuilding = false;
    uint32_t parkingTeam = 0;
    uint32_t saved6d0 = 0;
    bool technicalFiring = false;

    void AllowAtEaseChange(bool allow) {
        for (int role : {4, 1, 2, 3}) {
            if (auto* actor = FindCharacterByRole(role, parkingTeam)) {
                if (allow) actor->flags98 |= 1u << 18;
                else actor->flags98 &= ~(uint64_t(1) << 18);
            }
        }
    }

    int OnCourtyard() {  // 0x1e5fc58
        const auto* box = static_cast<CBoxTrigger*>(courtyard.get());
        parkingTeam = box->enteredTeam == 1 ? game::kTeam0 : game::kTeam1;
        AllowAtEaseChange(false);
        if (auto* alvarez = FindEntityByName("Alvarez")) alvarez->flags98 &= ~uint64_t(0x1000);
        const auto clip = CalcStrCRC(parkingTeam == game::kTeam0 ? "C_ChapterSeven_ParkingLot_Alpha"
                                                                  : "C_ChapterSeven_ParkingLot_Bravo");
        game::CCinematicManager::Get()->StartCinematic(FindCharacterByRole(4, parkingTeam), clip,
                                                      false, true, nullptr, 1, true, true);
        CreateAction(&Chapter4::EndParkingLot, "Chapter4::EndParkingLot", CreateTrigger<CCinematicTrigger>(0u));
        return 0;
    }

    int EndParkingLot() {  // 0x1e5ff40
        AllowAtEaseChange(true);
        auto* objectives = game::CObjectiveManager::Get();
        objectives->DeActivateObjective(CalcStrCRC("Alvarez"));
        objectives->ActivateObjective(CalcStrCRC("VH_Technical_01"), false);
        return 0;
    }

    game::CVehicle* Technical() const {
        return dynamic_cast<game::CVehicle*>(game::CPropManager::Get()->FindGenericProp(CalcStrCRC("VH_Technical_01")));
    }

    int OnStartTechnical() {  // 0x1e60100
        auto* car = Technical();
        if (!car || !car->Playback("chp1_1_technical_01.stream")) return 0;
        CreateAction(&Chapter4::OnAtZoneC, "Chapter4::OnAtZoneC",
                     !CreateTrigger<CVehicleStreamTrigger>(car->actorName));
        return 0;
    }

    int OnAtZoneC() {  // 0x1e60980
        auto* car = Technical();
        if (!car) return 0;
        const auto zone = CreateTrigger<CBoxTrigger>(CalcStrCRC("ZoneB"));
        CreateAction(&Chapter4::OnMoveToZoneB, "Chapter4::OnMoveToZoneB",
                     zone || CreateTrigger<CVehicleDamageTrigger>(car));
        return 0;
    }

    int OnMoveToZoneB() {  // 0x1e60418
        auto* car = Technical();
        if (!car || !car->Playback("chp1_1_technical_02.stream")) return 0;
        CSoundEngine::Get()->PlayOnReleased3DSource(CalcStrCRC("CinemaFX::ch4_1TechnicalPeelOut"), -1,
                                                    car->world->World(car->node).Translation());
        CreateAction(&Chapter4::OnAtZoneB, "Chapter4::OnAtZoneB",
                     !CreateTrigger<CVehicleStreamTrigger>(car->actorName));
        return 0;
    }

    int OnAtZoneB() {  // 0x1e605a0
        auto* car = Technical();
        if (!car) return 0;
        // Setup receives a zero vector despite the preceding locator
        // lookup. The tracking action uses the current contact instead.
        technicalFiring = true;  // +0x6e9
        car->PointFire({}, false, true);
        // The second stop measures new hits from the current counters.
        CreateAction(&Chapter4::OnKillTechnical, "Chapter4::OnKillTechnical",
                     CreateTrigger<CVehicleDamageTrigger>(car, true));
        return 0;
    }

    int OnTechnicalDestroyed() {  // 0x1e60da8
        if (auto* car = Technical())
            effects::ParticleManager::Get()->CreateEffect(CalcStrCRC("vehicle_explosion_sm"),
                                                          car->world->World(car->node).Translation());
        return 0;
    }

    int OnKillTechnical() {  // 0x1e60228
        auto* car = Technical();
        if (!car) return 0;
        OnTechnicalDestroyed();
        car->Kill();
        auto* gunner = FindEntityByName("truck_dude");
        if (gunner && gunner->body) gunner->body->invincible = false;
        CreateAction(&Chapter4::OnTechnicalCinematic, "Chapter4::OnTechnicalCinematic",
                     CreateTrigger<CDownTrigger>(gunner));
        return 0;
    }

    int OnTechnicalCinematic() {  // 0x1e61c70
        auto* car = Technical();
        if (!car) return 0;
        const auto pos = car->world->World(car->node).Translation();
        auto distanceSquared = [pos](game::CAISoldier* actor) {
            const auto delta = actor->GetFeetPos() - pos;
            return scene::Dot(delta, delta);
        };
        auto* alpha = FindCharacterByRole(4, game::kTeam0);
        auto* bravo = FindCharacterByRole(4, game::kTeam1);
        auto* root = alpha && (!bravo || distanceSquared(alpha) < distanceSquared(bravo)) ? alpha : bravo;
        const auto clip = CalcStrCRC("C_ChapterSeven_HelpingHands");
        game::CCinematicManager::Get()->StartCinematic(root, clip, false, true, nullptr, 1, true, true);
        CreateAction(&Chapter4::OnTechnicalCinematicDone, "Chapter4::OnTechnicalCinematicDone",
                     CreateTrigger<CCinematicTrigger>(clip));
        return 0;
    }

    int OnTechnicalCinematicDone() {  // 0x1e61f18
        CScriptManager::Get()->SetManualTrigger(true, CalcStrCRC("TRManTechnicalCinemaDone"));
        return 0;
    }

    int OnTechnicalGunnerKilled() {  // 0x1e60d30
        auto* objectives = game::CObjectiveManager::Get();
        objectives->DeActivateObjective(CalcStrCRC("VH_Technical_01"));
        objectives->ActivateObjective(CalcStrCRC("FarTank"), false);
        return 0;
    }

    CTrigger attacking;
    int shot = 0, effect = 0;

    void RangingLine(const char* name, float delay) {
        auto* caller = FindCharacterByRole(4, game::CMovementCursor::Get()->supportCaller);
        game::CCinematicManager::Get()->StartCinematic(caller, CalcStrCRC(name), false, false, nullptr, 1, true, true);
        CreateAction(&Chapter4::OnFireIndirectAttack, "Chapter4::OnFireIndirectAttack",
                     CreateTrigger<CCinematicTrigger>(0u), delay);
    }

    int OnIndirectAttackCall() {  // 0x1e60ec0
        auto* cursor = game::CMovementCursor::Get();
        cursor->supportRequested = false;
        if (auto* leader = FindCharacterByRole(4, cursor->supportCaller)) {
            leader->flags98 &= ~(uint64_t(1) << 18);
            leader->KillActions();  // CHumanScript::KillAIActions 0x2dfa90 respects atomic orders.
        }
        RangingLine("I_ChapterSeven_RangingStart", 2);
        CScriptManager::Get()->SetManualTrigger(true, CalcStrCRC("TRMortarAttacking"));
        return 0;
    }

    int OnMissedShotDialog() {  // 0x1e61520
        RangingLine("I_ChapterSeven_RangingMissed", 5);
        return 0;
    }

    int OnFireIndirectAttack() {  // 0x1e610c8
        auto* scripts = CScriptManager::Get();
        const auto* path = scripts->GetPath("PAMortarRanging");
        const auto* point = path ? path->GetLocator(shot++) : nullptr;
        if (!point) {
            scripts->SetManualTrigger(false, CalcStrCRC("TRMortarAttacking"));
            return 0;
        }
        if (shot > 2) scripts->SetManualTrigger(true, CalcStrCRC("TRManualFinalStrikeStarted"));
        auto start = point->pos;
        start.y = 10;
        ScriptFireRPG(start, start + scene::Vec3{0, -5, 0});
        auto impact = CreateTrigger<CTimerTrigger>(.8f, false, true, false);
        if (shot == 3) CreateAction(&Chapter4::OnKillFarTank, "Chapter4::OnKillFarTank", impact);
        else if (shot == 4) CreateAction(&Chapter4::OnKillNearTank, "Chapter4::OnKillNearTank", impact);
        else CreateAction(&Chapter4::OnFakeEffect, "Chapter4::OnFakeEffect", impact);
        if (shot < 3) CreateAction(&Chapter4::OnMissedShotDialog, "Chapter4::OnMissedShotDialog", impact);
        else CreateAction(&Chapter4::OnFireIndirectAttack, "Chapter4::OnFireIndirectAttack", attacking, 1);
        return 0;
    }

    int OnFakeEffect() {  // 0x1e614a0
        const auto* path = CScriptManager::Get()->GetPath("PAMortarRanging");
        if (const auto* point = path ? path->GetLocator(effect++) : nullptr)
            effects::ParticleManager::Get()->CreateEffect(CalcStrCRC("artillery_explosion_ground"), point->pos);
        return 0;
    }

    int KillTank(const char* name) {
        auto* car = dynamic_cast<game::CVehicle*>(game::CPropManager::Get()->FindGenericProp(CalcStrCRC(name)));
        if (!car) return 0;
        car->Kill();
        const auto pos = car->world->World(car->node).Translation();
        CSoundEngine::Get()->PlayControlledAt(CalcStrCRC("CinemaFX::ch4_1fire_big"), -1, pos);
        effects::ParticleManager::Get()->CreateEffect(CalcStrCRC("choppermissileexplosion"), pos);
        return 0;
    }
    int OnKillFarTank() { return KillTank("FarTank"); }  // 0x1e61658
    int OnKillNearTank() { return KillTank("CloseTank"); }  // 0x1e617c8

    // 0x1e5f0e0: both tanks out of play (CVehicleScript::SetActive(false): CVehicle::DeActivate), each wreck shown
    // at its tank's world matrix with y 0 (the local matrix; UpdateWorldMatrix) and its AI cell active there, the
    // last objective, then OnDoneWithMortars 20 s later
    int OnTankDestroyed() {
        static constexpr const char* tanks[2] = {"CloseTank", "FarTank"};
        for (int i = 0; i < 2; ++i) {
            auto* wreck = wrecks[i];
            if (wreck && wreck->world && wreck->node >= 0) wreck->world->NodeAt(wreck->node).flags &= ~2u;
            auto* tank = dynamic_cast<game::CVehicle*>(game::CPropManager::Get()->FindGenericProp(CalcStrCRC(tanks[i])));
            if (!tank) continue;
            tank->SetScriptActive(false);
            if (!wreck || !wreck->world || wreck->node < 0 || !tank->world || tank->node < 0) continue;
            auto m = tank->world->World(tank->node);
            m.m[3][1] = 0.0f;
            wreck->world->SetLocal(wreck->node, m);
        }
        for (int i = 0; i < 2; ++i) {
            auto* wreck = wrecks[i];
            if (!wreck || !wreck->aiCell || !wreck->world || wreck->node < 0) continue;
            wreck->aiCell->SetActive(true);
            wreck->aiCell->ClearFootprint();
            wreck->aiCell->SetMatrix(wreck->world->World(wreck->node));
            wreck->aiCell->CalcFootprint();
        }
        game::CMovementCursor::Get()->LevelComplete(true);
        auto* goals = game::CObjectiveManager::Get();
        goals->DeActivateObjective(CalcStrCRC("FarTank"));
        if (CScriptManager::Get()->GetSpawnLocator("LCFourthObjective"))
            goals->ActivateObjective(CalcStrCRC("LCFourthObjective"), false);
        CreateAction(&Chapter4::OnDoneWithMortars, "Chapter4::OnDoneWithMortars",
                     CreateTrigger<CTimerTrigger>(20.0f, false, true, false));
        return 0;
    }
    // 0x1e60ca0: CScriptManager::IHateWaiting (a counter only reset and counted down: nothing to do)
    int OnDoneWithMortars() { return 0; }

    // The tank scene. OnTankStart 0x1e5ec68: the first soldier inside TRStartTankScene (the box trigger's entity)
    // within 1 m of LCTankCinema1 (the triggered cinema walks the team leader there) starts OnCloseTankMove; from
    // there each step waits a delay on the negated casualties trigger (+0x30c): OnCloseTankMove 0x1e5ef28 5 s ->
    // OnFarTankMove 0x1e5ef78 5 s -> OnTankFire 0x1e5efd8 (with LCDestroyBuilding) 4.5 s -> OnKillInsurgents
    // 0x1e5f030 (an explosion at LCSecondaryTankExplosion; OnCloseTankScare 2 s, OnWindowRPGs 5 s) -> OnWindowRPGs
    // 0x1e5ed68 (an RPG from a window, again every 15 s). The voices are CScript::PlaySound (2D).
    int OnTankStart() {
        const auto* box = static_cast<const CBoxTrigger*>(tankScene.get());
        CreateAction(&Chapter4::OnCloseTankMove, "Chapter4::OnCloseTankMove",
                     CreateTrigger<CLocatorTrigger>(CScriptManager::Get()->GetSpawnLocator("LCTankCinema1"),
                                                    box ? box->entity : nullptr, 1.0f));
        CSoundEngine::Get()->Play(CalcStrCRC("CinemaFX::ch4_1civVoices"));
        return 0;
    }
    int OnCloseTankMove() {
        CreateAction(&Chapter4::OnFarTankMove, "Chapter4::OnFarTankMove", !casualties, 5.0f);
        return 0;
    }
    int OnFarTankMove() {
        CreateAction(&Chapter4::OnTankFire, "Chapter4::OnTankFire", !casualties, 5.0f);
        return 0;
    }
    int OnTankFire() {
        if (destroyBuilding) CreateAction(&Chapter4::OnKillInsurgents, "Chapter4::OnKillInsurgents", !casualties, 4.5f);
        return 0;
    }
    int OnKillInsurgents() {
        // CScript::CreateExplosion 0x2eaaf0: CExplosion::CreateExplosion type 0, no owner, no velocity (the radius
        // argument is not used)
        if (const auto* at = CScriptManager::Get()->GetSpawnLocator("LCSecondaryTankExplosion"))
            effects::EffectsManager::Get()->CreateExplosion(at->pos, 0, ~0u, {});
        CreateAction(&Chapter4::OnCloseTankScare, "Chapter4::OnCloseTankScare", !casualties, 2.0f);
        CreateAction(&Chapter4::OnWindowRPGs, "Chapter4::OnWindowRPGs", !casualties, 5.0f);
        return 0;
    }
    int OnCloseTankScare() { return 0; }  // 0x1e5efc8
    int OnWindowRPGs() {
        auto* sm = CScriptManager::Get();
        const auto* window1 = sm->GetSpawnLocator("LCRocketWindow1");
        const auto* window2 = sm->GetSpawnLocator("LCRocketWindow2");
        const auto* misses = sm->GetPath("PAInsurgentRPGMisses");
        auto* rand = CRandomManager::Get()->GetMissionRand();
        const auto* target = misses ? misses->GetLocator(int(rand->GetRand(4))) : nullptr;
        const bool second = rand->GetRand(2) == 0;
        const auto* from = second ? window2 : window1;
        if (from && target) ScriptFireRPG(from->pos, target->pos);
        if (second) CreateAction(&Chapter4::OnFireAtWindow2, "Chapter4::OnFireAtWindow2", !casualties, 2.0f);
        else CreateAction(&Chapter4::OnFireAtWindow1, "Chapter4::OnFireAtWindow1", !casualties, 2.0f);
        CreateAction(&Chapter4::OnWindowRPGs, "Chapter4::OnWindowRPGs", !casualties, 15.0f);
        return 0;
    }
    int OnFireAtWindow1() { return 0; }  // 0x1e5ef18
    int OnFireAtWindow2() { return 0; }  // 0x1e5ef20

    int OnDoomedHumvee() {  // 0x1e5e998
        CSoundEngine::Get()->Play(CalcStrCRC("CinemaFX::hummerBy1ch4_1"));
        return 0;
    }
    int OnHumveeDestroyed() {  // 0x1e5f870
        CreateAction(&Chapter4::OnHumveeDestroyed2, "Chapter4::OnHumveeDestroyed2",
                     CreateManualTrigger(true, true, 0), 2);
        game::CCinematicManager::Get()->Continue();
        CreateAction(&Chapter4::OnExitHumvee, "Chapter4::OnExitHumvee",
                     !CreateTrigger<CVehicleStreamTrigger>(CalcStrCRC("VH_HMMV2")), 1);
        return 0;
    }
    int OnHMMVDown() {  // 0x1e61ba0
        if (auto* wreck = game::CPropManager::Get()->FindGenericProp(CalcStrCRC("HumveeCorpseInstancer")))
            effects::ParticleManager::Get()->CreateEffect(CalcStrCRC("ChopperMissileResult"),
                                                          wreck->world->World(wreck->node));
        return 0;
    }
    int OnHumveeDestroyed2() {  // 0x1e5f9e8
        CreateAction(&Chapter4::OnExitHumvee2, "Chapter4::OnExitHumvee2",
                     !CreateTrigger<CVehicleStreamTrigger>(CalcStrCRC("VH_HMMV4")), 1);
        return 0;
    }
    int OnExitHumvee() {  // 0x1e5e9d8
        game::CCinematicManager::Get()->Continue();
        return 0;
    }
    int OnExitHumvee2() { return 0; }  // 0x1e5ea00
};

class Chapter4_2 final : public CMissionScript {
public:
    const char* Name() const override { return "Chapter4_2Script"; }

    void OnActivate(bool on) override {  // 0x1e43350
        if (!on) return;
        CMissionScript::OnActivate(true);
        CreateAction(&Chapter4_2::OnRescuedQuadCinematic, "Chapter4_2::OnRescuedQuadCinematic",
                     CreateManualTrigger(false, true, CalcStrCRC("TRManualQuadCineDone")));
        removeCharlie = CreateManualTrigger(false, true, CalcStrCRC("TR_RemoveCharlie"));
        OnRemoveThirdAsset();
        CreateAction(&Chapter4_2::OnBMPDown, "Chapter4_2::OnBMPDown",
                     CreateTrigger<CDownTrigger>(CalcStrCRC("VH_lnd_BMP_01")));
        CreateAction(&Chapter4_2::OnBrakeSound, "Chapter4_2::OnBrakeSound",
                     CreateTrigger<CBoxTrigger>(CalcStrCRC("TR_M923StartBraking")));
        gun = CreateManualTrigger(false, true, CalcStrCRC("TR_BMPGunSound"));
        CreateAction(&Chapter4_2::OnBMPGunSound, "Chapter4_2::OnBMPGunSound", gun);
        auto* scripts = CScriptManager::Get();
        CreateAction(&Chapter4_2::OnDeactivateSoldiers, "Chapter4_2::OnDeactivateSoldiers",
                     scripts->CreateNamedTrigger(CalcStrCRC("TRDeactivateQuadGuys")));
        CreateAction(&Chapter4_2::OnThirdAssetBulletProof, "Chapter4_2::OnThirdAssetBulletProof",
                     scripts->CreateNamedTrigger(CalcStrCRC("TRBMPDemoRight")) ||
                         scripts->CreateNamedTrigger(CalcStrCRC("TRBMPDemoLeft")));
        CreateAction(&Chapter4_2::OnFadeOut, "Chapter4_2::OnFadeOut",
                     scripts->CreateNamedTrigger(CalcStrCRC("TR_Fadeout")));
        // OnTakeThirdAsset 0x1e44340 (on TRATFirePosition1..14) only queues OnReturnThirdAsset 0x1e443c8, which is
        // empty on PAL: nothing to port
    }

private:
    CTrigger gun, removeCharlie;

    // OnRescuedQuadCinematic 0x1e44560, AddThirdAsset 0x1e43040.
    int OnRescuedQuadCinematic() {
        auto* actor = FindEntityByName("NPCSoldier2");
        if (actor && actor->human) {
            if (auto* team = game::CAIManager::Get()->AddThirdAssetMember(actor)) {
                actor->threatTracker.SetThreatLock(false, nullptr);
                actor->human->ShareInven(game::CInvenManager::Get()->GetTeamInven(3));
                coop::ForEachView([&] {
                    auto* hud = game::CHUDDesignatorManager::Get();
                    hud->SetupThirdAssetDesignator(team);
                    hud->DynamicCreateDesignator(actor);
                });
            }
        }
        CreateAction(&Chapter4_2::OnRemoveThirdAsset, "Chapter4_2::OnRemoveThirdAsset", removeCharlie);
        return 0;
    }

    // OnRemoveThirdAsset 0x1e445d8, RemoveThirdAsset 0x1e43180.
    int OnRemoveThirdAsset() {
        game::CAIManager::Get()->RemoveThirdAssetMember(FindEntityByName("NPCSoldier2"));
        coop::ForEachView([] {
            game::CHUDDesignatorManager::Get()->ClearThirdAssetDesignator();
            auto* hud = game::CHUDCmd::Get();
            if (hud->GetCurrTeam() == 3) hud->SwitchTeams(hud->GetDefaultTeam(), true);
        });
        return 0;
    }

    // 0x1e440a8: the scripts of US_Quad1..US_Quad4 inactive (MGetScript, vtable 0xd4 SetActive(false))
    int OnDeactivateSoldiers() {
        char name[32];
        for (int i = 1; i < 5; ++i) {
            std::snprintf(name, sizeof name, "US_Quad%d", i);
            if (auto* actor = FindEntityByName(name)) SetHumanActive(actor, false);
        }
        return 0;
    }
    // 0x1e445f8: NPCSoldier2 (+0x494) gets the BulletProof bit (+0x98 bit 33) once the BMP demo starts
    int OnThirdAssetBulletProof() {
        if (auto* actor = FindEntityByName("NPCSoldier2")) actor->flags98 |= uint64_t(1) << 33;
        return 0;
    }
    int OnFadeOut() {  // 0x1e43f40
        FadeOut(0.3f);
        return 0;
    }

    bool repeated = false;

    // OnBMPDown / OnBrakeSound / OnBMPGunSound: Get3DSource, parented to the prop, CSoundSource::Play, and the source
    // is never released (it stays active, counted by GetSourceLoad, and follows the prop for the rest of the level)
    std::vector<std::shared_ptr<CSoundSource>> sources;
    void PlayAt(game::CProp* prop, const char* name) {
        if (!prop) return;
        auto* engine = CSoundEngine::Get();
        auto source = sources.emplace_back(engine->Get3DSource());
        source->position = prop->world->World(prop->node).Translation();
        auto sound = engine->PlayControlledOn(source, CalcStrCRC(name), -1, true);
        if (!sound || !sound->bolt) return;
        CScriptManager::Get()->CreateScriptAction(this, CalcStrCRC("Chapter4_2::UpdateSound"), [prop, sound, source] {
            if (!sound->bolt) return 0;
            CSoundEngine::Get()->MoveSource(*source, prop->world->World(prop->node).Translation());
            return 1;
        }, CreateManualTrigger(true, true, 0));
    }

    int OnBMPDown() {  // 0x1e44658
        if (auto* wreck = game::CPropManager::Get()->FindGenericProp(CalcStrCRC("VH_lnd_BMP_destroyed"))) {
            effects::ParticleManager::Get()->CreateEffect(CalcStrCRC("ChopperMissileResult"),
                                                          wreck->world->World(wreck->node));
            PlayAt(wreck, "Ambient::amb_fire_med");
        }
        return 0;
    }
    int OnBrakeSound() {  // 0x1e43f70
        PlayAt(game::CPropManager::Get()->FindGenericProp(CalcStrCRC("VH_M923_02")), "CinemaFX::ch4_2Brakes");
        return 0;
    }
    int OnBMPGunSound() {  // 0x1e44738
        if (!repeated) {
            repeated = true;
            CreateAction(&Chapter4_2::OnBMPGunSound, "Chapter4_2::OnBMPGunSound", gun, 11);
        }
        PlayAt(game::CPropManager::Get()->FindGenericProp(CalcStrCRC("VH_lnd_BMP_01")), "CinemaFX::ch4_2bmp");
        return 0;
    }
};
}  // namespace

void Chapter4Register() {
    RegisterScript("Chapter4_2Script", []() -> std::unique_ptr<CScript> { return std::make_unique<Chapter4_2>(); });
    RegisterScript("Chapter4_1Script", []() -> std::unique_ptr<CScript> { return std::make_unique<Chapter4>(); });
}
void Chapter4Unregister() {
    UnregisterScript("Chapter4_2Script");
    UnregisterScript("Chapter4_1Script");
}
}  // namespace fsw::script
