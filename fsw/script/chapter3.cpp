#include "script/chapter3.h"

#include "effects/effects_manager.h"
#include "effects/particles.h"
#include "game/ai.h"
#include "game/ai_cellmap.h"
#include "game/camera.h"
#include "game/cinematic.h"
#include "game/hud_cmd.h"
#include "game/inven.h"
#include "network/session.h"
#include "network/team_order.h"
#include "game/movement_cursor.h"
#include "game/objective_manager.h"
#include "game/objects.h"
#include "game/physics.h"
#include "game/weapon.h"
#include "interface/crc.h"
#include "main/location.h"
#include "managers/random_manager.h"
#include "mmi/system.h"
#include "script/checkpoint.h"
#include "script/training.h"
#include "script/triggers.h"
#include "sound/sound_engine.h"
#include "ui/shell.h"

#include <algorithm>

namespace fsw::script {
namespace {
// CVehicleDamageTrigger::Update (0x2fd770), only +0x268 enabled here.
class ConvoyDamage final : public CExpression {
public:
    explicit ConvoyDamage(const game::CVehicle* unit) : vehicle(unit) {}
    bool Update(float) override { return vehicle->artilleryHits >= 2; }

private:
    const game::CVehicle* vehicle;
};

class Chapter3_1 final : public CMissionScript {
public:
    const char* Name() const override { return "Chapter3_1Script"; }

    ~Chapter3_1() override {
        if (rotor) rotor->Stop(true);
    }

    bool Setup() override {  // 0x1e3a510
        CMissionScript::Setup();
        auto add = [](const char* name, const char* text, const char* brief) {
            if (auto* l = CScriptManager::Get()->GetSpawnLocator(name))
                game::CObjectiveManager::Get()->AddObjective(CalcStrCRC(name), &l->pos,
                                                            CalcStrCRC(text), CalcStrCRC(brief));
        };
        add("Obj_MassGrave", "script.chapter3_1.Obj_MassGrave_Save", "script.chapter3_1.Obj_Short_MassGrave_Save");
        add("Obj_CASEVAC", "script.chapter3_1.Obj_WCASEVAC_Find", "script.chapter3_1.Obj_Short_WCASEVAC_Find");
        chopper = game::CPropManager::Get()->FindAnimationInstance(CalcStrCRC("dropchopper"));
        // the smoke CVehicle::Kill leaves on the doomed tank and the encounter BMP (+0x3ec, +0x3f4)
        for (auto name : {"DoomedTank", "VH_TankEnc3_BMP"})
            if (auto* car = dynamic_cast<game::CVehicle*>(game::CPropManager::Get()->FindGenericProp(CalcStrCRC(name))))
                car->LoadParticles(CalcStrCRC("ChopperMissileResult"));
        // +0x3fc: the BMP's wreck starts hidden (+0x18 bit 33) until OnBMPHit puts it where the BMP is
        bmpWreck = game::CPropManager::Get()->FindGenericProp(CalcStrCRC("VH_lnd_BMP_03_inst"));
        if (bmpWreck && bmpWreck->world && bmpWreck->node >= 0) bmpWreck->world->NodeAt(bmpWreck->node).flags |= 2u;
        return true;
    }

