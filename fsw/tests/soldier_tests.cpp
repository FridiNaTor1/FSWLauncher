// The soldiers' animation runtime (fsw/game/soldier.cpp, soldier_tables.cpp):
//   soldier_tests            unit tests on a small synthetic AnimationSet (queue rules, root motion, idle state
//                            machine, the tweak / fade layers)
//   soldier_tests --data     the tables CSoldier::InitTables builds from Train1's soldier set (FSW_TEST_INSTALL)
//   soldier_tests --replay F tools/pcsx2/soldierreplay.py output from a PCSX2 trace: every soldier's state of a
//                            tick is loaded, Tick runs with the next tick's step and AI inputs, and the result is
//                            compared with the next tick's record (FSW_TEST_INSTALL)
//   soldier_tests --lod F... tools/pcsx2/lodcap.py captures: the LOD objects, the LOD choice, the alpha as loaded
//   soldier_tests --pointfire F  tools/pcsx2/pointfirecap.py from Lesson 1's l1_enemy state: L1_OF_00's scripted point
//                            fire (Lesson1::OFFire) replayed natively with the captured positions, threat, steps and
//                            round clock; the action's states and every fire request (clip, burst, aim) compared
//   soldier_tests --head F   tools/pcsx2/headcap.py samples: CAnimHead::Update's pose (the blink, the eyes, the base)
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "managers/cheat_code_manager.h"
#include "effects/effects_manager.h"
#include "game/dev_protection.h"
#include "game/ai.h"
#include "game/ai_fire.h"
#include "game/ai_tuning.h"
#include "script/script.h"
#include "script/script_manager.h"
#include "game/rules_manager.h"
#include "game/camera.h"
#include "game/dev_orders.h"
#include "game/mission.h"
#include "game/draw_poses.h"
#include "game/objects.h"
#include "game/physics.h"
#include "game/weapon.h"
#include "game/soldier_tables.h"
#include "interface/crc.h"
#include "main/fswfile.h"
#include "main/level.h"
#include "main/mission_load.h"
#include "main/pakview.h"
#include "main/settings.h"
#include "managers/random_manager.h"
#include "mmi/system.h"

using namespace fsw;
using namespace fsw::game;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond)                                                                    \
    do {                                                                               \
        ++g_checks;                                                                    \
        if (!(cond)) {                                                                 \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
            ++g_failures;                                                              \
        }                                                                              \
    } while (0)

static bool Near(float a, float b, float eps = 1e-5f) { return std::fabs(a - b) <= eps; }

static void testBulletDispersion() {
    CWeapon weapon;
    ZeroRandom& random = *CRandomManager::Get()->GetProjectileRand();
    constexpr uint32_t seed = 0xf8c1eb48;
    const scene::Vec3 from{-85.3677902f, 1.54184103f, 125.500618f};
    const scene::Vec3 to{2.35172272f, 1.17390442f, 43.4983292f};
    random.SetSeed(seed);
    const scene::Vec3 unchanged = weapon.DistortBullet(from, to, 0.0f, false);
    CHECK(unchanged.x == to.x && unchanged.y == to.y && unchanged.z == to.z);
    CHECK(random.Seed() == seed);

    const scene::Vec3 point = weapon.DistortBullet(from, to, 10.0f, false);
    CHECK(Near(point.x, 0.00640892982f) && Near(point.y, -1.08932328f) && Near(point.z, 43.4338341f));
    CHECK(random.Seed() == 0x7d63b7d1);

    random.SetSeed(seed);
    weapon.bulletType = 2;
    const scene::Vec3 suppress = weapon.DistortBullet(from, to, 0.0f, true);
    CHECK(Near(suppress.x - to.x, 5.0f * (point.x - to.x)));
    CHECK(Near(suppress.y, point.y));
    CHECK(Near(suppress.z - to.z, 5.0f * (point.z - to.z), 2e-5f));
    CHECK(random.Seed() == 0x7d63b7d1);
}

static void testBulletWorldTrace() {
    CHavokManager& world = *CHavokManager::Get();
    LevelCollision collision;
    // The muzzle is just behind a barrier that the offset ray origin skips.
    for (float x : {1.0f, 6.0f}) {
        const uint16_t vertex = uint16_t(collision.vertices.size());
        collision.vertices.insert(collision.vertices.end(), {{x, 0, -2}, {x, 4, -2}, {x, 2, 2}});
        collision.triangles.push_back({{vertex, uint16_t(vertex + 1), uint16_t(vertex + 2)}, 0x401a});
    }
    world.Setup(collision);
    CWeapon weapon;
    weapon.typeCrc = 0x2b2b4a49u;
    auto& fx = *effects::EffectsManager::Get();
    fx.Setup(nullptr);
    std::vector<scene::Vec3> effectPositions;
    fx.visible = [&effectPositions](const scene::Vec3& position, float) {
        effectPositions.push_back(position);
        return false;
    };
    const auto hitRound = weapon.UseWorldRound({0, 2, 0}, {2, 2, 0}, 0, false, false);
    CHECK(hitRound.use == CWeapon::RoundUse::fired);
    const auto& hit = hitRound.trace;
    CHECK(hit.hit && hit.body == -1 && hit.material == 0x401a);
    CHECK(Near(hit.end.x, 6) && Near(hit.end.y, 2) && Near(hit.normal.x, -1));
    CHECK(effectPositions.size() == 2 && Near(effectPositions.front().x, 0) && Near(effectPositions.back().x, 6));
    effectPositions.clear();
    const auto missRound = weapon.UseWorldRound({0, 2, 0}, {0, 2, 2}, 0, false, false);
    CHECK(missRound.use == CWeapon::RoundUse::fired);
    const auto& miss = missRound.trace;
    CHECK(!miss.hit && miss.body == -1);
    CHECK(Near(miss.end.x, 0) && Near(miss.end.y, 2) && Near(miss.end.z, 401.5f));
    CHECK(effectPositions.size() == 1 && Near(effectPositions.front().z, 0));
    fx.visible = nullptr;
    world.Reset();
}

static void testWeaponShellEjection() {
    ZeroWorld world;
    CSoldier soldier;
    CAISoldier actor;
    soldier.world = &world;
    soldier.aiSoldier = &actor;
    CWeapon weapon;
    weapon.owner = &soldier;
    weapon.clip = 2;
    weapon.muzzle = world.NewObject();
    weapon.shell = world.NewObject();

    const scene::Vec3 muzzleDirection{0.726040542f, 0.0236063227f, -0.687214553f};
    const scene::Vec3 muzzlePosition{-86.4635544f, 1.54643714f, 126.524963f};
    const scene::Vec3 ejectionDirection{0.536002755f, 0.606589377f, 0.587119699f};
    const scene::Vec3 ejectionPosition{-86.7821732f, 1.55435634f, 126.853546f};
    auto setMatrix = [&world](int node, const scene::Vec3& direction, const scene::Vec3& position) {
        scene::Mat4 matrix;
        matrix.m[0][0] = direction.x;
        matrix.m[0][1] = direction.y;
        matrix.m[0][2] = direction.z;
        matrix.m[3][0] = position.x;
        matrix.m[3][1] = position.y;
        matrix.m[3][2] = position.z;
        world.SetLocal(node, matrix);
    };
    setMatrix(weapon.muzzle, muzzleDirection, muzzlePosition);
    setMatrix(weapon.shell, ejectionDirection, ejectionPosition);

    auto& effects = *effects::EffectsManager::Get();
    effects.Setup(nullptr);
    effects.SetupObjects(&world.Scene(), [](uint32_t) { return 0; });
    ZeroRandom& random = *CRandomManager::Get()->GetEffectsRand();
    constexpr uint32_t before = 0x319ea6a9;
    constexpr uint32_t after = 0xdb3ec5da;
    const auto shot = [&] {
        return weapon.UseWorldRound(muzzlePosition, muzzlePosition + muzzleDirection, 0, false, false).use;
    };
    const auto sameVector = [](const scene::Vec3& a, const scene::Vec3& b) {
        return Near(a.x, b.x) && Near(a.y, b.y) && Near(a.z, b.z);
    };

    random.SetSeed(before);
    const effects::ShellCase expected(ejectionPosition, muzzleDirection, ejectionDirection, 1);
    random.SetSeed(before);
    CHECK(shot() == CWeapon::RoundUse::fired);
    CHECK(effects.Shells().size() == 1 && random.Seed() == after);
    if (!effects.Shells().empty()) {
        const effects::ShellCase& shell = *effects.Shells().back();
        CHECK(sameVector(shell.pos, expected.pos));
        CHECK(sameVector(shell.vel, expected.vel));
        CHECK(sameVector(shell.matrix.Row(0), expected.matrix.Row(0)));
    }

    weapon.shell = -1;
    random.SetSeed(before);
    const effects::ShellCase fallback(muzzlePosition - muzzleDirection * 0.5f,
                                       muzzleDirection, {-muzzleDirection.z, 0, muzzleDirection.x}, 1);
    random.SetSeed(before);
    CHECK(shot() == CWeapon::RoundUse::fired);
    CHECK(effects.Shells().size() == 2 && random.Seed() == after);
    if (effects.Shells().size() == 2) {
        const effects::ShellCase& shell = *effects.Shells().back();
        CHECK(sameVector(shell.pos, fallback.pos));
        CHECK(sameVector(shell.vel, fallback.vel));
    }
    CHECK(shot() == CWeapon::RoundUse::empty);
    CHECK(effects.Shells().size() == 2 && random.Seed() == after);
    effects.Reset();
}

static void testWeaponUseAmmo() {
    struct ArmedSoldier : CSoldier {
        ArmedSoldier(CInven& reserve, CAISoldier& actor) {
            inventory = &reserve;
            aiSoldier = &actor;
        }
    };
    CInven inventory;
    CAITeam team;
    CAISoldier actor;
    actor.team = &team;
    ArmedSoldier soldier(inventory, actor);
    SoldierTables tables{};
    scene::Animation idle, reload;
    idle.duration = 1.0f;
    reload.duration = 1.0f;
    tables.transitions[IDLE_STD_SIGHT][IDLE_STD_SIGHT][0] = {&idle, 0};
    tables.triggers[IDLE_STD_SIGHT][9] = {&reload, 0};
    tables.triggers[IDLE_STD_SIGHT][12] = {&reload, 0};
    soldier.tables = &tables;
    using RoundUse = CWeapon::RoundUse;
    ZeroRandom& random = *CRandomManager::Get()->GetProjectileRand();
    ZeroRandom& effectsRandom = *CRandomManager::Get()->GetEffectsRand();

    struct ReloadCase {
        int reserve, loaded, remaining;
        bool low, empty;
        RoundUse result;
    };
    for (const ReloadCase sample : {ReloadCase{10000000, 30, 9999970, false, false, RoundUse::reloaded},
                                    ReloadCase{2, 2, 0, true, false, RoundUse::reloaded},
                                    ReloadCase{0, 0, 0, false, true, RoundUse::empty}}) {
        CWeapon weapon;
        weapon.owner = &soldier;
        weapon.clip = 1;
        weapon.clipSize = 30;
        soldier.ClearQueue();
        soldier.QueueAnim(HumanAnim::IDLE, IDLE_STD_SIGHT, 0, 0, {&idle, 0}, {}, 0, 1, 1);
        inventory.SetQuantity(weapon.ammoKind, sample.reserve);
        const scene::Vec3 origin{0, 2, 0}, aim{2, 2, 0};
        ZeroRandom expectedEffects = effectsRandom;
        expectedEffects.GetRandFloat();
        CHECK(weapon.UseWorldRound(origin, aim, 10, false, true).use == RoundUse::fired);
        CHECK(effectsRandom.Seed() == expectedEffects.Seed());
        CHECK(weapon.clip == 0 && weapon.ReserveAmmo() == sample.reserve && !weapon.clipEmpty);
        // Use 0x1376b0: a successful reload goes on to fire the round (its spread and effects draw again), and the
        // round is not taken from the new clip
        ZeroRandom expectedProjectile = random;
        if (sample.result == RoundUse::reloaded) {
            for (int axis = 0; axis < 3; ++axis) expectedProjectile.GetRandCentered();
            expectedEffects.GetRandFloat();
        }
        const uint32_t projectileSeed = expectedProjectile.Seed();
        // MAILowAmmo / MAINoAmmo: the owner's AI soldier takes STRESS_LOWAMMO / STRESS_OUTOFAMMO (0x24bc70 / 0x24bca8)
        auto& tuning = *CAITuning::Get();
        const float oldLow = tuning.stressLowammo, oldOut = tuning.stressOutofammo;
        tuning.stressLowammo = 5, tuning.stressOutofammo = 7;
        actor.stress = 0;
        CHECK(weapon.UseWorldRound(origin, aim, 10, false, true).use == sample.result);
        CHECK(actor.stress == (sample.empty ? 7.0f : sample.low ? 5.0f : 0.0f));
        tuning.stressLowammo = oldLow, tuning.stressOutofammo = oldOut;
        actor.stress = 0;
        CHECK(random.Seed() == projectileSeed && effectsRandom.Seed() == expectedEffects.Seed());
        CHECK(weapon.clip == sample.loaded && weapon.ReserveAmmo() == sample.remaining);
        CHECK(weapon.lowAmmo == sample.low && weapon.clipEmpty == sample.empty && weapon.OutOfAmmo() == sample.empty);
        CHECK(soldier.IsQueuedTrigger(9) == (sample.result == RoundUse::reloaded));
    }
    {
        auto* settings = CSettings::Get();
        const auto old = *settings;
        settings->RestoreLevel("chapter2.pak", 1);
        auto* cheats = CCheatCodeManager::Get();
        cheats->ApplyCheatStr("MERCENARIES");
        CWeapon weapon;
        weapon.owner = &soldier;
        weapon.clipSize = 30;
        weapon.clip = 0;
        inventory.SetQuantity(weapon.ammoKind, 60);
        CHECK(weapon.UseBulletAmmo(nullptr) == RoundUse::reloaded);
        CHECK(weapon.clip == 30 && weapon.ReserveAmmo() == 60);
        for (int item : {1, 2, 4}) {
            inventory.SetQuantity(item, 3);
            soldier.pendingToss = item;
            soldier.HandleEvent(0xd556a2ca, 0);
            CHECK(inventory.GetQuantity(item) == (item == 2 ? 2 : 3));
        }
        CAIManager::Get()->Reset();
        *cheats = {};
        *settings = old;
    }
    for (int kind : {0, 1, 4, 5}) {
        CWeapon empty;
        empty.owner = &soldier;
        empty.clip = 0;
        empty.clipSize = 10;
        empty.ammoKind = kind;
        inventory.SetQuantity(kind, 10);
        soldier.ClearQueue();
        soldier.QueueAnim(HumanAnim::IDLE, IDLE_STD_SIGHT, 0, 0, {&idle, 0}, {}, 0, 1, 1);
        soldier.reloadTrigger = 12;
        CHECK(empty.UseWorldRound({0, 2, 0}, {2, 2, 0}, 10, false, true).use == RoundUse::reloaded);
        CHECK(soldier.IsQueuedTrigger(12) == (kind == 0 || kind == 5));
        CHECK(!soldier.IsQueuedTrigger(9));
    }
    soldier.reloadTrigger = -1;

    CWeapon weapon;
    weapon.fireInterval = 0.075f;
    random.SetSeed(0x7d63b7d1);
    CHECK(Near(weapon.GetBulletRate(), 0.197368421f) && random.Seed() == 0x49258efc);
    weapon.fireMode = 3;
    CHECK(weapon.GetBulletRate() == weapon.fireInterval && random.Seed() == 0x49258efc);
    weapon.fireMode = 1;
    weapon.typeCrc = 0xab99537c;
    CHECK(weapon.GetBulletRate() == weapon.fireInterval && random.Seed() == 0x49258efc);
}

