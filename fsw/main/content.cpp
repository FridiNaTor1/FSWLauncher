#include "main/content.h"
#include "main/motion_patch.h"
#include "sound/timing.h"
#include "game/cinematic.h"
#include "game/pc_options.h"
#include "interface/crc.h"

#include <algorithm>
#include <cstring>
#include <iomanip>
#include <sstream>
#include <type_traits>

namespace fsw {
namespace {
using namespace game;

// Explicit field order keeps native padding, pointers and container storage
// out of both the text edits and the peer comparison.
struct Record {
    std::istream* in;
    std::ostream* out;

    template<class... T> void fields(T&... x) { (value(x), ...); }
    template<class T> void value(T& x) {
        if constexpr (std::is_arithmetic_v<T> || std::is_enum_v<T>) {
            if (out) *out << +x << ' ';
            else {
                decltype(+x) n{};
                if (*in >> n) x = static_cast<T>(n);
            }
        } else if constexpr (std::is_same_v<T, std::string>) {
            if (out) *out << std::quoted(x) << ' ';
            else *in >> std::quoted(x);
        } else if constexpr (requires { x.first; }) fields(x.first, x.second);
        else {
            if constexpr (requires { x.resize(0); }) {
                size_t n = x.size();
                value(n);
                if (in) {
                    if (n > 4096) return in->setstate(std::ios::failbit);
                    x.resize(n);
                }
            }
            for (auto& element : x) value(element);
        }
    }
    void value(scene::Mat4& v) { value(v.m); }
    void value(LevelProp& v) {
        fields(v.matrix, v.nameCrc, v.meshCrc, v.value, v.cellPrototype, v.hasActor, v.healthPercent, v.degradable,
               v.removeCellOnBreak, v.pinned, v.helicopter, v.planeCrash);
    }
    void value(LevelTriggerTerm& v) { fields(v.name, v.flags, v.downTarget); }
    void value(LevelActorMove& v) {
        fields(v.name, v.unit, v.locator, v.finishedScript, v.invincible, v.posture, v.deactivate, v.target,
               v.fireMode, v.reactionScript, v.targetLock, v.startStatic, v.staticDelay, v.holdFire,
               v.activationTrigger, v.scriptedDown, v.moveToPoint, v.stayActive, v.teleport, v.technicalCrew,
               v.coverFireClip, v.coverFireStride, v.changeDelay, v.triggers,
               v.patrolPath, v.waypointDelay, v.loop, v.waitAndSee, v.animatedStop, v.easy, v.hard,
               v.changeTargets, v.downDelay);
    }
    void value(LevelPermanentTrigger& v) {
        fields(v.name, v.target, v.delay, v.value, v.triggers, v.easy, v.hard, v.update, v.active, v.cheat);
    }
    void value(LevelReport& v) { fields(v.name, v.report, v.reminder, v.triggers); }
    void value(LevelObjective& v) {
        fields(v.name, v.locator, v.description, v.brief, v.state, v.exclusive, v.triggers, v.active);
    }
    void value(LevelResumeCinema& v) { fields(v.name, v.triggers); }
    void value(LevelCasevac& v) {
        fields(v.box, v.medic, v.autoHeal, v.disable, v.triggers, v.ammoBox, v.ammoCount, v.autoRefill);
    }
    void value(LevelLoss& v) { fields(v.cinematic, v.delay, v.triggers, v.immediate); }
    void value(LevelWin& v) { fields(v.nextLevel, v.triggers); }
    void value(LevelSavePoint& v) {
        fields(v.box, v.disable, v.label, v.easy, v.hard, v.triggers, v.name, v.active, v.cheat);
    }
    void value(LevelStrikeCursor& v) { fields(v.area, v.target, v.triggers); }
    void value(LevelTriggeredCinema& v) {
        fields(v.name, v.box, v.cinematic, v.end, v.event, v.mode, v.reset, v.triggers, v.pause, v.cursor, v.root,
               v.delay, v.saveAfter, v.bravoCinematic, v.reactivate, v.timedReactivate, v.reactivateTime, v.kill,
               v.active);
    }
    void value(LevelNoGo& v) {
        fields(v.area, v.cinematic, v.permanent, v.eventCinematic, v.triggers, v.hide, v.exitName);
    }
    void value(LevelAnimationActivation& v) {
        fields(v.name, v.prop, v.hidden, v.triggers);
    }
    void value(LevelPhysicsActivation& v) {
        fields(v.name, v.prop, v.doors, v.force, v.triggers);
    }
    void value(LevelScriptedFlight& v) {
        fields(v.name, v.start, v.end, v.type, v.count, v.interval, v.randomized, v.invisible, v.triggers);
    }
    void value(LevelVehicleChange& v) { fields(v.name, v.unit, v.target, v.delay, v.triggers); }
    void value(LevelVehicleBlowUp& v) {
        fields(v.name, v.unit, v.wreck, v.particles, v.sound, v.triggers, v.enabled);
    }
    void value(LevelVehicleMove& v) {
        fields(v.unit, v.triggers, v.stream, v.name, v.next, v.manual, v.enabled);
    }
    void value(LevelVehicleEffect& v) {
        fields(v.unit, v.path, v.triggers, v.minWait, v.maxWait, v.minLength, v.maxLength, v.name, v.enabled,
               v.cease, v.group);
    }
    void value(LevelVehicleBMP& v) {
        fields(v.unit, v.name, v.target, v.triggers, v.downTime, v.fovDot, v.enabled);
    }
    void value(LevelVehicle& v) { fields(v.prop, v.physicsTypeCrc, v.side, v.turnRate, v.weaponType); }
    void value(CoverModifiers::Values& v) { fields(v.duckTime, v.duckChance, v.attackWindow); }
    void value(CoverModifiers& v) { fields(v.underFire, v.engaged); }
    void value(LevelCharacter& v) {
        fields(v.matrix, v.nameCrc, v.meshCrc, v.headCrc, v.flags, v.soldierAIFlags, v.side, v.role, v.scriptCrc,
               v.weaponCrc, v.grenadeCrc, v.clips, v.grenades, v.baseHitProbability, v.baseDamageProbability,
               v.attackScoreModifier, v.coverModifiers, v.active, v.humanName);
    }
    void value(LevelWeapon& v) {
        fields(v.typeCrc, v.meshCrc, v.rate, v.coverDamageScale, v.hitProbabilityScale);
    }
    void value(LevelStationaryWeapon& v) { fields(v.matrix, v.name, v.weapon); }
    void value(LevelSpawn& v) { fields(v.matrix, v.nameCrc); }
    void value(LevelExplosionTrigger& v) { fields(v.name, v.origin, v.radius, v.type); }
    void value(LevelTimerTrigger& v) { fields(v.name, v.seconds, v.repeat); }
    void value(LevelDetectedTrigger& v) { fields(v.name, v.actor); }
    void value(LevelBulletTrigger& v) { fields(v.name, v.actor, v.sideMask, v.type, v.distanceSquared); }
    void value(LevelStressTrigger& v) { fields(v.name, v.actor, v.threshold); }
    void value(LevelEngagedTrigger& v) { fields(v.name, v.actor, v.mode); }
    void value(LevelCoverTrigger& v) { fields(v.name, v.actor, v.threshold); }
    void value(LevelSeeTrigger& v) { fields(v.name, v.observer, v.selector); }
    void value(LevelProximityTrigger& v) { fields(v.name, v.origin, v.selector, v.radius); }
    void value(LevelManualTrigger& v) { fields(v.name, v.initial); }
    void value(LevelTriggerBox& v) { fields(v.transform, v.nameCrc, v.selectorCrc, v.halfX, v.halfZ); }
    void value(LevelPath& v) { fields(v.nameCrc, v.waypoints, v.links); }
    void value(LevelCellEdge& v) { fields(v.name, v.point, v.block, v.triggers); }
};

template<class Data, class F> void tables(Data& d, F visit) {
    visit("cellEdges", d.cellEdges);
    visit("animationActivations", d.animationActivations);
    visit("physicsActivations", d.physicsActivations);
    visit("soldiers", d.soldiers);
    visit("civilians", d.civilians);
    visit("weapons", d.weapons);
    visit("stationaryWeapons", d.stationaryWeapons);
    visit("spawns", d.spawns);
    visit("explosionTriggers", d.explosionTriggers);
    visit("timerTriggers", d.timerTriggers);
    visit("detectedTriggers", d.detectedTriggers);
    visit("bulletTriggers", d.bulletTriggers);
    visit("stressTriggers", d.stressTriggers);
    visit("engagedTriggers", d.engagedTriggers);
    visit("coverTriggers", d.coverTriggers);
    visit("seeTriggers", d.seeTriggers);
    visit("proximityTriggers", d.proximityTriggers);
    visit("manualTriggers", d.manualTriggers);
    visit("triggerBoxes", d.triggerBoxes);
    visit("paths", d.paths);
    visit("actorMoves", d.actorMoves);
    visit("noGo", d.noGo);
    visit("savePoints", d.savePoints);
    visit("triggeredCinemas", d.triggeredCinemas);
    visit("strikeCursors", d.strikeCursors);
    visit("wins", d.wins);
    visit("stations", d.stations);
    visit("losses", d.losses);
    visit("reports", d.reports);
    visit("objectives", d.objectives);
    visit("resumeCinemas", d.resumeCinemas);
    visit("permanentTriggers", d.permanentTriggers);
    visit("scriptedFlights", d.scriptedFlights);
    visit("vehicleChanges", d.vehicleChanges);
    visit("vehicleDestructions", d.vehicleDestructions);
    visit("vehicleMoves", d.vehicleMoves);
    visit("vehicleEffects", d.vehicleEffects);
    visit("vehicleBMPs", d.vehicleBMPs);
    visit("vehicles", d.vehicles);
}

uint64_t fingerprint(std::string_view bytes) {
    uint64_t h = 14695981039346656037ull;
    for (unsigned char c : bytes) h = (h ^ c) * 1099511628211ull;
    return h;
}

template<class T> std::string records(const std::vector<T>& rows) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(9);
    for (auto row : rows) {
        Record{nullptr, &out}.value(row);
        out << '\n';
    }
    return out.str();
}
constexpr char patch[] =
#include "content.inc"
;

// LoadAll visits entries, not the descriptor arrays. Keep the per-kind
// indices contiguous when inserting at an original export position.
template<class T> void resizeEntries(LevelData& data, size_t at, bool add) {
    LevelEntry::Kind kind;
    uint32_t tag;
    if constexpr (std::is_same_v<T, LevelCharacter>) kind = LevelEntry::Soldier, tag = LevelTag("SLDR");
    else if constexpr (std::is_same_v<T, LevelSpawn>) kind = LevelEntry::Spawn, tag = LevelTag("SPWN");
    else if constexpr (std::is_same_v<T, LevelManualTrigger>) kind = LevelEntry::ManualTrigger, tag = LevelTag("TRIG");
    else if constexpr (std::is_same_v<T, LevelTriggerBox>) kind = LevelEntry::TriggerBox, tag = LevelTag("BTRG");
    else if constexpr (std::is_same_v<T, LevelPath>) kind = LevelEntry::Path, tag = LevelTag("MPAT");
    else return;
    auto& list = data.entries;
    auto pos = list.end();
    for (auto it = list.begin(); it != list.end(); ++it) {
        if (it->kind != kind) continue;
        if (it->index < int(at)) pos = it + 1;
        else {
            if (it->index == int(at)) pos = it;
            it->index += add ? 1 : -1;
        }
    }
    if (add) list.insert(pos, {kind, int(at), tag});
    else list.erase(pos);
}

template<class T> bool edit(LevelData& data, std::vector<T>& rows, std::string line) {
    std::istringstream input(line);
    input.imbue(std::locale::classic());
    char op;
    size_t index;
    if (!(input >> op >> index) || index > rows.size() || (index == rows.size() && op != '+')) return false;
    if (op == '-') {
        resizeEntries<T>(data, index, false);
        rows.erase(rows.begin() + index);
        return true;
    }
    if (op == '~') {
        std::istringstream old(records(std::vector<T>{rows[index]}));
        std::vector<std::string> fields;
        std::string token;
        while (old >> token) fields.push_back(token);
        size_t field;
        while (input >> field) {
            if (field >= fields.size() || !(input >> fields[field])) return false;
        }
        std::string updated;
        for (auto& f : fields) updated += f + ' ';
        input.clear();
        input.str(updated);
    } else if (op != '+' && op != '=') return false;
    T row{};
    Record{&input, nullptr}.value(row);
    if (!input || input >> line) return false;
    if (op == '+') {
        resizeEntries<T>(data, index, true);
        rows.insert(rows.begin() + index, std::move(row));
    } else rows[index] = std::move(row);
    return true;
}

}  // namespace