    void OnActivate(bool on) override {  // 0x1e3aa78
        if (!on) return;
        CMissionScript::OnActivate(true);
        game::CObjectiveManager::Get()->ActivateObjective(CalcStrCRC("Obj_CASEVAC"), false);
        auto first = CreateTrigger<CBoxTrigger>(CalcStrCRC("TR_MassGraveAmbushCall"));
        auto second = CreateTrigger<CBoxTrigger>(CalcStrCRC("TR_MassGraveAmbushCall2"));
        complete = CreateManualTrigger(false, true, CalcStrCRC("MTR_Mass_Grave_Complete_COPY"));
        CreateAction(&Chapter3_1::OnMassGraveApproach1, "Chapter3_1::OnMassGraveApproach1", first && !complete);
        CreateAction(&Chapter3_1::OnMassGraveApproach2, "Chapter3_1::OnMassGraveApproach2", second && !complete);
        CreateAction(&Chapter3_1::OnEncounter1Cleared, "Chapter3_1::OnEncounter1Cleared", first || second);
        occupied = CreateTrigger<CBoxTrigger>(CalcStrCRC("TR_MGAmb_OpforCheck"));
        CreateAction(&Chapter3_1::OnMassGraveDeathCheck, "Chapter3_1::OnMassGraveDeathCheck", occupied);
        evacuation = CreateTrigger<CBoxTrigger>(CalcStrCRC("TR_CASEVACAmb_EnemyDeathCheck"));
        CreateAction(&Chapter3_1::OnCASEVACDeathCheck, "Chapter3_1::OnCASEVACDeathCheck", evacuation);
        CreateAction(&Chapter3_1::OnMassGraveAmmo, "Chapter3_1::OnMassGraveAmmo",
                     CreateManualTrigger(false, true, CalcStrCRC("MTR_MassGrave_ConversationOver")));
        auto* props = game::CPropManager::Get();
        auto* scripts = CScriptManager::Get();
        convoy = dynamic_cast<game::CVehicle*>(props->FindGenericProp(CalcStrCRC("DoomedTank")));
        if (convoy) {
            arrival = CreateTrigger<CBoxTrigger>(CalcStrCRC("DoomedTankBox"));
            CreateAction(&Chapter3_1::OnShootAtTank, "Chapter3_1::OnShootAtTank", arrival);
            CreateAction(&Chapter3_1::OnDestroyTank, "Chapter3_1::OnDestroyTank", CreateTrigger<ConvoyDamage>(convoy));
        }
        // +0x24c: the encounter BMP's damage trigger (CVehicleDamageTrigger(BMP, 2, -1, -1), as the doomed tank's)
        bmp = dynamic_cast<game::CVehicle*>(props->FindGenericProp(CalcStrCRC("VH_TankEnc3_BMP")));
        if (bmp) CreateAction(&Chapter3_1::OnBMPHit, "Chapter3_1::OnBMPHit", CreateTrigger<ConvoyDamage>(bmp));
        // The mass grave's edge starts blocked (CAICellmap::BlockEdge, not the script manager's saved list); the
        // level's cell edge behaviour opens it.
        if (const auto* edge = scripts->GetSpawnLocator("Edge_MassGrave1"))
            game::CAICellmap::Get()->BlockEdge(edge->pos, true, false);
        CreateAction(&Chapter3_1::OnBradleyFireAtUnit, "Chapter3_1::OnBradleyFireAtUnit",
                     scripts->CreateNamedTrigger(CalcStrCRC("TR_TankEnc3_TankFire")));
        CreateAction(&Chapter3_1::OnFireOneRocket, "Chapter3_1::OnFireOneRocket",
                     scripts->CreateNamedTrigger(CalcStrCRC("TR_Man_Gates_ReadytoFire")));
        CreateAction(&Chapter3_1::OnHideBodies, "Chapter3_1::OnHideBodies",
                     scripts->CreateNamedTrigger(CalcStrCRC("TR_CASEVAC2_Bodies_Clear")));
        CreateAction(&Chapter3_1::OnDeactivateEveryone, "Chapter3_1::OnDeactivateEveryone",
                     scripts->CreateNamedTrigger(CalcStrCRC("TR_CheckGPS_Incidental")));
        CreateAction(&Chapter3_1::OnEndCine, "Chapter3_1::OnEndCine",
                     scripts->CreateNamedTrigger(CalcStrCRC("TR_TankEnc3_TankFire")));
        if (ResumeCheckpoint(Checkpoint::Oscar)) {
            // The checkpoint skips the intro cinematic that releases CAM_INTROPOS.
            RestoreCamera(false);
            OnHideChopper();
            MMI::BootLog("Chapter3_1: resumed Oscar");
            return;
        }
        // OnIntro 0x1e3b950, OnStartIntro 0x1e3c198 and OnStartChopper 0x1e3bd20.
        FadeIn(0.25f);
        game::CCinematicManager::Get()->StartCinematic(FindCharacterByRole(4, 0x61404271),
            CalcStrCRC("C_ChapterFive_Intro"), false, true, nullptr, 1, true, true);
        CreateAction(&Chapter3_1::OnIntroDone, "Chapter3_1::OnIntroDone", CreateTrigger<CCinematicTrigger>(0u));
        auto ready = CreateManualTrigger(true, true, 0);
        if (chopper) {
            chopper->elapsed = 0;
            chopper->world->NodeAt(chopper->node).flags &= ~2u;
            rotor = CSoundEngine::Get()->PlayControlledAt(CalcLowerCRC("Ambient::amb_copter"), -1, RotorPosition());
            if (rotor) CreateAction(&Chapter3_1::UpdateRotor, "Chapter3_1::UpdateRotor", ready);
            CreateAction(&Chapter3_1::OnExitChopper, "Chapter3_1::OnExitChopper", ready, 8.3f);
            CreateAction(&Chapter3_1::OnHideChopper, "Chapter3_1::OnHideChopper", ready, 29);
            effects::EffectsManager::Get()->StartChopperRumble(chopper->MotionNode());  // 0x1e3be34
        }
        CreateAction(&Chapter3_1::OnBlowTrees, "Chapter3_1::OnBlowTrees", ready, 5);
        CreateAction(&Chapter3_1::OnShakeCamera, "Chapter3_1::OnShakeCamera", ready, 8);
        CreateAction(&Chapter3_1::OnEndShakeCamera, "Chapter3_1::OnEndShakeCamera", ready, 23);
        CreateAction(&Chapter3_1::OnStartGame, "Chapter3_1::OnStartGame", ready, 30);
    }

private:
    CTrigger complete, occupied, evacuation;

    int OnMassGraveApproach1() {  // 0x1e3ca58
        auto* objectives = game::CObjectiveManager::Get();
        objectives->ActivateObjective(CalcStrCRC("Obj_MassGrave"), false);
        objectives->DeActivateObjective(CalcStrCRC("Obj_CASEVAC"));
        return 0;
    }
    int OnMassGraveApproach2() { return OnMassGraveApproach1(); }  // 0x1e3caa8
    int OnEncounter1Cleared() {  // 0x1e3ccc8
        CScriptManager::Get()->SetManualTrigger(true, CalcStrCRC("MTR_Encounter1_Cleared"));
        return 0;
    }
    int OnMassGraveDeathCheck() {  // 0x1e3cb10
        // Wait for an occupied box before watching for an empty one.
        CreateAction(&Chapter3_1::OnMassGraveComplete, "Chapter3_1::OnMassGraveComplete", !occupied);
        return 0;
    }
    int OnMassGraveComplete() {  // 0x1e3cba0
        CScriptManager::Get()->SetManualTrigger(true, CalcStrCRC("MTR_Mass_Grave_Complete"));
        complete.e->Set(true);
        return 0;
    }
    int OnCASEVACDeathCheck() {  // 0x1e3cb58
        CreateAction(&Chapter3_1::OnCASEVACAmbushComplete, "Chapter3_1::OnCASEVACAmbushComplete", !evacuation);
        return 0;
    }
    int OnCASEVACAmbushComplete() {  // 0x1e3cc00
        CScriptManager::Get()->SetManualTrigger(true, CalcStrCRC("MTR_CASEVAC_Saved"));
        return 0;
    }
    int OnMassGraveAmmo() {  // 0x1e3dbd8
        auto* inventory = game::CInvenManager::Get();
        for (int team : {1, 2})
            inventory->GetTeamInven(team)->SetQuantity(0, inventory->Template().GetQuantity(0));
        return 0;
    }

    game::CVehicle* convoy = nullptr;
    CTrigger arrival;