static int shotDispersionReplay(const char* path) {
    std::ifstream file(path);
    CHECK(file.is_open());
    struct Sample {
        int tick;
        std::string stage;
        scene::Vec3 from, to;
        float variance;
        int bulletType;
        uint32_t seed;
    };
    const auto read = [&file](Sample& shot) {
        for (std::string line; std::getline(file, line);) {
            if (line.empty() || line.front() == '#') continue;
            std::istringstream row(line);
            const bool parsed = bool(row >> shot.tick >> shot.stage >> shot.from.x >> shot.from.y >> shot.from.z >>
                                     shot.to.x >> shot.to.y >> shot.to.z >> shot.variance >> shot.bulletType >>
                                     std::hex >> shot.seed);
            CHECK(parsed);
            return parsed;
        }
        return false;
    };
    CWeapon weapon;
    ZeroRandom& random = *CRandomManager::Get()->GetProjectileRand();
    int compared = 0;
    float worst = 0.0f;
    Sample input, output;
    while (read(input)) {
        if (!read(output)) {
            CHECK(false);
            break;
        }
        CHECK(input.stage == "input" && output.stage == "output" && input.tick == output.tick);
        CHECK(scene::Dot(input.from - output.from, input.from - output.from) == 0.0f);
        weapon.bulletType = input.bulletType;
        random.SetSeed(input.seed);
        const scene::Vec3 error = weapon.DistortBullet(input.from, input.to, input.variance, false) - output.to;
        const float distance = std::sqrt(scene::Dot(error, error));
        CHECK(distance <= 1e-5f);
        CHECK(random.Seed() == output.seed);
        worst = std::max(worst, distance);
        ++compared;
    }
    CHECK(compared > 0);
    std::printf("shot dispersion: %d reference rays, worst endpoint difference %.9g m, %d failures\n", compared,
                double(worst), g_failures);
    return g_failures != 0;
}

// ---- a synthetic soldier set: bones 0 (root), 1 (cog), 2 (spine); each animation keyed linearly
static scene::AnimTrack Track(scene::Vec3 p0, scene::Vec3 p1, float scale = 4.0f) {
    scene::AnimTrack t;
    t.scale = scale;
    for (const scene::Vec3& p : {p0, p1}) {
        t.rot.insert(t.rot.end(), {0, 0, 0, 32767});
        t.pos.insert(t.pos.end(), {int16_t(p.x / scale * 32767), int16_t(p.y / scale * 32767),
                                   int16_t(p.z / scale * 32767)});
    }
    return t;
}
static scene::Animation Anim(const char* name, float dur, scene::Vec3 root1, float spineY = 0.5f) {
    scene::Animation a;
    a.nameCrc = CalcStrCRC(name);
    a.duration = dur;
    a.tracks.push_back(Track({0, 0, 0}, root1));
    a.tracks.push_back(Track({0, 1, 0}, {0, 1, 0}));
    a.tracks.push_back(Track({0, spineY, 0}, {0, spineY, 0}));
    return a;
}
static scene::AnimationSet SyntheticSet() {
    scene::AnimationSet s;
    s.id = CalcStrCRC("soldier");
    for (const char* b : {"root", "sld1_ct_cog", "sld1_ct_spine"}) s.bones.push_back({CalcStrCRC(b), {}, {}});
    s.anims.push_back(Anim("sld1_std_idle0", 1.0f, {0, 0, 0}, 0.5f));
    s.anims.push_back(Anim("sld1_knl_idle0", 1.0f, {0, 0, 0}, 0.25f));
    s.anims.push_back(Anim("sld1_std_toKnl_N", 0.5f, {0, 0, 1}, 0.25f));  // the root moves 1 forward
    s.anims.push_back(Anim("sld1_knl_turn", 0.6f, {0, 0, 0}, 0.25f));
    s.anims.push_back(Anim("sld1_knl_toKnl_W", 0.8f, {0, 0, 0}, 0.25f));
    s.anims.push_back(Anim("sld1_std_tweak_H", 1.0f, {0, 0, 0}, 0.5f));
    return s;
}

static void testSecondaryEvent() {
    struct Actor : CSoldier {
        explicit Actor(CInven& inv) { inventory = &inv; }
    };
    CInven inventory;
    Actor actor(inventory);
    SoldierTables tables{};
    auto idle = Anim("idle", 1, {});
    auto shot = Anim("sld1_stdSight_shoot_GR", 28.0f / 30, {});
    // MOUT 3 trigger 8, both sight postures, event time 0x3f1b6db7.
    shot.events.push_back({17.0f / 28, 0xd556a2cau, 0});
    tables.transitions[IDLE_STD_SIGHT][IDLE_STD_SIGHT][0] = {&idle, 0};
    tables.triggers[IDLE_STD_SIGHT][8] = {&shot, 0};
    actor.tables = &tables;
    actor.QueueAnim(HumanAnim::IDLE, IDLE_STD_SIGHT, 0, 0, {&idle, 0}, {}, 0, 1, 1);
    CWeapon secondary;
    secondary.owner = &actor;
    auto request = [&] { return actor.FireGun(0, {1, 2, 3}, 1, 1, nullptr, false); };
    CHECK(!request());
    actor.weapons[1] = &secondary;
    CHECK(!request());
    secondary.ammoKind = 4;
    secondary.clipEmpty = true;
    CHECK(!request());
    inventory.SetQuantity(4, 2);
    secondary.clip = 1;
    auto* ai = CAIManager::Get();
    const auto before = ai->ReleaseCount(4);
    CHECK(request());
    actor.SkipIdles();
    actor.ApplyAnimation(0.56f);
    CHECK(ai->ReleaseCount(4) == before && inventory.GetQuantity(4) == 2);
    actor.ApplyAnimation(0.57f);
    CHECK(ai->ReleaseCount(4) == before + 1 && inventory.GetQuantity(4) == 1);
    CHECK(secondary.clip == 0);
    actor.ApplyAnimation(0.9f);
    CHECK(ai->ReleaseCount(4) == before + 1 && inventory.GetQuantity(4) == 1);
    actor.RemoveAnim();
    CHECK(request());
    actor.SkipIdles();
    actor.ApplyAnimation(0.57f);
    CHECK(ai->ReleaseCount(4) == before + 2 && inventory.GetQuantity(4) == 0);
    CHECK(secondary.clip == 1 && secondary.lowAmmo);
    ai->Reset();
}

static void testWorldBurst() {
    ZeroWorld world;
    CSoldier soldier;
    CWeapon weapon;
    soldier.world = &world;
    soldier.node = world.NewObject();
    soldier.physicsActive = true;
    soldier.weapons[0] = &weapon;
    weapon.owner = &soldier;
    weapon.node = world.NewObject();
    weapon.muzzle = world.NewObject();
    weapon.typeCrc = 0x2b2b4a49u;
    weapon.clip = 30;
    weapon.clipSize = 30;

    const scene::AnimationSet set = SyntheticSet();
    soldier.set = &set;
    SoldierTables tables{};
    const scene::Animation& idle = set.anims[0];
    const scene::Animation recoil = Anim("recoil", 0.1f, {});
    tables.transitions[IDLE_STD_SIGHT][IDLE_STD_SIGHT][0] = {&idle, 0};
    tables.shoot[IDLE_STD_SIGHT] = {&recoil, 0};
    soldier.tables = &tables;
    soldier.idleReq = IDLE_STD_SIGHT;
    soldier.QueueAnim(HumanAnim::IDLE, IDLE_STD_SIGHT, 0, 0, {&idle, 0}, {}, 0, 1, 1);

    ZeroRandom& random = *CRandomManager::Get()->GetProjectileRand();
    // MOUT 2 human 4, ticks 70–93. Seed the first world ray after the captured
    // character-hit roll. The later rounds start from the recorded update seeds.
    random.SetSeed(0x8af0de4d);
    CHECK(!soldier.FireWorldBurst({-10, 0, 0}, 3, 0, 10, false));
    CHECK(weapon.clip == 30 && random.Seed() == 0x8af0de4d);
    CHECK(soldier.FireWorldBurst({10, 0, 0}, 3, 0, 10, false));
    CHECK(weapon.clip == 29 && random.Seed() == 0x49258efc);
    CHECK(soldier.shootAnim == &recoil && Near(soldier.shootTime, 1.0f / 30.0f));
    for (float dt : {0.021f, 0.021f, 0.024f, 0.023f, 0.022f, 0.023f, 0.022f, 0.022f}) soldier.Update(dt);
    CHECK(weapon.clip == 29 && random.Seed() == 0x49258efc);
    random.SetSeed(0x9d43f24c);
    soldier.Update(0.023f);
    CHECK(weapon.clip == 28 && random.Seed() == 0x40042440);
    for (float dt : {0.021f, 0.024f, 0.023f, 0.022f, 0.022f, 0.023f, 0.022f}) soldier.Update(dt);
    CHECK(weapon.clip == 28 && random.Seed() == 0x40042440);
    random.SetSeed(0x31e4e890);
    soldier.Update(0.023f);
    CHECK(weapon.clip == 27 && random.Seed() == 0x778afcc4);
    for (int tick = 0; tick < 6; ++tick) soldier.Update(0.022f);
    CHECK(weapon.clip == 27 && random.Seed() == 0x778afcc4);
    // FireGun reaches FireBullet even with a positive spacing timer. This is
    // another explicit round, so the automatic update has no new burst to finish.
    random.SetSeed(0x137e3949);
    CHECK(soldier.FireWorldBurst({10, 0, 0}, 3, 0, 10, false));
    CHECK(weapon.clip == 26 && random.Seed() == 0x1ccbf214);
    for (int tick = 0; tick < 10; ++tick) soldier.Update(0.022f);
    CHECK(weapon.clip == 26 && random.Seed() == 0x1ccbf214);

    CHECK(soldier.FireWorldBurst({10, 0, 0}, 3, 0, 10, false));
    soldier.ClearQueue();
    const uint32_t lastSeed = random.Seed();
    soldier.Update(0.2f);
    CHECK(weapon.clip == 25 && random.Seed() == lastSeed);
    soldier.QueueAnim(HumanAnim::IDLE, IDLE_STD_SIGHT, 0, 0, {&idle, 0}, {}, 0, 1, 1);
    CHECK(soldier.FireWorldBurst({10, 0, 0}, 3, 0, 10, false));
}

static void testTrainingFireHit() {
    CSettings& settings = *CSettings::Get();
    const int priorMission = settings.missionIndex;
    settings.missionIndex = 1;
    ZeroWorld world;
    CAISoldier shooterAI, opponentAI;
    CSoldier shooter, opponent;
    CWeapon weapon;
    const scene::AnimationSet set = SyntheticSet();
    const scene::Animation& idle = set.anims[0];
    const scene::Animation recoil = Anim("recoil", 0.1f, {});
    const scene::Animation hit = Anim("hit", 0.5f, {});
    const scene::Animation fall = Anim("fall", 1.1f, {});
    SoldierTables tables{};
    tables.transitions[IDLE_KNL][IDLE_KNL][0] = {&idle, 0};
    tables.transitions[IDLE_STD][IDLE_STD][0] = {&idle, 0};
    tables.transitions[IDLE_STD_SIGHT][IDLE_STD_SIGHT][0] = {&idle, 0};
    tables.transitions[IDLE_STD][IDLE_STD_TAGGED][0] = {&fall, 0};
    tables.transitions[IDLE_STD_TAGGED][IDLE_STD_TAGGED][0] = {&idle, 0};
    tables.idleHitAnims[IDLE_STD] = {&hit, 0};
    tables.shoot[IDLE_STD_SIGHT] = {&recoil, 0};
    for (CSoldier* soldier : {&shooter, &opponent}) {
        soldier->world = &world;
        soldier->node = world.NewObject();
        soldier->tables = &tables;
        soldier->physicsActive = true;
        soldier->set = &set;
    }
    shooterAI.human = &shooter;
    shooterAI.body = &shooter;
    shooter.aiSoldier = &shooterAI;
    shooter.idleReq = IDLE_STD_SIGHT;
    shooter.QueueAnim(HumanAnim::IDLE, IDLE_STD_SIGHT, 0, 0, {&idle, 0}, {}, 0, 1, 1);
    shooter.baseHitProbability = 100.0f;
    shooter.baseDamageProbability = 100.0f;
    shooter.weapons[0] = &weapon;
    weapon.owner = &shooter;
    weapon.node = world.NewObject();
    weapon.muzzle = world.NewObject();
    weapon.clip = 30;
    weapon.clipSize = 30;
    weapon.typeCrc = 0x2b2b4a49u;
    weapon.bulletType = 1;

    opponentAI.human = &opponent;
    opponentAI.body = &opponent;
    opponentAI.SetSide(1);
    opponentAI.scanFlags = 8;
    opponent.aiSoldier = &opponentAI;
    opponent.QueueAnim(HumanAnim::IDLE, IDLE_STD, 0, 0, {&idle, 0}, {}, 0, 1, 1);
    opponent.curPos = {3, 0, 0};
    opponent.headCache = {3, 1.5f, 0};
    opponent.headCacheIdle = IDLE_STD;

    CRandomManager& random = *CRandomManager::Get();
    CHECK(!soldiersCantDie);
    CAITeam attached;
    soldiersCantDie = true;
    CHECK(!ProtectedByDeveloper(nullptr) && !ProtectedByDeveloper(&shooterAI));
    shooterAI.team = &attached;
    opponentAI.team = &attached;
    CHECK(ProtectedByDeveloper(&shooterAI) && !ProtectedByDeveloper(&opponentAI));
    shooterAI.QueueTrainingDamageState(4);
    CHECK(!shooter.invincible);
    shooter.ApplyDamageState(1);
    CHECK(shooter.bodyState == 0);
    soldiersCantDie = false;
    CHECK(!ProtectedByDeveloper(&shooterAI));
    shooterAI.team = opponentAI.team = nullptr;
    shooterAI.Idle(.023f);
    CHECK(shooter.bodyState == 0);
    // The short-range rifle shot draws twice for the interval and twice for the hit.
    // The close opponent takes a lethal wound from the captured AI seed.
    random.GetProjectileRand()->SetSeed(0x9ec356ff);
    random.GetAIRand()->SetSeed(0xdd5ec502);
    for (auto& bone : opponent.collBones) bone.a = opponent.node;
    const int splashes = effects::BloodSplash::Count();
    CHECK(shooter.FireWorldBurst(opponent.headCache, 1, 0, 10, false, &opponentAI));
    CHECK(weapon.clip == 29 && random.GetProjectileRand()->Seed() == 0xf0a4b2a3);
    CHECK(random.GetAIRand()->Seed() == 0xc01cef84);
    CHECK(opponent.bodyState == 0 && opponent.queue.front().anim.anim == &hit);
    CHECK(effects::BloodSplash::Count() == splashes);  // (a lesson's weapons draw no blood)
    opponentAI.Idle(0.023f);
    CHECK(opponent.bodyState == 6 && opponent.queue.front().anim.anim == &fall);
    CHECK(opponent.queue.front().idle == IDLE_STD_TAGGED && opponent.queue.front().time == 0.0f);
    // Lesson 4, actors 27 and 28. State 6 can coexist with a MOVE
    // node whose idle field is -1 (PCSX2 tick 9701).
    opponent.bodyState = 0;
    opponent.queue.front().mode = HumanAnim::MOVE;
    opponent.queue.front().idle = IDLE_NONE;
    opponent.stopIdleReq = IDLE_NONE;
    opponent.idleReq = IDLE_STD;
    opponent.moving = true;
    opponent.ApplyDamageState(6);
    CHECK(opponent.bodyState == 6 && opponent.idleReq == IDLE_STD_TAGGED && !opponent.moving);
    // The campaign uses the same hit message, then a fall without the tagged idle.
    settings.missionIndex = -1;
    opponent.bodyState = 0;
    opponentAI.SetSide(0);
    shooterAI.SetSide(1);
    opponentAI.team = &attached;
    opponent.moving = false;
    opponent.curPos = {3, 4, 0};
    soldiersCantDie = true;
    random.GetProjectileRand()->SetSeed(0x9ec356ff);
    weapon.UseCharacterRound({}, opponent.headCache, 0, false, false, false, opponentAI);
    opponentAI.Idle(.023f);
    CHECK(opponent.bodyState == 0);
    soldiersCantDie = false;
    // CWeapon::FireBulletLogic 0x137e28: a shooter whose CHuman +0x208 is off (SetInflictsDamage(false)) rolls
    // nothing and never hits
    shooter.inflictsDamage = false;
    random.GetProjectileRand()->SetSeed(0x9ec356ff);
    weapon.UseCharacterRound({}, opponent.headCache, 0, false, false, false, opponentAI);
    opponentAI.Idle(.023f);
    CHECK(opponent.bodyState == 0 && random.GetProjectileRand()->Seed() == 0x9ec356ff);
    shooter.inflictsDamage = true;
    random.GetProjectileRand()->SetSeed(0x9ec356ff);
    weapon.UseCharacterRound({}, opponent.headCache, 0, false, false, false, opponentAI);
    opponentAI.Idle(.023f);
    CHECK(opponent.bodyState == 4 && opponent.IsIdle(IDLE_KNL));
    CHECK(effects::BloodSplash::Count() == splashes + 1);  // BulletHit 0x1395f8: always for a man who falls
    effects::EffectsManager::Get()->Reset();
    // Campaign death during a move: KillActions finishes the move just after
    // SetDamageState. StopMoving needs the new idle even on a dead soldier.
    opponent.bodyState = 0;
    opponent.moving = true;
    opponent.path.emplace_back();
    opponent.stopIdleReq = IDLE_KNL;
    opponent.ApplyDamageState(6);
    CHECK(opponent.bodyState == 6 && opponent.IsIdle(IDLE_KNL));
    CHECK(opponent.queue.size() == 1 && opponent.queue.front().anim.anim == &idle);
    if (!opponent.queue.empty()) opponent.StopMoving();
    CHECK(opponent.path.empty() && !opponent.moving && opponent.IsIdle(IDLE_KNL));
    // FireBulletLogic 0x137e28 without a target (FireGun with none, not blind): the aim draw on the projectile
    // stream, nothing for a blind round or a shooter whose +0x208 is off
    ZeroRandom expected;
    const scene::Vec3 muzzlePoint{0, 1.5f, 0}, away{0, 1.5f, 10};
    random.GetProjectileRand()->SetSeed(0x1234567u);
    expected.SetSeed(0x1234567u);
    expected.GetRand();
    weapon.UseWorldRound(muzzlePoint, away, 0, false, false, nullptr, true);
    CHECK(random.GetProjectileRand()->Seed() == expected.Seed());
    random.GetProjectileRand()->SetSeed(0x1234567u);
    weapon.UseWorldRound(muzzlePoint, away, 0, false, false, nullptr, false);
    CHECK(random.GetProjectileRand()->Seed() == 0x1234567u);
    shooter.inflictsDamage = false;
    weapon.UseWorldRound(muzzlePoint, away, 0, false, false, nullptr, true);
    CHECK(random.GetProjectileRand()->Seed() == 0x1234567u);
    shooter.inflictsDamage = true;
    // a round at a vehicle actor: the aim draw, CAIVehicle::TakesFireFrom (a hostile side, or a suppressing round),
    // then the damage draw; the close opponent shot keeps the clip at the vehicle's root
    CVehicle vehicle;
    vehicle.world = &world;
    vehicle.node = world.NewObject();
    scene::Mat4 vehiclePlace;
    vehiclePlace.m[3][0] = 30;
    world.SetLocal(vehicle.node, vehiclePlace);
    const CRulesManager::ShotConditions conditions{CRulesManager::CurrentDifficulty(), false};
    const auto vehicleRound = [&](uint16_t side, int bulletType) {
        vehicle.side = side;
        weapon.bulletType = bulletType;
        random.GetProjectileRand()->SetSeed(0x89abcdefu);
        expected.SetSeed(0x89abcdefu);
        const float chance = CRulesManager::Get()->GetHitProbability(shooterAI, vehicle, conditions);
        const bool hostile = side != 2 && side != shooterAI.side;
        if (!(float(expected.GetRand() % 101u) > chance) && (hostile || bulletType == 2)) expected.GetRandFloat();
        weapon.UseVehicleTargetRound(muzzlePoint, {30, 1, 0}, 0, false, false, false, true, vehicle);
        return random.GetProjectileRand()->Seed() == expected.Seed() && expected.Seed() != 0x89abcdefu;
    };
    CHECK(vehicleRound(0, 1) && vehicleRound(1, 1) && vehicleRound(1, 2));
    random.GetProjectileRand()->SetSeed(0x89abcdefu);
    weapon.UseVehicleTargetRound(muzzlePoint, {30, 1, 0}, 0, false, false, false, false, vehicle);  // blind
    CHECK(random.GetProjectileRand()->Seed() == 0x89abcdefu);
    weapon.bulletType = 1;
    const int clipBefore = weapon.clip;
    weapon.UseVehicleTargetRound(muzzlePoint, {30, 1, 0}, 0, false, false, false, false, vehicle);
    CHECK(weapon.clip == clipBefore - 1);
    vehiclePlace.m[3][0] = 1;
    world.SetLocal(vehicle.node, vehiclePlace);
    weapon.UseVehicleTargetRound(muzzlePoint, {1, 1, 0}, 0, false, false, false, false, vehicle);
    CHECK(weapon.clip == clipBefore - 1);  // (an OPFOR shooter within short range of the target)
    settings.missionIndex = priorMission;
}

