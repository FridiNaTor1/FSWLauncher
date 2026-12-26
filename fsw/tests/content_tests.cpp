#include "game/pc_options.h"
#include "main/content.h"
#include "main/motion_patch.h"
#include "main/collision_patch.h"
#include "game/physics.h"
#include "game/ai_cellmap.h"
#include "main/level.h"
#include "main/mission_load.h"
#include "main/fswfile.h"
#include "main/settings.h"
#include "game/cinematic.h"
#include "mmi/system.h"
#include <filesystem>
#include <bit>
#include <cstring>
#include <iostream>
#include <algorithm>
#include <set>

using namespace fsw;
using namespace fsw::game;

int main(int argc, char** argv) {
    if (argc == 1) {
        for (auto level : {"training1", "Chapter1_1", "Chapter1_2", "Chapter2_1", "Chapter2_2",
                           "Chapter3_1", "Chapter3_2", "Chapter4_1", "Chapter4_2", "Chapter5_1",
                           "Chapter6_1", "Chapter6_2", "Epilogue1", "Epilogue2"}) {
            auto bytes = CollisionPatch(level);
            if (bytes.size() <= 8 || std::memcmp(bytes.data(), "FSC2", 4)) return 1;
        }
        if (!CollisionPatch("Epilogue3").empty()) return 1;
        scene::AnimationSet soldier;
        const auto motion = MotionPatch();
        if (!motion.starts_with("FSM1") || ApplyMotion({}, soldier) ||
            ApplyMotion(motion.substr(0, motion.size() - 1), soldier) ||
            ApplyMotion(motion, soldier)) return 1;  // missing bones
        LevelData a, b;
        if (GameplayRecords(a).find("@soldier motion\n") == std::string::npos) return 1;
        a.manualTriggers.push_back({17, false});
        b = a;
        if (!UnifyContent("unknown", a) || ContentVersion(a) != ContentVersion(b)) return 1;
        // Gameplay extras are part of the version: two peers with different "Stressed voices" settings never pass
        // the lobby check or the load barrier, the same setting on both always does. Lasting bullet holes are
        // picture only and leave it alone.
        {
            const auto on = ContentVersion(a);
            game::Options().lastingBulletHoles = !game::Options().lastingBulletHoles;
            const bool pictureOnly = ContentVersion(a) == on;
            game::Options().stressedVoices = !game::Options().stressedVoices;
            const bool split = ContentVersion(a) != on && ContentVersion(a) == ContentVersion(b);
            game::Options() = {};
            if (!pictureOnly || !split || ContentVersion(a) != on) return 1;
            // Faster AI awareness and the body limit change the simulation; the flies, the burning buildings and the
            // field of view only the picture
            for (bool game::PcOptions::*gameplay : {&game::PcOptions::fasterAiAwareness, &game::PcOptions::bodyLimit}) {
                game::Options().*gameplay = !(game::Options().*gameplay);
                const bool changed = ContentVersion(a) != on;
                game::Options() = {};
                if (!changed) return 1;
            }
            for (bool game::PcOptions::*picture : {&game::PcOptions::visibleFlies, &game::PcOptions::burningBuildings}) {
                game::Options().*picture = !(game::Options().*picture);
                const bool same = ContentVersion(a) == on;
                game::Options() = {};
                if (!same) return 1;
            }
            game::Options().fieldOfView = game::PcOptions::kMaxFieldOfView;
            if (ContentVersion(a) != on) return 1;
            game::Options() = {};
            // A room's host's gameplay options (the lobby check of a co-op guest): the version the host computes
            // with its own options; the guest's own options do not count
            game::SessionGameplay host{true, true, true};
            game::Options().fasterAiAwareness = game::Options().bodyLimit = true;
            const auto hostVersion = ContentVersion(a);
            game::Options() = {};
            game::Options().bodyLimit = false;
            if (ContentVersion(a, nullptr, &host) != hostVersion || ContentVersion(a) == hostVersion) return 1;
            game::TakeHostGameplay(host);
            const bool taken = ContentVersion(a) == hostVersion;
            game::RestoreOwnGameplay();
            if (!taken || ContentVersion(a) != on) return 1;
            game::Options() = {};
        }
        b.manualTriggers[0].initial = true;
        if (ContentVersion(a) == ContentVersion(b)) return 1;
        a.collision.vertices = {{}, {1, 0, 0}, {0, 0, 1}};
        a.collision.triangles.push_back({{0, 1, 2}, 0xbeef});
        a.cellPrototypes.push_back({234, {{{0, 0, 1}, {1, 0, 2}, 3, 4}}});
        a.props.resize(1);
        a.props.front().nameCrc = 52;
        a.props.front().cellPrototype = 0;
        a.staticProps.push_back({-1, 0, scene::Mat4{}});
        a.havokBodies.resize(2);
        a.havokShapes.resize(1);
        a.hinges.resize(1);
        a.hinges[0].b.body = 1;
        b = a;
        b.props.front().cellPrototype = -1;
        b.cellPrototypes.clear();
        b.staticProps.clear();
        b.hinges.clear();
        b.collision.triangles.clear();
        auto patch = PackCollision(a);
        if (patch.empty() || !ApplyCollision(patch, b) || PackCollision(b) != patch) return 1;
        if (b.props.front().cellPrototype != 0 || b.staticProps.size() != 1 ||
            b.hinges.size() != 1 || b.hinges[0].b.body != 1) return 1;
        a = b;
        // Exercise the lobby fingerprint after decoding each modified FSC2 payload.
        auto changesVersion = [&](auto edit) {
            auto changed = a;
            edit(changed);
            LevelData loaded = a;
            return ApplyCollision(PackCollision(changed), loaded) && ContentVersion(a) != ContentVersion(loaded);
        };
        if (!changesVersion([](auto& d) { d.cellMap.push_back(1); }) ||
            !changesVersion([](auto& d) { d.cellPrototypes[0].edges[0].flags++; }) ||
            !changesVersion([](auto& d) { d.props[0].matrix.m[3][0] += 1; }) ||
            !changesVersion([](auto& d) { d.staticProps[0].placement->m[3][2] += 1; }) ||
            !changesVersion([](auto& d) { d.havokBodies[0].mass += 1; }) ||
            !changesVersion([](auto& d) { d.havokShapes[0].radius += 1; }) ||
            !changesVersion([](auto& d) { d.hinges[0].hingeAngle.max += 1; })) return 1;
        b = a;
        b.collision.triangles[0].material++;
        if (ContentVersion(a) == ContentVersion(b)) return 1;
        patch.pop_back();
        if (ApplyCollision(patch, b)) return 1;
        a.collision.triangles[0].v[1] = 3;
        if (ApplyCollision(PackCollision(a), b)) return 1;
        CinFile f;
        f.entries.resize(1);
        f.entries[0].crc = 2929371484u;
        f.entries[0].csv = std::string(23, '\n');
        UnifyCinema(f);
        UnifyCinema(f);
        auto rows = ParseCsv(f.entries[0].csv);
        return rows.size() == 24 && rows[20].size() == 15 && rows[20][4] == "90" ? 0 : 1;
    }
    if (argc != 3) return 2;
    MMI::SetBOLTPath(argv[1]);
    ResetFSWFileSystem();
    auto version = MissionContentVersion(argv[2]);
    if (!version || CurrentLevel()) return 1;
    GameState state;
    const char* name = argv[2];
    if (!LoadLevel(GetPakFilePath(name).c_str(), state)) return 1;
    InitLevel();
    static MissionLevel mission;
    if (!LoadMission(CurrentLevel()->pak, name, false, &mission)) {
        std::cerr << name << ": " << mission.error << '\n';
        return 1;
    }
    auto& data = mission.data;
    // A matching pair of incomplete exports must not pass the union check.
    std::set<uint32_t> extra;
    if (std::string_view(name) == "Chapter2_1") extra = {3957685085u, 4121045848u, 4175498625u, 3647695015u};
    if (std::string_view(name) == "Chapter2_2") extra = {3957685085u, 3647695015u, 3095675304u, 2940283587u, 3144982132u};
    if (std::string_view(name) == "Chapter4_1") extra = {3957685085u, 3341564066u, 3158662175u, 3559411326u};
    if (!extra.empty()) {
        for (auto id : extra) {
            auto it = std::find_if(data.soldiers.begin(), data.soldiers.end(),
                                   [id](const auto& actor) { return actor.nameCrc == id; });
            if (it == data.soldiers.end() || it->active || mission.world.Template(it->meshCrc) < 0 ||
                (it->headCrc && mission.world.Template(it->headCrc) < 0)) return 1;
        }
        auto moves = std::count_if(data.actorMoves.begin(), data.actorMoves.end(),
                                   [&](const auto& move) { return extra.contains(move.unit); });
        if (moves != (std::string_view(name) == "Chapter2_2" ? 10 : 13)) return 1;
    }
    auto complete = [&](LevelEntry::Kind kind, size_t count) {
        int index = 0;
        for (const auto& e : data.entries)
            if (e.kind == kind && e.index != index++) return false;
        return size_t(index) == count;
    };
    if (!complete(LevelEntry::Soldier, data.soldiers.size()) || !complete(LevelEntry::Spawn, data.spawns.size()) ||
        !complete(LevelEntry::Path, data.paths.size()) || !complete(LevelEntry::ManualTrigger, data.manualTriggers.size()) ||
        !complete(LevelEntry::TriggerBox, data.triggerBoxes.size())) return 1;
    const auto* cinema = CCinematicManager::Get();
    if (cinema->Table(true).entries.empty() || cinema->Table(false).entries.empty()) return 1;
    if (*version != ContentVersion(data, cinema)) {
        std::cerr << name << " lobby and mission versions differ\n";
        return 1;
    }
    const auto records = GameplayRecords(data, cinema);
    if (!UnifyContent(name, data) || records != GameplayRecords(data, cinema)) return 1;
    // GetTRI is the independent reference, even on a build that patches PAL itself. (The discs of Japan and Korea have
    // another collision mesh in Chapter 2 and unused vertices with other values: theirs is not the reference.)
    if (!CurrentLevel()->pak.Pc() && std::filesystem::exists(std::filesystem::path(argv[1]) / "SLES_531.14")) {
        LevelCollision original;
        const auto& mesh = data.collision;
        auto equal = [](const auto& a, const auto& b) {
            return a.size() == b.size() && !std::memcmp(a.data(), b.data(), a.size() * sizeof(a[0]));
        };
        if (!DecodeCollision(CurrentLevel()->pak, &original) || !equal(original.vertices, mesh.vertices) ||
            !equal(original.triangles, mesh.triangles)) return 1;
    }
    auto* map = CAICellmap::Get();
    if (!map->Loaded()) return 1;
    std::cout << records << "@dynamic footprints\n";
    auto point = [](scene::Vec3 p) {
        for (float f : {p.x, p.y, p.z}) std::cout << std::bit_cast<uint32_t>(f) << ' ';
    };
    for (const auto* cell : map->DynamicCells()) {
        std::cout << cell->IsActive() << ' ' << cell->edges.size() << ' ';
        for (const auto* edge : cell->edges) {
            point(edge->v1);
            point(edge->v2);
            std::cout << edge->typeBits << ' ' << std::bit_cast<uint32_t>(edge->typeParm) << ' ';
        }
        std::cout << '\n';
    }
    std::cout << "@cover zones\n";
    for (const auto& zone : map->CoverZones()) {
        point(zone->a);
        point(zone->b);
        std::cout << zone->edges.size() << '\n';
    }
    std::cout << "@static probes\n";
    auto probe = [](scene::Vec3 a, scene::Vec3 b) {
        scene::Vec3 hit, normal;
        uint32_t material = 0;
        float fraction = 0;
        const bool blocked = CHavokUtils::CastRay(a, b, &material, &hit, &normal, &fraction, 1);
        std::cout << blocked << ' ' << material;
        for (float x : {hit.x, hit.y, hit.z, normal.x, normal.y, normal.z, fraction})
            std::cout << ' ' << std::bit_cast<uint32_t>(x);
        std::cout << '\n';
    };
    if (!CHavokManager::Get()->HasWorld() || data.spawns.empty()) return 1;
    for (size_t i = 0; i < data.spawns.size(); ++i) {
        const auto a = data.spawns[i].matrix.Translation();
        probe(a + scene::Vec3{0, 1, 0}, a - scene::Vec3{0, 2, 0});
        for (size_t j = 0; j < i; ++j) {
            const auto b = data.spawns[j].matrix.Translation();
            if (scene::Dot(a - b, a - b) > 2500) continue;
            for (float height : {0.75f, 1.6f}) {
                const scene::Vec3 offset{0, height, 0};
                probe(b + offset, a + offset);
            }
        }
    }
}