    int OnShootAtTank() {  // 0x1e3cee8
        auto* scripts = CScriptManager::Get();
        const auto* from = scripts->GetSpawnLocator("LOC_RPGFire");
        const auto* to = scripts->GetSpawnLocator("LOC_RPGTarget");
        if (!convoy->out && from && to) {
            ScriptFireRPG(from->pos, to->pos);
            CreateAction(&Chapter3_1::OnShootAtTank, "Chapter3_1::OnShootAtTank", arrival, 4);
        }
        return 0;
    }
    int OnDestroyTank() {  // 0x1e3d050
        const auto pose = convoy->world->World(convoy->node);
        // CVehicleScript::Kill (CVehicle::Kill: the smoke), then SetActive(false) (hidden, AI cell off)
        convoy->Kill();
        convoy->SetScriptActive(false);
        if (auto* husk = game::CPropManager::Get()->FindGenericProp(CalcStrCRC("DoomedTankHusk_inst"))) {
            husk->world->SetLocal(husk->node, pose);
            husk->world->NodeAt(husk->node).flags &= ~2u;
            if (husk->aiCell) {  // the husk's AI cell active where it now stands
                husk->aiCell->SetActive(true);
                husk->aiCell->ClearFootprint();
                husk->aiCell->SetMatrix(husk->world->World(husk->node));
                husk->aiCell->CalcFootprint();
            }
        }
        auto* sound = CSoundEngine::Get();
        // CScript::PlaySound 0x2e9dd8 plays both reaction cues without a controller.
        sound->Play(CalcStrCRC("CinemaFX::ch3_1dog_reacts"));
        sound->Play(CalcStrCRC("CinemaFX::ch3_1crowd_reacts"));
        sound->PlayOnReleased3DSource(CalcStrCRC("Ambient::amb_fire_med"), -1, pose.Translation());
        return 0;
    }

    game::CVehicle* bmp = nullptr;          // +0x3f4 (the script's actor)
    game::CProp* bmpWreck = nullptr;        // +0x3fc

    // 0x1e3cd18: the BMP killed (CVehicleScript::Kill: the smoke) and out of play (SetActive(false)), its wreck
    // shown at the BMP's world matrix with y 0 (PAL gate5: the wreck at -44.767 0.0 -160.786, the BMP at y 0.75); the helper tank's AI actions killed and one suppressing round
    // (CVehicleScript::SuppressFire(L_Gate_Exploision_Point, 1): a forced point fire, one shot); OnDestroyGate
    // 15 s later while the mission is not lost (+0xfc, the casualty trigger)
    int OnBMPHit() {
        bmp->Kill();
        if (bmpWreck && bmpWreck->world && bmpWreck->node >= 0) bmpWreck->world->NodeAt(bmpWreck->node).flags &= ~2u;
        bmp->SetScriptActive(false);
        if (bmpWreck && bmpWreck->world && bmpWreck->node >= 0 && bmp->world && bmp->node >= 0) {
            auto m = bmp->world->World(bmp->node);
            m.m[3][1] = 0.0f;  // (the copy keeps only the low word of the translation's x / y doubleword, as Chapter4's)
            bmpWreck->world->SetLocal(bmpWreck->node, m);
        }
        auto* helper = dynamic_cast<game::CVehicle*>(game::CPropManager::Get()->FindGenericProp(CalcStrCRC("HelperTank")));
        if (const auto* gate = CScriptManager::Get()->GetSpawnLocator("L_Gate_Exploision_Point"); helper && gate)
            helper->PointFire(gate->pos, true, false, 1);
        CreateAction(&Chapter3_1::OnDestroyGate, "Chapter3_1::OnDestroyGate", !CreateTrigger<CCasualitiesTrigger>(1),
                     15);
        return 0;
    }
    int OnDestroyGate() { return 0; }  // 0x1e3d2b0

    // The helper tank's rockets (OnFireOneRocket 0x1e3da88, OnFireBradleyRockets 0x1e3d828): CMissionScript::FireRPG
    // 0x2e35a8 from the tank's MissileCarriage0<n> object
    void FireHelperRocket(int carriage, const scene::Vec3& target) {
        auto* helper = game::CPropManager::Get()->FindGenericProp(CalcStrCRC("HelperTank"));
        if (!helper || !helper->world || helper->node < 0) return;
        char name[] = "MissileCarriage00";
        name[sizeof name - 2] = char('0' + carriage);
        const int node = helper->world->Find(helper->node, CalcStrID(name));
        if (node >= 0) ScriptFireRPG(helper->world->World(node).Translation(), target);
    }
    int rockets = 0;  // +0x3e8
    int OnBradleyFireAtUnit() {  // 0x1e3d778
        CreateAction(&Chapter3_1::OnFireBradleyRockets, "Chapter3_1::OnFireBradleyRockets",
                     CreateTrigger<CTimerTrigger>(1.3f, false, true, false));
        return 0;
    }
    // three rockets 1.3 s apart at the encounter BMP, from carriages 1..3
    int OnFireBradleyRockets() {  // 0x1e3d828
        if (rockets >= 3) return 0;
        if (bmp && bmp->world && bmp->node >= 0)
            FireHelperRocket(rockets + 1, bmp->world->World(bmp->node).Translation());
        ++rockets;
        CreateAction(&Chapter3_1::OnFireBradleyRockets, "Chapter3_1::OnFireBradleyRockets",
                     CreateTrigger<CTimerTrigger>(1.3f, false, true, false));
        return 0;
    }
    int OnFireOneRocket() {  // 0x1e3da88: carriage 3 at the gate
        if (const auto* gate = CScriptManager::Get()->GetSpawnLocator("L_Gate_Exploision_Point"))
            FireHelperRocket(3, gate->pos);
        return 0;
    }
    // 0x1e3ba98: the five bodies by the second CASEVAC get the prop's inactive bit (+0xa0 bit 1) and are hidden
    int OnHideBodies() {
        for (const char* name : {"US_ch_Soldierdead", "US_ch_Soldierdead(1)", "US_ch_Soldierdead(2)",
                                 "OP_ch_Militiadead", "OP_ch_Militiadead(1)"}) {
            auto* prop = game::CPropManager::Get()->FindGenericProp(CalcStrCRC(name));
            if (prop && prop->world && prop->node >= 0) prop->world->NodeAt(prop->node).flags |= 2u;
        }
        return 0;
    }
    // 0x1e3b818: every unteamed soldier (CAIManager +0x4c4) without a team but three switched off
    int OnDeactivateEveryone() {
        const uint32_t keep[] = {CalcStrCRC("OP_WestApp_BigCourtyard1"), CalcStrCRC("MEDIC1"),
                                 CalcStrCRC("OP_SouthApp_CornerGuy_1")};
        const auto actors = game::CAIManager::Get()->Unteamed();
        for (auto* actor : actors) {
            if (std::find(std::begin(keep), std::end(keep), actor->name) != std::end(keep) || actor->team) continue;
            SetHumanActive(actor, false);
        }
        return 0;
    }
    int OnEndCine() {  // 0x1e3b750: the first CASEVAC's medical truck switched on (CVehicleScript::SetActive)
        if (auto* truck = dynamic_cast<game::CVehicle*>(
                game::CPropManager::Get()->FindGenericProp(CalcStrCRC("VH_Medical_Truck_CASEVAC1"))))
            truck->SetScriptActive(true);
        return 0;
    }