static void testQueue() {
    scene::AnimationSet s = SyntheticSet();
    CHuman h;
    h.set = &s;
    h.Init();
    const AnimRef idle{&s.anims[0], 0}, flagged{&s.anims[2], 3};
    // flagged animations: blends raised to 2, then capped at 4 x the duration (0.5 s -> 2)
    h.QueueAnim(HumanAnim::TRANSITION, IDLE_KNL, 0.5f, 9.0f, flagged, {}, 0, 1, 1);
    CHECK(h.queue.size() == 1 && Near(h.queue.back().inBlend, 2.0f) && Near(h.queue.back().outBlend, 2.0f));
    CHECK(Near(h.queue.back().duration, 0.5f) && h.queue.back().trigger == -1);
    // blended duration
    h.QueueAnim(HumanAnim::IDLE, IDLE_STD, 0, 0, idle, flagged, 0.5f, 1, 1);
    CHECK(Near(h.queue.back().duration, 0.75f));
    CHECK(h.CheckNextAnim(HumanAnim::IDLE, IDLE_STD, 0, 0, idle, flagged));
    CHECK(!h.CheckNextAnim(HumanAnim::IDLE, IDLE_KNL, 0, 0, idle, flagged));
    h.ClearTail();
    CHECK(h.queue.size() == 1);
    h.RemoveAnim();
    CHECK(h.queue.empty());
}

static void testRootMotion() {
    scene::AnimationSet s = SyntheticSet();
    CHuman h;
    h.set = &s;
    h.Init();
    h.curAngle = 1.5707964f;  // facing +x: the root's +z travel goes along +x
    h.QueueAnim(HumanAnim::TRANSITION, IDLE_KNL, 0, 0, {&s.anims[2], 0}, {}, 0, 1, 1);
    h.ApplyAnimation(0.25f);  // half way
    CHECK(Near(h.curPos.x, 0.5f, 1e-3f) && Near(h.curPos.z, 0.0f, 1e-3f));
    CHECK(Near(h.queue.front().transLeft.z, 0.5f, 1e-3f) && Near(h.lastSpeed, 2.0f, 1e-2f));
    CHECK(Near(h.queue.front().startAngle, 1.5707964f));
    // the LOD position: the cog track turned and added
    CHECK(Near(h.lodPos.y, 1.0f, 1e-3f) && Near(h.lodPos.x, 0.5f, 1e-3f));
}

static void testVisualMotion() {
    auto set = SyntheticSet();
    auto& clip = set.anims[2];
    set.visualClips.emplace(clip.nameCrc, Anim("sld1_std_toKnl_N", .5f, {0, 0, 2}, .75f));
    auto tables = BuildSoldierTables(set, false);
    CSoldier soldier;
    soldier.set = &set;
    soldier.CHuman::Init();
    soldier.tables = tables.get();
    soldier.QueueAnim(HumanAnim::TRANSITION, IDLE_KNL, 0, 0, {&clip, 0}, {}, 0, 1, 1);
    soldier.Tick(.25f);
    CHECK(Near(soldier.curPos.z, .5f, .001f));
    ZeroWorld world;
    int spine = world.NewObject();
    soldier.bones = {-1, -1, spine};
    soldier.ApplyPose(world, true);
    CHECK(Near(world.World(spine).Translation().y, .75f, .001f));
    soldier.ApplyPose(world);
    CHECK(Near(world.World(spine).Translation().y, .25f, .001f));
    CHECK(Near(soldier.queue.front().time, .25f));
}

// The pose for the picture waits until a picture or a fade asks for it. Whoever asks, and when, gets the bones that an
// evaluation at every update gives, also when another core works them out meanwhile.
static void testVisualPoseOnDemand() {
    auto set = SyntheticSet();
    for (size_t i = 0; i < set.anims.size(); ++i) {
        auto& clip = set.anims[i];
        const float k = float(i + 1) * 0.1f;
        clip.tracks[1] = Track({k, 1, 0}, {0, 1, k});
        clip.tracks[2] = Track({0, k, 0.3f}, {0.3f, 0, k});
        auto installed = clip;
        installed.tracks[1] = Track({0, 1, k}, {k * 2, 1, 0});
        installed.tracks[2] = Track({k, 0.5f, 0}, {0, k, 0.7f});
        set.visualClips.emplace(clip.nameCrc, installed);
    }
    auto tables = BuildSoldierTables(set, false);
    tables->lodBones.assign(set.bones.size(), 0);
    tables->lodBones[2] = 1;  // kept at its base pose while the soldier is far away
    ZeroCamera camera;
    SetVideoCamera(&camera);
    const auto clip = [&](size_t i) { return AnimRef{&set.anims[i], 0}; };
    int asked = 0, fades = 0;
    DrawPoses poses;
    DrawPoses::ahead = true;
    for (unsigned pattern = 0; pattern < 200; ++pattern) {
        CSoldier soldiers[3];
        auto queue = [&](int mode, int idle, float in, float out, size_t anim, AnimRef second = {}, float blend = 0) {
            for (auto& s : soldiers) {
                s.QueueAnim(mode, idle, in, out, clip(anim), second, blend, 1, 1);
                s.idleReq = idle;  // (nothing to turn or change to at the end)
            }
        };
        for (auto& s : soldiers) {
            s.set = &set;
            s.CHuman::Init();
            s.tables = tables.get();
        }
        queue(HumanAnim::IDLE, IDLE_STD, 0, 0, 0);
        uint32_t bits = pattern * 2654435761u + 12345u;
        auto draw = [&](unsigned range) {
            bits = bits * 1664525u + 1013904223u;
            return (bits >> 16) % range;
        };
        auto& every = soldiers[0];
        auto& seldom = soldiers[1];
        auto& elsewhere = soldiers[2];
        for (int tick = 0; tick < 150; ++tick) {
            poses.Finish();
            if (draw(12) == 0) {
                fades++;
                queue(HumanAnim::TRANSITION, IDLE_KNL, float(draw(3)), float(draw(3)), 2 + draw(3), clip(draw(2)),
                      float(draw(2)) * 0.5f);
                queue(HumanAnim::IDLE, draw(2) ? IDLE_KNL : IDLE_STD, float(draw(3)), 0, draw(2));
            }
            if (draw(10) == 0) camera.local.m[3][0] = draw(2) ? 100.0f : 0.0f;
            for (auto& s : soldiers) s.Tick(1.0f / 30);
            elsewhere.inPicture = tick % 3;
            poses.Start({&elsewhere});
            every.EvaluateVisualPose();
            if (draw(1 + pattern % 9)) continue;
            seldom.EvaluateVisualPose();
            poses.Finish();
            elsewhere.EvaluateVisualPose();
            ++asked;
            for (auto* s : {&seldom, &elsewhere})
                CHECK(every.visualPose.size() == 3 && s->visualPose.size() == 3 &&
                      !std::memcmp(every.visualPose.data(), s->visualPose.data(), 3 * sizeof(scene::BonePose)));
        }
        poses.Finish();
    }
    DrawPoses::ahead = false;
    CHECK(asked > 1000 && fades > 1000);
    SetVideoCamera(nullptr);
}

static void testIdleMachine() {
    scene::AnimationSet s = SyntheticSet();
    auto t = BuildSoldierTables(s, false);
    CHECK(t->transitions[IDLE_STD][IDLE_STD][0].anim == &s.anims[0]);
    CHECK(t->transitions[IDLE_KNL][IDLE_KNL][0].anim == &s.anims[1]);
    CHECK(t->transitions[IDLE_STD][IDLE_KNL][0].anim == &s.anims[2]);
    CHECK(t->stdIdles[IDLE_KNL] == CalcStrCRC("IDLE_KNL") && t->parents[IDLE_KNL_SIGHT_OC] == IDLE_KNL_SIGHT);
    CSoldier sd;
    sd.set = &s;
    sd.CHuman::Init();
    sd.tables = t.get();
    sd.ClearQueue();
    sd.QueueAnim(HumanAnim::IDLE, IDLE_STD, 0, 0, t->transitions[0][0][0], {}, 0, 1, 1);
    sd.pose.resize(3);
    // standing -> kneeling: the transition, then the kneeling idle
    sd.idleReq = IDLE_KNL;
    sd.Tick(0.02f);
    CHECK(sd.queue.size() == 2 && sd.queue.front().mode == HumanAnim::TRANSITION && sd.queue.front().idle == IDLE_KNL);
    CHECK(sd.queue.back().mode == HumanAnim::IDLE && sd.queue.back().idle == IDLE_KNL);
    CHECK(Near(sd.queue.front().time, 0.02f));
    // the spine fades from the saved standing pose (the transition's in blend is 1: a quarter second)
    for (int i = 0; i < 30; ++i) sd.Tick(0.02f);
    CHECK(sd.queue.size() == 1 && sd.queue.front().mode == HumanAnim::IDLE && sd.queue.front().idle == IDLE_KNL);
    CHECK(Near(sd.pose[2].pos.y, 0.25f, 1e-3f));
    CHECK(Near(sd.curPos.z, 1.0f, 2e-3f));  // the transition's root travel
    // a turn request while idle: 90 degrees to the left (requested pi/2 from 0: SubtractAngles -pi/2): the W turn
    // blended with the N one by 0 (s_Transitions[knl][knl][W / turn]: a TRANSITION node), then the idle. ProcessIdle
    // makes the heading the tweak's target (bTurnTweak); SkipIdles drops that again at once because the head node
    // is a transition, not a TURN / START / ADJUST one
    sd.SetOrientation(scene::Vec3{1, 0, 0});
    CHECK(sd.hasRequestedDir && Near(sd.requestedDir, 1.5707964f, 1e-3f));
    sd.Tick(0.02f);
    CHECK(!sd.hasRequestedDir && sd.queue.size() == 2 && sd.queue.front().mode == HumanAnim::TRANSITION);
    CHECK(sd.queue.front().anim.anim == &s.anims[4] && sd.queue.front().anim2.anim == &s.anims[3] &&
          Near(sd.queue.front().blend, 0.0f) && Near(sd.queue.front().duration, 0.8f));
    CHECK(!sd.bTurnTweak && sd.bClearTweaks && sd.bTargetHead && Near(sd.targetDir.x, 1.0f, 1e-3f));
}

static void testTweakRate() {
    // FUN_001123f8: the speed limit grows with the distance; Tick rate-limits the tweak by it
    scene::AnimationSet s = SyntheticSet();
    auto t = BuildSoldierTables(s, false);
    CSoldier sd;
    sd.set = &s;
    sd.CHuman::Init();
    sd.tables = t.get();
    sd.QueueAnim(HumanAnim::IDLE, IDLE_STD, 0, 0, t->transitions[0][0][0], {}, 0, 1, 1);
    sd.pose.resize(3);
    // the head looks 45 degrees left of the heading 0 (point 0: bTargetHead): the first tick switches to the head
    // mode (the weapon tweak is at 0), the next ones turn: hSpeed += dt * 10, the step hSpeed * dt (the limit
    // 2 * (|d| * 1.8 + 0.1) is far)
    sd.SetTweakDirection(0, scene::Vec3{1, 0, 1}, 1.0f);
    CHECK(!sd.bClearTweaks && sd.bTargetHead && !sd.bHead);
    sd.Tick(0.02f);
    CHECK(sd.bHead && sd.hTweak == 0.0f);
    sd.Tick(0.02f);
    CHECK(Near(sd.hSpeed, 0.2f) && Near(sd.hTweak, 0.004f));
    sd.Tick(0.02f);
    CHECK(Near(sd.hSpeed, 0.4f) && Near(sd.hTweak, 0.012f));
    // the head tweak animation is identity here: the pose is the idle's
    CHECK(Near(sd.pose[2].pos.y, 0.5f, 2e-4f));  // (the keys are steps of 4 / 32767)
}

// ---- data