bool UnifyContent(std::string_view level, game::LevelData& data) {
    const auto levelId = CalcLowerCRC(level.data(), level.size(), 0);
    std::istringstream file(patch);
    std::string line;
    while (std::getline(file, line)) {
        if (!line.starts_with("@ ")) continue;
        std::istringstream header(line.substr(2));
        std::string mission, table;
        uint64_t before, after;
        if (!(header >> mission >> table >> before >> after)) return false;
        if (CalcLowerCRC(mission.c_str()) != levelId) continue;
        bool ok = false;
        tables(data, [&](const char* name, auto& rows) {
            if (name != table) return;
            ok = true;
            if (fingerprint(records(rows)) != before) return;
            while (file.peek() != '@' && file.peek() != 'C' && std::getline(file, line)) {
                if (line.empty() || line.front() == '#') continue;
                if (!edit(data, rows, line)) {
                    ok = false;
                    return;
                }
            }
            ok = fingerprint(records(rows)) == after;
        });
        if (!ok) return false;
    }
    return true;
}

void UnifyCinema(game::CinFile& file) {
    std::istringstream edits(patch);
    std::string line;
    while (std::getline(edits, line)) {
        if (!line.starts_with("CIN ")) continue;
        std::istringstream in(line.substr(4));
        uint32_t scene;
        size_t count, index;
        std::string event;
        if (!(in >> scene >> count >> index >> event) || index >= count) continue;
        for (auto& entry : file.entries) {
            if (entry.crc != scene || game::ParseCsv(entry.csv).size() != count) continue;
            size_t pos = 0;
            for (size_t i = 0; i < index; ++i) pos = entry.csv.find('\n', pos) + 1;
            entry.csv.insert(pos, event + "\n");
        }
    }
}