    game::CAnimProp* chopper = nullptr;

    // CHelicopter::Activate 0x133490 attaches the source to the moving root.
    std::shared_ptr<CSoundController> rotor;
    scene::Vec3 RotorPosition() const {
        int root = chopper->bones.empty() ? -1 : chopper->bones.front();
        return chopper->world->World(root < 0 ? chopper->node : root).Translation();
    }
    int UpdateRotor() {
        if (!rotor) return 0;
        rotor->position = RotorPosition();
        return 1;
    }

    int OnBlowTrees() {  // 0x1e3c3a0
        if (auto* landing = CScriptManager::Get()->GetSpawnLocator("HelicopterLanding"))
            game::CPropManager::Get()->InteractByRadius(landing->pos, 20, 20);
        return 0;
    }
    int OnShakeCamera() {  // 0x1e3c2c8
        game::CCameraManager::Get()->Event()->SetContinuousVibe(0.005f, 2);
        return 0;
    }
    int OnEndShakeCamera() {  // 0x1e3c338
        game::CCameraManager::Get()->Event()->SetContinuousVibe(0, 4);
        return 0;
    }
    int OnExitChopper() {  // 0x1e3c418
        char locator[] = "locator_soldier00";
        char clip[] = "Heli_Scene_Soldier00";
        int index = 0;
        for (auto team : {0x61404271u, 0x65815fc6u}) {
            for (int role : {4, 2, 1, 3}) {
                locator[sizeof locator - 2] = clip[sizeof clip - 2] = char('1' + index++);
                auto* actor = FindCharacterByRole(role, team);
                if (!actor || !actor->human) continue;
                auto* human = actor->human;
                const int node = chopper->world->Find(chopper->node, CalcStrID(locator));
                if (node >= 0) {
                    const auto matrix = chopper->world->World(node);
                    human->curAngle = game::Zero_atan2(matrix.m[2][0], matrix.m[2][2]);
                    human->SetCurrPosition(matrix.Translation());
                }
                if (index > 1) SetHumanActive(actor, true);
                const auto idle = index == 1 ? game::IDLE_KNL_SIGHT : game::IDLE_KNL;
                HumanPlayAnimation(actor, clip, idle, nullptr, true);
            }
        }
        return 0;
    }
    int OnHideChopper() {  // 0x1e3c0e0
        effects::EffectsManager::Get()->StopChopperRumble();  // 0x1e3c11c
        if (rotor) rotor->Stop(true);
        rotor.reset();
        if (chopper) chopper->world->NodeAt(chopper->node).flags |= 2;
        return 0;
    }
    int OnStartGame() { return 0; }  // 0x1e3ca50
    int OnIntroDone() {  // 0x1e3bc68
        if (CurrentChapterUnlocked())
            CreateAction(&Chapter3_1::SaveOscar, "Chapter3_1::SaveOscar", CreateManualTrigger(true, true, 0));
        return 0;
    }
    int SaveOscar() {
        if (SaveCheckpoint(Checkpoint::Oscar)) MMI::BootLog("Chapter3_1: saved Oscar");
        return 0;
    }
};

// CScript::TeamFire 0x2ea748. This script is the only PAL caller. Its
// order is never busy, and the HUD marks the viewed team even when
// the cinematic actor belongs to another team.
void TeamFire(uint32_t crc, const game::CTargetBoxInfo& box, bool suppress) {
    auto* ai = game::CAIManager::Get();
    const auto* team = ai->GetTeamByCRC(crc);
    if (!team || team->soldiers.empty()) return;
    game::MFireOrder order;
    switch (crc) {
    case game::kTeam0: order.team = 1; break;
    case game::kTeam1: order.team = 2; break;
    case game::kTeam2: order.team = 3; break;
    default: return;
    }
    order.box = box;
    order.type = suppress ? 1 : 0;
    if (coop::QueuedOrders()) coop::Queue(coop::Encode(order));
    else ai->HandleFireOrder(order);
    auto* hud = game::CHUDCmd::Get();
    auto& flags = hud->teamFlags[hud->GetCurrTeam() & 3];
    flags = (flags & ~1u) | 2u;
}

class Chapter3_2 final : public CMissionScript {
public:
    const char* Name() const override { return "Chapter3_2Script"; }

    bool Setup() override {  // 0x1e3e900
        const bool ready = CMissionScript::Setup();
        general = FindEntityByName("OPFOR1");
        coop::ForEachView([&] { game::CMovementCursor::Get()->scriptedCasualty = general; });
        ShowDebris(false);
        CreateAction(&Chapter3_2::OnGetRidOfSUV, "Chapter3_2::OnGetRidOfSUV",
                     CreateManualTrigger(true, true, 0), .1f);
        // +0x3fc: CHavokManager::CreatePropBox in the inner gate's doorway (1 x 8 x 10 m), until TR_DoorOpen
        scene::Mat4 gate;
        gate.m[3][0] = 81.5f;
        gate.m[3][1] = 4.0f;
        gate.m[3][2] = -256.629211f;
        doorBox = game::CHavokManager::Get()->CreatePropBox({.5f, 4.0f, 5.0f}, gate);
        return ready;
    }