// UpdateMove's turn bins and table rows; the dev orders' spec
static void testMovementHelpers() {
    int turn = -1;
    float f = 0;
    SoldierTurnBin(0.0f, &turn, &f);
    CHECK(turn == 1 && f == 0.0f);
    SoldierTurnBin(0.5f, &turn, &f);
    CHECK(turn == 1 && Near(f, 0.5f / 0.08726647f));
    SoldierTurnBin(-1.0f, &turn, &f);
    CHECK(turn == 2 && Near(f, 1.0f / 1.5707964f));
    SoldierTurnBin(1.0f, &turn, &f);
    CHECK(turn == 3 && Near(f, 1.0f / 1.5707964f));
    SoldierTurnBin(-3.0f, &turn, &f);
    CHECK(turn == 4 && Near(f, 3.0f / 3.1415927f));
    SoldierTurnBin(3.0f, &turn, &f);
    CHECK(turn == 5 && Near(f, 3.0f / 3.1415927f));
    SoldierTurnBin(0.7853982f, &turn, &f);  // the bin edges belong to the turns
    CHECK(turn == 3);
    SoldierTurnBin(-0.7853982f, &turn, &f);
    CHECK(turn == 2);
    CHECK(SoldierMoveRow(MOVE_WLK) == MOVE_WLK && SoldierMoveRow(MOVE_RSH60) == MOVE_RSH60);
    CHECK(SoldierMoveRow(MOVE_RSH_LOW) == MOVE_RSH && SoldierMoveRow(MOVE_RSH_SLOW) == MOVE_RSH);
    CHECK(SoldierMoveRow(MOVE_CARRY_SLOW) == MOVE_CARRY);

    std::vector<DevOrder> o;
    CHECK(ParseDevOrders("5:0:1:2:-1,0:-83.63,-0.15,84/-86,-0.15,81.5;40:3:0:0:0,1:1,2,3:short", &o));
    CHECK(o.size() == 2);
    if (o.size() == 2) {
        CHECK(o[0].tick == 5 && o[0].soldier == 0 && o[0].move == 1 && o[0].idle == 2 && o[0].dx == -1.0f &&
              o[0].dz == 0.0f && o[0].points.size() == 2 && o[0].points[1].z == 81.5f && !o[0].shortMove);
        CHECK(o[1].tick == 40 && o[1].soldier == 3 && o[1].points.size() == 1 && o[1].points[0].y == 2.0f &&
              o[1].shortMove);
    }
    std::vector<DevOrder> bad;
    CHECK(!ParseDevOrders("5:0:1:2:-1,0", &bad));            // no points
    CHECK(!ParseDevOrders("5:0:99:2:-1,0:1,2,3", &bad));     // no such move posture
    CHECK(!ParseDevOrders("5:0:1:2:-1,0:1,2:short", &bad));  // a point of two values
    CHECK(!ParseDevOrders("5:0:1:2:-1,0:1,2,3:long", &bad));
    CHECK(bad.empty());
}

// UpdateAlpha's step: Activate's 0 fades in from 0.2 by 2/s; near the camera (0.2) it falls back to 0.2, never below;
// hidden (target 0) it fades out to 0
// The lip keys {s8 animation, s8 time / 100, s16 time in 1/100 s}, -1 ends the list (CAnimHead::Update 0x105418).
static void testHeadKeys() {
    // One mouth key, one expression key, then a UTF-16 string.
    uint8_t lip[] = {1,0,0,0, 42,0,100,0,1,0,1,0,0,0,0,0,
                     255,0,0,0, 255,0,0,0, 'A',0,0x03,0x26,0,0};
    LoadLipData(lip, sizeof lip);
    CHECK(GetSubtitleText(42) == u"A\u2603" && GetSubtitleText(43).empty());
    LoadLipData(lip, sizeof lip - 1);
    CHECK(GetSubtitleText(42).empty());
    lip[12] = 255;
    LoadLipData(lip, sizeof lip);
    CHECK(GetSubtitleText(42).empty());
    LoadLipData(lip, 0);
    const uint8_t none[4] = {0xff, 0, 0, 0};
    CHECK(EvalHeadKeys(none, 0).a == -1);
    const uint8_t one[8] = {5, 30, 0, 0, 0xff, 0, 0, 0};
    HeadKey k = EvalHeadKeys(one, 500);
    CHECK(k.a == 5 && k.b == -1 && std::fabs(k.ta - 0.3f) < 1e-6f && k.ta == k.tb);
    const uint8_t two[12] = {2, 50, 0, 0, 3, 80, 100, 0, 0xff, 0, 0, 0};
    k = EvalHeadKeys(two, 50);  // between the keys: the first, blended toward the second
    CHECK(k.a == 2 && k.b == 3 && std::fabs(k.ta - 0.5f) < 1e-6f && std::fabs(k.tb - 0.8f) < 1e-6f &&
          std::fabs(k.blend - 0.5f) < 1e-6f);
    k = EvalHeadKeys(two, 150);  // past the last key: it holds
    CHECK(k.a == 3 && k.b == -1 && std::fabs(k.ta - 0.8f) < 1e-6f);
}

// The heads' tables point into their level's animation sets, and the next level's sets can lie at the very same address:
// the faces of a second mission in one sitting were drawn from freed memory, which crashed now and then.
static void testHeadOfNextLevel() {
    std::vector<scene::AnimationSet> sets(1);
    const auto level = [&](size_t others, float x) {
        const auto clip = [](const char* name, float at) {
            scene::Animation a;
            a.nameCrc = CalcStrCRC(name);
            a.tracks.assign(2, Track({at, 0, 0}, {at, 0, 0}));
            return a;
        };
        sets[0] = {};
        sets[0].id = 1;
        sets[0].bones.resize(2);
        sets[0].anims.assign(others, clip("another", 3));
        sets[0].anims.push_back(clip("sld1_head_basepose", x));
        SetAnimationSets(&sets);
    };
    const auto face = [] {
        ZeroWorld world;
        CAnimHead head;
        head.world = &world;
        head.set = GetAnimationSet(1);
        head.Update(0, false);
        head.PrepareDrawing();
        return head.pose.size() == 2 ? head.pose[1].pos.x : -1;
    };
    level(0, 1);
    CHECK(std::fabs(face() - 1) < 1e-3f);
    level(4, 2);
    CHECK(std::fabs(face() - 2) < 1e-3f);
    {
        MissionLevel mission;
        mission.sets = sets;
        SetAnimationSets(&mission.sets);
        CHECK(GetAnimationSet(1));
    }
    CHECK(!GetAnimationSet(1));  // (a level that goes takes its sets along)
}

static void testAlphaStep() {
    float a = HumanAlphaStep(0.0f, 1.0f, 0.02f);
    CHECK(a == 0.2f);
    int ticks = 1;
    while (a < 1.0f && ticks < 100) a = HumanAlphaStep(a, 1.0f, 0.02f), ++ticks;
    CHECK(a == 1.0f && ticks == 22);  // 0.2 + 20 x 0.04 rounds just below 1: the 22nd tick clamps
    a = HumanAlphaStep(1.0f, 0.2f, 0.02f);
    CHECK(Near(a, 0.96f));
    for (int k = 0; k < 100; ++k) a = HumanAlphaStep(a, 0.2f, 0.02f);
    CHECK(a == 0.2f);
    for (int k = 0; k < 100; ++k) a = HumanAlphaStep(a, 0.0f, 0.02f);
    CHECK(a == 0.0f);
    CHECK(HumanAlphaStep(0.5f, 0.5f, 0.02f) == 0.5f);
}

static bool LoadTrain1(MissionLevel* m) {
    const char* env = std::getenv("FSW_TEST_INSTALL");
    if (!env || !*env) return false;
    MMI::SetBOLTPath(env);
    ResetFSWFileSystem();
    static PakView pak;
    if (!pak.Load(ReadFSWFile("Train1.pak"))) return false;
    CSettings::Get()->levelCRC = CSettings::s_TrainingCRC;
    AddPakMemFiles(pak, m);
    return LoadMission(pak, "training1", false, m);
}

static int shotEffectsReplay(const char* path) {
    if (!std::getenv("FSW_TEST_INSTALL")) return 77;
    static MissionLevel mission;
    if (!LoadTrain1(&mission)) return 1;
    std::ifstream file(path);
    if (!file) return 1;

    enum class Stage { input, ray, effects };
    Stage next = Stage::input;
    CWeapon weapon;
    ZeroRandom& random = *CRandomManager::Get()->GetProjectileRand();
    scene::Vec3 aim;
    float variance = 0;
    uint32_t startSeed = 0, endSeed = 0;
    int shotTick = 0, compared = 0, props = 0;
    float worstStatic = 0, worstProp = 0;
    for (std::string line; std::getline(file, line);) {
        if (line.empty() || line.front() == '#') continue;
        std::istringstream row(line);
        std::string stage;
        int tick, bulletType;
        float shotVariance;
        uint32_t seed;
        scene::Vec3 from, end, target;
        if (!(row >> tick >> stage >> from.x >> from.y >> from.z >> end.x >> end.y >> end.z >> shotVariance >>
              bulletType >> std::hex >> seed >> std::dec >> target.x >> target.y >> target.z))
            return 1;
        if (stage == "input") {
            CHECK(next == Stage::input);
            aim = target;
            variance = shotVariance;
            weapon.bulletType = bulletType;
            startSeed = seed;
            shotTick = tick;
            next = Stage::ray;
        } else if (stage == "ray") {
            CHECK(next == Stage::ray && shotTick == tick);
            endSeed = seed;
            next = Stage::effects;
        } else if (next != Stage::input) {
            CHECK(stage == "fx" && next == Stage::effects && shotTick == tick && seed == endSeed);
            random.SetSeed(startSeed);
            const CWeapon::WorldRound round = weapon.UseWorldRound(from, aim, variance, false, false);
            CHECK(round.use == CWeapon::RoundUse::fired);
            const CWeapon::BulletTrace& trace = round.trace;
            CHECK(trace.hit && random.Seed() == endSeed);
            const scene::Vec3 error = trace.end - end;
            const float distance = std::sqrt(scene::Dot(error, error));
            CHECK(distance < (trace.body >= 0 ? 0.02f : 0.0001f));
            if (trace.body >= 0) {
                worstProp = std::max(worstProp, distance);
                ++props;
            } else {
                worstStatic = std::max(worstStatic, distance);
            }
            next = Stage::input;
            ++compared;
        }
    }
    CHECK(next == Stage::input && compared > 0 && props > 0);
    std::printf("shot effects casts: %d compared, %d prop hits, worst static %.9g m, worst prop %.9g m, %d failures\n",
                compared, props, double(worstStatic), double(worstProp), g_failures);
    return g_failures != 0;
}