std::string GameplayRecords(const game::LevelData& data, const game::CCinematicManager* cinema) {
    std::string result = std::to_string(data.overallDescription) + "\n";
    auto digest = [](const auto& v) {
        return std::to_string(fingerprint({reinterpret_cast<const char*>(v.data()), v.size() * sizeof(v[0])}));
    };
    static const auto motion = fingerprint(MotionPatch());
    result += "@soldier motion\n" + std::to_string(motion) + "\n";
    static const auto timing = fingerprint(sound::TimingRecords());
    result += "@sound timing\n" + std::to_string(timing) + "\n";
    result += "@navigation\n" + digest(data.cellMap) + " " + std::to_string(data.navigationVersion) + "\n";
    result += "@collision\n" + digest(data.collision.vertices) + " " + digest(data.collision.triangles) + "\n";
    tables(data, [&](const char* name, const auto& rows) {
        result += std::string("@") + name + "\n";
        if constexpr (std::is_same_v<typename std::decay_t<decltype(rows)>::value_type, LevelVehicle>) {
            // Cell prototype indices are local to each model library.
            auto vehicles = rows;
            for (auto& vehicle : vehicles) {
                auto& index = vehicle.prop.cellPrototype;
                if (size_t(index) < data.cellPrototypes.size()) index = int(data.cellPrototypes[index].nameCrc);
            }
            result += records(vehicles);
        } else result += records(rows);
    });
    if (cinema) {
        // SeatAction resolves the entry node against the local vehicle model.
        // Compare the same seat across exports without renaming a mesh node.
        std::istringstream edits(patch);
        struct Alias { uint32_t scene; std::string local, seat; };
        std::vector<Alias> aliases;
        std::string line;
        while (std::getline(edits, line)) {
            if (!line.starts_with("Seat ")) continue;
            Alias a;
            if (std::istringstream(line.substr(5)) >> a.scene >> a.local >> a.seat) aliases.push_back(a);
        }
        for (bool common : {true, false}) {
            result += common ? "@common\n" : "@mission\n";
            for (const auto& entry : cinema->Table(common).entries) {
                result += "@cinema " + std::to_string(entry.crc) + "\n";
                auto rows = game::ParseCsv(entry.csv);
                // CCinematicManager::Load returns empty for absent trailing columns.
                for (auto& row : rows) while (!row.empty() && row.back().empty()) row.pop_back();
                for (auto& row : rows)
                    for (auto& a : aliases)
                        if (a.scene == entry.crc && row.size() > 2 && row[2] == a.local) row[2] = a.seat;
                result += records(rows);
            }
        }
    }
    return result;
}