    void OnActivate(bool on) override {  // 0x1e3ee90
        if (!on) return;
        domeBlown = doorOpen = false;
        CMissionScript::OnActivate(true);
        CreateAction(&Chapter3_2::OnDoorOpen, "Chapter3_2::OnDoorOpen",
                     CScriptManager::Get()->CreateNamedTrigger(CalcStrCRC("TR_DoorOpen")));
        const auto crash = CalcStrCRC("TR_PlaneCrashStart");
        if (CScriptManager::Get()->FindLevelTrigger(crash))
            CreateAction(&Chapter3_2::OnFlyBy, "Chapter3_2::OnFlyBy", CreateManualTrigger(false, true, crash));
        CreateAction(&Chapter3_2::OnSUVDeactivate, "Chapter3_2::OnSUVDeactivate",
                     CScriptManager::Get()->CreateNamedTrigger(CalcStrCRC("TR_SUV_Deactivate")));
        if (!general || !general->human) return;
        down = CreateTrigger<CDownTrigger>(general);
        exitArea = CreateTrigger<CBoxTrigger>(CalcStrCRC("Cinematic_Start_3"));
        CreateAction(&Chapter3_2::OnStartEndCinematic, "Chapter3_2::OnStartEndCinematic", down && exitArea);
        CreateAction(&Chapter3_2::OnObjective4_2, "Chapter3_2::OnObjective4_2",
                     CreateTrigger<CBoxTrigger>(CalcStrCRC("CASEVAC2_deactivate")));
    }

    // 0x1e3e7c8: +0x38d (the dome blew up) and +0x38e (the door opened); a load with the dome down replays
    // OnDomeBlowup2 and the crash fire's sound at LOC_EngineTarget (Get3DSource, position, Play, Release)
    void LoadSave(CBitStream& stream, bool save) override {
        if (save) {
            stream.WriteBit(domeBlown);
            stream.WriteBit(doorOpen);
            return;
        }
        domeBlown = stream.ReadBit();
        doorOpen = stream.ReadBit();
        if (domeBlown) {
            OnDomeBlowup2();
            if (const auto* target = CScriptManager::Get()->GetSpawnLocator("LOC_EngineTarget"))
                CSoundEngine::Get()->PlayOnReleased3DSource(CalcStrCRC("CinemaFX::fire_big_crashch3_2"), -1,
                                                            target->pos);
        }
        if (doorOpen) OnDoorOpen();
    }

private:
    game::CAISoldier* general = nullptr;
    game::CVehicle* suv = nullptr;
    CTrigger down, exitArea;
    bool domeBlown = false, doorOpen = false;  // +0x38d, +0x38e
    int doorBox = -1;                          // +0x3fc

    int OnDoorOpen() {  // 0x1e41988
        if (doorBox >= 0) {
            game::CHavokManager::Get()->DisableBody(doorBox);
            doorBox = -1;
        }
        doorOpen = true;
        return 0;
    }

    static void ShowDebris(bool visible) {
        for (const char* name : {"M3_prp_debrispile_01", "M3_prp_debrispile_01(1)"}) {
            auto* pile = game::CPropManager::Get()->FindGenericProp(CalcStrCRC(name));
            if (!pile) continue;
            auto& flags = pile->world->NodeAt(pile->node).flags;
            if (visible) flags &= ~2u;
            else flags |= 2;
        }
    }
    game::CPlanecrash* plane = nullptr;
    int OnMakeFlame() {  // 0x1e3ff08
        if (plane) plane->MakeFlame();
        return 0;
    }
    int OnDropEngine() {  // 0x1e3ff68
        const auto* target = CScriptManager::Get()->GetSpawnLocator("LOC_EngineTarget");
        if (plane && target) plane->DropEngine(target->pos);
        auto* dome = game::CPropManager::Get()->FindGenericProp(CalcStrCRC("M3_bld_palacebuildingBdome_01"));
        if (dome) dome->ForceActivateHierarchy();
        return 0;
    }
    int OnFlyBy() {  // 0x1e3fac0
        auto* prop = game::CPropManager::Get()->FindAnimationInstance(CalcStrCRC("VH_air_AC130"));
        plane = dynamic_cast<game::CPlanecrash*>(prop);
        if (plane) plane->ActivateAnimation(true);
        const auto ready = CreateManualTrigger(true, true, 0);
        CreateAction(&Chapter3_2::OnMakeFlame, "Chapter3_2::OnMakeFlame", ready, 8.4f);
        CreateAction(&Chapter3_2::OnDropEngine, "Chapter3_2::OnDropEngine", ready, 9.2f);
        CreateAction(&Chapter3_2::OnDomeBlowup, "Chapter3_2::OnDomeBlowup",
                     CreateTrigger<CTimerTrigger>(10.2f, false, true, false));
        CreateAction(&Chapter3_2::OnCrashPropStuff, "Chapter3_2::OnCrashPropStuff",
                     CreateTrigger<CCinematicPausedTrigger>(0u));
        return 0;
    }
    static void DomeEffect(const char* name) {
        if (const auto* target = CScriptManager::Get()->GetSpawnLocator("LOC_EngineTarget"))
            effects::ParticleManager::Get()->CreateEffect(CalcStrCRC(name), target->pos);
    }
    int OnDomeBlowup() {  // 0x1e3fc78
        DomeEffect("air_strike");
        CreateAction(&Chapter3_2::OnDomeBlowup2, "Chapter3_2::OnDomeBlowup2",
                     CreateTrigger<CTimerTrigger>(1.5f, false, true, false));
        return 0;
    }
    int OnDomeBlowup2() {  // 0x1e3fd78
        DomeEffect("Fire_structure_large");
        domeBlown = true;
        return 0;
    }
    int OnCrashPropStuff() {  // 0x1e3fdf8
        game::CCinematicManager::Get()->Continue();
        if (plane) plane->KillParticles();
        ShowDebris(true);
        return 0;
    }