static int dataTests() {
    static MissionLevel m;
    if (!std::getenv("FSW_TEST_INSTALL") || !*std::getenv("FSW_TEST_INSTALL")) {
        std::puts("soldier_tests --data: FSW_TEST_INSTALL not set, skipped");
        return 77;
    }
    CHECK(LoadTrain1(&m));
    const scene::AnimationSet* set = GetAnimationSet(CalcStrCRC("soldier"));
    CHECK(set != nullptr);
    if (!set) return g_failures;
    auto t = BuildSoldierTables(*set, true);
    // Lesson 4 ref259, CSoldier::CornerFire(2) from idle 0.
    for (int slot = 0; slot < 4; ++slot) {
        CSoldier actor;
        actor.tables = t.get();
        const int from = slot == 2 ? IDLE_STD : IDLE_KNL_SIGHT;
        actor.QueueAnim(HumanAnim::IDLE, from, 0, 0, t->transitions[from][from][0], {}, 0, 1, 1);
        CHECK(!actor.CornerFire(-1) && !actor.CornerFire(4));
        actor.bodyState = 4;
        CHECK(!actor.CornerFire(slot) && actor.queue.size() == 1);
        actor.bodyState = 0;
        CHECK(actor.CornerFire(slot));
        actor.SkipIdles();
        if (slot == 2) {
            CHECK(actor.queue.size() == 4);
            const auto& transition = actor.queue.front();
            CHECK(transition.mode == HumanAnim::TRANSITION && transition.idle == IDLE_KNL_SIGHT);
            CHECK(Near(transition.duration, 26.0f / 30) && transition.inBlend == 1 && transition.outBlend == 2);
            actor.RemoveAnim();
            actor.SkipIdles();
        }
        CHECK(actor.queue.size() == 2);
        if (actor.queue.size() != 2) continue;
        const auto& clip = actor.queue.front();
        CHECK(clip.mode == HumanAnim::CUSTOM && clip.anim.anim == t->cornerFire[slot].anim);
        CHECK(clip.inBlend == (slot == 2 ? 0 : 1) && clip.outBlend == 0);
        if (slot == 2) CHECK(Near(clip.duration, 34.0f / 30));
        CHECK(clip.idle == (slot < 2 ? IDLE_KNL_SIGHT : IDLE_STD_SIGHT));
        CHECK(actor.queue.back().mode == HumanAnim::IDLE && actor.queue.back().idle == clip.idle);
    }
    // MOUT 3 at tick 19901, actors 6 and 7. Both custom nodes
    // blend in and out and have a kneeling idle successor.
    for (const char* name : {"sld1_knl_rubNose", "sld1_knl_wipeShoulder"}) {
        CSoldier actor;
        actor.tables = t.get();
        actor.set = set;
        actor.idleReq = IDLE_KNL;
        actor.QueueAnim(HumanAnim::IDLE, IDLE_KNL, 0, 0, t->transitions[IDLE_KNL][IDLE_KNL][0], {}, 0, 1, 1);
        CHECK(!actor.QueueCustomAnim("absent_clip", IDLE_KNL, IDLE_KNL, true, true));
        CHECK(actor.queue.size() == 1);
        CHECK(actor.QueueCustomAnim(name, IDLE_KNL, IDLE_KNL, true, true));
        actor.SkipIdles();
        const auto& clip = actor.queue.front();
        CHECK(clip.mode == HumanAnim::CUSTOM && clip.idle == IDLE_KNL);
        CHECK(clip.anim.anim && clip.anim.anim->nameCrc == CalcStrCRC(name));
        CHECK(Near(clip.duration, 58.0f / 30) && clip.inBlend == 1 && clip.outBlend == 1);
        CHECK(actor.queue.back().mode == HumanAnim::IDLE && actor.queue.back().idle == IDLE_KNL);
    }
    int found = 0, missing = 0;
    auto count = [&](const AnimRef& r) { r ? ++found : 0; };
    for (auto& a : t->transitions)
        for (auto& b : a)
            for (auto& c : b) count(c);
    for (auto& a : t->start)
        for (auto& b : a)
            for (auto& c : b)
                for (auto& d : c) count(d);
    for (auto& a : t->stop)
        for (auto& b : a)
            for (auto& c : b)
                for (auto& d : c) count(d);
    for (auto& a : t->triggers)
        for (auto& b : a) count(b);
    (void)missing;
    std::printf("soldier_tests --data: %d table entries found, %d flagged names missing; bones gun %d clav %d "
                "shoulder %d elbow %d wrist %d IK %d; move distances wlk %g/%g run %g/%g\n",
                found, t->missingFlagged, t->iGun, t->iClav, t->iShoulder, t->iElbow, t->iWrist, t->iIK,
                double(t->moveDist[0][0]), double(t->moveDist[0][1]), double(t->moveDist[1][0]),
                double(t->moveDist[1][1]));
    CHECK(t->missingFlagged == 0);
    // the move distances of the mout1_start state (0x711ee0 [15][2])
    const float kMoveDist[15][2] = {{0.892049f, 0.832157f}, {1.471066f, 1.656117f}, {0, 0}, {0.758152f, 0.758151f},
                                    {1.031074f, 1.134176f}, {0.749999f, 0.749907f}, {0.53388f, 0.53388f},
                                    {0.749973f, 0.750065f}, {0.757774f, 0.757774f}, {0.749982f, 0.749895f},
                                    {0.536352f, 0.533322f}, {0.749981f, 0.749986f}, {1.107593f, 1.054471f},
                                    {1.110598f, 1.054471f}, {0.712843f, 0.802705f}};
    bool distOk = true;
    for (int i = 0; i < 15; ++i)
        for (int k = 0; k < 2; ++k) distOk = distOk && Near(t->moveDist[i][k], kMoveDist[i][k], 2e-6f);
    CHECK(distOk);
    CHECK(t->iGun > 0 && t->iClav > 0 && t->iShoulder > 0 && t->iElbow > 0 && t->iWrist > 0 && t->iIK > 0);
    CHECK(t->transitions[0][0][0].anim && t->transitions[0][0][0].anim->nameCrc == CalcStrCRC("sld1_std_idle0"));
    // the training level's entries
    CHECK(t->transitions[IDLE_STD_TAGGED][IDLE_STD_TAGGED][0].anim &&
          t->transitions[IDLE_STD_ATTN][IDLE_STD_ATTN][0].anim);
    // s_LODBones in the mout1_start state (0x7a7400): the 10 of the 18 names the set has
    std::vector<int> lod;
    for (size_t i = 0; i < t->lodBones.size(); ++i)
        if (t->lodBones[i]) lod.push_back(int(i));
    CHECK((lod == std::vector<int>{8, 9, 10, 12, 13, 20, 21, 23, 24, 25}));
    // every soldier of the level starts in the standing idle at time 0
    int soldiers = 0, ok = 0;
    for (const auto& o : m.sim.objects)
        if (const auto* s = dynamic_cast<const CSoldier*>(o.get())) {
            ++soldiers;
            ok += !s->queue.empty() && s->queue.front().mode == HumanAnim::IDLE &&
                  s->queue.front().anim == t->transitions[0][0][0] && s->queue.front().time == 0.0f;
        }
    CHECK(soldiers == 35 && ok == 35);
    // mout1_start (human table 0x711a90): CCFSoldierPhysics +0x120 and the weapon types in slots 0 / 1 (CWeapon
    // +0x168), each weapon a child of "sld1_ac_gun_joint" (0x98658a55); the 21 soldiers created after these: inactive,
    // an 0xe4e3865e in hand
    struct Expect {
        uint32_t name, active, w0, w1;
    };
    static const Expect kState[] = {
        {0xce993421, 1, 0xe4e3865e, 0},
        {0xfbd089e5, 1, 0xab99537c, 0},
        {0x142f36fb, 1, 0xab99537c, 0},
        {0x3c567b86, 1, 0xe4e3865e, 0},
        {0x96bc4f0c, 1, 0xe4e3865e, 0},
        {0x46bcfa11, 1, 0x8dea7aba, 0x34aa3671},
        {0x929f2b82, 1, 0xe4e3865e, 0},
        {0x78c576e8, 1, 0x8dea7aba, 0x34aa3671},
        {0x76be99c4, 1, 0xe4e3865e, 0},
        {0x41f47ce8, 1, 0xe4e3865e, 0},
        {0xfaaef2c8, 0, 0xe4e3865e, 0},
        {0xafac70c9, 1, 0xe4e3865e, 0},
        {0xa2ef5610, 1, 0xab99537c, 0},
        {0x18d00bf8, 1, 0x8dea7aba, 0},
    };
    int checked = 0, good = 0;
    for (const auto& o : m.sim.objects) {
        const auto* s = dynamic_cast<const CSoldier*>(o.get());
        if (!s) continue;
        const uint32_t name = m.world.NodeAt(s->node).nameCrc;
        Expect e{name, 0, 0xe4e3865eu, 0};
        for (const Expect& k : kState)
            if (k.name == name) e = k;
        ++checked;
        const CWeapon* w0 = s->weapons[0];
        const bool onJoint = w0 && w0->node >= 0 && m.world.NodeAt(w0->node).parent >= 0 &&
                             m.world.NodeAt(m.world.NodeAt(w0->node).parent).nameCrc == 0x98658a55u &&
                             CalcStrCRC("sld1_ac_gun_joint") == 0x98658a55u;
        const bool ok1 = s->physicsActive == (e.active != 0) && w0 && w0->typeCrc == e.w0 && onJoint &&
                         (s->weapons[1] ? s->weapons[1]->typeCrc : 0u) == e.w1 && !s->weapons[2];
        good += ok1;
        if (!ok1)
            std::printf("soldier_tests --data: soldier %08x active %d weapon %08x / %08x, expected %u %08x / %08x\n", name,
                        int(s->physicsActive), w0 ? w0->typeCrc : 0u, s->weapons[1] ? s->weapons[1]->typeCrc : 0u,
                        e.active, e.w0, e.w1);
    }
    std::printf("soldier_tests --data: %d of %d soldiers with mout1_start's active flag and weapons\n", good, checked);
    // PCSX2 MOUT 1 ammunition snapshot: -1 marks the two shared team inventories and the unarmed human.
    constexpr int referenceReserves[] = {
        -1, -1, -1, -1, -1, -1, -1, -1, 120, 0, 600, 240, 1440, 240, 120, 120, 120, 120,
        120, 120, -1, 120, 120, 600, 600, 600, 600, 600, 600, 600, 600, 600, 600, 1500000, 120, 120
    };
    const auto actors = CAIManager::Get()->AllSoldiers();
    CHECK(actors.size() == sizeof referenceReserves / sizeof *referenceReserves);
    std::set<const CInven*> owned;
    int verifiedReserves = 0;
    if (actors.size() == sizeof referenceReserves / sizeof *referenceReserves) {
        for (size_t i = 0; i < actors.size(); ++i) {
            const CAISoldier& actor = *actors[i];
            const CSoldier* s = actor.human;
            if (!s || !s->weapons[0]) continue;
            const CInven* reserve = s->GetInven();
            CHECK(reserve);
            const int team = UIGetTeamID(actor.team);
            const CWeapon& weapon = *s->weapons[0];
            if (team) {
                CHECK(reserve == CInvenManager::Get()->GetTeamInven(team));
                CHECK(referenceReserves[i] == -1);
            } else {
                CHECK(owned.insert(reserve).second);
                CHECK(weapon.ReserveAmmo() == referenceReserves[i]);
                verifiedReserves += weapon.ReserveAmmo() == referenceReserves[i];
                CWeapon empty = weapon;
                empty.clip = 0;
                empty.clipEmpty = true;
                CHECK(empty.OutOfAmmo() == (referenceReserves[i] == 0));
            }
        }
    }
    std::printf("soldier_tests --data: %d owned ammunition reserves match the MOUT 1 snapshot\n", verifiedReserves);
    // CAnimHead::Setup's skin swap: the surface names drawn in each soldier's tree (body, head, weapon)
    {
        const scene::Scene& sc = m.world.Scene();
        std::set<std::string> ours;
        int skinLeft = 0;
        for (const auto& o : m.sim.objects) {
            const auto* s = dynamic_cast<const CSoldier*>(o.get());
            if (!s) continue;
            std::set<uint32_t> names;
            std::vector<int> stack{s->node};
            while (!stack.empty()) {
                const int n = stack.back();
                stack.pop_back();
                const scene::Node& nd = sc.nodes[size_t(n)];
                if (nd.mesh >= 0)
                    for (const scene::Primitive& p : sc.meshes[size_t(nd.mesh)].prims) {
                        if (p.material < 0) continue;
                        const scene::SceneMaterial& sm = sc.materials[size_t(p.material)];
                        for (int i = 0; i < sm.surfaceCount; ++i)
                            if (sm.surfaces[i] >= 0) names.insert(sc.surfaceNames[size_t(sm.surfaces[i])]);
                    }
                for (int c = nd.child; c >= 0; c = sc.nodes[size_t(c)].sibling) stack.push_back(c);
            }
            char line[256];
            int len = std::snprintf(line, sizeof line, "%08x", m.world.NodeAt(s->node).nameCrc);
            for (uint32_t n : names) len += std::snprintf(line + len, sizeof line - size_t(len), " %08x", n);
            if (std::getenv("SOLDIER_DUMP_SURFACES")) std::printf("%s\n", line);
            ours.insert(line);
            skinLeft += names.count(CalcStrCRC("skin")) != 0;
        }
        // mout1_start: each soldier's ZeroObject tree, the name IDs (+4) of the surfaces of its meshes' materials
        static const char* const kState[] = {
            "ce993421 2c234894 51335ae7 cc8b734f e0ba4b3b",
            "fbd089e5 2c234894 38b93b80 70f28bcd d5f3f6ff",
            "142f36fb 2c234894 38b93b80 70f28bcd a145e996",
            "3c567b86 2c234894 51335ae7 bb84776c",
            "96bc4f0c 2c234894 33fb15e7 51335ae7 cc8b734f",
            "46bcfa11 2c234894 51335ae7 e37e610e e70c2c74",
            "929f2b82 2c234894 51335ae7 b97e8e4c",
            "78c576e8 2c234894 51335ae7 d975a08d e37e610e",
            "76be99c4 2c234894 51335ae7 cc8b734f d1a7bef0",
            "41f47ce8 2c234894 51335ae7 a0378a9c e95323eb",
            "faaef2c8 2c234894 51335ae7 a0378a9c",
            "afac70c9 2c234894 51335ae7 ad74ac45 cc8b734f",
            "a2ef5610 2c234894 38b93b80 70f28bcd a0378a9c",
            "18d00bf8 2c234894 51335ae7 a0378a9c e37e610e",
            "af7fd76b 2c234894 51335ae7 a0378a9c",
            "abbecadc 2c234894 51335ae7 ad74ac45",
            "a6fdec05 2c234894 51335ae7 a0378a9c",
            "a23cf1b2 2c234894 51335ae7 ad74ac45",
            "bc7ba1b7 2c234894 51335ae7 a0378a9c",
            "b8babc00 2c234894 51335ae7 ad74ac45",
            "96e36a98 2c234894 51335ae7 a0378a9c",
            "9222772f 2c234894 51335ae7 ad74ac45",
            "471ad2ab 2c234894 51335ae7 a0378a9c",
            "43dbcf1c 2c234894 51335ae7 ad74ac45",
            "4e98e9c5 2c234894 51335ae7 a0378a9c",
            "4a59f472 2c234894 51335ae7 ad74ac45",
            "e028bf7a 2c234894 51335ae7 a0378a9c",
            "e4e9a2cd 2c234894 51335ae7 ad74ac45",
            "e9aa8414 2c234894 51335ae7 a0378a9c",
            "ed6b99a3 2c234894 51335ae7 ad74ac45",
            "f32cc9a6 2c234894 51335ae7 a0378a9c",
            "f7edd411 2c234894 51335ae7 ad74ac45 e95323eb",
            "b5f99ad9 2c234894 51335ae7 ad74ac45",
            "b138876e 2c234894 51335ae7 a0378a9c",
            "89773ad3 2c234894 51335ae7 ad74ac45",
        };
        int same = 0;
        for (const char* l : kState) same += ours.count(l) != 0;
        std::printf("soldier_tests --data: %d of 35 soldiers draw mout1_start's surfaces, %d with a \"skin\" surface left\n",
                    same, skinLeft);
        CHECK(same == 35 && skinLeft == 0);
    }
    // ---- the movement: soldier 0 (mout1_start's spot) along the route of the PCSX2 run trace, walking (no collision
    // here: nothing holds it back), then a short move and a path too short to take
    {
        CSoldier* s = nullptr;
        for (auto& o : m.sim.objects)
            if ((s = dynamic_cast<CSoldier*>(o.get()))) break;
        CHECK(s != nullptr);
        if (s) {
            const scene::Vec3 start = s->curPos;
            std::vector<DevOrder> o;
            CHECK(ParseDevOrders("0:0:0:2:-1,0:-83.63,-0.15,84/-86,-0.15,81.5/-88.5,-0.15,81.5", &o));
            CHECK(ApplyDevOrders(m.sim, o, 0) == 1);
            CHECK(s->moving && s->moveKind == 0 && s->path.size() == 3 && s->curWaypoint == 0 && s->moveReq == MOVE_WLK);
            CHECK(Near(s->path[2].dist, 0.0f) && Near(s->path[1].dist, 2.5f, 1e-4f));
            int ticks = 0, started = -1, stopped = -1;
            while (ticks < 2000 && (s->moving || !s->IsIdle())) {
                s->Tick(0.02f);
                ++ticks;
                if (started < 0 && s->queue.front().mode == HumanAnim::MOVE) started = ticks;
                if (stopped < 0 && s->queue.front().mode == HumanAnim::STOP) stopped = ticks;
            }
            const float ex = s->curPos.x + 88.5f, ez = s->curPos.z - 81.5f;
            std::printf("soldier_tests --data: walk from %.2f %.2f: moving from tick %d, the stop from %d, idle at %d, "
                        "%.3f m from the end, idle %d, heading %.3f\n",
                        double(start.x), double(start.z), started, stopped, ticks, double(std::sqrt(ex * ex + ez * ez)),
                        s->queue.front().idle, double(s->curAngle));
            CHECK(started > 0 && stopped > started && ticks < 2000);
            CHECK(std::sqrt(ex * ex + ez * ez) < 0.1f);
            CHECK(s->path.empty() && s->curWaypoint < 0 && !s->stopping && s->queue.front().idle == IDLE_KNL);
            CHECK(std::fabs(SubtractAngles(s->curAngle, -1.5707964f)) < 0.05f);
            // a short move (< 2 m): adjust steps
            const scene::Vec3 p = s->curPos;
            o.clear();
            char spec[160];
            std::snprintf(spec, sizeof spec, "0:0:0:0:0,1:%g,%g,%g", double(p.x), double(p.y), double(p.z + 1.2f));
            CHECK(ParseDevOrders(spec, &o));
            CHECK(ApplyDevOrders(m.sim, o, 0) == 1);
            CHECK(s->moveKind == 1);
            bool adjusted = false;
            for (int k = 0; k < 1000 && (s->moving || !s->IsIdle()); ++k) {
                s->Tick(0.02f);
                adjusted = adjusted || s->queue.front().mode == HumanAnim::ADJUST;
            }
            const float dz = s->curPos.z - (p.z + 1.2f);
            std::printf("soldier_tests --data: short move: adjust %d, %.3f m off\n", int(adjusted), double(std::fabs(dz)));
            CHECK(adjusted && std::fabs(dz) < 0.1f && s->path.empty());
            // shorter than 0.05: only the idle and the heading are asked for
            std::vector<scene::Vec3> tiny{{s->curPos.x + 0.01f, s->curPos.y, s->curPos.z}};
            CHECK(!s->SetPath(tiny, MOVE_RUN, IDLE_STD, {1, 0, 0}, false));
            CHECK(s->path.empty() && s->idleReq == IDLE_STD && s->hasRequestedDir);

            // An early scripted run while carrying must still take the carry path.
            CSoldier patient;
            s->carried = &patient;
            o.clear();
            CHECK(ParseDevOrders("0:0:1:2:1,0:-80,0,104", &o));
            CHECK(ApplyDevOrders(m.sim, o, 0) == 1);
            CHECK(s->moveReq == MOVE_CARRY && s->stopIdleReq == IDLE_KNL_CARRY);
            s->carried = nullptr;
        }
    }
    CHECK(checked == 35 && good == 35);
    // PAL alley13 and delta13, from the script activation to the last clip.
    const auto crossing = [&](const char* clip, float stride, scene::Vec3 from, scene::Vec3 to,
                              float heading, int expected, float step, float x, float z) {
        auto& sm = *script::CScriptManager::Get();
        auto* ai = CAIManager::Get();
        sm.Reset();
        ai->Reset();
        CSoldier body;
        body.set = set;
        body.Init();
        body.curPos = from;
        body.aiSoldier = ai->NewSoldier(1, &body, 0, 1);
        body.physicsActive = true;
        LevelActorMove run;
        run.unit = 1;
        run.name = 2;
        run.locator = 3;
        run.coverFireClip = clip;
        run.coverFireStride = stride;
        sm.AddActorMove(run);
        scene::Mat4 goal{};
        goal.m[3][0] = to.x;
        goal.m[3][1] = to.y;
        goal.m[3][2] = to.z;
        sm.AddSpawnLocator(goal, 3);
        struct Host final : script::CScript {
            const char* Name() const override { return "Host"; }
        } host;
        CHECK(host.StartActorBehavior(body.aiSoldier, run.name));
        sm.Update(.02f);
        sm.Update(.02f);
        CHECK(ai->Actions().size() == 1 && body.coverFire);
        CHECK(std::fabs(body.curAngle - heading) < .002f);
        int clips = 0;
        for (const auto& node : body.queue)
            if (node.mode == HumanAnim::CUSTOM && node.anim.anim &&
                node.anim.anim->nameCrc == CalcStrCRC(run.coverFireClip.c_str())) ++clips;
        CHECK(clips == expected);
        body.Tick(step);
        CHECK(body.IsSighted() && std::fabs(body.curPos.x - x) < .002f && std::fabs(body.curPos.z - z) < .002f);
        // A bare animation queue has no level collision. Check entry
        // into the same locator and the no-successor deactivation.
        for (int tick = 0; tick < 560; ++tick) {
            body.Tick(.02f);
            sm.Update(.02f);
        }
        const auto delta = body.curPos - to;
        std::printf("%s: %d clips, heading %.4f, end %.4f %.4f\n", clip, clips, body.curAngle, body.curPos.x, body.curPos.z);
        CHECK(delta.x * delta.x + delta.z * delta.z < 1);
        CHECK(!body.physicsActive);
        sm.Reset();
        ai->Reset();
    };
    crossing("sld_runCoverFire_fast_E", 3.12725f, {-12.396f, -.014f, -113.118f}, {-21.5f, .12f, -142.82f},
             -2.843f, 10, .030f, -12.439f, -113.258f);
    crossing("sld_runCoverFire_slow_W", 1.55395f, {14.512f, .095f, -4.649f}, {11.987f, .095f, -15.611f},
             -2.915f, 8, .041f, 14.480f, -4.788f);
    return g_failures;
}