uint64_t ContentVersion(const game::LevelData& data, const game::CCinematicManager* cinema,
                        const game::SessionGameplay* gameplay) {
    // The fsw.ini [extras] options that change the simulation are part of the version, so the lobby (cv=) and the
    // co-op load barrier refuse two machines that would play them differently. Stressed voices: the chosen line's
    // length sets CAIOrator::Busy, which feeds the AI's random draws. Picture-only extras (lasting bullet holes,
    // visible flies, the burning buildings, the field of view) stay out. A co-op guest plays with the host's values
    // (game::TakeHostGameplay), so only real content differences are refused.
    std::string records = GameplayRecords(data, cinema);
    const auto g = gameplay ? *gameplay : game::Gameplay(game::Options());
    if (g.stressedVoices) records += "@extras stressed_voices\n";
    // Faster AI awareness: every RequestResource granted (the scans, pressure and cover events on every tick). Body
    // limit: frozen bodies leave the physics world (rays, impulses, contacts).
    if (g.fasterAiAwareness) records += "@extras faster_ai_awareness\n";
    if (g.bodyLimit) records += "@extras body_limit\n";
    // The casualty ragdolls outside the synced simulation, their rest poses through the host's order 32: a build
    // without them plays the ragdolls in the synced simulation and cannot play with this one
    records += "@sync ragdoll_rest_pose 1\n";
    // The session tick rate the host announces at the load barrier (network/compat.h, protocol 3): an older build's
    // list shows this room's mission as another version instead of joining and being refused at the barrier
    records += "@sync session_tick_rate 1\n";
    return fingerprint(records);
}
}  // namespace fsw