    int OnObjective4_2() {  // 0x1e417e8
        CreateAction(&Chapter3_2::OnAlAfadCinematic, "Chapter3_2::OnAlAfadCinematic", !down);
        return 0;
    }
    // 0x1e418d8: the armoured SUV's vehicle script inactive (CVehicleScript::SetActive(false))
    int OnSUVDeactivate() {
        if (auto* vehicle = dynamic_cast<game::CVehicle*>(
                game::CPropManager::Get()->FindGenericProp(CalcStrCRC("VH_ArmoredSuburban_01_inst"))))
            vehicle->SetScriptActive(false);
        return 0;
    }
    int OnAlAfadCinematic() {  // 0x1e401f8
        auto* cinema = game::CCinematicManager::Get();
        if (cinema->IsDone() || cinema->Current() != CalcStrCRC("C_ChapterSix_Lieutenant")) return 1;
        auto* afad = FindEntityByName("AlAfad");
        SetHumanActive(afad, true);
        SetHumanActive(general, true);
        if (afad && afad->human) afad->human->invincible = true;
        suv = dynamic_cast<game::CVehicle*>(game::CPropManager::Get()->FindGenericProp(
            CalcStrCRC("VH_ArmoredSuburban_01_inst")));
        if (suv) suv->Playback("Chp3_2_SUVAppear.stream");
        CreateAction(&Chapter3_2::OnGeneralWalkaway, "Chapter3_2::OnGeneralWalkaway",
                     CreateTrigger<CCinematicPausedTrigger>(0u));
        return 0;
    }
    int OnGeneralWalkaway() {  // 0x1e407f8
        game::CCinematicManager::Get()->Continue();
        MoveAndPath(general, CScriptManager::Get()->GetSpawnLocator("General_Shot"), 0, 0);
        CreateAction(&Chapter3_2::OnAlAfadShoot, "Chapter3_2::OnAlAfadShoot", !down, 3.5f);
        return 0;
    }
    int OnAlAfadShoot() {  // 0x1e408d8
        HumanPointFire(FindEntityByName("AlAfad"), general->GetWorldPos(), false, false, 0, nullptr, -1, false);
        CreateAction(&Chapter3_2::OnKillGeneral, "Chapter3_2::OnKillGeneral", !down, 1.2f);
        CreateAction(&Chapter3_2::OnGeneralDead, "Chapter3_2::OnGeneralDead", down, .75f);
        CreateAction(&Chapter3_2::OnAlAfadStop, "Chapter3_2::OnAlAfadStop", down, .25f);
        return 0;
    }
    int OnAlAfadStop() {  // 0x1e40d38
        HumanKillAIActions(FindEntityByName("AlAfad"));
        return 0;
    }
    int OnKillGeneral() {  // 0x1e40a90
        general->human->ApplyDamageState(4);
        general->human->ApplyDamageState(5);
        return 0;
    }
    int OnGeneralDead() {  // 0x1e40db8
        if (const auto* goal = CScriptManager::Get()->GetSpawnLocator("LOC_Objective5"))
            HumanSuppressiveFire(FindEntityByName("AlAfad"), goal->pos);  // 0x1e40e60
        // Chapter3_2::Setup 0x1e3e900 initializes the fixed target box at +0x398.
        const game::CTargetBoxInfo box{
            {12.5191784f, 1.91837966f, -218.211914f},
            {-0.169599265f, 0.0f, -0.98551321f},
            {{-0.461131781f, 0.313677579f, -0.830038548f},
             {0.157134786f, 0.31367752f, -0.936437428f},
             {-0.461131781f, -0.313677579f, -0.830038548f},
             {0.157134786f, -0.31367752f, -0.936437428f}},
            {13.650177f, 0.631819963f, -218.25f},
            {13.3923388f, 1.83295095f, -216.328262f},
            0.943858325f};
        const auto* actor = game::CCinematicManager::Get()->CurrentActor();
        const auto* team = actor ? actor->ActiveTeam() : nullptr;
        TeamFire(team && team->IsAlpha() ? game::kTeam0 : game::kTeam1, box, false);
        CreateAction(&Chapter3_2::OnAlAfadDone, "Chapter3_2::OnAlAfadDone", down, 6);
        CreateAction(&Chapter3_2::OnGeneralPickup, "Chapter3_2::OnGeneralPickup",
                     CreateTrigger<CPickUpTrigger>(general->human));
        return 0;
    }
    int OnAlAfadDone() {  // 0x1e41020
        auto* actor = FindEntityByName("AlAfad");
        HumanKillAIActions(actor);
        if (suv) {
            const int seat = suv->world->Find(suv->node, CalcStrID("al_afad_customLocator"));
            if (seat >= 0) {
                const auto pose = suv->world->World(seat);
                const CSpawnLocator locator{pose.Translation(), pose.Row(2)};
                MoveAndPath(actor, &locator, game::MOVE_WLK, game::IDLE_STD);
            }
        }
        CreateAction(&Chapter3_2::OnHumveeGetaway, "Chapter3_2::OnHumveeGetaway", down, 6.5f);
        return 0;
    }
    int OnHumveeGetaway() {  // 0x1e41100
        if (suv) {
            CSoundEngine::Get()->PlayOnReleased3DSource(CalcStrCRC("CinemaFX::suvPeelOut1ch3_2"), -1,
                                                        suv->world->World(suv->node).Translation());
            suv->Playback("chp3_2_SUV.stream");
        }
        CreateAction(&Chapter3_2::OnFollowHumvee, "Chapter3_2::OnFollowHumvee", down, 5);
        CreateAction(&Chapter3_2::OnGetRidOfSUV, "Chapter3_2::OnGetRidOfSUV", down, 65);
        return 0;
    }
    int OnFollowHumvee() {  // 0x1e413d8
        game::CCinematicManager::Get()->Continue();
        if (suv) CSoundEngine::Get()->PlayOnReleased3DSource(CalcStrCRC("CinemaFX::suvDriveAwaych3_2"), -1,
                                                            suv->world->World(suv->node).Translation());
        return 0;
    }
    int OnGeneralPickup() {  // 0x1e41510
        CScriptManager::Get()->SetManualTrigger(true, CalcStrCRC("MTR_General_PickedUp"));
        return 0;
    }
    int OnStartEndCinematic() {  // 0x1e41548
        // The box may open on another soldier. Wait for the carrier
        // among the occupants and use that actor for the closing scene.
        const auto* box = static_cast<const CBoxTrigger*>(exitArea.get());
        for (auto* actor : game::CAIManager::Get()->GetHumanTargetList()) {
            if (!actor->IsCarrying() || actor->human->carried != general->human ||
                !box->CircleInside(actor->GetWorldPos(), actor->human->collBones[0].radius)) continue;
            game::CCinematicManager::Get()->StartCinematic(actor, CalcStrCRC("C_ChapterSix_End"),
                                                         false, true, nullptr, 1, true, true);
            CreateAction(&Chapter3_2::OnObjective8_2, "Chapter3_2::OnObjective8_2",
                         CreateTrigger<CCinematicPausedTrigger>(0u));
            return 0;
        }
        return 1;
    }
    int OnObjective8_2() {  // 0x1e41850
        const auto* cinema = game::CCinematicManager::Get();
        if (cinema->IsDone() || cinema->Current() != CalcStrCRC("C_ChapterSix_End")) return 1;
        // CMissionScript::OnWin 0x2e3668, Chapter3_2 uses the second cue table.
        constexpr uint32_t cues[] = {0x37f5f3f8, 0x0fba4e45, 0x0b7b53f2, 0xbf9557e8,
                                     0xbb544a5f, 0xb6176c86, 0xb2d67131};
        auto* random = CRandomManager::Get()->GetMissionRand();
        random->GetRand(6);
        auto* music = CInteractiveMusic::Get();
        music->Stop();
        music->Play(cues[random->GetRand(7)]);
        ShowText(LocationGetString(CalcStrCRC("script.generic.mission_success")), 5, 0xffffffffu);
        CreateAction(&Chapter3_2::OnOuttro, "CMissionScript::OnOuttro",
                     CreateTrigger<CTimerTrigger>(5, false, true, false));
        return 0;
    }
    int OnOuttro() {  // 0x2e3508
        FadeOut(.25f);
        CreateAction(&Chapter3_2::OnStop, "Chapter3_2::OnStop", !CreateTrigger<CFadingTrigger>());
        return 0;
    }
    int OnStop() {  // 0x1e41728
        LoadNextCampaignMission(CalcStrCRC("Chapter4_1"));
        return 0;
    }
    int OnGetRidOfSUV() {  // 0x1e41328
        // PAL only resolves the entity here. SetActive belongs to OnSUVDeactivate.
        game::CPropManager::Get()->FindGenericProp(CalcStrCRC("VH_ArmoredSuburban_01_inst"));
        return 0;
    }
};

// CRPGSniper (chapter3.rel 0x1e434b8..0x1e44308, a CNPCScript subclass the level gives the mass grave's RPG
// gunner): one RPG round at a random locator of a target path while the team stands in a start box, a miss at the
// miss path when they leave it, steady fire at whoever is in TR_RPGSniper_Vulnerable, and deactivated once he is
// down or the ambush has been called and nobody stands in his boxes (MTR_RPGGuy_Deactivated).
class RPGSniper final : public CHumanScript {
public:
    using CHumanScript::CHumanScript;
    const char* Name() const override { return "RPGSniper"; }