// ---- the replay
namespace {
struct Rec {
    int index = 0;
    std::map<std::string, float> f;
    std::vector<HumanAnim> nodes;
    bool truncated = false;
    std::vector<scene::BonePose> pose, old;
    uint32_t weapon = 0, customIdle = 0, shoot = 0, hit = 0;
    std::vector<CHuman::Waypoint> path;
    int curWaypoint = -1;
};
struct Tick {
    int n = 0;
    float dt = 0;
    ZeroCamera cam;
    std::map<int, Rec> soldiers;
};
const char* const kFields[] = {
    "curAngle", "curPos.x", "curPos.y", "curPos.z", "lastPos.x", "lastPos.y", "lastPos.z", "lodPos.x", "lodPos.y",
    "lodPos.z", "tweakSpeed", "idleReq", "requestedDir", "hasRequestedDir", "moveReq", "stopIdleReq", "stopping",
    "lastSpeed", "timeScale", "customIdle", "bodyState", "hTweak", "vTweak", "hSpeed", "vSpeed", "bHead",
    "bTargetHead", "targetDir.x", "targetDir.y", "targetDir.z", "bClearTweaks", "bTurnTweak", "transitionBlend",
    "moveBlend", "shootAnim", "shootTime", "hitAnim", "hitTime", "pathCount", "curWaypoint", "carriedBody",
    "moveDir", "slope", "slopeY0", "slopeY1", "lastSeg.x", "lastSeg.y", "lastSeg.z", "moveKind", "moving"};
const scene::Animation* ByCrc(const scene::AnimationSet& s, uint32_t crc) {
    if (!crc) return nullptr;
    const int i = s.Find(crc);
    return i >= 0 ? &s.anims[size_t(i)] : nullptr;
}
}  // namespace

static int replayTest(const char* path) {
    static MissionLevel m;
    if (!std::getenv("FSW_TEST_INSTALL") || !*std::getenv("FSW_TEST_INSTALL")) {
        std::puts("soldier_tests --replay: FSW_TEST_INSTALL not set, skipped");
        return 77;
    }
    CHECK(LoadTrain1(&m));
    const scene::AnimationSet* set = GetAnimationSet(CalcStrCRC("soldier"));
    CHECK(set != nullptr);
    if (!set) return g_failures;
    // the humans in creation order: the PS2 table 0x711a90's index
    std::vector<CHuman*> humans;
    for (auto& o : m.sim.objects)
        if (auto* h = dynamic_cast<CHuman*>(o.get())) humans.push_back(h);
    std::vector<Tick> ticks;
    int weaponMismatch = 0, activeMismatch = 0;
    {
        FILE* fp = std::fopen(path, "r");
        CHECK(fp != nullptr);
        if (!fp) return g_failures;
        std::string line;
        char buf[1 << 16];
        while (std::fgets(buf, sizeof buf, fp)) {
            line = buf;
            while (!line.empty() && line.back() != '\n' && std::fgets(buf, sizeof buf, fp)) line += buf;
            std::istringstream in(line);
            std::string tag;
            in >> tag;
            if (tag == "T") {
                Tick t;
                scene::Vec3 c;
                in >> t.n >> t.dt >> c.x >> c.y >> c.z >> t.cam.zoom;
                t.cam.local.m[3][0] = c.x, t.cam.local.m[3][1] = c.y, t.cam.local.m[3][2] = c.z;
                ticks.push_back(t);
            } else if (tag == "S" && !ticks.empty()) {
                Rec r;
                in >> r.index;
                for (const char* k : kFields) {
                    std::string v;
                    in >> v;
                    if (!std::strcmp(k, "customIdle") || !std::strcmp(k, "shootAnim") || !std::strcmp(k, "hitAnim")) {
                        const uint32_t crc = uint32_t(std::strtoul(v.c_str(), nullptr, 16));
                        (k[0] == 'c' ? r.customIdle : k[0] == 's' ? r.shoot : r.hit) = crc;
                    } else {
                        r.f[k] = std::strtof(v.c_str(), nullptr);
                    }
                }
                std::string w;
                int nb = 0, nn = 0, tr = 0;
                in >> w >> nb >> nn >> tr;
                r.weapon = uint32_t(std::strtoul(w.c_str(), nullptr, 16));
                r.truncated = tr != 0;
                for (int k = 0; k < nn; ++k) {
                    HumanAnim a;
                    std::string an, an2;
                    in >> a.mode >> a.idle >> a.time >> an >> an2 >> a.blend >> a.duration >> a.inBlend >> a.outBlend >>
                        a.turnScale >> a.moveScale >> a.lf >> a.startAngle >> a.moveAngle >> a.transLeft.x >>
                        a.transLeft.y >> a.transLeft.z >> a.turnLeft >> a.trigger;
                    a.anim.anim = ByCrc(*set, uint32_t(std::strtoul(an.c_str(), nullptr, 16)));
                    a.anim2.anim = ByCrc(*set, uint32_t(std::strtoul(an2.c_str(), nullptr, 16)));
                    r.nodes.push_back(a);
                }
                for (auto* p : {&r.pose, &r.old}) {
                    p->resize(size_t(nb));
                    for (auto& b : *p) in >> b.pos.x >> b.pos.y >> b.pos.z >> b.rot.x >> b.rot.y >> b.rot.z >> b.rot.w;
                }
                int nw = 0;
                in >> nw >> r.curWaypoint;
                r.path.resize(size_t(std::max(nw, 0)));
                for (auto& w : r.path) in >> w.pos.x >> w.pos.y >> w.pos.z >> w.dir.x >> w.dir.y >> w.dir.z >> w.dist;
                if (!in.fail()) ticks.back().soldiers[r.index] = std::move(r);
            }
        }
        std::fclose(fp);
    }
    CHECK(ticks.size() > 1);
    // load / step / compare
    auto load = [&](CSoldier* s, const Rec& r) {
        auto F = [&](const char* k) { return r.f.at(k); };
        s->curAngle = F("curAngle");
        s->curPos = {F("curPos.x"), F("curPos.y"), F("curPos.z")};
        s->lastPos = {F("lastPos.x"), F("lastPos.y"), F("lastPos.z")};
        s->lodPos = {F("lodPos.x"), F("lodPos.y"), F("lodPos.z")};
        s->tweakSpeed = F("tweakSpeed");
        s->idleReq = int(F("idleReq"));
        s->requestedDir = F("requestedDir");
        s->hasRequestedDir = F("hasRequestedDir") != 0;
        s->moveReq = int(F("moveReq"));
        s->stopIdleReq = int(F("stopIdleReq"));
        s->stopping = F("stopping") != 0;
        s->lastSpeed = F("lastSpeed");
        s->timeScale = F("timeScale");
        s->customIdle = ByCrc(*set, r.customIdle);
        s->bodyState = int(F("bodyState"));
        s->hTweak = F("hTweak"), s->vTweak = F("vTweak"), s->hSpeed = F("hSpeed"), s->vSpeed = F("vSpeed");
        s->bHead = F("bHead") != 0, s->bTargetHead = F("bTargetHead") != 0;
        s->targetDir = {F("targetDir.x"), F("targetDir.y"), F("targetDir.z")};
        s->bClearTweaks = F("bClearTweaks") != 0, s->bTurnTweak = F("bTurnTweak") != 0;
        s->transitionBlend = F("transitionBlend"), s->moveBlend = F("moveBlend");
        s->shootAnim = ByCrc(*set, r.shoot), s->shootTime = F("shootTime");
        s->hitAnim = ByCrc(*set, r.hit), s->hitTime = F("hitTime");
        s->path = r.path;
        s->curWaypoint = r.curWaypoint;
        s->moveDir = F("moveDir");
        s->slope = int(F("slope"));
        s->slopeY0 = F("slopeY0"), s->slopeY1 = F("slopeY1");
        s->lastSeg = {F("lastSeg.x"), F("lastSeg.y"), F("lastSeg.z")};
        s->moveKind = int(F("moveKind"));
        s->moving = F("moving") != 0;
        // the weapon in hand comes from the level (SetupWeapon of the record's +0x60): it must be PCSX2's
        if ((s->weapons[0] ? s->weapons[0]->typeCrc : 0u) != r.weapon) ++weaponMismatch;
        s->queue.assign(r.nodes.begin(), r.nodes.end());
        s->pose = r.pose;
        s->oldPose = r.old;
    };
    std::set<std::pair<int, int>> tornRecs;  // (tick, soldier) records found torn
    int orders = 0, moverSteps = 0, moverExact = 0, posBad = 0, atanEdge = 0;
    float worstCurPos = 0;
    int steps = 0, exact = 0, inactive = 0, torn = 0, resets = 0, skippedAi = 0, skippedOther = 0, queueOk = 0;
    float worstPos = 0, worstRot = 0, worstAngle = 0, worstTweak = 0;
    std::string worstWhere;
    std::map<int, int> perSoldierBad;
    for (size_t k = 0; k + 1 < ticks.size(); ++k) {
        const Tick& a = ticks[k];
        const Tick& b = ticks[k + 1];
        if (b.n != a.n + 1) continue;
        SetVideoCamera(&b.cam);
        for (const auto& [idx, ra] : a.soldiers) {
            auto itb = b.soldiers.find(idx);
            if (itb == b.soldiers.end() || size_t(idx) >= humans.size()) continue;
            const Rec& rb = itb->second;
            auto* s = dynamic_cast<CSoldier*>(humans[size_t(idx)]);
            // (a current waypoint with the list not recorded: a trace from before the waypoints were)
            if (!s || ra.truncated || ra.f.at("carriedBody") != 0 || (ra.f.at("curWaypoint") != 0 && ra.path.empty())) {
                ++skippedOther;
                continue;
            }
            // soldiers the record leaves inactive (CSoldier::DeActivate: CCFSoldierPhysics +0x120 clear, no step)
            // stay as they are in PCSX2 (a moving one is a mismatch); soldiers that stop later were deactivated by
            // the lesson's script (soldiers 11..13 from frame ~175: not ported), they are skipped like the others
            const bool still = !ra.nodes.empty() && !rb.nodes.empty() && ra.nodes[0].time == rb.nodes[0].time &&
                               ra.nodes[0].anim == rb.nodes[0].anim && ra.pose.size() > 1 && rb.pose.size() > 1 &&
                               ra.pose[1].pos.y == rb.pose[1].pos.y && ra.pose[1].rot.w == rb.pose[1].rot.w;
            if (!still && !s->physicsActive) {
                ++activeMismatch;
                if (std::getenv("SOLDIER_REPLAY_VERBOSE"))
                    std::printf("  tick %d soldier %d: %s in PCSX2, physics flag %d\n", b.n, idx, still ? "still" : "moving",
                                int(s->physicsActive));
            }
            if (still) {
                ++inactive;
                continue;
            }
            // the recorder's read of a tick can straddle the game's frame (the record then holds the state one
            // frame earlier or later than its number): the head node shows it where it goes on (looping) or starts
            {
                const float adv = b.dt * rb.f.at("timeScale");
                bool bad = false;
                if (!ra.nodes.empty() && !rb.nodes.empty()) {
                    const HumanAnim& x = ra.nodes[0];
                    const HumanAnim& y = rb.nodes[0];
                    if (x.anim == y.anim && x.mode == y.mode && x.idle == y.idle && x.anim2 == y.anim2) {
                        float e = x.time + adv;
                        if (e >= x.duration && (x.mode == HumanAnim::IDLE || x.mode == HumanAnim::CUSTOM_IDLE))
                            e -= x.duration;
                        bad = std::fabs(y.time - e) > 1e-4f && y.time != 0.0f;
                    } else if (ra.nodes.size() > 1 && y.anim == ra.nodes[1].anim && y.mode == ra.nodes[1].mode) {
                        // the next node took over: it has what the head had left over
                        const float e = x.time + adv - x.duration;
                        bad = e < -1e-4f || (std::fabs(y.time - e) > 1e-4f && y.time != 0.0f);
                    } else {
                        bad = y.time > adv + 1e-4f;  // a node that began in this frame
                    }
                }
                // a torn record is not a state to start from either (its arrays can be a frame off its nodes)
                if (bad || tornRecs.count({a.n, idx})) {
                    if (bad) tornRecs.insert({b.n, idx});
                    ++torn;
                    continue;
                }
                // CSoldier::ResetIdle (ClearQueue, the idle again from 0) by the AI or a script after the
                // soldier's update of the frame: the head is that idle at time 0 exactly
                if (!rb.nodes.empty() && rb.nodes[0].mode == HumanAnim::IDLE && rb.nodes[0].time == 0.0f &&
                    rb.nodes.size() == 1 && !ra.nodes.empty() && ra.nodes[0].time + adv < ra.nodes[0].duration) {
                    ++resets;
                    continue;
                }
            }
            load(s, ra);
            // the AI's inputs of the next tick (it runs before the objects): the requests and the tweak target. A
            // soldier on a path sets them itself (UpdateMove: the requests, the heading, the tweak towards the
            // waypoint): those are not taken from the record
            const bool mover = !ra.path.empty() || !rb.path.empty();
            // a new tweak target (UpdateMove sets one only while the tweak is cleared); when PCSX2's tweak did not
            // move at all the AI set it after the soldier's update (it takes effect in the next tick)
            const bool tweakStill = rb.f.at("hTweak") == ra.f.at("hTweak") && rb.f.at("vTweak") == ra.f.at("vTweak") &&
                                    rb.f.at("hSpeed") == ra.f.at("hSpeed") && rb.f.at("vSpeed") == ra.f.at("vSpeed");
            const bool aiTweak = (!mover || ra.f.at("bClearTweaks") == 0) && !tweakStill &&
                                 (rb.f.at("targetDir.x") != ra.f.at("targetDir.x") ||
                                  rb.f.at("targetDir.y") != ra.f.at("targetDir.y") ||
                                  rb.f.at("targetDir.z") != ra.f.at("targetDir.z"));
            // a new heading (UpdateMove's is the path's stop heading)
            const bool aiTurn = rb.f.at("requestedDir") != ra.f.at("requestedDir") &&
                                (!mover || rb.f.at("requestedDir") != rb.f.at("moveDir"));
            if (!mover) {
                s->idleReq = int(rb.f.at("idleReq"));
                s->moveReq = int(rb.f.at("moveReq"));
            }
            s->tweakSpeed = rb.f.at("tweakSpeed");
            s->transitionBlend = rb.f.at("transitionBlend");
            s->timeScale = rb.f.at("timeScale");
            s->customIdle = ByCrc(*set, rb.customIdle);
            if (aiTweak) {
                s->targetDir = {rb.f.at("targetDir.x"), rb.f.at("targetDir.y"), rb.f.at("targetDir.z")};
                s->bTargetHead = rb.f.at("bTargetHead") != 0;
                s->bClearTweaks = false;
                s->bTurnTweak = false;
            }
            if (aiTurn) {
                s->requestedDir = rb.f.at("requestedDir");
                s->hasRequestedDir = true;
            }
            // a tweak cleared by the AI (ClearTweakDirection) shows as bClearTweaks set without a Tick reason
            if (rb.f.at("bClearTweaks") != 0 && ra.f.at("bClearTweaks") == 0 && !ra.f.at("bTurnTweak")) {
                s->bClearTweaks = true;
            }
            if (!mover && rb.f.at("bTargetHead") != ra.f.at("bTargetHead") && !aiTweak)
                s->bTargetHead = rb.f.at("bTargetHead") != 0;
            // a new path from the AI (SetPath before the soldier's update): the same call with the recorded points,
            // posture, stop idle and heading
            bool ordered = false;
            if (!rb.path.empty() && (ra.path.size() != rb.path.size() ||
                                     !std::equal(ra.path.begin(), ra.path.end(), rb.path.begin(),
                                                 [](const CHuman::Waypoint& x, const CHuman::Waypoint& y) {
                                                     return x.pos.x == y.pos.x && x.pos.y == y.pos.y &&
                                                            x.pos.z == y.pos.z;
                                                 }))) {
                std::vector<scene::Vec3> pts;
                for (const auto& w : rb.path) pts.push_back(w.pos);
                const float a = rb.f.at("moveDir");
                // the order's stop idle: what SetPath stored, unless the update moved it on into idleReq already
                const int idle = int(rb.f.at("stopIdleReq")) != IDLE_NONE ? int(rb.f.at("stopIdleReq"))
                                                                         : int(rb.f.at("idleReq"));
                s->idleReq = int(ra.f.at("idleReq"));
                s->moveReq = int(ra.f.at("moveReq"));
                s->SetPath(pts, int(rb.f.at("moveReq")), idle, scene::Vec3{std::sin(a), 0.0f, std::cos(a)},
                           int(rb.f.at("moveKind")) == 2);
                CHECK(s->moveDir == a);  // (the heading given back: its MMI::Trig_Atan2 is the recorded one)
                ordered = true;
                ++orders;
            }
            s->Tick(b.dt);
            ++steps;
            moverSteps += !rb.path.empty() || !ra.path.empty();
            // compare
            float dp = 0, dr = 0;
            int worstBone = -1;
            for (size_t i = 1; i < rb.pose.size() && i < s->pose.size(); ++i) {
                const auto& o = s->pose[i];
                const auto& t = rb.pose[i];
                const float p = std::max({std::fabs(o.pos.x - t.pos.x), std::fabs(o.pos.y - t.pos.y),
                                          std::fabs(o.pos.z - t.pos.z)});
                const float q = std::max({std::fabs(o.rot.x - t.rot.x), std::fabs(o.rot.y - t.rot.y),
                                          std::fabs(o.rot.z - t.rot.z), std::fabs(o.rot.w - t.rot.w)});
                if (p > dp || q > dr) worstBone = int(i);
                dp = std::max(dp, p);
                dr = std::max(dr, q);
            }
            float da = std::fabs(SubtractAngles(s->curAngle, rb.f.at("curAngle")));
            // MMI::Trig_Atan2's approximation jumps by 0.0083 where |y| = |x| (it changes branch there): a soldier
            // walking straight at its waypoint on a diagonal sits on that edge, and which branch the PS2 takes
            // depends on its FPU's rounding (towards zero) of the position's last bit
            if (da >= 1e-4f && mover && rb.curWaypoint >= 0 && size_t(rb.curWaypoint) < rb.path.size()) {
                const auto& w = rb.path[size_t(rb.curWaypoint)];
                const float ex = std::fabs(w.pos.x - rb.f.at("curPos.x")), ez = std::fabs(w.pos.z - rb.f.at("curPos.z"));
                if (std::fabs(ex - ez) <= 4e-6f * std::max(ex, ez) && std::fabs(da - 0.0083f) < 2e-4f) {
                    ++atanEdge;
                    da = 0;
                }
            }
            const float dt = std::max(std::fabs(s->hTweak - rb.f.at("hTweak")), std::fabs(s->vTweak - rb.f.at("vTweak")));
            bool qok = s->queue.size() == rb.nodes.size() || rb.truncated;
            if (qok) {
                auto it = s->queue.begin();
                for (size_t q = 0; q < rb.nodes.size() && it != s->queue.end(); ++q, ++it)
                    qok = qok && it->mode == rb.nodes[q].mode && it->idle == rb.nodes[q].idle &&
                          it->anim == rb.nodes[q].anim && it->anim2 == rb.nodes[q].anim2 &&
                          std::fabs(it->time - rb.nodes[q].time) < 1e-4f;
            }
            queueOk += qok;
            // the position (ApplyAnimation's root motion); the soldier physics' collision response after the update
            // (CCFSoldierPhysics: not ported) shows as a difference where PCSX2's soldier is held back
            const float dpos = std::max({std::fabs(s->curPos.x - rb.f.at("curPos.x")),
                                         std::fabs(s->curPos.z - rb.f.at("curPos.z"))});
            worstCurPos = std::max(worstCurPos, dpos);
            posBad += dpos >= 1e-4f;
            // rotations 6e-4: the PS2 FPU truncates (no round-to-nearest), and near-identity keys can take the other
            // branch of Interpolate (slerp vs lerp), seen as 2.7e-4 on sld1_lf_wrist_IK in a transition and 5.3e-4 on
            // the same bone in an adjust step
            const bool good = qok && dp < 1e-4f && dr < 6e-4f && da < 1e-4f && dt < 1e-4f;
            exact += good;
            if (mover) moverExact += good;
            if (!good) {
                ++perSoldierBad[idx];
                if (std::getenv("SOLDIER_REPLAY_VERBOSE") && worstBone > 0) {
                    const auto& o = s->pose[size_t(worstBone)];
                    const auto& t = rb.pose[size_t(worstBone)];
                    std::printf("    bone %d %08x ours %g %g %g / %g %g %g %g, PCSX2 %g %g %g / %g %g %g %g\n", worstBone,
                                set->bones[size_t(worstBone)].nameCrc, double(o.pos.x), double(o.pos.y),
                                double(o.pos.z), double(o.rot.x), double(o.rot.y), double(o.rot.z), double(o.rot.w),
                                double(t.pos.x), double(t.pos.y), double(t.pos.z), double(t.rot.x), double(t.rot.y),
                                double(t.rot.z), double(t.rot.w));
                }
                if (std::getenv("SOLDIER_REPLAY_VERBOSE") && !qok) {
                    auto dump = [&](const char* who, const HumanAnim& q) {
                        std::printf("    %s mode %d idle %d anim %08x anim2 %08x t %g blend %g dur %g in %g out %g\n", who,
                                    q.mode, q.idle, q.anim.anim ? q.anim.anim->nameCrc : 0,
                                    q.anim2.anim ? q.anim2.anim->nameCrc : 0, double(q.time), double(q.blend),
                                    double(q.duration), double(q.inBlend), double(q.outBlend));
                    };
                    for (const HumanAnim& q : ra.nodes) dump("before", q);
                    for (const HumanAnim& q : s->queue) dump("ours  ", q);
                    for (const HumanAnim& q : rb.nodes) dump("PCSX2 ", q);
                }
                if (std::getenv("SOLDIER_REPLAY_VERBOSE"))
                    std::printf("  tick %d soldier %d: pos %g rot %g (bone %d) angle %g tweak %g queue %s%s%s%s\n", b.n,
                                idx, double(dp), double(dr), worstBone, double(da), double(dt), qok ? "ok" : "differs",
                                aiTweak ? " (AI tweak)" : "", aiTurn ? " (AI turn)" : "", ordered ? " (SetPath)" : "");
            }
            if (dp > worstPos || dr > worstRot) {
                char wbuf[128];
                std::snprintf(wbuf, sizeof wbuf, "tick %d soldier %d bone %d", b.n, idx, worstBone);
                worstWhere = wbuf;
            }
            worstPos = std::max(worstPos, dp);
            worstRot = std::max(worstRot, dr);
            worstAngle = std::max(worstAngle, da);
            worstTweak = std::max(worstTweak, dt);
        }
    }
    SetVideoCamera(nullptr);
    (void)skippedAi;
    std::printf("soldier_tests --replay: %zu ticks, %d soldier steps, %d within tolerance (queue, positions / heading / tweak 1e-4, "
                "rotations 6e-4), queue equal in %d, %d skipped (moving / carrying / queue longer than the trace), %d "
                "inactive, %d with a torn read, %d reset by the AI after the update; worst: position %g, rotation %g (%s), heading %g, tweak %g\n",
                ticks.size(), steps, exact, queueOk, skippedOther, inactive, torn, resets, double(worstPos), double(worstRot),
                worstWhere.c_str(), double(worstAngle), double(worstTweak));
    for (const auto& [i, c] : perSoldierBad) std::printf("  soldier %d: %d steps off\n", i, c);
    std::printf("soldier_tests --replay: %d steps on a path (%d orders given through SetPath), %d within tolerance (%d on "
                "Trig_Atan2's diagonal edge); positions off in %d steps (worst %g)\n",
                moverSteps, orders, moverExact, atanEdge, posBad, double(worstCurPos));
    std::printf("soldier_tests --replay: %d soldier records whose weapon in hand differs from the level's\n", weaponMismatch);
    CHECK(weaponMismatch == 0);
    std::printf("soldier_tests --replay: %d steps where PCSX2's soldier moves although the record deactivates it\n",
                activeMismatch);
    CHECK(activeMismatch == 0);
    CHECK(steps > 0);
    const char* req = std::getenv("SOLDIER_REPLAY_ALL");
    if (!req) CHECK(exact == steps);
    // the root motion of the soldiers on a path lands where PCSX2's does (unless the physics held one back: the
    // collision response is not ported; SOLDIER_REPLAY_ALL for such traces)
    if (!req) CHECK(posBad == 0);
    return g_failures;
}

