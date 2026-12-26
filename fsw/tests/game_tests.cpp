// Tests for the mission level's game side (fsw/game): the world file reader, the Zero object tree's LoadMesh /
// Attach / Clone / PostProcess, the scene manager's list. `game_tests --data` builds Train1 the way the game does
// (FSW_TEST_INSTALL, exit 77 = skipped when not set) and checks it against what the PCSX2 savestate mout1_start holds
// (tools/pcsx2/litobjects.py): 354 world blocks, 25 props, 35 soldiers, 1 civilian in the original's list order.
#include "game/special_assets.h"
#include "game/movement_cursor.h"
#include "game/dev_squad.h"
#include "effects/particles.h"
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include "effects/camera_gfx.h"
#include "effects/effects_manager.h"
#include "game/players.h"
#include "game/ai.h"
#include "game/ai_actions.h"
#include "game/ai_cellmap.h"
#include "game/ai_tuning.h"
#include "game/rules_manager.h"
#include "game/camera.h"
#include "game/cinematic.h"
#include "game/hud_cmd.h"
#include "game/hud_config.h"
#include "game/hud_dpad.h"
#include "game/hud_widgets.h"
#include "game/hud_designators.h"
#include "main/location.h"
#include "game/input_map.h"
#include "game/mission.h"
#include "game/prop_occlusion.h"
#include "game/spatial_hud.h"
#include "game/objective_manager.h"
#include "game/physics.h"
#include "game/scene_manager.h"
#include "game/ui_config.h"
#include "game/weapon.h"
#include "game/window_object.h"
#include "script/training.h"
#include "game/zero_world.h"
#include "scene/det_math.h"
#include "managers/random_manager.h"
#include "zero/zero_time.h"
#include "ui/ui_menu.h"
#include "ui/shell.h"
#include "script/script.h"
#include "managers/replay_manager.h"
#include "main/mission_handler.h"
#include "main/dllreg.h"
#include "scene/anim.h"
#include "script/triggers.h"
#include "script/player_goals.h"
#include "script/chapter4.h"
#include "script/script_manager.h"
#include "interface/crc.h"
#include "import/xbox/light_tree.h"
#include "main/fswfile.h"
#include "main/level.h"
#include "main/mission_load.h"
#include "main/pakview.h"
#include "main/settings.h"
#include "sound/sound_engine.h"
#include "main/wld.h"
#include "mmi/controller.h"
#include "mmi/system.h"
#include "ui/profile.h"
#include "utility/zero_file.h"
#include "zero/input.h"

using namespace fsw;
using namespace fsw::game;

namespace {
// The world's fixed-step accumulator (CHavokManager::AdvanceWorld) primed to one 0.02 s step per frame, as a running
// mission has it at 50 Hz after its first frame: for tests that drive object updates without the mission loop.
void OneWorldStepPerFrame() {
    auto* havok = CHavokManager::Get();
    havok->AdvanceWorld(.02f);
    havok->AdvanceWorld(.02f);
}
}  // namespace

static int g_failures = 0, g_checks = 0;
#define CHECK(cond)                                                                    \
    do {                                                                               \
        ++g_checks;                                                                    \
        if (!(cond)) {                                                                 \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
            ++g_failures;                                                              \
        }                                                                              \
    } while (0)

static void put32(std::vector<uint8_t>& v, uint32_t x) {
    for (int i = 0; i < 4; ++i) v.push_back(uint8_t(x >> (8 * i)));
}

static bool near(float a, float b, float e);

// CHavokManager::Update 0x18a450's fixed 0.02 s world step: none on the first 20 ms frame, then one per frame; with
// the NTSC 16 / 17 / 17 ms frames at most one per frame and the same steps per second; the time scale 0.1 steps once.
static void testWorldSteps() {
    auto* havok = CHavokManager::Get();
    auto run = [&](const std::vector<uint32_t>& pattern, int frames, int* most) {
        havok->Reset();
        int steps = 0;
        for (int i = 0; i < frames; ++i) {
            havok->AdvanceWorld(float(double(pattern[size_t(i) % pattern.size()]) / 1000.0));
            steps += havok->WorldSteps();
            *most = std::max(*most, havok->WorldSteps());
            if (i == 0) CHECK(havok->WorldSteps() == (pattern.front() > 20 ? 1 : 0));
        }
        return steps;
    };
    int most = 0;
    CHECK(run({20}, 500, &most) == 499 && most == 1);  // 10 s at 50 Hz
    most = 0;
    const int ntsc = run({16, 17, 17}, 600, &most);  // 10 s at 60 Hz
    CHECK(ntsc >= 498 && ntsc <= 500 && most == 1);
    most = 0;
    const int vita = run({33, 33, 34}, 300, &most);
    CHECK(vita >= 499 && vita <= 500 && most == 2);
    CPhysicsManager::SetTimeScale(.1f);
    havok->AdvanceWorld(.0017f);
    CHECK(havok->WorldSteps() == 1 && CRagdoll::Steps() == 1 && CRagdoll::StepTime(.0017f) == .0017f);
    havok->AdvanceWorld(.00005f);
    CHECK(havok->WorldSteps() == 0);
    CPhysicsManager::SetTimeScale(1.0f);
    CHECK(CRagdoll::StepTime(.0167f) == .02f);
    havok->Reset();
}

static void testVehicleBoxes() {
    CHECK(CVehicle::StepHeading(0, .009f, .3f, .02f) == .009f);
    CHECK(std::abs(CVehicle::StepHeading(0, .01f, .3f, .02f) - .006f) < 1e-6f);
    CHECK(std::abs(CVehicle::StepHeading(3.13f, -3.13f, .3f, .02f) - 3.136f) < 1e-6f);
    CHECK(std::abs(CVehicle::StepHeading(-3.13f, 3.13f, .3f, .02f) + 3.136f) < 1e-6f);
    const auto tech = CVehicle::EffectSound(0x124b3899, true);
    CHECK(tech.loop == CalcLowerCRC("Weapons::wpn_tech_gun_loop"));
    CHECK(tech.tail == 0x408db891);
    CHECK(!CVehicle::EffectSound(0x124b3899, false).loop);
    CHECK(CVehicle::EffectSound(0x742eded2, false).tail == CalcLowerCRC("Weapons::wpn_saw_end"));
    CHECK(!CVehicle::EffectSound(0xcc84ca49, false).loop);
    CHECK(CVehicle::EffectSound(0xcc84ca49, true).loop == CalcLowerCRC("Weapons::wpn_machinegun_heavy_loop"));
    CHECK(!CVehicle::EffectSound(0, true).loop);
    CHECK(CVehicle::ShapeRadius(nullptr) == 0);
    LevelHavokShape boxShape, sphere, hull;
    boxShape.halfExtents = {2, 1, 1};
    boxShape.transform.m[0][0] = boxShape.transform.m[1][1] = 0;
    boxShape.transform.m[0][1] = 1;
    boxShape.transform.m[1][0] = -1;
    sphere.type = 1;
    sphere.radius = 1;
    sphere.transform.m[3][0] = 4;
    hull.type = 3;
    hull.vertices = {{0, 0, -3}};
    CHECK(near(CVehicle::ShapeRadius("Train", {0, 1, 2}, {boxShape, sphere, hull}), std::sqrt(17.f), .00001f));
    CHECK(CVehicle::ShapeRadius("Truck") == 0);
    CHECK(near(CVehicle::ShapeRadius("tank_Bradley"), 3.58296f, .00001f));
    CHECK(near(CVehicle::ShapeRadius("TANK_BMP"), 3.43156f, .00001f));
    CHECK(near(CVehicle::ShapeRadius("truck_m923"), 4.85238f, .00001f));

    auto* ai = CAIManager::Get();
    ai->Reset();
    ZeroWorld world;
    CVehicle vehicle;
    vehicle.world = &world;
    vehicle.node = world.NewObject(CalcStrCRC("Bus_inst"));
    auto& props = *CPropManager::Get();
    props.Reset();
    props.AddGenericProp(vehicle);
    vehicle.actorName = CalcStrCRC("Bus");
    vehicle.radius = CVehicle::ShapeRadius("Truck_M923");
    ai->AddVehicle(&vehicle);
    const auto box = [](const char* selector) {
        LevelTriggerBox b;
        b.nameCrc = b.selectorCrc = CalcStrCRC(selector);
        b.halfX = b.halfZ = 1;
        script::CScriptManager::Get()->AddTriggerBox(b);
        return script::CBoxTrigger(b.nameCrc);
    };
    auto named = box("Bus"), group = box("TF_SOLDIERS");
    scene::Mat4 pose;
    pose.m[3][0] = 5.86f;
    world.SetLocal(vehicle.node, pose);
    vehicle.moves = {{vehicle.actorName, {{CalcStrCRC("Bus")}}, "deferred.stream"},
                     {vehicle.actorName, {}, "missing.stream"}};
    vehicle.Update(0);
    CHECK(vehicle.moves.size() == 1 && vehicle.moves.front().triggers.front().name == CalcStrCRC("Bus"));
    CHECK(!named.Update(0));
    // A two-frame stream must advance on the second tick without restarting.
    CBitStream stream(32);
    stream.WriteBits(0x46565354, 32);
    stream.WriteBits(2, 16);
    for (uint32_t x : {0x41000000u, 0x41800000u}) {  // 8, 16
        stream.WriteBit(false);
        stream.WriteBit(true);
        stream.WriteBits(x, 32);
        stream.WriteBits(0, 32);
        stream.WriteBits(0, 32);
        stream.WriteBit(false);
    }
    ZeroFile::AddMemFiles({{CalcLowerCRC("now"), stream.Data().data(), stream.Data().size()}}, &stream);
    vehicle.moves.push_back({vehicle.actorName, {}, "now"});
    vehicle.Update(1.f / 30);
    CHECK(world.World(vehicle.node).Translation().x == 8);
    vehicle.Update(1.f / 30);
    CHECK(world.World(vehicle.node).Translation().x == 16 && vehicle.moves.size() == 1);
    auto* manager = script::CScriptManager::Get();
    const uint32_t arrived = CalcStrCRC("Arrived"), park = CalcStrCRC("Park");
    manager->AddManualTrigger({arrived, false});
    CBitStream legacy(2 * 68);
    for (uint32_t x : {0x41000000u, 0x41800000u}) {
        legacy.WriteBits(0, 32);
        legacy.WriteBits(x, 32);
        for (int i = 0; i < 6; ++i) legacy.WriteBits(0, 32);
        legacy.WriteBits(0x3f800000, 32);
        for (int i = 0; i < 8; ++i) legacy.WriteBits(0, 32);
    }
    ZeroFile::AddMemFiles({{CalcLowerCRC("legacy"), legacy.Data().data(), legacy.Data().size()}}, &legacy);
    vehicle.moves.push_back({vehicle.actorName, {}, "legacy", 0, 0, arrived});
    vehicle.Update(1.f / 30);
    CHECK(world.World(vehicle.node).Translation().x == 8 && !manager->FindLevelTrigger(arrived)->Evaluate());
    vehicle.Update(1.f / 30);
    CHECK(world.World(vehicle.node).Translation().x == 16 && manager->FindLevelTrigger(arrived)->Evaluate());
    manager->SetManualTrigger(false, arrived);
    ZeroFile::DelMemFiles(&legacy);
    LevelData actions;
    actions.vehicleMoves = {{vehicle.actorName, {}, "now", 1, 2, arrived},
                            {vehicle.actorName, {}, "now", 2, park, 0, false}};
    LevelVehicleEffect follow;
    follow.unit = vehicle.actorName;
    follow.name = park;
    follow.enabled = false;
    follow.path = CalcStrCRC("Tour");
    actions.vehicleEffects.push_back(follow);
    LevelVehicle config;
    config.turnRate = .3f;
    vehicle.BindBehaviors(actions, config);
    CHECK(vehicle.moves.size() == 2 && vehicle.pending.empty());
    vehicle.Update(1.f / 30);
    CHECK(!manager->FindLevelTrigger(arrived)->Evaluate() && vehicle.moves.size() == 1);
    vehicle.Update(1.f / 30);
    CHECK(manager->FindLevelTrigger(arrived)->Evaluate() && vehicle.moves.size() == 2 &&
          vehicle.moves.front().name == 2);
    manager->SetManualTrigger(false, arrived);
    vehicle.Update(1.f / 30);
    vehicle.Update(1.f / 30);
    CHECK(!manager->FindLevelTrigger(arrived)->Evaluate() && vehicle.pending.size() == 1 &&
          vehicle.pending.front().name == park);
    // The stream starts at X=8. A stationary first sample leaves the
    // child alone. Movement on the next sample starts a rate-limited
    // turn toward the parent's X axis that continues after playback.
    {
        CVehicle moving;
        moving.world = &world;
        moving.node = world.NewObject();
        const int pivot = world.NewObject(CalcStrCRC("Turret"));
        world.Attach(pivot, moving.node);
        scene::Mat4 root, child;
        root.m[3][0] = 8;
        child.m[0][0] = child.m[2][2] = 0;
        child.m[0][2] = -1;
        child.m[2][0] = 1;
        world.SetLocal(moving.node, root);
        world.SetLocal(pivot, child);
        moving.BindBehaviors({}, config);
        moving.moves.push_back({0, {}, "now"});
        moving.Update(1.f / 30);
        CHECK(world.World(pivot).m[0][0] == 0);
        moving.Update(1.f / 30);
        CHECK(near(world.World(pivot).m[0][0], std::sin(.01f), .00001f));
        moving.Update(1.f / 30);
        CHECK(near(world.World(pivot).m[0][0], std::sin(.02f), .00001f));
    }
    // Independent conditions suppress an idle turn even when their
    // ordinary AND expression would be false. Activation restarts time.
    for (bool successor : {false, true}) {
        CVehicle scout;
        scout.world = &world;
        scout.node = world.NewObject();
        scout.actorName = vehicle.actorName;
        const int pivot = world.NewObject(CalcStrCRC("Turret"));
        world.Attach(pivot, scout.node);
        LevelData scripts;
        LevelVehicleBMP behavior;
        behavior.unit = scout.actorName;
        behavior.name = park;
        behavior.enabled = !successor;
        behavior.triggers = {{CalcStrCRC("TF_SOLDIERS")}, {vehicle.actorName, 2}, {arrived, 2}};
        scripts.vehicleBMPs.push_back(behavior);
        if (successor) scripts.vehicleMoves = {{scout.actorName, {}, "now", 1, park, arrived}};
        world.SetLocal(vehicle.node, scene::Mat4{});
        scout.BindBehaviors(scripts, config);
        auto* random = CRandomManager::Get()->GetMissionRand();
        const auto initial = random->Seed();
        ZeroRandom expected = *random;
        if (successor) {
            scout.Update(1.f / 30);
            scout.Update(1.f / 30);
        }
        for (int i = 0; i < 25; ++i) scout.Update(.25f);
        CHECK(random->Seed() == expected.Seed());
        CHECK(manager->FindLevelTrigger(arrived)->Evaluate() == successor);
        manager->SetManualTrigger(true, arrived);
        scout.Update(.25f);
        manager->SetManualTrigger(false, arrived);
        scout.Update(.25f);
        scout.Update(3);
        CHECK(random->Seed() == expected.Seed());
        world.SetLocal(vehicle.node, pose);
        scout.Update(.25f);  // exit resets the idle timer
        for (int i = 0; i < 24; ++i) scout.Update(.25f);
        CHECK(random->Seed() == expected.Seed());
        const float x = expected.GetRandCentered();
        const float z = expected.GetRandCentered();
        scout.Update(.25f);
        CHECK(random->Seed() == expected.Seed());
        // Playback leaves the successor at X=16, facing back toward the box.
        const float previous = successor ? Zero_atan2(0, -16) : 0;
        CHECK(near(world.World(pivot).m[0][2], -std::sin(previous), .00001f));
        CHECK(near(world.World(pivot).m[0][0], std::cos(previous), .00001f));
        scout.Update(.25f);
        const float angle = CVehicle::StepHeading(previous, Zero_atan2(-z, x), .3f, .25f);
        CHECK(near(world.World(pivot).m[0][2], -std::sin(angle), .00001f));
        scout.StopEffect();
        scout.Update(7);
        scout.Update(.25f);
        CHECK(random->Seed() == expected.Seed());
        random->SetSeed(initial);
    }
    // Enter the second box first, then the first while still inside
    // the second. Leaving the first restores the remaining selection.
    {
        CVehicle scout;
        scout.world = &world;
        scout.node = world.NewObject();
        scout.actorName = vehicle.actorName;
        const int pivot = world.NewObject(CalcStrCRC("Turret"));
        world.Attach(pivot, scout.node);
        LevelData scripts;
        LevelVehicleBMP behavior;
        behavior.unit = scout.actorName;
        behavior.enabled = true;
        behavior.downTime = 1;
        for (float z : {-5.f, 5.f}) {
            LevelTriggerBox area;
            area.nameCrc = CalcStrCRC(z < 0 ? "South" : "North");
            area.selectorCrc = vehicle.actorName;
            area.transform.m[3][2] = z;
            area.halfX = area.halfZ = 6;
            manager->AddTriggerBox(area);
            behavior.triggers.push_back({area.nameCrc});
        }
        scripts.vehicleBMPs.push_back(behavior);
        scout.BindBehaviors(scripts, config);
        auto enter = [&](float z) {
            scene::Mat4 point;
            point.m[3][2] = z;
            world.SetLocal(vehicle.node, point);
            scout.Update(0);
        };
        auto step = [&] {
            scout.Update(.25f);
            return world.World(pivot).m[0][2];
        };
        enter(10);
        CHECK(step() > 0);
        enter(0);
        CHECK(near(step(), 0, .00001f));
        enter(10);
        const float north = step();
        CHECK(north > 0);
        manager->NotifyExplosion(world.World(vehicle.node).Translation(), 1, 0);
        manager->Update(.02f);
        scout.Update(0);
        CHECK(!scout.PointTarget() && step() > north);
        scout.Update(.75f);
        scout.Update(0);
        const float resumed = step();
        CHECK(resumed > north);
        CHECK(scout.PointTarget() && scout.PointTarget()->z == 5 && scout.PointTarget()->y == .5f);
        enter(20);
        CHECK(!scout.PointTarget() && step() > resumed);
        world.SetLocal(vehicle.node, pose);
    }
    // Chapter4_2 DownTime exceeds the idle period. The first draw
    // still happens during recovery. The next is six seconds after it.
    {
        CVehicle scout;
        scout.world = &world;
        scout.node = world.NewObject();
        scout.actorName = vehicle.actorName;
        LevelData scripts;
        LevelVehicleBMP behavior;
        behavior.unit = scout.actorName;
        behavior.enabled = true;
        behavior.downTime = 8;
        scripts.vehicleBMPs.push_back(behavior);
        scout.BindBehaviors(scripts, config);
        auto* random = CRandomManager::Get()->GetMissionRand();
        const auto initial = random->Seed();
        scout.Update(2);
        const auto here = world.World(vehicle.node).Translation();
        manager->NotifyExplosion(here, 1, 0);
        manager->Update(.05f);
        scout.Update(0);
        manager->NotifyExplosion(here, 1, 0);
        CHECK(!manager->TestExplosions(&here, 3, -1, .05f));
        scout.Update(4);
        CHECK(random->Seed() == initial);
        scout.Update(0);
        const auto first = random->Seed();
        CHECK(first != initial);
        scout.Update(4);
        scout.Update(0);  // recovery resets both timers
        scout.Update(6);
        CHECK(random->Seed() == first);
        scout.Update(0);
        CHECK(random->Seed() != first);
        scout.BindBehaviors(scripts, config);
        manager->NotifyExplosion(here, 1, 0);
        manager->Update(.02f);
        scout.StopEffect();
        scout.BindBehaviors(scripts, config);
        CHECK(!manager->TestExplosions(&here, 3, -1, .05f));
        scout.StopEffect();
        random->SetSeed(initial);
    }
    // CVehBMP::LoadSave 0x2cfc50: a BMP behaviour started by a script survives a checkpoint; one the level starts
    // with is dropped when the save holds none
    {
        CVehicle scout;
        scout.world = &world;
        scout.node = world.NewObject();
        scout.actorName = vehicle.actorName;
        LevelData scripts;
        LevelVehicleBMP behavior;
        behavior.unit = scout.actorName;
        behavior.name = 77;
        scripts.vehicleBMPs.push_back(behavior);
        scout.BindBehaviors(scripts, config);
        CHECK(scout.HasBMP() && !scout.SaveBMP().active);
        CHECK(scout.ChangeBehavior(77));
        scout.Update(2);
        const auto saved = scout.SaveBMP();
        CHECK(saved.active && saved.name == 77 && saved.rotation == 2 && !saved.recovery);
        CHECK(scout.RestoreBMP({}) && !scout.SaveBMP().active);
        CHECK(scout.RestoreBMP(saved));
        CHECK(scout.SaveBMP().active && scout.SaveBMP().rotation == 2);
        CHECK(!scout.RestoreBMP({true, 78, {}, 0}));
        scout.StopEffect();
    }
    manager->AddSpawnLocator(pose, follow.path);
    {
        CVehicle parked;
        parked.world = &world;
        parked.node = world.NewObject();
        const int pivot = world.NewObject(CalcStrCRC("vh_bradley_01|turret"));
        const int marker = world.NewObject(CalcStrID("cannon"));
        world.Attach(pivot, parked.node);
        world.Attach(marker, pivot);
        scene::Mat4 parent, offset;
        parent.m[0][0] = parent.m[2][2] = 0;
        parent.m[2][0] = 1;
        parent.m[0][2] = -1;
        parent.m[3][0] = 2;
        offset.m[3][0] = 1;
        offset.m[3][1] = 3;
        world.SetLocal(parked.node, parent);
        world.SetLocal(pivot, offset);
        parked.BindBehaviors({}, config);
        parked.pending.push_back(follow);
        parked.Update(.02f);
        const auto& m = world.World(marker);
        CHECK(near(m.m[0][0], std::sin(.006f), .00001f));
        CHECK(near(m.m[0][2], -std::cos(.006f), .00001f));
        CHECK(m.m[3][0] == 2 && m.m[3][1] == 3 && m.m[3][2] == -1);

        // The script changes points even when the child is still turning.
        script::CPath path;
        path.crc = CalcStrCRC("TimedTour");
        path.locators.resize(2);
        path.locators[0].pos.x = -5;
        path.locators[1].pos.x = 5;
        manager->AddPath(path);
        auto tour = follow;
        tour.path = path.crc;
        tour.minLength = tour.maxLength = 10;
        parked.pending.push_back(tour);
        parked.Update(0);
        for (int i = 0; i < 12; ++i) parked.Update(.25f);
        const float before = world.World(marker).m[0][0];
        CHECK(before > .75f);
        parked.Update(.25f);
        CHECK(world.World(marker).m[0][0] < before);

        // Ending the tour leaves the last turn in progress.
        LevelVehicleEffect endTour;
        endTour.cease = true;
        parked.pending.push_back(endTour);
        const float turning = world.World(marker).m[0][0];
        parked.Update(.25f);
        CHECK(!parked.EffectTarget() && world.World(marker).m[0][0] < turning);

        // A direct order copies its point and can be
        // redirected mid-turn. Removing the vehicle stops further rotation.
        scene::Vec3 target{5, 0, 0};
        parked.PointFire(target, false);
        target.x = -5;
        parked.Update(.25f);
        parked.Update(.25f);
        CHECK(!parked.EffectTarget() && near(world.World(marker).m[0][0], before, .00001f));
        parked.PointFire(target, false);
        parked.Update(.25f);
        const float stopped = world.World(marker).m[0][0];
        CHECK(stopped < before);
        parked.StopEffect();
        parked.Update(.25f);
        CHECK(world.World(marker).m[0][0] == stopped);
    }
    {
        // Effects consume a random draw on each emission. Replacing an
        // order must respect the remaining interval, including idle time.
        CVehicle fixed;
        fixed.world = &world;
        fixed.node = world.NewObject();
        world.Attach(world.NewObject(CalcStrID("cannon")), fixed.node);
        LevelData level;
        config.weaponType = CalcStrCRC("TestEffect");
        level.weapons = {{config.weaponType, 0, 600}, {config.weaponType, 0, 1200}};
        fixed.BindBehaviors(level, config);
        auto* random = CRandomManager::Get()->GetEffectsRand();
        const auto initial = random->Seed();
        fixed.PointFire({5, 0, 0}, false);
        for (int i = 0; i < 5; ++i) fixed.Update(.02f);
        CHECK(random->Seed() == initial);
        fixed.PointFire({5, 0, 0}, true);
        fixed.Update(.02f);
        CHECK(random->Seed() == initial);
        fixed.Update(.02f);
        CHECK(random->Seed() == initial);
        fixed.Update(.02f);
        const auto first = random->Seed();
        CHECK(first != initial);
        fixed.PointFire({6, 0, 0}, true);
        fixed.Update(.02f);
        CHECK(random->Seed() == first);
        fixed.StopEffect();
        fixed.Update(.04f);
        fixed.PointFire({7, 0, 0}, true);
        fixed.Update(.01f);
        fixed.Update(.01f);
        fixed.Update(.01f);
        CHECK(random->Seed() == first);
        fixed.Update(.02f);
        CHECK(random->Seed() != first);

        // A replacement waits for contact while the previous request
        // continues. Ending the action also leaves the vehicle clock live.
        const auto second = random->Seed();
        fixed.PointFire({8, 0, 0}, false);
        fixed.Update(.2f);
        CHECK(random->Seed() != second);
        const auto third = random->Seed();
        LevelVehicleEffect endOrder;
        endOrder.cease = true;
        fixed.pending.push_back(endOrder);
        fixed.Update(.11f);
        CHECK(!fixed.PointTarget() && random->Seed() != third);
        const auto fourth = random->Seed();
        fixed.StopEffect();
        fixed.Update(.11f);
        CHECK(random->Seed() == fourth);
        random->SetSeed(initial);
    }
    LevelVehicleEffect cease;
    cease.cease = true;
    cease.triggers = {{arrived}};
    vehicle.pending.push_back(cease);
    vehicle.Update(0);
    CHECK(vehicle.EffectTarget() == follow.path && vehicle.pending.back().cease);
    manager->SetManualTrigger(true, arrived);
    vehicle.Update(0);
    CHECK(!vehicle.EffectTarget() && !vehicle.pending.back().cease);
    vehicle.pending.push_back(follow);
    vehicle.Update(0);
    CHECK(vehicle.EffectTarget() == follow.path);
    ZeroFile::DelMemFiles(&stream);
    pose.m[3][0] = 5.85f;
    world.SetLocal(vehicle.node, pose);
    CHECK(named.Update(0) && named.enteredTeam == 0 && !group.Update(0));
    script::CDownTrigger down(vehicle.actorName);
    CHECK(!down.Update(0));
    // A missing stream is consumed only when the full condition passes.
    const uint32_t bus = vehicle.actorName, side = CalcStrCRC("TF_SOLDIERS");
    vehicle.moves = {{bus, {{bus}, {side, 3}}, "and-not"},
                     {bus, {{bus, 1}, {side, 2}}, "neither"},
                     {bus, {{side}, {bus, 4}}, "or"},
                     {bus, {{bus}, {side, 4}, {side, 2}}, "left-fold"},
                     {bus, {{CalcStrCRC("Unknown"), 1}}, "unresolved"},
                     {bus, {{CalcStrCRC("Down"), 0, bus}}, "down"}};
    vehicle.Update(0);
    CHECK(vehicle.moves.size() == 4 && vehicle.moves[0].stream == "neither" &&
          vehicle.moves[1].stream == "left-fold" && vehicle.moves[2].stream == "unresolved" &&
          vehicle.moves[3].stream == "down");
    vehicle.out = true;
    vehicle.Update(0);
    CHECK(vehicle.moves.size() == 3 && vehicle.moves.back().stream == "unresolved");
    CHECK(down.Update(0) && script::CDownTrigger(CalcStrCRC("Bus_inst")).Update(0));
    auto* scripts = script::CScriptManager::Get();
    const auto gate = CalcStrCRC("Ready");
    scripts->AddManualTrigger({gate, false});
    auto copy = script::CreateManualTrigger(false, true, gate);
    auto disabled = script::CreateManualTrigger(false, false, gate);
    vehicle.moves = {{bus, {{gate}, {bus, 3}}, "manual"}};
    vehicle.Update(0);
    CHECK(vehicle.moves.size() == 1 && !copy.get()->Evaluate());
    CHECK(scripts->SetManualTrigger(true, gate) == 2 && copy.get()->Evaluate() && !disabled.get()->value);
    vehicle.Update(0);
    CHECK(vehicle.moves.empty());
    CHECK(scripts->SetManualTrigger(false, gate) == 2 && !copy.get()->Evaluate());
    CHECK(scripts->SetManualTrigger(true, CalcStrCRC("Unknown")) == 0);
    copy.get()->Disable();
    CHECK(scripts->SetManualTrigger(true, gate) == 1 && !copy.get()->value);
    copy.get()->Enable();
    CHECK(scripts->SetManualTrigger(true, gate) == 2 && copy.get()->Evaluate());
    copy = {};
    CHECK(scripts->SetManualTrigger(false, gate) == 1);
    scripts->Reset();
    LevelData events;
    events.explosionTriggers.push_back({gate, bus, 3, -1});
    LevelVehicleEffect pending;
    pending.triggers.push_back({gate});
    events.vehicleEffects.push_back(pending);
    scripts->BindVehicleTriggers(events);
    const auto* listener = scripts->FindLevelTrigger(gate);
    CHECK(listener && !listener->Evaluate());
    if (listener) {
        const auto here = world.World(vehicle.node).Translation();
        scripts->NotifyExplosion(here + scene::Vec3{0, 5, 0}, 4, 0);
        scripts->Update(0.05f);
        CHECK(!listener->Evaluate());
        scripts->NotifyExplosion(here + scene::Vec3{0, 4.99f, 0}, 4, 0);
        scripts->Update(0.05f);
        CHECK(listener->Evaluate());
        scripts->Update(0);
        CHECK(!listener->Evaluate());
        scripts->NotifyExplosion(here, 1, 6);
        CHECK(!scripts->TestExplosions(&here, 1, 2, 0));
        CHECK(scripts->TestExplosions(&here, 1, 7, 0));
        CHECK(!scripts->TestExplosions(&here, 1, 6, 0.05f));
        CHECK(effects::EffectsManager::Get()->CreateExplosion(here, 9, 0, {}));
        scripts->Update(0.05f);
        CHECK(listener->Evaluate());
        effects::EffectsManager::Get()->Reset();
    }
    props.Reset();
    CHECK(!down.Update(0));
    CHECK(!named.Update(0));
    vehicle.out = false;
    vehicle.actorFlags &= ~2u;
    CHECK(!named.Update(0) && group.Update(0));
    vehicle.side = 1;
    CHECK(!group.Update(0));
    scripts->Reset();
    CHECK(!scripts->FindLevelTrigger(gate));

    CSoldier origin;
    CHuman member;
    origin.lodPos = {0, 1, 0};
    member.lodPos = {3, 60, 4};
    auto* source = ai->NewSoldier(1, &origin, 3, 0);
    auto* target = ai->NewSoldier(2, nullptr, 4, 0, &member);
    ai->AddUSSoldier(source, kTeam0);
    ai->AddUSSoldier(target, kTeam0);
    const auto near = CalcStrCRC("Prox"), timer = CalcStrCRC("Delay");
    LevelData level;
    level.proximityTriggers.push_back({near, source->name, side, 5});
    level.timerTriggers.push_back({timer, 1.25f, false});
    level.vehicleMoves = {{bus, {{near}, {timer, 2}}, "first"}, {bus, {{timer}}, "second"}};
    scripts->BindVehicleTriggers(level);
    const auto* proximity = scripts->FindLevelTrigger(near);
    const auto* delay = scripts->FindLevelTrigger(timer);
    CHECK(proximity && delay && scripts->EnabledCount() == 2);
    if (proximity && delay) {
        CHECK(!proximity->Evaluate());
        member.lodPos.x = 2.99f;
        scripts->Update(1.25f);
        CHECK(proximity->Evaluate() && !delay->Evaluate());
        member.bodyState = 4;
        scripts->Update(0);
        CHECK(!proximity->Evaluate() && delay->Evaluate());
        vehicle.side = 0;
        pose.m[3][0] = 4;
        world.SetLocal(vehicle.node, pose);
        scripts->Update(0);
        CHECK(proximity->Evaluate());
        vehicle.out = true;
        scripts->Update(0);
        CHECK(!proximity->Evaluate());
    }
    scripts->Reset();
    // CProximityTrigger::Update 0x2f8700: a US soldier whose CHuman +0x208 is off trips no group trigger
    member.bodyState = 0;
    const auto soldiersGroup = CalcStrCRC("TF_SOLDIERS");
    CHECK(script::CProximityTrigger(source->name, soldiersGroup, 5).Update(0));
    member.inflictsDamage = false;
    CHECK(!script::CProximityTrigger(source->name, soldiersGroup, 5).Update(0));
    member.inflictsDamage = true;
    const auto opponents = CalcStrCRC("TF_OPFORS"), civilians = CalcStrCRC("TF_CIVILIANS");
    level.proximityTriggers = {{near, source->name, opponents, 5}};
    scripts->BindVehicleTriggers(level);
    const auto* opposing = scripts->FindLevelTrigger(near);
    target->side = 1;
    member.bodyState = 0;
    scripts->Update(0);
    CHECK(opposing && opposing->Evaluate());
    script::CProximityTrigger individual(source->name, target->name, 5);
    CHECK(!individual.Update(0));
    member.bodyState = 1;
    CHECK(individual.Update(0));
    member.bodyState = 4;
    CHECK(!individual.Update(0));
    target->side = 2;
    member.bodyState = 0;
    scripts->Update(0);
    CHECK(opposing && !opposing->Evaluate());
    CHECK(script::CProximityTrigger(source->name, civilians, 5).Update(0));
    CHECK(!script::CProximityTrigger(source->name, bus, 5).Update(0));
    vehicle.out = false;
    CHECK(script::CProximityTrigger(source->name, bus, 5).Update(0));
    CHECK(!script::CProximityTrigger(source->name, CalcStrCRC("Missing"), 5).Update(0));
    // ReconArea 0x20da20 uses a horizontal circle for people and
    // a sphere for vehicles. A report is independent of sighting age.
    auto* hud = CHUDDesignatorManager::Get();
    hud->Reset();
    target->side = vehicle.side = 1;
    member.bodyState = 1;
    member.lodPos = {99, 200, 0};
    pose.m[3][0] = 0;
    pose.m[3][1] = 100;
    pose.m[3][2] = 0;
    world.SetLocal(vehicle.node, pose);
    hud->ReconArea({});
    const auto& reports = hud->ReconContacts();
    CHECK(reports.size() == 1 && reports.front().soldier == target);
    member.lodPos.x = 100;
    hud->Update(200);
    CHECK(reports.size() == 1 && reports.front().position.x == 99);
    pose.m[3][1] = 99;
    world.SetLocal(vehicle.node, pose);
    hud->ReconArea({});
    CHECK(reports.size() == 1 && !reports.front().soldier && reports.front().position.y == 99);
    vehicle.out = true;
    hud->ReconArea({});
    CHECK(reports.empty());
    vehicle.out = false;
    pose.m[3][1] = 0;
    world.SetLocal(vehicle.node, pose);
    member.lodPos.x = 99;
    CVehicle second;
    second.world = &world;
    second.node = world.NewObject(CalcStrCRC("Second_inst"));
    second.side = 1;
    auto farPose = pose;
    farPose.m[3][1] = 90;
    world.SetLocal(second.node, farPose);
    ai->AddVehicle(&second);
    hud->ReconArea({});
    CHECK(reports.size() == 3 && reports[1].vehicle == &vehicle && reports.back().vehicle == &second);
    source->threatTracker.Search(*source, {});
    CHECK(source->threatTracker.VisibleVehicles().empty());
    vehicle.actorFlags |= 2;
    origin.headCacheIdle = 7;
    source->scanFov = 50;
    source->threatTracker.Search(*source, {});
    hud->Update(0.02f);
    CHECK(vehicle.detected && !second.detected);
    CHECK(origin.headCacheIdle == 7);
    CHECK(reports.size() == 2 && reports.front().soldier == target && reports.back().vehicle == &second);
    const auto& enemies = hud->Enemies();
    CHECK(enemies.size() == 1 && enemies.front().GPSIcon() == 9 &&
          enemies.front().GPSContact().visible && enemies.front().GPSContact().position.y == 0);
    pose.m[3][1] = 100;
    world.SetLocal(vehicle.node, pose);
    source->threatTracker.Update(*source, 0.02f);
    hud->Update(0.02f);
    CHECK(enemies.size() == 1 && !enemies.front().GPSContact().visible &&
          enemies.front().GPSContact().position.y == 0);
    // A second visible contact moves into the first slot when the
    // first expires. PAL advances the loop without ticking the replacement.
    second.actorFlags |= 2;
    world.SetLocal(second.node, scene::Mat4{});
    source->threatTracker.Search(*source, {});
    hud->Update(0.02f);
    CHECK(enemies.size() == 2 && enemies.back().vehicle == &second);
    vehicle.out = second.out = true;
    hud->Update(4.99995f);
    CHECK(enemies.size() == 1 && enemies.front().vehicle == &second && enemies.front().deathRemaining == 0);
    hud->Update(0);
    CHECK(enemies.size() == 1 && enemies.front().deathRemaining == 5);
    second.out = false;
    hud->Update(1);
    CHECK(enemies.size() == 1 && enemies.front().deathRemaining == 4);
    second.out = true;
    hud->Update(10);
    CHECK(enemies.empty());
    CHUDDesignatorManager::Enemy enemy{target};
    enemy.team[0].age = 0;
    enemy.team[1].age = 2;
    enemy.team[2].age = 1;
    CHECK(enemy.GPSIcon() == 6 && &enemy.GPSContact() == &enemy.team[2]);
    enemy.team[3].visible = true;
    CHECK(&enemy.GPSContact() == &enemy.team[3]);
    hud->Reset();
    scripts->Reset();
    ai->Reset();
    CHECK(ai->GetVehicleTargetList().empty());
}

static void testVehicleDetection() {
    auto* ai = CAIManager::Get();
    ai->Reset();
    ZeroWorld world;
    CVehicle scout;
    scout.world = &world;
    scout.node = world.NewObject();
    scout.side = 1;
    ai->AddVehicle(&scout);
    CSoldier bodies[3];
    auto add = [&](int i, scene::Vec3 center) {
        bodies[i].lodPos = center;
        bodies[i].curPos = center - scene::Vec3{0, 1, 0};
        auto* actor = ai->NewSoldier(i + 1, &bodies[i], 4, 0);
        ai->AddSoldier(actor, 0);
        return actor;
    };
    auto* target = add(0, {0, 1, 10});
    auto* near = add(1, {.5f, 1, 8});
    auto* edge = add(2, {0, 1, 6});
    auto& radius = CRulesManager::Get()->vfrDetectionradius;
    auto& scale = CAITuning::Get()->stressBulletdetected;
    auto& dot = CAITuning::Get()->scanningFovdot;
    auto& range = CRulesManager::Get()->rangeShort;
    const float oldRadius = radius, oldScale = scale, oldDot = dot, oldRange = range;
    radius = scale = 1;
    dot = .5f;
    range = 2;
    near->scanDir = {0, 0, 1};
    near->scanFov = 20;
    auto& tracker = near->threatTracker;
    tracker.Search(*near, {});
    CHECK(tracker.VisibleVehicles().empty());
    CWeapon weapon;
    weapon.coverDamageScale = 160;
    // PAL mout5_start, FireBulletLogic from ten metres behind the target.
    auto* random = CRandomManager::Get();
    const auto projectileSeed = random->GetProjectileRand()->Seed();
    const auto woundSeed = random->GetAIRand()->Seed();
    weapon.UseVehicleRound({0, 1, 0}, target->GetWorldPos(), scout, target);
    const auto& attackers = target->threatTracker.Attackers();
    CHECK(attackers.size() == 1 && attackers.front().vehicle == &scout);
    std::printf("vehicle notification target %.1f nearby %.1f edge %.1f events %zu\n",
                double(target->stress), double(near->stress), double(edge->stress), attackers.size());
    CHECK(target->stress == 100 && near->stress == 100 && edge->stress == 0);
    script::CBulletTrigger trigger(near, {0, near->name, 2, 1, .25f});
    CHECK(trigger.Update(0) && trigger.sources.size() == 1 && trigger.sources.front().vehicle == &scout);
    // GetDuckScore 0x19c9e0 / GetDefendScore 0x19cb18 count a vehicle actor that is not out
    CHECK(tracker.HasActiveAttacker() && tracker.GetPressure().hasAttacker);
    tracker.Search(*near, {});
    CHECK(tracker.VisibleVehicles().size() == 1);
    tracker.Update(*near, .75f);
    // the tracker's update keeps the entry; Idle's attackers block drops it (the vehicle does not see the soldier)
    CHECK(trigger.Update(0));
    near->IdleAttackers();
    CHECK(!trigger.Update(0) && tracker.VisibleVehicles().size() == 1);
    // The later emissions in a burst only run FireBulletFX.
    weapon.UseVehicleRound({0, 1, 0}, target->GetWorldPos(), scout, target, false);
    CHECK(tracker.Attackers().empty());
    random->GetProjectileRand()->SetSeed(projectileSeed);
    random->GetAIRand()->SetSeed(woundSeed);
    tracker.Update(*near, .25f);
    CHECK(tracker.VisibleVehicles().empty());
    radius = oldRadius;
    scale = oldScale;
    dot = oldDot;
    range = oldRange;
    ai->Reset();
}

// CBulletManager::TestBulletInAISpheres 0x1796e8: an actor more than 4 m from the target is left out only when both
// it and the target are active (CAIActor +0x64 bit 1); otherwise its distance counts as 0 and its sphere is tested
static void testBulletSpheresInactiveActors() {
    auto* ai = CAIManager::Get();
    ai->Reset();
    CSoldier bodies[3];
    auto add = [&](int i, scene::Vec3 center, int side) {
        bodies[i].lodPos = center;
        bodies[i].curPos = center - scene::Vec3{0, 1, 0};
        auto* actor = ai->NewSoldier(i + 1, &bodies[i], 4, side);
        ai->AddSoldier(actor, 0);
        return actor;
    };
    auto* shooter = add(0, {0, 1, 0}, 1);
    auto* target = add(1, {0, 1, 12}, 0);
    auto* far = add(2, {0.5f, 1, 5}, 0);  // 7 m from the target, 0.5 m from the round's line
    auto& radius = CRulesManager::Get()->vfrDetectionradius;
    auto& scale = CAITuning::Get()->stressBulletdetected;
    const float oldRadius = radius, oldScale = scale;
    radius = scale = 1;
    CWeapon weapon;
    weapon.coverDamageScale = 10;
    const auto fire = [&] {
        far->stress = target->stress = 0;
        weapon.TestBulletInAISpheres(shooter->GetWorldPos(), target->GetWorldPos(), *target, shooter, nullptr);
    };
    fire();
    CHECK(target->stress > 0 && far->stress == 0);
    far->actorFlags &= ~2u;  // inactive: counted at distance 0
    fire();
    CHECK(target->stress > 0 && far->stress > 0);
    far->actorFlags |= 2u;
    target->actorFlags &= ~2u;  // an inactive target: every actor counts
    fire();
    CHECK(target->stress > 0 && far->stress > 0);
    target->actorFlags |= 2u;
    radius = oldRadius;
    scale = oldScale;
    ai->Reset();
}

static void testExplosionDamage() {
    auto* actors = CAIManager::Get();
    actors->Reset();
    auto& settings = *CSettings::Get();
    const int saved = settings.missionIndex;
    auto* random = CRandomManager::Get()->GetAIRand();
    const auto seed = random->Seed();
    CSoldier patient, protectedActor, opponent;
    patient.curPos = {1, 1, 0};
    protectedActor.invincible = true;
    opponent.curPos = {-1, 1, 0};
    for (auto* human : {&patient, &protectedActor, &opponent}) {
        human->aiSoldier = actors->NewSoldier(0, human, 0, human == &opponent ? 1 : 0);
        actors->AddSoldier(human->aiSoldier, 0);
    }
    effects::Explosion blast({});
    blast.flags = 0x20;
    settings.missionIndex = 0;
    auto lesson = blast;
    const auto beforeLesson = random->Seed();
    CHECK(lesson.Update(.02f));
    CHECK(random->Seed() == beforeLesson);
    settings.missionIndex = -1;
    ZeroRandom expected(random->Seed());
    expected.GetRandFloat();
    expected.GetRandFloat();
    CHECK(blast.Update(.02f));
    CHECK(random->Seed() == expected.Seed());
    CHECK(!patient.bodyState && !opponent.bodyState);
    protectedActor.aiSoldier->Idle(.02f);
    CHECK(!protectedActor.bodyState);
    patient.aiSoldier->Idle(.02f);
    opponent.aiSoldier->Idle(.02f);
    CHECK(patient.bodyState == 4 && opponent.bodyState == 6);
    actors->Reset();
    random->SetSeed(seed);
    settings.missionIndex = saved;
}

static void testVehicleHit() {
    ZeroWorld world;
    CVehicle scout;
    scout.world = &world;
    scout.node = world.NewObject();
    scout.side = 1;
    auto* ai = CAIManager::Get();
    ai->Reset();
    ai->AddVehicle(&scout);
    auto& mission = CSettings::Get()->missionIndex;
    const int savedMission = mission;
    mission = -1;
    scout.radius = 5;
    auto blast = [](int type, float x) {
        effects::Explosion effect({x, 10, 0});
        effect.radius = 4;
        effect.type = type;
        effect.flags = 0x20;
        effect.Update(.02f);
    };
    blast(3, 3);
    blast(4, 3.01f);
    CHECK(scout.grenadeHits == 1 && scout.artilleryHits == 0);
    blast(4, 3);
    scout.damageMask &= ~5u;
    blast(3, 0);
    blast(4, 0);
    CHECK(scout.grenadeHits == 1 && scout.artilleryHits == 1);
    mission = savedMission;
    ai->Reset();
    CProp& hit = scout;
    hit.TakeBulletHit(0, {});
    CHECK(scout.bulletHits == 1);
    hit.TakeBulletHit(1, {});
    CHECK(scout.bulletHits == 2);
    scout.damageMask &= ~2u;
    hit.TakeBulletHit(1, {});
    CHECK(scout.bulletHits == 2);
    CWeapon weapon;
    CSoldier body;
    CAISoldier actor;
    actor.body = actor.human = &body;
    auto* projectile = CRandomManager::Get()->GetProjectileRand();
    // BulletHit checks activation again after the turn. Above Y 3
    // a successful hit chooses only the body part.
    const auto savedFlags = actor.actorFlags;
    const auto savedSeed = projectile->Seed();
    auto* wounds = CRandomManager::Get()->GetAIRand();
    const auto woundSeed = wounds->Seed();
    actor.SetSide(0);
    body.curPos = {0, 3.01f, 0};
    actor.actorFlags &= ~2u;
    weapon.UseVehicleRound({}, body.curPos, scout, &actor);
    CHECK(wounds->Seed() == woundSeed);
    actor.actorFlags = savedFlags;
    weapon.UseVehicleRound({}, body.curPos, scout, &actor);
    ZeroRandom parts(woundSeed);
    parts.GetRandFloat();
    CHECK(wounds->Seed() == parts.Seed());
    body.curPos.y = 3.f;
    weapon.UseVehicleRound({}, body.curPos, scout, &actor);
    parts.GetRandFloat();
    parts.GetRandFloat();
    CHECK(wounds->Seed() == parts.Seed());
    projectile->SetSeed(savedSeed);
    wounds->SetSeed(woundSeed);
}

static void testVehicleArc() {
    CWeapon weapon;
    for (uint32_t item : {0x124b3899u, 0x742eded2u, 0xab99537cu, 0xe4e3865eu, 0x8dea7abau}) {
        weapon.typeCrc = item;
        CHECK(weapon.UsesTracers() == (item == 0x124b3899u || item == 0x742eded2u));
    }
    auto* ai = CAIManager::Get();
    auto* scripts = script::CScriptManager::Get();
    ZeroWorld world;
    CVehicle scout;
    scout.world = &world;
    scout.node = world.NewObject();
    scout.side = 1;
    scout.actorName = CalcStrCRC("Scout");
    ai->AddVehicle(&scout);
    world.Attach(world.NewObject(CalcStrID("cannon")), scout.node);
    LevelTriggerBox area;
    area.nameCrc = CalcStrCRC("East");
    area.selectorCrc = scout.actorName;
    area.transform.m[3][0] = 10;
    area.halfX = area.halfZ = 12;
    scripts->AddTriggerBox(area);
    LevelData level;
    LevelVehicleBMP behavior;
    behavior.unit = scout.actorName;
    behavior.enabled = true;
    behavior.fovDot = .7f;
    behavior.triggers.push_back({area.nameCrc});
    level.vehicleBMPs.push_back(behavior);
    LevelVehicle config;
    config.weaponType = CalcStrCRC("TestEffect");
    level.weapons = {{config.weaponType, 0, 600}};
    scout.BindBehaviors(level, config);
    auto* random = CRandomManager::Get()->GetEffectsRand();
    const auto initial = random->Seed();
    auto step = [&] {
        ai->UpdateThreatScans();
        scout.Update(.2f);
        return random->Seed();
    };
    step();
    CHECK(scout.PointTarget() && step() == initial);
    CSoldier body;
    body.curPos = {0, 0, 10};
    // GetTargetPos 0x24a938 aims at the cog (GetWorldPos) only within RANGE_SHORT; keep it out of reach so the
    // vehicle observers below aim at the eye
    body.lodPos = {0, -1000, 0};
    auto* actor = ai->NewSoldier(1, &body, 4, 0);
    ai->AddUSSoldier(actor, kTeam0);
    // Vehicle observers use actor sides even when the soldier mask is clear.
    actor->hostileSides = 0;
    // Two buddy teams, parent, squad, then soldier. Only the sixth turn
    // belongs to the vehicle. The next lap also includes a null turn.
    for (int i = 0; i < 5; ++i) {
        CHECK(step() == initial);
        CHECK(!scout.threatTracker.Knows(*actor));
    }
    body.headCacheIdle = 3;
    CHECK(step() == initial);
    CHECK(scout.threatTracker.Knows(*actor));
    CHECK(body.headCacheIdle == 3);
    CHECK(body.detected);
    body.detected = false;
    body.curPos = {10, 0, 3};
    CHECK(step() == initial);
    CHECK(step() == initial);
    auto* projectile = CRandomManager::Get()->GetProjectileRand();
    ZeroRandom expected = *projectile;
    expected.GetRand();  // first round rolls aim, the cleared hostility mask prevents damage
    for (int axis = 0; axis < 3; ++axis) expected.GetRandCentered();
    const auto burst = step();
    CHECK(burst != initial);
    CHECK(projectile->Seed() == expected.Seed());
    CHECK(!body.detected);
    body.bodyState = 4;
    CHECK(step() != burst);
    for (int axis = 0; axis < 3; ++axis) expected.GetRandCentered();
    CHECK(projectile->Seed() == expected.Seed());
    CHECK(!scout.threatTracker.Knows(*actor));
    // The .1 s descriptor gives 2.3 s from the first emission. The
    // update crossing zero emits once more before clearing the request.
    for (int i = 0; i < 11; ++i) {
        const auto previous = random->Seed();
        scout.Update(.2f);
        CHECK(random->Seed() != previous);
    }
    const auto first = random->Seed();
    scout.Update(.2f);
    CHECK(random->Seed() == first);
    body.bodyState = 1;
    for (int i = 0; i < 2; ++i) {
        CHECK(step() == first);
        CHECK(!scout.threatTracker.Knows(*actor));
    }
    CHECK(step() == first);
    CHECK(step() == first);
    CHECK(step() != first);
    CHECK(body.detected);
    // An unforced direct order can acquire an existing contact without
    // a box. Keep the original locator even after switching to the actor.
    scout.StopEffect();  // Isolate acquisition from the previous request.
    scout.PointFire({0, 0, -5}, false);
    const auto direct = random->Seed();
    scout.Update(.2f);
    CHECK(random->Seed() == direct);
    scout.Update(.2f);
    CHECK(random->Seed() == direct);
    scout.Update(.2f);
    CHECK(random->Seed() != direct);
    CHECK(scout.PointTarget() && scout.PointTarget()->z == -5);
    // Lesson 5 can lose the contact during a turn longer than the
    // entire burst. Do not start the timeout until the pivot settles.
    {
        CVehicle turning;
        turning.world = &world;
        turning.node = world.NewObject();
        turning.side = scout.side;
        world.Attach(world.NewObject(CalcStrCRC("Turret")), turning.node);
        world.Attach(world.NewObject(CalcStrID("cannon")), turning.node);
        LevelData data;
        data.weapons = level.weapons;
        config.turnRate = .3f;
        turning.BindBehaviors(data, config);
        body.curPos = {0, 0, 15};
        turning.PointFire({15, 0, 0}, false);
        turning.threatTracker.Update(turning, {0, 2, 0}, true);
        CHECK(turning.threatTracker.Knows(*actor));
        const auto start = random->Seed();
        for (int i = 0; i < 3; ++i) turning.Update(.02f);
        body.curPos = {};
        turning.threatTracker.Update(turning, {0, 2, 0}, false);
        CHECK(!turning.threatTracker.Knows(*actor));
        for (int i = 0; i < 250; ++i) turning.Update(.02f);
        CHECK(random->Seed() == start);
        for (int i = 0; i < 15; ++i) turning.Update(.02f);
        CHECK(random->Seed() != start);
    }
    // Static orders share the phase transitions but have no box or arc.
    scout.StopEffect();
    body.curPos = {-10, 0, 3};
    CSoldier named;
    named.lodPos = {0, -1000, 0};
    named.bodyState = 4;
    auto* second = ai->NewSoldier(CalcStrCRC("Guest_Inst"), &named, 4, 0);
    ai->AddUSSoldier(second, kTeam0);
    LevelVehicleEffect order;
    order.path = CalcStrCRC("Guest");
    order.minLength = order.maxLength = 5;
    scout.pending.push_back(order);
    const auto before = random->Seed();
    for (int i = 0; i < 4; ++i) CHECK(step() == before);
    CHECK(scout.EffectTarget() == order.path && scout.PointTarget() && scout.PointTarget()->z == 1);
    named.bodyState = 1;
    CHECK(step() == before);  // The zero rating at the origin is discarded.
    named.curPos = {12, 0, 0};
    for (int i = 0; i < 9; ++i) CHECK(step() == before);
    CHECK(step() != before);
    // A nearer band wins even if visited last, but
    // distance within a band does not break ties.
    CAIThreatTracker tracker;
    const scene::Vec3 eye{0, 2, 0};
    body.curPos = {-32, 0, 0};
    tracker.Update(scout, eye, true);
    CHECK(tracker.Contacts().size() == 2);
    CHECK(tracker.ChooseThreat() && tracker.ChooseThreat()->target == second && tracker.ChooseThreat()->rating == 10);
    const auto* west = tracker.ChooseThreatInArc(.7f, {-1, 0, 0}, eye);
    CHECK(west && west->target == actor && west->rating == 30);
    body.curPos = {-18, 0, 0};
    tracker.Update(scout, eye, false);
    CHECK(tracker.ChooseThreat() && tracker.ChooseThreat()->target == second);
    body.curPos = {};
    tracker.Update(scout, eye, false);
    CHECK(!tracker.Knows(*actor));
    body.curPos = {-18, 0, 0};
    tracker.Update(scout, eye, false);
    CHECK(!tracker.Knows(*actor));
    tracker.Update(scout, eye, true);
    CHECK(tracker.Knows(*actor));
    // GetTargetPos 0x24a938: beyond RANGE_SHORT the eye plus the corner aim offset (+0x114)
    actor->aimOffset = {0, 0, .5f};
    tracker.Update(scout, eye, false);
    {
        const auto& contacts = tracker.Contacts();
        const auto it = std::find_if(contacts.begin(), contacts.end(), [&](const auto& t) { return t.target == actor; });
        CHECK(it != contacts.end() && near(it->current.z, .5f, 1e-5f) && near(it->current.y, 1.9f, 1e-5f));
    }
    actor->aimOffset = {};
    tracker.Clear(nullptr);
    tracker.Update(scout, eye, true);
    CHECK(tracker.ChooseThreat() && tracker.ChooseThreat()->target == actor && tracker.ChooseThreat()->rating == 10);
    actor->hostileSides = 2;
    actor->side = scout.side;
    tracker.Update(scout, eye, true);
    CHECK(!tracker.Knows(*actor));
    actor->side = 2;
    tracker.Update(scout, eye, true);
    CHECK(!tracker.Knows(*actor));
    actor->side = 0;
    scout.side = 2;
    tracker.Update(scout, eye, true);
    CHECK(tracker.Contacts().empty());
    scout.side = 1;
    named.bodyState = 4;
    scout.StopEffect();  // Measure the new order alone.
    order.group = true;
    order.path = 1;
    scout.pending.push_back(order);
    const auto unlocked = random->Seed();
    for (int i = 0; i < 7; ++i) CHECK(step() == unlocked);
    CHECK(step() != unlocked);
    CVehicle other;
    other.actorName = CalcStrCRC("Other");
    other.world = &world;
    other.node = world.NewObject();
    other.out = true;
    ai->AddVehicle(&other);
    order.group = false;
    scout.StopEffect();
    order.path = other.actorName;
    scout.pending.push_back(order);
    const auto parked = random->Seed();
    for (int i = 0; i < 4; ++i) CHECK(step() == parked);
    CHECK(scout.EffectTarget() == other.actorName);
    other.out = false;
    // Chapter1_2, TR_Doors. A named vehicle is subject to the same
    // zero band and discovery turns as a human, even with clear sight.
    scene::Mat4 pose;
    pose.m[3][0] = 3;
    pose.m[3][1] = 1.5f;
    world.SetLocal(other.node, pose);
    for (int i = 0; i < 9; ++i) CHECK(step() == parked);
    CHECK(scout.threatTracker.Contacts().empty());
    CHECK(!other.detected);
    pose.m[3][0] = 22;
    pose.m[3][1] = 11;
    world.SetLocal(other.node, pose);
    for (int i = 0; i < 9 && scout.threatTracker.Contacts().empty(); ++i) CHECK(step() == parked);
    const auto* seen = scout.threatTracker.ChooseThreat();
    CHECK(seen && seen->vehicle == &other && seen->rating == 20 && seen->lastKnown.y == 13);
    CHECK(other.detected);
    other.detected = false;
    scout.threatTracker.Update(scout, eye, true);
    CHECK(!other.detected);
    CHECK(step() == parked);
    CHECK(step() != parked);
    world.SetLocal(other.node, {});
    step();
    CHECK(scout.threatTracker.Contacts().empty());
    world.SetLocal(other.node, pose);
    for (int i = 0; i < 5; ++i) {
        step();
        CHECK(scout.threatTracker.Contacts().empty());
    }
    step();
    CHECK(scout.threatTracker.ChooseThreat() && scout.threatTracker.ChooseThreat()->vehicle == &other);
    CHECK(other.detected);
    other.side = scout.side;
    step();
    CHECK(scout.threatTracker.Contacts().empty());
    order.cease = true;
    scout.pending.push_back(order);
    step();
    CHECK(!scout.EffectTarget() && !scout.PointTarget());
    random->SetSeed(initial);
    scout.StopEffect();
    scripts->Reset();
    ai->Reset();
}

// CWindowObject::Tesselate 0x308088: every shard edge at most 0.4, the pieces cover the triangle, UVs from the table;
// a shard particle: no impulse during its delay, gravity 5 m/s^2, the ground bounce at restitution 0.4
// ZeroRayRayDistance 0x423478 / ZeroPointRayDistance 0x423298 and CharactersTraceLine's body part switch
static void testCharactersTraceLine() {
    using scene::Vec3;
    auto near = [](const Vec3& a, const Vec3& b) {
        return std::fabs(a.x - b.x) < 1e-5f && std::fabs(a.y - b.y) < 1e-5f && std::fabs(a.z - b.z) < 1e-5f;
    };
    CHECK(near(ZeroPointRayDistance({-1, 1, 0}, {0, 0, 0}, {2, 0, 0}), {0, 0, 0}));
    CHECK(near(ZeroPointRayDistance({3, 1, 0}, {0, 0, 0}, {2, 0, 0}), {2, 0, 0}));
    CHECK(near(ZeroPointRayDistance({0.5f, 1, 0}, {0, 0, 0}, {2, 0, 0}), {0.5f, 0, 0}));
    Vec3 a, b;
    // crossing inside both: the true closest points
    ZeroRayRayDistance({0, 0, 0}, {2, 0, 0}, {1, -1, 1}, {1, 1, 1}, a, b);
    CHECK(near(a, {1, 0, 0}) && near(b, {1, 0, 1}));
    // parallel: the first start and its projection
    ZeroRayRayDistance({0, 0, 0}, {2, 0, 0}, {-1, 1, 0}, {3, 1, 0}, a, b);
    CHECK(near(a, {0, 0, 0}) && near(b, {0, 1, 0}));
    // the second segment past the first's end (s inside, t > 1): its end and that end's projection
    ZeroRayRayDistance({0, 0, 0}, {2, 0, 0}, {1, 3, 1}, {1, 2, 1}, a, b);
    CHECK(near(a, {1, 0, 0}) && near(b, {1, 2, 1}));
    // both clamped (s > 1, t < 0): the closer end pair
    ZeroRayRayDistance({0, 0, 0}, {1, 0, 0}, {3, 1, 0}, {3, 2, 0}, a, b);
    CHECK(near(a, {1, 0, 0}) && near(b, {3, 1, 0}));
    // the body parts: CHuman::GetBoneFromBodyPart's segments (weapon.cpp HitSoldier) name the bone of each part
    static const char* kNames[] = {"head", "torso", "upLeftArm", "lwLeftArm", "upRightArm", "lwRightArm",
                                   "leftThigh", "leftCalf", "rightThigh", "rightCalf"};
    for (int part = 0; part < 10; ++part) CHECK(CPhysicsManager::BodyPartOfBone(CalcStrID(kNames[part])) == part);
    CHECK(CPhysicsManager::BodyPartOfBone(CalcStrID("Bound")) == 1);
}

static void testWindowShards() {
    using scene::Vec3;
    std::vector<COriMassParticle::Vertex> out;
    CWindowObject::Tesselate({0, 0, 0}, {0.25f, 0, 0}, {0, 0.25f, 0}, &out);
    CHECK(out.size() == 3 && out[0].pos.x == 0 && out[1].pos.x == 0.25f && out[2].pos.y == 0.25f);
    CHECK((out[0].u == 0 || out[0].u == 0.5f) && (out[1].v == 0 || out[1].v == 0.5f));
    out.clear();
    CWindowObject::Tesselate({0, 0, 0}, {1.2f, 0, 0}, {0, 0.9f, 0}, &out);
    CHECK(out.size() > 3 && out.size() % 3 == 0);
    float area = 0, longest = 0;
    for (size_t i = 0; i + 2 < out.size(); i += 3) {
        const Vec3 a = out[i + 1].pos - out[i].pos, b = out[i + 2].pos - out[i].pos, c = out[i + 2].pos - out[i + 1].pos;
        area += std::fabs(a.x * b.y - a.y * b.x) * 0.5f;
        longest = std::max({longest, std::sqrt(a.x * a.x + a.y * a.y), std::sqrt(b.x * b.x + b.y * b.y), std::sqrt(c.x * c.x + c.y * c.y)});
    }
    CHECK(std::fabs(area - 0.54f) < 1e-4f && longest <= 0.4f);
    COriMassParticle::Vertex v[3] = {};
    v[1].pos = {0.1f, 0, 0}, v[2].pos = {0, 0.1f, 0};
    COriMassParticle p(&v[0], &v[1], &v[2]);
    p.pos = p.lastPos = {0, 1, 0};
    p.delay = 0.05f;
    p.AddImpulse({1, 0, 0});
    CHECK(p.momentum.x == 0);  // (held back by the delay)
    p.delay = 0;
    p.AddImpulse({0, -2, 0});
    p.Evolve(0.02f);  // the first step: no force yet, the velocity moves it
    CHECK(std::fabs(p.pos.y - 0.96f) < 1e-5f);
    p.Evolve(0.02f);  // then gravity (0, -5 m, 0)
    CHECK(std::fabs(p.momentum.y + 2.1f) < 1e-5f);
    ZeroWorld world;
    CWindowParticleGroup g(world, 0, 0.0f);
    Vec3 hit, n;
    CHECK(g.CastRay({0, 1, 0}, {1, -1, 0}, &hit, &n) && std::fabs(hit.x - 0.5f) < 1e-6f && hit.y == 0 && n.y == 1);
    CHECK(!g.CastRay({0, -1, 0}, {0, -2, 0}, &hit, &n) && !g.CastRay({0, 1, 0}, {0, 0.5f, 0}, &hit, &n));
}

static void testPropOcclusion() {
    ZeroWorld world;
    GameSimWorld sim;
    LevelData data;
    scene::ZeroCameraView camera;
    camera.proj.m[2][0] = camera.proj.m[1][1] = 1;
    camera.proj.m[0][0] = camera.proj.m[2][2] = 0;
    camera.proj.m[0][2] = 1;
    camera.proj.m[3][2] = -camera.nearZ;
    world.Scene().SetCamera(camera);
    auto& wall = data.occluders.emplace_back();
    wall.transform.m[3][0] = 5;
    wall.transform.m[3][1] = 2;
    wall.halfExtent = {1, 2, 2};
    wall.radius = 3;
    auto prop = std::make_unique<CAnimProp>();
    auto& p = *prop;
    p.node = world.NewObject();
    p.pauseOffscreen = true;
    sim.objects.push_back(std::make_unique<CGameObject>());
    sim.objects.push_back(std::move(prop));
    auto& root = world.NodeAt(p.node);
    root.dims[0] = root.dims[1] = root.dims[2] = 1;
    const auto hidden = [&](float x, float y, float z) {
        scene::Mat4 m;
        m.m[3][0] = x;
        m.m[3][1] = y;
        m.m[3][2] = z;
        world.SetLocal(p.node, m);
        sim.UpdatePropOcclusion(world, data, {});
        return p.occluded;
    };
    p.pauseOffscreen = false;
    CHECK(!hidden(10, 0, 0));
    p.pauseOffscreen = true;
    sim.objects.push_back(std::make_unique<CAnimObject>());
    CHECK(sim.objects.AnimatedProps().size() == 1 && sim.objects.AnimatedProps()[0] == &p);
    CHECK(sim.objects.Animated().size() == 2 && sim.objects.Animated()[0] == &p);
    CHECK(hidden(10, 0, 0));
    CHECK(!hidden(5, 0, 0));  // touching the front face
    CHECK(!hidden(10, 0, 3.5f));  // one edge touches the silhouette
    CHECK(hidden(10, -3, 0));
    wall.transform.m[3][2] = 12;
    CHECK(!hidden(10, 0, 24));  // occluder outside the view
    wall.transform.m[3][2] = 0;
    wall.transform.m[3][0] = 0;
    CHECK(!hidden(10, 0, 0));  // eye inside
    wall.transform.m[3][0] = 5;
    CHECK(hidden(10, 0, 0));
    wall.halfExtent.z = 0.0001f;
    root.dims[2] = 0.00001f;
    CHECK(!hidden(10, 0, 0));  // projected area below 0.001
    wall.halfExtent.z = 2;
    wall.transform.m[3][0] = 2;
    CHECK(!hidden(10, 0, 0));  // sole facing plane clipped
    wall.transform.m[3][0] = 5;
    CHECK(hidden(10, 0, 0));
    // Uneven partitions, overlapping boxes and a single visible box
    // nested among rejected candidates. Re-evaluate when the view changes.
    const auto original = wall;
    data.occluders.resize(97, original);
    CHECK(hidden(10, 0, 0));
    for (auto& box : data.occluders) box.transform.m[3][0] = -5;
    CHECK(!hidden(10, 0, 0));
    for (int index : {0, 1, 2, 31, 64, 95, 96}) {
        data.occluders[index] = original;
        CHECK(hidden(10, 0, 0));
        data.occluders[index].transform.m[3][0] = -5;
    }
    data.occluders.back() = original;
    // Project once on the pose tick. It is the final restored prop
    // transform, not the one at projection time, that gets tested.
    PropOcclusion volumes;
    CHECK(PropOcclusion::Needed(sim));
    CHECK(!hidden(5, 0, 0));
    volumes.Build(world.Scene(), data, {}, false);
    // Draw rejection is stricter than prop occlusion. A rigid piece
    // inside the wall, on its far face or grazing its edge stays.
    auto& draws = world.Scene().drawOccluders;
    volumes.CollectDrawOccluders(world.Scene());
    CHECK(draws.size() == 1);
    if (!draws.empty()) {
        // The box and its extension below the ground (BuildOccluderVolume)
        CHECK(draws[0].centre.x == 5 && draws[0].centre.y == 0 && draws[0].axis[1].y == 4);
        scene::ViewportState view;
        scene::XbSetCamera(&view, camera);
        scene::OcclusionBuffer buffer;
        buffer.finish();
        buffer.begin(view, 1);
        buffer.block(draws[0]);
        const auto hides = [&](const scene::Vec3& centre, const scene::Vec3& half, const scene::Mat4& turn) {
            scene::OcclusionBuffer::Box piece(centre, half, turn);
            piece.centre = centre;
            return buffer.test(piece) == scene::OcclusionBuffer::Result::Hidden;
        };
        const scene::Vec3 half{1, 1, 1};
        CHECK(hides({10, 0, 0}, half, {}));
        CHECK(!hides({5, 0, 0}, half, {}));
        CHECK(!hides({7, 0, 0}, half, {}));
        CHECK(!hides({7.25f, 0, 0}, half, {}));
        CHECK(!hides({10, 0, 3.5f}, half, {}));
        scene::Mat4 rotated;
        rotated.m[0][0] = rotated.m[2][2] = 0;
        rotated.m[0][2] = -1;
        rotated.m[2][0] = 1;
        CHECK(hides({8, 0, 0}, {1, 1, 2}, {}));
        CHECK(!hides({8, 0, 0}, {1, 1, 2}, rotated));
    }
    CHECK(!p.occluded);
    scene::Mat4 moved;
    moved.m[3][0] = 10;
    world.SetLocal(p.node, moved);
    volumes.Apply(sim, world);
    CHECK(p.occluded);
    moved.m[3][0] = 5;
    world.SetLocal(p.node, moved);
    volumes.Apply(sim, world);
    CHECK(!p.occluded);
    p.pauseOffscreen = false;
    CHECK(!PropOcclusion::Needed(sim));
    p.pauseOffscreen = true;
    world.Scene().cull = false;
    volumes.Build(world.Scene(), data, {}, false);
    volumes.CollectDrawOccluders(world.Scene());
    CHECK(draws.empty());
    moved.m[3][0] = 10;
    world.SetLocal(p.node, moved);
    p.occluded = true;
    volumes.Apply(sim, world);
    CHECK(!p.occluded);
    CHECK(!hidden(10, 0, 0));
}

static void testPlaneCrash() {
    ZeroWorld world;
    CPlanecrash plane;
    plane.world = &world;
    plane.node = world.NewObject(1);
    plane.playing = false;
    const int engine = world.NewObject(CalcStrCRC("Falling_engine01"));
    world.Attach(engine, plane.node);
    scene::Mat4 root;
    root.m[3][0] = 10;
    root.m[3][1] = 54.9f;
    world.SetLocal(plane.node, root);
    plane.bones = {plane.node, engine};
    plane.ActivateAnimation(true);
    plane.DropEngine({20, 0, 0});
    CHECK(world.NodeAt(engine).parent < 0 && plane.bones[1] == -1);
    CHECK(!world.Scene().objects.empty() && world.Scene().objects.front().node == engine);
    CHECK(near(world.World(engine).Translation().x, 10, .001f));
    OneWorldStepPerFrame();
    plane.Update(.02f);
    CHECK(near(world.World(engine).Translation().x, 10.2f, .001f));
    CHECK(world.World(engine).Translation().y < 54);
    plane.KillParticles();
    CHECK((world.NodeAt(engine).flags & 2) && (world.NodeAt(plane.node).flags & 2));
    CSceneManager::Get()->Reset();
    effects::ParticleManager::Get()->Clear();
}

// CHelicopter::Update 0x133638's lens dirt: in split screen each view's camera accumulates and throws its own (+0x140
// per view), player One's first; solo play uses only the first accumulator
// Setup 0x184110's group filter and the contacts between bodies of two solvers (contactPointAddedCallback 0x190e18's
// branch for two bodies).
static void testBodyPairs() {
    using H = CHavokManager;
    const uint32_t ragdoll = H::Filter(H::kRagdollGroup, 0), grenade = H::Filter(H::kGhostWallGroup, 0);
    CHECK(!H::IsCollisionEnabled(ragdoll, ragdoll));  // one group
    CHECK(H::IsCollisionEnabled(ragdoll, 0) && H::IsCollisionEnabled(ragdoll, grenade));
    CHECK(!H::IsCollisionEnabled(grenade, H::kGhostWallFilter) && H::IsCollisionEnabled(0, H::kGhostWallFilter));
    CHECK(!H::IsCollisionEnabled(ragdoll, H::kCharacterBoxFilter) && !H::IsCollisionEnabled(0, H::kCharacterBoxFilter));
    CHECK(H::IsCollisionEnabled(H::Filter(9, 1), H::kCharacterBoxFilter));
    CHECK(!H::IsCollisionEnabled(H::Filter(8, 1), H::Filter(9, 1)) && H::IsCollisionEnabled(H::Filter(8, 1), 0));
    CHECK(!H::IsCollisionEnabled(H::Filter(H::kDestroyedGroup, 7), H::kLevelFilter));
    CHECK(H::IsCollisionEnabled(H::Filter(10, 6), H::Filter(11, 6)) && !H::IsCollisionEnabled(H::Filter(10, 6), H::Filter(10, 6)));
    {
        auto& physics = *H::Get();
        CHECK(physics.DescriptorFilter(12, 5) == H::Filter(12, 1));
        CHECK(physics.DescriptorFilter(-1, 5.153f) == grenade && physics.DescriptorFilter(-1, 5) == 0);
        const uint32_t own = physics.DescriptorFilter(-1, 2.123f);
        CHECK((own & 0xffff) == 6 && (own >> 16) > H::kDestroyedGroup);
        CHECK(physics.DescriptorFilter(-1, 2.123f) >> 16 == (own >> 16) + 1);
    }
    // two equal boxes high above the level: the moving one meets the resting one, both share the impulse; both sound
    // once (the sum of the masses) and wait 0.4 s
    LevelHavokShape box, small;
    box.halfExtents = {.5f, .5f, .5f};
    small.halfExtents = {.3f, .3f, .3f};
    const auto& level = *H::Get();
    auto run = [&](uint32_t filterB, float& speedA, float& speedB, float& cooldownB) {
        CRagdoll a, b;
        CHECK(a.LoadBody(small, 10, scene::PoseMatrix({0, 0, 0, 1}, {0, 500, 0})));
        CHECK(b.LoadBody(box, 10, scene::PoseMatrix({0, 0, 0, 1}, {1.f, 500, 0})));
        a.parts.front().material = 4, b.parts.front().material = 5;
        b.parts.front().filter = filterB;
        a.ApplyPointImpulse(0, a.motion.front().world.Translation(), {40, 0, 0});
        float cooldownA = -1;
        for (int i = 0; i < 10; ++i) {
            a.Step(level);
            b.Step(level);
            if (i == 2) cooldownA = a.parts.front().cooldown, cooldownB = b.parts.front().cooldown;
        }
        speedA = a.motion.front().linear.x, speedB = b.motion.front().linear.x;
        if (filterB == 0) CHECK(cooldownA > .3f);
    };
    float speedA = 0, speedB = 0, cooldownB = 0;
    run(0, speedA, speedB, cooldownB);
    CHECK(near(speedA, 2, .1f) && near(speedB, 2, .1f) && cooldownB > .3f);  // no restitution: they move on together
    run(H::Filter(H::kRagdollGroup, 0) & 0xffff0000u, speedA, speedB, cooldownB);  // group +0xb4 layer 0: touches
    CHECK(speedB > 1.5f);
    run(H::Filter(H::kDestroyedGroup, 7), speedA, speedB, cooldownB);  // layers 0 and 7 never touch
    CHECK(near(speedA, 4, .01f) && near(speedB, 0, .01f) && cooldownB < 0);
}

// The vehicles' chassis bodies (CreateVehicle 0x18b178's classes: two boxes, the vehicles' group on layer 5,
// key-framed by the stream): a moving vehicle pushes a layer-0 body along at its own speed and sounds the pair; a
// layer-7 body (destroyed props) passes through
static void testVehicleBody() {
    using H = CHavokManager;
    auto& physics = *H::Get();
    const auto boxes = CVehicle::ConstructorBoxes("Technical_Humvee");
    CHECK(boxes.size() == 2 && near(boxes[0].half.x, 2.4f, 1e-6f) && near(boxes[1].frame.Translation().y, .35f, 1e-6f));
    CHECK(CVehicle::ConstructorBoxes("Civilian").empty() && CVehicle::ReusesDescriptorBody("Tank_BMP"));
    CHECK(near(CVehicle::ShapeRadius("Technical_Humvee"), CVehicle::ShapeRadius("technical"), 1e-6f));
    CHECK(!H::IsCollisionEnabled(H::Filter(H::kVehicleGroup, 5), H::kGhostWallFilter));
    LevelHavokShape small;
    small.halfExtents = {.3f, .3f, .3f};
    auto run = [&](uint32_t filter, float& speed, float& cooldown) {
        scene::Mat4 pose = scene::PoseMatrix({0, 0, 0, 1}, {0, 800, 0});
        const int index = physics.AddKeyframedBody(-1, pose, boxes, H::Filter(H::kVehicleGroup, 5));
        CHECK(physics.Bodies()[size_t(index)].keyframed && physics.Bodies()[size_t(index)].boundRadius > 2.4f);
        CRagdoll b;
        CHECK(b.LoadBody(small, 10, scene::PoseMatrix({0, 0, 0, 1}, {2.8f, 800, 0})));
        b.parts.front().material = 4;
        b.parts.front().filter = filter;
        for (int i = 0; i < 15; ++i) {
            pose.m[3][0] += 5 * .02f;
            physics.MoveKeyframedBody(index, pose, .02f, true);
            if (i == 0) CHECK(b.Sleeping());  // LoadBody's body rests until something wakes it
            CRagdoll::WakeNearKeyframed(physics, index, .02f);  // as CVehicle::Update
            b.Step(physics);
            if (i == 6) cooldown = b.parts.front().cooldown;
        }
        CHECK(near(physics.Bodies()[size_t(index)].linear.x, 5, 1e-3f));
        speed = b.motion.front().linear.x;
        physics.MoveKeyframedBody(index, pose, 0, false);  // out of the world for the other tests
    };
    float speed = 0, cooldown = 0;
    run(H::Filter(H::kRagdollGroup, 0), speed, cooldown);
    CHECK(near(speed, 5, .3f) && cooldown > 0);
    run(H::Filter(H::kDestroyedGroup, 7), speed, cooldown);
    CHECK(near(speed, 0, .01f) && cooldown < 0);

    // Cache a miss, then move the mass centre toward the vehicle.
    // Neither the shift nor the old radius alone would reach it.
    auto pose = scene::PoseMatrix({0, 0, 0, 1}, {0, 800, 0});
    const int index = physics.AddKeyframedBody(-1, pose, boxes, H::Filter(H::kVehicleGroup, 5));
    pose.m[3][0] += .1f;
    physics.MoveKeyframedBody(index, pose, .02f, true);
    const auto& body = physics.Bodies()[size_t(index)];
    const auto centre = scene::TransformPoint(body.boundCentre, pose);
    const auto start = centre + scene::Vec3{body.boundRadius + 1.8f, 0, 0};
    CRagdoll sleeper;
    CHECK(sleeper.LoadBody(small, 10, scene::PoseMatrix({0, 0, 0, 1}, start)));
    CRagdoll::WakeNearKeyframed(physics, index, .02f);
    CHECK(sleeper.Sleeping());
    sleeper.SetChassis(10, {1, 1, 1}, -.75f, 0);
    CRagdoll::WakeNearKeyframed(physics, index, .02f);
    CHECK(!sleeper.Sleeping());
    // Reload at the same centre. A smaller hull must lose the larger bound.
    LevelHavokShape tiny;
    tiny.halfExtents = {.05f, .05f, .05f};
    CHECK(sleeper.LoadBody(tiny, 10, scene::PoseMatrix({0, 0, 0, 1}, start)));
    sleeper.SetChassis(10, {1, 1, 1}, -.75f, 0);
    CRagdoll::WakeNearKeyframed(physics, index, .02f);
    CHECK(sleeper.Sleeping());

    // The first pose of a stream across the level: what rests on the way stays asleep, what rests there wakes.
    CRagdoll onTheWay, there;
    CHECK(onTheWay.LoadBody(small, 10, scene::PoseMatrix({0, 0, 0, 1}, {40, 800, 0})));
    CHECK(there.LoadBody(small, 10, scene::PoseMatrix({0, 0, 0, 1}, {82, 800, 0})));
    pose.m[3][0] = 80;
    physics.MoveKeyframedBody(index, pose, .02f, true);
    CRagdoll::WakeNearKeyframed(physics, index, .02f);
    CHECK(onTheWay.Sleeping() && !there.Sleeping());
    physics.MoveKeyframedBody(index, pose, 0, false);
}

// CHavokUtils::CastRay 0x18fac0 (flags 3) casts the hkWorld with no filter: a vehicle's constructor boxes (an
// hkListShape in the world, CFSWTechnicalVehicle 0x1424f0) stop it. The list shape's user data is
// AddShapeObjectToLut 0x187708's index (after the level's own table entries), so the material handed out is that
// index (class 0), not 0xffffffff.
static void testVehicleRayHit() {
    using H = CHavokManager;
    auto& physics = *H::Get();
    LevelCollision c;
    c.vertices = {{-50, 0, -50}, {-50, 0, 50}, {50, 0, 50}, {50, 0, -50}};
    c.triangles = {{{0, 1, 2}, 0x1000}, {{0, 2, 3}, 0x1000}};
    c.objectTableBase = 912;
    physics.Setup(c);
    const int index = physics.AddKeyframedBody(-1, scene::PoseMatrix({0, 0, 0, 1}, {0, 1, 0}),
                                               CVehicle::ConstructorBoxes("Technical_Humvee"),
                                               H::Filter(H::kVehicleGroup, 5));
    CHECK((physics.Bodies()[size_t(index)].userData & 0xffffu) == 912);
    uint32_t material = 0;
    scene::Vec3 hit, n;
    float fraction = 0;
    int body = -2;
    // along x at the lower box's height: its face at x -2.4
    CHECK(CHavokUtils::CastRay({-10, 1, 0}, {10, 1, 0}, &material, &hit, &n, &fraction, 3, &body));
    CHECK(body == index && near(hit.x, -2.4f, 1e-4f) && near(n.x, -1, 1e-5f) && material == 912);
    // the upper box (x -.1 .. .9, y .65 .. 2.05 in the world) above the lower one (top at 1.5)
    CHECK(CHavokUtils::CastRay({.4f, 5, 0}, {.4f, -5, 0}, nullptr, &hit, nullptr, nullptr, 3) && near(hit.y, 2.05f, 1e-4f));
    CHECK(CHavokUtils::CastRay({2, 5, 0}, {2, -5, 0}, nullptr, &hit, nullptr, nullptr, 3) && near(hit.y, 1.5f, 1e-4f));
    // the static-only cast (flags 1) and a vehicle out of the world (DeActivate) leave it to the level
    CHECK(CHavokUtils::CastRay({2, 5, 0}, {2, -5, 0}, &material, &hit, nullptr, nullptr, 1) && near(hit.y, 0, 1e-4f));
    physics.MoveKeyframedBody(index, physics.Bodies()[size_t(index)].matrix, 0, false);
    CHECK(CHavokUtils::CastRay({2, 5, 0}, {2, -5, 0}, &material, &hit, nullptr, nullptr, 3, &body) && body == -1 &&
          material == 0x1000);
    physics.Reset();
}

static void testWorldRayBounds() {
    CHavokManager level;
    CHavokManager::RayHit hit;
    BodyHull::Primitive box;
    box.half = {1, 2, 3};
    box.frame = scene::PoseMatrix({0, 0, 0, 1}, {12, 0, 0});
    const int first = level.AddKeyframedBody(-1, {}, {box}, 0);
    const auto ray = [&](float x, int ignore = -1) {
        return level.CastWorld({x, 0, -6}, {x, 0, 6}, &hit, ignore);
    };
    CHECK(ray(12) && hit.body == first && hit.fraction == .25f);
    CHECK(ray(13) && !ray(14) && !ray(12, first));
    // Reposition an off-centre primitive and toggle its presence. The two
    // bodies coincide, so ordinary casts must keep the earlier slot.
    const auto pose = scene::PoseMatrix({0, 1, 0, 0}, {52, 0, 0});
    level.MoveKeyframedBody(first, pose, 0, false);
    CHECK(!ray(12) && !ray(40));
    const int second = level.AddKeyframedBody(-1, pose, {box}, 0);
    CHECK(ray(40) && hit.body == second);
    level.MoveKeyframedBody(first, pose, 0, true);
    CHECK(ray(40) && hit.body == first && ray(40, first) && hit.body == second);
    level.DisableBody(first);
    CHECK(ray(40) && hit.body == second);
    level.Reset();
    CHECK(!ray(40));
    CHECK(level.CreatePropBox(box.half, {}) == 0);
    CHECK(!ray(40) && ray(0) && hit.body == 0);
    // Plane-only shapes have no finite vertex bound. They still participate.
    BodyHull::Primitive planes;
    planes.type = 3;
    planes.planes.push_back({0, 0, -1, 0});
    const int mixed = level.AddKeyframedBody(-1, {}, {box, planes}, 0);
    CHECK(ray(-80) && hit.body == mixed && hit.fraction == .5f);
}

// Linux x86-64 reference with -ffp-contract=off. Project onto a navigation
// edge, then cast down at that exact point. A one-bit difference can put
// peers on opposite sides of a clearance or collision threshold.
static void testPathAndTerrainDeterminism() {
    CAICellEdge edge;
    edge.v1 = {-2.3f, 0, 1.2f};
    edge.v2 = {3.6f, 0, -1.7f};
    scene::Vec3 p;
    const float distance = edge.Distance({1.4f, 0, 1.9f}, &p);
    CHECK(std::bit_cast<uint32_t>(p.x) == 0x3ece4ae8u);
    CHECK(std::bit_cast<uint32_t>(p.z) == 0xbe03a308u);
    CHECK(std::bit_cast<uint32_t>(distance) == 0x4010a9a3u);

    LevelCollision slope;
    slope.vertices = {{-4.3f, .2f, -3.1f}, {0, 2.7f, 5.2f}, {5.6f, -.4f, -3}};
    slope.triangles = {{{0, 1, 2}, 0x1000}};
    CHavokManager physics;
    physics.Setup(slope);
    CHavokManager::RayHit hit;
    CHECK(physics.CastStatic({p.x, 4, p.z}, {p.x, -2, p.z}, &hit));
    CHECK(std::bit_cast<uint32_t>(hit.fraction) == 0x3f04950eu);
    CHECK(std::bit_cast<uint32_t>(hit.normal.x) == 0x40a75c28u);
    CHECK(std::bit_cast<uint32_t>(hit.normal.y) == 0x42a37ae0u);
    CHECK(std::bit_cast<uint32_t>(hit.normal.z) == 0xc1daa3d7u);
}

static void testRepeatedTerrainCasts() {
    CHavokManager physics;
    LevelCollision floor;
    floor.vertices = {{-4, 0, -4}, {-4, 0, 4}, {4, 0, 4}, {4, 0, -4}};
    floor.triangles = {{{0, 1, 2}, 0x1000}, {{0, 2, 3}, 0x2000}};
    physics.Setup(floor);
    const scene::Vec3 from{0, 2, 0}, to{0, -2, 0};
    CHavokManager::RayHit hit;
    // Shared edge. Keep the triangle selected by the tree, including ties.
    CHECK(physics.CastStatic(from, to, nullptr));
    CHECK(physics.CastStatic(from, to, &hit));
    CHECK(hit.triangle == 1 && hit.fraction == .5f && hit.normal.y == 64.f);
    CHECK(!physics.CastStatic(from, to, &hit, .25f));
    CHECK(hit.triangle == 1 && hit.fraction == .5f);
    // Same origin, different endpoint. A miss leaves the caller's result alone.
    for (int i = 0; i < 2; ++i) {
        CHECK(!physics.CastStatic(from, {0, 1, 0}, &hit));
        CHECK(hit.triangle == 1 && hit.fraction == .5f);
    }
    CHECK(physics.CastStatic(from, to, &hit) && hit.fraction == .5f);
    CHECK(physics.CastStatic({0, 1, 0}, to, &hit) && hit.fraction == 1.f / 3);
    CHECK(physics.CastStatic(from, to, &hit) && hit.fraction == .5f);

    // Change levels without moving the ray, then alternate two live worlds.
    CHavokManager other;
    other.Setup(floor);
    for (auto& v : floor.vertices) v.y = 1;
    physics.Setup(floor);
    CHECK(physics.CastStatic(from, to, &hit) && hit.fraction == .25f);
    CHECK(other.CastStatic(from, to, &hit) && hit.fraction == .5f);
    CHECK(physics.CastStatic(from, to, &hit) && hit.fraction == .25f);
    physics.Reset();
    CHECK(!physics.CastStatic(from, to, &hit));
}

static void testTerrainRaySlabs() {
    // Force internal nodes. Ray length and direction stay constant as closer
    // triangles shorten the accepted interval during traversal.
    LevelCollision levels;
    for (int y = -4; y <= 4; ++y) {
        const auto base = uint16_t(levels.vertices.size());
        levels.vertices.insert(levels.vertices.end(), {{-4, float(y), -4}, {-4, float(y), 4}, {4, float(y), -4}});
        levels.triangles.push_back({{base, uint16_t(base + 1), uint16_t(base + 2)}, 0});
    }
    CHavokManager physics;
    physics.Setup(levels);
    CHavokManager::RayHit hit;
    for (float side : {-1.f, 1.f}) {
        const int first = side > 0 ? 8 : 0;
        for (float x : {-4.f, -2.f, 0.f}) {
            // Exactly parallel to two axes, including a slab boundary.
            CHECK(physics.CastStatic({x, 6 * side, -2}, {x, -2 * side, -2}, &hit, .25f));
            CHECK(hit.triangle == first && hit.fraction == .25f && hit.normal.y == side * 64.f);
            CHECK(!physics.CastStatic({x, 6 * side, -2}, {x, -2 * side, -2}, &hit, .24f));
        }
        CHECK(physics.CastStatic({-2 + side, 6 * side, -2 - side}, {-2 - side, -2 * side, -2 + side}, &hit));
        CHECK(hit.triangle == first && hit.fraction == .25f);
        CHECK(!physics.CastStatic({-5, 6 * side, -2}, {-5, -2 * side, -2}, &hit));
    }
    CHECK(!physics.CastStatic({0, 0, 0}, {0, 0, 0}, &hit));
}

static void testSegmentBackstep() {
    auto& physics = *CHavokManager::Get();
    LevelCollision floor;
    floor.vertices = {{-20, 0, -20}, {-20, 0, 20}, {20, 0, 20}, {20, 0, -20}};
    floor.triangles = {{{0, 1, 2}, 0x1000}, {{0, 2, 3}, 0x1000}};
    physics.Setup(floor);
    CRagdoll body;
    // MOUT3 at the end of the free fall. The next step is still ballistic.
    body.LoadProjectile({0, .21096671f, 1}, {1.518179f, -5.938361f, -1.23822f});
    auto& m = body.motion.front();
    m.world = scene::PoseMatrix({-.062800556f, -.46421012f, -.2041391f, -.85958856f}, {0, .21096671f, 1});
    m.angular = {2.3675f, 8.7374f, -2.4932f};
    body.Step(physics, .02f);
    CHECK(near(m.world.Translation().y, .0888442f, 1e-5f) && near(m.linear.y, -6.106124f, 1e-5f));
    body.Step(physics, .02f);
    CHECK(m.world.Translation().y > .15f && m.linear.y > 3);
    body.LoadProjectile({0, .15f, 1}, {0, -6, 0});
    body.Step(physics, .02f);
    body.Step(physics, .02f);
    CHECK(body.motion.front().linear.y > 3);  // already penetrating halfway along the sweep
    physics.Reset();
}

// What the movement cursor has to say of a place, in VR: whole for both eyes over flat ground, kerbs, slopes and behind walls, as large to the eye at any
// distance, and high enough over the place to leave it free
static void testStandingMarker() {
    auto& physics = *CHavokManager::Get();
    xr::displaySample = {};
    const scene::Vec3 eye{0, 1.6f, 0};
    xr::displaySample.head.m[3][1] = eye.y;
    enum { Flat, Kerb, Uphill, Downhill, Wall, kGrounds };
    for (int ground = 0; ground < kGrounds; ++ground) {
        auto height = [&](float d) {
            return ground == Uphill ? d * .25f : ground == Downhill ? d * -.2f : ground == Kerb && d > 1.2f ? .15f : 0.f;
        };
        LevelCollision c;
        auto strip = [&](float d0, float y0, float d1, float y1) {
            const auto base = uint16_t(c.vertices.size());
            c.vertices.insert(c.vertices.end(), {{-60, y0, -d0}, {60, y0, -d0}, {60, y1, -d1}, {-60, y1, -d1}});
            c.triangles.push_back({{base, uint16_t(base + 1), uint16_t(base + 2)}, 0x1000});
            c.triangles.push_back({{base, uint16_t(base + 2), uint16_t(base + 3)}, 0x1000});
        };
        if (ground == Kerb) strip(-5, 0, 1.2f, 0), strip(1.2f, 0, 1.2f, .15f), strip(1.2f, .15f, 60, .15f);
        else strip(-5, height(-5), 60, height(60));
        if (ground == Wall) strip(1.3f, 0, 1.3f, 1.1f);
        physics.Setup(c);
        for (float d : {1.4f, 5.f, 25.f}) {
            render::DisplayList list;
            spatial::Symbol what;
            render::DrawQuad2D(what.icon, {}, 264, 173, 376, 275, 0, 0, 1, 1, 0xffffffff);
            CHECK(what.any());
            what.over(list, {0, height(d), -d});
            const size_t n = what.icon.vertices().size() + what.plate.vertices().size();
            CHECK(n && list.vertices().size() == 2 * n);  // whole, then faintly what is hidden
            float lo = 1e9f, x0 = 1e9f, x1 = -1e9f;
            for (size_t i = 0; i < n; ++i) {
                const auto& v = list.vertices()[i];
                const scene::Vec3 p{v.x, v.y, v.z};
                for (float side : {-.032f, .032f}) CHECK(!physics.CastStatic(eye + scene::Vec3{side, 0, 0}, p, nullptr));
                const auto from = p - eye;
                const float reach = std::sqrt(scene::Dot(from, from));
                lo = std::min(lo, p.y), x0 = std::min(x0, from.x / reach), x1 = std::max(x1, from.x / reach);
                CHECK(reach > .5f);
            }
            CHECK(near(x1 - x0, .2060f, .0015f));
            if (ground == Flat) CHECK(lo > .9f && lo < 1.2f + d * .1f);
        }
    }
    physics.Reset();
    xr::displaySample = {};
}

// the body limit (PcOptions::bodyLimit): the 16th body freezes the oldest dead one (CHuman +0x20c == 6), none
// while the option is off or no tracked body is dead
static void testBodyLimit() {
    std::vector<std::unique_ptr<CHuman>> owners;
    std::vector<std::unique_ptr<CRagdoll>> bodies;
    auto add = [&](int state) {
        owners.push_back(std::make_unique<CHuman>());
        owners.back()->bodyState = state;
        bodies.push_back(std::make_unique<CRagdoll>());
        bodies.back()->Track(owners.back().get());
    };
    const size_t base = CRagdoll::TrackedCount();
    CRagdoll::SetBodyLimit(false);
    for (int i = 0; i < 16; ++i) add(6);
    CHECK(CRagdoll::TrackedCount() == base + 16);
    for (auto& b : bodies) CHECK(!b->Frozen());
    bodies.clear();
    owners.clear();
    CHECK(CRagdoll::TrackedCount() == base);
    CRagdoll::SetBodyLimit(true);
    add(1);  // alive (knocked down): never frozen
    for (int i = 0; i < 14; ++i) add(6);
    CHECK(CRagdoll::TrackedCount() == base + 15);
    add(6);
    CHECK(!bodies[0]->Frozen() && bodies[1]->Frozen() && !bodies[2]->Frozen() && !bodies[15]->Frozen());
    CHECK(CRagdoll::TrackedCount() == base + 15);
    add(6);
    CHECK(bodies[2]->Frozen() && !bodies[16]->Frozen());
    bodies[3]->Untrack();  // Deactivate (SetRBToBones on a revived one) leaves the list
    add(6);
    CHECK(!bodies[4]->Frozen() && CRagdoll::TrackedCount() == base + 15);
    CRagdoll::SetBodyLimit(false);
    bodies.clear();
    CHECK(CRagdoll::TrackedCount() == base);
}

static void testContactIsland() {
    auto& physics = *CHavokManager::Get();
    physics.Setup({});
    LevelHavokShape box;
    box.halfExtents = {.5f, .5f, .5f};
    CRagdoll chain[3];
    for (int i = 0; i < 3; ++i) {
        auto& s = chain[i];
        CHECK(s.LoadBody(box, 10, scene::PoseMatrix({0, 0, 0, 1}, {float(i), 0, 0})));
        s.parts.front().filter = 0;
        s.SetPinned();
    }
    chain[0].Wake();
    for (int i = 0; i < 200; ++i) {
        for (auto& s : chain) s.Step(physics);
        CHECK(chain[0].Sleeping() == chain[1].Sleeping() && chain[1].Sleeping() == chain[2].Sleeping());
    }
    CHECK(chain[0].Sleeping());
    chain[2].Wake();
    CHECK(!chain[0].Sleeping() && !chain[1].Sleeping());
    chain[1].Deactivate();
    for (int i = 0; i < 200; ++i) for (auto& s : chain) s.Step(physics);
    chain[0].Wake();
    CHECK(chain[2].Sleeping());
    physics.Reset();
}

// The casts and box queries find the level's triangles, the bodies and the solvers by their places. They answer as if each
// of them was asked.
static void testCastPlaces() {
    uint32_t seed = 7;
    const auto random = [&](float least, float most) {
        seed = seed * 1664525 + 1013904223;
        return least + (most - least) * float(seed >> 8) / float(1 << 24);
    };
    const auto place = [&](float width, float height) {
        return scene::Vec3{random(-width, width), random(0, height), random(-width, width)};
    };
    const auto turned = [&](const scene::Vec3& at) {
        const float half = random(-1.5f, 1.5f);
        return scene::PoseMatrix({0, std::sin(half), 0, std::cos(half)}, at);
    };
    LevelCollision mesh;
    for (int i = 0; i < 1200; ++i) {
        const auto first = uint16_t(mesh.vertices.size());
        const auto at = place(60, 12);
        const float size = i % 10 ? 2.f : 20.f;
        for (int k = 0; k < 3; ++k) mesh.vertices.push_back(at + place(size, size));
        // (a few hardly wider than a rope)
        if (i % 40 == 7) mesh.vertices.back() = mesh.vertices[size_t(first) + 1] + scene::Vec3{.04f, .02f, .03f};
        mesh.triangles.push_back({{first, uint16_t(first + 1), uint16_t(first + 2)}, 0});
    }
    CHavokManager world;
    world.Setup(mesh);
    // the same triangles asked one after the other
    const auto cast = [&](const scene::Vec3& from, const scene::Vec3& to, CHavokManager::RayHit* best) {
        const auto d = to - from;
        for (size_t t = 0; t < mesh.triangles.size(); ++t) {
            const auto* v = mesh.vertices.data() + t * 3;
            const auto one = v[1] - v[0], two = v[2] - v[0], n = scene::Cross(one, two);
            const float along = scene::Dot(d, n), s = scene::Dot(v[0] - from, n) / along;
            if (!(s >= 0 && s <= best->fraction)) continue;
            const auto p = from + d * s - v[0];
            const float a = scene::Dot(one, one), b = scene::Dot(one, two), c = scene::Dot(two, two), whole = a * c - b * b;
            const float x = scene::Dot(p, one), y = scene::Dot(p, two);
            const float u = (c * x - b * y) / whole, w = (a * y - b * x) / whole;
            if (u < 0 || w < 0 || u + w > 1) continue;
            best->fraction = s, best->triangle = int(t);
            best->normal = along > 0 ? n * -1.f : n;
        }
        return best->triangle >= 0;
    };
    const auto inside = [&](int triangle) {
        const auto* v = mesh.vertices.data() + size_t(triangle) % mesh.triangles.size() * 3;
        return v[0] * .3f + v[1] * .45f + v[2] * .25f;
    };
    const auto box = [&] {
        BodyHull::Primitive one;
        one.half = {random(.1f, 1), random(.1f, 1), random(.1f, 2)};
        return one;
    };
    std::vector<int> bodies;
    for (int i = 0; i < 50; ++i) bodies.push_back(world.AddKeyframedBody(-1, turned(place(60, 6)), {box()}, 0));
    LevelHavokShape shape;
    shape.halfExtents = {.3f, .2f, .6f};
    std::vector<CRagdoll> dropped(40);
    for (auto& body : dropped) {
        CHECK(body.LoadBody(shape, 1, turned(place(60, 6))));
        body.worldCast = true;
    }
    int hits[4] = {}, met[2] = {}, crossed = 0;
    for (int turn = 0; turn < 6; ++turn) {
        for (int i = turn; i < 50 && turn; i += 7)
            world.MoveKeyframedBody(bodies[size_t(i)], turned(place(60, 6)), i % 2 ? .02f : 0, i % 3 != 0);
        for (size_t i = size_t(turn); i < dropped.size() && turn; i += 5) {
            dropped[i].motion.front().world = turned(place(60, 6));
            dropped[i].RefreshCastBound();
        }
        if (turn == 3) CRagdoll::RefreshActive();
        if (turn == 4) dropped.erase(dropped.begin() + 9);
        for (int i = 0; i < 250; ++i) {
            auto from = place(62, 12);
            // of all lengths, some along an axis
            auto way = place(1, 1) + scene::Vec3{0, -.5f, 0};
            if (i % 9 == 0) way.x = 0;
            if (i % 11 == 0) way.z = 0;
            auto to = from + way * (i % 3 ? random(.05f, 3) : random(3, 120));
            // and some past the bodies
            if (i % 5 == 1) to = world.Bodies()[size_t(bodies[size_t(i % 50)])].matrix.Translation() + way;
            if (i % 5 == 2) to = dropped[size_t(i) % dropped.size()].motion.front().world.Translation() + way * .3f;
            if (i % 5 == 1 || i % 5 == 2) from = to + place(4, 4);
            // and short steps by the mesh
            if (i % 5 == 3) {
                from = inside(i * 7 + turn) + way * .04f;
                to = from + way * -random(.02f, .4f);
            }
            CHavokManager::RayHit hit, best;
            int kind = cast(from, to, &best);
            CHECK(world.CastStatic(from, to, &hit) == (kind == 1));
            CHECK(!kind || (hit.fraction == best.fraction && hit.triangle == best.triangle && hit.normal.x == best.normal.x));
            // again, and from and to nearly the same places: what was in the way may have gone out of it
            for (float moved : {0.f, .02f, .3f}) {
                const auto a = from + way * moved, b = to + scene::Vec3{moved, -moved, moved};
                CHavokManager::RayHit near, other;
                const bool any = cast(a, b, &near);
                CHECK(world.CastStatic(a, b, &other) == any);
                CHECK(!any || (other.fraction == near.fraction && other.triangle == near.triangle));
                crossed += any;
            }
            for (size_t k = 0; k < bodies.size(); ++k) {
                const auto& body = world.Bodies()[size_t(bodies[k])];
                if (body.enabled && CHavokManager::CastHull(body.primitives, body.matrix, from, to, &best)) kind = 2;
            }
            for (const auto& body : dropped)
                if (CHavokManager::CastHull(BodyHull(shape).primitives, body.motion.front().world, from, to, &best)) kind = 3;
            CHECK(world.CastWorld(from, to, &hit) == (kind != 0));
            CHECK(!kind || (hit.fraction == best.fraction && (hit.body >= 0) == (kind == 2) && hit.object == (kind == 3)));
            ++hits[kind];
        }
        // the short steps of a cloud, with what is about it found once
        for (int i = 0; i < 60; ++i) {
            const auto middle = i % 3 == 0   ? inside(i * 5 + turn)
                                : i % 3 == 1 ? world.Bodies()[size_t(bodies[size_t(i % 50)])].matrix.Translation()
                                             : dropped[size_t(i) % dropped.size()].motion.front().world.Translation();
            const scene::Vec3 room{1.5f, 1, 1.5f};
            CHavokManager::Nearby around;
            world.Gather(middle - room, middle + room, &around);
            CHECK(around.known);
            for (int k = 0; k < 12; ++k) {
                // (some leave it)
                const auto from = middle + place(1, 1), to = from + (place(1, 1) - scene::Vec3{0, .5f, 0}) * .8f;
                CHavokManager::RayHit hit, best;
                const bool any = world.CastWorld(from, to, &best);
                CHECK(world.CastWorld(from, to, &hit, -1, &around) == any);
                CHECK(hit.fraction == best.fraction && hit.triangle == best.triangle && hit.body == best.body &&
                      hit.object == best.object && hit.normal.y == best.normal.y);
                met[around.count > 0 || around.others] += any;
            }
        }
    }
    for (int n : hits) CHECK(n > 20);
    CHECK(crossed > 500 && met[0] > 50 && met[1] > 100);
    // one without bounds (a grenade's sphere) is asked for every segment, also along an axis
    CRagdoll grenade;
    const scene::Vec3 high{3, 40, 5}, behind{0, 0, 2};
    grenade.LoadProjectile(high, {});
    grenade.worldCast = true;
    for (int i = 0; i < 2; ++i) {
        CHavokManager::RayHit hit;
        CHavokManager::Nearby around;
        world.Gather(high - scene::Vec3{4, 4, 4}, high + scene::Vec3{4, 4, 4}, &around);
        CHECK(world.CastWorld(high - behind, high + behind, &hit) && hit.object && around.others);
        CHECK(world.CastWorld(high - behind, high + behind, &hit, -1, &around) && hit.object);
        CHECK(!world.CastWorld(high - behind + scene::Vec3{1, 0, 0}, high + behind + scene::Vec3{1, 0, 0}, &hit));
        CRagdoll::RefreshActive();
    }
    // a small box's triangles come in the order of a large one's around it
    for (int i = 0; i < 200; ++i) {
        const auto at = place(60, 12), reach = place(1, 1) + scene::Vec3{1, 0, 1};
        const auto list = [&](const scene::Vec3& lo, const scene::Vec3& hi) {
            std::vector<float> found;
            world.VisitStaticTriangles(lo, hi, [&](const auto& a, const auto& b, const auto& c) {
                const auto apart = [](float x, float y, float z, float least, float most) {
                    return std::max({x, y, z}) < least || std::min({x, y, z}) > most;
                };
                if (!apart(a.x, b.x, c.x, at.x, at.x + reach.x) && !apart(a.y, b.y, c.y, at.y, at.y + reach.y) &&
                    !apart(a.z, b.z, c.z, at.z, at.z + reach.z))
                    found.push_back(a.x);
                return true;
            });
            return found;
        };
        const auto small = list(at, at + reach), large = list(at - scene::Vec3{9, 9, 9}, at + scene::Vec3{12, 12, 12});
        CHECK(small == large);
        size_t all = 0;
        for (size_t k = 0; k < mesh.triangles.size(); ++k) {
            const auto *v = mesh.vertices.data() + k * 3;
            const auto within = [&](float scene::Vec3::* axis) {
                return std::max({v[0].*axis, v[1].*axis, v[2].*axis}) >= at.*axis &&
                       std::min({v[0].*axis, v[1].*axis, v[2].*axis}) <= (at + reach).*axis;
            };
            all += within(&scene::Vec3::x) && within(&scene::Vec3::y) && within(&scene::Vec3::z);
        }
        CHECK(small.size() == all);
    }
}

// A part's offset is in body space. Check the nearest fraction and
// tie order against unculled casts before and after moving both parts.
static void testSolverRayBounds() {
    LevelHavokShape box;
    box.halfExtents = {.5f, .25f, .75f};
    box.transform = scene::PoseMatrix({0, 0, 0, 1}, {3, -2, 4});
    box.material = 7;
    const BodyHull hull(box);
    CRagdoll first, second;
    CHECK(first.LoadBody(box, 1, {}));
    box.material = 9;
    CHECK(second.LoadBody(box, 1, {}));
    first.worldCast = second.worldCast = true;
    for (float y : {0.f, 1.f}) {
        const auto pose = scene::PoseMatrix({0, y, 0, 1 - y}, {200, 20, -400 + y * 100});
        first.motion.front().world = second.motion.front().world = pose;
        first.RefreshCastBound();
        second.RefreshCastBound();
        const auto centre = scene::TransformPoint(box.transform.Translation(), pose);
        for (float x : {0.f, .5f, .51f, 4.f}) {
            for (float dz : {0.f, 1.f, -1.f}) {
                const auto from = centre + scene::Vec3{x, 0, 10 * dz};
                const auto to = centre + scene::Vec3{x, 0, -10 * dz};
                CHavokManager::RayHit ref, hit;
                const bool expected = CHavokManager::CastHull(hull.primitives, pose, from, to, &ref);
                CHECK(CRagdoll::CastSolvers(from, to, &hit) == expected);
                CHECK(hit.fraction == ref.fraction && hit.normal.z == ref.normal.z);
                if (expected) {
                    CHECK(hit.object && hit.userData == 7u << 12);
                    CHECK(!CRagdoll::CastSolvers(from, to, &hit));
                }
            }
        }
    }
}

// The same world cast meets the solvers' bodies (hkRayCastCallback::castPrimitive 0x3807f0 has no filter): a dropped
// weapon's box (no user data: material 0xffffffff), a grenade's hkLineSegmentShape (radius 0.07 about a 0.07 long
// segment, user data 0x1000) and a character box; a solver that is not in the world (no motion) does not answer.
static void testSolverRayHit() {
    auto& physics = *CHavokManager::Get();
    LevelCollision c;
    c.vertices = {{-50, 0, -50}, {-50, 0, 50}, {50, 0, 50}, {50, 0, -50}};
    c.triangles = {{{0, 1, 2}, 0x1000}, {{0, 2, 3}, 0x1000}};
    c.objectTableBase = 1;
    c.objectCrcs = {17};
    ZeroWorld world;
    const int root = world.NewObject(9);
    const int child = world.NewObject(17);
    world.Attach(child, root);
    CWeapon round;
    const auto seed = CRandomManager::Get()->GetProjectileRand()->Seed();
    physics.Setup(c);
    physics.ResolveObjectTable(c, world, root);
    uint32_t material = 0;
    scene::Vec3 hit;
    int body = -2;
    {
        CRagdoll weapon;
        LevelHavokShape box;
        box.halfExtents = {.5f, .25f, .5f};
        CHECK(weapon.LoadBody(box, 15, scene::PoseMatrix({0, 0, 0, 1}, {0, .25f, 0})));
        CHECK(CHavokUtils::CastRay({0, 5, 0}, {0, -5, 0}, &material, &hit, nullptr, nullptr, 3, &body) &&
              near(hit.y, 0, 1e-4f) && material == 0x1000);  // not a world cast body yet
        weapon.worldCast = true;
        const auto trace = round.TraceBullet({0, 5, 0}, {0, -5, 0}, 0, false);
        CHECK(trace.hit && trace.solverHit && trace.hitNode == -1);
        CHECK(CHavokUtils::CastRay({0, 5, 0}, {0, -5, 0}, &material, &hit, nullptr, nullptr, 3, &body) &&
              near(hit.y, .5f, 1e-4f) && material == 0xffffffffu && body == -1);
        CHECK(CHavokUtils::CastRay({0, 5, 0}, {0, -5, 0}, &material, &hit, nullptr, nullptr, 1) && near(hit.y, 0, 1e-4f));
    }
    {
        CRagdoll grenade;
        grenade.LoadProjectile({2, 1, 0}, {});
        const auto trace = round.TraceBullet({2, 5, 0}, {2, -5, 0}, 0, false);
        CHECK(trace.hit && trace.solverHit && trace.hitNode == child && trace.body == -1);
        CHECK(CHavokUtils::CastRay({2, 5, 0}, {2, -5, 0}, &material, &hit, nullptr, nullptr, 3) &&
              near(hit.y, 1.105f, 1e-4f) && material == 0x1000);
        scene::Vec3 n;
        CHECK(CHavokUtils::CastRay({0, 1, 0}, {4, 1, 0}, &material, &hit, &n, nullptr, 3) && near(hit.x, 1.93f, 1e-4f) &&
              near(n.x, -1, 1e-5f));
    }
    const int box = physics.CreateKeyFramedCharacterBox(.3f, {-2, 2.2f, 0}, {-2, 0, 0});
    CHECK(CHavokUtils::CastRay({-2, 5, 0}, {-2, -5, 0}, &material, &hit, nullptr, nullptr, 3) && near(hit.y, 2.1f, 1e-4f) &&
          material == 0xffffffffu);
    physics.RemoveCharacterBox(box);
    CHECK(CHavokUtils::CastRay({-2, 5, 0}, {-2, -5, 0}, &material, &hit, nullptr, nullptr, 3) && near(hit.y, 0, 1e-4f));
    CRandomManager::Get()->GetProjectileRand()->SetSeed(seed);
    physics.Reset();
}

// The vehicle kit's friction description (hkVehicleFrictionDescriptionInitValues 0x3c1c10) for MOUT1's parked truck:
// its axles' last wheels (hardpoints 0.1 above the wheel nodes, minus the 0.4 suspension length), the body origin as
// the centre of mass, the friction inertia (0.625, 0.35, 0.5) / 750 at the level's placement (a yaw), 200 kg x m /
// m per axle, equalizer 0.5. Expected: PAL RAM, RaycastVehicle +0x3c (2026-12-15, mout1_start).
static void testVehicleFrictionDescription() {
    namespace vk = fsw::game::vehiclekit;
    vk::FrictionCinfo in;
    in.wheelPosition[0] = {3.333376f, -1.372433f, 1.399318f};
    in.wheelPosition[1] = {-1.289339f, -1.372432f, 1.386040f};
    in.side = {0, 0, 1};
    in.forward = {1, 0, 0};
    in.up = {0, 1, 0};
    scene::Mat4 yaw;
    const scene::Vec3 x = scene::Normalize({-0.494744f, 0, 0.869037f}), y{0, 1, 0}, z = scene::Cross(x, y);
    const scene::Vec3 rows[3] = {x, y, z};
    for (int i = 0; i < 3; ++i) {
        yaw.m[i][0] = rows[i].x;
        yaw.m[i][1] = rows[i].y;
        yaw.m[i][2] = rows[i].z;
    }
    in.inverseInertia = vk::Mat3::Rotated(yaw, scene::Vec3{.625f, .35f, .5f} * (1 / 750.f));
    in.chassisMassInv = 1 / 750.f;
    in.wheelInertia[0] = in.wheelInertia[1] = 2 * .613647f * 100;
    in.wheelRadius[0] = in.wheelRadius[1] = .613647f;
    in.frictionEqualizer = .5f;
    vk::FrictionDescription d;
    vk::InitValues(in, d);
    CHECK(near(d.wheelDistance, 4.62272f, 1e-4f) && near(d.chassisMassInv, .00133333f, 1e-8f));
    CHECK(near(d.axle[0].wheelChassisMassRatio, 1.86183f, 1e-4f) && near(d.axle[1].wheelChassisMassRatio, .979899f, 1e-4f));
    CHECK(near(d.axle[0].xStart, .116364f, 1e-5f) && near(d.axle[0].xStep, 1.15419f, 1e-4f) &&
          near(d.axle[1].xStart, .0612437f, 1e-5f) && near(d.axle[1].xStep, 1.20465f, 1e-4f));
    CHECK(near(d.axle[0].yTable[0], .0642862f, 1e-5f) && near(d.axle[0].yTable[14], .6608f, 1e-4f) &&
          d.axle[0].yTable[15] == 1 && near(d.axle[1].yTable[0], .0624599f, 1e-5f));
    CHECK(near(d.axle[0].wheelSurfaceInertia, 200, 1e-3f) && near(d.axle[0].wheelSurfaceInertiaInv, .005f, 1e-7f) &&
          near(d.axle[0].wheelRadiusInv, 1.6296f, 1e-4f));
    CHECK(near(d.axle[0].wheelDownForceFactor, .5f, 0) && near(d.axle[0].wheelDownForceSumFactor, .139455f, 1e-5f) &&
          near(d.axle[1].wheelDownForceSumFactor, .360545f, 1e-5f));

    // hkVehicleFrictionApplyVehicleFriction 0x3c1f30: a chassis sliding sideways with the grip to stop it stops (both
    // axles' contacts lose their side velocity together); with a tenth of the load the side impulses end on the
    // friction circle (side force = the axle's maximum / dt); a forward force becomes next step's forward impulse
    vk::AxleParams axles[2];
    for (int a = 0; a < 2; ++a) {
        axles[a].contactPoint = {a ? -1.3f : 3.3f, -2, 0};
        axles[a].constraintNormal = {0, 0, 1};
        axles[a].forwardDir = {1, 0, 0};
        axles[a].frictionCoefficient = 4 * .8f;
        axles[a].viscosityFrictionCoefficient = .05f;
        axles[a].wheelDownForce = 3700;
    }
    const auto slide = [&](float load, vk::AxleStatus status[2]) {
        for (auto& a : axles) a.wheelDownForce = load;
        vk::Chassis chassis;
        chassis.linear = {0, 0, .5f};
        chassis.inverseMass = 1 / 750.f;
        chassis.inverseInertia = vk::Mat3::Rotated(scene::Mat4{}, scene::Vec3{.625f, .35f, .5f} * (1 / 750.f));
        vk::ApplyVehicleFriction(.02f, 50, d, axles, chassis, status);
        return chassis;
    };
    vk::AxleStatus held[2];
    auto stopped = slide(3700, held);
    for (const auto& a : axles)
        CHECK(near(scene::Dot(a.constraintNormal, stopped.linear + scene::Cross(stopped.angular, a.contactPoint)), 0,
                   1e-4f));
    CHECK(held[0].skidVelocity == 0 && held[0].sideForce < 0 && held[1].sideForce < 0);
    vk::AxleStatus slipping[2];
    auto sliding = slide(370, slipping);
    CHECK(sliding.linear.z > .3f);
    for (int a = 0; a < 2; ++a) {
        const float down = d.axle[a].wheelDownForceFactor * 370 + d.axle[a].wheelDownForceSumFactor * 740;
        const float most = down * .02f * (3.2f + .05f * .5f);  // viscosity on the side velocity alone
        CHECK(std::fabs(slipping[a].sideForce) <= most * 50 * 1.001f);
    }
    for (auto& a : axles) a.forwardForce = -100;
    vk::AxleStatus braking[2];
    slide(3700, braking);
    CHECK(near(braking[0].delayedForwardImpulse, -2, 1e-5f) && near(braking[1].delayedForwardImpulse, -2, 1e-5f));
    vk::Chassis still;
    still.inverseMass = 1 / 750.f;
    still.inverseInertia = vk::Mat3::Rotated(scene::Mat4{}, scene::Vec3{.625f, .35f, .5f} * (1 / 750.f));
    for (auto& a : axles) a.forwardForce = 0;
    vk::ApplyVehicleFriction(.02f, 50, d, axles, still, braking);
    CHECK(near(still.linear.x, -4 / 750.f, 1e-6f));
}

static void testRestoreVehicleBody() {
    auto& physics = *CHavokManager::Get();
    physics.Setup({});
    std::vector<LevelHavokBody> bodies(1);
    bodies[0].templateCrc = 5;
    bodies[0].shapes = {6, 7};
    bodies[0].mass = 1000;
    std::vector<LevelHavokShape> shapes(2);
    for (int i = 0; i < 2; ++i) {
        shapes[i].nameCrc = 6 + i;
        shapes[i].bodyCrc = 5;
        shapes[i].mass = 500;
        shapes[i].halfExtents = {1, .5f, .5f};
        shapes[i].transform.m[3][0] = float(i);
    }
    physics.SetDescriptors(&bodies, &shapes);
    ZeroWorld world;
    CVehicle vehicle;
    vehicle.world = &world;
    vehicle.node = world.NewObject(9);
    vehicle.bodyDescriptor = 0;
    CHECK(physics.RecreateHKFromDescIndex(world, vehicle.node, 1) == -1);
    vehicle.RestoreChassis(false);
    CHECK(physics.Bodies().size() == 1 && vehicle.physicsBody == 0);
    const auto& b = physics.Bodies().front();
    CHECK(b.shapes.size() == 2 && b.keyframed && b.node == vehicle.node);
    vehicle.vehicleBody = std::make_unique<CRagdoll>();
    CHECK(vehicle.vehicleBody->LoadCompound(b, 1000, shapes));
    vehicle.vehicleBody->SetChassis(750, {.4f, 1, 1}, 0, 0);
    world.SetLocal(vehicle.node, scene::PoseMatrix({0, 0, 0, 1}, {20, 5, 1}));
    vehicle.RestoreChassis(true);
    CHECK(physics.Bodies().size() == 1 && physics.Bodies()[0].matrix.Translation().x == 20);
    CHECK(vehicle.vehicleBody->motion.front().world.Translation().x == 20 && !vehicle.vehicleBody->Pinned());
    CHECK(vehicle.vehicleBody->parts.front().mass == 750 && vehicle.vehicleBody->parts.front().friction == .3f);
    vehicle.RestoreChassis(false);
    CHECK(vehicle.vehicleBody->Pinned() && !vehicle.brakesReleased);
    physics.Reset();
    physics.SetDescriptors(nullptr, nullptr);
}

// A parked vehicle's chassis is a dynamic body pinned where it stands (SetPinned 0x187068: x and z held, y within
// 0.2) on the Havok vehicle kit's four suspension rays (strength 10 x (length - current) x the chassis mass, the
// blueprint's extra gravity 5 on top of the world's 9). A truck on flat ground (hardpoints 0.1 above the wheels,
// length 0.4, the wheels' radius) settles where the four springs carry 14 x its mass, level and in place, and an
// explosion beside it pushes it within the pin before it settles there again.
static void testParkedVehicleSuspension() {
    using H = CHavokManager;
    auto& physics = *H::Get();
    LevelCollision c;
    c.vertices = {{-50, 0, -50}, {-50, 0, 50}, {50, 0, 50}, {50, 0, -50}};
    c.triangles = {{{0, 1, 2}, 0x1000}, {{0, 2, 3}, 0x1000}};
    physics.Setup(c);
    ZeroWorld world;
    CVehicle truck;
    truck.world = &world;
    truck.node = world.NewObject(CalcStrCRC("TestTruck_inst"));
    const scene::Mat4 placed = scene::PoseMatrix({0, 0, 0, 1}, {10, 1.7f, 5});
    world.SetLocal(truck.node, placed);
    constexpr float radius = .6136f;
    for (const char* name : {"ltwheel0", "rtwheel0", "ltwheel1", "rtwheel1"}) {
        const int wheel = world.NewObject(CalcStrID(name));
        world.Attach(wheel, truck.node);
        world.NodeAt(wheel).dims[1] = radius;
        scene::Mat4 local;
        local.m[3][0] = name[7] == '0' ? 2.f : -2.f;
        local.m[3][1] = -1.072f;
        local.m[3][2] = name[0] == 'l' ? -1.4f : 1.4f;
        world.SetLocal(wheel, local);
    }
    truck.BindVehicleParts("Truck_M923");
    auto boxes = CVehicle::ConstructorBoxes("Truck_M923");
    const uint32_t filter = H::Filter(H::kVehicleGroup, 5);
    truck.vehicleBody = std::make_unique<CRagdoll>();
    CHECK(truck.vehicleBody->LoadVehicle(boxes, 750, placed, filter));
    truck.physicsBody = physics.AddKeyframedBody(truck.node, placed, std::move(boxes), filter);
    truck.SetupSuspension(750);
    CHECK(truck.suspension.size() == 4 && near(truck.suspension[0].hardpoint.y, -.972f, 1e-5f));
    // RaycastVehicle::reinitializeInternal's inertia (roll 0.4) and the wheels' mean as the centre of mass
    const auto& part = truck.vehicleBody->parts.front();
    CHECK(near(part.inverseInertia.x, 1 / 300.f, 1e-7f) && near(part.inverseInertia.y, 1 / 750.f, 1e-7f) &&
          near(part.localCentre.x, 0, 1e-6f) && near(part.localCentre.z, 0, 1e-6f));
    truck.InitLoaded();
    CHECK(truck.vehicleUpdates == 0);
    CHECK(near(truck.vehicleBody->motion.front().linear.y,
               (40 * (.4f - (1.7f - .972f - radius)) - 14) / 60, 1e-4f));
    const float rest = .4f - 14.f / 40.f + radius + .972f;  // 4 x 10 (0.4 - current) = 14
    auto settle = [&](int frames) {
        for (int i = 0; i < frames; ++i) {
            physics.AdvanceWorld(1 / 60.f);
            truck.Update(1 / 60.f);
        }
    };
    settle(240);
    const auto& settled = world.World(truck.node);
    CHECK(near(settled.m[3][1], rest, 2e-3f) && near(settled.m[3][0], 10, 1e-4f) && near(settled.m[3][2], 5, 1e-4f));
    CHECK(near(settled.m[1][1], 1, 1e-5f));
    // the keyframed copy other bodies and the world casts meet follows the chassis
    CHECK(near(physics.Bodies()[size_t(truck.physicsBody)].matrix.m[3][1], settled.m[3][1], 1e-5f));
    // a grenade's blast two metres off the side: the body rocks inside the pin, then settles again
    truck.vehicleBody->ApplyExplosion({10, .5f, 8}, 9, 4);
    CHECK(truck.vehicleBody->motion.front().linear.y > .5f);
    settle(3);  // (a frame can take no fixed world step)
    CHECK(world.World(truck.node).m[3][1] > rest + .01f && near(world.World(truck.node).m[3][2], 5, 1e-3f));
    float low = 1e9f;
    for (int i = 0; i < 30; ++i) {
        settle(1);
        low = std::min(low, world.World(truck.node).m[3][1]);
    }
    CHECK(low >= 1.7f - .2f - 1e-4f);
    settle(300);
    CHECK(near(world.World(truck.node).m[3][1], rest, 2e-3f) && near(world.World(truck.node).m[3][0], 10, 1e-4f));
    truck.keyframeWhenPinned = true;
    truck.ReturnBrakes();
    CHECK(truck.vehicleBody->motion.empty());
    truck.ReleaseBrakes({750, 0, 0});
    CHECK(!truck.vehicleBody->Pinned() && near(truck.vehicleBody->motion.front().linear.x, 1, 1e-5f));
    settle(6);
    const float stopped = world.World(truck.node).m[3][0];
    CHECK(stopped > 10.02f && truck.brakeInput == 0);
    truck.ReturnBrakes();
    settle(6);
    CHECK(world.World(truck.node).m[3][0] == stopped && truck.brakeInput == 1);
    // Last active MOUT1 step (PAL, kit wheel +0x8c, DefaultBrake +0xc). The timer remains
    // unchanged in single precision. Spin comes from the chassis velocity before the action.
    truck.ReleaseBrakes({});
    truck.brakeInput = 1;
    auto& motion = truck.vehicleBody->motion.front();
    motion.world.m[0][0] = -.49453628f;
    motion.world.m[0][1] = -.006256923f;
    motion.world.m[0][2] = .86913449f;
    motion.linear = {-4.863223e-5f, .0010199696f, 4.049507e-6f};
    truck.suspension[0].radius = .61364746f;
    truck.wheelSkid[0] = 0;
    truck.SuspensionStep(.02f);
    CHECK(!truck.wheelBlocked[0] && truck.blockTimer == 2.4e7f);
    CHECK(near(truck.wheelSpin[0], 3.452812e-5f, 1e-9f) && near(truck.brakeTorque[0], -.06501009f, 1e-5f));
    physics.MoveKeyframedBody(truck.physicsBody, world.World(truck.node), 0, false);
    physics.Reset();
}

static void testHelicopterDirtPerView() {
    namespace coop = fsw::coop;
    using effects::CCameraGFX;
    CAnimProp prop;
    ZeroWorld world;
    prop.world = &world;
    prop.node = world.NewObject();
    prop.helicopter = true;
    const scene::Mat4 camera = CCameraManager::Get()->CurrentMatrix();
    scene::Mat4 placement;
    const scene::Vec3 at = camera.Translation() + camera.Row(0) * 6.0f;  // 3 m half way, straight ahead
    placement.m[3][0] = at.x;
    placement.m[3][1] = at.y;
    placement.m[3][2] = at.z;
    world.SetLocal(prop.node, placement);
    auto& one = *CCameraGFX::Get();
    auto& two = *[] { coop::PlayerScope p(coop::Player::Two); return CCameraGFX::Get(); }();
    one.Reset();
    two.Reset();
    coop::mode = coop::Mode::Split;
    prop.ThrowDirt(4.0f);  // 2 units of dirt for each view
    coop::mode = coop::Mode::Solo;
    CHECK(!one.Stains().empty() && !two.Stains().empty());
    CHECK(prop.dirt[0] <= 0.0f && prop.dirt[1] <= 0.0f);
    const size_t twoBefore = two.Stains().size();
    const float secondBefore = prop.dirt[1];
    prop.ThrowDirt(4.0f);
    CHECK(two.Stains().size() == twoBefore && prop.dirt[1] == secondBefore);
    one.Reset();
    two.Reset();
}

// CFSWRaycastVehicle::SetupSounds 0x13e0e8 / UpdateSound 0x13e358 / StopSounds 0x13e180: the class's cues, a held
// source within 50 m of the camera with the drive loop, the speed parameter at 1 per second, stopped when hidden or far
static void testVehicleEngineSound() {
    auto* engine = CSoundEngine::Get();
    engine->Setup();
    ZeroWorld world;
    const scene::Mat4 camera = CCameraManager::Get()->CurrentMatrix();
    auto place = [&](CVehicle& v, float ahead) {
        v.world = &world;
        v.node = world.NewObject();
        scene::Mat4 m;
        const auto at = camera.Translation() + scene::Vec3{ahead, 0, 0};
        m.m[3][0] = at.x, m.m[3][1] = at.y, m.m[3][2] = at.z;
        world.SetLocal(v.node, m);
    };
    CVehicle humvee;
    place(humvee, 5);
    humvee.BindVehicleParts("Technical_Humvee");
    CHECK(humvee.AccelCue() == CalcLowerCRC("vehicles::hummer_accel") &&
          humvee.DrivesCue() == CalcLowerCRC("vehicles::hummer_drives"));
    humvee.UpdateSound({0, 0, 0}, .02f);  // standing: the loop runs (the idle engine), speed 0
    CHECK(humvee.EngineSource() && humvee.SpeedParameter() == 0.0f && engine->GetSourceLoad() == 1.0f / 80.0f);
    for (int i = 0; i < 10; ++i) humvee.UpdateSound({3, 0, 4}, .02f);  // 5 m/s: the parameter climbs to 0.5 at 1 / s
    CHECK(std::abs(humvee.SpeedParameter() - .2f) < 1e-4f);
    for (int i = 0; i < 30; ++i) humvee.UpdateSound({3, 0, 4}, .02f);
    CHECK(humvee.SpeedParameter() == .5f);
    world.NodeAt(humvee.node).flags |= 2;  // hidden
    humvee.UpdateSound({}, .02f);
    CHECK(!humvee.EngineSource());
    world.NodeAt(humvee.node).flags &= ~2u;
    scene::Mat4 far;
    far.m[3][0] = camera.m[3][0] + 51;
    world.SetLocal(humvee.node, far);
    humvee.UpdateSound({}, .02f);
    CHECK(!humvee.EngineSource());
    CVehicle truck, train, car;
    place(truck, 10);
    truck.BindVehicleParts("Truck_M923");
    CHECK(truck.AccelCue() == CalcLowerCRC("vehicles::truck_accel") &&
          (truck.DrivesCue() == CalcLowerCRC("vehicles::truck_drives") ||
           truck.DrivesCue() == CalcLowerCRC("vehicles::truck2_drives")));
    place(car, 10);
    car.BindVehicleParts("Car");  // not a raycast vehicle class: silent
    car.UpdateSound({}, .02f);
    CHECK(!car.DrivesCue() && !car.EngineSource());
    place(train, 10);
    train.BindVehicleParts("Train");
    CHECK(train.DrivesCue() == CalcLowerCRC("vehicles::train_rolls"));
    train.UpdateSound({1, 0, 0}, .02f);
    CHECK(train.EngineSource());
    for (int i = 0; i < 50; ++i) train.UpdateSound({}, .02f);  // a train standing a second: still on
    CHECK(train.EngineSource());
    train.UpdateSound({}, .02f);
    CHECK(!train.EngineSource());
    // A refused acceleration cue clears just +0x48. The drive loop
    // at +0x4c still passes UpdateSound's 64-bit test on later ticks.
    train.SetupSounds(0x070eb33b, train.DrivesCue(), "speed", false);
    train.UpdateSound({1, 0, 0}, .02f);
    CHECK(!train.AccelCue() && train.EngineSource());
    const float previous = train.SpeedParameter();
    train.UpdateSound({1, 0, 0}, .02f);
    CHECK(train.SpeedParameter() > previous);
    train.StopSounds();
    train.UpdateSound({1, 0, 0}, .02f);
    CHECK(train.EngineSource());
    CSoundEngine::Destroy();
}

static void testAnimProp() {
    CAnimProp prop;
    prop.SetupClips();
    prop.UpdateAnimation(0.5f);
    CHECK(!prop.slow && !prop.fast && prop.elapsed == 0);
    scene::AnimationSet clips;
    clips.bones.resize(2);
    clips.anims.resize(3);
    clips.anims[0].nameCrc = CalcStrCRC("default");
    clips.anims[1].nameCrc = CalcStrCRC("fast");
    prop.set = &clips;
    prop.SetupClips();
    CHECK(prop.slow == &clips.anims[0] && prop.fast == &clips.anims[1]);
    auto& slow = clips.anims[2];
    slow.nameCrc = CalcStrCRC("slow");
    slow.duration = 2;
    slow.tracks.resize(2);
    slow.tracks[1].pos = {0, 0, 0, 32767, 0, 0};
    prop.SetupClips();
    CHECK(prop.slow == &slow);
    prop.elapsed = 1.75f;
    prop.UpdateAnimation(0.75f);
    ZeroWorld world;
    prop.world = &world;
    prop.node = world.NewObject();
    prop.pauseOffscreen = true;
    world.NodeAt(prop.node).radius = 1;
    scene::Mat4 placement;
    placement.m[3][0] = -20;
    world.SetLocal(prop.node, placement);
    prop.UpdateAnimation(0.25f);
    CHECK(prop.elapsed == 2.5f);
    placement.m[3][0] = 20;
    world.SetLocal(prop.node, placement);
    world.NodeAt(prop.node).flags |= 2;
    prop.UpdateAnimation(0.25f);
    CHECK(prop.elapsed == 2.5f);
    world.NodeAt(prop.node).flags &= ~2u;
    CHECK(prop.elapsed == 2.5f && prop.pose.size() == 2 && std::fabs(prop.pose[1].pos.x - 0.25f) < 0.001f);
    prop.UpdateAnimation(0.25f);
    CHECK(prop.elapsed == 2.75f);

    using Motion = CAnimProp::Motion;
    CPropManager props;
    props.RegisterAnimation(prop);
    const auto origin = world.World(prop.node).Translation();
    props.InteractWithSoldier(origin);
    props.InteractWithGrenade(origin + scene::Vec3{0, 10, 0});
    CHECK(prop.motion == Motion::Slow);
    clips.anims[1].tracks.resize(2);
    clips.anims[1].tracks[1].pos = {32767, 0, 0};
    props.InteractWithGrenade(origin + scene::Vec3{0, 9.99f, 0});
    CHECK(prop.motion == Motion::Rising && prop.hold == 0.25f);
    prop.occluded = true;
    prop.UpdateAnimation(0.024f);
    CHECK(prop.blend == 0);
    prop.occluded = false;
    for (int i = 0; i < 10; ++i) prop.UpdateAnimation(0.024f);
    CHECK(prop.motion == Motion::Rising && prop.hold == 0.25f);
    prop.UpdateAnimation(0.024f);
    CHECK(prop.motion == Motion::Fast && prop.blend == 1);
    CHECK(std::fabs(prop.pose[1].pos.x - 1) < 0.001f);

    // PCSX2 brief2, forced interactions. Use the measured steps after
    // the ramp to check both the oscillation and the release tick.
    for (float dt : {0.024f, 0.024f, 0.024f, 0.023f, 0.024f, 0.024f, 0.025f, 0.024f, 0.025f, 0.024f})
        prop.UpdateAnimation(dt);
    CHECK(prop.motion == Motion::Fast && std::fabs(prop.blend - 1.120897f) < 0.00001f);
    prop.UpdateAnimation(0.024f);
    CHECK(prop.motion == Motion::Falling && std::fabs(prop.blend - 1.131739f) < 0.00001f);
    for (int i = 0; i < 12; ++i) prop.UpdateAnimation(0.024f);
    CHECK(prop.motion == Motion::Slow && prop.blend == 0);

    prop.shortProp = true;
    props.InteractWithSoldier(origin + scene::Vec3{0, 0.5f, 0});
    CHECK(prop.motion == Motion::Slow);
    props.InteractWithSoldier(origin + scene::Vec3{0, 0.49f, 0});
    CHECK(prop.motion == Motion::Rising && prop.hold == 2.5f);
    for (int i = 0; i < 12; ++i) prop.UpdateAnimation(0.024f);
    CHECK(prop.motion == Motion::Fast && prop.blend == 1 && prop.hold < 2.5f);
    props.InteractWithSoldier(origin);
    CHECK(prop.motion == Motion::Rising && prop.blend == 1 && prop.hold == 2.5f);
    prop.UpdateAnimation(0.024f);
    const float before = prop.elapsed;
    CPhysicsManager::SetTimeScale(0.1f);
    props.UpdateAnimations(2.5f);
    CPhysicsManager::SetTimeScale(1);
    CHECK(std::fabs(prop.elapsed - before - 0.25f) < 0.00001f);
    CHECK(prop.motion == Motion::Falling && prop.blend == 1);
    for (int i = 0; i < 10; ++i) prop.UpdateAnimation(0.024f);
    CHECK(prop.motion == Motion::Slow && prop.blend == 0);
    props.Reset();
    props.InteractWithGrenade(origin);
    CHECK(prop.motion == Motion::Slow);
    prop.fast = nullptr;
    prop.Interact(1);
    CHECK(prop.motion == Motion::Slow);

    // The flight track drives the exit locators even without a draw.
    prop.helicopter = true;
    prop.pauseOffscreen = false;
    prop.elapsed = 0;
    prop.bones = {world.NewObject()};
    world.Attach(prop.bones.front(), prop.node);
    slow.tracks[0].pos = {0, 0, 0, 32767, 0, 0};
    prop.UpdateAnimation(1);
    CHECK(std::fabs(world.World(prop.bones.front()).Translation().x - 20.5f) < 0.001f);
    prop.UpdateAnimation(2);
    CHECK(std::fabs(world.World(prop.bones.front()).Translation().x - 21) < 0.001f);

    // The falling engine inherits the first track before separation.
    CPlanecrash plane;
    plane.world = &world;
    plane.node = prop.node;
    plane.set = &clips;
    plane.slow = &slow;
    plane.bones = {world.NewObject()};
    world.Attach(plane.bones.front(), plane.node);
    const int engine = world.NewObject(CalcStrCRC("Falling_engine01"));
    world.Attach(engine, plane.bones.front());
    plane.UpdateAnimation(1);
    CHECK(near(world.World(engine).Translation().x, 20.5f, .001f));
    plane.UpdateAnimation(2);
    CHECK(near(world.World(engine).Translation().x, 21, .001f));
}

static void testGenericProps() {
    ZeroWorld world;
    CPropManager props;
    const char ini[] = "ignored=50\n[HEALTH]\nCrate   = 125\n";
    ZeroFile::AddMemFiles({{CalcStrCRC("health.ini"), reinterpret_cast<const uint8_t*>(ini), sizeof ini - 1}}, ini);
    props.LoadHealthModifiers();
    ZeroFile::DelMemFiles(ini);
    CHECK(props.GetHealthModifier(CalcStrCRC("crate")) == 125);
    CHECK(props.GetHealthModifier(CalcStrCRC("ignored")) == 100);
    CProp first, second;
    first.world = second.world = &world;
    first.node = world.NewObject(CalcStrCRC("Crate_inst"));
    second.node = world.NewObject(CalcStrCRC("Crate"));
    first.TakeHit(5);
    CHECK(first.health == -1 && first.GetHealth() == 1);
    first.health = 124;
    first.maxHealth = 125;
    first.TakeHit(3);
    CHECK(first.health == 121 && first.GetHealth() == 121.0f / 125);
    first.TakeHit(122);
    CHECK(first.health == 0);
    scene::Mat4 wreckPose;
    wreckPose.m[3][0] = 42;
    first.RestoreProp(wreckPose, true, 50);
    CHECK(first.health == 50 && (world.NodeAt(first.node).flags & 2));
    CHECK(world.World(first.node).Translation().x == 42);
    first.RestoreProp({}, false, 0);
    CHECK(first.health == 0 && !(world.NodeAt(first.node).flags & 2));
    props.AddGenericProp(first);
    props.AddGenericProp(second);
    CHECK(props.FindGenericProp(CalcStrCRC("crate")) == &first);
    CHECK(props.FindGenericProp(CalcStrCRC("crate_inst")) == &first);
    CHECK(props.FindGenericProp(CalcStrCRC("unknown")) == nullptr);
    props.Reset();
    CHECK(props.FindGenericProp(CalcStrCRC("crate")) == nullptr);

    auto* registry = CPropManager::Get();
    auto* objectives = CObjectiveManager::Get();
    objectives->Initialise();
    script::Lesson1 lesson;
    LevelProp marker;
    marker.nameCrc = CalcStrCRC("Flag");
    marker.matrix.m[3][0] = 3;
    registry->AddAnimProp(marker);
    lesson.AddTrainingObjective(0, "Flag", "Reached", nullptr, nullptr);
    CHECK(objectives->GetCount() == 1 && objectives->GetObjectivePosition(0).x == 0);
    lesson.AddTrainingObjective(1, "Missing", "Absent", nullptr, nullptr);
    CHECK(objectives->GetCount() == 1);
    objectives->Initialise();
    registry->Reset();
}

static void testTrainingProps() {
    ZeroWorld world;
    CProp target;
    target.world = &world;
    target.node = world.NewObject(CalcStrCRC("Target_inst"));
    scene::Mat4 placed;
    placed.m[3][0] = 3.0f;
    placed.m[3][1] = 1.25f;
    placed.m[3][2] = -4.0f;
    world.SetLocal(target.node, placed);

    auto& props = *CPropManager::Get();
    props.Reset();
    props.AddGenericProp(target);
    CTrainingManager training;
    training.AddTrainingProp("Target");
    CHECK(training.FindTrainingProp("Target_inst") == &target);
    training.AddTrainingProp("Absent");
    CHECK(training.FindTrainingProp("Absent_inst") == nullptr);
    CHECK(training.FindTrainingProp("Target") == nullptr);
    training.UpdateProps();
    training.AddTrainingProp("Target");
    training.UpdateProps();
    const scene::Vec3 hidden = world.World(target.node).Translation();
    CHECK(hidden.x == 3.0f && hidden.y == -8.75f && hidden.z == -4.0f);
    training.SetTrainingPropRaised("Target_inst", true);
    training.UpdateProps();
    training.SetTrainingPropRaised("Target_inst", true);
    CHECK(world.World(target.node).Translation().y == 1.25f);
    CHECK(world.World(target.node).m[1][2] < -0.66f);
    for (int step = 0; step < 20; ++step) training.UpdateProps();
    CHECK(world.World(target.node).m[1][1] > 0.999f);
    CHECK(std::fabs(world.World(target.node).m[1][2] - 0.01461f) < 0.0001f);
    const uint32_t key = CalcStrCRC("Target_inst");
    // A visual node without a physics descriptor cannot take an impulse.
    training.ApplyTrainingForce({3, 1.25f, -4}, 2, 10);
    for (int i = 0; i < 40; ++i) training.UpdateProps();
    CHECK(!training.TrainingPropDown(key));
    CHECK(world.World(target.node).Row(1).y > .999f);
    training.SetTrainingPropRaised("Target_inst", false);
    CHECK(!training.TrainingPropDown(key));
    CHECK(world.World(target.node).Translation().y == -8.75f);
    training.ClearTrainingProps();
    CHECK(world.World(target.node).Translation().y == 1.25f);
    CHECK(training.FindTrainingProp("Target_inst") == nullptr);
    props.Reset();
}

static void testWld() {
    std::vector<uint8_t> f;
    put32(f, 5);
    put32(f, 2);
    for (const char* n : {"Alpha", "B"}) f.insert(f.end(), n, n + std::strlen(n) + 1);
    put32(f, 0);
    const size_t headerSize = f.size();
    put32(f, FourCC("BLCK"));
    put32(f, 8);
    put32(f, 0x1234);
    float v = 2.5f;
    uint32_t u;
    std::memcpy(&u, &v, 4);
    put32(f, u);
    put32(f, FourCC("WRLD"));
    put32(f, 12);
    put32(f, 0), put32(f, 0xabcd), put32(f, 7);
    // LGHT (GameSimWorld::LoadAll): position, colour bytes b g r a, radius, animation, second colour b g r a
    put32(f, FourCC("LGHT"));
    put32(f, 0x1c);
    for (float x : {1.0f, 2.0f, 3.0f, 4.5f}) {
        std::memcpy(&u, &x, 4);
        put32(f, x == 4.5f ? 0x80ff3300u : u);
        if (x == 4.5f) std::memcpy(&u, &x, 4), put32(f, u);
    }
    put32(f, 2), put32(f, 0xff000033u);
    WldFile w;
    CHECK(ParseWld(f.data(), f.size(), &w));
    CHECK(w.version == 5 && w.names.size() == 2 && w.names[0] == "Alpha" && w.names[1] == "B");
    {
        LevelData ld;
        DecodeLevel(w, &ld);
        CHECK(ld.lights.size() == 1 && ld.entries.back().kind == LevelEntry::Light && ld.lights[0].pos.z == 3.0f &&
              near(ld.lights[0].colour[0], 1.0f, 1e-6f) && near(ld.lights[0].colour[1], 0.2f, 1e-6f) &&
              ld.lights[0].colour[2] == 0.0f && near(ld.lights[0].colour[3], 128.0f / 255.0f, 1e-6f) &&
              ld.lights[0].radius == 4.5f && ld.lights[0].anim == 2 && near(ld.lights[0].colour2[2], 0.2f, 1e-6f) &&
              ld.lights[0].colour2[3] == 1.0f);
    }
    CHECK(w.records.size() == 3 && w.records[0].tag == FourCC("BLCK") && w.records[0].U32(0) == 0x1234 &&
          w.records[0].F32(4) == 2.5f && w.records[1].U32(4) == 0xabcd && w.records[1].U32(12) == 0);
    // FourCC: first character in the top byte, as LoadAll compares the little-endian word (0x50524f50 = "PROP")
    CHECK(FourCC("PROP") == 0x50524f50u && FourCC("SLDR") == 0x534c4452u);
    {
        WldFile soldiers;
        uint8_t record[0x98] = {};
        const float modifiers[] = {-0.5f, 0.75f, 25, -0.25f, -0.5f, -25, 0.5f};
        std::memcpy(record + 0x7c, modifiers, sizeof modifiers);
        soldiers.records.push_back({FourCC("SLDR"), record, sizeof record});
        soldiers.records.push_back({FourCC("SLDR"), record, 0x80});
        LevelData level;
        DecodeLevel(soldiers, &level);
        CHECK(level.soldiers.size() == 2);
        if (level.soldiers.size() == 2) {
            CHECK(level.soldiers[0].attackScoreModifier == -0.5f);
            const auto& m = level.soldiers[0].coverModifiers;
            CHECK(m.underFire.duckTime == 0.75f && m.underFire.duckChance == 25 && m.underFire.attackWindow == -0.25f);
            CHECK(m.engaged.duckTime == -0.5f && m.engaged.duckChance == -25 && m.engaged.attackWindow == 0.5f);
            CHECK(level.soldiers[1].coverModifiers.underFire.duckTime == 0);
        }
    }
    // DecodeLevel: the neutral entries in file order
    LevelData d;
    DecodeLevel(w, &d);
    CHECK(d.names.size() == 2 && d.entries.size() == 3 && d.entries[0].kind == LevelEntry::Block &&
          d.entries[1].kind == LevelEntry::World && d.blocks.size() == 1 && d.blocks[0].nameCrc == 0x1234 &&
          d.blocks[0].value == 2.5f && d.worlds.size() == 1 && d.worlds[0].meshCrc == 0xabcd &&
          d.worlds[0].scriptCrc == 7);
    for (size_t missing = 1; missing <= 4; ++missing)
        CHECK(!ParseWld(f.data(), headerSize - missing, &w) && !w.error.empty());
    CHECK(ParseWld(f.data(), headerSize, &w) && w.records.empty());
    for (size_t partial = 1; partial < 8; ++partial)
        CHECK(!ParseWld(f.data(), headerSize + partial, &w) && !w.error.empty());
    f.pop_back();  // a record running past the end
    CHECK(!ParseWld(f.data(), f.size(), &w) && !w.error.empty());

    // FLAG may be the only user of a surface. Keep record order and
    // clear the previous level's scene state even on incomplete input.
    {
        WldFile records;
        std::vector<uint8_t> cloth(0x40);
        put32(cloth, 2);
        put32(cloth, 0x23456789);
        std::vector<uint8_t> colour;
        put32(colour, 0xff433d32);
        records.records = {{FourCC("FLAG"), cloth.data(), cloth.size()},
                           {FourCC("OCCC"), colour.data(), colour.size()},
                           {FourCC("SWPN"), cloth.data(), cloth.size()}};
        DecodeLevel(records, &d);
        CHECK(d.entries.size() == 3 && d.entries[0].kind == LevelEntry::Flag &&
              d.entries[1].kind == LevelEntry::OcclusionColour && d.entries[2].kind == LevelEntry::Other);
        CHECK(d.flags.size() == 1 && d.flags[0].columns == 8 && d.flags[0].rows == 2 &&
              !d.flags[0].banner && d.flags[0].texture == 0x23456789);
        CHECK(d.occlusionColour == 0xff433d32 && d.stationaryWeapons.empty());
        --records.records[0].size;
        --records.records[1].size;
        DecodeLevel(records, &d);
        CHECK(d.flags.empty() && d.occlusionColour == 0xff000000);
    }

    w.names = {"OCC_Wall", "oCc_Fence", "OCC", "Occasional"};
    std::vector<std::vector<uint8_t>> boxes;
    w.records.clear();
    for (const auto& name : w.names) {
        auto& bytes = boxes.emplace_back(0x40);
        const float top = 8;
        std::memcpy(bytes.data() + 0x34, &top, sizeof top);
        put32(bytes, CalcLowerCRC(name.c_str()));
        put32(bytes, 0);
        put32(bytes, 0x40400000);  // 3
        put32(bytes, 0);
        put32(bytes, 0);
        w.records.push_back({FourCC("BTRG"), bytes.data(), bytes.size()});
    }
    --w.records.front().size;
    DecodeLevel(w, &d);
    CHECK(d.occluders.size() == 1 && d.triggerBoxes.size() == 2 && d.entries.front().kind == LevelEntry::Other);
    ++w.records.front().size;
    DecodeLevel(w, &d);
    CHECK(d.occluders.size() == 2 && d.triggerBoxes.size() == 2);
    if (d.occluders.size() == 2) {
        const auto& wall = d.occluders.front();
        CHECK(wall.transform.Translation().y == 4 && wall.halfExtent.y == 4 &&
              wall.halfExtent.x == 3 && wall.radius == 5);
    }
    CHECK(d.entries[0].kind == LevelEntry::Other && d.entries[2].kind == LevelEntry::TriggerBox);
    std::vector<uint8_t> animated(0x40);
    animated[0x32] = 0x80;
    animated[0x33] = 0x3f;  // root x = 1
    put32(animated, CalcStrCRC("animprop"));
    put32(animated, CalcStrCRC("Tree_inst"));
    put32(animated, CalcStrCRC("TreeMesh"));
    animated.resize(0x60);
    animated[0x54] = 1;
    w.records = {{FourCC("APRP"), animated.data(), animated.size()},
                 {FourCC("APRP"), animated.data(), animated.size() - 1}};
    DecodeLevel(w, &d);
    CHECK(d.occluders.empty());
    CHECK(d.animatedProps.size() == 1 && d.recon.empty());
    CHECK(d.entries.front().kind == LevelEntry::AnimatedProp && d.entries.front().index == 0 &&
          d.entries.back().kind == LevelEntry::Other);
    if (!d.animatedProps.empty()) {
        CPropManager manager;
        auto tree = d.animatedProps.front();
        CHECK(tree.hasActor);
        manager.AddAnimProp(tree);
        tree.matrix.m[3][0] = 2;
        manager.AddAnimProp(tree);
        const auto* first = manager.FindAnimProp(CalcStrCRC("Tree_inst"));
        CHECK(first && first->meshCrc == CalcStrCRC("TreeMesh") && first->matrix.Translation().x == 1);
        CHECK(!manager.FindAnimProp(CalcStrCRC("Tree")));
        manager.Reset();
        CHECK(!manager.FindAnimProp(tree.nameCrc));
    }

    animated.resize(0x40);
    put32(animated, CalcStrCRC("helicopter"));
    put32(animated, CalcStrCRC("Aircraft"));
    put32(animated, CalcStrCRC("AircraftMesh"));
    animated.resize(0x60);
    w.records = {{FourCC("APRP"), animated.data(), animated.size()}};
    DecodeLevel(w, &d);
    CHECK(d.animatedProps.size() == 1 && d.animatedProps.front().helicopter);
    auto plane = animated;
    const uint32_t planeClass = CalcStrCRC("planecrash");
    std::memcpy(plane.data() + 0x40, &planeClass, 4);
    w.records = {{FourCC("APRP"), plane.data(), plane.size()}};
    DecodeLevel(w, &d);
    CHECK(d.animatedProps.size() == 1 && d.animatedProps.front().planeCrash &&
          !d.animatedProps.front().helicopter && d.animatedProps.front().nameCrc == CalcStrCRC("Aircraft"));
    auto scout = animated;
    scout.resize(0x40);
    put32(scout, CalcStrCRC("reconchopper"));
    put32(scout, CalcStrCRC("ScriptedFlight"));
    put32(scout, CalcStrCRC("ScoutMesh"));
    scout.resize(0x60);
    w.records = {{FourCC("APRP"), scout.data(), scout.size()}};
    DecodeLevel(w, &d);
    CHECK(d.recon.size() == 1 && d.recon.front().nameCrc == CalcStrCRC("ScriptedFlight"));

    std::vector<uint8_t> prop(0x5c);
    prop[0x5b] = 1;
    w.records = {{FourCC("PROP"), prop.data(), prop.size()},
                 {FourCC("PROP"), prop.data(), prop.size() - 1},
                 {FourCC("VHCL"), prop.data(), prop.size()}};
    DecodeLevel(w, &d);
    CHECK(d.props.size() == 2 && d.props.front().hasActor && !d.props.back().hasActor);
    CHECK(d.vehicles.size() == 1 && d.vehicles.front().prop.hasActor);

    std::vector<uint8_t> effect(0x54);
    effect[0x40] = 17;
    effect[0x44] = 2;
    effect[0x50] = 5;
    w.records = {{FourCC("PRTC"), effect.data(), effect.size()},
                 {FourCC("PRTC"), effect.data(), effect.size() - 1}};
    DecodeLevel(w, &d);
    CHECK(d.animatedProps.empty());
    CHECK(d.particles.size() == 1 && d.particles[0].descriptor == 17 && d.particles[0].collisions == 2 &&
          d.particles[0].windType == 5);
    CHECK(d.entries.size() == 2 && d.entries[0].kind == LevelEntry::Particle && d.entries[1].kind == LevelEntry::Other);

    const char jump[] = "[CTeleportDescriptor] name = Jump active = 1 Unit = Extra PointName = Door "
                        "Script = Wait UseTrigger = 1 trigger = Begin 0 /end";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(jump), sizeof jump}};
    DecodeLevel(w, &d);
    CHECK(d.actorMoves.size() == 1 && d.actorMoves.front().teleport &&
          d.actorMoves.front().locator == CalcStrCRC("Door") && d.actorMoves.front().finishedScript == CalcStrCRC("Wait") &&
          d.actorMoves.front().triggers.size() == 1);
    const char run[] = "[CMoveAndFireDescriptor]\0name = Entrance\0active = 0\0Unit = \"Extra\"\0"
                       "Target = TF_SOLDIERS\0Reaction = 1\0RScript = React\0"
                       "Locator = StageLeft\0FinishedScript = Wait\0Invincible = 1\0RunType = MOVE_RUN\0/end";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(run), sizeof run}};
    DecodeLevel(w, &d);
    CHECK(d.actorMoves.size() == 1 && d.actorMoves[0].name == CalcStrCRC("Entrance") &&
          d.actorMoves[0].unit == CalcStrCRC("Extra") && d.actorMoves[0].locator == CalcStrCRC("StageLeft") &&
          d.actorMoves[0].finishedScript == CalcStrCRC("Wait") && d.actorMoves[0].invincible);
    CHECK(d.actorMoves[0].reactionScript == CalcStrCRC("React") && d.actorMoves[0].target == CalcStrCRC("TF_SOLDIERS"));
    CHECK(d.actorMoves[0].posture == MOVE_RUN);
    for (const auto& [type, clip, distance] : {
             std::tuple{"FAST_N-GAGE_LEFT", "sld_runCoverFire_fast_W", 3.12725f},
             std::tuple{"FAST_N-GAGE_RIGHT", "sld_runCoverFire_fast_E", 3.12725f},
             std::tuple{"SLOW_N-GAGE_LEFT", "sld_runCoverFire_slow_W", 1.55395f},
             std::tuple{"SLOW_N-GAGE_RIGHT", "sld_runCoverFire_slow_E", 1.50997f}}) {
        const auto record = std::string("[CMoveAndFireDescriptor] name = Cross active = 1 Unit = Extra Locator = Door "
                                        "UseTrigger = 1 trigger = Begin 0 RunType = ") + type + " /end";
        w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(record.data()), record.size()}};
        DecodeLevel(w, &d);
        CHECK(d.actorMoves.size() == 1 && d.actorMoves[0].coverFireClip == clip &&
              near(d.actorMoves[0].coverFireStride, distance, .00001f));
    }
    const char flank[] = "[CMoveAndFireDescriptor] name = Flank active = 1 Unit = Extra Locator = StageRight "
                        "Invincible = 0 RunType = MOVE_RSH_SIGHT UseTrigger = 1 trigger = Enter 0 /end";
    const char low[] = "[CMoveAlongPathDescriptor] name = Return active = 0 Unit = Extra Path = Route RunType = MOVE_RSH /end";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(flank), sizeof flank},
                 {FourCC("BEHV"), reinterpret_cast<const uint8_t*>(low), sizeof low}};
    DecodeLevel(w, &d);
    CHECK(d.actorMoves.size() == 2 && d.actorMoves[0].posture == MOVE_RSH && !d.actorMoves[0].invincible &&
          d.actorMoves[0].triggers.size() == 1 && d.actorMoves[1].posture == MOVE_RSH_LOW);
    const char patrol[] = "[CMoveAlongPathDescriptor] name = Patrol active = 1 Unit = Extra Path = Route "
                          "TimeDelay = 2 Loop = 1 IsAnimated = 1 RunType = MOVE_WLK Reaction = 1 NewScript = Alert "
                          "UseTrigger = 1 trigger = Begin 0 FinishedScript = Stand Hard = 0 /end";
    const char post[] = "[CFixedWeaponDescriptor] name = Post active = 1 Unit = Sentry Target = TF_SOLDIERS "
                        "Suppress = 1 UseTrigger = 1 trigger = Begin 0 trigger = Alternate 4 /end";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(patrol), sizeof patrol},
                 {FourCC("BEHV"), reinterpret_cast<const uint8_t*>(post), sizeof post}};
    DecodeLevel(w, &d);
    CHECK(d.actorMoves.size() == 2 && d.actorMoves[0].patrolPath == CalcStrCRC("Route") &&
          d.actorMoves[0].animatedStop && d.actorMoves[0].loop && d.actorMoves[0].waypointDelay == 2 && !d.actorMoves[0].hard &&
          d.actorMoves[0].reactionScript == CalcStrCRC("Alert") && d.actorMoves[0].finishedScript == CalcStrCRC("Stand") &&
          d.actorMoves[1].triggers.size() == 2 && d.actorMoves[1].fireMode == CalcStrCRC("Suppress"));
    const char rush[] = "[CMoveAndFireDescriptor] name = Rush active = 1 Unit = Extra Locator = Door "
                        "RunType = MOVE_RSH Easy = 0 UseTrigger = 1 trigger = Begin 0 /end";
    const char sightRush[] = "[CMoveAlongPathDescriptor] name = Sight active = 1 Unit = Guest Path = Route "
                         "RunType = MOVE_RSH_SIGHT UseTrigger = 1 trigger = Begin 0 /end";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(rush), sizeof rush},
                 {FourCC("BEHV"), reinterpret_cast<const uint8_t*>(sightRush), sizeof sightRush}};
    DecodeLevel(w, &d);
    CHECK(d.actorMoves.size() == 2 && d.actorMoves[0].posture == MOVE_RSH_LOW && !d.actorMoves[0].easy &&
          d.actorMoves[1].posture == MOVE_RSH && d.actorMoves[1].patrolPath == CalcStrCRC("Route"));
    const char walk[] = "[CMoveAndFireDescriptor] name = Walk active = 1 Unit = Extra Locator = Door "
                        "UseTrigger = 1 trigger = Outside 0 RunType = MOVE_WLK FinishedScript = Wait /end";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(walk), sizeof walk}};
    DecodeLevel(w, &d);
    CHECK(d.actorMoves.size() == 1 && d.actorMoves[0].posture == MOVE_WLK &&
          d.actorMoves[0].triggers.size() == 1 && d.actorMoves[0].finishedScript == CalcStrCRC("Wait"));
    const char point[] = R"([CMovetoPointDescriptor] name = Enter active = 1 Unit = "Guest" )"
                         R"(StayActiveOnDestination = 1 Script = "<None>" PrefixAnimation = "none" )"
                         R"(Animation = "none" PointName = "Mark" UseTrigger = 1 trigger = Begin 0 /end)";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(point), sizeof point}};
    DecodeLevel(w, &d);
    CHECK(d.actorMoves.size() == 1 && d.actorMoves[0].moveToPoint && d.actorMoves[0].stayActive &&
          d.actorMoves[0].locator == CalcStrCRC("Mark") && !d.actorMoves[0].finishedScript &&
          d.actorMoves[0].triggers.size() == 1 && d.actorMoves[0].triggers.front().name == CalcStrCRC("Begin"));
    const char flight[] = R"([CActivateExplosionDescriptor] name = Flight active = 1 StartPosition = Start )"
                          R"(Position = End Type = RPGGRENADE UseTriggerList = 1 trigger = Called 0 )"
                          R"(NumExplosions = 1.000000 Reactivate = 0 Randomize = 0 /end)";
    const char wreck[] = R"([CVehicleBlowUpDescriptor] name = Replace active = 1 Unit = Car ParticleName = Smoke )"
                         R"(ExplosionSound = none MeshName = Burnt UseTrigger = 1 trigger = Hit 0 /end)";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(flight), sizeof flight},
                 {FourCC("BEHV"), reinterpret_cast<const uint8_t*>(wreck), sizeof wreck}};
    DecodeLevel(w, &d);
    CHECK(d.scriptedFlights.size() == 1 && d.scriptedFlights[0].start == CalcStrCRC("Start") &&
          d.scriptedFlights[0].end == CalcStrCRC("End") && d.scriptedFlights[0].triggers.size() == 1 &&
          d.scriptedFlights[0].triggers.front().name == CalcStrCRC("Called"));
    CHECK(d.vehicleDestructions.size() == 1 && d.vehicleDestructions[0].unit == CalcStrCRC("Car") &&
          d.vehicleDestructions[0].wreck == CalcStrCRC("Burnt") && !d.vehicleDestructions[0].sound &&
          d.vehicleDestructions[0].particles == CalcStrCRC("Smoke") && d.vehicleDestructions[0].triggers.size() == 1);
    const char animate[] = R"([CActivateAnimPropDescriptor] name = Fly active = 1 trigger = Start 0 )"
                           R"(HiddenFromStart = 1 AnimProp = "Heli" /end)";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(animate), sizeof animate}};
    DecodeLevel(w, &d);
    CHECK(d.animationActivations.size() == 1 && d.animationActivations.front().prop == CalcStrCRC("Heli") &&
          d.animationActivations.front().hidden && d.animationActivations.front().triggers.front().name == CalcStrCRC("Start"));
    const char gate[] = R"([CActivatePhysicsDescriptor] name = Open active = 1 trigger = Ready 0 )"
                        R"(trigger = Override 4 PropName = "Gate" Doors = 1 Force = 35.000000 /end)";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(gate), sizeof gate}};
    DecodeLevel(w, &d);
    CHECK(d.physicsActivations.size() == 1 && d.physicsActivations.front().prop == CalcStrCRC("Gate") &&
          d.physicsActivations.front().doors && d.physicsActivations.front().force == 35 &&
          d.physicsActivations.front().triggers.size() == 2);
    const char series[] = R"([CActivateExplosionDescriptor] name = Series active = 1 StartPosition = "<None>" )"
                          R"(Position = Path Type = MORTARSHELL UseTriggerList = 0 trigger = Ignored 0 )"
                          R"(NumExplosions = 5.000000 TimeBetweenExplosions = 1.500000 Randomize = 1 Invisible = 1 /end)";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(series), sizeof series}};
    DecodeLevel(w, &d);
    CHECK(d.scriptedFlights.size() == 1 && !d.scriptedFlights[0].start && d.scriptedFlights[0].triggers.empty() &&
          d.scriptedFlights[0].end == CalcStrCRC("Path") && d.scriptedFlights[0].type == CalcStrCRC("MORTARSHELL") &&
          d.scriptedFlights[0].count == 5 && d.scriptedFlights[0].interval == 1.5f &&
          d.scriptedFlights[0].randomized && d.scriptedFlights[0].invisible);
    const char swap[] = R"([CVehicleChangeDescriptor] name = Switch active = 1 Unit = Car NewScript = Stop )"
                        R"(ChangeDelay = 1.25 trigger = Finish 0 /end)";
    const char dormant[] = R"([CVehicleBlowUpDescriptor] name = Stop active = 0 Unit = Car UseTrigger = 0 /end)";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(swap), sizeof swap},
                 {FourCC("BEHV"), reinterpret_cast<const uint8_t*>(dormant), sizeof dormant}};
    DecodeLevel(w, &d);
    CHECK(d.vehicleChanges.size() == 1 && d.vehicleChanges[0].target == CalcStrCRC("Stop") &&
          d.vehicleChanges[0].delay == 1.25f && d.vehicleChanges[0].triggers.size() == 1 &&
          d.vehicleChanges[0].triggers.front().name == CalcStrCRC("Finish"));
    CHECK(d.vehicleDestructions.size() == 1 && !d.vehicleDestructions.front().enabled);
    const char fixed[] = R"([CStaticDescriptor] name = Wait active = 1 Unit = "Extra" Invincible = 1 )"
                         R"(Target = Leader TargetLock = 1 HoldFire = 1 Delay = 2.5 FireMode = "PointFire" /end)";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(fixed), sizeof fixed}};
    DecodeLevel(w, &d);
    CHECK(d.actorMoves.size() == 1 && d.actorMoves[0].name == CalcStrCRC("Wait") &&
          d.actorMoves[0].unit == CalcStrCRC("Extra") && !d.actorMoves[0].locator && d.actorMoves[0].invincible);
    CHECK(d.actorMoves[0].staticDelay == 2.5f && d.actorMoves[0].holdFire);
    CHECK(d.actorMoves[0].startStatic && d.actorMoves[0].targetLock && d.actorMoves[0].target == CalcStrCRC("Leader") &&
          d.actorMoves[0].fireMode == CalcStrCRC("PointFire"));
    const char gated[] = "[CStaticDescriptor] name = Stand active = 1 Unit = Extra UseTrigger = 1 "
                         "trigger = First 0 trigger = Second 4 /end";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(gated), sizeof gated}};
    DecodeLevel(w, &d);
    CHECK(d.actorMoves.size() == 1 && !d.actorMoves.front().startStatic &&
          d.actorMoves.front().triggers.size() == 2 && d.actorMoves.front().triggers[1].flags == 4);
    const char change[] = "[CChangeDescriptor] name = Pause active = 1 Unit = Extra NewScript = Leave "
                          "ChangeDelay = 5 trigger = Down 0 /end";
    const char tagged[] = "[CMoveAndFireDescriptor] name = Leave Unit = Extra Locator = Exit "
                          "RunType = MOVE_WLK_TAGGED FinishedScript = Hide /end";
    const char hide[] = "[CDeactivateDescriptor] name = Hide Unit = Extra /end";
    uint32_t down[] = {0xef54f336, CalcStrCRC("Down"), CalcStrCRC("Extra")};
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(change), sizeof change},
                 {FourCC("BEHV"), reinterpret_cast<const uint8_t*>(tagged), sizeof tagged},
                 {FourCC("BEHV"), reinterpret_cast<const uint8_t*>(hide), sizeof hide},
                 {FourCC("TRIG"), reinterpret_cast<const uint8_t*>(down), sizeof down}};
    DecodeLevel(w, &d);
    CHECK(d.actorMoves.size() == 3 && d.actorMoves[0].downDelay == 5 &&
          d.actorMoves[0].finishedScript == d.actorMoves[1].name && d.actorMoves[1].posture == MOVE_WLK_TAGGED &&
          d.actorMoves[1].finishedScript == d.actorMoves[2].name && d.actorMoves[2].deactivate);
    down[2] = CalcStrCRC("Other");
    DecodeLevel(w, &d);
    CHECK(d.actorMoves.size() == 3 && d.actorMoves.front().downDelay < 0 &&
          d.actorMoves.front().triggers.front().downTarget == down[2] && d.actorMoves[1].posture == MOVE_WLK_TAGGED);
    const char gatedHide[] = "[CDeactivateDescriptor] name = Hide Unit = Extra active = 1 UseTrigger = 1 "
                             "trigger = Down 0 trigger = Second 3 /end";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(gatedHide), sizeof gatedHide},
                 {FourCC("TRIG"), reinterpret_cast<const uint8_t*>(down), sizeof down}};
    DecodeLevel(w, &d);
    CHECK(d.actorMoves.size() == 1 && d.actorMoves.front().deactivate &&
          d.actorMoves.front().triggers.size() == 2 && d.actorMoves.front().triggers[0].downTarget == down[2] &&
          d.actorMoves.front().triggers[1].flags == 3);
    // A delayed change can also name a box and an inactive body script.
    const char patient[] = "[CDeadBehaviorDescriptor] name = Leave active = 0 Unit = Extra /end";
    uint32_t area[21]{};
    area[16] = CalcStrCRC("Down");
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(change), sizeof change},
                 {FourCC("BEHV"), reinterpret_cast<const uint8_t*>(patient), sizeof patient},
                 {FourCC("BTRG"), reinterpret_cast<const uint8_t*>(area), sizeof area}};
    DecodeLevel(w, &d);
    CHECK(d.actorMoves.size() == 2 && d.actorMoves.front().activationTrigger == area[16] &&
          d.actorMoves.front().changeDelay == 5 && d.actorMoves.back().scriptedDown);
    const char cinema[] = R"([CActivateCinematicDescriptor] name = Scene active = 1 UseTriggerList = 1 )"
                          R"(trigger = Occupied 1 bCursorBox = 1 CursorBox = "Entry" bUseTriggerGuy = 1 )"
                          R"(TriggerGuy = "Entry" cinematicCRC = "Greeting" tEndTrigger = "Done" bCinematicMode = 1 /end)";
    const char missingCinema[] = R"([CActivateCinematicDescriptor] active = 1 bCursorBox = 1 CursorBox = "<None>" /end)";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(cinema), sizeof cinema},
                 {FourCC("BEHV"), reinterpret_cast<const uint8_t*>(missingCinema), sizeof missingCinema}};
    DecodeLevel(w, &d);
    CHECK(d.triggeredCinemas.size() == 1);
    if (d.triggeredCinemas.size() == 1) {
        const auto& scene = d.triggeredCinemas.front();
        CHECK(scene.box == CalcStrCRC("Entry") && scene.cinematic == CalcStrCRC("Greeting") && scene.mode);
        CHECK(scene.end == CalcStrCRC("Done") && scene.triggers.size() == 1 && scene.triggers.front().flags == 1);
    }
    const char incidental[] = R"([CActivateCinematicDescriptor] name = Aside active = 1 UseTriggerList = 0 )"
                              R"(crcRootSoldier = Team0 cinematicCRC = Greeting /end)";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(incidental), sizeof incidental}};
    DecodeLevel(w, &d);
    CHECK(d.triggeredCinemas.size() == 1);
    if (!d.triggeredCinemas.empty()) {
        const auto& scene = d.triggeredCinemas.front();
        CHECK(!scene.cursor && !scene.end && !scene.pause && scene.root == CalcStrID("Team0"));
        CHECK(scene.triggers.empty() && scene.cinematic == CalcStrCRC("Greeting"));
    }
    const char closing[] = R"([CActivateCinematicDescriptor] name = Outro active = 1 UseTriggerList = 1 )"
                           R"(trigger = Down 0 bCursorBox = 0 CursorBox = "<None>" bUseTriggerGuy = 1 )"
                           R"(bBravoCinematic = 1 crcBravoCinematic = "Alternate" )"
                           R"(TriggerGuy = "Entry" cinematicCRC = "Exit" PauseTrigger = "Paused" /end)";
    const char win[] = "[CWinBehaviorDescriptor] name = End active = 1 trigger = Paused 0 NextLevel = Next /end";
    const char invalid[] = "[CWinBehaviorDescriptor] active = 1 NextLevel = Next /end";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(closing), sizeof closing},
                 {FourCC("BEHV"), reinterpret_cast<const uint8_t*>(win), sizeof win},
                 {FourCC("BEHV"), reinterpret_cast<const uint8_t*>(invalid), sizeof invalid},
                 {FourCC("TRIG"), reinterpret_cast<const uint8_t*>(down), sizeof down}};
    DecodeLevel(w, &d);
    CHECK(d.wins.size() == 1 && d.wins.front().nextLevel == CalcStrCRC("Next"));
    CHECK(d.triggeredCinemas.size() == 1 && !d.triggeredCinemas.front().cursor);
    if (!d.triggeredCinemas.empty() && !d.wins.empty()) {
        const auto& scene = d.triggeredCinemas.front();
        CHECK(scene.bravoCinematic == CalcStrCRC("Alternate"));
        CHECK(scene.box == CalcStrCRC("Entry") && scene.pause == CalcStrCRC("Paused"));
        CHECK(scene.triggers.size() == 1 && scene.triggers.front().downTarget == down[2]);
        CHECK(d.wins.front().triggers.size() == 1 && d.wins.front().triggers.front().name == scene.pause);
    }
    const char arrival[] = R"([CActivateCinematicDescriptor] name = Arrival active = 1 UseTriggerList = 1 )"
                           R"(trigger = Briefed 0 trigger = Entry 2 bCursorBox = 0 bUseTriggerGuy = 1 )"
                           R"(TriggerGuy = "Entry" cinematicCRC = "Meet" tEndTrigger = "<None>" PauseTrigger = "<None>" /end)";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(arrival), sizeof arrival}};
    DecodeLevel(w, &d);
    CHECK(d.triggeredCinemas.size() == 1 && d.triggeredCinemas.front().box == CalcStrCRC("Entry") &&
          d.triggeredCinemas.front().triggers.size() == 2 && !d.triggeredCinemas.front().cursor);
    const char shell[] = R"([CWinBehaviorDescriptor] active = 1 trigger = Paused 0 NextLevel = "none" /end)";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(shell), sizeof shell}};
    DecodeLevel(w, &d);
    CHECK(d.wins.size() == 1 && d.wins.front().nextLevel == CalcStrCRC("none"));
    const char fail[] = R"([CLoseBehaviorDescriptor] active = 1 trigger = Down 0 UseCinematic = 1 )"
                        R"(Cinematic = "Lost" Delay = 5.000000 PlayImmediately = 1 /end)";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(fail), sizeof fail},
                 {FourCC("TRIG"), reinterpret_cast<const uint8_t*>(down), sizeof down}};
    DecodeLevel(w, &d);
    CHECK(d.losses.size() == 1 && d.losses.front().cinematic == CalcStrCRC("Lost") &&
          d.losses.front().delay == 5 && d.losses.front().triggers.size() == 1 &&
          d.losses.front().triggers.front().downTarget == down[2] && d.losses.front().immediate);
    const char passive[] = R"([CLoseBehaviorDescriptor] active = 1 trigger = Down 0 UseCinematic = 1 )"
                           R"(Cinematic = "Later" Delay = 2 PlayImmediately = 0 /end)";
    w.records[0] = {FourCC("BEHV"), reinterpret_cast<const uint8_t*>(passive), sizeof passive};
    DecodeLevel(w, &d);
    CHECK(d.losses.size() == 1 && !d.losses.front().immediate && d.losses.front().cinematic == CalcStrCRC("Later"));
    const char strike[] = "[CActivateStrikeCursorDescriptor] active = 1 UseTriggerList = 1 "
                          "trigger = Ready 0 TargetZoneTrigger = Zone ManualTrigger = Called /end";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(strike), sizeof strike}};
    DecodeLevel(w, &d);
    CHECK(d.strikeCursors.size() == 1);
    if (!d.strikeCursors.empty()) {
        const auto& cursor = d.strikeCursors.front();
        CHECK(cursor.area == CalcStrCRC("Zone") && cursor.target == CalcStrCRC("Called"));
        CHECK(cursor.triggers.size() == 1 && cursor.triggers.front().name == CalcStrCRC("Ready"));
    }
    const char aid[] = R"([CActivateCasevacDescriptor] active = 1 CasevacTrigger = "Station" Medic = "Medic2" )"
                       R"(UseTriggerList = 1 trigger = Ready 0 UnregisterTrigger = "Closed" AutoHeal = 1 /end)";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(aid), sizeof aid}};
    DecodeLevel(w, &d);
    CHECK(d.stations.size() == 1);
    if (!d.stations.empty()) {
        const auto& s = d.stations.front();
        CHECK(s.box == CalcStrCRC("Station") && s.medic == CalcStrID("Medic2") && s.autoHeal);
        CHECK(s.disable.name == CalcStrCRC("Closed") && s.triggers.size() == 1 &&
              s.triggers.front().name == CalcStrCRC("Ready"));
    }
    const char report[] = R"([CActivateSaveDescriptor] name = Report active = 1 UseTriggerList = 1 )"
                          R"(SaveTrigger = "Circle" trigger = Clear 0 trigger = Gone 3 )"
                          R"(UnregisterTrigger = "Gone" Name = "Echo" Easy = 1 Hard = 0 Cheat = 0 /end)";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(report), sizeof report}};
    DecodeLevel(w, &d);
    CHECK(d.strikeCursors.empty());
    CHECK(d.savePoints.size() == 1);
    if (!d.savePoints.empty()) {
        const auto& point = d.savePoints.front();
        CHECK(point.box == CalcStrCRC("Circle") && point.disable.name == CalcStrCRC("Gone"));
        CHECK(point.easy && !point.hard && point.label == "Echo");
        CHECK(point.triggers.size() == 2 && point.triggers.back().flags == 3);
    }
    const char downOnEntry[] = "[CDeadBehaviorDescriptor] name = Patient active = 1 Unit = Extra "
                               "UseTrigger = 1 trigger = Area 0 trigger = OtherArea 4 ThrowDude = 0 /end";
    const char setter[] = "[CPermanentTriggerDescriptor] name = Signal active = 1 ManualTrigger = Clear "
                          "UseTriggerList = 1 trigger = Area 0 TimeDelay = 0 Update = 0 Set = 1 /end";
    const char direct[] = "[CActivateCinematicDescriptor] name = Greet active = 1 UseTriggerList = 1 "
                          "trigger = Clear 0 crcRootSoldier = Team0 fTimeDelay = 3 cinematicCRC = Report "
                          "bUseTriggerGuy = 0 tEndTrigger = Done TimedReactivate = 1 ReactivateTime = 15 KillTrigger = Stop /end";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(downOnEntry), sizeof downOnEntry},
                 {FourCC("BEHV"), reinterpret_cast<const uint8_t*>(setter), sizeof setter},
                 {FourCC("BEHV"), reinterpret_cast<const uint8_t*>(direct), sizeof direct}};
    DecodeLevel(w, &d);
    CHECK(d.actorMoves.size() == 1 && d.actorMoves.front().scriptedDown &&
          d.actorMoves.front().triggers.size() == 2 && d.actorMoves.front().triggers[0].name == CalcStrCRC("Area") &&
          d.actorMoves.front().triggers[1].name == CalcStrCRC("OtherArea") && d.actorMoves.front().triggers[1].flags == 4);
    CHECK(d.permanentTriggers.size() == 1 && d.permanentTriggers.front().value);
    CHECK(d.actorMoves.size() == 1 && !d.actorMoves.front().throwDude && d.actorMoves.front().grenadeRange == 10);
    CHECK(d.triggeredCinemas.size() == 1 && d.triggeredCinemas.front().root == CalcStrID("Team0"));
    {
        // CStatic / CBehavior / COpforBehavior / CDeadBehavior ParseLine: the RPG, grenade, swap and throw keys
        const char rpg[] = "[CStaticDescriptor] name = Rocket active = 1 Unit = Gunner Target = \"PA_Targets\" "
                           "UseTrigger = 1 trigger = Area 0 FireMode = \"Suppress\" SwapWeapon = 1 WeaponType = \"RPK74\" "
                           "WeaponAmmo = 100.000000 Delay = 6.000000 UseRPG = 1 RPGAmmo = 5.000000 RPGLoaded = 1 "
                           "ThrowGrenades = 1 GrenadePath = \"PA_Frags\" GrenadeAmmo = 3.000000 GrenadeTimer = 15.000000 "
                           "ThrowImmediately = 1 OutOfAmmo = \"Rifle\" GrenadeRange = 15.000000 GrenadeDelay = 1.000000 "
                           "GrenadeRunaway = \"<None>\" HoldFire = 0 BulletProof = 1 Easy = 1 Hard = 1 /end";
        const char thrown[] = "[CDeadBehaviorDescriptor] name = Pulled active = 1 Unit = Extra UseTrigger = 1 "
                              "trigger = Area 0 ThrowDude = 1 TargetPoint = \"LC_Pull\" Force = 3.000000 /end";
        WldFile r;
        r.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(rpg), sizeof rpg},
                     {FourCC("BEHV"), reinterpret_cast<const uint8_t*>(thrown), sizeof thrown}};
        LevelData e;
        DecodeLevel(r, &e);
        const auto* a = e.actorMoves.size() == 2 ? &e.actorMoves[0] : nullptr;
        const auto* b = e.actorMoves.size() == 2 ? &e.actorMoves[1] : nullptr;
        CHECK(a && a->useRPG && a->rpgAmmo == 5 && a->rpgLoaded && a->throwGrenades && a->throwImmediately);
        CHECK(a && a->grenadeAmmo == 3 && a->grenadeTimer == 15 && a->grenadePath == CalcStrCRC("PA_Frags"));
        CHECK(a && a->outOfAmmo == CalcStrCRC("Rifle") && a->grenadeRange == 15 && a->grenadeDelay == 1 &&
              a->grenadeRunaway == 0 && a->bulletProof);
        CHECK(a && a->swapWeapon && a->weaponType == CalcStrCRC("RPK74") && a->weaponAmmo == 100);
        CHECK(b && b->scriptedDown && b->throwDude && b->targetPoint == CalcStrCRC("LC_Pull") && b->force == 3);
    }
    if (!d.triggeredCinemas.empty() && !d.permanentTriggers.empty()) {
        const auto& scene = d.triggeredCinemas.front();
        CHECK(scene.timedReactivate && scene.reactivateTime == 15 && scene.kill.name == CalcStrCRC("Stop"));
        CHECK(!scene.cursor && !scene.box && scene.delay == 3 && scene.end == CalcStrCRC("Done"));
        CHECK(scene.triggers.size() == 1 && scene.triggers.front().name == d.permanentTriggers.front().target);
    }
    const char unconditional[] = "[CPermanentTriggerDescriptor] name = Signal active = 1 ManualTrigger = Clear "
                                 "UseTriggerList = 0 trigger = Unused 0 Update = 1 Set = 1 Easy = 1 Hard = 0 /end";
    const char cheat[] = "[CPermanentTriggerDescriptor] name = Skip active = 1 ManualTrigger = End "
                         "UseTriggerList = 0 Update = 0 Set = 1 Cheat = 1 /end";
    const char extra[] = "[CMoveAndFireDescriptor] name = Extra active = 1 Unit = Guard Locator = Gate "
                         "UseTrigger = 1 trigger = Entry 0 RunType = MOVE_RUN Easy = 0 Hard = 1 /end";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(unconditional), sizeof unconditional},
                 {FourCC("BEHV"), reinterpret_cast<const uint8_t*>(cheat), sizeof cheat},
                 {FourCC("BEHV"), reinterpret_cast<const uint8_t*>(extra), sizeof extra}};
    DecodeLevel(w, &d);
    CHECK(d.permanentTriggers.size() == 2 && d.permanentTriggers.back().cheat && d.permanentTriggers.front().triggers.empty() &&
          d.permanentTriggers.front().update && d.permanentTriggers.front().easy && !d.permanentTriggers.front().hard);
    CHECK(d.actorMoves.size() == 1 && !d.actorMoves.front().easy && d.actorMoves.front().hard);
    const char repeat[] = "[CActivateCinematicDescriptor] name = Exchange active = 1 UseTriggerList = 1 "
                          "trigger = Ready 0 crcRootSoldier = Guest cinematicCRC = Chat "
                          "Reactivate = 1 TimedReactivate = 1 ReactivateTime = 20 /end";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(repeat), sizeof repeat}};
    DecodeLevel(w, &d);
    CHECK(d.triggeredCinemas.size() == 1 && d.triggeredCinemas.front().reactivate &&
          !d.triggeredCinemas.front().timedReactivate);
    const char opening[] = R"([CActivateCinematicDescriptor] name = Opening active = 1 UseTriggerList = 0 )"
                           R"(bCursorBox = 0 crcRootSoldier = "Team0" cinematicCRC = "Camera" )"
                           R"(bUseTriggerGuy = 0 bLoadSaveAfter = 0 tEndTrigger = "Begin" Reactivate = 0 /end)";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(opening), sizeof opening}};
    DecodeLevel(w, &d);
    CHECK(d.triggeredCinemas.size() == 1 && d.triggeredCinemas.front().triggers.empty() &&
          d.triggeredCinemas.front().end == CalcStrCRC("Begin") && !d.triggeredCinemas.front().saveAfter);
    const char overall[] = R"([CActivateObjectiveDescriptor] name = Ovr_Map active = 1 Description = Title /end)";
    const char blank[] = R"([CActivateObjectiveDescriptor] name = Silent active = 1 Objective = Hill )"
                         R"(Description = "" ShortDescription = "" tObjectiveState = Now DisableAllPrevious = 1 /end)";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(overall), sizeof overall},
                 {FourCC("BEHV"), reinterpret_cast<const uint8_t*>(blank), sizeof blank}};
    DecodeLevel(w, &d);
    CHECK(d.overallDescription == CalcStrCRC("Title"));
    CHECK(d.objectives.size() == 1 && d.objectives.front().exclusive &&
          d.objectives.front().state == CalcStrCRC("Now") && !d.objectives.front().description);
    const char marker[] = R"([CActivateObjectiveDescriptor] name = Waypoint active = 1 UseTriggerList = 0 )"
                          R"(Objective = "Arch" Description = "" ShortDescription = "Label" DisableAllPrevious = 0 /end)";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(marker), sizeof marker}};
    DecodeLevel(w, &d);
    CHECK(!d.overallDescription && d.objectives.size() == 1 && d.objectives.front().locator == CalcStrCRC("Arch") &&
          !d.objectives.front().description && d.objectives.front().brief == CalcStrCRC("Label") &&
          !d.objectives.front().exclusive);
    const char zone[] = R"([CActivateCursorDescriptor] active = 1 UseTriggerList = 1 trigger = Down 0 )"
                        R"(trigger = Ready 3 Type = "Temporary No Go" Area = "Street" HideTrigger = "Open" )"
                        R"(Cinematic = "" EventCinematic = 0 /end)";
    const char edge[] = R"([CActivateCursorDescriptor] active = 1 UseTriggerList = 0 Type = "Permanent No Go" )"
                        R"(Area = "Edge" HideTrigger = "<None>" Cinematic = "Warning" EventCinematic = 1 /end)";
    const char bad[] = R"([CActivateCursorDescriptor] active = 1 Type = "Temporary No Go" Area = "Edge" UseTriggerList = 1 /end)";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(zone), sizeof zone},
                 {FourCC("BEHV"), reinterpret_cast<const uint8_t*>(edge), sizeof edge},
                 {FourCC("BEHV"), reinterpret_cast<const uint8_t*>(bad), sizeof bad},
                 {FourCC("TRIG"), reinterpret_cast<const uint8_t*>(down), sizeof down}};
    DecodeLevel(w, &d);
    CHECK(d.noGo.size() == 2);
    if (d.noGo.size() == 2) {
        const auto& first = d.noGo.front();
        CHECK(first.area == CalcStrCRC("Street") && !first.permanent && !first.cinematic && !first.eventCinematic);
        CHECK(first.hide.name == CalcStrCRC("Open") && first.triggers.size() == 2 &&
              first.triggers[0].downTarget == CalcStrCRC("Other") && first.triggers[1].flags == 3);
        const auto& last = d.noGo.back();
        CHECK(last.permanent && !last.hide.name && last.cinematic == CalcStrCRC("Warning") && last.eventCinematic);
    }
    const char exit[] = R"([CActivateCursorDescriptor] name = ExitGate active = 1 UseTriggerList = 1 )"
                        R"(trigger = Down 0 Type = "Exit Cursor" Area = "Gate" HideTrigger = "<None>" /end)";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(exit), sizeof exit},
                 {FourCC("TRIG"), reinterpret_cast<const uint8_t*>(down), sizeof down}};
    DecodeLevel(w, &d);
    CHECK(d.noGo.size() == 1 && d.noGo[0].exitName == CalcStrCRC("ExitGate") &&
          d.noGo[0].area == CalcStrCRC("Gate") && d.noGo[0].triggers.size() == 1 &&
          d.noGo[0].triggers.front().downTarget == CalcStrCRC("Other"));
    const char move[] = R"([CVehPlaybackStreamDescriptor] active = 1 Unit = "Bus" PlaybackStream = "motion.stream" trigger = Depot 0 /end)";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(move), sizeof move}};
    DecodeLevel(w, &d);
    CHECK(d.noGo.empty());
    CHECK(d.actorMoves.empty() && d.particles.empty() && d.vehicleMoves.size() == 1 && d.vehicleMoves[0].unit == CalcStrCRC("Bus") &&
          d.vehicleMoves[0].triggers.front().name == CalcStrCRC("Depot") && d.vehicleMoves[0].stream == "motion.stream");

    uint32_t manual[10] = {CalcStrCRC("Manual"), CalcStrCRC("Ready")};
    manual[9] = 0x100;
    w.records = {{FourCC("TRIG"), reinterpret_cast<const uint8_t*>(manual), sizeof manual},
                 {FourCC("TRIG"), reinterpret_cast<const uint8_t*>(manual), 0x24}};
    DecodeLevel(w, &d);
    CHECK(d.manualTriggers.size() == 1 && !d.manualTriggers.front().initial &&
          d.entries.front().kind == LevelEntry::ManualTrigger && d.entries.back().kind == LevelEntry::Other);
    manual[9] = 1;
    DecodeLevel(w, &d);
    CHECK(d.manualTriggers.size() == 1 && d.manualTriggers.front().name == CalcStrCRC("Ready") &&
          d.manualTriggers.front().initial);

    uint32_t detected[] = {CalcStrCRC("Detected"), 1, 2};
    uint32_t bullet[] = {CalcStrCRC("Bullet"), 3, 4, CalcStrCRC("TF_OPFORS"), 0, 0x40800000};
    w.records = {{FourCC("TRIG"), reinterpret_cast<const uint8_t*>(detected), sizeof detected},
                 {FourCC("TRIG"), reinterpret_cast<const uint8_t*>(bullet), sizeof bullet}};
    DecodeLevel(w, &d);
    CHECK(d.detectedTriggers.size() == 1 && d.detectedTriggers[0].actor == 2);
    CHECK(d.bulletTriggers.size() == 1 && d.bulletTriggers[0].actor == 4 &&
          d.bulletTriggers[0].type == 1 && d.bulletTriggers[0].sideMask == 2 &&
          d.bulletTriggers[0].distanceSquared == 4);
    --w.records[0].size;
    --w.records[1].size;
    DecodeLevel(w, &d);
    CHECK(d.detectedTriggers.empty() && d.bulletTriggers.empty());

    uint32_t stress[] = {CalcStrCRC("StressLevel"), 1, 2, 0, 0x3fc00000};
    w.records = {{FourCC("TRIG"), reinterpret_cast<const uint8_t*>(stress), sizeof stress}};
    DecodeLevel(w, &d);
    CHECK(d.stressTriggers.size() == 1 && d.stressTriggers[0].name == 1 &&
          d.stressTriggers[0].actor == 2 && d.stressTriggers[0].threshold == 1.5f);
    w.records[0].size--;
    DecodeLevel(w, &d);
    CHECK(d.stressTriggers.empty());

    uint32_t engaged[] = {CalcStrCRC("Engaged"), 1, 2, 0x777caf31};
    w.records = {{FourCC("TRIG"), reinterpret_cast<const uint8_t*>(engaged), sizeof engaged}};
    DecodeLevel(w, &d);
    CHECK(d.engagedTriggers.size() == 1 && d.engagedTriggers[0].name == 1 &&
          d.engagedTriggers[0].actor == 2 && d.engagedTriggers[0].mode == 0x777caf31);
    w.records[0].size--;
    DecodeLevel(w, &d);
    CHECK(d.engagedTriggers.empty());

    uint32_t cover[9] = {CalcStrCRC("Cover"), 1, 2, 0, 0, 0, 0, 0, 0x42480000};
    w.records = {{FourCC("TRIG"), reinterpret_cast<const uint8_t*>(cover), sizeof cover}};
    DecodeLevel(w, &d);
    CHECK(d.coverTriggers.size() == 1 && d.coverTriggers[0].name == 1 &&
          d.coverTriggers[0].actor == 2 && d.coverTriggers[0].threshold == 50);
    w.records[0].size--;
    DecodeLevel(w, &d);
    CHECK(d.coverTriggers.empty());

    uint32_t sight[] = {CalcStrCRC("See"), 1, 2, 3};
    w.records = {{FourCC("TRIG"), reinterpret_cast<const uint8_t*>(sight), sizeof sight}};
    DecodeLevel(w, &d);
    CHECK(d.seeTriggers.size() == 1 && d.seeTriggers[0].name == 1 &&
          d.seeTriggers[0].observer == 2 && d.seeTriggers[0].selector == 3);
    w.records[0].size--;
    DecodeLevel(w, &d);
    CHECK(d.seeTriggers.empty());

    uint32_t timed[8] = {CalcStrCRC("Timer"), 1, 0, 0, 0, 0, 0x3fa00000, 1};
    uint32_t prox[6] = {CalcStrCRC("Proximity"), 2, 3, 4, 0, 0x40a00000};
    w.records = {{FourCC("TRIG"), reinterpret_cast<const uint8_t*>(timed), sizeof timed},
                 {FourCC("TRIG"), reinterpret_cast<const uint8_t*>(prox), sizeof prox}};
    DecodeLevel(w, &d);
    CHECK(d.timerTriggers.size() == 1 && d.timerTriggers[0].seconds == 1.25f && d.timerTriggers[0].repeat);
    CHECK(d.proximityTriggers.size() == 1 && d.proximityTriggers[0].origin == 3 &&
          d.proximityTriggers[0].selector == 4 && d.proximityTriggers[0].radius == 5);
    w.records[0].size--;
    w.records[1].size--;
    DecodeLevel(w, &d);
    CHECK(d.proximityTriggers.empty() && d.timerTriggers.empty());

    uint32_t event[6] = {CalcStrCRC("Explosion"), 1, 2, CalcStrCRC("EXPLOSION_ANY"), 0, 0x40000000};
    w.records = {{FourCC("TRIG"), reinterpret_cast<const uint8_t*>(event), sizeof event}};
    DecodeLevel(w, &d);
    CHECK(d.explosionTriggers.size() == 1 && d.explosionTriggers[0].origin == 2 &&
          d.explosionTriggers[0].radius == 2 && d.explosionTriggers[0].type == -1);
    event[3] = 0x92734d56;
    DecodeLevel(w, &d);
    CHECK(d.explosionTriggers.size() == 1 && d.explosionTriggers[0].type == 7);
    w.records.front().size--;
    DecodeLevel(w, &d);
    CHECK(d.explosionTriggers.empty());

    uint32_t vehicleRecord[32]{};
    vehicleRecord[27] = 42;
    vehicleRecord[28] = 0x3e99999a;
    w.records = {{FourCC("VHCL"), reinterpret_cast<const uint8_t*>(vehicleRecord), sizeof vehicleRecord}};
    DecodeLevel(w, &d);
    CHECK(d.vehicles.size() == 1 && d.vehicles.front().turnRate == .3f && d.vehicles.front().weaponType == 42);

    const char immediate[] = "[CVehPlaybackStreamDescriptor] active = 1 Unit = Bus UseTrigger = 0 PlaybackStream = now";
    const char compound[] = "[CVehPlaybackStreamDescriptor] active = 1 Unit = Bus UseTrigger = 1 PlaybackStream = later "
                            "trigger = Depot 0 trigger = Stop 2";
    const char missing[] = "[CVehPlaybackStreamDescriptor] active = 1 Unit = Bus UseTrigger = 1 PlaybackStream = missing";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(immediate), sizeof immediate},
                 {FourCC("BEHV"), reinterpret_cast<const uint8_t*>(compound), sizeof compound},
                 {FourCC("BEHV"), reinterpret_cast<const uint8_t*>(missing), sizeof missing}};
    DecodeLevel(w, &d);
    CHECK(d.vehicleMoves.size() == 2 && d.vehicleMoves.front().triggers.empty() && d.vehicleMoves.front().stream == "now.stream");

    CHECK(d.vehicleMoves.size() == 2 && d.vehicleMoves[1].triggers.size() == 2 &&
          d.vehicleMoves[1].triggers[1].flags == 2 && d.vehicleMoves[1].triggers[1].name == CalcStrCRC("Stop"));
    const char inverted[] = "[CVehPlaybackStreamDescriptor] active = 1 Unit = Bus PlaybackStream = later "
                            "trigger = Down 1 trigger = Stop 4";
    const char broken[] = "[CVehPlaybackStreamDescriptor] active = 1 Unit = Bus PlaybackStream = bad "
                          "trigger = Depot 0 trigger = Stop";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(inverted), sizeof inverted},
                 {FourCC("BEHV"), reinterpret_cast<const uint8_t*>(broken), sizeof broken},
                 {FourCC("TRIG"), reinterpret_cast<const uint8_t*>(down), sizeof down}};
    DecodeLevel(w, &d);
    CHECK(d.vehicleMoves.size() == 1 && d.vehicleMoves[0].triggers.size() == 2 &&
          d.vehicleMoves[0].triggers[0].downTarget == CalcStrCRC("Other") &&
          d.vehicleMoves[0].triggers[0].flags == 1 && d.vehicleMoves[0].triggers[1].flags == 4);

    const char finish[] = "[CVehPlaybackStreamDescriptor] name = Arrive active = 1 Unit = Bus UseTrigger = 0 "
                          "PlaybackStream = now ChangeAtEnd = 1 NewScript = Park Manual = Arrived";
    const char follow[] = "[CVehStaticDescriptor] name = Park active = 0 Unit = Bus UseTrigger = 0 "
                          "TargetPrimary = Tour MaxBurstLength = 5";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(finish), sizeof finish},
                 {FourCC("BEHV"), reinterpret_cast<const uint8_t*>(follow), sizeof follow}};
    DecodeLevel(w, &d);
    CHECK(d.vehicleMoves.size() == 1 && d.vehicleEffects.size() == 1 && !d.vehicleEffects.front().enabled &&
          d.vehicleMoves.front().next == d.vehicleEffects.front().name &&
          d.vehicleMoves.front().manual == CalcStrCRC("Arrived"));

    for (const auto& [name, mask] : std::map<std::string, unsigned>{
             {"tf_soldiers", 1}, {"TF_OPFORS", 2}, {"TF_CIVILIANS", 4}, {"TF_SOLDIERS & TF_CIVILIANS", 5}}) {
        const std::string group = R"([CVehStaticDescriptor] active = 1 Unit = "Bus" TargetPrimary = ")" +
                                  name + R"(" TargetAlternative = "<None>" MaxBurstLength = 5)";
        w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(group.c_str()), uint32_t(group.size() + 1)}};
        DecodeLevel(w, &d);
        CHECK(d.vehicleEffects.size() == 1 && d.vehicleEffects[0].group && d.vehicleEffects[0].path == mask &&
              d.vehicleEffects[0].unit == CalcStrCRC("Bus"));
    }

    const char activeBMP[] = "[CVehicleBMPDescriptor] active = 1 Unit = Bus trigger = Depot 0";
    const char namedBMP[] = "[CVehicleBMPDescriptor] name = Park active = 0 Unit = Bus Target = Group "
                            "trigger = Depot 0 trigger = Stop 2 trigger = Stop 2 downtime = 8 FOVDot = 0.7";
    const char badBMP[] = "[CVehicleBMPDescriptor] active = 1 Unit = Bus DownTime = invalid";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(activeBMP), sizeof activeBMP},
                 {FourCC("BEHV"), reinterpret_cast<const uint8_t*>(namedBMP), sizeof namedBMP},
                 {FourCC("BEHV"), reinterpret_cast<const uint8_t*>(badBMP), sizeof badBMP}};
    DecodeLevel(w, &d);
    CHECK(d.vehicleBMPs.size() == 2 && d.vehicleMoves.empty() && d.vehicleEffects.empty());
    if (d.vehicleBMPs.size() == 2) {
        const auto& first = d.vehicleBMPs[0];
        CHECK(first.enabled && first.downTime == 5 && first.fovDot == -1 && first.triggers.size() == 1);
        const auto& second = d.vehicleBMPs[1];
        CHECK(!second.enabled && second.name == CalcStrCRC("Park") && second.unit == CalcStrCRC("Bus") &&
              second.target == CalcStrCRC("Group") && second.downTime == 8 && second.fovDot == .7f);
        CHECK(second.triggers.size() == 3 && second.triggers[0].name == CalcStrCRC("Depot") &&
              second.triggers[1].name == CalcStrCRC("Stop") && second.triggers[2].name == CalcStrCRC("Stop") &&
              second.triggers[2].flags == 2);
    }

    const char stop[] = "[CVehStaticDescriptor] active = 1 Unit = Bus UseTrigger = 1 trigger = Stop 0 "
                        "CeaseFire = 1 MaxBurstLength = 0";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(stop), sizeof stop}};
    DecodeLevel(w, &d);
    CHECK(d.vehicleBMPs.empty());
    CHECK(d.vehicleEffects.size() == 1 && d.vehicleEffects.front().cease &&
          d.vehicleEffects.front().triggers.front().name == CalcStrCRC("Stop"));

    const char one[] = "[CVehStaticDescriptor] active = 1 Unit = Bus UseTrigger = 1 trigger = Depot 0 "
                       "TargetPrimary = Tour MinBurstLength = 0.7 MaxBurstLength = 5 MaxBurstWait = 6";
    const char two[] = "[CVehStaticDescriptor] active = 1 Unit = Bus UseTrigger = 1 trigger = Depot 0 "
                       "trigger = Stop 3 TargetPrimary = Tour MaxBurstLength = 5";
    w.records = {{FourCC("BEHV"), reinterpret_cast<const uint8_t*>(one), sizeof one},
                 {FourCC("BEHV"), reinterpret_cast<const uint8_t*>(two), sizeof two}};
    DecodeLevel(w, &d);
    CHECK(d.vehicleMoves.empty() && d.vehicleEffects.size() == 2);
    DecodeLevel(w, &d);
    CHECK(d.vehicleEffects.size() == 2);
    if (!d.vehicleEffects.empty()) {
        const auto& e = d.vehicleEffects.front();
        CHECK(e.unit == CalcStrCRC("Bus") && e.triggers.front().name == CalcStrCRC("Depot") && e.path == CalcStrCRC("Tour"));
        CHECK(e.minLength == 0.7f && e.maxLength == 5 && e.maxWait == 6);
    }

    std::vector<uint8_t> vehicle(0x68), civilian(0x58);
    vehicle[0x44] = 0x23;
    vehicle[0x60] = 0x45;
    vehicle[0x64] = 0x67;
    civilian[0x54] = 1;
    w.records = {{FourCC("VHCL"), vehicle.data(), vehicle.size()},
                 {FourCC("CIVL"), civilian.data(), civilian.size()}};
    DecodeLevel(w, &d);
    CHECK(d.vehicleEffects.empty());
    CHECK(d.vehicles.size() == 1 && d.vehicles[0].prop.meshCrc == 0x23 && d.vehicles[0].physicsTypeCrc == 0x67);
    CHECK(d.civilians.size() == 1 && d.civilians[0].active);
    CHECK(d.vehicles.size() == 1 && d.vehicles[0].side == 0);
    vehicle.resize(0x6a);
    vehicle[0x68] = 1;
    w.records[0] = {FourCC("VHCL"), vehicle.data(), vehicle.size()};
    civilian[0x54] = 0;
    DecodeLevel(w, &d);
    CHECK(d.vehicles.size() == 1 && d.vehicles[0].side == 1 && d.civilians.size() == 1 && !d.civilians[0].active);
}

// A template "T" = A -> {B, C}, with a sibling D (A's chain); A's mesh is a skinned one with bones {B, C}.
static void testZeroTree() {
    ZeroWorld w;
    scene::Scene& sc = w.Scene();
    scene::Mesh skin;
    skin.skin = true;
    skin.boneIndex = {1, 2};  // depth-first from the template's root: A 0, B 1, C 2
    sc.meshes.push_back(skin);
    auto add = [&](uint32_t name) {
        const int n = w.NewObject(name);
        sc.nodes[size_t(n)].flags = 2 | 8;
        return n;
    };
    const int a = add(0xa), b = add(0xb), c = add(0xc), d = add(0xd);
    w.Attach(b, a);
    w.Attach(c, a);
    sc.nodes[size_t(a)].sibling = d;
    sc.nodes[size_t(a)].mesh = 0;
    sc.nodes[size_t(a)].dims[0] = 3, sc.nodes[size_t(a)].radius = 4;
    scene::Mat4 m;
    m.m[3][0] = 5;
    sc.nodes[size_t(b)].local = m;
    CHECK(sc.BindSkin(a) && sc.nodes[size_t(a)].bones == std::vector<int>({b, c}));
    w.AddTemplateName(0x77, a);
    // first use without clone: the template chain itself goes under the object
    const int o1 = w.LoadMesh(-1, 0x77, false);
    CHECK(o1 >= 0 && sc.nodes[size_t(o1)].child == a && sc.nodes[size_t(a)].parent == o1 && sc.nodes[size_t(d)].parent == o1);
    CHECK(sc.nodes[size_t(o1)].dims[0] == 3 && sc.nodes[size_t(o1)].radius == 4);
    CHECK(w.LoadMesh(-1, 0x99, false) == -1);
    // second use: clones of A and D under the new object, A's skin bound to the clone's own B / C
    const int o2 = w.LoadMesh(-1, 0x77, false);
    const int a2 = sc.nodes[size_t(o2)].child;
    CHECK(a2 > d && a2 != a && sc.nodes[size_t(a2)].nameCrc == 0xa && sc.nodes[size_t(a2)].mesh == 0);
    const int d2 = sc.nodes[size_t(a2)].sibling;
    CHECK(d2 >= 0 && sc.nodes[size_t(d2)].nameCrc == 0xd && sc.nodes[size_t(d2)].sibling == -1);
    const int b2 = sc.nodes[size_t(a2)].child, c2 = b2 >= 0 ? sc.nodes[size_t(b2)].sibling : -1;
    CHECK(b2 >= 0 && c2 >= 0 && sc.nodes[size_t(b2)].nameCrc == 0xb && sc.nodes[size_t(c2)].nameCrc == 0xc);
    CHECK(sc.nodes[size_t(b2)].local.m[3][0] == 5);
    // ZeroObject(const ZeroObject&): flags 0x10 | the source's bits 1 and 2
    CHECK(sc.nodes[size_t(a2)].flags == (0x10 | 2));
    CHECK(sc.nodes[size_t(a2)].bones == std::vector<int>({b2, c2}));
    // with clone: an unattached template is parked under a holder first and only clones are used
    const int e = add(0xe);
    w.AddTemplateName(0x88, e);
    const int o3 = w.LoadMesh(-1, 0x88, true);
    CHECK(sc.nodes[size_t(e)].parent >= 0 && sc.nodes[size_t(e)].parent != o3 && sc.nodes[size_t(o3)].child != e &&
          sc.nodes[size_t(sc.nodes[size_t(o3)].child)].nameCrc == 0xe);
    // Find: post order from the deepest first child
    CHECK(w.Find(o2, 0xc) == c2 && w.Find(o2, 0x123) == -1);
    // the world matrix follows the parent
    scene::Mat4 t;
    t.m[3][1] = 2;
    w.SetLocal(o2, t);
    CHECK(w.World(b2).m[3][0] == 5 && w.World(b2).m[3][1] == 2);
}

static void testSceneManager() {
    ZeroWorld w;
    CSceneManager* sm = CSceneManager::Get();
    sm->Reset();
    const int a = w.NewObject(CalcStrCRC("TR_bld_x(1)|lod0")), b = w.NewObject(0x90b723e4u), c = w.NewObject(5);
    scene::Mat4 m;
    m.m[3][0] = 7;
    w.SetLocal(c, m);
    sm->MarkLOD(a);
    sm->AddSceneObject(w, a, 2);
    sm->AddSceneObject(w, b, 0x704);
    sm->AddSceneObject(w, c, 0xa);
    const auto& l = sm->Objects();
    // the head of the list is the last added; flags & ~0x700, the g_ForceSunLight names | 0x20; flag 4: no position
    CHECK(l.size() == 3 && l[0].node == c && l[1].node == b && l[2].node == a);
    CHECK(l[0].flags == 0xa && l[0].position.x == 7 && l[1].flags == (0x4 | 0x20) && l[1].position.x > 1e30f);
    CHECK(sm->InitBlock(w, "tr_bld_X(1)", 3.5f) && sm->BlockValue(a) == 3.5f);
    const int root = w.NewObject(), prop = w.NewObject(CalcStrCRC("TR_bld_x(1)|prp_wall"));
    const int lod = w.NewObject(CalcStrCRC("TR_bld_x(1)|prp_wall|LOD_wall"));
    w.Attach(a, root);
    w.Attach(prop, a);
    w.Attach(lod, prop);
    w.SetLocal(prop, m);
    sm->CollectDetail(w, root);
    sm->UpdateDetail(w, {}, 2, true);
    CHECK(w.NodeAt(prop).detailAlpha == 1 && w.NodeAt(prop).distantNode == lod && w.NodeAt(lod).distantOnly);
    sm->UpdateDetail(w, {}, 2, false);
    CHECK(std::abs(w.NodeAt(prop).detailAlpha - .65f) < .001f);
    CHECK(!sm->InitBlock(w, "TR_bld_x", 1.0f));  // the name must be followed by '|'
    sm->SyncScene(w);
    CHECK(w.Scene().objects.size() == 3 && w.Scene().objects[0].node == c);
    CHECK(sm->InitBlock(w, "tr_bld_X(1)", 1.0f));
    sm->UpdateDetail(w, {}, 2, false);
    CHECK(std::abs(w.NodeAt(prop).detailAlpha - .65f) < .001f);  // culled block
    w.Scene().objects[2].visible = true;
    sm->UpdateDetail(w, {}, 2, false);
    CHECK(std::abs(w.NodeAt(prop).detailAlpha - .4f) < .001f);
    sm->Reset();
}

static bool near(float a, float b, float e = 1e-5f);
static bool near(float a, float b, float e) { return std::fabs(a - b) <= e; }

// The node of a grenade goes back to the pool and out again at once, and the next level's scene can lie where the last one's
// lay. In the pictures between two ticks nothing may come from where another thing was.
static void testInAnothersPlace() {
    auto& display = render::GetDisplay();
    const auto solid = std::make_shared<scene::MeshGeometry>();
    solid->vertices.resize(3);
    solid->vertices[1].pos[1] = solid->vertices[2].pos[2] = 1;
    solid->indices = {0, 1, 2};
    solid->runs = {{0, 3, true}};
    const auto colours = std::make_shared<scene::MeshColours>();
    colours->rgba.resize(3);
    const auto furnish = [&](ZeroWorld& w) {  // the model of the grenades
        auto& sc = w.Scene();
        sc.cull = sc.shadows = sc.bloomEnabled = false;
        sc.materials.resize(1), sc.meshes.resize(1);
        sc.materials[0].m.bucket = 0;
        auto& p = sc.meshes[0].prims.emplace_back();
        p.material = 0, p.kind = scene::PrimitiveKind::Static, p.geometry = solid, p.colours = colours;
        const int model = w.NewObject(5);
        w.NodeAt(model).mesh = 0;
        return model;
    };
    const auto tick = [&](ZeroWorld& w, int node, float side) {
        scene::Mat4 at;
        at.m[3][0] = 10, at.m[3][1] = side;
        w.SetLocal(node, at);
        w.NodeAt(node).flags &= ~2u;
        auto& sc = w.Scene();
        sc.objects.clear(), sc.AddObject(node);
        sc.SetCamera({});
        display.BeginFrame();
        sc.Render(display.list(), {}, nullptr);
        display.EndFrame();
    };
    // Half way between the last two ticks: how far from where the thing is now
    const auto away = [&] {
        const auto& list = display.shown();
        CHECK(list.meshUniforms().size() == 1);
        if (list.meshUniforms().size() != 1) return -1.f;
        render::MeshUniforms seen{};
        auto vertices = list.vertices();
        list.writePose(&seen, nullptr, display.previous(), .5f, vertices.data());
        const auto& now = list.meshUniforms()[0].modelView;
        return std::hypot(seen.modelView[3][0] - now[3][0], seen.modelView[3][1] - now[3][1], seen.modelView[3][2] - now[3][2]);
    };
    auto* sm = CSceneManager::Get();
    sm->Reset();
    ZeroWorld w;
    const int model = furnish(w);
    const int first = sm->AcquireClone(w, model);
    sm->AddSceneObject(w, first, 4);
    tick(w, first, 0), tick(w, first, 1);
    CHECK(near(away(), .5f, 1e-4f));
    // It goes off, and the next one is thrown a metre from there.
    sm->ReleaseClone(w, model, first);
    CHECK(sm->AcquireClone(w, model) == first);
    tick(w, first, 2);
    CHECK(away() == 0);
    // From the hand it goes on its way. What is only put away doesn't.
    for (const bool goesOn : {true, false}) {
        tick(w, first, 0);
        sm->ReturnClone(w, model, first, goesOn);
        CHECK(sm->AcquireClone(w, model) == first);
        tick(w, first, 1);
        CHECK(near(away(), goesOn ? .5f : 0, goesOn ? 1e-4f : 0));
    }
    sm->Reset();
    // Another level's world at the same address, or the same world with another level in it
    std::optional<ZeroWorld> level;
    level.emplace();
    const auto* address = &level->Scene();
    tick(*level, furnish(*level), 0);
    level.emplace();
    CHECK(&level->Scene() == address);
    tick(*level, furnish(*level), 1);
    CHECK(away() == 0);
    level->Reset();
    tick(*level, furnish(*level), 2);
    CHECK(away() == 0);
    display.BeginFrame(), display.EndFrame();  // (nothing is left of them)
    display.BeginFrame(), display.EndFrame();
}

// CSceneLight / CLightTree / the lighting of CSceneManager::UpdateObjects + UpdateLights (scene_manager.cpp) on a
// synthetic scene; DecodeLightTree on a synthetic level.ltr
static void testLights() {
    // the radius curve and the life rules (CSceneLight::Update 0x1a26c0)
    CSceneLight l;
    l.maxRadius = 5.0f, l.life = 1.0f, l.place = {1, 2, 3};
    CHECK(l.Update(nullptr, 0.25f) && l.pos.x == 1 && !l.setPos && l.radius == 5.0f && l.time == 0.25f);
    CHECK(l.Update(nullptr, 0.25f) && near(l.radius, (1.0f - 0.0625f) * 5.0f));
    l.time = 0.999f;
    CHECK(!l.Update(nullptr, 0.1f) && l.radius >= 0.01f);
    l.refs = 2;  // a holder keeps it in the list after its life (radius 0.01: UpdateLights skips it)
    l.time = 2.0f;
    CHECK(l.Update(nullptr, 0.1f) && l.radius == 0.01f);
    CSceneLight st;  // life -1: the radius once, alive only with a second reference
    st.maxRadius = 3.0f, st.life = -1.0f;
    CHECK(!st.Update(nullptr, 0.0f) && st.radius == 3.0f && !st.setRadius);
    st.refs = 2;
    CHECK(st.Update(nullptr, 0.0f));

    // the light tree: a root split on x at 0, two leaves; segment 2 shares segment 0's primitive
    LevelLightTree t;
    t.segments = {{0, 0, {-5, 0, -5}, {-1, 2, 5}}, {1, 0, {1, 0, -5}, {5, 2, 5}}, {0, 0, {1, 0, 6}, {5, 2, 8}},
                  {-1, -1, {-5, 0, -5}, {5, 2, 5}}};
    t.nodes.resize(3);
    t.nodes[0].axisX = true, t.nodes[0].split = 0, t.nodes[0].child[0] = 1, t.nodes[0].child[1] = 2;
    t.nodes[1].leaf = true, t.nodes[1].segments = {0, 3};
    t.nodes[2].leaf = true, t.nodes[2].segments = {1, 2, 3};
    CLightTree tree;
    tree.Set(&t);
    std::vector<std::pair<int, int>> prims;
    CHECK(tree.CollectSphere({-3, 1, 0}, 1.0f, &prims) && prims.size() == 1 && prims[0] == std::make_pair(0, 0));
    prims.clear();
    CHECK(tree.CollectSphere({0, 1, 0}, 1.5f, &prims) && prims.size() == 2);  // both sides, the null one skipped
    prims.clear();
    CHECK(tree.CollectSphere({3, 1, 7}, 0.5f, &prims) && prims.size() == 1 && prims[0] == std::make_pair(0, 0));
    prims.clear();
    CHECK(tree.CollectSphere({3, 10, 0}, 0.5f, &prims) && prims.empty());  // a leaf with segments, none touched

    // level.ltr: two segments, a root on z with two leaves
    std::vector<uint8_t> f;
    auto put32 = [&f](uint32_t v) { for (int i = 0; i < 4; ++i) f.push_back(uint8_t(v >> (8 * i))); };
    auto putf = [&](float v) { uint32_t u; std::memcpy(&u, &v, 4); put32(u); };
    auto put16 = [&f](int v) { f.push_back(uint8_t(v)), f.push_back(uint8_t(v >> 8)); };
    put32(0x3254474c), put32(2);
    for (uint32_t d : {0x1000u, 0x2000u}) {
        put32(d), put32(0);
        for (float v : {-1.f, 1.f, 0.f, 2.f, -3.f, 3.f}) putf(v);
    }
    put16(3);
    put32(2), putf(0.5f), put16(1), put16(2);
    put32(4 | 2 << 3), putf(0), put16(0), put16(1);
    put32(4 | 1 << 3), putf(0), put16(1);
    LevelLightTree lt;
    std::string err;
    CHECK(DecodeLightTree(f.data(), f.size(), [](uint32_t off, int* m, int* pr) {
        if (off != 0x1000) return false;
        *m = 7, *pr = 2;
        return true;
    }, &lt, &err));
    CHECK(lt.segments.size() == 2 && lt.segments[0].mesh == 7 && lt.segments[0].prim == 2 && lt.segments[1].mesh == -1 &&
          lt.segments[0].min.z == -3 && lt.segments[0].max.y == 2);
    CHECK(lt.nodes.size() == 3 && !lt.nodes[0].leaf && !lt.nodes[0].axisX && lt.nodes[0].split == 0.5f &&
          lt.nodes[0].child[1] == 2 && lt.nodes[1].leaf && lt.nodes[1].segments.size() == 2 && lt.nodes[2].segments[0] == 1);
    f.pop_back();
    CHECK(!DecodeLightTree(f.data(), f.size(), [](uint32_t, int*, int*) { return false; }, &lt, &err));

    // UpdateObjects / UpdateLights: a static block (flag 2), a dynamic object (flag 6) under a roof, one in the open
    LevelCollision c;
    c.vertices = {{-2, 5, -2}, {-2, 5, 2}, {2, 5, 2}, {2, 5, -2}};
    c.triangles = {{{0, 1, 2}, 0x4000}, {{0, 2, 3}, 0x4000}};
    CHavokManager::Get()->Setup(c);
    ZeroWorld w;
    CSceneManager* sm = CSceneManager::Get();
    sm->Reset();
    const int blk = w.NewObject(1), roofed = w.NewObject(2), open = w.NewObject(3);
    scene::Mat4 m;
    m.m[3][0] = 20;
    w.SetLocal(open, m);
    w.NodeAt(open).radius = 1.0f;
    sm->AddSceneObject(w, blk, 2);
    sm->AddSceneObject(w, roofed, 6);
    sm->AddSceneObject(w, open, 6);
    sm->SetupLighting(w, {0.25f, 0.25f, 0.25f}, {0.5f, 0.5f, 0.5f}, {0, -1, 0});
    sm->SyncScene(w);
    scene::Scene& sc = w.Scene();
    for (auto& o : sc.objects) o.visible = true;
    sm->UpdateObjects(w, 0.02f);
    // list head first: open, roofed, blk; the first drawn frame takes the target at once
    const auto& L = sm->Objects();
    CHECK(L[2].lighting == 1 && L[1].lighting == 0 && (L[1].flags & 0x300) == 0x300 && L[0].lighting == 1 &&
          (L[0].flags & 0x300) == 0x100 && near(L[0].sun.x, 0.35f) && near(L[1].sun.x, 0.25f));
    CHECK(sc.objects[1].lighting == 0 && sc.objects[0].lighting == 1);
    // the roof goes: the moved object casts again, its colour moves 0.8 dt towards the sun: its own set (3 -> 4)
    w.SetLocal(roofed, m), m.m[3][2] = 0.5f, w.SetLocal(roofed, m);
    sm->UpdateObjects(w, 0.5f);
    CHECK(L[1].lighting == 3 && near(L[1].sun.x, 0.25f * 0.6f + 0.35f * 0.4f));
    sm->UpdateLights(w, 0.5f);
    CHECK(L[1].lighting == 4 && sm->SetIndex() == 4 && near(sc.lightingSets[4].sun.x, L[1].sun.x) &&
          sc.lightingSets[4].count == 0);
    // a dynamic light reaching the open object: a new set with its colour, the light in it; not the static block
    static const float col[4] = {1.5f, 1.0f, 0.3f, 1.0f};
    sm->CreateDynamicLight(col, {21, 0, 0}, 5.0f, 1.0f);
    sm->UpdateObjects(w, 0.02f);
    sm->UpdateLights(w, 0.02f);
    CHECK(sm->Lights().size() == 1 && L[0].lighting >= 4 && sc.lightingSets[L[0].lighting].count == 1 &&
          sc.lightingSets[L[0].lighting].pointPos[0].x == 21 && sc.lightingSets[L[0].lighting].pointColour[0].x == 1.5f &&
          near(sc.lightingSets[L[0].lighting].sun.x, 0.35f) && L[2].lighting == 1);
    // ... gone after its life
    for (int i = 0; i < 60; ++i) sm->UpdateLights(w, 0.02f);
    CHECK(sm->Lights().empty());
    // a held light stays (CWeapon's muzzle light); Restart places it again
    CSceneLight* held = sm->CreateDynamicLight(col, {0, 0, 0}, 1.75f, 0.2f);
    CSceneManager::AddRef(held);
    for (int i = 0; i < 20; ++i) sm->UpdateLights(w, 0.02f);
    CHECK(sm->Lights().size() == 1 && held->radius == 0.01f);
    CSceneManager::Restart(held, {20, 0, 0});
    sm->UpdateObjects(w, 0.02f);
    sm->UpdateLights(w, 0.02f);
    CHECK(held->pos.x == 20 && held->radius == 1.75f && L[0].lighting >= 4 && sc.lightingSets[L[0].lighting].count == 1);
    CSceneManager::Release(held);
    for (int i = 0; i < 20; ++i) sm->UpdateLights(w, 0.02f);
    CHECK(sm->Lights().empty());
    // CWeapon::MuzzleLight (FireBulletFX 0x138338): a soldier's light (radius 1.75, life 0.2) held, then started
    // again at the next muzzle; a vehicle's 7 / 0.1; a hidden or culled weapon lets it go
    {
        CWeapon::LightHandle h;
        CWeapon::MuzzleLight(h, {0, 0, 0}, false, false);
        CSceneLight* l = h.Get();
        CHECK(l && l->refs == 2 && l->maxRadius == 1.75f && l->life == 0.2f && l->colour[1] == 0.6f &&
              sm->Lights().size() == 1);
        for (int i = 0; i < 20; ++i) sm->UpdateLights(w, 0.02f);
        CWeapon::MuzzleLight(h, {3, 0, 0}, false, false);
        CHECK(h.Get() == l && l->time == 0.0f && sm->Lights().size() == 1);
        sm->UpdateLights(w, 0.02f);
        CHECK(l->pos.x == 3 && l->radius == 1.75f);
        CWeapon::MuzzleLight(h, {3, 0, 0}, false, true);
        CHECK(!h.Get() && l->refs == 1);
        for (int i = 0; i < 20; ++i) sm->UpdateLights(w, 0.02f);
        CHECK(sm->Lights().empty());
        CWeapon::LightHandle v;
        CWeapon::MuzzleLight(v, {0, 0, 0}, true, false);
        CHECK(v.Get() && v.Get()->maxRadius == 7.0f && v.Get()->life == 0.1f && v.Get()->colour[2] == 0.4f);
        CWeapon::LightHandle copy(v);
        CHECK(!copy.Get());
        sm->Reset();  // the lights deleted: the handle forgets its light
        CHECK(!v.Get());
    }
    // A light reaching a hidden block must stay on its descriptor until
    // the first visible submission, even if that tick skips presentation.
    sm->AddSceneObject(w, blk, 2);
    sm->SyncScene(w);
    sm->LightTree().Set(&t);
    sc.cull = false;
    sc.materials.resize(1);
    sc.meshes.resize(1);
    auto& prim = sc.meshes[0].prims.emplace_back();
    prim.material = 0;
    w.NodeAt(blk).mesh = 0;
    sm->SetupLighting(w, {}, {}, {0, -1, 0});
    fsw::render::DisplayList list;
    sc.Render(list, {}, nullptr, false);
    sm->CreateDynamicLight(col, {-3, 1, 0}, 1.f, 1.f);
    sc.updateLighting = [&] { sm->UpdateLighting(w, 0.02f); };
    w.NodeAt(blk).flags |= 2;
    sc.Render(list, {}, nullptr, false);
    CHECK(prim.lighting >= 3 && sc.lightingSets[prim.lighting].count == 1);
    sc.updateLighting = {};
    w.NodeAt(blk).flags &= ~2u;
    sc.Render(list, {}, nullptr, false);
    CHECK(prim.lighting == 1);
    sm->Reset();
    CHavokManager::Get()->Setup(LevelCollision{});
}

// CSceneManager::AgeLights on the ticks that are not shown: afterwards the lights, the effects stream and the objects'
// colours must be where lighting every tick leaves them.
static void testAgedLights() {
    LevelCollision c;
    c.vertices = {{-2, 5, -2}, {-2, 5, 2}, {2, 5, 2}, {2, 5, -2}};
    c.triangles = {{{0, 1, 2}, 0x4000}, {{0, 2, 3}, 0x4000}};
    CHavokManager::Get()->Setup(c);
    auto* random = CRandomManager::Get()->GetEffectsRand();
    const uint32_t before = random->Seed();
    struct State {
        uint32_t seed;
        std::vector<std::array<float, 6>> lights;
        scene::Vec3 sun;
        int sets;
    };
    auto run = [&](int shownEvery) {
        ZeroWorld w;
        CSceneManager* sm = CSceneManager::Get();
        sm->Reset();
        random->SetSeed(0x4d2);
        const int walker = w.NewObject(1);
        sm->AddSceneObject(w, walker, 6);
        sm->SetupLighting(w, {0.25f, 0.25f, 0.25f}, {0.5f, 0.5f, 0.5f}, {0, -1, 0});
        sm->SyncScene(w);
        w.Scene().objects[0].visible = true;
        sm->UpdateLighting(w, 1 / 30.0f);  // under the roof: the ambient at once
        scene::Mat4 m;
        m.m[3][0] = 20;
        w.SetLocal(walker, m);
        sm->UpdateLighting(w, 1 / 30.0f);  // in the open: starts towards the sun
        static const float a[4] = {1.5f, 1.0f, 0.3f, 1.0f}, b[4] = {0.2f, 0.1f, 0.0f, 1.0f};
        CSceneManager::AddRef(sm->CreateAnimLight(1, a, b, {21, 0, 0}, 5.0f, -1.0f));
        sm->CreateAnimLight(2, a, b, {19, 0, 0}, 5.0f, 0.9f);
        CSceneManager::AddRef(sm->CreateDynamicLight(a, {20, 1, 0}, 3.0f, 0.3f));
        sm->CreateDynamicLight(a, {20, 1, 0}, 3.0f, 0.35f);  // dies on a tick that is not shown
        for (int i = 1; i <= 24; ++i) {
            if (i % shownEvery) sm->AgeLights(w, 1 / 30.0f);
            else sm->UpdateLighting(w, 1 / 30.0f);
        }
        State s{random->Seed(), {}, sm->Objects()[0].sun, sm->SetIndex()};
        for (const auto* l : sm->Lights())
            s.lights.push_back({l->pos.x, l->radius, l->time, l->colour[0], l->colour[1], l->colour[2]});
        sm->Reset();
        return s;
    };
    const State every = run(1), third = run(3);
    CHECK(every.lights.size() == 3 && every.lights == third.lights && every.seed == third.seed);
    CHECK(0.26f < every.sun.x && every.sun.x < 0.34f && std::fabs(every.sun.x - third.sun.x) < 1e-6f);
    CHECK(every.sets == third.sets);
    random->SetSeed(before);
    CHavokManager::Get()->Setup(LevelCollision{});
}

// CreateKeyFramedCharacterBox 0x185cd0 (CSoldier::Update's form): half extents (r, |head - feet| / 2.2, r) at the
// midpoint; ragdoll vertices inside are pushed out of the nearest face, ones moving in meet the entry face
// CAIDynamicCell::SetMatrixFast / ContainsPointIncInactive and the AI manager's moving cells (AddMovingDynamicCell
// 0x29a228 once at the tail, UpdateMovingDynamicCellStatus 0x29a2c0 drops the active ones)
static void testMovingDynamicCells() {
    CAIDynamicCell cell;
    cell.isDynamic = true;
    const scene::Vec3 corners[4] = {{0, 0, 0}, {1, 0, 0}, {1, 0, -1}, {0, 0, -1}};
    std::vector<std::unique_ptr<CAICellEdge>> edges;
    for (int i = 0; i < 4; ++i) {
        CAICellEdge local;
        local.v1 = corners[i];
        local.v2 = corners[(i + 1) % 4];
        cell.local.push_back(local);
        edges.push_back(std::make_unique<CAICellEdge>(local));
        cell.edges.push_back(edges.back().get());
    }
    CHECK(cell.ContainsPoint({.5f, 0, -.5f}) && !cell.ContainsPoint({1.5f, 0, -.5f}));
    cell.Clean();
    cell.SetMatrixFast(scene::PoseMatrix({0, 0, 0, 1}, {10, 2, 0}));
    CHECK(near(cell.edges[0]->v1.x, 10, 1e-6f) && near(cell.edges[0]->v1.y, 2, 1e-6f) && !cell.IsGraphDirty());
    cell.SetActive(false);
    CHECK(cell.IsGraphDirty() && !cell.ContainsPoint({10.5f, 0, -.5f}) && cell.ContainsPointIncInactive({10.5f, 0, -.5f}) &&
          !cell.ContainsPointIncInactive({.5f, 0, -.5f}));
    auto* ai = CAIManager::Get();
    ai->Reset();
    ai->AddMovingDynamicCell(&cell, nullptr);
    ai->AddMovingDynamicCell(&cell, nullptr);
    CHECK(ai->MovingDynamicCells().size() == 1);
    ai->UpdateMovingDynamicCellStatus();
    CHECK(ai->MovingDynamicCells().size() == 1);
    cell.SetActive(true);
    ai->UpdateMovingDynamicCellStatus();
    CHECK(ai->MovingDynamicCells().empty());
    ai->Reset();
}

static void testSweptWallOrder() {
    CHavokManager world;
    world.AddGhostWall({0, 0, 0}, {4, 0, 0}, {});
    world.AddGhostWall({0, 0, -1}, {4, 0, -1}, {});
    for (int count : {8, 11}) {
        LevelHavokShape shape;
        shape.type = 3;
        for (int i = 0; i < count; ++i) shape.vertices.push_back({.125f * i, 0, 0});
        const BodyHull hull(shape);
        std::vector<CHavokManager::BodyContact> hits;
        // The hull rotates about its left end. All vertices reach the first
        // wall. With .05 convex and .01 mesh rounding, vertex 7 is the
        // first to travel the 1.34 needed to reach the second wall.
        world.SweepGhostWalls(hull, scene::PoseMatrix({0, 0, 0, 1}, {1, 1, .5f}), {}, {0, 0, -1},
                              {0, 2, 0}, .5f, hits);
        CHECK(hits.size() == size_t(count + (count - 7)));
        for (size_t i = 0; i < hits.size(); ++i) {
            const bool second = i >= size_t(count);
            CHECK(hits[i].offset.x == .125f * float(second ? i - size_t(count) + 7 : i));
            CHECK(hits[i].normal.z == 1 && near(hits[i].separation, second ? 1.34f : .34f, 1e-5f));
        }
    }
}

// AddGhostWall 0x185048 / RemoveGhostWall 0x185790 and the bodies' contacts with a wall (CAICellmap::BlockEdge).
static void testGhostWalls() {
    auto* hm = CHavokManager::Get();
    hm->Reset();
    // an edge 4 m along x: the box 0.1 thick across it (its x row (-dz, 0, dx) / |d|), 8 high from 0.5 under the
    // edge, |d| / 2 + 0.1 along it, centred 3.5 above the midpoint
    hm->AddGhostWall({0, 0, 0}, {4, 0, 0}, {2, .1f, .05f});
    CHECK(hm->GhostWalls().size() == 1);
    const auto& wall = hm->GhostWalls()[0];
    CHECK(near(wall.centre.x, 2, 1e-6f) && near(wall.centre.y, 3.5f, 1e-6f) && near(wall.centre.z, 0, 1e-6f));
    CHECK(near(wall.axes[0].z, 1, 1e-6f) && near(wall.axes[1].y, 1, 1e-6f) && near(wall.axes[2].x, -1, 1e-6f));
    CHECK(near(wall.half.x, .1f, 1e-6f) && near(wall.half.y, 4, 1e-6f) && near(wall.half.z, 2.1f, 1e-6f));
    // PAL Chapter3_1's "ghost_wall_1" (campaign-states ch5.p2s: body at (41.875, 3.5, -19.625), first column
    // (0.99983, 0, 0.01818)) on the nearest edge of its cell, (41.75, 0, -12.75) .. (42, 0, -26.5)
    hm->AddGhostWall({41.75f, 0, -12.75f}, {42, 0, -26.5f}, {42.75f, -.137903f, -21.5f});
    const auto& pal = hm->GhostWalls()[1];
    CHECK(near(pal.centre.x, 41.875f, 1e-4f) && near(pal.centre.z, -19.625f, 1e-4f));
    CHECK(near(pal.axes[0].x, .9998348f, 1e-5f) && near(pal.axes[0].z, .0181788f, 1e-5f));
    LevelHavokShape sphere;
    sphere.type = 1;
    sphere.radius = .05f;
    const BodyHull hull(sphere);
    std::vector<CHavokManager::BodyContact> contacts;
    // falling towards the wall's face (z 0.1, + 0.06 rounding) from z 0.3
    hm->SweepGhostWalls(hull, scene::PoseMatrix({0, 0, 0, 1}, {1, 1, .3f}), {}, {0, 0, -10}, {}, .02f, contacts);
    CHECK(contacts.size() == 1 && near(contacts[0].normal.z, 1, 1e-5f) && near(contacts[0].separation, .14f, 1e-4f));
    // inside, nearer the -z face; beyond the end or over the top: nothing
    contacts.clear();
    hm->SweepGhostWalls(hull, scene::PoseMatrix({0, 0, 0, 1}, {1, 1, -.05f}), {}, {}, {}, .02f, contacts);
    CHECK(contacts.size() == 1 && near(contacts[0].normal.z, -1, 1e-5f) && near(contacts[0].separation, -.11f, 1e-4f));
    contacts.clear();
    hm->SweepGhostWalls(hull, scene::PoseMatrix({0, 0, 0, 1}, {6.5f, 1, .3f}), {}, {0, 0, -10}, {}, .02f, contacts);
    hm->SweepGhostWalls(hull, scene::PoseMatrix({0, 0, 0, 1}, {1, 7.7f, .3f}), {}, {0, 0, -10}, {}, .02f, contacts);
    CHECK(contacts.empty());
    // a free body thrown at it stops in front of it; a grenade's sphere (filter in the walls' group) passes
    for (const bool grenade : {false, true}) {
        CRagdoll body;
        if (grenade) body.LoadProjectile({1, 1, 1}, {0, 0, -5});
        else {
            CHECK(body.LoadBody(sphere, 1, scene::PoseMatrix({0, 0, 0, 1}, {1, 1, 1})));
            body.motion.front().linear = {0, 0, -5};
            body.Wake();
        }
        for (int i = 0; i < 25; ++i) body.Step(*hm);
        const float z = body.motion.front().world.Translation().z;
        CHECK(grenade ? z < -1 : z > .1f);
    }
    // the descriptors' mass tag (CreateHKFromDescriptor 0x187888)
    CHECK(CHavokManager::CollidesWithGhostWalls(12) && CHavokManager::CollidesWithGhostWalls(5.123f));
    CHECK(!CHavokManager::CollidesWithGhostWalls(5.153f) && !CHavokManager::CollidesWithGhostWalls(.153f));
    // removed by its key (within 0.0001 on each axis), the first match from the head
    hm->RemoveGhostWall({2.00005f, .1f, .05f});
    CHECK(hm->GhostWalls().size() == 1 && near(hm->GhostWalls()[0].centre.x, 41.875f, 1e-4f));
    hm->RemoveGhostWall({42.75f, -.1f, -21.5f});
    CHECK(hm->GhostWalls().size() == 1);
    hm->Reset();
    CHECK(hm->GhostWalls().empty());
}

// UpdateDeathShapes 0x18e1b0: rays through the lower arms and legs push a fresh ragdoll's bodies out of the level.
static void testDeathShapes() {
    auto* hm = CHavokManager::Get();
    hm->Reset();
    // a wall in the plane x = 0.2 facing -x and +x, 4 m square
    LevelCollision wall;
    wall.vertices = {{.2f, -2, -2}, {.2f, 2, -2}, {.2f, 2, 2}, {.2f, -2, 2}};
    wall.triangles = {{{0, 1, 2}, 0}, {{0, 2, 3}, 0}};
    hm->Setup(wall);
    ZeroWorld world;
    scene::AnimationSet set;
    CSoldier soldier;
    soldier.world = &world;
    soldier.set = &set;
    soldier.node = world.NewObject();
    LevelData level;
    auto& shape = level.havokShapes.emplace_back();
    shape.type = 1;
    shape.radius = .05f;
    for (const char* bone : {"sld1_ct_lf_ulna", "sld1_ct_rt_ulna", "sld1_ct_cerv"}) {
        world.Attach(world.NewObject(CalcStrID(bone)), soldier.node);
        auto& body = level.havokBodies.emplace_back();
        body.objectCrc = CalcStrID((std::string("rb_") + bone).c_str());
        body.mass = 1;
        body.shapes.push_back(shape.nameCrc);
        level.ragdoll.bodies.push_back(level.havokBodies.size() - 1);
    }
    auto& rig = soldier.ragdoll;
    CHECK(rig.LoadSetup(soldier, level));
    auto start = [&] {
        rig.SetRBToBones(world);
        rig.motion[0].world = scene::PoseMatrix({0, 0, 0, 1}, {.1f, 1, 0});  // the left ulna: ray x -0.15 .. 0.36
        rig.motion[1].world = scene::PoseMatrix({0, 0, 0, 1}, {.4f, 1, 0});  // the right ulna: ray x 0.65 .. 0.14
        rig.motion[2].world = scene::PoseMatrix({0, 0, 0, 1}, {.1f, 1.5f, 0});  // no ray
        hm->AdvanceWorld(.02f);  // the frame's ray result starts again
    };
    start();
    rig.UpdateDeathShapes(*hm, .02f);
    // the left ulna's hit at 0.35 / 0.51 of its ray, normal -x (towards the start): moved 0.8 x (1 - 0.35) back.
    // The right ulna's hit lies at 0.45 / 0.51, past the fraction the call's shared result holds: no move.
    CHECK(near(rig.motion[0].world.Translation().x, .1f - .8f * (1 - .35f), 1e-4f));
    CHECK(near(rig.motion[1].world.Translation().x, .4f, 1e-6f) && near(rig.motion[2].world.Translation().x, .1f, 1e-6f));
    CHECK(near(rig.Age(), .02f, 1e-6f));
    // the next frame's result is fresh: the right ulna moves 0.8 x (1 - 0.45) along +x
    hm->AdvanceWorld(.02f);
    rig.UpdateDeathShapes(*hm, .02f);
    CHECK(near(rig.motion[1].world.Translation().x, .4f + .8f * (1 - .45f), 1e-4f));
    // only during the first second after activation (Setup 0x14ba08 restarts the clock)
    start();
    rig.UpdateDeathShapes(*hm, 1.01f);
    CHECK(near(rig.motion[0].world.Translation().x, .1f, 1e-6f));
    start();
    rig.UpdateDeathShapes(*hm, 1);
    CHECK(rig.motion[0].world.Translation().x < 0);
    // the wall's triangles face +x: with its joint's other body on that side the arm has slipped through as a whole,
    // and the push would press it in deeper
    auto& joint = level.ragdoll.joints.emplace_back();
    joint.hinge = true;
    joint.a.body = 2;
    joint.b.body = 0;
    joint.a.axis = joint.b.axis = {1, 0, 0};
    joint.a.plane = joint.b.plane = {0, 1, 0};
    CHECK(rig.LoadSetup(soldier, level));
    for (float other : {.3f, .1f}) {
        start();
        rig.motion[2].world = scene::PoseMatrix({0, 0, 0, 1}, {other, 1, 0});
        rig.UpdateDeathShapes(*hm, .02f);
        CHECK((rig.motion[0].world.Translation().x < 0) == (other < .2f));
    }
    hm->Reset();
}

// The bodies of a fallen man between their joints: through a thin surface, over an edge, through a board, wrenched
// past a joint's stop.
static void testLimbs() {
    auto* hm = CHavokManager::Get();
    hm->Reset();
    // a platform at y 0 for x <= 0 and a floor 1 m below
    LevelCollision mesh;
    mesh.vertices = {{-5, 0, -5}, {-5, 0, 5}, {0, 0, 5}, {0, 0, -5}, {-5, -1, -5}, {-5, -1, 5}, {5, -1, 5}, {5, -1, -5}};
    mesh.triangles = {{{0, 1, 2}, 0}, {{0, 2, 3}, 0}, {{4, 5, 6}, 0}, {{4, 6, 7}, 0}};
    hm->Setup(mesh);
    LevelHavokShape box;
    box.type = 0;
    box.halfExtents = {.2f, .1f, .1f};
    const BodyHull hull(box);
    CHavokManager::Surroundings around;
    CHavokManager::Surroundings::Near close;
    hm->GatherMesh({-4, -3, -4}, {4, 3, 4}, &around);
    around.Find({-4, -3, -4}, {4, 3, 4}, &close);
    CHECK(close.known && close.count == 4);
    const auto sweep = [&](const scene::Mat4& at, bool limb) {
        const scene::Vec3 middle = at.Translation();
        std::vector<CHavokManager::BodyContact> contacts;
        hm->SweepBody(hull, at, {}, {}, {}, .02f, contacts, &close, limb ? &middle : nullptr);
        return contacts;
    };
    {
        // Pressed through the platform: a vertex 5 cm under it touches nothing. A limb's go back up.
        const auto at = scene::PoseMatrix({0, 0, 0, 1}, {-2, .05f, 0});
        CHECK(sweep(at, false).empty());
        const auto contacts = sweep(at, true);
        CHECK(contacts.size() == 4);
        for (const auto& c : contacts)
            CHECK(near(c.normal.y, 1) && near(c.separation, -.02f) && near(c.offset.y, -.1f));
    }
    {
        // Bent over the edge: the end beyond it has no surface over it. The limb rests where it crosses the platform.
        const float half = scene::det::kPi / 8;
        const auto at = scene::PoseMatrix({0, 0, -std::sin(half), std::cos(half)}, {-.05f, .08f, 0});
        CHECK(sweep(at, false).empty());
        const auto contacts = sweep(at, true);
        CHECK(contacts.size() == 2);
        for (const auto& c : contacts)
            CHECK(near(c.normal.y, 1) && c.separation == 0 && near(c.offset.y, -.08f) && c.offset.x < .05f);
    }
    for (bool limb : {false, true}) {
        // A fall of 80 cm in one step ends between the two surfaces. A limb goes back onto the first and keeps its way
        // along it.
        CRagdoll::Part part;
        CRagdoll::Motion m;
        m.world = scene::PoseMatrix({0, 0, 0, 1}, {-2, .5f, 0});
        m.linear = {1, -40, 0};
        const auto start = m.world;
        m.Integrate(part, .02f);
        CHECK(m.RestartSweep(part, start, .02f, *hm, hull, .02f, &close, limb) == 1);
        CHECK(near(m.world.Translation().x, -1.98f) && near(m.world.Translation().y, limb ? .091f : -.3f, 1e-4f));
        CHECK(m.linear.x == 1 && m.linear.y == (limb ? 0 : -40));
    }
    {
        // A board 10 cm thick: a vertex leaves by its own nearest face, a limb's by the one next to the limb's centre.
        BodyHull::Primitive board;
        board.half = {.05f, 1, 1};
        const scene::Vec3 centre{-.2f, 0, 0};
        scene::Vec3 normal;
        float separation = 0;
        CHECK(PrimitiveContact(board, {}, {.03f, 0, 0}, {}, 0, &normal, &separation));
        CHECK(near(normal.x, 1) && near(separation, -.02f));
        CHECK(PrimitiveContact(board, {}, {.03f, 0, 0}, {}, 0, &normal, &separation, &centre));
        CHECK(near(normal.x, -1) && near(separation, -.08f));
        // once through, the limb may come back
        CHECK(PrimitiveContact(board, {}, {.1f, 0, 0}, {-.2f, 0, 0}, 0, &normal, &separation) && near(normal.x, 1));
        CHECK(!PrimitiveContact(board, {}, {.1f, 0, 0}, {-.2f, 0, 0}, 0, &normal, &separation, &centre));
        const PlacedPrimitive placed(board, {});
        CHECK(placed.Apart({.4f, 0, 0}, .3f) && !placed.Apart({.4f, 0, 0}, .36f));
        // the same for a convex piece (its own radius 0.05)
        board.type = 3;
        board.planes = {{1, 0, 0, 0}, {-1, 0, 0, 0}, {0, 1, 0, -1}, {0, -1, 0, -1}, {0, 0, 1, -1}, {0, 0, -1, -1}};
        CHECK(PrimitiveContact(board, {}, {.03f, 0, 0}, {}, 0, &normal, &separation) && near(normal.x, 1));
        CHECK(PrimitiveContact(board, {}, {.03f, 0, 0}, {}, 0, &normal, &separation, &centre));
        CHECK(near(normal.x, -1) && near(separation, -.08f));
        CHECK(!PrimitiveContact(board, {}, {.1f, 0, 0}, {-.2f, 0, 0}, 0, &normal, &separation, &centre));
    }
    {
        LevelRagdoll::Joint joint;
        joint.hinge = true;
        joint.a.axis = joint.b.axis = {1, 0, 0};
        joint.a.plane = joint.b.plane = {0, 1, 0};
        joint.hingeAngle = {-2, 0};
        CRagdoll::Part part;
        part.inverseInertia = {1, 1, 1};
        const auto turned = [&](scene::Vec3 axis, float angle, bool relax) {
            CRagdoll::Motion a, b;
            axis = axis * std::sin(angle / 2);
            a.world = scene::PoseMatrix({axis.x, axis.y, axis.z, std::cos(angle / 2)}, {});
            CRagdoll::AngularLimits limits(joint, part, a, part, b, .1f, .5f);
            limits.Solve(a, b);
            const auto speed = a.angular - b.angular;
            if (!relax) return speed;
            limits.Relax();
            limits.Solve(a, b);
            return a.angular - b.angular;
        };
        // the axes 150 degrees apart: the shortest way back, and no turn about the hinge's own axis
        const float apart = 150 * scene::det::kPi / 180;
        auto speed = turned({0, 0, 1}, apart, false);
        CHECK(near(speed.x, 0, 1e-4f) && near(speed.y, 0, 1e-4f) && near(speed.z, -apart * 5, 1e-3f));
        // half a radian past the stop at 0, and 2.5 past it, where the other stop is nearer
        speed = turned({1, 0, 0}, .5f, false);
        CHECK(near(speed.x, -2.5f, 1e-4f));
        speed = turned({1, 0, 0}, 2.5f, false);
        CHECK(near(speed.x, (2 * scene::det::kPi - 4.5f) * 5, 1e-3f));
        // afterwards the speed of the correction goes again
        speed = turned({1, 0, 0}, .5f, true);
        CHECK(near(speed.x, 0, 1e-5f));
        speed = turned({0, 0, 1}, apart, true);
        CHECK(near(speed.z, 0, 1e-4f));
    }
    hm->Reset();
}

static void testCharacterBoxes() {
    auto* hm = CHavokManager::Get();
    hm->Reset();
    const int box = hm->CreateKeyFramedCharacterBox(.15f, {0, 1.65f, 0}, {0, 0, 0});
    CHECK(box == 0);
    // Compare the translation-only path with the general hull, including
    // starts inside, endpoint ties, parallel rays and a moved box.
    std::vector<BodyHull::Primitive> reference(1);
    reference[0].half = {.15f, 1.65f / 2.2f, .15f};
    for (scene::Vec3 centre : {scene::Vec3{32.375f, -3.125f, 19}, scene::Vec3{0, .825f, 0}}) {
        hm->SetCharacterBoxPosition(box, centre);
        const auto pose = scene::PoseMatrix({0, 0, 0, 1}, centre);
        for (float x : {-1.f, -.15f, 0.f, .15f, 1.f})
            for (float y : {-2.f, 0.f, .75f, 2.f})
                for (float z : {-1.f, 0.f, .15f, 1.f}) {
                    const auto from = centre + scene::Vec3{x, y, z};
                    for (auto to : {centre, centre + scene::Vec3{x, -y, z}, centre + scene::Vec3{.15f, 0, 0}}) {
                        CHavokManager::RayHit expected, actual;
                        const bool hit = CHavokManager::CastHull(reference, pose, from, to, &expected);
                        CHECK(hm->CastWorld(from, to, &actual) == hit);
                        CHECK(actual.fraction == expected.fraction && actual.normal.x == expected.normal.x &&
                              actual.normal.y == expected.normal.y && actual.normal.z == expected.normal.z);
                        if (hit) CHECK(actual.object && actual.userData == 0 && actual.body == -1 && actual.triangle == -1);
                    }
                }
    }
    LevelHavokShape sphere;
    sphere.type = 1;
    sphere.radius = .05f;
    const BodyHull hull(sphere);
    std::vector<CHavokManager::BodyContact> contacts;
    // falling onto the top face (half height 0.75 at the centre 0.825: top 1.575, + 0.06 rounding)
    hm->SweepCharacterBoxes(hull, scene::PoseMatrix({0, 0, 0, 1}, {0, 1.7f, 0}), {}, {0, -10, 0}, {}, .02f, contacts);
    CHECK(contacts.size() == 1 && near(contacts[0].normal.y, 1, 1e-5f) && near(contacts[0].separation, .065f, 1e-4f));
    // inside, nearest the +x face
    contacts.clear();
    hm->SweepCharacterBoxes(hull, scene::PoseMatrix({0, 0, 0, 1}, {.12f, 1, 0}), {}, {}, {}, .02f, contacts);
    CHECK(contacts.size() == 1 && near(contacts[0].normal.x, 1, 1e-5f) && near(contacts[0].separation, -.09f, 1e-4f));
    // moving away or passing beside: nothing
    contacts.clear();
    hm->SweepCharacterBoxes(hull, scene::PoseMatrix({0, 0, 0, 1}, {0, 1.7f, 0}), {}, {0, 10, 0}, {}, .02f, contacts);
    hm->SweepCharacterBoxes(hull, scene::PoseMatrix({0, 0, 0, 1}, {.5f, 1, 0}), {}, {0, -10, 0}, {}, .02f, contacts);
    CHECK(contacts.empty());
    // the key-framed body moves (setPosition), and a removed box is gone; its slot is reused
    hm->SetCharacterBoxPosition(box, {.5f, .825f, 0});
    hm->SweepCharacterBoxes(hull, scene::PoseMatrix({0, 0, 0, 1}, {.5f, 1, 0}), {}, {}, {}, .02f, contacts);
    CHECK(contacts.size() == 1);
    hm->RemoveCharacterBox(box);
    contacts.clear();
    hm->SweepCharacterBoxes(hull, scene::PoseMatrix({0, 0, 0, 1}, {.5f, 1, 0}), {}, {}, {}, .02f, contacts);
    CHECK(contacts.empty() && hm->CreateKeyFramedCharacterBox(.15f, {0, 2, 0}, {0, 0, 0}) == 0);
    hm->Reset();
}

static void testVehicleWheels() {
    auto* physics = CHavokManager::Get();
    physics->Reset();
    ZeroWorld world;
    const int root = world.NewObject();
    int left[6];
    for (int axle = 0; axle < 6; ++axle) {
        for (auto side : {"ltwheel", "rtwheel"}) {
            const int wheel = world.NewObject(CalcStrID((side + std::to_string(axle)).c_str()));
            world.Attach(wheel, root);
            world.NodeAt(wheel).dims[1] = .5f;
            if (*side == 'l') left[axle] = wheel;
        }
    }
    VehicleWheels wheels;
    for (const std::string type : {"technical", "truck_m923", "tank_bmp", "train"}) {
        world.SetLocal(root, {});
        for (int n : left) world.SetLocal(n, {});
        wheels.Bind(world, root, type);
        scene::Mat4 motion;
        motion.m[3][0] = .5f;
        CHECK(near(wheels.KeyFrame({}, motion, false).m[3][0], .1f));
        CHECK(near(wheels.KeyFrame({}, motion, true).m[3][0], .5f));
        world.SetLocal(root, motion);
        wheels.Update(world, root, {}, -.04638967f, 1.f / 30);
        const bool steer = type == "technical" || type == "truck_m923";
        const auto& front = world.World(left[0]);
        CHECK(near(front.m[0][1], -std::sin(1.f)));
        CHECK(near(front.m[2][0], steer ? std::sin(.04638967f) : 0));
        CHECK(near(world.World(left[1]).m[2][0], 0));
        if (type == "tank_bmp") CHECK(near(world.World(left[5]).m[0][1], -std::sin(1.f)));
        world.SetLocal(root, {});
        wheels.Update(world, root, motion, 0, 1.f / 30);
        CHECK(near(world.World(left[0]).m[0][1], 0));
    }
    // Chapter 7 opening, vblanks 204543..44. Resolve the recorded
    // longitudinal motion along +X. The tire radius is the mesh extent.
    world.NodeAt(left[0]).dims[1] = .48185f;
    wheels.Bind(world, root, "technical");
    scene::Mat4 target;
    target.m[3][0] = -70.7488937f - (-71.2244797f);
    const auto pose = wheels.KeyFrame({}, target, false);
    world.SetLocal(root, pose);
    wheels.Update(world, root, {}, 0, .022f);
    const auto row = world.World(left[0]).Row(0);
    CHECK(near(std::atan2(-row.y, row.x), 5.4774804f - 5.3472290f, .0001f));
    // The port: parked (the same body and steering as the last placement), the wheels are placed on every other
    // update and keep their last contact in between.
    const scene::Mat4 identity{};
    const auto placedWheel = world.NodeAt(left[0]).local;
    auto wheelIs = [&](const scene::Mat4& m) { return std::memcmp(&world.NodeAt(left[0]).local, &m, sizeof m) == 0; };
    world.SetLocal(left[0], identity);
    wheels.Update(world, root, pose, 0, .022f);
    CHECK(wheelIs(identity));
    wheels.Update(world, root, pose, 0, .022f);
    CHECK(wheelIs(placedWheel));
    world.SetLocal(left[0], identity);
    wheels.Update(world, root, pose, .1f, .022f);  // steering moved: placed now
    CHECK(!wheelIs(identity));

    // Compressed steering is applied one update later. An omitted
    // channel keeps its previous target while the angle catches up.
    CVehicle vehicle;
    vehicle.world = &world;
    vehicle.node = root;
    vehicle.BindVehicleParts("technical");
    CBitStream stream(16);
    stream.WriteBits(0x46565354, 32);
    stream.WriteBits(3, 16);
    stream.WriteBit(true);
    stream.WriteBits(0x3e800000, 32);  // 0.25 radians
    stream.WriteBits(0, 8);
    ZeroFile::AddMemFiles({{CalcLowerCRC("steer"), stream.Data().data(), stream.Data().size()}}, &stream);
    vehicle.moves.push_back({0, {}, "steer"});
    for (int i = 0; i < 3; ++i) {
        vehicle.Update(1.f / 30);
        CHECK(near(world.World(left[0]).m[2][0], -std::sin(i * .8f / 30)));
        CHECK(near(world.World(left[1]).m[2][0], 0));
    }
    ZeroFile::DelMemFiles(&stream);
}

// CFCamMisc, CCamAngControl, the video camera's projection / view (values of the PCSX2 captures: m1_500's projection,
// mout1_start's event camera matrix and XBVideo+0x50 view), camera.ini's token reader, the level paths
// CHavokUtils::CastRay over a synthetic level mesh: a floor at y 0 (material class 4), a shoot-through pane (class 0xb)
// at y 2, a pane of class 0xe at y 1
static void testPhysics() {
    {
        CRagdoll::Part part;
        part.linearDamping = .1f;
        part.angularDamping = .5f;
        CRagdoll::Motion m;
        m.linear = {1, -2, 3};
        m.angular = {-2, 4, 5};
        m.ApplyForces(part, .02f);
        CHECK(m.linear.y == -2 && m.angular.x == -2);
        part.mass = 2;
        m.ApplyForces(part, 0);
        CHECK(m.linear.y == -2 && m.angular.z == 5);
        m.ApplyForces(part, .02f);
        CHECK(near(m.linear.y, -2.17564f, 1e-6f));
        CHECK(near(m.linear.x, .998f) && near(m.linear.z, 2.994f));
        CHECK(near(m.angular.x, -1.98f) && near(m.angular.y, 3.96f) && near(m.angular.z, 4.95f));
        CHECK(m.world.Translation().y == 0 && m.world.Row(0).x == 1);
        part.linearDamping = part.angularDamping = 60;
        m.ApplyForces(part, .02f);
        CHECK(Dot(m.linear, m.linear) == 0 && Dot(m.angular, m.angular) == 0);
    }
    {
        CRagdoll::Part part;
        part.localCentre = {1, 0, 0};
        CRagdoll::Motion m;
        m.linear = {1, -2, 3};
        m.angular = {0, 0, 4};
        m.Integrate(part, 0);
        CHECK(m.world.Row(0).x == 1 && m.world.Translation().x == 0);
        m.Integrate(part, .25f);
        CHECK(near(m.world.Row(0).x, .6f, 1e-6f) && near(m.world.Row(0).y, .8f, 1e-6f));
        CHECK(near(m.world.Translation().x, .65f, 1e-6f) && near(m.world.Translation().y, -1.3f, 1e-6f));
        m.angular = {8, 0, 0};
        m.Integrate(part, .25f);
        CHECK(near(m.world.Row(0).z, .8f, 1e-6f) && near(m.world.Row(2).y, -1, 1e-6f));
        m.angular = {};
        m.Integrate(part, .5f);
        const auto centre = TransformPoint(part.localCentre, m.world);
        CHECK(near(centre.x, 2, 1e-6f) && near(centre.y, -2, 1e-6f) && near(centre.z, 3, 1e-6f));
        m.angular = {3, -5, 9};
        for (int i = 0; i < 1000; ++i) m.Integrate(part, .02f);
        CHECK(near(Dot(Cross(m.world.Row(0), m.world.Row(1)), m.world.Row(2)), 1, 1e-5f));
    }
    {
        CRagdoll::Part part;
        part.mass = 2;
        part.friction = .5f;
        part.inverseInertia = {1, 2, 3};
        CRagdoll::Motion m;
        m.linear = {3, -2, 4};
        CHavokManager::BodyContact floor{{}, {0, 1, 0}, 0};
        CRagdoll::Contact slide(part, m, floor, .02f, 1);
        CHECK(!slide.SupportsWeight());
        slide.Solve(m);
        CHECK(slide.SupportsWeight());
        CHECK(near(m.linear.x, 2.4f) && near(m.linear.y, 0) && near(m.linear.z, 3.2f));
        slide.Solve(m);
        CHECK(near(m.linear.x, 2.4f) && near(m.linear.z, 3.2f));
        // Lifting the part removes both the load and its entire friction impulse.
        m.linear.y += 3;
        slide.Solve(m);
        CHECK(near(m.linear.x, 3) && near(m.linear.y, 1) && near(m.linear.z, 4));
        CHECK(!slide.SupportsWeight());
        auto lateral = m;
        CHavokManager::BodyContact wall{{}, {-1, 0, 0}, 0};
        CRagdoll::Contact side(part, lateral, wall, .02f, 1);
        side.Solve(lateral);
        CHECK(near(lateral.linear.x, 0) && !side.SupportsWeight());
        m.linear = {.25f, -2, 0};
        floor.separation = .125f;
        CRagdoll::Contact(part, m, floor, .125f, .5f).Solve(m);
        CHECK(near(m.linear.x, 0) && near(m.linear.y, -1));
        floor.separation = -.125f;
        floor.offset = {1, 0, 0};
        CRagdoll::Contact(part, m, floor, .125f, .5f).Solve(m);
        CHECK(near(m.linear.y + m.angular.z, .5f) && near(m.angular.z, 9.f / 7));
        CRagdoll::Contact(part, m, floor, 0, 1).Solve(m);
        CHECK(near(m.angular.z, 9.f / 7));

        // A single contact below the centre has independent X and Z
        // responses of 3.5 and 1.5. Both should stick in one pass.
        floor = {{0, -1, 0}, {0, 1, 0}, 0};
        m = {};
        m.linear = {.35f, -2, .15f};
        CRagdoll::Contact stick(part, m, floor, .02f, 1);
        stick.Solve(m);
        CHECK(near(m.linear.x, .3f) && near(m.linear.z, .1f));
        CHECK(near(m.angular.z, -.3f) && near(m.angular.x, .1f));
        stick.Solve(m);
        CHECK(near(m.linear.x + m.angular.z, 0) && near(m.linear.z - m.angular.x, 0));
        m.linear.y += 3;
        stick.Solve(m);
        CHECK(near(m.linear.x, .35f) && near(m.linear.z, .15f));
        CHECK(near(m.angular.x, 0) && near(m.angular.z, 0));

        // A diagonal lever couples X and Z through rotation about Y.
        // An X impulse alone cancels both components at the contact.
        floor.offset = {1, 0, 1};
        m = {};
        m.linear = {.25f, -2, -.2f};
        CRagdoll::Contact(part, m, floor, .02f, 1).Solve(m);
        CHECK(near(m.linear.x, .2f) && near(m.linear.z, -.2f) && near(m.angular.y, -.2f));

        // Along the heavier axis the available impulse is 2. A step
        // scaled by the lighter axis would use only 4 / 3.5.
        floor.offset = {0, -1, 0};
        m = {};
        m.linear = {0, -2, 4};
        CRagdoll::Contact loaded(part, m, floor, .02f, 1);
        loaded.Solve(m);
        CHECK(near(m.linear.z, 3) && near(m.angular.x, 2));
        loaded.Solve(m);
        CHECK(near(m.linear.z, 3) && near(m.angular.x, 2));
        m.linear.y += 3;
        loaded.Solve(m);
        CHECK(near(m.linear.z, 4) && near(m.angular.x, 0));

        // Above the friction limit the first impulse follows the slip
        // direction even with unequal effective masses.
        floor.offset = {0, -1, 0};
        m = {};
        m.linear = {6, -2, 8};
        CRagdoll::Contact(part, m, floor, .02f, 1).Solve(m);
        CHECK(near(m.linear.x, 5.4f) && near(m.linear.z, 7.2f));
    }
    {
        CRagdoll::Part a, b;
        a.inverseInertia = {2, 1, 1};
        b.inverseInertia = {1, 1, 1};
        CRagdoll::Motion ma, mb;
        const auto target = scene::PoseMatrix({std::sin(.2f), 0, 0, std::cos(.2f)}, {});
        // 0.4 rad error, J = 0.4 - (1 + 0.25) * 3J.
        CRagdoll::AngularDrive spring(target, a, ma, b, mb, .25f, 4, 4, 10);
        spring.Solve(ma, mb);
        CHECK(near(ma.angular.x, .8f / 4.75f) && near(mb.angular.x, -.4f / 4.75f));
        spring.Solve(ma, mb);
        CHECK(near(ma.angular.x - mb.angular.x, 1.2f / 4.75f));

        // Rotate both frames. Local X now points along world Y.
        ma = mb = {};
        ma.world = mb.world = scene::PoseMatrix({0, 0, std::sqrt(.5f), std::sqrt(.5f)}, {});
        CRagdoll::AngularDrive capped(target, a, ma, b, mb, .1f, 100, 1, 2);
        for (int pass = 0; pass < 8; ++pass) capped.Solve(ma, mb);
        CHECK(near(ma.angular.y, .4f) && near(mb.angular.y, -.2f));
        CHECK(near(ma.angular.x, 0) && near(ma.angular.z, 0));
        ma.angular.y += 10;
        capped.Solve(ma, mb);
        CHECK(near(ma.angular.y, 9.6f) && near(mb.angular.y, .2f));

        ma = mb = {};
        ma.angular.z = 3;
        CRagdoll::AngularDrive({}, a, ma, b, mb, .25f, 0, 4, 10).Solve(ma, mb);
        CHECK(near(ma.angular.z, 2) && near(mb.angular.z, 1));
        CRagdoll::AngularDrive(target, a, ma, b, mb, 0, 10, 4, 10).Solve(ma, mb);
        CHECK(near(ma.angular.x, 0) && near(ma.angular.z, 2));
    }
    {
        DoorSpring door;
        door.axis = {0, 1, 0};
        door.pivot = {2, 0, 0};
        door.attachment = {3, 0, 0};
        door.target = {2, 0, -1};
        door.inertia = 1;
        door.minTurn = -.5f;
        door.maxTurn = .25f;
        CHECK(near(door.Step(.02f).Translation().z, 0));
        door.strength = 1000;
        for (int i = 0; i < 5; ++i) door.Step(.02f);
        CHECK(near(door.turn, .25f) && near(door.speed, 0));
        const auto pose = door.Step(.02f);
        const auto fixed = TransformPoint(door.pivot, pose);
        CHECK(near(fixed.x, 2) && near(fixed.z, 0));
        CHECK(near(TransformPoint(door.attachment, pose).z, -std::sin(.25f)));
        door.target.z = 1;
        for (int i = 0; i < 5; ++i) door.Step(.02f);
        CHECK(near(door.turn, -.5f) && near(door.speed, 0));
    }
    {
        LevelRagdoll::Joint joint;
        joint.hinge = true;
        joint.a.axis = joint.b.axis = {1, 0, 0};
        joint.a.plane = joint.b.plane = {0, 1, 0};
        joint.hingeAngle = {-.5f, .25f};
        CRagdoll::Part a, b;
        a.inverseInertia = {2, 1, 1};
        b.inverseInertia = {1, 1, 1};
        CRagdoll::Motion ma, mb;
        const auto orientation = CRagdoll::CarryOrientation(joint.a, {});
        CHECK(near(TransformVector(joint.a.axis, orientation).x, -1));
        CHECK(near(TransformVector(joint.a.plane, orientation).z, -1));
        // At -0.4 rad, driving to -0.5 must leave both cross-axis
        // velocities alone, even after repeated joint passes.
        ma.world = scene::PoseMatrix({-std::sin(.2f), 0, 0, std::cos(.2f)}, {});
        ma.angular = {0, 2, -4};
        CRagdoll::AngularDrive flex(joint, -.5f, a, ma, b, mb, .25f, 4, 4);
        for (int pass = 0; pass < 12; ++pass) flex.Solve(ma, mb);
        CHECK(near(ma.angular.x, -.2f / 4.75f) && near(mb.angular.x, .1f / 4.75f));
        CHECK(near(ma.angular.y, 2) && near(ma.angular.z, -4));
        ma = mb = {};
        CRagdoll::AngularDrive scaled(joint, -.3f, a, ma, b, mb, .25f, 4, 4);
        scaled.ScaleByInertia();
        scaled.Solve(ma, mb);
        CHECK(near(ma.angular.x - mb.angular.x, -.3f / 2.25f));
        ma = mb = {};
        ma.angular = {4, 2, -4};
        CRagdoll::AngularLimits hinge(joint, a, ma, b, mb, .25f, .5f);
        hinge.Solve(ma, mb);
        CHECK(near(ma.angular.x, 2) && near(mb.angular.x, 1));
        CHECK(near(ma.angular.y, 1) && near(mb.angular.y, 1));
        CHECK(near(ma.angular.z, -2) && near(mb.angular.z, -2));
        // An opposing impulse from the floor unloads the upper stop.
        ma.angular.x -= 5;
        hinge.Solve(ma, mb);
        CHECK(near(ma.angular.x, -1) && near(mb.angular.x, 0));
        ma.angular.x -= 3;
        hinge.Solve(ma, mb);
        CHECK(near(ma.angular.x - mb.angular.x, -2));

        // Misaligned elbow with free spin around the upper arm (A) axis.
        // Correct the tilt without transferring any of that spin.
        ma = {};
        mb = {};
        ma.angular = {.5f, 0, 0};
        mb.world = scene::PoseMatrix({0, 0, std::sin(.1f), std::cos(.1f)}, {});
        CRagdoll::AngularLimits tilted(joint, a, ma, b, mb, .25f, .5f);
        tilted.Solve(ma, mb);
        CHECK(near(ma.angular.x, .5f) && near(mb.angular.x, 0));
        CHECK(near(ma.angular.y, 0) && near(mb.angular.y, 0));
        CHECK(near(ma.angular.z - mb.angular.z, .4f));

        joint.hinge = false;
        joint.a.plane = joint.b.plane = {0, 0, 1};
        joint.cone = {-.2f, .6f};
        joint.plane = {-.1f, .3f};
        joint.twist = {-.25f, .25f};
        ma = {};
        mb = {};
        ma.angular = {3, -3, -3};
        CRagdoll::AngularLimits swing(joint, a, ma, b, mb, 1, .5f);
        for (int pass = 0; pass < 5; ++pass) swing.Solve(ma, mb);
        CHECK(near(ma.angular.z - mb.angular.z, -.2f));
        CHECK(near(ma.angular.y - mb.angular.y, -.3f));
        const auto twist = scene::Vec3{std::cos(.1f), std::sin(.1f), 0};
        CHECK(near(Dot(ma.angular - mb.angular, twist), .25f));

        // A pre-existing violation recovers half the angular error this step.
        ma = {};
        mb = {};
        ma.world = scene::PoseMatrix({0, 0, std::sin(.4f), std::cos(.4f)}, {});
        CRagdoll::AngularLimits outside(joint, a, ma, b, mb, .25f, .5f);
        outside.Solve(ma, mb);
        CHECK(near(ma.angular.z - mb.angular.z, -.4f));
    }
    {
        // A rotated asymmetric part with an off-centre pivot. Solve all three components
        // together, including a nonzero positional correction and initial spin.
        CRagdoll::Part a, b;
        a.mass = 2;
        b.mass = 5;
        a.localCentre = {.25f, 0, 0};
        a.inverseInertia = {1, 2, 3};
        b.inverseInertia = {2, 1, 4};
        CRagdoll::Motion ma, mb;
        ma.world.m[0][0] = ma.world.m[1][1] = 0;
        ma.world.m[0][1] = 1;
        ma.world.m[1][0] = -1;
        mb.world.m[3][0] = -1;
        ma.linear = {0, 1, 2};
        mb.linear = {1, 0, 0};
        mb.angular = {1, 2, 0};
        const scene::Vec3 pa{.75f, 1, .25f}, pb{0, .5f, .25f};
        CRagdoll::Pivot pivot(a, ma, pa, b, mb, pb, 4);
        for (int pass = 0; pass < 2; ++pass) {
            pivot.Solve(ma, mb);
            const auto speed = ma.linear + Cross(ma.angular, {-1, .5f, .25f}) - mb.linear - Cross(mb.angular, pb);
            CHECK(near(speed.x, 0) && near(speed.y, -1) && near(speed.z, 0));
            const auto momentum = ma.linear * a.mass + mb.linear * b.mass;
            CHECK(near(momentum.x, 5) && near(momentum.y, 2) && near(momentum.z, 4));
            const auto torque = Cross(scene::Vec3{-1, .5f, .25f}, (ma.linear - scene::Vec3{0, 1, 2}) * a.mass);
            CHECK(near(ma.angular.x, torque.x * 2) && near(ma.angular.y, torque.y) && near(ma.angular.z, torque.z * 3));
        }
        CRagdoll::Pivot fixed({}, ma, pa, {}, mb, pb, 4);
        const auto v = ma.linear;
        fixed.Solve(ma, mb);
        CHECK(ma.linear.x == v.x && ma.linear.y == v.y && ma.linear.z == v.z);
    }
    {
        ZeroWorld world;
        CRagdoll rig;
        const scene::Vec3 positions[] = {{-83.6349487f, .91042751f, 86.8424759f}, {-83.5f, 1, 90}, {-83.5f, 1, 87}};
        for (auto position : positions) {
            CRagdoll::Part part;
            part.node = world.NewObject();
            part.mass = 10;
            world.SetLocal(part.node, scene::PoseMatrix({0, 0, 0, 1}, position));
            rig.parts.push_back(part);
        }
        rig.parts.back().mass = 0;
        rig.SetInitialImpulse({}, {});
        rig.SetInitialImpulse({-83.5f, 1, 87}, {1, 2, 3});
        rig.ApplyInitialImpulse(world);
        rig.SetRBToBones(world);
        CHECK(near(rig.motion[0].world.Translation().x, positions[0].x));
        rig.motion[0].linear = {0, 0, 1};
        rig.ApplyInitialImpulse(world);
        rig.ApplyInitialImpulse(world);
        // PAL staged hip, motion +0x40 at tick 66, including the extra unit of lift.
        const auto v = rig.motion[0].linear;
        CHECK(near(v.x, .8908111f) && near(v.y, 2.6724334f) && near(v.z, 3.6724334f));
        CHECK(rig.motion[1].linear.x == 0 && rig.motion[2].linear.y == 0);
        rig.SetRBToBones(world);
        CHECK(rig.motion[0].linear.z == 0);
        rig.parts[0].localCentre = {.03f, 0, 0};
        world.SetLocal(rig.parts[0].node, scene::PoseMatrix({0, 0, std::sin(.015f), std::cos(.015f)}, positions[0]));
        rig.CalcDelta(world, .03f);
        CHECK(near(rig.motion[0].linear.x, -1, .001f));
        CHECK(near(rig.motion[0].angular.z, 1, .001f));
        rig.CalcDelta(world, -1);
        CHECK(rig.motion[0].linear.x == 0 && rig.motion[0].angular.z == 0);
    }
    // Uniform solid mass properties. The repeated planes must not add volume.
    LevelHavokShape primitive;
    primitive.type = 0;
    primitive.halfExtents = {1, 2, 3};
    const auto box = BodyInverseInertia(primitive, 3);
    CHECK(near(box.x, 1.f / 13) && near(box.y, .1f) && near(box.z, .2f));
    CHECK(BodyInverseInertia(primitive, 0).x == 0);
    primitive.type = 1;
    primitive.radius = 2;
    CHECK(near(BodyInverseInertia(primitive, 5).x, .125f));
    primitive.type = 3;
    CHECK(BodyInverseInertia(primitive, 3).x == 0);
    for (int i = 0; i < 8; ++i)
        primitive.vertices.push_back({(i & 1) ? 1.f : -1.f, (i & 2) ? 2.f : -2.f, (i & 4) ? 3.f : -3.f});
    primitive.planes = {{1, 0, 0, -1}, {-1, 0, 0, -1}, {0, 1, 0, -2}, {0, -1, 0, -2},
                        {0, 0, 1, -3}, {0, 0, -1, -3}, {1, 0, 0, -1}};
    const auto hull = BodyInverseInertia(primitive, 3);
    CHECK(near(box.x, hull.x) && near(box.y, hull.y) && near(box.z, hull.z));
    {
        auto rotated = primitive;
        rotated.transform = scene::PoseMatrix({0, 0, .70710678f, .70710678f}, {10, 20, 30});
        for (int type : {0, 3}) {
            rotated.type = type;
            scene::Vec3 centre;
            const auto inv = BodyInverseInertia(rotated, 3, &centre);
            CHECK(near(inv.x, box.y) && near(inv.y, box.x) && near(inv.z, box.z));
            CHECK(near(centre.x, 10) && near(centre.y, 20) && near(centre.z, 30));
        }
        rotated.type = 0;
        rotated.halfExtents.x = 0;
        rotated.transform = scene::PoseMatrix({0, 0, std::sin(.3f), std::cos(.3f)}, {});
        CHECK(BodyInverseInertia(rotated, 3).x == 0);
    }

    LevelCollision c;
    auto quad = [&](float y, uint16_t mat) {
        const uint16_t b = uint16_t(c.vertices.size());
        // wound like the level's floors (the cross product of the edges points down)
        c.vertices.push_back({-10, y, -10});
        c.vertices.push_back({-10, y, 10});
        c.vertices.push_back({10, y, 10});
        c.vertices.push_back({10, y, -10});
        c.triangles.push_back({{b, uint16_t(b + 1), uint16_t(b + 2)}, mat});
        c.triangles.push_back({{b, uint16_t(b + 2), uint16_t(b + 3)}, mat});
    };
    quad(0, 0x4123);
    quad(2, 0xb000);
    quad(1, 0xe000);
    for (int i = 0; i < 40; ++i) {  // enough small triangles elsewhere for an inner tree
        const uint16_t b = uint16_t(c.vertices.size());
        const float x = 50.0f + float(i);
        c.vertices.push_back({x, 0, 0});
        c.vertices.push_back({x, 0, 1});
        c.vertices.push_back({x + 1, 0, 1});
        c.triangles.push_back({{b, uint16_t(b + 1), uint16_t(b + 2)}, 1});
    }
    CHavokManager* hm = CHavokManager::Get();
    hm->Reset();
    scene::Vec3 hit, n;
    uint32_t mat = 0;
    float frac = -1;
    CHECK(!CHavokUtils::CastRay({0, 5, 0}, {0, -5, 0}, &mat, &hit, &n, &frac, 3));  // no world yet
    hm->Setup(c);
    CHavokManager::Contact contact;
    CHECK(hm->SweepStatic({0, 3, 0}, {0, -1, 0}, .01f, &contact));
    CHECK(near(contact.fraction, .2475f) && near(contact.normal.y, 1) && contact.depth == 0);
    CHECK(hm->SweepStatic({1, -.005f, 0}, {1, -1, 0}, .01f, &contact));
    CHECK(contact.fraction == 0 && near(contact.depth, .005f) && near(contact.normal.y, -1));
    CHECK(!hm->SweepStatic({0, 3, 0}, {0, 3, 0}, .01f, &contact));
    CHECK(!hm->SweepStatic({0, 3, 0}, {0, 0, 0}, 0, nullptr));
    // Approach parallel to the floor at the edge, then diagonally at a corner.
    CHECK(hm->SweepStatic({11, .3f, 0}, {10, .3f, 0}, .5f, &contact));
    CHECK(near(contact.fraction, .6f) && near(contact.normal.x, .8f) && near(contact.normal.y, .6f));
    CHECK(hm->SweepStatic({11, 0, 11}, {10, 0, 10}, .5f, &contact));
    CHECK(near(contact.fraction, .6464466f) && near(contact.normal.z, .7071068f));
    CHECK(!hm->SweepStatic({11, 0, 11}, {10.4f, 0, 10.4f}, .5f, nullptr));
    CHECK(!hm->SweepStatic({10.011f, 200, 0}, {10.011f, -200, 0}, .01f, nullptr));
    LevelCollision wall;
    wall.vertices = {{0, 0, 0}, {0, 2, 0}, {0, 0, 2}};
    wall.triangles = {{{0, 1, 2}, 0}, {{0, 0, 0}, 0}};
    hm->Setup(wall);
    CHECK(hm->SweepStatic({-1, .5f, .5f}, {1, .5f, .5f}, .1f, &contact));
    CHECK(near(contact.fraction, .45f) && near(contact.normal.x, -1));
    // Two parallel surfaces in one leaf. Preserve exact tangency at
    // either end, and miss the gap without changing the last hit.
    wall.vertices.insert(wall.vertices.end(), {{2, 0, 0}, {2, 2, 0}, {2, 0, 2}});
    wall.triangles.push_back({{3, 4, 5}, 0});
    hm->Setup(wall);
    CHECK(hm->SweepStatic({1, .5f, .5f}, {.25f, .5f, .5f}, .25f, &contact));
    CHECK(contact.fraction == 1 && contact.normal.x == 1);
    CHECK(hm->SweepStatic({1.75f, .5f, .5f}, {1.75f, .5f, .5f}, .25f, &contact));
    CHECK(contact.fraction == 0 && contact.depth == 0 && contact.normal.x == -1);
    CHECK(!hm->SweepStatic({.5f, .5f, .5f}, {1.5f, .5f, .5f}, .25f, &contact));
    CHECK(contact.fraction == 0 && contact.depth == 0 && contact.normal.x == -1);
    // Sweep again from the same point. The padded candidates include
    // both walls, but only the exact sweep decides which face is hit.
    const scene::Vec3 middle{1, .5f, .5f};
    CHECK(!hm->SweepStatic(middle, middle, .5f, &contact));
    CHECK(hm->SweepStatic(middle, {.25f, .5f, .5f}, .25f, &contact));
    CHECK(contact.fraction == 1 && contact.normal.x == 1);
    CHECK(hm->SweepStatic(middle, {1.75f, .5f, .5f}, .25f, &contact));
    CHECK(contact.fraction == 1 && contact.normal.x == -1);
    // Empty regions cannot hide a longer sweep or outlive the mesh.
    CHECK(!hm->SweepStatic(middle, middle, .01f, &contact));
    CHECK(hm->SweepStatic(middle, {3, .5f, .5f}, .01f, &contact));
    hm->Reset();
    CHECK(!hm->SweepStatic(middle, {3, .5f, .5f}, .01f, &contact));
    // More candidates than fit in a region. The last wall must still
    // participate on a repeated query, including a deeper initial hit.
    wall.triangles.assign(12, {{0, 1, 2}, 0});
    wall.vertices.insert(wall.vertices.end(), {{1, 0, 0}, {1, 2, 0}, {1, 0, 2}});
    wall.triangles.push_back({{6, 7, 8}, 0});
    hm->Setup(wall);
    for (int i = 0; i < 2; ++i) {
        CHECK(hm->SweepStatic(middle, middle, 1.25f, &contact));
        CHECK(contact.fraction == 0 && contact.depth == 1.25f);
    }
    hm->Setup(c);
    std::vector<CHavokManager::BodyContact> contacts;
    {
        LevelHavokShape box;
        box.halfExtents = {.1f, .3f, .05f};
        const auto pose = scene::PoseMatrix({0, 0, 0, 1}, {0, .295f, 0});
        // The lower corners start 5 mm below the two-sided floor.
        hm->SweepBody(BodyHull(box), pose, {}, {}, {}, .02f, contacts);
        CHECK(contacts.size() == 4);
        for (const auto& point : contacts)
            CHECK(near(point.normal.y, 1) && near(point.separation, -.015f));
        contacts.clear();
        LevelHavokShape panel;
        panel.type = 3;
        panel.vertices = {{0, -.31f, 0}, {0, .31f, 0}};
        hm->SweepBody(BodyHull(panel), pose, {}, {}, {}, .02f, contacts);
        CHECK(contacts.size() == 1 && near(contacts.front().normal.y, 1) &&
              near(contacts.front().separation, -.075f));
        contacts.clear();
        CRagdoll freeBody;
        CHECK(!freeBody.LoadBody(box, 0, pose));
        CHECK(freeBody.LoadBody(box, 10, pose) && freeBody.Sleeping());
        freeBody.PlaceBody(*hm);
        const auto height = freeBody.motion.front().world.Translation().y;
        CHECK(freeBody.Sleeping() && height > .295f && height <= .299f);
        freeBody.Step(*hm);
        CHECK(near(freeBody.motion.front().world.Translation().y, height));
        CHECK(freeBody.ForcePosition(pose) && near(freeBody.motion.front().world.Translation().y, height));
        freeBody.Wake();
        auto& motion = freeBody.motion.front();
        motion.linear = {0, 0, 2};
        motion.angular = {1, 0, 0};
        CHECK(freeBody.ForcePosition(pose) && near(motion.world.Translation().y, pose.Translation().y));
        CHECK(motion.linear.z == 2 && motion.angular.x == 1);
        motion.linear.x = .1f;
        CHECK(!freeBody.ForcePosition(pose));
        CHECK(freeBody.LoadBody(box, 10, pose));
        freeBody.ApplyExplosion({0, .295f, -6}, 9, 4);
        CHECK(freeBody.Sleeping());
        freeBody.ApplyExplosion({0, .295f, -4}, 9, 4);
        CHECK(!freeBody.Sleeping() && near(freeBody.motion.front().linear.z, 4));
        freeBody.Step(*hm);
        CHECK(freeBody.motion.front().world.Translation().y > .295f);

        // A quarter turn maps local X to world Y, including the offset centre.
        box.transform.m[3][0] = .25f;
        const auto turned = scene::PoseMatrix({0, 0, .70710678f, .70710678f}, {12, 3, 0});
        CHECK(freeBody.LoadBody(box, 10, turned));
        const scene::Vec3 centre{12, 3.25f, 0};
        freeBody.ApplyPointImpulse(1, centre, {0, 0, 1});
        freeBody.ApplyPointImpulse(0, centre, {});
        CHECK(freeBody.Sleeping());
        freeBody.ApplyPointImpulse(0, centre, {0, 0, 1});
        const auto& moving = freeBody.motion.front();
        CHECK(!freeBody.Sleeping() && near(moving.linear.z, .1f));
        CHECK(near(moving.angular.x, 0) && near(moving.angular.y, 0));
        freeBody.ApplyPointImpulse(0, {12, 3.35f, 0}, {0, 0, -1});
        CHECK(near(moving.linear.z, 0));
        CHECK(near(moving.angular.x, -.1f * freeBody.parts.front().inverseInertia.y));
        CHECK(near(moving.angular.y, 0) && near(moving.angular.z, 0));

        // contactPointAddedCallback 0x190e18: a body falling onto the level sounds once, then waits 0.4 s
        CHECK(freeBody.LoadBody(box, 10, pose) && freeBody.parts.front().material == box.material);
        freeBody.parts.front().material = 4;
        CHECK(near(freeBody.parts.front().cooldown, -.1f));
        freeBody.ApplyPointImpulse(0, freeBody.motion.front().world.Translation(), {0, -50, 0});
        freeBody.Step(*hm);
        CHECK(near(freeBody.parts.front().cooldown, .4f - .02f));
        for (int i = 0; i < 19; ++i) freeBody.Step(*hm);
        CHECK(freeBody.parts.front().cooldown < .01f);  // in the air after the bounce
        for (int i = 0; i < 3; ++i) freeBody.Step(*hm);
        CHECK(freeBody.parts.front().cooldown > .3f);  // the second landing sounds again

        // CMortarStrike::CreateHavokExplosion 0x130468 (15, 10): outside the box nothing; inside, (sqrt(2) 15 - d) x 10
        // along the direction from the shell, through the centre of mass (no spin)
        box.transform.m[3][0] = 0;
        CHECK(freeBody.LoadBody(box, 10, pose));
        freeBody.ApplyHavokExplosion({20, 0, 0}, 15, 10);
        CHECK(freeBody.Sleeping());
        freeBody.ApplyHavokExplosion({3, 0, 4}, 15, 10);
        {
            const scene::Vec3 d = scene::Vec3{0, .295f, 0} - scene::Vec3{3, 0, 4};
            const float dist = std::sqrt(scene::Dot(d, d));
            const float speed = (std::sqrt(450.f) - dist) * 10 / 10;
            const auto& m = freeBody.motion.front();
            CHECK(!freeBody.Sleeping() && near(m.linear.x, d.x / dist * speed) && near(m.linear.z, d.z / dist * speed));
            CHECK(near(m.angular.x, 0) && near(m.angular.y, 0) && near(m.angular.z, 0));
        }
    }
    {
        // A thin body across a crease: a floor (y 0 for z <= 0) and a gutter falling away (y = -0.08 z). The body's
        // centre is above the floor but behind the gutter face's extended plane; the corner over the gutter is
        // above the mesh and must be pushed up, not through. A corner below the gutter with the face between it and
        // the centre is through and resolves toward the centre side.
        LevelCollision crease;
        crease.vertices = {{-10, 0, -10}, {-10, 0, 0}, {10, 0, 0}, {10, 0, -10}, {-10, -.8f, 10}, {10, -.8f, 10}};
        crease.triangles = {{{0, 1, 2}, 0}, {{0, 2, 3}, 0}, {{1, 4, 5}, 0}, {{1, 5, 2}, 0}};
        hm->Setup(crease);
        LevelHavokShape corner;
        corner.type = 3;
        corner.vertices = {{0, .006f, .3f}};
        hm->SweepBody(BodyHull(corner), {}, {0, .02f, -.3f}, {}, {}, .02f, contacts);
        CHECK(contacts.size() == 1 && contacts[0].normal.y > .99f && near(contacts[0].separation, -.0301f, .001f));
        contacts.clear();
        corner.vertices = {{0, -.029f, .3f}};
        hm->SweepBody(BodyHull(corner), {}, {0, .02f, -.3f}, {}, {}, .02f, contacts);
        CHECK(contacts.size() == 1 && contacts[0].normal.y > .99f && near(contacts[0].separation, -.065f, .001f));
        contacts.clear();
        hm->Setup(c);
    }
    {
        using namespace CFSWCollisionListener;
        CHECK(SurfaceCue(0, 0) == 0x5e4ef3ffu && SurfaceCue(1, 0) == 0x5e4ef3ffu && SurfaceCue(0, 1) == 0x5e4ef3ffu);
        CHECK(SurfaceCue(11, 0) == 0xcd6c3394u && SurfaceCue(8, 9) == 0x45b8e38bu && SurfaceCue(3, 15) == 0x5e4ef3ffu);
        CHECK(SurfaceCue(2, 1) == 0x9f53ac1du && SurfaceCue(10, 6) == 0x45b8e38bu);
        float cooldown = -.1f;
        ContactPointAdded(-1, cooldown, 10, 5, {});  // no user data
        ContactPointAdded(4, cooldown, 10, .99f, {});  // under 1 m/s
        CHECK(near(cooldown, -.1f));
        ContactPointAdded(4, cooldown, 10, -3, {});
        CHECK(near(cooldown, .4f));
        Cooldown(cooldown, .3f);
        ContactPointAdded(4, cooldown, 10, 3, {});
        CHECK(near(cooldown, .1f));
        Cooldown(cooldown, .2f);
        Cooldown(cooldown, .2f);
        CHECK(near(cooldown, -.1f));
    }
    primitive.type = 1;
    primitive.radius = .2f;
    primitive.transform = scene::PoseMatrix({0, 0, 0, 1}, {0, .5f, 0});
    hm->SweepBody(BodyHull(primitive), {}, {0, .5f, 0}, {0, -1, 0}, {}, .5f, contacts);
    CHECK(contacts.size() == 1 && near(contacts[0].separation, .29f) && near(contacts[0].offset.y, -.2f));
    {
        // hkSpatialRigidBodyDeactivator / hkSimulationIsland::shouldDeactivate: at .25 s steps every step runs the
        // high-frequency test (1 cm, |dq|^2 * radiusSqrd under .005^2); the first test fails against the far
        // reference, a failure keeps the count and the sixth passing test deactivates the island.
        CRagdoll::RestTracker rest;
        std::vector<CRagdoll::Motion> bodies(2);
        std::vector<CRagdoll::Part> parts(2);
        std::vector<BodyHull> hulls(2, BodyHull(primitive));  // sphere r .2: radiusSqrd 3 * .2^2
        auto update = [&](float dt = .25f) { return rest.Update(bodies, parts, hulls, dt); };
        bodies[0].linear.x = .01f;
        bodies[1].angular.y = .01f;
        CHECK(!update());
        for (int i = 0; i < 3; ++i) CHECK(!update());
        bodies[0].world.m[3][0] += .011f;
        CHECK(!update());  // fails, count stays 3
        bodies[1].world = scene::PoseMatrix({0, std::sin(.0075f), 0, std::cos(.0075f)}, {});
        CHECK(!update());  // a .015 rad turn at radius .35: |dq|^2 * .12 < .005^2
        CHECK(!update());
        CHECK(near(bodies[0].linear.x, .01f) && near(bodies[1].angular.y, .01f));
        CHECK(update());
        CHECK(near(bodies[0].linear.x, 0) && near(bodies[1].angular.y, 0));
        rest.Reset();
        CHECK(!update());
        bodies[1].world = scene::PoseMatrix({0, std::sin(.03f), 0, std::cos(.03f)}, {});
        CHECK(!update());  // a further .045 rad is past the limit
        for (int i = 0; i < 5; ++i) CHECK(!update());
        CHECK(update());
        // A box rocking 1.2 cm at every .02 s step never passes the 0.2 s test (10 or 11 steps apart, never a
        // multiple of the three-pose cycle); the 10 s low-frequency test (10 cm) fails first against the far
        // reference and deactivates at its second run.
        rest.Reset();
        int step = 0;
        bool asleep = false;
        for (; step < 1500 && !asleep; ++step) {
            bodies[0].world.m[3][0] = .012f * float(step % 3);
            asleep = update(.02f);
        }
        CHECK(asleep && step > 995 && step < 1015);
        // At rest: the first high-frequency test fails, the next six pass, so the island sleeps after 1.4 s.
        rest.Reset();
        asleep = false;
        for (step = 0; step < 500 && !asleep; ++step) asleep = update(.02f);
        CHECK(asleep && step >= 65 && step <= 80);
        // hkWorld::activateIsland keeps the references, the timers and the count: woken and still at rest, the
        // island passes its first test and sleeps again after six passing tests (1.2 s)
        asleep = false;
        for (step = 0; step < 500 && !asleep; ++step) asleep = update(.02f);
        CHECK(asleep && step >= 55 && step <= 65);
        hulls.pop_back();
        CHECK(!update());
    }
    {
        const BodyHull sphere(primitive);
        CRagdoll::Part part;
        part.localCentre = {0, .5f, 0};
        CRagdoll::Motion m;
        m.angular = {0, 0, 4};
        m.linear = {0, -1, 0};
        const auto start = m.world;
        m.Integrate(part, .25f);
        CHECK(m.RestartSweep(part, start, .25f, *hm, sphere, .1f) == 1);
        CHECK(near(TransformPoint(part.localCentre, m.world).y, .25f));
        m.world = start;
        m.Integrate(part, .4f);
        const auto end = m.world;
        CHECK(m.RestartSweep(part, start, 0, *hm, sphere, .1f) == 1);
        CHECK(m.RestartSweep(part, start, .4f, *hm, sphere, .1f) == .5f);
        CHECK(near(TransformPoint(part.localCentre, m.world).y, .3f));
        m.world = end;
        CHECK(m.RestartSweep(part, start, .4f, *hm, sphere, .05f) == .75f);
        CHECK(near(TransformPoint(part.localCentre, m.world).y, .2f));
        CHECK(near(m.world.Row(0).x, .64f / 1.36f) && near(m.world.Row(0).y, 1.2f / 1.36f));
        CHECK(m.linear.y == -1 && m.angular.z == 4);
    }
    primitive.type = 3;
    primitive.vertices = {{1, 0, 0}};
    hm->SweepBody(BodyHull(primitive), {}, {0, .5f, 0}, {}, {0, 0, -1}, .5f, contacts);
    CHECK(contacts.size() == 2 && near(contacts[1].separation, .44f) && near(contacts[1].offset.y, -.05f));
    primitive.type = 0;
    primitive.halfExtents = {.2f, .495f, .2f};
    hm->SweepBody(BodyHull(primitive), {}, {}, {}, {}, 0, contacts);
    CHECK(contacts.size() == 10 && near(contacts[2].separation, -.005f) && near(contacts[4].normal.y, -1));
    // the world cast without a material: the nearest hit (the 0xb pane at y 2), the normal faces the start
    CHECK(CHavokUtils::CastRay({1, 5, 1}, {1, -5, 1}, nullptr, &hit, &n, &frac, 3));
    CHECK(near(hit.y, 2.0f) && near(n.y, 1.0f) && near(frac, 0.3f));
    // with the material: through the 0xb and the 0xe pane down to the floor
    CHECK(CHavokUtils::CastRay({1, 5, 1}, {1, -5, 1}, &mat, &hit, &n, &frac, 3) && near(hit.y, 0.0f) && mat == 0x4123);
    // flags & 4: the 0xe pane stops the ray
    CHECK(CHavokUtils::CastRay({1, 5, 1}, {1, -5, 1}, &mat, &hit, nullptr, nullptr, 7) && near(hit.y, 1.0f) &&
          mat == 0xe000);
    // a shoot-through hit with nothing behind it inside the segment: no hit
    CHECK(!CHavokUtils::CastRay({1, 5, 1}, {1, 1.5f, 1}, &mat, &hit, nullptr, nullptr, 3));
    // from below: the normal faces down
    CHECK(CHavokUtils::CastRay({1, -1, 1}, {1, 5, 1}, nullptr, &hit, &n, nullptr, 3) && near(n.y, -1.0f));
    // the static cast (flags 1): the first triangle, no shoot-through, fraction / segment length
    CHECK(CHavokUtils::CastRay({1, 5, 1}, {1, -5, 1}, &mat, &hit, nullptr, &frac, 1) && near(hit.y, 2.0f) &&
          mat == 0xb000 && near(frac, 0.03f));
    CHECK(!CHavokUtils::CastRay({1, 5, 1}, {1, -5, 1}, &mat, &hit, nullptr, &frac, 2));
    // the small triangles through the tree
    CHECK(CHavokUtils::CastRay({60.2f, 1, 0.5f}, {60.2f, -1, 0.5f}, &mat, &hit, nullptr, nullptr, 1) && mat == 1);
    CHECK(!CHavokUtils::CastRay({60.8f, 1, 0.1f}, {60.8f, -1, 0.1f}, &mat, &hit, nullptr, nullptr, 1));
    // CPhysicsManager's wrappers
    CHECK(CPhysicsManager::TraceLineNoDyn({1, 5, 1}, {1, -5, 1}, &hit, nullptr, false) && near(hit.y, 2.0f));
    CHECK(CPhysicsManager::TraceLine({1, 5, 1}, {1, -5, 1}, &hit, nullptr, false, false) && near(hit.y, 2.0f));
    // the objects' rigid bodies (CreateHKFromObject): a body descriptor for the child named 0x22 of template 0x99,
    // with a box (half extents 1, 0.5, 1 at +1 x in the body), a sphere (radius 0.5 at +3 x) and a convex unit cube
    // (at +6 x; planes n . p + w <= 0 inside)
    {
        std::vector<LevelHavokBody> bodies(1);
        bodies[0].objectCrc = 0x22, bodies[0].templateCrc = 0x99, bodies[0].shapes = {0xa, 0xb, 0xc};
        std::vector<LevelHavokShape> shapes(4);
        shapes[0].nameCrc = 0xa, shapes[0].bodyCrc = 0x99, shapes[0].type = 0, shapes[0].halfExtents = {1, 0.5f, 1};
        shapes[0].transform.m[3][0] = 1, shapes[0].material = 3;
        shapes[1].nameCrc = 0xb, shapes[1].bodyCrc = 0x99, shapes[1].type = 1, shapes[1].radius = 0.5f;
        shapes[1].transform.m[3][0] = 3, shapes[1].material = 0xb;
        shapes[2].nameCrc = 0xc, shapes[2].bodyCrc = 0x99, shapes[2].type = 3, shapes[2].material = 0xb;
        shapes[2].transform.m[3][0] = 6;
        shapes[2].planes = {{{1, 0, 0, -0.5f}}, {{-1, 0, 0, -0.5f}}, {{0, 1, 0, -0.5f}}, {{0, -1, 0, -0.5f}},
                            {{0, 0, 1, -0.5f}}, {{0, 0, -1, -0.5f}}};
        for (int i = 0; i < 8; ++i)
            shapes[2].vertices.push_back({i & 1 ? .5f : -.5f, i & 2 ? .5f : -.5f, i & 4 ? .5f : -.5f});
        shapes[3] = shapes[0], shapes[3].bodyCrc = 0x98;  // another template's primitive of the same name: not used
        ZeroWorld w;
        const int root = w.NewObject(0x11), child = w.NewObject(0x22);
        w.Attach(child, root);
        scene::Mat4 m;
        m.m[3][0] = 10, m.m[3][1] = 1;  // the root at (10, 1, 0); the child 90 degrees about y
        w.SetLocal(root, m);
        scene::Mat4 r;
        r.m[0][0] = 0, r.m[0][2] = -1, r.m[2][0] = 1, r.m[2][2] = 0;
        w.SetLocal(child, r);
        hm->SetDescriptors(&bodies, &shapes);
        hm->CreateHKFromObject(w, root, 0x98);  // the wrong template: no body
        CHECK(hm->Bodies().empty());
        hm->CreateHKFromObject(w, root, 0x99);
        CHECK(hm->Bodies().size() == 1 && hm->Bodies()[0].node == child && hm->Bodies()[0].shapes.size() == 3 &&
              hm->Bodies()[0].userData == 0xb000);
        {
            // a fixed body (mass 0): solver bodies meet its box top, sphere and convex cube; layer 7 passes through
            CHECK(hm->Bodies()[0].fixed && hm->Bodies()[0].filter == 0 && hm->Bodies()[0].primitives.size() == 3);
            LevelHavokShape point;
            point.type = 1, point.radius = .01f;
            const BodyHull hull(point);
            std::vector<CHavokManager::BodyContact> touching;
            for (float z : {-1.f, -3.f, -6.f}) {
                touching.clear();
                hm->SweepFixedBodies(hull, scene::PoseMatrix({0, 0, 0, 1}, {10, 1.58f, z}), {}, {0, -5, 0}, {}, .02f,
                                     0, touching);
                CHECK(touching.size() == 1 && touching[0].body == 0 && near(touching[0].normal.y, 1, 1e-4f));
                touching.clear();
                hm->SweepFixedBodies(hull, scene::PoseMatrix({0, 0, 0, 1}, {10, 1.58f, z}), {}, {0, -5, 0}, {}, .02f,
                                     CHavokManager::Filter(CHavokManager::kDestroyedGroup, 7), touching);
                CHECK(touching.empty());
            }
            hm->SweepFixedBodies(hull, scene::PoseMatrix({0, 0, 0, 1}, {10, 1.58f, -6}), {}, {0, -5, 0}, {}, .02f, 0,
                                 touching);
            CHECK(touching.size() == 1 && near(touching[0].separation, 1.58f - 1.5f - .05f - .01f, 1e-4f));
            // the thrown grenade's 0.06 phantom meets the box top (1.5) before the centre's ray does
            CHavokManager::RayHit centre;
            CHECK(hm->SweepBodies({10, 1.7f, -1}, {10, 1.55f, -1}, .06f, 0));
            CHECK(!hm->CastWorld({10, 1.7f, -1}, {10, 1.55f, -1}, &centre));
            CHECK(!hm->SweepBodies({10, 1.7f, -1}, {10, 1.58f, -1}, .06f, 0));
            CHECK(!hm->SweepBodies({10, 1.7f, -1}, {10, 1.55f, -1}, .06f,
                                   CHavokManager::Filter(CHavokManager::kDestroyedGroup, 7)));
        }
        // the body's x axis is world -z: the box spans z -2 .. 0 around x 10, y 0.5 .. 1.5
        CHECK(CHavokUtils::CastRay({10, 5, -1}, {10, -5, -1}, nullptr, &hit, &n, &frac, 3) && near(hit.y, 2.0f));
        // CastWorld reports raw primitive contacts. CastRay applies the
        // body's class 0xb even when no material output was requested.
        CHavokManager::RayHit raw;
        CHECK(hm->CastWorld({10.5f, 1, 5}, {10.5f, 1, -5}, &raw) && near(raw.fraction, 0.5f) &&
              near(raw.normal.z, 1.0f));
        CHECK(hm->CastWorld({8, 1, -6.2f}, {12, 1, -6.2f}, &raw) && near(raw.fraction, 0.375f) &&
              near(raw.normal.x, -1.0f));
        CHECK(!CHavokUtils::CastRay({10, 1, -2.2f}, {10, 1, -4}, nullptr, &hit, &n, &frac, 3));
        CHECK(near(hit.z, -2.5f));
        CHECK(!CHavokUtils::CastRay({10, 1, -2.2f}, {10, 1, -4}, &mat, &hit, &n, &frac, 3));
        CHECK(!CPhysicsManager::TraceLine({10, 1, -2.2f}, {10, 1, -4}, nullptr, nullptr, false, false));
        scene::Vec3 end{10, 1, -4};
        CHECK(!CPhysicsManager::TraceLine({10, 1, -2.2f}, end, &end, &n, false, false));
        CHECK(near(end.z, -2.5f));
        scene::Vec3 start{10, 1, -2.2f};
        CHECK(!CPhysicsManager::TraceLine(start, {10, 1, -4}, &start, &n, &frac));
        CHECK(near(start.z, -2.5f));
        // a start inside a shape: no hit from it
        CHECK(!CHavokUtils::CastRay({10, 1, -6}, {10, 1, -6.2f}, nullptr, &hit, &n, &frac, 3));

        // A deferred instance of the same template only enters ray queries on activation.
        const int hidden = w.NewObject(CalcStrCRC("p_havok_inactive"));
        const int deferred = w.NewObject(0x22);
        w.Attach(deferred, hidden);
        hm->CreateHKFromObject(w, hidden, 0x99);
        CHECK(hm->Bodies().size() == 1);
        CHECK(hm->ActivateHKObject(w, hidden) == -1);
        m.m[3][1] = 10;
        w.SetLocal(hidden, m);
        shapes[2].material = 3;
        const int slot = hm->ActivateHKObject(w, deferred);
        CHECK(slot == 1);
        if (slot >= 0) {
            CHavokManager::RayHit ray;
            CHECK(hm->CastWorld({11, 10, 3}, {11, 10, -3}, &ray) && ray.body == slot);
            // FireBulletFX walks from the child shape to the tactical vehicle.
            CVehicle vehicle, source;
            source.world = vehicle.world = &w;
            source.node = root;
            vehicle.node = hidden;
            CPropManager::Get()->AddGenericProp(vehicle);
            CPropManager::Get()->AddBreakable(vehicle);  // (CProp::InitInstance: the scene manager's breakable list)
            CWeapon weapon;
            auto* rng = CRandomManager::Get()->GetProjectileRand();
            const auto seed = rng->Seed();
            weapon.UseVehicleRound({11, 10, 3}, {11, 10, -3}, source, nullptr, true);
            CHECK(vehicle.bulletHits == 1);
            weapon.UseVehicleRound({11, 10, 3}, {11, 10, -3}, source, nullptr, false, true);
            CHECK(vehicle.bulletHits == 2);
            rng->SetSeed(seed);
            CPropManager::Get()->Reset();
            CHECK(hm->BindVehicleMaster(w, hidden, slot) == slot);
            CHECK(hm->Bodies()[size_t(slot)].node == hidden);
            hm->DisableBody(slot);
            CHECK(!hm->CastWorld({11, 10, 3}, {11, 10, -3}, &ray));
            CHECK(hm->ActivateHKObject(w, deferred) == slot && hm->Bodies().size() == 2);
        }
    }
    hm->Reset();
    {
        ZeroWorld world;
        const int root = world.NewObject(1), group = world.NewObject(CalcStrCRC("p_havok_inactive"));
        const int child = world.NewObject(2);
        world.Attach(group, root);
        world.Attach(child, group);
        scene::Mat4 pose;
        pose.m[3][1] = 12;
        world.SetLocal(root, pose);
        LevelData data;
        auto& body = data.havokBodies.emplace_back();
        body.objectCrc = 2;
        body.templateCrc = 3;
        body.mass = 10;
        body.shapes = {4, 5};
        for (unsigned id : body.shapes) {
            auto& box = data.havokShapes.emplace_back();
            box.nameCrc = id;
            box.bodyCrc = 3;
            box.mass = 5;
            box.halfExtents = {1, 1, 1};
            box.transform.m[3][0] = id == 4 ? 1 : -1;
        }
        hm->SetDescriptors(&data.havokBodies, &data.havokShapes);
        hm->CreateHKFromObject(world, root, 3);
        CProp prop;
        prop.world = &world;
        prop.node = root;
        CHECK(hm->Bodies().empty());
        prop.ForceActivateHierarchy();
        prop.ForceActivateHierarchy();
        CHECK(hm->Bodies().size() == 1);
        for (int i = 0; i < 5; ++i) prop.Update(.02f);
        CHECK(world.World(child).Translation().y < 12 && world.World(child).Translation().y > 11);
        CHECK(world.World(root).Translation().y == 12);
        hm->Reset();
    }
    hm->SetDescriptors(nullptr, nullptr);
    hm->Reset();
}

namespace {
struct MotorState {
    int calls = 0;
    bool small = false;
    int big = 0;
} gMotors;
void RecordMotors(int port, bool small, int big) {
    if (port != 0) return;
    ++gMotors.calls;
    gMotors.small = small;
    gMotors.big = big;
}
}  // namespace

// CInputMapManager's rumble (StartLinearFallofRumble 0x178740, CRumble::Update 0x178c40) down to the motor profile
// (Input::SetInputFeedback 0x40ddd0, BOLTControllerSetMotorsProfile 0x3f0038, UpdateMotorFromProfile 0x3efec8)
static void testRumble() {
    MMI::ResetControllers();
    MMI::BOLTMaxControllers = 1;
    MMI::BOLTActiveControllers = 1;
    MMI::BOLTControllerData[0] = {0, 0};
    MMI::SetMotorOutput(RecordMotors);
    auto* map = CInputMapManager::Get();
    CSettings::Get()->rumble = 1;
    // HavokCollisionHit's rumble 10 m away: big 0.04 for 1 s, small 0.4 for 0.3 s
    map->StartLinearFallofRumble(.04f, 1, .4f, .3f);
    CHECK(gMotors.calls == 1 && gMotors.small && gMotors.big == int(.04f * 255));
    // small level 0.4 x 255 = 102: profile 7, on 4 VBlanks then off 12
    for (int v = 0; v < 4; ++v) {
        MMI::VSyncInterrupt();
        MMI::UpdateMotorFromProfile(0);
    }
    CHECK(!gMotors.small);
    for (int v = 0; v < 12; ++v) {
        MMI::VSyncInterrupt();
        MMI::UpdateMotorFromProfile(0);
    }
    CHECK(gMotors.small);
    CInputMapManager::CRumble r = map->Rumble(0);
    for (int i = 0; i < 15; ++i) r.Update(*map, .02f);
    CHECK(near(r.strength[1], .4f - .4f / .3f * .3f) && near(r.strength[0], .04f - .04f * .3f));
    for (int i = 0; i < 40; ++i) r.Update(*map, .02f);
    CHECK(r.time[0] == 0 && r.strength[0] == 0 && gMotors.big == 0 && !gMotors.small);
    // RumbleData off: nothing reaches the motors
    CSettings::Get()->rumble = 0;
    map->StartLinearFallofRumble(1, 1, 1, 1);
    CHECK(gMotors.big == 0 && !gMotors.small);
    CSettings::Get()->rumble = 1;
    map->KillRumble();
    MMI::SetMotorOutput(nullptr);
    MMI::ResetControllers();

    auto* second = [] { coop::PlayerScope p(coop::Player::Two); return CInputMapManager::Get(); }();
    CAITeam team;
    CAISoldier target;
    target.team = &team;
    target.side = 0;
    auto hit = [&](uint32_t crc, bool one, bool two) {
        team.crc = crc;
        map->ResetRumble();
        second->ResetRumble();
        auto current = coop::current;
        CInputMapManager::SoldierHitRumble(target);
        CHECK(coop::current == current);
        for (auto* pad : {map, second}) {
            const auto& channel = pad->Rumble(0);
            const bool active = pad == map ? one : two;
            CHECK(near(channel.time[0], active ? .01f : 0.f));
            CHECK(near(channel.strength[1], active ? 1.f : 0.f));
        }
    };
    hit(0x65815fc6, true, false);
    coop::Configure(coop::Mode::Split);
    for (auto crc : {0x61404271u, 0x95c5b3bfu, 0x9104ae08u, 0x68c2791fu, 0x86c1c563u, 0x8200d8d4u, 0u})
        hit(crc, true, false);
    for (auto crc : {0x65815fc6u, 0x9c4788d1u, 0x98869566u}) hit(crc, false, true);
    coop::Configure(coop::Mode::Online);
    hit(0x65815fc6, false, false);
    // One controller on the guest machine. Its input map is player two but its active pad is port zero.
    MMI::BOLTMaxControllers = 1;
    MMI::BOLTActiveControllers = 1;
    MMI::BOLTControllerData[0] = {0, 0};
    MMI::SetMotorOutput(RecordMotors);
    gMotors = {};
    coop::Configure(coop::Mode::Online, coop::Player::Two);
    hit(0x61404271, false, false);
    CHECK(!gMotors.calls);
    hit(0x65815fc6, false, true);
    CHECK(gMotors.calls == 1 && gMotors.small && gMotors.big == 25);
    second->SetRumblePlayMode(true);
    CHECK(gMotors.calls == 2 && !gMotors.small && !gMotors.big);
    coop::Configure(coop::Mode::Continuation, coop::Player::Two);
    hit(0x61404271, false, true);
    CHECK(gMotors.calls == 3 && gMotors.small && gMotors.big == 25);
    MMI::SetMotorOutput(nullptr);
    MMI::ResetControllers();
    target.side = 1;
    hit(0x61404271, false, false);
    coop::Configure(coop::Mode::Solo);
}

static void testCamera() {
    {
        // HandleAxes 0x2389a0 integrates the target cursor's inclination.
        // Hold the stick for 200 ms at both rates, short of the limits.
        const auto saved = CameraInput();
        CameraInput() = {};
        CameraInput().targetCursorActive = true;
        CMainCamera vita, desktop;
        vita.state = desktop.state = 1;
        for (int i = 0; i < 6; ++i) vita.HandleAxes(0, 1, i % 3 == 2 ? .034f : .033f);
        for (int i = 0; i < 12; ++i) desktop.HandleAxes(0, 1, i % 3 == 0 ? .016f : .017f);
        CHECK(near(vita.inclination, desktop.inclination));
        CHECK(near(vita.inclination, -.2f * vita.targInclinSpeed));
        CHECK(CameraInput().targetCursorState == 2);
        CameraInput() = saved;
    }
    {
        // MExplosionEffect: CImpactCamFX::Begin(scale) (magnitude 0.1, one second), the event camera's vibration level
        CEventCamera ev;
        ev.ExplosionEffect(.5f);
        CHECK(near(ev.GetVibrationLevel(), .05f));
        ev.ExplosionEffect(.2f);  // a weaker one keeps the level
        CHECK(near(ev.GetVibrationLevel(), .05f));
        ev.Update(.25f);
        CHECK(near(ev.GetVibrationLevel(), .025f));
        CMainCamera main;
        main.ExplosionEffect(1);
        CHECK(near(main.impact.level, .1f));
        CBlendCam blend;
        blend.ExplosionEffect(1);
        CHECK(near(blend.GetVibrationLevel(), .1f));  // 0x497480: its CImpactCamFX level + the linear value
    }
    {
        // VisUpdate 0x232298: the viewed camera's vibration level turns the picture by a random yaw and roll (two camera
        // randoms, drawn once per game frame in SimUpdate); the position stays; without a level the matrix as it is
        auto* cm = CCameraManager::Get();
        cm->Reset();
        cm->Setup(nullptr);
        cm->SetEventCam({0, 1, 0}, {0, 1, 5});
        cm->SetActiveCamera(kCamEvent);
        cm->SimUpdate(.02f);
        ZeroCamera a, b;
        cm->VisUpdate(&a);
        CHECK(std::memcmp(&a.local, &cm->CurrentMatrix(), sizeof a.local) == 0);
        cm->Event()->ExplosionEffect(1);
        cm->SimUpdate(.02f);
        auto* rand = CRandomManager::Get()->GetCameraRand();
        const uint32_t seed = rand->Seed();
        const auto listener = cm->VisualMatrix();
        cm->VisUpdate(&a);
        cm->VisUpdate(&b);
        CHECK(std::memcmp(&listener, &a.local, sizeof a.local) == 0);
        CHECK(rand->Seed() == seed && std::memcmp(&a.local, &b.local, sizeof a.local) == 0);
        const auto& m = cm->CurrentMatrix();
        float moved = 0;
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) moved = std::max(moved, std::fabs(a.local.m[i][j] - m.m[i][j]));
        CHECK(moved > 1e-5f && moved < .2f);
        CHECK(a.local.m[3][0] == m.m[3][0] && a.local.m[3][1] == m.m[3][1] && a.local.m[3][2] == m.m[3][2]);
        cm->Reset();
    }
    // ZeroQuaternion(matrix) both branches back through PoseMatrix; CBlendCam::SwapAxes (row 0 = -row 2, row 2 = row 0)
    for (const scene::Quat q0 : {scene::Quat{0.1f, -0.2f, 0.3f, 0.9273618f}, scene::Quat{0.9f, 0.3f, -0.1f, 0.3f},
                                 scene::Quat{0.0f, 0.0f, 0.999f, -0.0447102f}}) {
        const float n = 1.0f / std::sqrt(q0.x * q0.x + q0.y * q0.y + q0.z * q0.z + q0.w * q0.w);
        const scene::Quat qn{q0.x * n, q0.y * n, q0.z * n, q0.w * n};
        const scene::Mat4 pm = scene::PoseMatrix(qn, {1, 2, 3});
        const scene::Mat4 back = scene::PoseMatrix(scene::QuatFromMatrix(pm), {1, 2, 3});
        float worst = 0;
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j) worst = std::max(worst, std::fabs(back.m[i][j] - pm.m[i][j]));
        CHECK(worst < 1e-5f);
        scene::Mat4 sw;
        CBlendCam::SwapAxes(pm, true, &sw);
        CHECK(sw.m[0][0] == -pm.m[2][0] && sw.m[0][2] == -pm.m[2][2] && sw.m[2][1] == pm.m[0][1] &&
              sw.m[1][1] == pm.m[1][1] && sw.m[3][0] == 1.0f && sw.m[3][3] == 1.0f);
        CBlendCam::SwapAxes(pm, false, &sw);
        CHECK(sw.m[0][0] == pm.m[0][0] && sw.m[2][2] == pm.m[2][2]);
    }
    CHECK(Zero_atan2(0, 0) == 0.5707963705062866f);
    // MMI::Trig_Atan2's approximation: equal sides take the second branch, 1.5707964 - 1 / 1.28
    CHECK(near(Zero_atan2(1, 1), 1.5707964f - 1.0f / 1.28f) && near(Zero_atan2(0, 1), 0) &&
          near(Zero_atan2(1, -1), 3.1415927f - (1.5707964f - 1.0f / 1.28f)));
    CHECK(near(SubtractAngles(3, -3), 6 - 6.2831855f, 1e-4f) && near(SubtractAngles(0.5f, 0.25f), 0.25f));
    const scene::Vec3 f = CFCamMisc::CalcFrontVec(0.3f, -0.2f);
    scene::Mat4 m;
    CFCamMisc::CalcOrient(0.3f, -0.2f, &m);
    CHECK(near(m.m[0][0], f.x) && near(m.m[0][1], f.y) && near(m.m[0][2], f.z));
    CHECK(near(Dot(m.Row(0), m.Row(1)), 0) && near(Dot(m.Row(1), m.Row(2)), 0) && near(Dot(m.Row(0), m.Row(2)), 0) &&
          near(Dot(m.Row(1), m.Row(1)), 1) && near(Dot(m.Row(2), m.Row(2)), 1) && m.m[1][1] > 0);
    const scene::Vec3 side = CFCamMisc::SideVec(f);
    CHECK(near(side.x, m.m[2][0]) && near(side.z, m.m[2][2]) && side.y == 0);
    CCamAngControl c;
    c.target = 1.0f;
    for (int i = 0; i < 400; ++i) c.Update(0.01f);
    CHECK(near(c.value, 1.0f, 1e-3f) && near(c.vel, 0, 1e-2f));
    ZeroCamera cam;
    cam.SetZoom(1.3962634f, 0.1f, 1500.0f, 1.0f);
    const float ev[16] = {-0.99367106f, -0.1111569f, 0.016181327f, 0, -0.11114217f, 0.9938029f, 0.0018098841f, 0,
                          -0.016282231f, 1.6298145e-09f, -0.99986732f, 0, -71.239243f, 2.6688321f, 88.479874f, 1};
    cam.local = scene::Mat4::FromFloats(ev);
    const scene::ZeroCameraView v = cam.View(160.0f);
    CHECK(near(v.proj.m[0][2], 1.00062537f) && v.proj.m[0][3] == 1 && near(v.proj.m[1][1], 1.58900487f) &&
          near(v.proj.m[2][0], 1.19175363f) && near(v.proj.m[3][2], -0.100062534f) && v.proj.m[0][0] == 0);
    CHECK(near(v.view.m[3][0], -71.9234f, 2e-3f) && near(v.view.m[3][1], -10.7301f, 2e-3f) &&
          near(v.view.m[3][2], 87.3082f, 2e-3f) && near(v.view.m[0][1], -0.1111f, 1e-3f));
    // the flyby's choice (CalcSector 0x23acd8 / CalcTurn 0x23aeb0 with the constructor's sectors 0.8 / -0.1 / -0.8,
    // straight 0.8, U-turn -0.7; the table 0x4fe8f0)
    {
        CMainCamera mc;
        const scene::Vec3 o{}, fwd{0, 0, 1};
        CHECK(mc.CalcSector(o, fwd, {0, 5, 10}) == 0);    // ahead (the height is left out)
        CHECK(mc.CalcSector(o, fwd, {0, 0, -10}) == 3);   // behind
        CHECK(mc.CalcSector(o, fwd, {-10, 0, 1}) == 1);   // (-d.z, 0, d.x) . v > 0, in front of the side line
        CHECK(mc.CalcSector(o, fwd, {-10, 0, -3}) == 2);  // that side, behind it
        CHECK(mc.CalcSector(o, fwd, {10, 0, 1}) == 5 && mc.CalcSector(o, fwd, {10, 0, -3}) == 4);
        CHECK(mc.CalcSector(o, {0, 1, 0}, {0, 0, 10}) == 0);  // no horizontal view: 0
        CHECK(mc.CalcTurn(fwd, {0, 0, 1}) == 0 && mc.CalcTurn(fwd, {0, 0, -1}) == 2);
        CHECK(mc.CalcTurn(fwd, {-1, 0, 0}) == 1 && mc.CalcTurn(fwd, {1, 0, 0}) == 3);
        // closer than 1 m: the fly; no level loaded (no collision): beyond _MaxSlideDist 10 the pan unless ahead
        CHECK(mc.PickFlyby(o, fwd, {0.5f, 0, 0.5f}, fwd) == 0);
        CHECK(mc.PickFlyby(o, fwd, {-20, 0, 1}, fwd) == 2 && mc.PickFlyby(o, fwd, {0, 0, 20}, fwd) == 0);
        // within it the table: sector 1 (left, ahead) with the soldier facing on: 1 the slide; facing back: 2 the pan
        CHECK(mc.PickFlyby(o, fwd, {-5, 0, 1}, fwd) == 1 && mc.PickFlyby(o, fwd, {-5, 0, 1}, {0, 0, -1}) == 2);
        CHECK(mc.PickFlyby(o, fwd, {0, 0, -5}, {-1, 0, 0}) == 3);  // behind, a quarter turn: the fly reverse
    }
    // ZeroFile::ReadToken: forward only; a missing token leaves the file at its end
    static const char ini[] = "[MAIN]\n_A = 1.5, 2.5\n_N = 4\n_B = 3.0\n_C = 7.0\n";
    ZeroFile::ResetMemFiles();
    ZeroFile::AddMemFiles({{CalcLowerCRC("t.ini"), reinterpret_cast<const uint8_t*>(ini), sizeof ini - 1}}, &g_checks);
    {
        ZeroFile::AddMemFiles({{CalcLowerCRC("t.ini"), reinterpret_cast<const uint8_t*>(ini), 2}}, ini);
        const auto files = ZeroFile::MemoryFiles();
        CHECK(files.size() == 2 && files.front().size == ZeroFile::FindMemFile("t.ini")->size &&
              files.back().size == sizeof ini - 1);
        ZeroFile::DelMemFiles(ini);
        CHECK(ZeroFile::MemoryFiles().size() == 1);
        ZeroFile zf("t.ini", "rb");
        float a = 0, b = 0, x = 0;
        int n = 0;
        CHECK(zf.IsOpen() && zf.ReadToken("_a", " = %f, %f", &a, &b) == 2 && a == 1.5f && b == 2.5f);
        CHECK(zf.ReadToken("_N", " = %d", &n) == 1 && n == 4);
        CHECK(zf.ReadToken("_C", " = %f", &x) == 1 && x == 7.0f);
        CHECK(zf.ReadToken("_B", " = %f", &x) == -1);  // behind the position: not found any more
    }
    ZeroFile::ResetMemFiles();
    CHECK(DirectStreamPath("D:\\Chapters\\training1.pak") == "Chapters\\train1.pak" &&
          DirectStreamPath("D:\\Chapters\\shell.ptr") == "Chapters\\shell.ptr" &&
          DirectStreamPath("D:\\Chapters\\Chapter1_1.pak") == "Chapters\\chap1_1.pak");
    CHECK(LightmapNameForPak("D:\\Chapters\\training1.pak") == "lightmap/train1.LM" &&
          LightmapNameForPak("D:\\Chapters\\Epilogue2.pak") == "lightmap/DL2.LM");
}

// CAIManager: the US fire teams by "team<n>", role 4 leads its team, role 5 leads the squad, others unteamed
static void testTeams() {
    {
        auto* ai = CAIManager::Get();
        ai->Reset();
        CSoldier bodies[4];
        for (int i = 0; i < 4; ++i) {
            auto* s = ai->NewSoldier(i + 1, &bodies[i], i + 1, 0);
            bodies[i].aiSoldier = s;
            ai->AddUSSoldier(s, kTeam0);
        }
        auto* t = ai->GetTeamFromUI(1);
        bodies[3].radio = 17;
        for (int mask : {8, 14, 15, 7, 5, 0, 3, 9, 6, 0, 1, 2, 4, 10, 11, 12, 13, 0}) {
            squadSettings.excluded[0] = mask;
            ai->Update(.02f);
            int count = 0;
            for (int i = 3; i >= 0; --i) {
                auto* member = RosterMember(1, i + 1);
                CHECK(member == bodies[i].aiSoldier);
                CHECK(RemovedFromRoster(member) == bool(mask & (1 << i)));
                if (mask & (1 << i)) continue;
                if (!count) CHECK(t->leader == member && bodies[i].radio == 17);
                CHECK(member->role == 4 - count && member->slot == member->role - 1);
                ++count;
            }
            CHECK(int(t->soldiers.size()) == count && int(ai->GetHumanTargetList().size()) == count);
            CHECK(bool(t->leader) == (count != 0));
        }
        ai->Reset();
        CHUDCmd::Get()->Reset();
        auto* first = ai->NewSoldier(1, &bodies[0], 1, 0);
        auto* leader = ai->NewSoldier(2, &bodies[3], 4, 0);
        bodies[0].aiSoldier = first;
        bodies[3].aiSoldier = leader;
        auto* charlie = ai->AddThirdAssetMember(first, leader);
        squadSettings.Include(3, 4, false);
        ai->Update(.02f);
        CHECK(charlie->leader == first && RemovedFromRoster(leader));
        squadSettings.Include(3, 4, true);
        ai->Update(.02f);
        CHECK(charlie->leader == leader && first->role == 1 && first->slot == 0);
        squadSettings.Include(3, 1, false);
        ai->Update(.02f);
        CHECK(ai->RemoveThirdAssetMember(first) && !RosterMember(3, 1));
        CHECK(ai->RemoveThirdAssetMember(leader) && !ai->GetTeamFromUI(3));
        squadSettings = {};
        ai->Reset();
        CHUDCmd::Get()->Reset();
    }
    {
        auto* ai = CAIManager::Get();
        ai->Reset();
        CSoldier bodies[4];
        CAISoldier* members[4];
        for (int i = 0; i < 4; ++i) {
            members[i] = ai->NewSoldier(i + 1, &bodies[i], i + 1, 0);
            ai->AddUSSoldier(members[i], kTeam1);
        }
        auto* t = members[3]->team;
        bodies[3].radio = 17;
        bodies[3].bodyState = 4;
        ai->RemoveCasualty(*members[3]);
        CHECK(t->leader == members[2] && members[2]->leader && !members[3]->leader);
        CHECK(t->soldiers.size() == 3 && members[3]->team == t && ai->Unteamed().front() == members[3]);
        CHECK(bodies[2].radio == 17 && bodies[3].radio == -1);
        for (int i = 0; i < 3; ++i) CHECK(members[i]->role == i + 2 && members[i]->slot == i + 1);
        bodies[3].Revive();
        members[3]->flags98 |= 1ull << 32;
        bodies[3].lodPos = {16, 0, 0};
        ai->UpdateTreatment();
        CHECK(t->leader == members[2] && bodies[2].radio == 17);
        bodies[3].lodPos = {15, 0, 0};
        t->flags200 |= 4;
        ai->UpdateTreatment();
        CHECK(t->leader == members[2] && bodies[2].radio == 17);
        t->flags200 &= ~4u;
        ai->UpdateTreatment();
        CHECK(bodies[3].bodyState == 0 && t->leader == members[3] && !members[2]->leader);
        CHECK(bodies[3].radio == 17 && bodies[2].radio == -1 && ai->Unteamed().empty());
        for (int i = 0; i < 4; ++i) CHECK(members[i]->role == i + 1 && members[i]->slot == i);
        bodies[3].bodyState = 4;
        ai->RemoveCasualty(*members[3]);
        bodies[1].bodyState = 6;
        ai->RemoveCasualty(*members[1]);
        CHECK(t->leader == members[2] && members[0]->role == 3 && bodies[2].radio == 17);
        ai->Reset();
    }
    CAIManager* ai = CAIManager::Get();
    ai->Reset();
    CAISoldier* a = ai->NewSoldier(1, nullptr, 3, 0);
    CAISoldier* b = ai->NewSoldier(2, nullptr, 4, 0);
    CAISoldier* c = ai->NewSoldier(3, nullptr, 2, 0);
    CAISoldier* o = ai->NewSoldier(4, nullptr, 0, 1);
    ai->AddUSSoldier(a, kTeam0);
    ai->AddUSSoldier(b, kTeam0);
    ai->AddUSSoldier(c, kTeam1);
    ai->AddSoldier(o, 0);
    ai->AddUSSoldier(a, kTeam0);  // already in the team: left alone
    const CAITeam* t0 = ai->GetTeamFromUI(1);
    CHECK(t0 && t0->soldiers.size() == 2 && t0->soldiers.front() == b && t0->leader == b && b->leader && !a->leader);
    CHECK(UIGetTeamID(t0) == 1 && UIGetTeamID(ai->GetTeamFromUI(2)) == 2 && !ai->GetTeamFromUI(2)->leader);
    CHECK(ai->Unteamed().size() == 1 && ai->Unteamed()[0] == o && !ai->GetTeamFromUI(3) && !ai->SquadLeader());
    auto* charlie = ai->PrepareThirdAsset();
    CHECK(charlie && charlie->hasBuddyTeams && charlie->soldiers.empty());
    CHECK(ai->PrepareThirdAsset() == charlie && !ai->GetTeamFromUI(3));
    auto* member = ai->NewSoldier(5, nullptr, 1, 0);
    auto* leader = ai->NewSoldier(6, nullptr, 4, 0);
    ai->AddSoldier(member, 0);
    ai->AddSoldier(leader, 0);
    // Four humans, squad, three parent/buddy triples, then the member.
    CHECK(member->scanRegistration == 15);
    CHECK(ai->AddThirdAssetMember(member, leader) == charlie);
    CHECK(charlie->leader == leader && !member->leader && charlie->soldiers.size() == 2);
    CHECK(ai->RemoveThirdAssetMember(member) && ai->GetTeamFromUI(3) == charlie);
    CHECK(ai->RemoveThirdAssetMember(leader) && !ai->GetTeamFromUI(3));
    CHECK(!member->team && !leader->team && !charlie->leader && charlie->soldiers.empty());
    ai->MakeThirdAsset(o, member, leader);
    CHECK(ai->GetTeamFromUI(3) == charlie && charlie->leader == leader);
    CHECK(o->team == charlie && charlie->soldiers.size() == 2 && ai->Unteamed().empty());
    CHECK(ai->GetHumanTargetList().size() == 5);
    CHECK(ai->NewSoldier(7, nullptr, 0, 1)->scanRegistration == 17);
    ai->Reset();
}

// the pads -> CInputMapManager (device 5) -> CHUDCmd: the left stick opens the movement cursor state, Circle closes
// it, Triangle switches teams (a hold: the third asset, none here), L1 zooms the main camera
static void testHudInput() {
    CAIManager* ai = CAIManager::Get();
    ai->Reset();
    CAISoldier* a = ai->NewSoldier(1, nullptr, 4, 0);
    CAISoldier* b = ai->NewSoldier(2, nullptr, 4, 0);
    ai->AddUSSoldier(a, kTeam0);
    ai->AddUSSoldier(b, kTeam1);
    CHUDCmd* hud = CHUDCmd::Get();
    hud->Reset();
    hud->InitHandlerSetup();
    hud->currTeam = 1, hud->viewed = hud->selected = a;
    hud->EarlySetup();
    CInputMapManager* im = CInputMapManager::Get();
    im->Reset();
    for (int d = 1; d <= 6; ++d) CInput::SetCapture(d, nullptr);
    CInput::SetCapture(5, hud);
    std::array<short, 25> axes{};
    std::array<bool, 0x138> buttons{};
    auto tick = [&](int n = 1) {
        for (int i = 0; i < n; ++i) im->UpdateFrom(axes.data(), buttons.data(), 0.02f);
    };
    CHECK(hud->State() == &CHUDInactiveState::s_Instance);
    for (auto mode : {coop::Mode::Split, coop::Mode::Online}) {
        coop::Configure(mode);
        CHECK(coop::CanCommand(1) && !coop::CanCommand(2) && coop::CanCommand(3));
        CHECK(!coop::CanCommand(0) && !coop::CanCommand(4));
        buttons[0x100 + Input::kFace11] = true;
        tick();
        buttons[0x100 + Input::kFace11] = false;
        tick();
        CHECK(hud->GetCurrTeam() == 1 && hud->viewed == a);
        {
            coop::PlayerScope player(coop::Owner(2));
            auto* bravo = CHUDCmd::Get();
            CHECK(bravo != hud && bravo->GetDefaultTeam() == 2);
            CHECK(!bravo->SwitchTeams(1, true) && !bravo->SwitchTeams(3, true));
            CHECK(coop::CanCommand(2));
        }
        CHECK(CHUDCmd::Get() == hud && hud->GetDefaultTeam() == 1);
    }
    coop::Configure(coop::Mode::Split);
    Input::axisValue[8] = 27776;
    Input::buttonValue[0x100 + 14 + Input::kFace9] = 1;
    im->Update(.02f);
    CHECK(!im->GetDigital(5, 0x138 + Input::kFace9) && im->GetAnalog(5, 1) == 0);
    auto* alphaCamera = CCameraManager::Get();
    {
        coop::PlayerScope bravo(coop::Player::Two);
        CHECK(CCameraManager::Get() != alphaCamera);
        auto* second = CHUDCmd::Get();
        second->SetTimeStamp(1, 120);
        second->SetTimeStamp(2, 30);
        second->SetTimeStamp(4, 5);
        CHECK(hud->GetTimeStamp(1) == 120 && hud->GetTimeStamp(2) == 30);
        CHECK(hud->GetTimeStamp(4) != 5);
        second->SetTimeStamp(1, 0);
        second->SetTimeStamp(2, 0);
        second->SetTimeStamp(4, 0);
        CHECK(CInput::GetDigital(5, 0x138 + Input::kFace9) && CInput::GetAnalog(5, 1) > .8f);
    }
    Input::Reset();
    coop::Configure(coop::Mode::Solo);
    axes[2] = 27776;  // pad 1 left stick up (0x6c80: Input's full deflection)
    tick();
    CHECK(hud->State() == &CHUDMoveCursorState::s_Instance && CInput::GetAnalog(5, 1) > 0.8f);
    axes[2] = 0;
    buttons[0x100 + Input::kFace9] = true;  // Circle (in a mission)
    tick();
    CHECK(hud->State() == &CHUDMoveCursorState::s_Instance && CInput::GetDigital(5, 0x138 + Input::kFace9));
    buttons[0x100 + Input::kFace9] = false;
    tick();
    CHECK(hud->State() == &CHUDInactiveState::s_Instance);
    buttons[0x100 + Input::kFace11] = true;  // Triangle: on release, Alpha -> Bravo
    tick();
    CHECK(hud->currTeam == 1);
    buttons[0x100 + Input::kFace11] = false;
    tick();
    CHECK(hud->currTeam == 2 && hud->viewed == b && hud->selected == b);
    buttons[0x100 + Input::kFace11] = true;  // held past the 0.5 s repeat: no third asset, the release after it
    tick(40);                                // (event 3) does not switch
    buttons[0x100 + Input::kFace11] = false;
    tick();
    CHECK(hud->currTeam == 2);
    CMainCamera* cam = CCameraManager::Get()->Main();
    cam->flags = 0;
    axes[5] = 0x7fff;  // L1
    tick();
    CHECK((cam->flags & 8) && (hud->flags & 0x80));
    axes[5] = 0;
    tick();
    CHECK(!(cam->flags & 8) && !(hud->flags & 0x80));
    CInput::SetCapture(5, nullptr);
    hud->Reset();
    ai->Reset();
}

static void testReplayDisplay() {
    render::DisplayList hidden;
    const auto options = UIConfig::Get()->uiOpt;
    UIConfig::Get()->uiOpt |= 0x200;
    SubmitReplay({&hidden}, 10, 20, false, false);
    UIConfig::Get()->uiOpt = options;
    SubmitReplay({&hidden}, 0, 0, false, false);
    CHECK(hidden.draws().empty());

    auto marker = [](const char* name, uint32_t time, bool paused, bool fast, float centre) {
        render::DisplayList list;
        SubmitReplay({&list}, time, 1000, paused, fast);
        const auto* surface = XBVideoUseSurface(name);
        CHECK(surface != nullptr);
        if (!surface) return;
        const auto draw = std::find_if(list.draws().begin(), list.draws().end(), [&](const render::Draw& d) {
            return d.state.texture == surface->material.texture;
        });
        CHECK(draw != list.draws().end());
        if (draw == list.draws().end()) return;
        CHECK(draw->count == 6 && draw->state.anchor == render::Anchor::Centre);
        const auto& topLeft = list.vertices()[draw->first];
        CHECK(near(topLeft.x, 320 + (centre - 32 - 320) * 1.1f, 0.08f));
    };
    marker("ind_1.tga", 0, false, false, 100);
    marker("ind_2.tga", 500, false, true, 320);
    marker("ind_pause.tga", 1000, true, true, 540);
}

static void testDPadPanels() {
    auto* dpad = CHUDDPad::Get();
    CHECK(dpad->Verify());
    dpad->SetSelectedSoldier(3);  // Alpha autorifleman, west panel.
    for (int i = 0; i < 20; ++i) dpad->Update(0.02f, 1);
    CHECK(near(dpad->tilt[0], 0.4f));

    render::DisplayList list;
    dpad->Submit({&list, render::Anchor::Left});
    // Corners sampled from the 4:3 reference with the west tilt at its clamp.
    const auto panel = [&](int texture, float left, float top, float right, float bottom, float nearQ, float farQ) {
        const auto* surface = XBVideoUseSurface(HUDConfig().dpad.textures[texture]);
        CHECK(surface != nullptr);
        if (!surface) return;
        const auto draw = std::find_if(list.draws().begin(), list.draws().end(), [&](const render::Draw& item) {
            return item.state.texture == surface->material.texture;
        });
        CHECK(draw != list.draws().end());
        if (draw == list.draws().end()) return;
        CHECK(draw->count >= 6 && draw->state.anchor == render::Anchor::Left);
        if (draw->count < 6) return;
        const auto& topLeft = list.vertices()[draw->first + 1];
        const auto& bottomRight = list.vertices()[draw->first + 5];
        CHECK(near(topLeft.x, left, 0.08f) && near(topLeft.y, top, 0.08f));
        CHECK(near(bottomRight.x, right, 0.08f) && near(bottomRight.y, bottom, 0.08f));
        CHECK(near(topLeft.q, nearQ, 1e-5f) && near(bottomRight.q, farQ, 1e-5f));
        CHECK(near(bottomRight.s / bottomRight.q, 1.0f) && near(bottomRight.t / bottomRight.q, 1.0f));
    };
    panel(0x1d, 6.75f, 281.9375f, 169.3125f, 324.125f, 0.667352f, 0.667352f);
    panel(0x2b, 67.75f, 361.75f, 107.3125f, 399.125f, 0.684253f, 0.649962f);
    panel(3, 27.5625f, 360.8125f, 72.0625f, 400.9375f, 0.719198f, 0.680617f);

    // PCSX2 UpdateState with team three, varying +0x1008 and the HUD count.
    auto* settings = CSettings::Get();
    const int savedIndex = settings->missionIndex;
    const auto savedCount = dpad->teamThreeCount;
    auto panels = [&](int index, unsigned count, int west, int east) {
        settings->missionIndex = index;
        dpad->teamThreeCount = count;
        dpad->Update(0.0f, 3);
        CHECK(dpad->texture(0x6c / 4) == west && dpad->texture(0x78 / 4) == 0 &&
              dpad->texture(0x84 / 4) == east);
    };
    panels(3, 1, 0, 0);
    panels(3, 2, 0, 5);
    panels(4, 1, 0, 0);
    panels(4, 2, 3, 0);
    panels(4, 3, 3, 5);
    settings->missionIndex = savedIndex;
    dpad->teamThreeCount = savedCount;

    list.clear();
    dpad->mode = 1;
    dpad->SetSelectedGrenade(1);
    dpad->Update(0.0f, 1);
    dpad->Submit({&list, render::Anchor::Left});
    panel(dpad->texture(0x40 / 4), 70.0625f, 370.375f, 92.4375f, 391.3125f, 0.682253f, 0.662881f);
}

static void testWarningPose(const CSoldier& source) {
    // SelfPreservationAction::Update 0x264760 uses a separate idle
    // clip for each posture. Exercise both exit paths with level data.
    for (int posture : {IDLE_STD, IDLE_KNL, IDLE_PRN}) {
        CSoldier body;
        body.set = source.set;
        body.tables = source.tables;
        body.pose.resize(source.pose.size());
        body.idleReq = posture;
        body.QueueAnim(HumanAnim::IDLE, posture, 0, 0, body.tables->transitions[posture][posture][0], {}, 0, 1, 1);
        CAISoldier s;
        s.body = &body;
        s.human = &body;
        s.incomingProjectile = 1;  // object has expired before recovery
        CAISoldierSelfPreservationAction action;
        CHECK(action.Setup(s));
        CHECK(action.Update(1));
        CHECK(action.Update(.02f));
        CHECK(body.customIdle);
        for (int i = 0; i < 250 && !body.IsCustomIdle(); ++i) body.Tick(.02f);
        CHECK(body.IsCustomIdle());
        const char* loop = posture == IDLE_PRN ? "sld1_prnCov_idle" :
                           posture == IDLE_KNL ? "sld1_knlCov_idle" : "sld1_stdCov_idle";
        CHECK(body.customIdle && body.customIdle->nameCrc == CalcStrCRC(loop));
        if (posture == IDLE_KNL) action.Finish(false);
        else action.Update(3);
        for (int i = 0; i < 250 && !body.IsIdle(); ++i) {
            body.Tick(.02f);
            if (!action.Finished()) action.Update(.02f);
        }
        CHECK(action.Finished() && !body.customIdle && body.IsIdle(posture));
    }
}

static void testPickupData(const CSoldier& source, bool cinematic) {
    CHECK(CCinematicManager::Get()->CacheCinFiles(true));
    ZeroWorld world;
    world.Scene().nodes = source.world->Scene().nodes;
    CSoldier patient, helper;
    patient.world = &world;
    patient.node = source.node;
    patient.bones = source.bones;
    patient.effectors[0] = source.effectors[0];
    patient.physicsActive = true;
    patient.pose.resize(patient.bones.size());
    patient.ragdoll = source.ragdoll;
    patient.set = helper.set = source.set;
    helper.tables = source.tables;
    helper.pose.resize(patient.pose.size());
    patient.Down();
    if (cinematic) patient.bodyState = 6;
    OneWorldStepPerFrame();
    auto step = [&] {
        helper.Tick(.02f);
        patient.Update(.02f);
        UpdateCosmeticRagdolls({&patient}, .02f);  // the mission's ragdoll pass after the objects
        patient.ApplyPose(world);
    };
    for (int i = 0; i < 100; ++i) step();
    patient.ragdoll.SetCarryPose();
    for (int i = 0; i < 150 && !patient.ragdoll.CarryReady(); ++i) step();
    CHECK(patient.ragdoll.CarryReady());
    const auto chest = [&] { return world.World(patient.ragdoll.parts[4].node).Translation().y; };
    const float down = chest();
    if (cinematic) {
        // MoveAid approaches from the feet. The south clip walks into
        // position, so the helper must keep the approach transform.
        auto axis = patient.GetHeadPos() - patient.curPos;
        axis.y = 0;
        const auto facing = scene::Normalize(axis);
        const auto start = patient.lodPos - facing * 1.73495f;
        helper.curPos = start;
        helper.curAngle = std::atan2(facing.x, facing.z);
        CHECK(helper.PickUpForCinema(patient));
        CHECK(Dot(helper.curPos - start, helper.curPos - start) == 0);
        const auto target = patient.lodPos;
        for (int i = 0; i < 300 && patient.bodyBlendTime < 0; ++i) step();
        CHECK(patient.bodyBlendTime >= 0);
        const auto offset = helper.curPos - target;
        CHECK(offset.x * offset.x + offset.z * offset.z < .1f * .1f);
    } else {
        auto axis = patient.GetHeadPos() - patient.curPos;
        axis.y = 0;
        const auto forward = scene::Normalize(axis);
        const scene::Vec3 facing{forward.z, 0, -forward.x};
        const auto start = patient.lodPos - facing * 1.1423f;
        helper.curPos = start;
        helper.curAngle = std::atan2(facing.x, facing.z);
        CHECK(helper.PickUp(patient, CSoldier::Approach::East));
        CHECK(Dot(helper.curPos - start, helper.curPos - start) == 0);
    }
    for (int i = 0; i < 1000 && !helper.IsIdle(IDLE_KNL_CARRY); ++i) step();
    CHECK(helper.IsIdle(IDLE_KNL_CARRY));
    CHECK(patient.carrier == &helper && !patient.ragdoll.motion.empty());
    const float lifted = chest();
    CHECK(lifted > down + .3f);
    CHECK(cinematic ? helper.LowerBody("sld1_carrySecure_toStd_W") : helper.Deliver());
    for (int i = 0; i < 500 && !helper.IsIdle(IDLE_STD); ++i) step();
    CHECK(helper.IsIdle(IDLE_STD));
    // SetIsBody(false) 0x112458 sets +0x650: the laid body keeps the
    // clip's last pose on the ground (Update 0x11b680 skips SetBonesToRB).
    CHECK(patient.bodyReleased && !patient.ragdoll.motion.empty());
    patient.carrier = nullptr;
    helper.carried = nullptr;
    const float laid = chest();
    for (int i = 0; i < 100; ++i) step();
    std::printf("%s chest height %g to %g, released %g\n", cinematic ? "cinema" : "pickup",
                double(down), double(lifted), double(chest()));
    CHECK(chest() < lifted - .3f);
    CHECK(chest() == laid);
}

// PAL afterwelcome14, human 3 at the court fountain. A root step
// through this corner used to strand the soldier outside the cellmap.
static int courtPathTests() {
    const char* env = std::getenv("FSW_TEST_INSTALL");
    if (!env) return 77;
    MMI::SetBOLTPath(env);
    ResetFSWFileSystem();
    GameState state;
    CHECK(LoadLevel("D:\\Chapters\\Epilogue3.pak", state));
    if (g_failures) return g_failures;
    InitLevel();
    static MissionLevel mission;
    CHECK(LoadMission(CurrentLevel()->pak, "Epilogue3", false, &mission));
    if (g_failures) return g_failures;
    auto* team = CAIManager::Get()->GetTeamFromUI(1);
    CHECK(team && !team->soldiers.empty());
    if (g_failures) return g_failures;
    auto* actor = team->soldiers.front();
    CHECK(actor->name == CalcStrCRC("Shehadi") && actor->human);
    if (g_failures) return g_failures;
    auto* map = CAICellmap::Get();
    actor->cacheCell = map->GetCell({-56.85f, .25f, -66.48f});
    CHECK(actor->cacheCell && !map->GetCell({-56.7f, .25f, -65.2f}));
    const struct { float stepZ, x, z; } contacts[] = {
        {-65.80f, -56.75187f, -65.92010f},
        {-65.65f, -56.95540f, -65.79470f},
        {-65.50f, -57.05080f, -65.73378f},
    };
    // Isolate the root samples from the level's initial neck pose.
    // With the neck restored, a leaning pose can shift the root again.
    const int neck = actor->human->effectors[0];
    for (const auto& sample : contacts) {
        actor->human->effectors[0] = -1;
        actor->human->SetCurrPosition({-56.7f, .25f, sample.stepZ});
        actor->human->ResolveClosedEdges();
        const auto p = actor->human->curPos;
        CHECK(std::fabs(p.x - sample.x) < .001f && std::fabs(p.z - sample.z) < .001f);
        CHECK(p.y == .25f && map->GetCell(p));
        actor->human->effectors[0] = neck;
        actor->human->SetCurrPosition({-56.7f, .25f, sample.stepZ});
        actor->human->ResolveClosedEdges();
        std::vector<scene::Vec3> path;
        CHECK(Pathfind(actor->human->curPos, {-39.6f, .5f, -65.5f}, actor, true, &path));
    }
    return g_failures;
}

// Chapter 11, the crates beside the west tracks. The path search leads through a gap 0.3 wide between two of them. The
// original's steps (50 fields a second, two to four of them a frame) get every man through within three seconds.
static int crateGapTests() {
    const char* env = std::getenv("FSW_TEST_INSTALL");
    if (!env) return 77;
    MMI::SetBOLTPath(env);
    ResetFSWFileSystem();
    GameState state;
    CHECK(LoadLevel("D:\\Chapters\\Chapter6_2.pak", state));
    if (g_failures) return g_failures;
    InitLevel();
    static MissionLevel mission;
    CHECK(LoadMission(CurrentLevel()->pak, "Chapter6_2", false, &mission));
    if (g_failures) return g_failures;
    auto* team = CAIManager::Get()->GetTeamFromUI(1);
    CHECK(team && !team->soldiers.empty() && team->soldiers.front()->human);
    if (g_failures) return g_failures;
    auto* man = team->soldiers.front();
    auto& body = *man->human;
    auto* map = CAICellmap::Get();
    for (const float rate : {20.f, 30.f, 60.f}) {
        body.StopMoving();
        for (int i = 0; i < 5 * int(rate) && !body.IsIdle(); ++i) body.Update(1 / rate);
        body.SetInitialPosition(*body.world, {-1.0f, .1f, -130.4f});
        man->cacheCell = map->GetCell(body.curPos);
        CHECK(man->cacheCell);
        const std::vector<scene::Vec3> way{{-4.09f, 0, -131.70f}, {-6.73f, 0, -131.39f}, {-12.88f, .3f, -132.69f}};
        CHECK(body.SetPath(way, MOVE_RUN, IDLE_KNL, {-1, 0, 0}, false));
        float inGap = 0;
        for (int i = 0; i < 12 * int(rate) && body.curPos.x > -12; ++i) {
            body.Update(1 / rate);
            man->cacheCell = map->GetCell(body.curPos, nullptr);
            if (body.curPos.x < -6.2f && body.curPos.x > -7) inGap += 1 / rate;
        }
        std::printf("crate gap at %g steps a second: %.2f s, then at %.2f %.2f\n", double(rate), double(inGap),
                    double(body.curPos.x), double(body.curPos.z));
        CHECK(body.curPos.x <= -12 && inGap < 3);
    }
    // A narrow gap that the original's steps don't get him through, however long he runs against it
    body.StopMoving();
    for (int i = 0; i < 300 && !body.IsIdle(); ++i) body.Update(1 / 60.f);
    body.SetInitialPosition(*body.world, {-8.3f, .1f, -132.95f});
    man->cacheCell = map->GetCell(body.curPos);
    CHECK(man->cacheCell);
    CHECK(body.SetPath({{-8.3f, 0, -132.95f}, {-6.7f, 0, -132.95f}}, MOVE_RUN, IDLE_KNL, {1, 0, 0}, false));
    for (int i = 0; i < 600; ++i) {
        body.Update(1 / 60.f);
        man->cacheCell = map->GetCell(body.curPos, nullptr);
    }
    std::printf("against the narrow gap: at %.2f %.2f\n", double(body.curPos.x), double(body.curPos.z));
    CHECK(body.curPos.x > -8.2f && body.curPos.x < -7.4f);
    return g_failures;
}

// Lesson 4 waits after each bound until the four men stand in the places of the move (CAIMoveFormationDoneTrigger): the
// bound ends without a message, so only their places can tell.
static int boundPlacesTests() {
    const char* env = std::getenv("FSW_TEST_INSTALL");
    if (!env) return 77;
    MMI::SetBOLTPath(env);
    ResetFSWFileSystem();
    GameState state;
    CHECK(LoadLevel("D:\\Chapters\\training1.pak", state));
    if (g_failures) return g_failures;
    InitLevel();
    static MissionLevel mission;
    CHECK(LoadMission(CurrentLevel()->pak, "training1", false, &mission));
    if (g_failures) return g_failures;
    auto* ai = CAIManager::Get();
    for (int id : {1, 2}) {
        auto* team = ai->GetTeamFromUI(id);
        CHECK(team && team->leader && team->soldiers.size() == 4);
        if (g_failures) return g_failures;
        const auto goal = team->leader->GetFeetPos() + scene::Vec3{1.5f, 0, 1.5f};
        fsw::script::CAIMoveFormationDoneTrigger done(team->crc, goal, 4.0f);
        const auto places = ai->PreviewFormation(team, goal, nullptr, true);
        const auto put = [&](CAISoldier* man, float aside) {
            const auto& place = places.positions[size_t(man->role - 1)];
            man->human->SetInitialPosition(*man->human->world, place + scene::Vec3{aside, 0, 0});
        };
        for (auto* man : team->soldiers) put(man, 0);
        CHECK(done.Update(0));
        for (auto* man : team->soldiers) {
            put(man, 2.2f);
            CHECK(!done.Update(0));
            put(man, 1.8f);
            CHECK(done.Update(0));
            put(man, 0);
        }
    }
    return g_failures;
}

// PAL baggage4, tick 13008. The route to the locator uses two
// neighboring corners of a prop that straddles several floor cells.
static int baggagePathTests() {
    const char* env = std::getenv("FSW_TEST_INSTALL");
    if (!env) return 77;
    MMI::SetBOLTPath(env);
    ResetFSWFileSystem();
    GameState state;
    CHECK(LoadLevel("D:\\Chapters\\Chapter2_2.pak", state));
    if (g_failures) return g_failures;
    InitLevel();
    static MissionLevel mission;
    CHECK(LoadMission(CurrentLevel()->pak, "Chapter2_2", false, &mission));
    if (g_failures) return g_failures;
    // PAL baggage4, the sole SWPN scene root and its locator basis.
    CHECK(CSceneManager::Get()->occlusionColour == 0xff604433u);
    const auto& placed = CPropManager::Get()->StationaryWeapons();
    CHECK(placed.size() == 1);
    if (!placed.empty()) {
        const auto& object = *placed.front();
        const auto pos = mission.world.World(object.root).Translation();
        CHECK(mission.world.NodeAt(object.root).nameCrc == 0xa8fb5526u);
        CHECK(near(pos.x, -74.6464f, .001f) && near(pos.y, 10.4653f, .001f) && near(pos.z, 471.1528f, .001f));
        CHECK(object.position >= 0 && near(object.direction.z, -1, .001f));
    }
    const auto* goal = script::CScriptManager::Get()->GetSpawnLocator("LCE40Pt1");
    CAISoldier* actor = nullptr;
    for (auto* s : CAIManager::Get()->AllSoldiers())
        if (s->name == CalcStrCRC("OFE40")) actor = s;
    CHECK(goal && actor);
    if (!goal || !actor) return g_failures;
    std::vector<scene::Vec3> path;
    CHECK(Pathfind(actor->GetFeetPos(), goal->pos, actor, true, &path));
    CHECK(path.size() > 2);
    if (path.empty()) return g_failures;
    CHECK(near(path.back().x, goal->pos.x, .001f) && near(path.back().z, goal->pos.z, .001f));
    auto* map = CAICellmap::Get();
    for (size_t i = 1; i < path.size(); ++i) {
        auto* cell = map->GetCell(path[i - 1]);
        CHECK(cell && !map->LineCellCollides(cell, path[i - 1], path[i], nullptr, nullptr, nullptr,
                                             false, nullptr, nullptr, false, false));
    }
    // PAL baggage4, OnPlay at 12291 without pause or end notifications.
    auto* scripts = script::CScriptManager::Get();
    const auto* box = scripts->GetTriggerBox(CalcStrCRC("TRKillAGuy"));
    auto* team = CAIManager::Get()->GetTeamFromUI(1);
    const auto aside = CalcStrCRC("BHSCR4I3Baggage");
    CHECK(box && team && team->leader && team->leader->body);
    if (box && team && team->leader && team->leader->body) {
        CHECK(!scripts->completedBehaviors.contains(aside));
        team->leader->body->lodPos = box->transform.Translation();
        for (int i = 0; i < 3; ++i) scripts->Update(.02f);
        CHECK(scripts->completedBehaviors.contains(aside));
    }
    return g_failures;
}

// PAL court7, CFSWTechnicalVehicle 0x128deb0. Feed the measured chassis
// pose to the mission mesh so the test isolates the crew attachment.
static int vehicleDataTests() {
    const char* env = std::getenv("FSW_TEST_INSTALL");
    if (!env) return 77;
    MMI::SetBOLTPath(env);
    ResetFSWFileSystem();
    GameState state;
    CHECK(LoadLevel("D:\\Chapters\\Chapter4_1.pak", state));
    if (g_failures) return g_failures;
    InitLevel();
    static MissionLevel mission;
    script::Chapter4Register();
    MMI::SetBootLogSink([](const char* line) {
        if (std::strstr(line, "Technical") || std::strstr(line, "HelpingHands")) std::puts(line);
    });
    CHECK(LoadMission(CurrentLevel()->pak, "Chapter4_1", false, &mission));
    if (g_failures) return g_failures;
    CHECK(CSceneManager::Get()->occlusionColour == 0xff454545u);
    // court7, CFlagManager +4 and last authored anchor.
    CHECK(mission.sim.flags.Count() == 7);
    CHECK(mission.data.flags.size() == 7);
    if (mission.sim.flags.Count() == 7) {
        const auto& last = mission.data.flags.back();
        CHECK(last.banner && last.columns == 6 && last.rows == 8);
        CHECK(near(last.origin.x, -.973191f, .001f) && near(last.origin.z, -63.174644f, .001f));
        const auto node = mission.sim.flags.Node(6);
        auto& sc = mission.world.Scene();
        const auto& prim = sc.meshes[sc.nodes[node].mesh].prims.front();
        CHECK(sc.materials[prim.material].surfaces[0] >= 0);
        const auto& mesh = *prim.geometry;
        CHECK(mesh.vertices.size() == 48 && mesh.indices.size() == 210);
        CHECK(prim.colours->rgba.size() == 48 && prim.colours->rgba.front() == 0x80646464u);
        const auto at = [&](size_t i) {
            const auto* v = mesh.vertices[i].pos;
            return mission.world.World(node).Translation() + scene::Vec3{v[0], v[1], v[2]};
        };
        const auto top = at(0), free = at(42);
        for (int i = 0; i < 10; ++i) mission.sim.flags.Update(mission.world, 1.f / 30.f);
        CHECK(near(at(0).y, top.y, .0001f) && at(42).y < free.y);
        const auto before = at(42);
        for (auto& object : sc.objects)
            if (object.node == node) object.visible = false;
        mission.sim.flags.UpdateVisibility(sc);
        mission.sim.flags.Update(mission.world, 1.f / 30.f);
        CHECK(at(42).y == before.y);
    }
    // PAL court7 and ruins7 have nine updating CPermanentTrigger
    // objects (five easy). The added 840147068 updates on both difficulties.
    int updating = 0, easy = 0;
    for (const auto& setter : mission.data.permanentTriggers) {
        if (!setter.update) continue;
        ++updating;
        easy += setter.easy;
    }
    CHECK(updating == 10 && easy == 6);
    auto& world = mission.world;
    CSoldier* crew = nullptr;
    for (auto* actor : CAIManager::Get()->AllSoldiers())
        if (actor->name == CalcStrCRC("truck_dude")) crew = actor->human;
    CHECK(crew);
    if (!crew) return g_failures;
    CHECK(script::CScriptManager::Get()->GetScript(CalcStrCRC("Technical_Gunner")));
    CHECK(crew->invincible && !crew->aiSoldier->vehicleAvoidance && (crew->aiSoldier->actorFlags & 2));
    const scene::Mat4 chassis{{{.040741f, .009197f, -.999127f, 0}, {-.012793f, .999880f, .008682f, 0},
                               {.999088f, .012428f, .040854f, 0}, {28.343092f, .353202f, -42.999996f, 1}}};
    int attached = 0;
    for (auto* vehicle : CAIManager::Get()->GetVehicleTargetList()) {
        const int body = world.Find(vehicle->node, CalcStrCRC("Gun_body"));
        const int locator = world.Find(vehicle->node, CalcStrCRC("truck_gunner_locator"));
        if (body < 0 || locator < 0) continue;
        ++attached;
        world.SetLocal(vehicle->node, chassis);
        vehicle->Update(0);
        std::printf("court7 crew %.6f %.6f %.6f heading %.6f snap %d flags %llx\n", crew->curPos.x,
                    crew->curPos.y, crew->curPos.z, crew->curAngle, crew->groundSnap,
                    static_cast<unsigned long long>(crew->aiSoldier->flags98));
        CHECK(!crew->groundSnap && crew->GetIdlePosture() == IDLE_GNR);
        CHECK(crew->aiSoldier->flags98 & (1u << 19));
        CHECK(world.NodeAt(body).flags & 2);
        CHECK(near(crew->curPos.x, 28.277679f, .001f) && near(crew->curPos.y, .415940f, .001f) &&
              near(crew->curPos.z, -41.419445f, .001f) && near(crew->curAngle, 3.100835f, .001f));
        // Isolate the two playback completion gates and the PAL ruins7
        // down events without replaying the approach or briefing.
        auto* scripts = script::CScriptManager::Get();
        auto* team = CAIManager::Get()->GetTeamFromUI(1);
        const auto* entry = scripts->GetTriggerBox(CalcStrCRC("TRActivateTechnical"));
        CHECK(entry && team && team->leader && team->leader->body);
        if (!entry || !team || !team->leader || !team->leader->body) return g_failures;
        team->leader->body->lodPos = entry->transform.Translation();
        vehicle->bulletHits = 50;
        for (int tick = 0; tick < 570; ++tick) {
            scripts->Update(.02f);
            vehicle->Update(.02f);
        }
        // PAL ruins7, LCDisableTankZone and the two final strike gates.
        const auto& cells = CAICellmap::Get()->Cells();
        CHECK(cells.size() > 231);
        if (cells.size() <= 231) return g_failures;
        auto* tank = cells[8]->edges.at(1);
        CHECK(tank->other == cells[231].get() && tank->typeBits == 0x208);
        CHECK(cells[231]->IsBlocked() && cells[231]->edges.at(0)->typeBits == 0);
        CHECK(cells[12]->edges.at(1)->typeBits == 0x208 && cells[13]->edges.at(2)->typeBits == 0x208);
        // ruins7, CAIVehiclePointFireAction +0x30. The point is not forced.
        const auto target = vehicle->PointTarget();
        CHECK(target && Dot(*target, *target) == 0);
        // The first two streams alone leave the crew at drive.log's
        // position. A contact south of the stop starts the 119-pose turn.
        CHECK(near(crew->curPos.x, 22.43815f, .001f) && near(crew->curPos.z, -23.75685f, .001f));
        team->leader->body->SetCurrPosition({26, 0, -70});  // streets7 at 9070
        const auto eye = world.World(vehicle->node).Translation() + scene::Vec3{0, 2, 0};
        vehicle->threatTracker.Update(*vehicle, eye, true);
        CHECK(vehicle->threatTracker.ChooseThreat());
        for (int i = 0; i < 3; ++i) vehicle->Update(.02f);
        CHECK(vehicle->StreamPlaying());
        for (int i = 0; i < 200 && vehicle->StreamPlaying(); ++i) vehicle->Update(.02f);
        const auto stopped = world.World(vehicle->node);
        const auto stop = stopped.Translation();
        std::printf("second stop %.6f %.6f %.6f crew %.6f %.6f %.6f\n", stop.x, stop.y, stop.z,
                    crew->curPos.x, crew->curPos.y, crew->curPos.z);
        CHECK(!vehicle->StreamPlaying() && !vehicle->out && vehicle->PointTarget());
        CHECK(near(stop.x, 26.80771f, .01f) && near(stop.z, -22.38233f, .01f));
        CHECK(near(crew->curPos.x, 26.61594f, .01f) && near(crew->curPos.z, -20.81852f, .01f));
        const auto attachedPos = crew->curPos;
        crew->bodyState = 4;
        world.SetLocal(vehicle->node, {});
        vehicle->Update(0);
        CHECK(near(crew->curPos.z, attachedPos.z, .001f));
        world.SetLocal(vehicle->node, stopped);
        vehicle->bulletHits += 49;
        scripts->Update(.02f);
        CHECK(!vehicle->out);
        auto* cinema = CCinematicManager::Get();
        cinema->Reset();
        CHECK(cinema->CacheCinFiles(false, "Chapter4_1"));
        ++vehicle->bulletHits;
        scripts->Update(.02f);
        CHECK(vehicle->out);
        scripts->Update(.02f);
        scripts->Update(.02f);
        CHECK(!crew->invincible);
        CHECK(cinema->Current() == CalcStrCRC("C_ChapterSeven_HelpingHands"));
        CHECK(scripts->SetManualTrigger(true, CalcStrCRC("TRManTechnicalCinemaDone")) > 0);
        scripts->Update(.02f);
        CHECK(tank->typeBits == 0 && !cells[231]->IsBlocked());
        const auto count = scripts->BlockedEdges().size();
        const auto point = CalcStrCRC("LCDisableTankZone");
        scripts->BlockEdge(point, true);
        scripts->BlockEdge(point, true);
        CHECK(scripts->BlockedEdges().size() == count + 1 && cells[231]->IsBlocked());
        scripts->BlockEdge(point, false);
        CHECK(scripts->BlockedEdges().size() == count && !cells[231]->IsBlocked());
        CHECK(cells[12]->edges.at(1)->typeBits == 0x208 && cells[13]->edges.at(2)->typeBits == 0x208);
        const int mesh = world.Find(crew->node, CalcStrCRC("crewserve"));
        if (mesh >= 0) CHECK(world.NodeAt(mesh).flags & 2);
    }
    CHECK(attached == 1);
    // The parked M923 in the same checkpoint is on sloping ground.
    // Use its rigid transform and let the mission collision mesh set each height.
    int trucks = 0;
    for (auto* vehicle : CAIManager::Get()->GetVehicleTargetList()) {
        if (world.Find(vehicle->node, CalcStrID("ltwheel2")) < 0 ||
            world.Find(vehicle->node, CalcStrID("ltwheel3")) >= 0) continue;
        ++trucks;
        const scene::Mat4 truck{{{.89964f, .00121f, .43663f, 0}, {.00926f, .99972f, -.02184f, 0},
                                 {-.43653f, .02369f, .89938f, 0}, {-72.90169f, 1.71266f, -92.59265f, 1}}};
        world.SetLocal(vehicle->node, truck);
        vehicle->Update(.02f);
        const scene::Vec3 expected[] = {{-69.30601f, .65512f, -92.36393f}, {-70.52307f, .73323f, -89.85646f},
                                        {-73.46597f, .66201f, -94.37997f}, {-74.67619f, .71560f, -91.88652f},
                                        {-74.79633f, .68394f, -95.01009f}, {-75.99960f, .76257f, -92.53104f}};
        for (int i = 0; i < 6; ++i) {
            const auto name = (i % 2 ? "rtwheel" : "ltwheel") + std::to_string(i / 2);
            const int wheel = world.Find(vehicle->node, CalcStrID(name.c_str()));
            CHECK(wheel >= 0);
            if (wheel < 0) continue;
            const auto center = world.World(wheel).Translation();
            const auto diff = center - expected[i];
            std::printf("court7 %s %.6f %.6f %.6f error %.6f\n", name.c_str(), center.x, center.y, center.z,
                        std::sqrt(Dot(diff, diff)));
            CHECK(Dot(diff, diff) < .001f * .001f);
        }
    }
    CHECK(trucks == 1);
    MMI::SetBootLogSink(nullptr);
    script::Chapter4Unregister();

    return g_failures;
}

// PAL campaign and epilogues, in CUIMissionDataManager order.
static int patrolDataTests() {
    const char* env = std::getenv("FSW_TEST_INSTALL");
    if (!env) return 77;
    MMI::SetBOLTPath(env);
    ResetFSWFileSystem();
    const auto* missions = CUIMissionDataManager::Get();
    constexpr int counts[] = {8, 11, 2, 7, 10, 48, 3, 3, 6, 16, 26, 34, 3, 0};
    int dormantGoals = 0, dormantScenes = 0, dormantSaves = 0, dormantSetters = 0, cheatSetters = 0;
    CHECK(missions->Count() == std::size(counts));
    for (unsigned i = 0; i < std::size(counts) && i < missions->Count(); ++i) {
        const auto* name = InvertCRC(missions->At(i).crc);
        CHECK(name);
        if (!name) continue;
        PakView pak;
        CHECK(pak.Load(ReadFSWFile(DirectStreamPath(GetPakFilePath(name).c_str()).c_str())));
        const uint8_t* bytes = nullptr;
        size_t size = 0;
        WldFile wld;
        CHECK(pak.FindMemFile(name, &bytes, &size) && ParseWld(bytes, size, &wld));
        LevelData data;
        DecodeLevel(wld, &data);
        constexpr size_t reports[] = {8, 6, 10, 9, 7, 4, 5, 9, 7, 2, 2, 3, 2, 2};
        CHECK(data.reports.size() == reports[i]);
        std::printf("%s %zu reports\n", name, data.reports.size());
        constexpr size_t edgeCounts[] = {10, 14, 27, 14, 15, 18, 25, 10, 10, 4, 0, 3, 0, 0};
        constexpr size_t placed[] = {1, 0, 1, 1, 0, 0, 0, 1, 0, 0, 0, 1, 1, 0};
        CHECK(data.stationaryWeapons.size() == placed[i]);
        // CSceneManager +0xc6 in the fourteen PAL mission states.
        constexpr uint32_t colours[] = {
            0xff4b4b4b, 0xff464646, 0xff433d32, 0xff604433, 0xff4f4f4f, 0xff5a5249, 0xff454545,
            0xff3c3c3c, 0xff35342f, 0xff4a4a4a, 0xff46433c, 0xff4d423e, 0xff342c25, 0xff4f4f4f};
        CHECK(data.occlusionColour == colours[i]);
        CHECK(std::count_if(data.entries.begin(), data.entries.end(), [](const auto& record) {
            return record.kind == LevelEntry::NoBehavior;
        }) == (i == 3 ? 1 : i == 13 ? 4 : 0));
        constexpr size_t flags[] = {9, 0, 3, 3, 10, 0, 7, 5, 0, 0, 0, 0, 0, 10};
        CHECK(data.flags.size() == flags[i]);
        CHECK(data.cellEdges.size() == edgeCounts[i]);
        constexpr size_t changes[] = {2, 1, 2, 0, 3, 1, 1, 3, 1, 0, 0, 0, 0, 0};
        size_t changed = 0;
        for (const auto& move : data.actorMoves) {
            if (move.changeTargets.empty()) continue;
            ++changed;
            CHECK(move.changeTargets.size() == (i == 5 ? 2 : 1));
            // oscar5 and gate8 contain six multi-term or cross-actor changes.
            if (i == 4 || i == 7)
                CHECK(move.triggers.size() == (move.changeDelay == 8 ? 1 : i == 4 ? 2 : 3));
            for (auto key : move.changeTargets)
                CHECK(std::any_of(data.actorMoves.begin(), data.actorMoves.end(),
                                  [&](const auto& target) { return target.name == key; }));
        }
        CHECK(changed == changes[i]);
        for (const auto& edge : data.cellEdges)
            CHECK(std::any_of(data.spawns.begin(), data.spawns.end(),
                              [&](const auto& spawn) { return spawn.nameCrc == edge.point; }));
        for (const auto& g : data.objectives) if (!g.active) ++dormantGoals;
        for (const auto& s : data.triggeredCinemas) if (!s.active) ++dormantScenes;
        for (const auto& s : data.savePoints) if (!s.active) ++dormantSaves;
        for (const auto& t : data.permanentTriggers) {
            if (!t.active) ++dormantSetters;
            if (t.cheat) ++cheatSetters;
        }
        CHECK(data.overallDescription);
        std::printf("%s GPS %08x, %zu markers\n", name, data.overallDescription, data.objectives.size());
        // PAL aid5 / crash6, CHUDGPSManager +0x2f0 and CObjectiveManager +0x10.
        if (i == 4 || i == 5) {
            CHECK(data.overallDescription == (i == 4 ? 0x1eecfcdeu : 0x0c2c1fc3u));
            const auto blank = i == 4 ? 0x8b35036au : 0xfd850ebfu;
            CHECK(std::any_of(data.objectives.begin(), data.objectives.end(), [&](const auto& goal) {
                return goal.name == blank && !goal.description && !goal.brief;
            }));
        }
        int count = 0;
        for (const auto& move : data.actorMoves) {
            if (!move.patrolPath) continue;
            ++count;
            CHECK(std::any_of(data.soldiers.begin(), data.soldiers.end(),
                              [&](const auto& s) { return s.nameCrc == move.unit; }));
            CHECK(std::any_of(data.paths.begin(), data.paths.end(),
                              [&](const auto& p) { return p.nameCrc == move.patrolPath && !p.waypoints.empty(); }));
            std::printf("%s %s %s\n", name, InvertCRC(move.unit), InvertCRC(move.name));
        }
        CHECK(count == counts[i]);
        constexpr int jumps[] = {1, 0, 2, 1, 0, 0, 2, 3, 0, 0, 0, 1, 6, 1};
        constexpr int runs[] = {3, 0, 2, 3, 2, 5, 0, 0, 0, 0, 0, 0, 3, 0};
        int activeRuns = 0;
        for (const auto& move : data.actorMoves) {
            if (!move.coverFireStride || move.triggers.empty()) continue;
            ++activeRuns;
            CHECK(!move.coverFireClip.empty());
            CHECK(std::any_of(data.spawns.begin(), data.spawns.end(),
                              [&](const auto& s) { return s.nameCrc == move.locator; }));
        }
        CHECK(activeRuns == runs[i]);
        int activeJumps = 0;
        for (const auto& move : data.actorMoves) {
            if (!move.teleport || move.triggers.empty()) continue;
            ++activeJumps;
            CHECK(std::any_of(data.spawns.begin(), data.spawns.end(),
                              [&](const auto& s) { return s.nameCrc == move.locator; }));
            const auto matches = [&](const auto& s) { return s.nameCrc == move.unit; };
            CHECK(std::any_of(data.soldiers.begin(), data.soldiers.end(), matches) ||
                  std::any_of(data.civilians.begin(), data.civilians.end(), matches));
        }
        CHECK(activeJumps == jumps[i]);

    }
    CHECK(dormantGoals == 1 && dormantScenes == 6 && dormantSaves == 9);
    CHECK(dormantSetters == 15 && cheatSetters == 9);
    return g_failures;
}

static int dataTests() {
    const char* env = std::getenv("FSW_TEST_INSTALL");
    if (!env || !*env) {
        std::puts("game_tests --data: FSW_TEST_INSTALL not set, skipped");
        return 77;
    }
    MMI::SetBOLTPath(env);
    ResetFSWFileSystem();
    GameState state;
    CHECK(LoadLevel("D:\\Chapters\\training1.pak", state));
    if (g_failures) return g_failures;
    InitLevel();
    static MissionLevel m;
    CHECK(LoadMission(CurrentLevel()->pak, "training1", false, &m));
    // CPropManager +8 in the five MOUT snapshots. The nine boards and
    // two vehicle props are visible only in their respective lessons.
    {
        auto& props = *CPropManager::Get();
        auto checkProp = [&](const char* name, bool visible) {
            const auto* prop = props.FindGenericProp(CalcStrCRC(name));
            CHECK(prop);
            if (prop) CHECK(bool(prop->world->NodeAt(prop->node).flags & 2) == !visible);
        };
        CHECK(props.GenericProps().size() == 27);
        // mout4_start, CProp +0x90/+0x92. The four scripted cover targets.
        for (const auto& [name, maximum] : std::initializer_list<std::pair<const char*, int>>{
                 {"VH_lnd_buick_01(6)", 400}, {"GB_prp_crateMed_dsthvk_01", 125},
                 {"GB_prp_table_dsthvk_01", 40}, {"GB_prp_couch_dsthvk_02", 45}}) {
            auto* prop = props.FindGenericProp(CalcStrCRC(name));
            CHECK(prop);
            if (!prop) continue;
            std::printf("cover %s %d/%d\n", name, prop->health, prop->maxHealth);
            CHECK(prop->health == maximum - 1 && prop->maxHealth == maximum);
        }
        for (int n : {1, 2, 3, 4, 5, 1}) {
            fsw::script::LessonBase::SetPropsVisible(n == 3, "L3_");
            fsw::script::LessonBase::SetPropsVisible(n == 5, "L5_");
            for (int i = 0; i < 9; ++i) {
                char name[32];
                std::snprintf(name, sizeof name, "L3_Target%d", i);
                checkProp(name, n == 3);
            }
            checkProp("L5_Armor_00", n == 5);
            checkProp("L5_Armor_00Dead", n == 5);
        }
    }
    std::printf("game_tests --data: %s\n", m.error.c_str());
    fsw::script::CBoxTrigger lessonExit(CalcStrCRC("L1_TR_Exit"));
    CHECK(lessonExit.PointInside({-75.149f, 0.0f, 56.01f}));
    CHECK(!lessonExit.PointInside({-85.0f, 0.0f, 56.01f}));
    {
        // A man in the exit's box after an order to a place beside it: still a place to send the team to
        namespace fs = fsw::script;
        const auto order = std::make_shared<fs::CTrainingExitTrigger>();
        const auto box = std::make_shared<fs::CBoxTrigger>(CalcStrCRC("L1_TR_Exit"));
        order->enabled = box->enabled = true;
        const fs::CExpAnd exit(order, box);
        for (const bool inside : {false, true}) {
            box->Set(inside);
            std::vector<fs::PlayerGoal> goals;
            fs::MissingGoals(&exit, &goals);
            CHECK(std::count_if(goals.begin(), goals.end(), [](const auto& g) {
                return g.kind == fs::PlayerGoal::Stand && std::fabs(g.pos.x + 75.149f) < .1f;
            }) == 1);
        }
        order->Set(true);
        std::vector<fs::PlayerGoal> goals;
        fs::MissingGoals(&exit, &goals);
        CHECK(goals.empty());
    }
    CHECK(m.data.entries.size() == 920 && m.data.names.size() == 842 && m.world.TemplateCount() == 90);
    std::map<std::string, int> kinds;
    const auto& list = CSceneManager::Get()->Objects();
    for (const auto& o : list) {
        const CGameObject* g = m.ObjectOf(o.node);
        ++kinds[g ? g->Kind() : "CLODObject"];
    }
    // mout1_start (tools/pcsx2/litobjects.py): 354 CLODObject, 25 CProp, 35 CSoldier, 1 CCivilian of the 456; the
    // two vehicle roots are registered once each. The additional inactive entries
    // and detached wheels remain outside this list. The recon helicopter starts hidden.
    CHECK(CSceneManager::Get()->occlusionColour == 0xff3f3f3fu);
    CHECK(list.size() == 418 && kinds["CReconChopper"] == 1 &&
          kinds["CLODObject"] == 354 && kinds["CProp"] == 25 && kinds["CSoldier"] == 35 &&
          kinds["CCivilian"] == 1 && kinds["CVehicle"] == 2);
    // PAL mout1_start, a 5 m walk straight ahead, cower at the end.
    for (const auto& object : m.sim.objects) {
        const auto* source = dynamic_cast<const CCivilian*>(object.get());
        if (!source) continue;
        ZeroWorld world;
        CCivilian walker;
        walker.world = &world;
        walker.node = world.NewObject();
        walker.set = source->set;
        walker.female = source->female;
        CHECK(std::fabs(walker.CalcETA({0, 7, 5}, MOVE_WLK) - 3.291582f) < .0001f);
        CHECK(std::fabs(walker.CalcETA({5, 7, 0}, MOVE_RUN) - 1.521829f) < .0001f);
        CHECK(std::fabs(walker.CalcETA({0, 7, 5}, CCivilian::CoverRun) - 1.335228f) < .0001f);
        CHECK(std::fabs(walker.CalcETA({0, 7, .1f}, MOVE_WLK) - .3548043f) < .0001f);
        walker.physicsActive = true;
        walker.Posture(CCivilian::Stand);
        const scene::Vec3 forward{0, 0, 1};
        constexpr float dt = .02001953125f;
        CHECK(walker.SetPath({{0, 0, 5}}, MOVE_WLK, CCivilian::Cower, forward, false));
        CHECK(walker.IsIdle() && walker.queue.size() == 1);
        walker.Update(dt);
        CHECK(walker.IsIdle() && walker.queue.back().mode == HumanAnim::START);
        walker.Update(dt);
        CHECK(walker.queue.front().mode == HumanAnim::START && walker.queue.back().mode == HumanAnim::MOVE);
        CHECK(walker.queue.back().anim.anim == walker.Clip("civ_wlkRt_trav"));
        CHECK(walker.idleReq == CCivilian::Cower && walker.stopIdleReq == IDLE_NONE);
        CHECK(std::fabs(walker.queue.front().moveScale - .97152972f) < .0001f);
        walker.StopMoving();
        CHECK(walker.path.empty() && walker.curWaypoint == -1 && !walker.stopping);
        CHECK(walker.queue.front().mode == HumanAnim::STOP && walker.queue.back().mode == HumanAnim::IDLE);
        CHECK(walker.queue.front().anim.anim == walker.Clip("civ_wlkRt_toCwr_N"));
        for (int i = 0; i < 200 && !walker.IsIdle(); ++i) walker.Update(dt);
        CHECK(walker.IsIdle(CCivilian::Cower));
        // Eastward run. A stop already in the queue must survive cancellation.
        walker.curAngle = 0;
        walker.SetCurrPosition({});
        walker.Posture(CCivilian::Stand);
        CHECK(walker.SetPath({{5, 0, 0}}, MOVE_RUN, CCivilian::Stand, forward, false));
        walker.Update(dt);
        walker.Update(dt);
        CHECK(walker.queue.front().anim.anim == walker.Clip("civ_std_toRunRt_W"));
        CHECK(walker.stopping && walker.queue.back().mode == HumanAnim::IDLE);
        CHECK(std::fabs(walker.queue.front().moveScale - 1.07634842f) < .0001f);
        walker.StopMoving();
        CHECK(walker.queue.front().mode == HumanAnim::START && walker.path.empty());
        for (int gait : {int(MOVE_WLK), int(MOVE_RUN), int(CCivilian::CoverRun)}) {
            walker.Posture(CCivilian::Stand);
            walker.curAngle = 0;
            walker.SetCurrPosition({});
            CHECK(walker.SetPath({{}, {0, 0, 5}}, gait, CCivilian::Stand, forward, false));
            for (int i = 0; i < 500 && (!walker.path.empty() || !walker.IsIdle()); ++i) walker.Update(dt);
            CHECK(walker.path.empty() && walker.IsIdle(CCivilian::Stand));
            CHECK(std::fabs(walker.curPos.z - 5) < .05f);
        }
    }
    // mout1_start and mout5_start, VH_Recon 0x1399740, +0x140 and +0x15c..+0x174.
    for (const auto& object : m.sim.objects) {
        const auto* recon = dynamic_cast<const CReconChopper*>(object.get());
        if (!recon) continue;
        CHECK(recon->heliRoot >= 0 && !recon->bones.empty() && recon->bones.front() == recon->node);
        CHECK(m.world.NodeAt(recon->node).flags & 2);
        const uint32_t names[] = {0x4ea2e976, 0x7bb049bc, 0xa1f4d331, 0xe4b7ccb3,
                                  0x12de8505, 0xd0d37925, 0x2a02a028};
        const float seconds[] = {0.267f, 0.467f, 25.1f, 0.467f, 0.467f, 25.1f, 0.467f};
        for (size_t i = 0; i < std::size(names); ++i) {
            const auto* clip = recon->flight[i];
            CHECK(clip && clip->nameCrc == names[i] && near(clip->duration, seconds[i], 0.0005f));
        }
    }
    // mout1_start, CAIManager actor list +0x4c4, CAIVehicle +0x1c.
    std::map<uint32_t, uint16_t> vehicleSides;
    for (const auto& object : m.sim.objects)
        if (const auto* vehicle = dynamic_cast<const CVehicle*>(object.get()))
            vehicleSides.emplace(vehicle->actorName, vehicle->side);
    CHECK((vehicleSides == std::map<uint32_t, uint16_t>{{0x94c9037eu, 0}, {0xd4791fefu, 1}}));
    CHECK(CAIManager::Get()->GetVehicleTargetList().size() == 2);
    for (const auto* vehicle : CAIManager::Get()->GetVehicleTargetList()) {
        CHECK(near(vehicle->radius, vehicle->side ? 3.43156f : 4.85238f, .00001f));
        // mout4_start and mout5_start have seven prop actors before the vehicles.
        CHECK(vehicle->scanRegistration == (vehicle->side ? 8u : 9u));
    }
    // Resource zero in mout4_start. Squad and team registrations
    // separate the first two leaders from the following humans.
    const auto actors = CAIManager::Get()->AllSoldiers();
    CHECK(actors.size() == 36);
    if (actors.size() == 36) {
        CHECK(actors[0]->name == 0xce993421 && actors[0]->scanRegistration == 12);
        CHECK(actors[1]->name == 0xfbd089e5 && actors[1]->scanRegistration == 17);
        CHECK(actors[2]->name == 0x142f36fb && actors[2]->scanRegistration == 21);
        CHECK(!actors[20]->human && actors[20]->name == 0x790dfae1 && actors[20]->scanRegistration == 39);
        CHECK(actors.back()->name == 0x89773ad3 && actors.back()->scanRegistration == 54);
    }
    // the state's list starts with the last soldier of the file (L5_OF_08) and ends with the world's first block
    CHECK(m.world.NodeAt(list.front().node).nameCrc == CalcStrCRC("L5_OF_08"));
    int soldiers = 0, idle = 0, heads = 0;
    for (const auto& o : m.sim.objects)
        if (const auto* s = dynamic_cast<const CSoldier*>(o.get())) {
            ++soldiers;
            // CSoldier::Init: the first animation, index 207 of the soldier set in the state
            idle += !s->queue.empty() && s->set && s->queue.front().anim.anim == &s->set->anims[207] &&
                    s->set->anims[207].nameCrc == CalcStrCRC("sld1_std_idle0") && s->queue.front().mode == 0 &&
                    s->queue.front().idle == IDLE_STD;
            heads += s->head >= 0;
        }
    CHECK(soldiers == 35 && idle == 35 && heads == 35);
    // level.ltr (CLightTree::Load): 2167 segments, 1423 nodes; every segment's descriptor is a ZeroMesh table
    // primitive, and no pak descriptor carries a set of its own (all 0 / 1)
    {
        const LevelLightTree& lt = m.data.lightTree;
        int mapped = 0, own = 0;
        for (const auto& g : lt.segments) mapped += g.mesh >= 0;
        for (const auto& me : m.world.Scene().meshes)
            for (const auto& p : me.prims) own += p.lighting >= 2;
        std::printf("game_tests --data: light tree %zu segments (%d mapped), %zu nodes; %d primitives on sets >= 2\n",
                    lt.segments.size(), mapped, lt.nodes.size(), own);
        CHECK(lt.segments.size() == 2167 && lt.nodes.size() == 1423 && mapped == 2167 && own == 0);
    }
    // the fire teams (mout1_start: the main camera views Mendez, team0's role-4 soldier) and camera.ini
    const CAITeam* alpha = CAIManager::Get()->GetTeamFromUI(1);
    const CAITeam* bravo = CAIManager::Get()->GetTeamFromUI(2);
    CHECK(alpha && alpha->soldiers.size() == 4 && alpha->leader && alpha->leader->name == CalcStrCRC("Mendez"));
    CHECK(bravo && bravo->soldiers.size() == 4 && bravo->leader && bravo->leader->name == CalcStrCRC("Williams"));
    CCameraManager* cm = CCameraManager::Get();
    CMainCamera* mc = cm->Main();
    CHECK(cm->Active() == kCamMain && cm->Viewed() == kCamMain && mc->targInclinSpeed == 1.5f &&
          mc->maxInclination == 0.54f && mc->defaultRadius[0] == 2.0f && mc->refVertOffset[0] == 0.6f &&
          mc->cutDist == 30.0f);
    CHECK(mc->ViewedObject() >= 0 && m.world.NodeAt(mc->ViewedObject()).nameCrc == CalcStrCRC("Mendez") &&
          mc->state == 1 && near(mc->inclination, -0.2f));
    // CSoldier::SetInitialPosition's ray to the level mesh: the heights of mout1_start's soldiers (world matrix
    // row 3, tools/pcsx2/litobjects.py) that the lesson script has not moved yet
    {
        static const struct { uint32_t name; float y; } kState[] = {
        {0x89773ad3u, -0.149899974f},
        {0xb138876eu, 0.000100119207f},
        {0xb5f99ad9u, 0.0186214279f},
        {0xf7edd411u, -0.149899974f},
        {0xf32cc9a6u, 9.99999975e-05f},
        {0xed6b99a3u, -0.149899974f},
        {0xe9aa8414u, 9.99999975e-05f},
        {0xe4e9a2cdu, 0.0307861399f},
        {0xe028bf7au, -0.00340332254f},
        {0x4a59f472u, -0.149899855f},
        {0x4e98e9c5u, -0.0773326308f},
        {0x43dbcf1cu, 0.000100119207f},
        {0x471ad2abu, 9.98807882e-05f},
        {0x9222772fu, 0.0612050705f},
        {0x96e36a98u, -0.149899974f},
        {0xb8babc00u, 9.99999975e-05f},
        {0xbc7ba1b7u, 9.99999975e-05f},
        {0xa23cf1b2u, -0.149899855f},
        {0xa6fdec05u, 0.000100119207f},
        {0xabbecadcu, 0.000681324047f},
        {0xaf7fd76bu, 0.15572539f},
        {0x18d00bf8u, 0.155725449f},
        {0xa2ef5610u, 0.155725449f},
        {0xafac70c9u, 0.155725449f},
        {0xfaaef2c8u, -0.149899974f},
        {0x41f47ce8u, 16.1091995f},
        };
        int matched = 0;
        for (const auto& k : kState)
            for (const auto& o : m.sim.objects)
                if (const auto* s = dynamic_cast<const CSoldier*>(o.get()); s && m.world.NodeAt(s->node).nameCrc == k.name) {
                    const float dy = m.world.World(s->node).Translation().y - k.y;
                    matched += std::fabs(dy) < 2e-6f;
                    if (std::fabs(dy) >= 2e-6f) std::printf("height 0x%08x off by %g\n", k.name, double(dy));
                }
        CHECK(matched == int(sizeof kState / sizeof kState[0]));
        CHECK(CHavokManager::Get()->TriangleCount() == 36478 && m.data.collision.vertices.size() == 24149);
        // the Havok descriptors (mout1_start: CHavokManager +0xd0 92 bodies, +0xdc 116 primitives) and the rigid
        // bodies made at the load: PCSX2 has 47, the 2 others are the vehicles' own (CreateVehicle, not ported yet)
        CHECK(m.data.havokBodies.size() == 92 && m.data.havokShapes.size() == 116);
        // mout1_start, CHavokManager+0xb0, skeleton +0x2c0..+0x2cc.
        const auto& rig = m.data.ragdoll;
        CHECK(rig.bodies.size() == 11 && rig.joints.size() == 10);
        if (rig.bodies.size() == 11 && rig.joints.size() == 10) {
            const float masses[] = {9, 9, 5, 3, 30, 5, 3, 10, 3, 4, 4};
            for (size_t i = 0; i < rig.bodies.size(); ++i)
                CHECK(m.data.havokBodies.at(rig.bodies[i]).mass == masses[i]);
            const int ends[][2] = {{4, 7}, {8, 4}, {1, 7}, {0, 7}, {2, 4}, {5, 4}, {2, 3}, {5, 6}, {1, 9}, {0, 10}};
            for (size_t i = 0; i < rig.joints.size(); ++i) {
                const auto& j = rig.joints[i];
                CHECK(j.a.body == size_t(ends[i][0]) && j.b.body == size_t(ends[i][1]));
                CHECK(j.hinge == (i >= 6));
            }
            // PAL CRagdollSkeleton +0x00 and +0x140, reordered into joint order.
            const float normalX[] = {0, 0, .167627f, -.140322f, .712504f, -.745456f};
            const float carryY[] = {.036197f, .237571f, -.132569f, -.132659f, .103264f, .111334f};
            for (size_t i = 0; i < rig.joints.size(); ++i) {
                const auto& j = rig.joints[i];
                CHECK(j.target.has_value() == (i < 6 && i != 1));
                CHECK(j.carryTarget.has_value() == (i < 6));
                if (i < 6 && j.target) CHECK(near(j.target->m[0][0], normalX[i]));
                if (i < 6 && j.carryTarget) CHECK(near(j.carryTarget->Translation().y, carryY[i]));
            }
            // CRagdoll+0x204 traverses bones in scene order, not descriptor order.
            const float restY[] = {.92709f, .92709f, 1.48678f, 1.48656f, 1.27963f, 1.48744f,
                                   1.48723f, 1.09846f, 1.56917f, .52593f, .52593f};
            int soldiers = 0;
            for (const auto& object : m.sim.objects) {
                auto* soldier = dynamic_cast<const CSoldier*>(object.get());
                if (!soldier) continue;
                const auto& parts = soldier->ragdoll.parts;
                CHECK(parts.size() == rig.bodies.size());
                ++soldiers;
                if (m.world.NodeAt(soldier->node).nameCrc != 0xce993421u) continue;
                for (size_t i = 0; i < parts.size(); ++i) {
                    const auto& part = parts[i];
                    const auto& body = m.data.havokBodies.at(rig.bodies.at(i));
                    const auto shape = std::find_if(m.data.havokShapes.begin(), m.data.havokShapes.end(),
                        [&](const auto& s) { return s.bodyCrc == body.templateCrc && s.nameCrc == body.shapes.at(0); });
                    CHECK(shape != m.data.havokShapes.end());
                    if (shape == m.data.havokShapes.end()) continue;
                    const BodyHull geometry(*shape);
                    const size_t counts[] = {10, 10, 8, 13, 8, 8, 13, 8, 8, 8, 8};
                    // Active body +0x24 -> +0xc, descriptor order.
                    const float radii[] = {.05f, .05f, 0, .05f, 0, 0, .05f, 0, 0, .05f, .05f};
                    CHECK(geometry.vertices.size() == counts[i] && near(geometry.radius, radii[i]));
                    // PAL active body motion +0xe0. The shape planes of the left forearm repeat.
                    const scene::Vec3 inverse[] = {
                        {9.19304f, 24.36376f, 8.62300f}, {9.21785f, 24.40047f, 8.63985f},
                        {90.36542f, 32.64738f, 31.63553f}, {101.21355f, 26.83963f, 28.64950f},
                        {1.47768f, 1.98013f, 1.30223f}, {90.36537f, 34.96918f, 33.81085f},
                        {103.60805f, 25.32125f, 26.81989f}, {12.23018f, 5.38145f, 6.97360f},
                        {43.70926f, 58.25237f, 62.09379f}, {17.62694f, 74.90733f, 17.83405f},
                        {17.64413f, 70.75529f, 17.94384f}};
                    CHECK(near(part.inverseInertia.x, inverse[i].x, .0001f) &&
                          near(part.inverseInertia.y, inverse[i].y, .0001f) &&
                          near(part.inverseInertia.z, inverse[i].z, .0001f));
                    const auto rest = scene::Mul(part.boneToBody, body.matrix);
                    CHECK(near(rest.Translation().y, restY[i]));
                    const auto roundTrip = scene::Mul(part.bodyToBone, rest);
                    for (int row = 0; row < 4; ++row)
                        for (int col = 0; col < 4; ++col) CHECK(near(roundTrip.m[row][col], body.matrix.m[row][col]));
                }
                // Apply a displaced reference pose in descriptor order. The torso comes
                // after the left arm in that order, but must move before it in the scene.
                auto doll = soldier->ragdoll;
                CHECK(!doll.SetBonesToRB(m.world));
                const auto root = m.world.NodeAt(soldier->node).local;
                std::vector<scene::Mat4> saved;
                for (size_t i = 0; i < parts.size(); ++i) {
                    saved.push_back(m.world.NodeAt(parts[i].node).local);
                    auto frame = m.data.havokBodies[rig.bodies[i]].matrix;
                    frame.m[3][0] += 2;
                    doll.motion.push_back({frame, {}, {}});
                }
                scene::Vec3 pelvis;
                CHECK(doll.SetBonesToRB(m.world, &pelvis));
                CHECK(m.world.NodeAt(parts[7].node).nameCrc == 0xa2dc4f60u);
                const auto offset = pelvis - m.world.World(parts[7].node).Translation();
                CHECK(Dot(offset, offset) < 1e-8f);
                const auto centre = (doll.motion[9].world.Translation() + doll.motion[10].world.Translation()) * .5f;
                const auto error = m.world.World(soldier->node).Translation() - centre;
                CHECK(Dot(error, error) < 1e-8f);
                for (size_t i = 0; i < parts.size(); ++i) {
                    const auto body = scene::Mul(parts[i].bodyToBone, m.world.World(parts[i].node));
                    for (int row = 0; row < 4; ++row)
                        for (int col = 0; col < 4; ++col)
                            CHECK(near(body.m[row][col], doll.motion[i].world.m[row][col], .0001f));
                }
                // Drop the bound skeleton on a flat surface with forward momentum.
                LevelCollision floor;
                floor.vertices = {{-20, 0, -20}, {-20, 0, 20}, {20, 0, 20}, {20, 0, -20}};
                floor.triangles = {{{0, 1, 2}, 1}, {{0, 2, 3}, 1}};
                CHavokManager ground;
                ground.Setup(floor);
                doll.SetRBToBones(m.world);
                for (auto& body : doll.motion) body.linear.z = 1;
                int ticks = 0;
                while (!doll.Sleeping() && ticks < 500) {
                    doll.Step(ground);
                    ++ticks;
                }
                const auto torso = doll.motion[4].world.Translation();
                std::printf("ragdoll rest after %d ticks at %g %g %g\n", ticks, double(torso.x),
                            double(torso.y), double(torso.z));
                CHECK(doll.Sleeping() && ticks > 25 && torso.y > 0 && torso.y < .5f);
                doll.Step(ground);
                CHECK(Dot(doll.motion[4].world.Translation() - torso, doll.motion[4].world.Translation() - torso) == 0);
                CHECK(doll.SetBonesToRB(m.world));
                // The effect's overlap box is narrower than its falloff sphere.
                auto pushed = doll;
                pushed.ApplyExplosion(torso - scene::Vec3{7, 0, 0}, 9, 4);
                CHECK(pushed.Sleeping());
                const auto source = torso - scene::Vec3{3, 0, 0};
                pushed.ApplyExplosion(source, 9, 4);
                CHECK(!pushed.Sleeping());
                CHECK(std::abs(pushed.motion[4].linear.x - 4.8f) < 1e-5f);
                pushed.ApplyExplosion(source, 9, 4 * .02f);
                CHECK(std::abs(pushed.motion[4].linear.x - 4.896f) < 1e-5f);
                // Over the floor's edge: he falls on and rests far below it.
                auto thrown = doll;
                thrown.SetRBToBones(m.world);
                for (auto& body : thrown.motion) body.world.m[3][0] += 40;
                for (ticks = 0; !thrown.Sleeping() && ticks < 500; ++ticks) thrown.Step(ground);
                CHECK(thrown.Sleeping() && ticks > 100 && ticks < 250);
                CHECK(ground.FarBelow(thrown.motion[0].world.Translation()) && thrown.motion[0].world.Translation().y > -55);
                // Prepare an already sleeping body. Without support, the
                // two-second float countdown expires on the 101st step.
                auto carry = doll;
                CHavokManager air;
                CHECK(!carry.CarryReady());
                carry.SetCarryPose();
                CHECK(!carry.Sleeping() && !carry.CarryReady());
                for (int i = 0; i < 100; ++i) {
                    carry.SetCarryPose();
                    carry.Step(air);
                }
                CHECK(!carry.CarryReady() && !carry.Sleeping());
                carry.Step(air);
                // the port: ready for the game once the pose is published (the casualty's ragdoll is cosmetic)
                auto publish = [](CRagdoll& rig) {
                    const auto kind = rig.TakePublication();
                    if (kind != CRagdoll::Publish::None)
                        rig.ApplySyncedPose(rig.PoseWorlds(), rig.Activation(), kind == CRagdoll::Publish::Carry);
                };
                CHECK(!carry.CarryReady());
                publish(carry);
                CHECK(carry.CarryReady() && !carry.Sleeping());
                carry.SetRBToBones(m.world);
                CHECK(!carry.CarryReady());
                carry.SetCarryPose();
                for (int i = 0; i < 500 && !carry.Sleeping(); ++i) carry.Step(ground);
                publish(carry);
                CHECK(carry.CarryReady() && carry.Sleeping());
                carry.Deactivate();
                carry.SetCarryPose();
                CHECK(!carry.CarryReady() && carry.motion.empty());
                // A draw can occur between activation and the first physics step.
                // With no clip to advance, sample the live skeleton, not stale pose data.
                ZeroWorld initial;
                initial.Scene().nodes = m.world.Scene().nodes;
                CSoldier falling;
                falling.world = &initial;
                falling.node = soldier->node;
                falling.bones = soldier->bones;
                falling.pose.resize(falling.bones.size());
                falling.ragdoll = soldier->ragdoll;
                const auto previousLesson = CSettings::Get()->missionIndex;
                CSettings::Get()->missionIndex = -1;
                CSoldier fatal;
                fatal.world = &initial;
                fatal.node = falling.node;
                fatal.bones = falling.bones;
                fatal.pose.resize(fatal.bones.size());
                fatal.ragdoll = falling.ragdoll;
                fatal.ApplyDamageState(6);
                CHECK(fatal.bodyState == 6 && fatal.ragdoll.motion.size() == parts.size());
                CSettings::Get()->missionIndex = previousLesson;
                falling.ragdoll.SetInitialImpulse(torso, {1, 0, 0});
                falling.Down();
                CHECK(falling.bodyState == 4 && falling.ragdoll.motion.size() == parts.size());
                falling.ApplyPose(initial);
                for (const auto& part : parts) {
                    const auto delta = initial.World(part.node).Translation() - m.world.World(part.node).Translation();
                    CHECK(Dot(delta, delta) < 1e-7f);
                }
                const auto initialCog = falling.lodPos - initial.World(parts[7].node).Translation();
                CHECK(Dot(initialCog, initialCog) < 1e-8f);
                const auto velocity = falling.ragdoll.motion.at(4).linear;
                CHECK(velocity.x > 0);
                const auto footError = falling.curPos - initial.World(falling.node).Translation();
                CHECK(Dot(footError, footError) < 1e-8f);
                falling.ragdoll.ApplyInitialImpulse(initial);
                CHECK(velocity.x == falling.ragdoll.motion[4].linear.x);
                // A sleeping casualty still publishes both positions and a renderable local pose.
                ZeroWorld snapshot;
                snapshot.Scene().nodes = m.world.Scene().nodes;
                CSoldier casualty;
                casualty.world = &snapshot;
                casualty.node = soldier->node;
                casualty.bones = soldier->bones;
                casualty.pose.resize(casualty.bones.size());
                casualty.bodyState = 4;
                casualty.ragdoll = doll;
                casualty.UpdateCasualty(.02f);
                // the port: the positions follow the published rest pose
                UpdateCosmeticRagdolls({&casualty}, .02f);
                const auto feet = (doll.motion[9].world.Translation() + doll.motion[10].world.Translation()) * .5f;
                const auto feetError = casualty.curPos - feet;
                CHECK(Dot(feetError, feetError) < 1e-8f);
                const auto cogError = casualty.lodPos - m.world.World(parts[7].node).Translation();
                CHECK(Dot(cogError, cogError) < 1e-8f);
                casualty.ApplyPose(snapshot);
                for (const auto& part : parts) {
                    const auto delta = snapshot.World(part.node).Translation() - m.world.World(part.node).Translation();
                    CHECK(Dot(delta, delta) < 1e-8f);
                }
                // Pickup may start with a different origin and heading. The first
                // paired frame keeps the sleeping pose, then fades over .25 s.
                CSoldier helper;
                SoldierTables pair;
                helper.tables = &pair;
                helper.curPos = feet + scene::Vec3{.6f, 0, -.2f};
                helper.curAngle = 1.1f;
                casualty.set = soldier->set;
                casualty.carrier = &helper;
                helper.queue.emplace_back();
                casualty.UpdateBody(.02f);
                CHECK(casualty.ragdoll.Sleeping() && casualty.bodyBlendTime < 0);
                const auto& trackClip = soldier->set->anims.at(0);
                pair.bodyAnims.push_back({trackClip.nameCrc, &trackClip});
                auto& frame = helper.queue.front();
                frame.anim = {&trackClip, 0};
                frame.duration = 1;
                frame.time = .5f;
                casualty.ragdoll.SetInitialImpulse(torso, {1, 0, 0});
                casualty.UpdateBody(.125f);
                casualty.UpdateCasualty(.125f);
                UpdateCosmeticRagdolls({&casualty}, .125f);
                CHECK(casualty.ragdoll.motion.size() == parts.size());
                CHECK(!casualty.ragdoll.Sleeping());
                // Resampling the first paired pose must not replay a hit
                // queued before the change of ownership.
                auto released = casualty.ragdoll;
                released.SetRBToBones(snapshot);
                released.ApplyInitialImpulse(snapshot);
                CHECK(released.motion.size() == parts.size());
                for (const auto& body : released.motion)
                    CHECK(Dot(body.linear, body.linear) == 0);
                int settleTicks = 0;
                while (!released.Sleeping() && settleTicks < 500) {
                    released.Step(ground);
                    ++settleTicks;
                }
                CHECK(released.Sleeping() && settleTicks > 25);
                released.Deactivate();
                released.SetInitialImpulse(torso, {1, 0, 0});
                released.SetRBToBones(snapshot);
                released.ApplyInitialImpulse(snapshot);
                CHECK(released.motion[4].linear.x > 0);
                for (const auto& part : parts) {
                    const auto delta = snapshot.World(part.node).Translation() - m.world.World(part.node).Translation();
                    CHECK(Dot(delta, delta) < 1e-7f);
                }
                const auto& track = trackClip.tracks.at(1);
                const auto anchor = scene::TransformPoint((scene::TrackPosition(track, 0) +
                    scene::TrackPosition(track, 1)) * .5f, snapshot.World(casualty.node));
                const auto anchorError = casualty.lodPos - anchor;
                CHECK(Dot(anchorError, anchorError) < 1e-8f);
                const auto target = scene::TrackPosition(track, .5f);
                const auto halfway = (casualty.pose[1].pos + target) * .5f;
                casualty.UpdateBody(.125f);
                const auto midError = casualty.pose[1].pos - halfway;
                CHECK(Dot(midError, midError) < 1e-8f);
                casualty.UpdateBody(.02f);
                const auto endError = casualty.pose[1].pos - target;
                CHECK(Dot(endError, endError) < 1e-8f);
                // An unpaired rise releases the patient before the helper
                // finishes. SetIsBody 0x112458 sets +0x650, and Update
                // 0x11b680 then skips SetBonesToRB: the body keeps the last
                // paired pose (no fall, no bounce) and the head cache stays off.
                std::vector<scene::Vec3> laid;
                for (const auto& part : parts) laid.push_back(snapshot.World(part.node).Translation());
                const auto laidRoot = casualty.curPos;
                frame.anim = {};
                casualty.physicsActive = true;
                // A queued clip on the patient must not take ownership
                // when the helper detaches, even while still wounded.
                casualty.queue.push_back(frame);
                casualty.queue.front().anim = {&trackClip, 0};
                casualty.queue.front().mode = HumanAnim::IDLE;
                casualty.queue.front().idle = IDLE_KNL_CARRY;
                casualty.effectors[0] = soldier->effectors[0];
                CHECK(casualty.effectors[0] >= 0);
                // MoveAid needs the live neck even with a matching cached idle.
                casualty.headCacheIdle = IDLE_KNL_CARRY;
                casualty.headCache = {100, 100, 100};
                OneWorldStepPerFrame();
                for (int tick = 0; tick < 4; ++tick) {
                    if (tick == 1) casualty.carrier = nullptr;
                    if (tick == 2) casualty.bodyState = 6;
                    if (!tick) casualty.UpdateBody(.02f);
                    casualty.Update(.02f);
                    CHECK(casualty.bodyBlendTime < 0 && casualty.bodyReleased && casualty.RagdollActive());
                    CHECK(casualty.ragdoll.motion.size() == parts.size());
                    const auto neck = snapshot.World(casualty.effectors[0]).Translation();
                    const auto peekError = casualty.PeekHeadPos() - neck;
                    CHECK(Dot(peekError, peekError) < 1e-8f);
                    const auto headError = casualty.GetHeadPos() - neck;
                    CHECK(Dot(headError, headError) < 1e-8f);
                    CHECK(casualty.headCacheIdle == -1);
                    const auto rootError = casualty.curPos - laidRoot;
                    CHECK(Dot(rootError, rootError) < 1e-8f);
                    for (size_t i = 0; i < parts.size(); ++i) {
                        const auto delta = snapshot.World(parts[i].node).Translation() - laid[i];
                        CHECK(Dot(delta, delta) < 1e-8f);
                    }
                }
                // A new hit (ActivateRagdoll 0x11b4d8 via Down) clears +0x650.
                casualty.bodyState = 4;
                casualty.Down();
                CHECK(!casualty.bodyReleased && casualty.ragdoll.motion.size() == parts.size());
                doll.SetInitialImpulse(torso + scene::Vec3{0, 10, 0}, {1, 0, 0});
                doll.ApplyInitialImpulse(m.world);
                CHECK(doll.Sleeping());
                doll.SetInitialImpulse(torso, {0, -1, 0});
                doll.ApplyInitialImpulse(m.world);
                doll.Step(ground);
                CHECK(doll.Sleeping());
                CHECK(Dot(doll.motion[4].world.Translation() - torso, doll.motion[4].world.Translation() - torso) == 0);
                doll.SetInitialImpulse(torso, {1, 0, 0});
                doll.ApplyInitialImpulse(m.world);
                CHECK(!doll.Sleeping() && doll.motion[4].linear.x > 0);
                doll.Step(ground);
                CHECK(doll.motion[4].world.Translation().x > torso.x);
                m.world.SetLocal(soldier->node, root);
                for (size_t i = 0; i < parts.size(); ++i) m.world.SetLocal(parts[i].node, saved[i]);
                testWarningPose(*soldier);
                testPickupData(*soldier, false);
                testPickupData(*soldier, true);
            }
            CHECK(soldiers == 35);
            const auto& spine = rig.joints.front();
            CHECK(near(spine.a.pivot.y, -.2802f, .0001f) && near(spine.b.pivot.y, .05239f));
            CHECK(near(spine.a.axis.y, -1) && near(spine.b.plane.x, 1));
            CHECK(near(spine.twist.min, -.349066f) && near(spine.cone.max, .610865f) && near(spine.plane.max, .261799f));
            CHECK(near(rig.joints[6].hingeAngle.min, -2.094395f) && near(rig.joints[6].hingeAngle.max, 0));
            CHECK(near(rig.joints[9].hingeAngle.min, -1.745329f));
        }
        {
            // CreateHKFromObject's descriptor bodies; the vehicles' chassis bodies come on top
            const auto& bodies = CHavokManager::Get()->Bodies();
            CHECK(std::count_if(bodies.begin(), bodies.end(), [](const auto& b) { return !b.keyframed; }) == 45);
        }
        int outside = 0;
        for (const LevelHavokShape& s : m.data.havokShapes)
            for (const scene::Vec3& v : s.vertices)
                for (const auto& p : s.planes) outside += p[0] * v.x + p[1] * v.y + p[2] * v.z + p[3] > 1e-3f;
        CHECK(outside == 0);
    }
    if (std::getenv("FSW_DUMP_HEIGHTS"))
        for (const auto& o : m.sim.objects)
            if (const auto* s = dynamic_cast<const CSoldier*>(o.get())) {
                const scene::Vec3 p = m.world.World(s->node).Translation();
                std::printf("height 0x%08x %.9g %.9g %.9g\n", m.world.NodeAt(s->node).nameCrc, double(p.x), double(p.y),
                            double(p.z));
            }
    // ui.ini's [RoleIndicators] RINameColor: s_RINameColor 0x710a00 in PCSX2 (mout1 lesson) 0xffe28a0c, the compass's
    // colour
    CHECK(UIConfig::Get()->riNameColor == 0xffe28a0cu && HUDConfig().compass.colour == 0xffe28a0cu);
    // the designators: [RoleIndicators] into the HUD table, one per US soldier and per UI team
    {
        const HUDDesignatorLook& k = HUDConfig().designators;
        const UIConfig* u = UIConfig::Get();
        std::printf("designators: %d, RIOffset %g RINameOffset %g RITriHeight %d RITriHalfWidth %d RISeparation %d\n",
                    CHUDDesignatorManager::Get()->Count(), double(u->riOffset), double(u->riNameOffset),
                    u->riTriHeight, u->riTriHalfWidth, u->riSeparation);
        CHECK(k.colour == 0xffe28a0cu && k.triHeight == u->riTriHeight && k.nameOffset == u->riNameOffset);
        int us = 0;
        for (const CAISoldier* s : CAIManager::Get()->GetHumanTargetList()) us += s->side == 0;
        int teams = 0;
        for (int i = 1; i < 4; ++i) teams += CAIManager::Get()->GetTeamFromUI(i) != nullptr;
        CHECK(CHUDDesignatorManager::Get()->Count() == us + teams);
        CHECK(LocationCurrLanguage() == kLanguageEnglish);
        auto str = [](uint32_t id) {
            const char16_t* s = LocationGetString(id);
            return s ? std::string(s, s + std::char_traits<char16_t>::length(s)) : std::string("(none)");
        };
        std::printf("designator names: %s %s %s / %s %s %s %s / %s %s %s %s\n", str(k.teamNames[0]).c_str(),
                    str(k.teamNames[1]).c_str(), str(k.teamNames[2]).c_str(), str(k.roleNames[0]).c_str(),
                    str(k.roleNames[1]).c_str(), str(k.roleNames[2]).c_str(), str(k.roleNames[3]).c_str(),
                    str(k.selectedNames[0]).c_str(), str(k.selectedNames[1]).c_str(), str(k.selectedNames[2]).c_str(),
                    str(k.selectedNames[3]).c_str());
        CHECK(str(k.teamNames[0]) == "Alpha" && str(k.teamNames[1]) == "Bravo");
        LocationCleanup();
    }
    // the flyby at the lesson's first team switch (PCSX2 camtrace: SwitchViewTo(Williams, pick) -> 37 ticks of the
    // slide, state 6): Williams 4.8 m away, inside _VeryCloseDist (15) with a clear line at the current azimuth
    {
        CMainCamera* mc = CCameraManager::Get()->Main();
        const CAITeam* bravo = CAIManager::Get()->GetTeamFromUI(2);
        const CAITeam* alpha = CAIManager::Get()->GetTeamFromUI(1);
        const int az0 = int(mc->azimuth * 1000.0f);
        mc->SwitchViewTo(m.world, bravo->leader->human->node, 4);
        CHECK(mc->state == 6 && mc->ViewedObject() == bravo->leader->human->node && int(mc->azimuth * 1000.0f) == az0 &&
              (CHUDCmd::Get()->flags & 0x10));
        mc->CutTo(m.world, alpha->leader->human->node);
        CHECK(mc->state == 1 && !(CHUDCmd::Get()->flags & 0x10));
    }
    testReplayDisplay();
    testDPadPanels();
    CHUDDPad::Get()->Reset(nullptr);
    // Lesson 5 l5first at 0.241 s into the fourth translation and
    // l5next after the last departure. LCRecon_Start at 0xf73608.
    for (const auto& object : m.sim.objects) {
        auto* recon = dynamic_cast<CReconChopper*>(object.get());
        if (!recon) continue;
        const scene::Vec3 target{-1.404787f, 23.070293f, 166.049149f};
        const scene::Vec3 start{-178.776993f, 23.070293f, 102.835182f};
        CHECK(recon->FlyIn(start, target));
        for (int i = 0; i < 51; ++i) recon->Update(.02f);
        recon->Update(.001f);
        const auto pos = m.world.World(recon->node).Translation();
        CHECK(near(pos.x, -146.8614f, .002f) && near(pos.y, 24.7662f, .002f) && near(pos.z, 114.2096f, .002f));
        CHECK(!(m.world.NodeAt(recon->node).flags & 2));
        for (int i = 0; i < 3500; ++i) recon->Update(.02f);
        CHECK(m.world.NodeAt(recon->node).flags & 2);
        const auto end = m.world.World(recon->node).Translation();
        CHECK(near(end.x, 154.8547f, .002f) && near(end.y, 24.7662f, .002f) && near(end.z, 221.7383f, .002f));
        CHECK(recon->FlyIn(start, target, -1));
        for (int i = 0; i < 3500; ++i) recon->Update(.02f);
        CHECK(!(m.world.NodeAt(recon->node).flags & 2));
        recon->FlyAway(180);
        for (int i = 0; i < 3500; ++i) recon->Update(.02f);
        CHECK(m.world.NodeAt(recon->node).flags & 2);
    }
    {
        CTrainingManager boards;
        const auto& bodies = CHavokManager::Get()->Bodies();
        const size_t first = bodies.size();
        // All nine instances share the child name but use different mesh templates.
        for (size_t i = 0; i < 9; ++i) {
            const std::string name = "L3_Target" + std::to_string(i);
            const std::string instance = name + "_inst";
            boards.AddTrainingProp(name.c_str());
            boards.UpdateProps();
            boards.SetTrainingPropRaised(instance.c_str(), true);
            CHECK(bodies.size() == first + i + 1);
            if (bodies.size() != first + i + 1) break;
            const auto& board = bodies.back();
            CHECK(board.enabled && !board.shapes.empty());
            const auto& desc = m.data.havokBodies.at(size_t(board.descriptor));
            const auto prop = std::find_if(m.data.props.begin(), m.data.props.end(),
                [&](const LevelProp& record) { return record.nameCrc == CalcStrCRC(name.c_str()); });
            CHECK(prop != m.data.props.end() && prop->meshCrc == desc.templateCrc);
            const auto* target = boards.FindTrainingProp(instance.c_str());
            CHECK(target && board.node == m.world.Find(target->node, CalcStrID("p_rigidbody")));
        }
        if (bodies.size() == first + 9) {
            // Target 0 already advanced eight times while the others were added.
            for (int i = 0; i < 8; ++i) boards.UpdateProps();
            const auto& board = bodies[first];
            // PAL MOUT 3, first ShowTarget after the raise. Motion +0x2c is inverse mass.
            CHECK(near(1.f / m.data.havokBodies.at(size_t(board.descriptor)).mass, .09849307f));
            const auto centre = board.matrix.Translation();
            // Motion +0x60 records the child origin before the first contact step.
            CHECK(near(centre.x, -151.205597f, .0001f) && near(centre.y, .834755f, .0001f) &&
                  near(centre.z, -13.404337f, .0001f));
            const auto up = board.matrix.Row(1);
            CHECK(near(up.x, .00122728f) && near(up.y, .99989337f) && near(up.z, -.01455811f));
            std::printf("board child %g %g %g up %g %g %g\n", double(centre.x), double(centre.y), double(centre.z),
                        double(up.x), double(up.y), double(up.z));
            const auto key = CalcStrCRC("L3_Target0_inst");
            boards.UpdateProps();
            const auto placed = board.matrix.Translation();
            std::printf("released %g %g %g\n", double(placed.x), double(placed.y), double(placed.z));
            CHECK(placed.y > centre.y && near(placed.y, .836206f, .002f));
            boards.ApplyTrainingForce(centre + scene::Vec3{0, 0, 3}, 2, 15);
            for (int i = 0; i < 150; ++i) boards.UpdateProps();
            CHECK(near(board.matrix.Translation().z, placed.z));
            for (size_t i = first; i < bodies.size(); ++i)
                CHECK(bodies[i].matrix.Row(1).y >= .98f);
            // PAL type 0, force only, four metres behind the child origin.
            boards.ApplyTrainingForce(centre - scene::Vec3{0, 0, 4}, 9, 4);
            int firstDown = 0;
            for (int step = 1; step <= 150; ++step) {
                boards.UpdateProps();
                const auto c = board.matrix.Translation();
                if (step == 1) CHECK(c.z > centre.z && !boards.TrainingPropDown(key));
                if (!firstDown && board.matrix.Row(1).y < .98f) firstDown = step;
                CHECK(boards.TrainingPropDown(key) == (firstDown != 0));
                if (step < 16 || step % 10 == 0)
                    std::printf("board %d %g %g %g up %g\n", step, double(c.x), double(c.y), double(c.z),
                                double(board.matrix.Row(1).y));
            }
            std::printf("board first down after %d updates\n", firstDown);
            CHECK(boards.TrainingPropDown(key));
            CHECK(std::fabs(board.matrix.Row(1).y) < .1f);
            const auto settled = board.matrix.Translation();
            CHECK(near(settled.y, .0915f, .05f));
            CHECK(near(settled.z, -11.9252f, .75f));
            boards.UpdateProps();
            CHECK(near(board.matrix.Translation().z, settled.z));
            boards.SetTrainingPropRaised("L3_Target0_inst", false);
            CHECK(!board.enabled);
            boards.SetTrainingPropRaised("L3_Target0_inst", true);
            CHECK(bodies.size() == first + 9 && bodies[first].enabled);
            // A new raise registers the child for pose correction again (0x18b0d0).
            for (int i = 0; i < 18; ++i) boards.UpdateProps();
            boards.ApplyTrainingForce(centre - scene::Vec3{0, 0, 4}, 9, 1);
            for (int i = 0; i < 10; ++i) boards.UpdateProps();
            const auto held = board.matrix.Translation();
            std::printf("board weak push %.8f %.8f %.8f\n", double(held.x), double(held.y), double(held.z));
            CHECK(near(held.x, centre.x, .0001f) && near(held.y, centre.y, .0001f) && near(held.z, centre.z, .0001f));
            CHECK(!boards.TrainingPropDown(key));
            boards.ClearTrainingProps();
            for (size_t i = first; i < bodies.size(); ++i) CHECK(!bodies[i].enabled);
        }
    }
    // PAL mout4_start, ReleaseGrenade at (-73.5,1.6,-45). The first
    // contact hands motion to a rigid body before the five-second expiry.
    for (int item : {1, 2}) {
        const auto* master = CPropManager::Get()->grenadeMaster[item - 1];
        CHECK(master && master->node >= 0);
        if (!master) continue;
        CProjectile moving(item, {-73.5f, 1.6f, -45}, {0, 2, 3}, &m.world, master->node);
        const int model = m.world.Scene().objects.front().node;
        CHECK(model != master->node);
        int contact = 0;
        float bounce = -1;
        int tick = 1;
        OneWorldStepPerFrame();
        for (; tick < 260 && moving.Update(.02f, *CHavokManager::Get()); ++tick) {
            if (tick == 1) CHECK(near(moving.position.y, 1.64f) && near(moving.velocity.y, 1.94108f));
            if (!moving.body.motion.empty()) {
                if (!contact) contact = tick;
                if (tick > contact) bounce = std::max(bounce, moving.position.y);
            }
            if (tick % 10 == 0 || tick == contact)
                std::printf("flight %d %d %g %g %g\n", item, tick, double(moving.position.x),
                            double(moving.position.y), double(moving.position.z));
        }
        std::printf("flight item %d hit %d bounce %g expiry %d z %g\n",
                    item, contact, double(bounce), tick, double(moving.position.z));
        CHECK(contact >= 96 && contact <= 100);
        CHECK(bounce > 0 && bounce < .5f);
        CHECK(tick == 250 || tick == 251);
        CHECK(near(moving.position.z, -38, 1.0f) && near(moving.position.y, -.07f, .1f));
        CHECK(near(m.world.World(model).Translation().z, moving.position.z));
        moving.Hide();
        CHECK(m.world.NodeAt(model).flags & 2);
        const size_t nodes = m.world.Scene().nodes.size(), entries = m.world.Scene().objects.size();
        CProjectile next(item, {}, {}, &m.world, master->node);
        CHECK(m.world.Scene().nodes.size() == nodes && m.world.Scene().objects.front().node == model);
        CProjectile simultaneous(item, {}, {}, &m.world, master->node);
        CHECK(m.world.Scene().objects.front().node != model && m.world.Scene().objects.size() == entries + 2);
        next.Hide();
        simultaneous.Hide();
        CHECK(m.world.Scene().objects.size() == entries);
    }
    // FireProjectile into the same crate. PAL hit on update eight.
    {
        CProjectile moving(4, {-72, 1, -42.89f}, {-25, 0, 0}, nullptr, -1, {-76.77f, 1, -42.89f});
        int tick = 1;
        while (tick < 30 && moving.Update(.02f, *CHavokManager::Get())) ++tick;
        std::printf("secondary contact %d at %g\n", tick, double(moving.position.x));
        CHECK(tick == 8 && moving.position.y == 1 && moving.body.motion.empty());
        CHECK(moving.position.x < -75.45f && moving.position.x > -76);
    }
    // Scripted flights (0x191bf8) test from the first segment, even
    // when the wanted point is still far ahead of the object.
    {
        CProjectile moving(7, {-72, 1, -42.89f}, {-25, 0, 0}, nullptr, -1, {-100, 1, -42.89f});
        for (int i = 0; i < 7; ++i) CHECK(moving.Update(.02f, *CHavokManager::Get()));
        CHECK(!moving.Update(.02f, *CHavokManager::Get()));
        CHECK(moving.normal.x > .9f && moving.position.y == 1);
    }
    // PAL mout4_start, two one-point hits then (9), (1), (8), (104). The first
    // corner releases at 112/125 and the second at 104/125.
    if (auto* crate = CPropManager::Get()->FindGenericProp(CalcStrCRC("GB_prp_crateMed_dsthvk_01"))) {
        const auto& bodies = CHavokManager::Get()->Bodies();
        const auto count = bodies.size();
        // FireBulletFX at the crate, with and without an actor target.
        const auto& source = *CAIManager::Get()->GetVehicleTargetList().front();
        CWeapon weapon;
        auto* rng = CRandomManager::Get()->GetProjectileRand();
        const auto saved = rng->Seed();
        for (bool targeted : {false, true, false}) {
            rng->SetSeed(0);
            weapon.UseVehicleRound({-72, 1, -42.89f}, {-76.77f, 1, -42.89f}, source, nullptr, false, targeted);
            std::printf("vehicle impact targeted %d health %d\n", targeted, crate->health);
            if (targeted) CHECK(crate->health == 123);
        }
        rng->SetSeed(saved);
        CHECK(crate->health == 122);
        crate->TakeHit(9);
        CHECK(bodies.size() == count);
        crate->TakeHit(1);
        CHECK(bodies.size() == count + 1);
        if (bodies.size() > count) {
            const int piece = bodies[count].node;
            CHECK(m.world.NodeAt(piece).parent == -1);
            CHECK(m.world.Scene().objects.front().node == piece);
            CHECK(m.world.NodeAt(piece).nameCrc == CalcStrCRC("p_cornerFL_goaway_0_90"));
            for (int i = 1; i <= 160; ++i) {
                if (i == 31) {
                    crate->TakeHit(8);
                    CHECK(bodies.size() == count + 2);
                }
                if (i == 66) {
                    crate->TakeHit(104);
                    CHECK(bodies.size() == count + 10);
                }
                crate->Update(.02f);
                const auto pos = bodies[count].matrix.Translation();
                if (i <= 4 || i % 10 == 0)
                    std::printf("crate corner %d %g %g %g\n", i, double(pos.x), double(pos.y), double(pos.z));
                if (i == 1) CHECK(near(pos.y, .985f, .02f));
                if (i == 25) CHECK(pos.y > 1.5f);
                if (i == 160) CHECK(pos.y < 1 && pos.y > -.2f);
            }
        }
    }
    {
        const auto& bodies = CHavokManager::Get()->Bodies();
        const auto count = bodies.size();
        auto* table = CPropManager::Get()->FindGenericProp(CalcStrCRC("GB_prp_table_dsthvk_01"));
        auto* couch = CPropManager::Get()->FindGenericProp(CalcStrCRC("GB_prp_couch_dsthvk_02"));
        auto* car = CPropManager::Get()->FindGenericProp(CalcStrCRC("VH_lnd_buick_01(6)"));
        if (table && couch && car) {
            table->TakeHit(12);
            CHECK(table->health == 27 && bodies.size() == count + 1);
            table->TakeHit(400);
            CHECK(bodies.size() == count + 6);
            couch->TakeHit(14);
            CHECK(couch->health == 30 && bodies.size() == count + 9);
            couch->TakeHit(400);
            CHECK(bodies.size() == count + 15);
            const int wreck = m.world.Find(car->node, CalcStrCRC("p_exploded"));
            CHECK(wreck >= 0 && (m.world.NodeAt(wreck).flags & 2));
            // Pinned civilian car. A side blast wakes the chassis and
            // both doors without releasing the wheels or sliding away.
            const int door = m.world.Find(car->node, CalcStrCRC("p_hk_door_l1"));
            const auto start = m.world.World(car->node).Translation();
            car->Update(.02f);
            CHECK(door >= 0 && near(m.world.World(car->node).Translation().y, start.y));
            car->ApplyPieceForce({-81, .2f, -36.4f}, 9, 4);
            float swing = 0;
            for (int i = 0; i < 220; ++i) {
                car->Update(.02f);
                if (door >= 0) swing = std::max(swing, std::fabs(m.world.NodeAt(door).local.m[0][2]));
            }
            const auto end = m.world.World(car->node).Translation();
            CHECK(near(end.x, start.x, .02f) && near(end.z, start.z, .02f));
            CHECK(end.y > start.y && end.y <= start.y + .21f);
            CHECK(swing > .1f && swing < 1 && bodies.size() == count + 15);
            car->TakeHit(201);
            CHECK(car->health == 198 && bodies.size() == count + 16);
            effects::Explosion hit(m.world.World(car->node).Translation());
            hit.flags = 0x40;
            hit.radius = 1;
            hit.f50 = 2;
            hit.Update(.02f);
            CHECK(car->health == 0 && bodies.size() == count + 17);
            CHECK(wreck >= 0 && !(m.world.NodeAt(wreck).flags & 2));
        }
    }
    FreeLevel();
    std::printf("game_tests --data: Train1: %zu world records, %zu scene objects (%d blocks, %d props, %d soldiers), "
                "%zu nodes, %d records not ported yet\n", m.data.entries.size(), list.size(), kinds["CLODObject"],
                kinds["CProp"], kinds["CSoldier"], m.world.Scene().nodes.size(), m.sim.stats.notPorted);
    std::printf("game_tests --data: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures;
}


// game_tests --camtrace TRACE (tools/pcsx2/camtrace.py, FSW_TEST_INSTALL for the level's collision): the main
// camera of the trace's first tick becomes ours; every next tick gets the target positions the original sampled
// (CMainCamera +0x2b8 / +0x2dc: the reference / viewed target nodes' positions of that tick's PreUpdate) and runs
// through CCameraManager::SimUpdate; then the camera's state is compared with the trace's.
static int camtraceTest(const char* path) {
    const char* env = std::getenv("FSW_TEST_INSTALL");
    if (!env || !*env) {
        std::puts("game_tests --camtrace: FSW_TEST_INSTALL not set, skipped");
        return 77;
    }
    MMI::SetBOLTPath(env);
    ResetFSWFileSystem();
    PakView pak;
    CHECK(pak.Load(ReadFSWFile("Train1.pak")));
    static MissionLevel m;
    AddPakMemFiles(pak, &m);
    CHECK(LoadMission(pak, "training1", false, &m));
    struct Rec {
        uint32_t n = 0, seed = 0;
        std::vector<uint8_t> b;
        bool hasInput = false;           // (traces from camtrace.py with the input: the tick's axes and the HUD)
        std::array<short, 25> axes{};    // CInputMapManager +0xc
        uint32_t hudFlags = 0, hudState = 0;  // CHUDCmd +0x114, +0x128
        float f(int o) const { float v; std::memcpy(&v, b.data() + o, 4); return v; }
        uint32_t u(int o) const { uint32_t v; std::memcpy(&v, b.data() + o, 4); return v; }
        scene::Vec3 v3(int o) const { return {f(o), f(o + 4), f(o + 8)}; }
    };
    std::vector<Rec> recs;
    {
        FILE* fp = std::fopen(path, "r");
        if (!fp) return 1;
        char line[4096];
        auto bytes = [](const char* hex, size_t n) {
            std::vector<uint8_t> v;
            for (size_t i = 0; i < n; ++i) {
                unsigned x = 0;
                std::sscanf(hex + 2 * i, "%2x", &x);
                v.push_back(uint8_t(x));
            }
            return v;
        };
        while (std::fgets(line, sizeof line, fp)) {
            unsigned n, seed;
            char hex[0x360 * 2 + 8], ax[0x32 * 2 + 8] = "", hud[0x4c * 2 + 8] = "";
            const int got = std::sscanf(line, "%u %x %1735s %107s %159s", &n, &seed, hex, ax, hud);
            if (got < 3) break;
            Rec r;
            r.n = n, r.seed = seed;
            r.b = bytes(hex, 0x360);
            if (got == 5 && std::strlen(ax) == 0x64 && std::strlen(hud) == 0x98) {
                r.hasInput = true;
                const std::vector<uint8_t> a = bytes(ax, 0x32), h = bytes(hud, 0x4c);
                for (int i = 0; i < 25; ++i) r.axes[size_t(i)] = short(a[size_t(2 * i)] | a[size_t(2 * i + 1)] << 8);
                // device 5's axes: the values MapAnalog sent this tick (the buffer at +0xc can change after the
                // mapping within the tick: the replay recorder's Write; it then differs from what the HUD got)
                for (int i = 0; i < 6; ++i)
                    r.axes[size_t(1 + i)] = short(h[size_t(0x40 + 2 * i)] | h[size_t(0x41 + 2 * i)] << 8);
                std::memcpy(&r.hudFlags, h.data(), 4);
                std::memcpy(&r.hudState, h.data() + 0x14, 4);
            }
            recs.push_back(std::move(r));
        }
        std::fclose(fp);
    }
    CHECK(recs.size() > 2);
    if (recs.size() < 2) return 1;
    CCameraManager* cm = CCameraManager::Get();
    CMainCamera& c = *cm->Main();
    ZeroWorld& w = m.world;
    const int refNode = w.NewObject(), viewNode = w.NewObject();
    // (`yaw`: the object's row 0 = (cos, 0, sin); the flyby's GetAzimuthFrom reads it: Zero_atan2 + pi / 2)
    auto place = [&](int node, const scene::Vec3& p, float yaw = 0.0f) {
        scene::Mat4 mt;
        mt.m[0][0] = std::cos(yaw), mt.m[0][2] = std::sin(yaw);
        mt.m[2][0] = -std::sin(yaw), mt.m[2][2] = std::cos(yaw);
        mt.m[3][0] = p.x, mt.m[3][1] = p.y, mt.m[3][2] = p.z;
        w.SetLocal(node, mt);
    };
    const Rec& r0 = recs[0];
    place(refNode, r0.v3(0x2b8));
    place(viewNode, r0.v3(0x2dc));
    c.SetViewedObject(w, viewNode, false);
    c.SetReferenceObject(w, refNode, false);
    // the state of the first tick
    auto load = [&](const Rec& r) {
        c.flags = r.u(0);
        CCameraPhysics& ph = c.physics;
        ph.target = r.v3(0x30), ph.lookat = r.v3(0x3c);
        ph.azimuthOffset = r.f(0x48), ph.lookatDist = r.f(0x4c), ph.inclinOffset = r.f(0x50), ph.lookatDist2 = r.f(0x54);
        ph.shake = r.f(0x58);
        auto ang = [&](CCamAngControl& a, int o) {
            a.target = r.f(o), a.factor = r.f(o + 4), a.maxAccel = r.f(o + 8), a.maxDecel = r.f(o + 12);
            a.maxVel = r.f(o + 16), a.value = r.f(o + 20), a.vel = r.f(o + 24), a.lastTarget = r.f(o + 28);
        };
        ang(ph.azimuth, 0x8c);
        ang(ph.inclination, 0xac);
        ph.prevTarget = r.v3(0xcc), ph.velocity = r.v3(0xd8);
        ph.matrix = scene::Mat4::FromFloats(reinterpret_cast<const float*>(r.b.data() + 0xf0));
        CSteadyCamFX& st = c.steady;
        st.amount = r.f(0x130), st.mag = r.f(0x134), st.resist = r.f(0x138), st.minT = r.f(0x13c), st.maxT = r.f(0x140);
        st.offset = r.v3(0x144), st.vel = r.v3(0x150), st.target = r.v3(0x15c), st.timer = r.f(0x168);
        CRunningCamFX& rn = c.running;
        rn.state = int(r.u(0x17c)), rn.speed = r.f(0x184), rn.offsetY = r.f(0x188), rn.level = r.f(0x18c);
        c.impact.level = r.f(0x198);
        c.state = int(r.u(0x19c));
        c.azimuth = r.f(0x1b8), c.azimuthVel = r.f(0x1bc), c.inclination = r.f(0x1c0), c.inclVel = r.f(0x1c4);
        c.radius = r.f(0x1c8), c.view = int(r.u(0x1cc));
        c.vertExtra = r.f(0x1e0), c.vertTarget = r.f(0x1e4), c.vertRate = r.f(0x1e8), c.nudgeSide = int(r.u(0x204));
        c.refPoint = r.v3(0x2ac), c.refPrev = r.v3(0x2b8), c.refVel = r.v3(0x2c4);
        c.viewPoint = r.v3(0x2d0), c.viewPrev = r.v3(0x2dc), c.viewVel = r.v3(0x2e8);
        c.refFiltered = r.v3(0x2f4), c.viewFiltered = r.v3(0x300);
        c.zoom = r.f(0x33c), c.hudShake = r.f(0x354);
        // (the flyby states hand the objects over (SetViewedObject / SetReferenceObject): the replay's stand-ins
        // stay the camera's objects)
        c.viewed = viewNode, c.reference = refNode, c.viewedTarget = c.referenceTarget = -1;
        CRandomManager::Get()->GetCameraRand()->SetSeed(r.seed);
    };
    load(r0);
    float worstPos = 0, worstAng = 0;
    int seedOk = 0, ticks = 0, cuts = 0, sticks = 0;
    float worstRadius = 0, worstAuto = 0, worstIncl = 0;
    int collided = 0, inputTicks = 0, flagsOk = 0, withInput = 0, replayed = 0;
    int flyTicks = 0, stateOk = 0;
    std::array<int, 8> stateTicks{};
    for (const Rec& r : recs) withInput += r.hasInput;
    if (withInput) {
        CHUDCmd* hud = CHUDCmd::Get();
        hud->Reset();
        hud->InitHandlerSetup();
        hud->EarlySetup();
        CInputMapManager::Get()->Reset();
        CInput::SetCapture(5, hud);
    }
    for (size_t t = 1; t < recs.size(); ++t) {
        const Rec& r = recs[t];
        if (r.n != recs[t - 1].n + 1) continue;  // (a gap in the trace)
        // one tick from the trace's previous state (the scripts also move / cut the camera between ticks: those
        // ticks show up as a cut: the trace's velocity starts again from zero far from where it was)
        load(recs[t - 1]);
        const scene::Vec3 jump = r.v3(0x120) - recs[t - 1].v3(0x120);
        if (scene::Dot(jump, jump) > 1.0f) {
            ++cuts;
            continue;
        }
        place(refNode, r.v3(0x2b8));
        place(viewNode, r.v3(0x2dc));
        // (SwitchViewTo runs from the HUD's input before the camera's update: a tick that leaves the team state
        // already updates in the new state)
        const int flyState = recs[t - 1].u(0x19c) != 1 ? int(recs[t - 1].u(0x19c)) : int(r.u(0x19c));
        if (r.hasInput && flyState == 1) {
            // the tick's input through the ported path: CInputMapManager (device 5) -> CHUDCmd::HandleMsg(MAxisMove)
            // -> CHUDInactiveState -> BaseHandleAxes -> CMainCamera::HandleAxes, then the camera's update
            load(recs[t - 1]);
            CHUDCmd* hud = CHUDCmd::Get();
            CHECK(r.hudState == 0x710b20u);  // (CHUDInactiveState::s_Instance: the state the trace stays in)
            hud->flags = recs[t - 1].hudFlags;
            hud->state = &CHUDInactiveState::s_Instance;
            CameraInput().movementCursorState = 0;
            std::array<short, 25> axes = r.axes;
            // the lesson script holds the left stick locked here (CScriptManager::GetAnalogIsLocked: the trace's HUD
            // stays in CHUDInactiveState with the stick past 0.55); the port has no scripts: leave it out
            axes[1] = axes[2] = 0;
            // (the tick's step: ZeroTime::GetStep, the measured frame time the camera keeps at +0x2a8, not always 0.02)
            CInputMapManager::Get()->UpdateFrom(axes.data(), nullptr, r.f(0x2a8));
            inputTicks += r.axes[3] != 0 || r.axes[4] != 0 || r.axes[5] != 0 || r.axes[6] != 0;
            ++replayed;
            worstIncl = std::max(worstIncl, std::fabs(c.inclination - r.f(0x1c0)));
            // (the tick whose HUD switches the soldier: its SetState runs after the camera's update; the trace's
            // late read can catch the HUD's bit 0x10 already set with the camera bytes read before it)
            const bool switching = t + 1 < recs.size() && recs[t + 1].u(0x19c) != 1;
            flagsOk += ((hud->flags ^ r.hudFlags) & ~(switching ? 0x10u : 0u)) == 0 && c.flags == r.u(0);
            cm->SimUpdate(r.f(0x2a8));
        } else if (flyState != 1) {
            // the flyby states (SwitchViewTo 0x239fd8): no stick; the fly states set the azimuth from the reference
            // soldier's facing (GetAzimuthFrom), which the trace does not hold: the yaw that gives the trace's
            // azimuth after the tick (a few corrections: Zero_atan2 is an approximation)
            const int st = flyState;
            float yaw = r.f(0x1b8) - 1.5707964f;
            for (int it = 0; it < (st == 3 || st == 4 ? 6 : 1); ++it) {
                load(recs[t - 1]);
                if (c.state == 1) {
                    CHUDCmd::Get()->flags = recs[t - 1].hudFlags;
                    c.SetState(st);  // (SwitchViewTo's SetState: CHUDCmd +0x114 bit 0x10 on)
                    if (r.hasInput) flagsOk += it == 0 && CHUDCmd::Get()->flags == r.hudFlags, replayed += it == 0;
                }
                place(refNode, r.v3(0x2b8), yaw);
                c.stick = 0;
                cm->SimUpdate(r.f(0x2a8));
                yaw -= SubtractAngles(c.azimuth, r.f(0x1b8));
            }
            ++flyTicks;
            ++stateTicks[size_t(st & 7)];
            stateOk += c.state == int(r.u(0x19c));
        } else {
        // the tick's right stick is not in the trace: HandleAxes' x (0 or +-1 after the dead zone with a digital
        // stick) is the one of the three that gives the trace's result; its y has set the inclination the trace shows
        float bestErr = 1e30f, bestStick = 0;
        for (float stick : {0.0f, 1.0f, -1.0f}) {
            load(recs[t - 1]);
            c.inclination = r.f(0x1c0);
            c.stick = stick;
            cm->SimUpdate(r.f(0x2a8));
            const scene::Vec3 e = c.physics.matrix.Translation() - r.v3(0x120);
            const float err = scene::Dot(e, e) + std::fabs(c.azimuth - r.f(0x1b8));
            if (err < bestErr) bestErr = err, bestStick = stick;
        }
        load(recs[t - 1]);
        c.inclination = r.f(0x1c0);
        c.stick = bestStick;
        sticks += bestStick != 0.0f;
        cm->SimUpdate(r.f(0x2a8));
        }
        ++ticks;
        const scene::Vec3 d = c.physics.matrix.Translation() - r.v3(0x120);
        const float dp = std::sqrt(scene::Dot(d, d));
        float da = 0;
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) da = std::max(da, std::fabs(c.physics.matrix.m[i][j] - r.f(0xf0 + 16 * i + 4 * j)));
        // (the camera generator also feeds CCameraManagerImp::VisUpdate's vibration roll / yaw when the viewed
        // camera vibrates: 4 draws more in such a tick; not part of the simulation)
        {
            // (and CBlendCam's own CSteadyCamFX (slot 10, 4 draws when its timer runs out) is not in the trace: its
            // timer here starts from the port's, so its draws may come a tick apart from the trace's; the whole
            // camera stream is compared tick by tick in the orders routes, ai_tests --route)
            ZeroRandom z(CRandomManager::Get()->GetCameraRand()->Seed());
            bool ok = z.Seed() == r.seed;
            for (int i = 0; i < 4; ++i) z.GetRand();
            ok |= z.Seed() == r.seed;
            ZeroRandom zr(r.seed);
            for (int i = 0; i < 4; ++i) zr.GetRand();
            ok |= zr.Seed() == CRandomManager::Get()->GetCameraRand()->Seed();
            seedOk += ok;
        }
        if (dp > worstPos || da > worstAng || CRandomManager::Get()->GetCameraRand()->Seed() != r.seed)
            if (std::getenv("FSW_CAMTRACE_VERBOSE"))
                std::printf("tick %u: position off %g, rows off %g, seed %08x / %08x, radius %g / %g, inclination "
                            "%g / %g, azimuth %g / %g\n", r.n, double(dp), double(da),
                            CRandomManager::Get()->GetCameraRand()->Seed(), r.seed, double(c.radius),
                            double(r.f(0x1c8)), double(c.inclination), double(r.f(0x1c0)), double(c.azimuth),
                            double(r.f(0x1b8)));
        worstPos = std::max(worstPos, dp);
        worstRadius = std::max(worstRadius, std::fabs(c.info.radius - r.f(0x318)));
        worstAuto = std::max(worstAuto, std::fabs(c.info.autolook - r.f(0x328)));
        collided += r.f(0x318) < c.defaultRadius[0] - 1e-4f || std::fabs(r.f(0x328)) > 1e-6f;
        worstAng = std::max(worstAng, da);
    }
    std::printf("game_tests --camtrace: %d cuts skipped, %d ticks with the right stick, %d with camera collision or "
                "autolook; target info radius at most %g off, autolook at most %g off\n", cuts, sticks, collided,
                double(worstRadius), double(worstAuto));
    std::printf("game_tests --camtrace: %d ticks, position at most %g off, matrix rows at most %g off, seed equal "
                "in %d\n", ticks, double(worstPos), double(worstAng), seedOk);
    if (flyTicks) {
        std::printf("game_tests --camtrace: %d flyby ticks (pan %d, fly %d, fly reverse %d, realign %d, slide %d, fly "
                    "at %d), the next state equal in %d\n", flyTicks, stateTicks[2], stateTicks[3], stateTicks[4],
                    stateTicks[5], stateTicks[6], stateTicks[7], stateOk);
        CHECK(stateOk == flyTicks);
    }
    if (withInput) {
        std::printf("game_tests --camtrace: input replayed in %d ticks (%d with the right stick or L1 / R1): "
                    "inclination at most %g off, HUD / camera flags equal in %d\n", replayed, inputTicks,
                    double(worstIncl), flagsOk);
        CHECK(flagsOk == replayed && worstIncl < 1e-6f);
    }
    CHECK(seedOk == ticks && worstPos < 1e-4f && worstAng < 1e-4f && worstRadius < 1e-4f && worstAuto < 1e-4f);
    return g_failures;
}


// CMortarStrike::Update 0x12fcb0: 3 ranging shells 3 s apart (0.5 s pause), one strike, nine barrage shells 1 s apart;
// each shell scatters with two mission draws; done after the ninth barrage shell, which clears the asset call.
static void testMortarStrike() {
    auto* m = fsw::game::CSpecialAssetManager::Get();
    m->Reset();
    fsw::game::CMovementCursor::Get()->supportRequested = true;
    m->CreateMortarAttack({0, -1000, 0});
    auto& random = *CRandomManager::Get()->GetMissionRand();
    random.SetSeed(1);
    std::vector<int> shells;
    int tick = 0;
    for (; tick < 3000 && m->Count(); ++tick) {
        const uint32_t before = random.Seed();
        m->Update(0.02f);
        if (random.Seed() != before) {
            random.SetSeed(before);
            random.GetRand(), random.GetRand();
            CHECK(random.Seed() != before);
            shells.push_back(tick);
        }
    }
    CHECK(shells.size() == 13);
    if (shells.size() == 13) {
        CHECK(shells[0] == 150);                   // 3.0 s after the call (the first tick past 3 s)
        CHECK(shells[1] - shells[0] == 176);       // 0.5 s pause + 3 s
        CHECK(shells[3] - shells[2] == 152);       // the next tick drops into the strike, then 3 s
        CHECK(shells[4] - shells[3] == 76);        // 0.5 s pause + 1 s
        CHECK(shells[12] - shells[11] == 51);
    }
    CHECK(!fsw::game::CMovementCursor::Get()->supportRequested);
    m->Reset();
}

// fsw::scene::det (crossplay maths, the same bits on x86-64 and the Vita's ARM): within a few ulp of the C library,
// std::atan2's quadrants and signed zeros, the identities the ragdoll and vehicle solvers rely on
static void testDetMath() {
    using namespace fsw::scene::det;
    auto near = [](float actual, float expected) {
        if (actual == expected) return true;
        if (std::signbit(actual) != std::signbit(expected)) return false;
        const auto a = std::bit_cast<uint32_t>(actual), b = std::bit_cast<uint32_t>(expected);
        return (a > b ? a - b : b - a) <= 4;
    };
    for (int i = -10000; i <= 10000; ++i) {
        const float a = float(i) * 0.001f;
        const float x = float(i) / 10000;
        CHECK(near(Sin(a), std::sin(a)) && near(Cos(a), std::cos(a)));
        CHECK(near(Tan(a), std::tan(a)) && near(Atan(a), std::atan(a)));
        CHECK(near(Asin(x), std::asin(x)) && near(Acos(x), std::acos(x)));
        CHECK(near(Atan2(a, x - 0.5f), std::atan2(a, x - 0.5f)));
        CHECK(near(Hypot(a, x), std::hypot(a, x)));
        CHECK(std::fabs(Hypot(double(a), double(x)) - std::hypot(double(a), double(x))) < 4e-15);
        CHECK(Fmod(a, -0.013f) == std::fmod(a, -0.013f));
        const float base = 1 + x;
        for (float power : {0.06666667f, 0.5f, 1.25f, 16.f, 127.f})
            CHECK(near(Pow(base, power), std::pow(base, power)));
    }
    CHECK(std::signbit(Fmod(-6, 3)) && std::isnan(Fmod(1, 0)));
    CHECK(Fmod(1e30f, 0.1f) == std::fmod(1e30f, 0.1f));
    CHECK(Pow(0, 0) == 1 && Pow(2, -3) == 0.125f);
    float worst = 0;
    for (int i = -4000; i <= 4000; ++i) {
        const float a = float(i) * 0.0025f;  // -10 .. 10 rad
        worst = std::max({worst, std::fabs(Sin(a) - std::sin(a)), std::fabs(Cos(a) - std::cos(a)),
                          std::fabs(Atan(a) - std::atan(a))});
        const float x = float(i) / 4000.0f;  // -1 .. 1
        worst = std::max({worst, std::fabs(Asin(x) - std::asin(x)), std::fabs(Acos(x) - std::acos(x))});
        const float c = std::cos(a * 0.7f) * 3.0f, s = std::sin(a * 1.3f) * 2.0f;
        worst = std::max(worst, std::fabs(Atan2(s, c) - std::atan2(s, c)));
        worst = std::max(worst, std::fabs(Hypot(s, c) - std::hypot(s, c)) / 4.0f);
    }
    CHECK(worst < 1e-6f);
    CHECK(Atan2(0.0f, -1.0f) == kPi && Atan2(-0.0f, -1.0f) == -kPi);
    CHECK(Atan2(1.0f, 0.0f) == kHalfPi && Atan2(-1.0f, 0.0f) == -kHalfPi);
    CHECK(Atan2(0.0f, 0.0f) == 0.0f && Atan2(0.0f, -0.0f) == kPi);
    CHECK(Asin(1.0f) == kHalfPi && Acos(1.0f) == 0.0f && Acos(-1.0f) == kPi);
    CHECK(Sin(0.0f) == 0.0f && Cos(0.0f) == 1.0f);
}

// Chapter1_1::OnActivate starts the intro while PerMissionInit is still
// running. Playback must defer MovieDone without consuming the first frame.
static int replayIntroTest() {
    const auto* env = std::getenv("FSW_TEST_INSTALL");
    if (!env || !*env) return 77;
    MMI::SetBOLTPath(env);
    ResetFSWFileSystem();
    GameState state;
    LoadChapterDLL("chapter1.rel");
    const char* name = "Chapter1_1";
    if (!LoadLevel(GetPakFilePath(name).c_str(), state)) return 1;
    InitLevel();
    UnlockBonus(6);  // the existing Extras entry avoids a first-visit save question
    auto* settings = CSettings::Get();
    settings->levelCRC = CalcStrCRC(name);
    settings->saveType = 2;
    CRandomManager random;
    CReplayManager writer;
    writer.StartRecording(random);
    if (!writer.UpdateRecord(20, 20, random) || !writer.RecordInput({}, true, true)) return 1;
    writer.Freeze();
    CLoadSaveFile file;
    file.missionCRC = settings->levelCRC;
    file.replay = writer.Save(20);
    if (!MissionHandler::QueueReplay(std::move(file)) || !MissionHandler::Enter(name, nullptr)) return 1;
    CHECK(MissionHandler::PlayingReplay());
    CHECK(script::CScript::IsMoviePlaying() && script::CScript::IsFakeMovie());
    CHECK(!MenuManager()->IsActive());
    if (!g_failures) {
        MissionHandler::Tick();
        CHECK(!script::CScript::IsMoviePlaying() && !script::CScript::IsFakeMovie());
        CHECK(MissionHandler::PlayingReplay() && ZeroTime::GetTimeMs() == 0);
    }
    MissionHandler::Exit();
    FreeChapterDLL();
    return g_failures;
}

static void testPoseLocals() {
    ZeroWorld w;
    const int root = w.NewObject(), joint = w.NewObject(), tip = w.NewObject();
    w.Attach(joint, root);
    w.Attach(tip, joint);
    CAnimObject actor;
    actor.bones = {root, joint, -1, tip, 9000};
    actor.pose.resize(actor.bones.size());
    actor.pose[0].pos.x = 100;  // root motion is separate
    actor.pose[1].pos.x = 3;
    actor.pose[3].pos.y = 2;
    actor.ApplyPose(w);
    CHECK(w.World(tip).m[3][0] == 3 && w.World(tip).m[3][1] == 2);
    actor.ApplyPose(w, true);
    CHECK(!w.NodeAt(joint).dirty && !w.NodeAt(tip).dirty);

    // Reapplying the same pose cannot hide a new parent transform or an
    // intervening local write, including writes while already dirty.
    scene::Mat4 moved;
    moved.m[3][0] = 7;
    w.SetLocal(root, moved);
    actor.ApplyPose(w);
    CHECK(w.World(tip).m[3][0] == 10);
    w.SetLocal(joint, moved);
    w.SetLocal(tip, moved);
    actor.ApplyPose(w);
    CHECK(w.World(tip).m[3][0] == 10 && w.World(tip).m[3][1] == 2);
    actor.pose[3].pos.z = -0.0f;
    actor.ApplyPose(w);
    CHECK(std::signbit(w.NodeAt(tip).local.m[3][2]));
    CHECK(!w.NodeAt(joint).dirty && w.NodeAt(tip).dirty);

    // A change in any of the seven words must reach the node cache,
    // even if only the sign of a zero changed.
    const auto saved = actor.pose[3];
    for (int i = 0; i < 7; ++i) {
        w.World(tip);
        auto bits = std::bit_cast<std::array<uint32_t, 7>>(saved);
        bits[i] ^= 0x80000000u;
        actor.pose[3] = std::bit_cast<scene::BonePose>(bits);
        actor.ApplyPose(w);
        CHECK(w.NodeAt(tip).dirty);
        w.World(tip);
        actor.ApplyPose(w);
        CHECK(!w.NodeAt(tip).dirty);
        actor.pose[3] = saved;
        actor.ApplyPose(w);
        CHECK(w.NodeAt(tip).dirty);
    }

    // Two views may use different clips from the simulation. Only the
    // supplied bones participate, and later writes to a shared node win.
    actor.visualPose = actor.pose;
    actor.visualPose.resize(2);
    actor.visualPose[1].pos.x = -5;
    for (int view = 0; view < 2; ++view) {
        actor.ApplyPose(w, true);
        CHECK(w.World(tip).m[3][0] == 2 && w.World(tip).m[3][1] == 2);
        actor.ApplyPose(w);
        CHECK(w.World(tip).m[3][0] == 10);
    }
    CAnimObject other;
    other.bones = {root, joint, joint};
    other.pose.resize(4);
    other.pose[1].pos.x = 8;
    other.pose[2].rot = {0, 0, 1, 0};
    other.ApplyPose(w);
    CHECK(w.World(tip).m[3][0] == 7 && w.World(tip).m[3][1] == -2);
    actor.ApplyPose(w);
    CHECK(w.World(tip).m[3][0] == 10 && w.World(tip).m[3][1] == 2);

    // Snapshot worlds copy nodes without the source scene's pose cache.
    // The first write must establish its own slot, even for identical bits.
    ZeroWorld snapshot;
    snapshot.Scene().nodes = w.Scene().nodes;
    actor.ApplyPose(snapshot);
    CHECK(snapshot.NodeAt(joint).dirty);
    CHECK(snapshot.World(tip).m[3][0] == 10);
    actor.ApplyPose(snapshot);
    CHECK(!snapshot.NodeAt(joint).dirty);
    const int extra = snapshot.NewObject();
    snapshot.SetLocal(extra, moved);
    other.bones = {root, extra};
    other.ApplyPose(snapshot);
    CHECK(snapshot.World(extra).m[3][0] == 8);
    actor.ApplyPose(snapshot);
    CHECK(!snapshot.NodeAt(joint).dirty && !w.NodeAt(joint).dirty);

    // A whole group can match, or any single joint can break it.
    // Use distinct nodes with equal inputs to catch a remap or a stale
    // cache entry that still holds the requested pose.
    CAnimObject group;
    group.bones.push_back(root);
    for (int j = 0; j < 8; ++j) group.bones.push_back(w.NewObject());
    group.pose.resize(group.bones.size());
    group.ApplyPose(w);
    for (int j = 1; j <= 8; ++j) {
        const int bone = group.bones[j];
        w.World(bone);
        group.ApplyPose(w);
        CHECK(!w.NodeAt(bone).dirty);
        w.SetLocal(bone, moved);
        group.ApplyPose(w);
        CHECK(w.World(bone).m[3][0] == 0);
        group.pose[j].pos.x = float(j);
        group.ApplyPose(w);
        CHECK(w.World(bone).m[3][0] == float(j));
    }
    std::swap(group.bones[2], group.bones[7]);
    group.ApplyPose(w);
    CHECK(w.World(group.bones[2]).m[3][0] == 2 && w.World(group.bones[7]).m[3][0] == 7);
    group.bones[4] = group.bones[1];
    group.ApplyPose(w);
    CHECK(w.World(group.bones[1]).m[3][0] == 4);

    w.Reset();
    for (int i = 0; i <= tip; ++i) w.NewObject();
    actor.ApplyPose(w);
    CHECK(w.World(joint).m[3][0] == 3 && w.World(tip).m[3][1] == 2);
}

static void testHumanRender() {
    auto m = std::make_unique<MissionLevel>();
    auto& scene = m->world.Scene();
    const int node = m->world.NewObject();
    scene.AddObject(node, 0);
    scene.AddObject(node, 0);
    scene.AddObject(m->world.NewObject(), 0);
    auto add = [&](float alpha) {
        auto h = std::make_unique<CHuman>();
        h->node = node;
        h->alpha = alpha;
        m->sim.objects.push_back(std::move(h));
    };
    add(.5f);
    SetHumanRender(*m);
    CHECK(scene.objects[0].drawn && scene.objects[1].colour == 0x7fffffffu);
    CHECK(scene.objects[2].drawn && scene.objects[2].colour == 0xffffffffu);
    add(0);
    SetHumanRender(*m);
    CHECK(!scene.objects[0].drawn && !scene.objects[1].drawn);
    add(1);
    SetHumanRender(*m);
    CHECK(scene.objects[1].drawn && scene.objects[0].colour == 0xffffffu);
    CHECK(m->sim.objects.Humans().size() == 3 && m->sim.objects.Animated().size() == 3);
    m->sim.objects.clear();
    CHECK(m->sim.objects.Humans().empty() && m->sim.objects.Animated().empty());
    add(1);
    SetHumanRender(*m);
    CHECK(scene.objects[0].drawn && scene.objects[0].colour == 0xffffffffu);

    // More than one block, with a collision in the node index.
    // A later opaque human leaves the earlier tint on both instances.
    const int second = node + 128;
    while (scene.nodes.size() <= size_t(second)) m->world.NewObject();
    scene.AddObject(second, 0);
    add(.25f);
    for (int i = 0; i < 130; ++i) {
        auto h = std::make_unique<CHuman>();
        h->node = second;
        h->alpha = 0;
        m->sim.objects.push_back(std::move(h));
    }
    add(1);
    SetHumanRender(*m);
    CHECK(scene.objects[0].drawn && scene.objects[0].colour == 0x3fffffffu);
    CHECK(scene.objects[1].drawn && scene.objects[1].colour == 0x3fffffffu);
    CHECK(!scene.objects[3].drawn && scene.objects[3].colour == 0xffffffu);
    m->sim.objects.clear();
    SetHumanRender(*m);
    for (const auto& so : scene.objects) CHECK(so.drawn && so.colour == 0xffffffffu);
}

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--replay-intro") return replayIntroTest();
    if (argc > 2 && std::string(argv[1]) == "--camtrace") return camtraceTest(argv[2]);
    if (argc > 1 && std::string(argv[1]) == "--patrols") return patrolDataTests();
    if (argc > 1 && std::string(argv[1]) == "--court-path") return courtPathTests();
    if (argc > 1 && std::string(argv[1]) == "--crate-gap") return crateGapTests();
    if (argc > 1 && std::string(argv[1]) == "--bound-places") return boundPlacesTests();
    if (argc > 1 && std::string(argv[1]) == "--baggage-path") return baggagePathTests();
    if (argc > 1 && std::string(argv[1]) == "--vehicles") return vehicleDataTests();
    if (argc > 1 && std::string(argv[1]) == "--data") return dataTests();
    testPoseLocals();
    testHumanRender();
    testDetMath();
    testWld();
    testWorldSteps();
    testMortarStrike();
    testPhysics();
    testCharacterBoxes();
    testGhostWalls();
    testSweptWallOrder();
    testDeathShapes();
    testLimbs();
    testMovingDynamicCells();
    testRumble();
    testVehicleWheels();
    testCamera();
    testTeams();
    testHudInput();
    testZeroTree();
    testVehicleBoxes();
    testVehicleArc();
    testBulletSpheresInactiveActors();
    testExplosionDamage();
    testVehicleHit();
    testVehicleDetection();
    testPropOcclusion();
    testWindowShards();
    testCharactersTraceLine();
    testPlaneCrash();
    testAnimProp();
    testHelicopterDirtPerView();
    testVehicleEngineSound();
    testBodyPairs();
    testVehicleBody();
    testVehicleRayHit();
    testPathAndTerrainDeterminism();
    testRepeatedTerrainCasts();
    testWorldRayBounds();
    testCastPlaces();
    testTerrainRaySlabs();
    testRestoreVehicleBody();
    testSegmentBackstep();    testStandingMarker();
    testBodyLimit();
    testContactIsland();
    testSolverRayBounds();
    testSolverRayHit();
    testVehicleFrictionDescription();
    testParkedVehicleSuspension();
    testGenericProps();
    testTrainingProps();
    testSceneManager();
    testInAnothersPlace();
    testAgedLights();
    testLights();
    std::printf("game_tests: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures;
}