    // 0x1e435b8. (+0xf0, a CBulletTrigger of 5 m for US bullets of type 1, and +0x168, a repeating 5 s timer for
    // OnMoreAmmo, are made too; no action waits on either)
    void OnActivate(bool) override {
        auto* sm = CScriptManager::Get();
        path2Start = CreateTrigger<CBoxTrigger>(CalcStrCRC("TR_Enc1_RPGSniper_Path2_Start"));  // +0x104
        path1Start = CreateTrigger<CBoxTrigger>(CalcStrCRC("TR_Enc1_RPGSniper_Path1_Start"));  // +0x118
        down = CreateTrigger<CDownTrigger>(Actor());                                         // +0x140
        busy = CreateTrigger<CBusyTrigger>(Actor());                                         // +0x154
        vulnerable = CreateTrigger<CBoxTrigger>(CalcStrCRC("TR_RPGSniper_Vulnerable"));      // +0x12c
        ambushCall = sm->CreateNamedTrigger(CalcStrCRC("TR_MassGraveAmbushCall"));           // +0x17c
        secondApproach = sm->CreateNamedTrigger(CalcStrCRC("TR_MGAmb_2ndApp_Spawn"));        // +0x190
        Setup();  // CNPCScript::OnActivate 0x2e7fc0 -> vtable 0x14c
        firstShot = true;
        OnReset();
    }
    // LoadSave 0x1e434b8 keeps +0x1bc, which OnShootFar clears exactly when it sets MTR_RPGSniper_FirstShotFired (a
    // checkpoint keeps the manual triggers); the pending shot, miss or reset starts again from OnReset
    bool ResumesActions() const override { return true; }
    void ResumeActions() override {
        auto* sm = CScriptManager::Get();
        firstShot = !sm->CreateNamedTrigger(CalcStrCRC("MTR_RPGSniper_FirstShotFired")).get()->Evaluate();
        if (active) OnReset();
    }

private:
    CTrigger path2Start, path1Start, down, busy, vulnerable, ambushCall, secondApproach;
    const CPath* targetPath1 = nullptr;  // +0x1a4 (count +0x1b4)
    const CPath* targetPath2 = nullptr;  // +0x1a8 (count +0x1b0)
    const CPath* missPath = nullptr;     // +0x1ac (count +0x1b8)
    bool firstShot = true;               // +0x1bc