// ---- the LOD choice: tools/pcsx2/lodcap.py captures. The first file is the level as loaded (nothing updated yet:
// every LOD object shown, alpha 0 / 1 from Activate / DeActivate and CSceneManager::PostLoad); in the others each
// active soldier gets the captured camera, LOD position and LOD (the capture's camera stood still: the choice it shows
// is the one this LOD keeps) and UpdateHuman runs once; its LOD, gun LOD and every LOD object's hidden bit are
// compared. Every human's LOD objects (SetupHeadsAndWeaponLods) are compared by name.
static int lodTest(int argc, char** argv) {
    static MissionLevel m;
    if (!std::getenv("FSW_TEST_INSTALL") || !*std::getenv("FSW_TEST_INSTALL")) {
        std::puts("soldier_tests --lod: FSW_TEST_INSTALL not set, skipped");
        return 77;
    }
    CHECK(LoadTrain1(&m));
    std::map<uint32_t, CHuman*> byName;
    for (auto& o : m.sim.objects)
        if (auto* h = dynamic_cast<CHuman*>(o.get())) byName[m.world.NodeAt(h->node).nameCrc] = h;
    int humans = 0, slotsOk = 0, slotsBad = 0, choices = 0, choicesBad = 0, alphaBad = 0;
    for (int f = 0; f < argc; ++f) {
        FILE* fp = std::fopen(argv[f], "r");
        CHECK(fp != nullptr);
        if (!fp) continue;
        ZeroCamera cam;
        char line[2048];
        while (std::fgets(line, sizeof line, fp)) {
            std::istringstream in(line);
            std::string tag;
            in >> tag;
            if (tag == "camera") {
                float x, y, z, zoom;
                in >> x >> y >> z >> zoom;
                cam.local = scene::Mat4();
                cam.local.m[3][0] = x, cam.local.m[3][1] = y, cam.local.m[3][2] = z;
                cam.zoom = zoom;
                SetVideoCamera(&cam);
                continue;
            }
            if (tag != "human") continue;
            int idx, presence[6], lod, gunLod;
            std::string vt, name;
            float alpha, lp[3], dims[4];
            in >> idx >> vt >> name;
            for (int& p : presence) in >> p;
            in >> lod >> gunLod >> alpha >> lp[0] >> lp[1] >> lp[2] >> dims[0] >> dims[1] >> dims[2] >> dims[3];
            uint32_t slotName[14];
            int slotBit[14];
            for (int k = 0; k < 14; ++k) {
                std::string n;
                in >> n >> slotBit[k];
                slotName[k] = uint32_t(std::stoul(n, nullptr, 16));
            }
            auto it = byName.find(uint32_t(std::stoul(name, nullptr, 16)));
            CHECK(it != byName.end());
            if (it == byName.end()) continue;
            CHuman* h = it->second;
            ++humans;
            int* slots[14] = {&h->bodyLods[0], &h->bodyLods[1], &h->bodyLods[2], &h->shadowLods[0],
                              &h->shadowLods[1], &h->headLods[0], &h->headLods[1], &h->headLods[2], &h->helmet,
                              &h->headShadowLods[0], &h->headShadowLods[1], &h->headShadowLods[2], &h->gunLods[0],
                              &h->gunLods[1]};
            const bool flags[6] = {h->hasBodyLods, h->hasShadowLods, h->hasHeadLods, h->hasHeadShadowLods,
                                   h->hasHelmet, h->hasGunLods};
            bool namesOk = true;
            for (int k = 0; k < 6; ++k) namesOk = namesOk && flags[k] == (presence[k] != 0);
            for (int k = 0; k < 14; ++k) {
                const int n = *slots[k];
                namesOk = namesOk && (n < 0 ? slotName[k] == 0 : m.world.NodeAt(n).nameCrc == slotName[k]);
            }
            namesOk ? ++slotsOk : ++slotsBad;
            if (!namesOk) {
                std::printf("  lod objects of human %d (%s) differ:", idx, name.c_str());
                for (int k = 0; k < 6; ++k) std::printf(" %d/%d", int(flags[k]), presence[k]);
                for (int k = 0; k < 14; ++k)
                    std::printf(" %08x/%08x", *slots[k] < 0 ? 0u : unsigned(m.world.NodeAt(*slots[k]).nameCrc),
                                unsigned(slotName[k]));
                std::printf("\n");
            }
            auto* s = dynamic_cast<CSoldier*>(h);
            if (f == 0) {
                // as loaded: the alpha of Activate / DeActivate / PostLoad, every LOD object shown
                bool ok = h->alpha == alpha;
                for (int k = 0; k < 14; ++k)
                    if (*slots[k] >= 0) ok = ok && (m.world.NodeAt(*slots[k]).flags & 2) == 0 && slotBit[k] == 0;
                if (!ok) ++alphaBad, std::printf("  human %d as loaded: alpha %g (PCSX2 %g)\n", idx, double(h->alpha), double(alpha));
                continue;
            }
            if (!s || !s->physicsActive) continue;
            s->lodPos = {lp[0], lp[1], lp[2]};
            s->lod = lod, s->gunLod = gunLod;
            s->UpdateHuman(0.0f, false);
            bool ok = s->lod == lod && s->gunLod == gunLod;
            for (int k = 0; k < 14; ++k)
                if (*slots[k] >= 0) ok = ok && int((m.world.NodeAt(*slots[k]).flags >> 1) & 1) == slotBit[k];
            ++choices;
            if (!ok) {
                ++choicesBad;
                std::printf("  %s human %d: LOD %d/%d (PCSX2 %d/%d), hidden", argv[f], idx, s->lod, s->gunLod, lod, gunLod);
                for (int k = 0; k < 14; ++k)
                    std::printf(" %d/%d", *slots[k] < 0 ? -1 : int((m.world.NodeAt(*slots[k]).flags >> 1) & 1), slotBit[k]);
                std::printf("\n");
            }
        }
        std::fclose(fp);
    }
    SetVideoCamera(nullptr);
    std::printf("soldier_tests --lod: %d humans, LOD objects %d same / %d differ, %d choices (%d differ), %d "
                "as-loaded differences\n", humans, slotsOk, slotsBad, choices, choicesBad, alphaBad);
    CHECK(humans > 0 && slotsBad == 0 && choicesBad == 0 && alphaBad == 0 && choices > 0);
    return g_failures;
}