    void Setup() {  // 0x1e43520
        auto* sm = CScriptManager::Get();
        targetPath2 = sm->GetPath("P_Enc1_RPGSniper_TargetPath2");
        targetPath1 = sm->GetPath("P_Enc1_RPGSniper_TargetPath1");
        missPath = sm->GetPath("P_Enc1_RPGSniper_MissPath");
        SetupRPG();
    }
    // 0x1e43998: the RPG in hand (or, in the port, holstered) or a new one; one round, 1000 RPG rounds in the
    // inventory, CSoldier::SetupRPG, IDLE_STD_RPG (0x1d), and the RPG master's round in the launcher (GrabGrenade)
    void SetupRPG() {
        constexpr uint32_t kRPG = 0xb9e462c8u;
        auto* human = Actor()->human;
        if (!human || !human->world) return;
        game::CWeapon* rpg = nullptr;
        if (human->weapons[0] && human->weapons[0]->typeCrc == kRPG) rpg = human->weapons[0];
        else if (human->holstered && human->holstered->typeCrc == kRPG) rpg = human->holstered;
        else if ((rpg = game::CPropManager::Get()->CreateWeapon(*human->world, kRPG))) rpg->owner = human;
        if (!rpg) return;
        rpg->clip = 1;
        if (auto* inv = human->GetInven()) inv->SetQuantity(6, 1000);
        human->SetupRPG(rpg);
        human->SetIdlePosture(game::IDLE_STD_RPG);
        if (game::CPropManager::Get()->grenadeMaster[3]) {
            if (rpg->loaded < 0) rpg->loaded = human->GrabRPGRound(rpg->muzzle, &rpg->loadedModel);
            rpg->clip = rpg->clipSize;
        }
    }
    static const scene::Vec3* PathPoint(const CPath* path, ZeroRandom* random) {
        if (!path || path->locators.empty()) return nullptr;
        return &path->locators[random->GetRand(uint32_t(path->locators.size()))].pos;
    }
    // the box's value, updated first when nothing keeps it updated (vtable 0x3c refs < 1: Update(0) into bit 30)
    bool InVulnerableBox() const {
        auto* e = vulnerable.get();
        if (!e) return false;
        if (e->updateRefs < 1) e->Set(e->Update(0));
        return e->Evaluate();
    }

    int OnReset() {  // 0x1e43b90
        HumanKillAIActions(Actor());
        CScriptManager::Get()->KillAllScriptActions(this);
        CreateAction(&RPGSniper::OnShootNear, "CRPGSniper::OnShootNear", path2Start);
        CreateAction(&RPGSniper::OnShootFar, "CRPGSniper::OnShootFar", path1Start);
        CreateAction(&RPGSniper::OnDisableRPGGuy, "CRPGSniper::OnDisableRPGGuy",
                     down || ((ambushCall || secondApproach) && !((path2Start || path1Start) || vulnerable)));
        return 0;
    }
    int OnShootNear() {  // 0x1e43e28
        if (const auto* point = PathPoint(targetPath2, CRandomManager::Get()->GetMissionRand()))
            HumanLowCoverFire(Actor(), *point, false, 1, true);
        if (InVulnerableBox()) {
            CreateAction(&RPGSniper::OnDirectShot, "CRPGSniper::OnDirectShot", !busy);
        } else {
            CreateAction(&RPGSniper::OnReset, "CRPGSniper::OnReset", !busy);
            CreateAction(&RPGSniper::OnMiss, "CRPGSniper::OnMiss", !path2Start);
        }
        return 0;
    }
    // 0x1e43fc8: the first shot (with nine or more locators) is locator 8's suppressive round
    int OnShootFar() {
        const bool first = firstShot && targetPath1 && targetPath1->locators.size() >= 9;
        if (first) {
            firstShot = false;
            CScriptManager::Get()->SetManualTrigger(true, CalcStrCRC("MTR_RPGSniper_FirstShotFired"));
            HumanSuppressiveFire(Actor(), targetPath1->locators[8].pos, true, 0.0f, 1, true);  // 0x1e440a4
        } else if (const auto* point = PathPoint(targetPath1, CRandomManager::Get()->GetProjectileRand())) {
            HumanLowCoverFire(Actor(), *point, false, 1, true);
        }
        if (InVulnerableBox()) {
            CreateAction(&RPGSniper::OnDirectShot, "CRPGSniper::OnDirectShot", !busy);
        } else {
            // after the first shot: 10 s once he is busy
            if (first) CreateAction(&RPGSniper::OnReset, "CRPGSniper::OnReset", busy, 10.0f);
            else CreateAction(&RPGSniper::OnReset, "CRPGSniper::OnReset", !busy);
            CreateAction(&RPGSniper::OnMiss, "CRPGSniper::OnMiss", !path1Start);
        }
        return 0;
    }
    int OnMiss() {  // 0x1e43da0
        HumanKillAIActions(Actor());
        if (const auto* point = PathPoint(missPath, CRandomManager::Get()->GetMissionRand()))
            HumanLowCoverFire(Actor(), *point, false, 1, true);
        return 0;
    }
    // 0x1e44240: unlimited fire at the first soldier in the box (GetEntity, CHumanScript::GetPosition)
    int OnDirectShot() {
        CreateAction(&RPGSniper::OnReset, "CRPGSniper::OnReset", !vulnerable);
        if (vulnerable.get()->Evaluate())
            if (const auto* target = static_cast<CBoxTrigger*>(vulnerable.get())->entity)
                HumanLowCoverFire(Actor(), target->GetFeetPos(), false, -1, false);
        return 0;
    }
    int OnDisableRPGGuy() {  // 0x1e43938
        CScriptManager::Get()->KillAllScriptActions(this);
        SetActive(false);
        CScriptManager::Get()->SetManualTrigger(true, CalcStrCRC("MTR_RPGGuy_Deactivated"));
        return 0;
    }
};
}  // namespace

void Chapter3Register() {
    RegisterScript("Chapter3_2Script", []() -> std::unique_ptr<CScript> { return std::make_unique<Chapter3_2>(); });
    RegisterScript("Chapter3_1Script", []() -> std::unique_ptr<CScript> { return std::make_unique<Chapter3_1>(); });
    RegisterHumanScript("RPGSniper", [](game::CAISoldier* actor) -> std::unique_ptr<CHumanScript> {
        return std::make_unique<RPGSniper>(actor);
    });
}
void Chapter3Unregister() {
    UnregisterScript("Chapter3_2Script");
    UnregisterScript("Chapter3_1Script");
    UnregisterHumanScript("RPGSniper");
}
}  // namespace fsw::script