// ---- the head: tools/pcsx2/headcap.py samples (blinks at every phase). Each sample's head gets the captured blink
// timer (the update stored it before it posed the head) and runs CAnimHead::Update with no time step; its pose is
// compared with the captured one.
static int headTest(const char* path) {
    static MissionLevel m;
    if (!std::getenv("FSW_TEST_INSTALL") || !*std::getenv("FSW_TEST_INSTALL")) {
        std::puts("soldier_tests --head: FSW_TEST_INSTALL not set, skipped");
        return 77;
    }
    CHECK(LoadTrain1(&m));
    std::map<uint32_t, CHuman*> byName;
    for (auto& o : m.sim.objects)
        if (auto* h = dynamic_cast<CHuman*>(o.get())) byName[m.world.NodeAt(h->node).nameCrc] = h;
    FILE* fp = std::fopen(path, "r");
    CHECK(fp != nullptr);
    if (!fp) return g_failures;
    int samples = 0, bad = 0, blinking = 0;
    float worstPos = 0, worstRot = 0;
    static char line[1 << 16];
    while (std::fgets(line, sizeof line, fp)) {
        std::istringstream in(line);
        std::string tag, name;
        in >> tag;
        if (tag != "head") continue;
        float timer, alpha, lipTime;
        int lip, n;
        in >> name >> timer >> alpha >> lip >> lipTime >> n;
        std::vector<float> pos(size_t(3 * n)), rot(size_t(4 * n));
        for (float& v : pos) in >> v;
        for (float& v : rot) in >> v;
        auto it = byName.find(uint32_t(std::stoul(name, nullptr, 16)));
        CHECK(it != byName.end() && it->second->animHead);
        if (it == byName.end() || !it->second->animHead) continue;
        CAnimHead& h = *it->second->animHead;
        CHECK(h.set && int(h.set->bones.size()) == n);
        if (!h.set || int(h.set->bones.size()) != n) continue;
        h.blinkTimer = timer;
        h.lipAnim = -1;  // (no lip animation in the samples: lip == -1)
        CHECK(lip == -1);
        h.Update(0.0f, alpha < 1.0f);
        h.PrepareDrawing();
        ++samples;
        blinking += timer < 0.0f;
        bool ok = true;
        for (int i = 0; i < n; ++i) {
            const scene::BonePose& p = h.pose[size_t(i)];
            const float dp[3] = {p.pos.x - pos[size_t(3 * i)], p.pos.y - pos[size_t(3 * i + 1)], p.pos.z - pos[size_t(3 * i + 2)]};
            const float dr[4] = {p.rot.x - rot[size_t(4 * i)], p.rot.y - rot[size_t(4 * i + 1)],
                                 p.rot.z - rot[size_t(4 * i + 2)], p.rot.w - rot[size_t(4 * i + 3)]};
            for (float d : dp) worstPos = std::max(worstPos, std::fabs(d)), ok = ok && std::fabs(d) <= 1e-5f;
            for (float d : dr) worstRot = std::max(worstRot, std::fabs(d)), ok = ok && std::fabs(d) <= 1e-5f;
        }
        if (!ok) ++bad, std::printf("  head %s timer %g differs\n", name.c_str(), double(timer));
    }
    std::fclose(fp);
    std::printf("soldier_tests --head: %d samples (%d blinking), %d differ; worst |d| position %g rotation %g\n",
                samples, blinking, bad, double(worstPos), double(worstRot));
    CHECK(samples > 0 && blinking > 0 && bad == 0);
    return g_failures;
}


// ---- the point fire replay (Lesson 1, L1_OF_00 firing at the Alpha leader)
namespace {
struct PointFireTick {
    int n = 0;
    uint32_t round = 0;
    float left = 0;
    bool hasAction = false;
    int state = 0, threat = -1;
    float delay = 0;
    uint32_t actionRound = 0, bits = 0;
    scene::Vec3 target;
    int clip = -1, roundsLeft = 0, idle = 0;
    float burstCooldown = 0;
    scene::Vec3 aim;
    std::map<int, std::vector<float>> bodies;  // B rows (the last seen)
};

std::vector<PointFireTick> ReadPointFire(const char* path) {
    std::vector<PointFireTick> ticks;
    std::ifstream f(path);
    std::string line;
    std::map<int, std::vector<float>> bodies;
    while (std::getline(f, line)) {
        std::istringstream r(line);
        std::string k;
        r >> k;
        if (k == "T") {
            PointFireTick t;
            std::string ai, pr;
            r >> t.n >> ai >> pr >> t.round >> t.left;
            ticks.push_back(t);
        } else if (ticks.empty()) {
            continue;
        } else if (k == "P") {
            PointFireTick& t = ticks.back();
            std::string addr, flags, bits;
            float desync, refire, decay;
            int count, shooter;
            r >> addr >> flags >> desync >> t.threat >> t.state >> t.delay >> t.actionRound >> refire >> decay >>
                count >> bits >> t.target.x >> t.target.y >> t.target.z >> shooter;
            t.bits = uint32_t(std::stoul(bits, nullptr, 16));
            t.hasAction = true;
        } else if (k == "H") {
            PointFireTick& t = ticks.back();
            int h, shoot;
            float wx, wy, wz, rc;
            r >> h >> wx >> wy >> wz >> t.idle >> t.clip >> shoot >> t.roundsLeft >> rc >> t.burstCooldown >>
                t.aim.x >> t.aim.y >> t.aim.z;
        } else if (k == "B") {
            int h;
            r >> h;
            std::vector<float> v;
            for (float x; r >> x;) v.push_back(x);
            bodies[h] = v;
        }
        if (!ticks.empty()) ticks.back().bodies = bodies;
    }
    return ticks;
}
}  // namespace

static int pointFireReplay(const char* path) {
    static MissionLevel mission;
    CSettings::Get()->missionIndex = 1;
    if (!LoadTrain1(&mission)) {
        std::puts("SKIPPED: FSW_TEST_INSTALL is not set");
        return 0;
    }
    const std::vector<PointFireTick> ref = ReadPointFire(path);
    CHECK(!ref.empty());
    const auto actors = CAIManager::Get()->AllSoldiers();
    CHECK(actors.size() > 21);
    if (g_failures) return 1;
    CAISoldier& of = *actors[21];
    CAISoldier& leader = *actors[0];
    CHECK(of.human && of.human->weapons[0] && of.human->weapons[0]->typeCrc == 0xe4e3865eu);
    if (g_failures) return 1;
    size_t start = 0;
    while (start < ref.size() && !ref[start].hasAction) ++start;
    CHECK(start + 1 < ref.size());
    if (g_failures) return 1;
    const PointFireTick& t0 = ref[start];
    auto place = [&](CAISoldier& s, int h) {
        const std::vector<float>& b = t0.bodies.at(h);
        s.human->SetInitialPosition(*s.human->world, {b[0], b[1], b[2]});
        s.human->CHuman::SetOrientation(b[3]);
        s.human->headCache = {b[8], b[9], b[10]};  // (the leader stands: his head as captured)
        if (!s.human->queue.empty()) s.human->headCacheIdle = s.human->queue.front().idle;
    };
    place(of, 21);
    place(leader, 0);
    // the leader kneels (idle 3) without being updated: his cog as captured
    leader.human->lodPos = {t0.bodies.at(0)[4], t0.bodies.at(0)[5], t0.bodies.at(0)[6]};
    CHECK(of.ActivateOpponent());
    of.threatTracker.Search(of, {&leader});
    CHECK(of.threatTracker.ChooseThreat() && of.threatTracker.ChooseThreat()->target == &leader);
    PointFireArgs a;
    a.count = -1;
    CAISoldierPointFireAction action;
    CHECK(action.Setup(of, t0.target, 0, a));
    action.delay = t0.delay;
    action.round = t0.actionRound;
    CRulesManager::Get()->SetRoundClock(t0.round, t0.left);
    if (g_failures) return 1;

    struct Shot {
        int n, clip, roundsLeft;
        scene::Vec3 aim;
    };
    std::vector<Shot> refShots, ourShots;
    int lateSetupRef = -1, lateSetupOurs = -1, refClip = t0.clip;
    for (size_t i = start + 1; i < ref.size(); ++i) {
        const PointFireTick& t = ref[i];
        if (t.clip >= 0 && t.clip < refClip) refShots.push_back({t.n, t.clip, t.roundsLeft, t.aim});
        if (t.clip >= 0) refClip = t.clip;
        if (lateSetupRef < 0 && t.hasAction && t.state != 0) lateSetupRef = t.n;
    }
    int ourClip = of.human->weapons[0]->clip;
    for (size_t i = start + 1; i < ref.size(); ++i) {
        // the step from the round clock (ROUND_TIME 0.5 added back when a round begins)
        float dt = ref[i - 1].left - ref[i].left;
        if (ref[i].round != ref[i - 1].round) dt += CRulesManager::Get()->roundTime * float(ref[i].round - ref[i - 1].round);
        if (dt <= 0.0f) continue;  // (a paused tick)
        of.UpdateCaches();
        of.threatTracker.Update(of, dt);
        action.Update(dt);
        // the round clock as captured (CRulesManager::AdvanceRoundClock has its own check over 215 rounds)
        CRulesManager::Get()->SetRoundClock(ref[i].round, ref[i].left);
        of.human->Update(dt);
        if (lateSetupOurs < 0 && action.state != 0) lateSetupOurs = ref[i].n;
        if (std::getenv("FSW_POINTFIRE_DEBUG"))
            std::printf("%d dt %.4f st %d rnd %u/%u clip %d sighted %d idle %d firing %d\n", ref[i].n, dt, action.state,
                        action.round, CRulesManager::Get()->Round(), of.human->weapons[0]->clip,
                        of.human->IsSighted(), of.human->GetIdlePosture(), of.human->IsFiring());
        const int clip = of.human->weapons[0]->clip;
        if (clip < ourClip) ourShots.push_back({ref[i].n, clip, of.human->BurstRoundsLeft(), of.human->BurstAim()});
        ourClip = clip;
        if (action.Finished()) break;
    }
    std::printf("point fire: threat chosen and LateSetup at %d (reference %d)\n", lateSetupOurs, lateSetupRef);
    CHECK(std::abs(lateSetupOurs - lateSetupRef) <= 1);
    size_t matched = 0;
    float aimError = 0;
    for (size_t i = 0; i < std::min(refShots.size(), ourShots.size()); ++i) {
        const Shot &r = refShots[i], &o = ourShots[i];
        const scene::Vec3 d = o.aim - r.aim;
        const float e = std::sqrt(scene::Dot(d, d));
        // A fire request at a round release (a new burst, or an explicit round during the cooldown: left 2 / -1)
        // must fall on the same tick (one tick for the sample's place in the tick; two after the reload's
        // animation). The burst's later rounds follow the rifle's interval, drawn from the projectile stream that
        // this replay does not reproduce (other users share it): within 4 ticks. (A sample can fall inside FireGun,
        // between the clip and the burst counter: one more round left.)
        const bool release = r.roundsLeft >= 2 || r.roundsLeft < 0;
        const int window = release ? (r.clip >= 29 && i > 0 ? 2 : 1) : 4;
        const bool ok = std::abs(o.n - r.n) <= window && o.clip == r.clip &&
                        (o.roundsLeft == r.roundsLeft || o.roundsLeft + 1 == r.roundsLeft) && e < 1e-3f;
        if (i == 0) std::printf("aim %.6f %.6f %.6f / %.6f %.6f %.6f\n", o.aim.x, o.aim.y, o.aim.z, r.aim.x, r.aim.y, r.aim.z);
        std::printf("shot %zu: tick %d / %d clip %d / %d left %d / %d aim error %.7f %s\n", i, o.n, r.n, o.clip,
                    r.clip, o.roundsLeft, r.roundsLeft, e, ok ? "ok" : "different");
        matched += ok;
        aimError = std::max(aimError, e);
    }
    std::printf("%zu of %zu reference rounds matched (%zu native), aim error %.7f m\n", matched, refShots.size(),
                ourShots.size(), aimError);
    CHECK(matched == refShots.size() && ourShots.size() == refShots.size());
    return g_failures ? 1 : 0;
}

static void testCheats() {
    using Codes = CCheatCodeManager;
    using Result = Codes::Result;
    auto* cheats = Codes::Get();
    auto* settings = CSettings::Get();
    const auto old = *settings;
    settings->RestoreLevel("chapter2.pak", 1);
    CHECK(cheats->ApplyCheatStr("") == Result::Invalid);
    CHECK(cheats->ApplyCheatStr("NICKWEST!") == Result::Invalid);
    CHECK(cheats->ApplyCheatStr("LASVEGAS") == Result::UnlockBonuses);
    // Seven-letter CRC collisions, entered through the PAL keyboard.
    CHECK(cheats->ApplyCheatStr("HA2P1PY9TUR5TLE") == Result::Accepted);
    CHECK(!cheats->IsCheatSet(Codes::RocketArena));
    for (auto [text, flag] : std::initializer_list<std::pair<const char*, Codes::TCheats>>{
             {"CANADIANVISION", Codes::EnemyGPS}, {"NickWest", Codes::BigHeads}, {"BULGARIANNINJA", Codes::Cloak},
             {"NAKEDOP4", Codes::NoEnemyCover}, {"ROCKETARENA", Codes::RocketArena},
             {"APANPAPANSNALE9", Codes::Chapters}, {"SWEDISHARMY", Codes::IronMan}}) {
        CHECK(cheats->ApplyCheatStr(text) == Result::Accepted);
        CHECK(cheats->IsCheatSet(flag));
    }
    CHECK(cheats->IsCheatSet(Codes::Training));
    CHECK(!cheats->IsCheatSet(Codes::InfiniteRounds));
    CInvenManager inventory;
    RulesAmmo rules{{10}, {20}, {2}, {4}, {3}};
    inventory.ApplyRules(rules, false);
    for (int i = 1; i <= 3; ++i) {
        const auto* team = inventory.GetTeamInven(i);
        CHECK(team->GetQuantity(1) == 2000000000 && team->GetQuantity(4) == 2000000000);
        CHECK(team->GetQuantity(0) == 50 && team->GetQuantity(2) == (i == 3 ? 0 : 3));
    }
    CHECK(inventory.Template().GetQuantity(1) == 4);
    cheats->SetSelected(Codes::RocketArena, false);
    CHECK(!cheats->Selected(Codes::RocketArena));
    CHECK(cheats->Selected(Codes::Chapters | Codes::Training));
    CHECK(cheats->ApplyCheatStr("MERCENARIES") == Result::Accepted);
    CInvenManager fresh;
    fresh.ApplyRules(rules, false);
    for (int i = 1; i <= 3; ++i) {
        const auto* items = fresh.GetTeamInven(i);
        CHECK(items->GetQuantity(0) == 2000000000);
        CHECK(items->GetQuantity(1) == (i == 3 ? 0 : 4));
    }
    cheats->SetSelected(Codes::RocketArena, true);
    CHECK(cheats->IsCheatSet(Codes::RocketArena));
    CAISoldier enemy, ally;
    enemy.side = 1;
    CHECK(CRulesManager::Get()->GetCoverage(enemy, ally) == 1);
    CAITeam team;
    ZeroWorld world;
    CSoldier member;
    member.world = &world;
    member.node = world.NewObject();
    member.aiSoldier = &ally;
    ally.team = &team;
    member.UpdateAlpha(.02f);
    CHECK(member.alpha == .2f);
    ally.team = nullptr;
    member.UpdateAlpha(.02f);
    CHECK(member.alpha > .2f);
    settings->soloFlag = false;
    CHECK(!cheats->IsCheatSet(Codes::Cloak));
    settings->soloFlag = true;
    settings->RestoreLevel("training1_1.training", 1);
    CHECK(!cheats->IsCheatSet(Codes::Training) && !cheats->IsCheatSet(Codes::RocketArena));
    CHECK(cheats->IsCheatSet(Codes::Chapters) && cheats->IsCheatSet(Codes::IronMan));
    *cheats = {};
    *settings = old;
}

int main(int argc, char** argv) {
    if (argc > 2 && std::string(argv[1]) == "--pointfire") return pointFireReplay(argv[2]);
    if (argc > 2 && std::string(argv[1]) == "--shot-dispersion") return shotDispersionReplay(argv[2]);
    if (argc > 2 && std::string(argv[1]) == "--shot-effects") return shotEffectsReplay(argv[2]);
    if (argc > 2 && std::string(argv[1]) == "--head") return headTest(argv[2]);
    if (argc > 2 && std::string(argv[1]) == "--replay") return replayTest(argv[2]);
    if (argc > 2 && std::string(argv[1]) == "--lod") return lodTest(argc - 2, argv + 2);
    if (argc > 1 && std::string(argv[1]) == "--data") return dataTests();
    testCheats();
    testQueue();
    testRootMotion();
    testVisualMotion();
    testVisualPoseOnDemand();
    testIdleMachine();
    testTweakRate();
    testMovementHelpers();
    testAlphaStep();
    testHeadKeys();
    testHeadOfNextLevel();
    testBulletDispersion();
    testBulletWorldTrace();
    testWeaponShellEjection();
    testWeaponUseAmmo();
    testSecondaryEvent();
    testWorldBurst();
    testTrainingFireHit();
    std::printf("soldier_tests: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures;
}
