#include "script/checkpoint.h"
#include "network/session.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <iomanip>
#include <optional>
#include <sstream>

#include "game/ai.h"
#include "game/players.h"
#include "game/report.h"
#include "game/rules_manager.h"
#include "game/objective_manager.h"
#include "mmi/system.h"
#include "game/camera.h"
#include "game/cinematic.h"
#include "game/movement_cursor.h"
#include "script/script_manager.h"
#include "script/script.h"
#include "script/training.h"
#include "script/triggers.h"
#include "main/level.h"
#include "main/mission_handler.h"
#include "game/hud_cmd.h"
#include "game/hud_designators.h"
#include "game/inven.h"
#include "game/objects.h"
#include "game/orator.h"
#include "game/ai_actions.h"
#include "game/weapon.h"
#include "interface/crc.h"
#include "main/settings.h"
#include "ui/shell.h"

namespace fsw::script {
// Native representation of the PAL manager records. Resolve identities
// against this level and validate the whole tail before mutating the world.
namespace {
using Actions = std::vector<CScriptManager::ActionState>;
using Playback = game::CVehicle::PlaybackState;

struct ActorState {
    game::CAISoldier* actor;
    bool active;
    int damageState;
    float outTime;
    scene::Vec3 pos;
    float angle;
    uint32_t flags;
    uint64_t soldierFlags;
    int experience, posture;
    float stress, timeWithTeam;
    bool invincible;
    bool inflictsDamage = true;  // World8: CHuman +0x208 (CHuman::LoadSave 0x10ab40 writes it after +0x209)
    int civilianIdle = game::IDLE_NONE;
    game::CSoldier* carried = nullptr;
    bool hasGear = false;
    game::CSoldier::Gear gear;
    struct Scanner {
        scene::Vec3 facing;
        float lo, hi, fov;
        uint32_t flags;
    };
    std::optional<Scanner> scanner;
    // World17: the rest of CAISoldier::LoadSave 0x24d060 / CAIActor::LoadSave 0x28fac0: +0x1c side, +0x5c the FOV dot,
    // +0xe0 the formation slot, +0x100 the ammunition-checked point fire, +0x178 the role
    struct Ai {
        int side, role, ammoCheckedFire;
        uint16_t slot;
        std::optional<float> fovDot;
    };
    std::optional<Ai> ai;
};

// World17: CVehBMP::LoadSave 0x2cfc50 of a vehicle (a generic prop)
struct BMPRecord {
    game::CVehicle* vehicle;
    game::CVehicle::BMPState state;
};

struct PropState {
    game::CProp* prop;
    scene::Mat4 pose;
    int hp;
    bool hidden, out;
    bool scriptActive = true, smoke = false;  // World10
    uint32_t hits[3];
    bool released = false;
    Playback playback;
};

// CWindows::LoadSave 0x30a5b0: the panes still in place (their name CRCs) of one CWindows of a prop
struct WindowsState {
    game::CWindows* windows;
    std::vector<uint32_t> kept;
};

// World7: the building parts (the breakable list's "|prp_" objects of the world object, CBuilding::InitInstance), then
// the props followed by those parts as the CWindows owners
std::vector<game::CProp*> BuildingParts() {
    const auto& generic = game::CPropManager::Get()->GenericProps();
    std::vector<game::CProp*> parts;
    for (auto* p : game::CPropManager::Get()->Breakables())
        if (std::find(generic.begin(), generic.end(), p) == generic.end()) parts.push_back(p);
    return parts;
}

std::vector<game::CProp*> WindowsOwners() {
    std::vector<game::CProp*> owners = game::CPropManager::Get()->GenericProps();
    for (auto* p : BuildingParts()) owners.push_back(p);
    return owners;
}

struct PartState {
    game::CProp* part;
    bool hidden;
    int hp;
};

struct WorldState {
    game::CAISoldier* responder = nullptr;  // CMissionScript +0x194
    bool extended = false;
    uint32_t reminder = 0, pending = 0;
    float radioDuration = 0;
    int digital = 0, analog = 0;
    uint64_t locks = 0;
    std::vector<game::CAISoldier*> casualties;
    Actions actions;
    std::vector<game::LevelManualTrigger> manual;
    std::vector<std::pair<uint32_t, float>> timers;
    std::vector<uint32_t> goals, blockedEdges;
    float objectiveFlash = 0;
    std::set<uint32_t> completed;
    bool hasSetUp = false;
    std::set<uint32_t> setUp;
    std::vector<ActorState> actors;
    std::vector<PropState> props;
    std::vector<PartState> parts;
    std::vector<WindowsState> windows;
    std::vector<BMPRecord> bmps;
    bool hasRecon = false;
    std::vector<game::CHUDDesignatorManager::ReconInfo> recon;
    // World9: the mission script's own LoadSave bits (CMissionScript subclasses, e.g. Chapter3_2 0x1e3e7c8)
    bool hasMission = false;
    CBitStream mission;
    // World16: the third asset team's members, leader first (CAITeam::LoadSave 0x24f6c0)
    std::vector<game::CAISoldier*> charlie;
    // World16: the inventories of teams 0 and 3 (CInvenManager::LoadSave 0x13b380)
    bool hasInven = false;
    int inven[2][8]{};
    struct Roster {
        game::CAISoldier* leader = nullptr;
        std::vector<game::CAISoldier*> members;
    };
    std::optional<Roster> fireTeams[2];
    struct View {
        scene::Mat4 pose;
        float azimuth;
    };
    std::vector<View> cameras;
    int nextCasevacId = -1;  // before World20 the registrations came solely from script activation
    std::vector<game::CMovementCursor::Station> stations;
};

void WriteWorld(std::ostream& out, uint32_t responder) {
    auto* sm = CScriptManager::Get();
    // CScriptManager::Save follows ACTS with the input locks and
    // casualty list. Preserve casualty order, independent of actor order.
    uint64_t locks = 0;
    for (int i = 0; i < kActCount; ++i)
        if (sm->IsLocked(i)) locks |= uint64_t(1) << i;
    // CAIVOReportManager::LoadSave 0x243120, both group names and remaining light time.
    const auto* radio = game::CAIVOReportManager::Get();
    // CMissionScript::LoadSave 0x2e2e28 saves the actor referenced by
    // OnLoadedSavePoint. A peer can receive the redeploy before its
    // own script runs the save callback, so the host supplies the actor.
    out << " World20 " << responder << ' ' << game::CObjectiveManager::Get()->FlashTime() << ' ';
    out << radio->Reminder() << ' ' << radio->Pending() << ' '
        << game::CHUDCmd::Get()->radioDuration << ' ' << sm->lastDigital << ' ' << sm->lastAnalog << ' ' << locks << ' ';
    // CScriptManager::Save 0x2eda48, between input locks and casualties.
    for (auto point : sm->BlockedEdges()) out << point << ' ';
    out << "0 ";
    for (auto* actor : sm->Casualties()) if (actor->name) out << actor->name << ' ';
    out << "0 ";
    for (auto key : sm->completedBehaviors) if (key) out << key << ' ';
    out << "0 ";
    // CBehavior::LoadSave 0x2dce50: +0x122 (set up) of every behaviour
    for (auto key : sm->setUpBehaviors) if (key) out << key << ' ';
    out << "0 ";
    for (auto state : sm->ManualStates()) if (state.name) out << state.name << ' ' << state.initial << ' ';
    out << "0 ";
    for (auto [name, elapsed] : sm->TimerStates()) out << name << ' ' << elapsed << ' ';
    out << "0 ";
    auto* goals = game::CObjectiveManager::Get();
    for (unsigned i = 0; i < goals->GetCount(); ++i)
        if (goals->IsActive(i)) out << goals->At(i).crc << ' ';
    out << "0 ";
    const auto actions = sm->SaveActions();
    out << actions.size() << ' ';
    for (const auto& a : actions) {
        out << a.owner << ' ' << a.callback << ' ' << a.occurrence << ' ' << a.pending << ' ' << a.bound << ' ';
        out << a.continuation << ' ';
        if (a.continuation) out << a.behavior << ' ' << a.waypoint << ' ';
        if (!a.pending) continue;
        out << a.accum << ' ' << a.timers.size() << ' ';
        for (float time : a.timers) out << time << ' ';
        out << a.switches.size() << ' ';
        for (bool value : a.switches) out << value << ' ';
    }
    const auto soldiers = game::CAIManager::Get()->AllSoldiers();
    for (size_t i = 0; i < soldiers.size(); ++i) {
        auto* actor = soldiers[i];
        if (!actor->body) continue;
        const auto& p = actor->body->curPos;
        out << i + 1 << ' ' << actor->name << ' ' << bool(actor->actorFlags & 2) << ' '
            << actor->body->bodyState << ' ' << actor->outTime << ' '
            << p.x << ' ' << p.y << ' ' << p.z << ' ' << actor->body->curAngle << ' '
            << actor->actorFlags << ' ' << actor->flags98 << ' ' << actor->experience << ' '
            << actor->prePosture << ' ' << actor->stress << ' ' << actor->timeWithTeam << ' '
            << actor->body->invincible << ' ' << actor->body->inflictsDamage << ' ';
        // CSoldier::LoadSave 0x11fe30 / CHuman::LoadSave 0x10ab40
        if (!actor->human) {
            out << "0 ";
            // CCivilian::LoadSave 0x104b78 saves idleReq independently of the actor's prePosture.
            if (const auto* civ = dynamic_cast<const game::CCivilian*>(actor->body)) out << civ->idleReq << ' ';
            continue;
        }
        const auto gear = actor->human->SaveGear();
        out << "1 " << gear.idle << ' ';
        for (int k = 0; k < 3; ++k) out << gear.type[k] << ' ' << gear.clip[k] << ' ';
        for (int q : gear.inven) out << q << ' ';
    }
    out << "0 ";
    const auto& props = game::CPropManager::Get()->GenericProps();
    for (size_t i = 0; i < props.size(); ++i) {
        auto* p = props[i];
        if (!p->world || p->node < 0) continue;
        const auto& node = p->world->NodeAt(p->node);
        const bool hidden = node.flags & 2;
        auto* vehicle = dynamic_cast<game::CVehicle*>(p);
        if (!vehicle && p->health == p->initialHealth && hidden == p->initiallyHidden &&
            std::memcmp(node.local.m, p->initialPose.m, sizeof(node.local.m)) == 0) continue;
        out << i + 1 << ' ' << node.nameCrc << ' ' << hidden << ' ' << p->health << ' ';
        for (const auto& row : node.local.m)
            for (int k = 0; k < 3; ++k) out << row[k] << ' ';
        if (!vehicle) continue;
        const auto state = vehicle->SavePlayback();
        out << vehicle->out << ' ' << vehicle->bulletHits << ' ' << vehicle->grenadeHits << ' '
            << vehicle->artilleryHits << ' ' << state.stream << ' ' << state.seconds << ' '
            << state.next << ' ' << state.manual << ' ';
        // World10: CVehicleScript +0xc5 (SetActive) and CVehicle +0x1f0 (the smoke, CVehicle::LoadSave 0x127f38)
        out << vehicle->scriptActive << ' ' << vehicle->SmokeCreated() << ' ';
        // CVehicle::LoadSave 0x127f38. Resolve +0x96 from the same vehicle's master on this install.
        out << vehicle->brakesReleased << ' ';
        for (const auto* queue : {&state.moves, &state.effects}) {
            out << queue->size() << ' ';
            for (auto item : *queue) out << item.name << ' ' << item.immediate << ' ';
        }
    }
    out << "0 ";
    // World7: the building parts whose health or visibility changed (CGameObject's LoadSave: +0x90 and the hidden bit):
    // part index, name CRC, hidden, health
    const auto parts = BuildingParts();
    for (size_t i = 0; i < parts.size(); ++i) {
        auto* p = parts[i];
        const auto& node = p->world->NodeAt(p->node);
        const bool hidden = node.flags & 2;
        if (p->health == p->initialHealth && hidden == p->initiallyHidden) continue;
        out << i + 1 << ' ' << node.nameCrc << ' ' << hidden << ' ' << p->health << ' ';
    }
    out << "0 ";
    // World7: the CWindows of every prop or building part whose panes changed (CWindows::LoadSave 0x30a5b0 writes the
    // count and the remaining panes' name CRCs): owner index, windows index, count, CRCs
    const auto owners = WindowsOwners();
    for (size_t i = 0; i < owners.size(); ++i) {
        const auto& list = owners[i]->windows;
        for (size_t j = 0; j < list.size(); ++j) {
            if (list[j]->panes.size() == list[j]->initialPanes) continue;
            const auto kept = list[j]->SavePanes();
            out << i + 1 << ' ' << j + 1 << ' ' << kept.size() << ' ';
            for (uint32_t crc : kept) out << crc << ' ';
        }
    }
    out << '0';
    // World9: the mission script's LoadSave (the CLoadSave list holds it after the objects): count, then the bits
    CBitStream bits;
    for (const auto& script : CScriptManager::Get()->Scripts())
        if (auto* mission = dynamic_cast<CMissionScript*>(script.get())) mission->LoadSave(bits, true);
    out << ' ' << bits.bits.size();
    for (bool bit : bits.bits) out << ' ' << bit;
    // CAISoldier::LoadSave 0x24d060 calls CAIScanner::LoadSave 0x2a1b48.
    // Same order as the actor records above. +0xc is the setup facing,
    // distinct from the live direction at +0. Neither timer is saved.
    out << " Scanners";
    for (const auto* actor : soldiers) {
        if (!actor->body) continue;
        const auto& f = actor->scanFacing;
        out << ' ' << f.x << ' ' << f.y << ' ' << f.z << ' ' << actor->scanLimitLo << ' '
            << actor->scanLimitHi << ' ' << actor->scanFov << ' ' << actor->scanFlags;
    }
    // World16: CAITeam::LoadSave 0x24f6c0 writes each team's member count, its leader and the members. The chapters
    // move soldiers in and out of the third asset team (Chapter2_1 / Chapter4_2 / Chapter6_1 AddThirdAsset, their
    // RemoveThirdAsset, Chapter6_2's rangers), so its members are saved here, the leader first; the fire teams follow below.
    out << " Charlie";
    const auto* charlie = game::CAIManager::Get()->GetTeamByCRC(game::kTeam2);
    std::vector<const game::CAISoldier*> members;
    if (charlie) {
        if (charlie->leader) members.push_back(charlie->leader);
        for (const auto* s : charlie->soldiers)
            if (s != charlie->leader) members.push_back(s);
    }
    out << ' ' << members.size();
    for (const auto* s : members) out << ' ' << s->name;
    // CInvenManager::LoadSave 0x13b380 saves all four team inventories; 1 and 2 are in the roster's header, 0 and 3
    // (the third asset's rockets and grenades) here
    for (int t : {0, 3}) {
        const auto* inv = game::CInvenManager::Get()->GetTeamInven(t);
        for (int i = 0; i < 8; ++i) out << ' ' << (inv ? inv->GetQuantity(i) : 0);
    }
    // World17: the CAIActor / CAISoldier LoadSave fields not in the actor records, same order as those
    out << " Soldiers";
    for (const auto* actor : soldiers) {
        if (!actor->body) continue;
        out << ' ' << actor->side << ' ' << actor->role << ' ' << actor->slot << ' ' << actor->ammoCheckedFire << ' '
            << actor->fovDot.has_value() << ' ' << actor->fovDot.value_or(0.0f);
    }
    // World17: each BMP behaviour's state: prop index, active, name, recovery (has, seconds), rotation seconds
    out << " BMP";
    for (size_t i = 0; i < props.size(); ++i) {
        const auto* vehicle = dynamic_cast<const game::CVehicle*>(props[i]);
        if (!vehicle || !vehicle->HasBMP()) continue;
        const auto state = vehicle->SaveBMP();
        out << ' ' << i + 1 << ' ' << state.active << ' ' << state.name << ' ' << state.recovery.has_value() << ' '
            << state.recovery.value_or(0.0f) << ' ' << state.rotation;
    }
    out << " 0";
    // World17: CHUDEnemyDataManager::LoadSave 0x20e530, the recon pass's contacts: count, then 0 and the soldier's
    // name or 1 and the vehicle's prop index, and the position
    const auto& recon = game::CHUDDesignatorManager::Get()->ReconContacts();
    out << " Recon " << recon.size();
    for (const auto& r : recon) {
        size_t index = 0;
        if (r.vehicle)
            if (const auto it = std::find(props.begin(), props.end(), r.vehicle); it != props.end())
                index = size_t(it - props.begin()) + 1;
        if (r.vehicle) out << " 1 " << index;
        else out << " 0 " << (r.soldier ? r.soldier->name : 0);
        out << ' ' << r.position.x << ' ' << r.position.y << ' ' << r.position.z;
    }
    // CSoldier::LoadSave 0x11fe30 saves +0x644 with SavePtr. Use the same one-based creation
    // indices as the actor records. A secured casualty need not be from either fire team.
    auto ref = [&](const game::CAISoldier* s) {
        return s ? size_t(std::find(soldiers.begin(), soldiers.end(), s) - soldiers.begin()) + 1 : 0;
    };
    out << " Carry";
    for (const auto* actor : soldiers) {
        if (actor->human && actor->human->carried)
            out << ' ' << ref(actor) << ' ' << ref(actor->human->carried->aiSoldier);
    }
    out << " 0 FireTeams";
    for (int id : {1, 2}) {
        const auto* team = game::CAIManager::Get()->GetTeamFromUI(id);
        out << ' ' << (team ? ref(team->leader) : 0);
        if (team)
            for (const auto* member : team->soldiers) out << ' ' << ref(member);
        out << " 0";
    }
    // CHUDLoadSave::LoadSave 0x20e6b0 uses camera slot 1 even during a blend. The current
    // team is in the checkpoint header. Split screen has a second local view for Bravo.
    out << " Cameras " << (coop::Split() ? 2 : 1);
    coop::ForEachView([&] {
        const auto viewed = ref(game::CHUDCmd::Get()->viewed);
        out << ' ' << (viewed <= soldiers.size() ? viewed : 0);
        const auto* camera = game::CCameraManager::Get()->Main();
        for (const auto& row : camera->GetWorldMatrix().m)
            for (float value : row) out << ' ' << value;
        out << ' ' << camera->azimuth;
    });
    // CHUDCASEVACManager::LoadSave 0x20fe50. Direct mission registrations have no
    // activation descriptor. Save the shared list once, including partially used stock.
    const auto& stations = game::CMovementCursor::MissionAreas()->stations;
    out << " Casevacs " << game::CMovementCursor::NextCasevacId() << ' ' << stations.size();
    for (const auto& station : stations) {
        const size_t prop = station.prop
            ? size_t(std::find(props.begin(), props.end(), station.prop) - props.begin()) + 1 : 0;
        out << ' ' << station.id << ' ' << station.box << ' ' << ref(station.medic) << ' ' << prop
            << ' ' << station.autoHeal << ' ' << station.autoRefill;
        for (int i = 0; i < 8; ++i) out << ' ' << station.inven.GetQuantity(i);
    }
}

bool ReadWorld(std::istream& in, WorldState& world) {
    std::string tag;
    if (!(in >> tag) || (tag != "World1" && tag != "World2" && tag != "World3" && tag != "World4" && tag != "World5" &&
                         tag != "World6" && tag != "World7" && tag != "World8" &&
                         tag != "World9" && tag != "World10" && tag != "World11" && tag != "World12" &&
                         tag != "World13" && tag != "World14" && tag != "World15" && tag != "World16" &&
                         tag != "World17" && tag != "World18" && tag != "World19" && tag != "World20")) return false;
    const bool v20 = tag == "World20";
    const bool v19 = tag == "World19" || v20;
    const bool v18 = tag == "World18" || v19;
    const bool v17 = tag == "World17" || v18;
    const bool v16 = tag == "World16" || v17;
    const bool v15 = tag == "World15" || v16;
    const bool v14 = tag == "World14" || v15;
    const bool v13 = tag == "World13" || v14;
    if (tag == "World12" || v13) {
        uint32_t name;
        if (!(in >> name) || (!name && !v13)) return false;
        if (name) {
            for (auto* actor : game::CAIManager::Get()->AllSoldiers())
                if (actor->name == name) world.responder = actor;
            if (!world.responder) return false;
        }
    }
    if (v13 && (!(in >> world.objectiveFlash) || !std::isfinite(world.objectiveFlash))) return false;
    const bool v11 = tag == "World11" || tag == "World12" || v13;
    const bool v10 = tag == "World10" || v11;
    const bool v9 = tag == "World9" || v10;
    const bool v8 = tag == "World8" || v9;
    const bool v7 = tag == "World7" || v8;
    const bool v6 = tag == "World6" || v7;
    world.extended = tag == "World3" || tag == "World4" || tag == "World5" || v6;
    if ((tag == "World5" || v6) && (!(in >> world.reminder >> world.pending >> world.radioDuration) ||
                            !(world.radioDuration >= 0 && world.radioDuration <= 30))) return false;
    uint32_t id;
    const auto actors = game::CAIManager::Get()->AllSoldiers();
    if (world.extended) {
        if (!(in >> world.digital >> world.analog >> world.locks) || world.locks >> kActCount) return false;
        if (tag == "World4" || tag == "World5" || v6) {
            std::set<uint32_t> seen;
            while (in >> id && id) {
                if (!CScriptManager::Get()->GetSpawnLocator(id) || !seen.insert(id).second) return false;
                world.blockedEdges.push_back(id);
            }
        }
        while (in >> id && id) {
            const auto it = std::find_if(actors.begin(), actors.end(), [&](auto* a) { return a->name == id; });
            if (it == actors.end() || (*it)->side != 0 || !(*it)->human) return false;
            world.casualties.push_back(*it);
        }
    }
    while (in >> id && id) world.completed.insert(id);
    if (v6) {
        world.hasSetUp = true;
        while (in >> id && id) world.setUp.insert(id);
    }
    while (in >> id && id) {
        bool value;
        if (!(in >> value)) return false;
        world.manual.push_back({id, value});
    }
    while (in >> id && id) {
        float time;
        if (!(in >> time) || time < 0) return false;
        world.timers.emplace_back(id, time);
    }
    while (in >> id && id) world.goals.push_back(id);
    // Older snapshots restarted the full flash for active objectives.
    if (!v13 && !world.goals.empty()) world.objectiveFlash = game::CObjectiveManager::kFlashTime;
    size_t count;
    if (!(in >> count)) return false;
    while (count--) {
        auto& a = world.actions.emplace_back();
        if (!(in >> a.owner >> a.callback >> a.occurrence >> a.pending)) return false;
        if (tag != "World1" && !(in >> a.bound)) return false;
        if (world.extended) {
            if (!(in >> a.continuation)) return false;
            if (a.continuation && (!(in >> a.behavior >> a.waypoint) || a.waypoint < -1)) return false;
        }
        if (!a.pending) continue;
        size_t n;
        if (!(in >> a.accum >> n) || a.accum < 0) return false;
        while (n--) {
            float time;
            if (!(in >> time) || time < 0) return false;
            a.timers.push_back(time);
        }
        if (!(in >> n)) return false;
        while (n--) {
            bool value;
            if (!(in >> value)) return false;
            a.switches.push_back(value);
        }
    }
    // SavePtr references in the tail use these indices. Reserving once keeps the
    // parsed records stable, including when some level actors have no body.
    world.actors.reserve(actors.size());
    std::vector<ActorState*> records(actors.size() + 1);
    size_t index, last = 0;
    while (in >> index && index) {
        if (index <= last || index > actors.size()) return false;
        last = index;
        auto& a = world.actors.emplace_back();
        records[index] = &a;
        a.actor = actors[index - 1];
        if (!(in >> id >> a.active >> a.damageState >> a.outTime >> a.pos.x >> a.pos.y >> a.pos.z >> a.angle) ||
            id != a.actor->name || !a.actor->body || a.damageState < 0 || a.damageState > 6 ||
            (!v14 && a.damageState && a.damageState < 4) ||
            std::fabs(a.pos.x) > 1000 || std::fabs(a.pos.y) > 1000 || std::fabs(a.pos.z) > 1000 ||
            std::fabs(a.angle) > 100) return false;
        if (world.extended && (!(in >> a.flags >> a.soldierFlags >> a.experience >> a.posture >> a.stress
                                  >> a.timeWithTeam >> a.invincible) || a.stress < 0 || a.stress > 100 ||
                               bool(a.flags & 2) != a.active)) return false;
        if (v8 && !(in >> a.inflictsDamage)) return false;
        if (v6) {
            if (!(in >> a.hasGear) || (a.hasGear && !a.actor->human)) return false;
            if (!a.hasGear) {
                if (v14 && dynamic_cast<game::CCivilian*>(a.actor->body) &&
                    (!(in >> a.civilianIdle) || a.civilianIdle < game::CCivilian::Stand ||
                     a.civilianIdle > game::CCivilian::Kneel)) return false;
                continue;
            }
            auto& g = a.gear;
            if (!(in >> g.idle) || g.idle < 0 || g.idle >= game::IDLE_COUNT) return false;
            for (int k = 0; k < 3; ++k)
                if (!(in >> g.type[k] >> g.clip[k]) || g.clip[k] < 0 || g.clip[k] > 10000) return false;
            for (int& q : g.inven)
                if (!(in >> q) || q < 0) return false;
        }
    }
    const auto& props = game::CPropManager::Get()->GenericProps();
    last = 0;
    while (in >> index && index) {
        if (index <= last || index > props.size()) return false;
        last = index;
        auto& p = world.props.emplace_back();
        p.prop = props[index - 1];
        if (!(in >> id >> p.hidden >> p.hp) || !p.prop->world || p.prop->node < 0 ||
            p.prop->world->NodeAt(p.prop->node).nameCrc != id || p.hp < -1 || p.hp > p.prop->initialHealth)
            return false;
        for (auto& row : p.pose.m)
            for (int k = 0; k < 3; ++k)
                if (!(in >> row[k]) || std::fabs(row[k]) > 10000) return false;
        if (!dynamic_cast<game::CVehicle*>(p.prop)) continue;
        auto& state = p.playback;
        if (!(in >> p.out >> p.hits[0] >> p.hits[1] >> p.hits[2] >> state.stream >> state.seconds
              >> state.next >> state.manual) || state.seconds < 0) return false;
        if (v10 && !(in >> p.scriptActive >> p.smoke)) return false;
        if (v11 && !(in >> p.released)) return false;
        for (auto* queue : {&state.moves, &state.effects}) {
            if (!(in >> count)) return false;
            while (count--) {
                Playback::Request item;
                if (!(in >> item.name >> item.immediate)) return false;
                queue->push_back(item);
            }
        }
    }
    if (v7) {
        const auto parts = BuildingParts();
        last = 0;
        while (in >> index && index) {
            if (index <= last || index > parts.size()) return false;
            last = index;
            auto& p = world.parts.emplace_back();
            p.part = parts[index - 1];
            if (!(in >> id >> p.hidden >> p.hp) || p.part->world->NodeAt(p.part->node).nameCrc != id || p.hp < -1 ||
                p.hp > p.part->maxHealth) return false;
        }
        const auto owners = WindowsOwners();
        size_t windowsIndex;
        std::pair<size_t, size_t> previous{0, 0};
        while (in >> index && index) {
            if (index > owners.size() || !(in >> windowsIndex >> count)) return false;
            const auto& list = owners[index - 1]->windows;
            if (windowsIndex < 1 || windowsIndex > list.size() || std::make_pair(index, windowsIndex) <= previous ||
                count > list[windowsIndex - 1]->initialPanes) return false;
            previous = {index, windowsIndex};
            auto& w = world.windows.emplace_back();
            w.windows = list[windowsIndex - 1].get();
            w.kept.resize(count);
            for (auto& crc : w.kept)
                if (!(in >> crc)) return false;
        }
    }
    if (v9) {
        size_t bits;
        if (!(in >> bits) || bits > 4096) return false;
        world.hasMission = true;
        while (bits--) {
            bool bit;
            if (!(in >> bit)) return false;
            world.mission.WriteBit(bit);
        }
    }
    if (v15) {
        if (!(in >> tag) || tag != "Scanners") return false;
        for (auto& a : world.actors) {
            auto& scan = a.scanner.emplace();
            auto& f = scan.facing;
            if (!(in >> f.x >> f.y >> f.z >> scan.lo >> scan.hi >> scan.fov >> scan.flags) ||
                !std::isfinite(f.x) || !std::isfinite(f.y) || !std::isfinite(f.z) ||
                !std::isfinite(scan.lo) || !std::isfinite(scan.hi) || !std::isfinite(scan.fov)) return false;
        }
    }
    if (v16) {
        size_t count;
        if (!(in >> tag) || tag != "Charlie" || !(in >> count) || count > 4) return false;
        while (count--) {
            uint32_t name;
            if (!(in >> name)) return false;
            game::CAISoldier* member = nullptr;
            for (auto* actor : actors)
                if (actor->name == name && actor->human) member = actor;
            if (!member || std::find(world.charlie.begin(), world.charlie.end(), member) != world.charlie.end())
                return false;
            world.charlie.push_back(member);
        }
        world.hasInven = true;
        for (auto& items : world.inven)
            for (int& q : items)
                if (!(in >> q) || q < 0 || q > 100000) return false;
    }
    if (v17) {
        if (!(in >> tag) || tag != "Soldiers") return false;
        for (auto& a : world.actors) {
            auto& ai = a.ai.emplace();
            bool hasFov;
            float fov;
            if (!(in >> ai.side >> ai.role >> ai.slot >> ai.ammoCheckedFire >> hasFov >> fov) || ai.side < 0 ||
                ai.side > 0x7fff || ai.role < 0 || ai.role > 5 || ai.slot > 3 || !std::isfinite(fov) || fov < -1 ||
                fov > 1) return false;
            if (hasFov) ai.fovDot = fov;
        }
        if (!(in >> tag) || tag != "BMP") return false;
        const auto& props = game::CPropManager::Get()->GenericProps();
        size_t index, last = 0;
        while (in >> index && index) {
            auto* vehicle = index > last && index <= props.size() ? dynamic_cast<game::CVehicle*>(props[index - 1])
                                                                   : nullptr;
            last = index;
            auto& r = world.bmps.emplace_back(BMPRecord{vehicle, {}});
            bool hasRecovery;
            float recovery;
            if (!vehicle || !vehicle->HasBMP() ||
                !(in >> r.state.active >> r.state.name >> hasRecovery >> recovery >> r.state.rotation) ||
                !std::isfinite(recovery) || recovery < 0 || !std::isfinite(r.state.rotation) || r.state.rotation < 0)
                return false;
            if (hasRecovery) r.state.recovery = recovery;
        }
        if (!in) return false;
        size_t reconCount;
        if (!(in >> tag) || tag != "Recon" || !(in >> reconCount) || reconCount > 64) return false;
        world.hasRecon = true;
        while (reconCount--) {
            int kind;
            uint32_t id;
            game::CHUDDesignatorManager::ReconInfo r{nullptr, {}};
            if (!(in >> kind >> id >> r.position.x >> r.position.y >> r.position.z) || !std::isfinite(r.position.x) ||
                !std::isfinite(r.position.y) || !std::isfinite(r.position.z)) return false;
            if (kind == 1) {
                r.vehicle = id && id <= props.size() ? dynamic_cast<const game::CVehicle*>(props[id - 1]) : nullptr;
                if (!r.vehicle) return false;
            } else {
                for (auto* actor : actors)
                    if (actor->name == id) r.soldier = actor;
                if (kind != 0 || !r.soldier) return false;
            }
            world.recon.push_back(r);
        }
    }
    if (v18) {
        if (!(in >> tag) || tag != "Carry") return false;
        std::set<size_t> patients;
        while (in >> index && index) {
            size_t target;
            if (!(in >> target) || index > actors.size() || target > actors.size()) return false;
            auto* helper = records[index];
            auto* patient = records[target];
            if (!helper || !patient || !helper->hasGear || !patient->hasGear || helper->damageState >= 4 ||
                patient->damageState < 4 || helper->carried || !patients.insert(target).second) return false;
            helper->carried = patient->actor->human;
        }
        if (!(in >> tag) || tag != "FireTeams") return false;
        for (int t : {1, 2}) {
            const auto* team = game::CAIManager::Get()->GetTeamFromUI(t);
            auto& roster = world.fireTeams[t - 1].emplace();
            if (!team || !(in >> index) || index > actors.size()) return false;
            if (index) roster.leader = actors[index - 1];
            while (in >> index && index) {
                if (index > actors.size() || !records[index]) return false;
                auto* member = actors[index - 1];
                if (member->team != team ||
                    std::find(roster.members.begin(), roster.members.end(), member) != roster.members.end()) return false;
                roster.members.push_back(member);
            }
            if (roster.members.empty() || (roster.leader &&
                std::find(roster.members.begin(), roster.members.end(), roster.leader) == roster.members.end())) return false;
            for (auto* member : team->soldiers) {
                if (std::find(roster.members.begin(), roster.members.end(), member) != roster.members.end()) continue;
                const auto it = std::find_if(world.actors.begin(), world.actors.end(),
                                             [member](const ActorState& a) { return a.actor == member; });
                if (it == world.actors.end() || it->damageState < 4) return false;
            }
        }
    } else if (v6) {
        // Through World17 the paired track still saved both identical actor origins (UpdateBody)
        // and the secured bit. Recover only an unambiguous pair from those older saves.
        std::set<game::CSoldier*> patients;
        for (auto& a : world.actors) {
            if (!a.hasGear || a.damageState >= 4 ||
                (a.gear.idle != game::IDLE_KNL_CARRY && a.gear.idle != game::IDLE_STD_CARRY)) continue;
            for (const auto& p : world.actors) {
                if (!p.hasGear || p.damageState < 4 || !(p.soldierFlags & 0x80) ||
                    p.pos.x != a.pos.x || p.pos.y != a.pos.y || p.pos.z != a.pos.z) continue;
                if (a.carried || !patients.insert(p.actor->human).second) return false;
                a.carried = p.actor->human;
            }
        }
    }
    if (v19) {
        int count;
        if (!(in >> tag >> count) || tag != "Cameras" || count < 1 || count > 2) return false;
        for (int i = 0; i < count; ++i) {
            // +0x108 is staged by LoadSave, but SetupFinalize selects the restored leader.
            if (!(in >> index) || index > actors.size()) return false;
            auto& view = world.cameras.emplace_back();
            for (auto& row : view.pose.m)
                for (auto& value : row)
                    if (!(in >> value) || !std::isfinite(value) || std::fabs(value) > 10000) return false;
            if (!(in >> view.azimuth) || !std::isfinite(view.azimuth) || std::fabs(view.azimuth) > 100) return false;
        }
    }
    if (v20) {
        if (!(in >> tag >> world.nextCasevacId >> count) || tag != "Casevacs" || world.nextCasevacId < 0 ||
            count > game::CMovementCursor::kMaxStations) return false;
        std::set<int> ids;
        for (size_t i = 0; i < count; ++i) {
            auto& station = world.stations.emplace_back();
            size_t medic, prop;
            if (!(in >> station.id >> station.box >> medic >> prop >> station.autoHeal >> station.autoRefill) ||
                station.id < 0 || station.id >= world.nextCasevacId || !ids.insert(station.id).second ||
                !station.box || !CScriptManager::Get()->GetTriggerBox(station.box) ||
                medic > actors.size() || prop > props.size()) return false;
            if (medic) station.medic = actors[medic - 1];
            if (prop) station.prop = props[prop - 1];
            for (int item = 0; item < 8; ++item) {
                int quantity;
                if (!(in >> quantity) || quantity < 0) return false;
                station.inven.SetQuantity(item, quantity);
            }
        }
    }
    return in && (in >> std::ws).eof();
}

// OnSavePoint 0x2e4600 arms this action before the modal save. When
// play resumes, OnLoadedSavePoint 0x2e4f60 runs the reply in cineractive
// mode until the radio line and the leader's return to idle finish.
void QueueSaveReply(CScript* owner, game::CAISoldier* leader) {
    auto* sm = CScriptManager::Get();
    sm->CreateScriptAction(owner, ActionCRC("CMissionScript::OnLoadedSavePoint"), [sm, leader] {
        if (!sm->aidDisabled)
            game::CCinematicManager::Get()->StartCinematic(leader, CalcStrCRC("S_SaveReportYes"),
                                                          false, true, nullptr, 1.0f, false, true);
        return 0;
    }, CreateTrigger<CTimerTrigger>(0.01f, false, true, false));
}

// CHUDCmd::SetupFinalize 0x1f5120 follows LoadStream on PAL. Here scripts restore after
// SetupFinalize, so rebind the view once the positions, leaders and third asset are back.
void RestoreViews(const WorldState& world, int savedTeam) {
    coop::ForEachView([&] {
        auto* hud = game::CHUDCmd::Get();
        // Network and recorded co-op use the local player's default team. A split-screen
        // save also has a local pose for player two, who commands Bravo.
        const bool localSplit = coop::Split() && world.cameras.size() == 2;
        const bool local = !coop::Lockstep() && coop::mode != coop::Mode::Replay && (!coop::Split() || localSplit);
        const int team = local && !(coop::Split() && coop::Index()) ? savedTeam : hud->GetDefaultTeam();
        auto* squad = game::CAIManager::Get()->GetTeamFromUI(team);
        if (!squad || !squad->leader) return;
        if (team != hud->GetCurrTeam()) hud->SwitchTeams(team, true);
        hud->viewed = squad->leader;
        hud->SetSelectedAISoldier(squad->leader);
        if (!hud->world || !hud->viewed->human || hud->viewed->human->node < 0) return;
        auto& w = *hud->world;
        const int node = hud->viewed->human->node;
        auto* camera = game::CCameraManager::Get()->Main();
        // Invalidate the level-start target filters even when the leader hasn't changed.
        camera->SetViewedObject(w, -1, false);
        camera->SetReferenceObject(w, -1, false);
        if (world.cameras.empty()) {
            camera->CutTo(w, node);  // older checkpoints have no saved pose
            return;
        }
        camera->SwitchViewTo(w, node, 0);
        if (!local) return;
        const auto& view = world.cameras[localSplit ? coop::Index() : 0];
        camera->SetState(1);
        camera->SetViewedObject(w, node, true);
        camera->SetReferenceObject(w, node, true);
        camera->azimuth = view.azimuth;
        camera->SetWorldMatrix(view.pose);
    });
}

void ApplyWorld(const WorldState& world) {
    game::CAIVOReportManager::Get()->Select(world.reminder, world.pending, false);
    auto* hud = game::CHUDCmd::Get();
    hud->ReportReady(world.radioDuration > 0);
    hud->radioDuration = world.radioDuration;
    auto* sm = CScriptManager::Get();
    if (world.extended) {
        sm->lastDigital = world.digital;
        sm->lastAnalog = world.analog;
        sm->LockAll(false);
        for (int i = 0; i < kActCount; ++i)
            if (world.locks & (uint64_t(1) << i)) sm->LockInput(i, true);
        // Load 0x2ed738 reapplies the blocks before restoring listeners.
        for (auto point : world.blockedEdges) sm->BlockEdge(point, true);
        for (auto* actor : world.casualties) sm->SoldierDied(actor);
    }
    sm->completedBehaviors = world.completed;
    for (auto state : world.manual) sm->SetManualTrigger(state.initial, state.name);
    for (auto [name, time] : world.timers) sm->RestoreTimer(name, time);
    auto* goals = game::CObjectiveManager::Get();
    goals->RestoreObjectives(world.goals, world.objectiveFlash);
    for (const auto& p : world.props) {
        p.prop->RestoreProp(p.pose, p.hidden, p.hp);
        if (auto* v = dynamic_cast<game::CVehicle*>(p.prop)) {
            v->out = p.out;
            v->bulletHits = p.hits[0];
            v->grenadeHits = p.hits[1];
            v->artilleryHits = p.hits[2];
            v->RestorePlayback(p.playback);
            v->RestoreChassis(p.released);
            v->SetScriptActive(p.scriptActive);
            if (p.smoke) v->CreateSmoke();
        }
    }
    for (const auto& p : world.parts) p.part->RestoreProp(p.part->world->NodeAt(p.part->node).local, p.hidden, p.hp);
    for (const auto& w : world.windows) w.windows->LoadPanes(w.kept);
    for (const auto& a : world.actors) {
        auto* body = a.actor->body;
        SetHumanActive(a.actor, a.active);
        body->curAngle = body->requestedDir = a.angle;
        body->SetCurrPosition(a.pos);
        if (world.extended) {
            // CAIActor::LoadSave 0x28fac0 and CAISoldier::LoadSave 0x24d060.
            a.actor->actorFlags = a.flags;
            a.actor->flags98 = a.soldierFlags;
            a.actor->experience = a.experience;
            a.actor->prePosture = a.posture;
            a.actor->stress = a.stress;
            a.actor->timeWithTeam = a.timeWithTeam;
            body->invincible = a.invincible;
            body->inflictsDamage = a.inflictsDamage;
        }
        if (a.scanner) {
            a.actor->scanFacing = a.scanner->facing;
            a.actor->scanLimitLo = a.scanner->lo;
            a.actor->scanLimitHi = a.scanner->hi;
            a.actor->scanFov = a.scanner->fov;
            a.actor->scanFlags = a.scanner->flags;
        }
        if (a.civilianIdle != game::IDLE_NONE) {
            auto* civ = static_cast<game::CCivilian*>(body);
            civ->idleReq = a.civilianIdle;
            civ->ClearQueue();
            civ->QueuePosture(a.civilianIdle, a.civilianIdle, 0);
        }
        // CHuman::LoadSave 0x10ab40 writes the full three-bit state. Only states 4..6
        // have a following casualty record. Restore the idle before its damage transition.
        if (a.damageState < 4) {
            auto* soldier = a.actor->human;
            if (a.hasGear) soldier->RestoreGear(a.gear);
            if (body->bodyState != a.damageState) {
                body->bodyState = a.damageState;
                if (soldier && soldier->tables && !soldier->IsMoving() && unsigned(soldier->idleReq) < game::IDLE_COUNT)
                    soldier->CreateTransition(soldier->idleReq, soldier->idleReq, 0, 0, 0, 1);
            }
            continue;
        }
        if (a.actor->human) a.actor->human->Down();
        else if (auto* civilian = dynamic_cast<game::CCivilian*>(body)) civilian->Down();
        body->bodyState = a.damageState;
        a.actor->outTime = a.outTime;
    }
    // CSoldier::LoadSave 0x1204bc: SetCarriedBody, SetIsBody(true, carrier, false).
    // Link after Down on both sides, with +0x64c already past the blend. IsReadyToSave excludes
    // the lift action itself. The saved +0x98 therefore already includes Finish's flag changes.
    for (const auto& a : world.actors) {
        if (!a.carried) continue;
        a.actor->human->carried = a.carried;
        a.carried->carrier = a.actor->human;
        a.carried->bodyBlendTime = 1.25f;
        a.carried->bodyReleased = false;
    }
    // The load stream holds the objects in creation order (CLoadSave::s_List, the WLD's record order): every soldier
    // (CSoldier::LoadSave above: weapons, clips, inventory, idle) before the behaviour scripts, whose
    // CBehavior::LoadSave 0x2dce50 reads +0x122 and calls Setup again, in script order (the descriptor order). So
    // SwapWeapon, SetupRPG, +0x98 bit 17 and the hostile mask (not saved) of every behaviour, active or not, apply
    // after the soldiers' state, the last one of a unit winning. PCSX2 courtyard.p2s: s_List 0x711a18 holds the
    // 40 soldiers / civilians (entries 1714..1914) before the first behaviour (1919)
    if (world.hasSetUp) sm->setUpBehaviors = world.setUp;
    sm->SetupAllBehaviors();
    sm->RestoreActions(world.actions);
    if (world.hasMission) {
        auto bits = world.mission;
        for (const auto& script : sm->Scripts())
            if (auto* mission = dynamic_cast<CMissionScript*>(script.get())) mission->LoadSave(bits, false);
    }
    // RestoreActions rebinds the release listeners and can register their stations
    // again. Replace those defaults only after all script owners have resumed.
    if (world.nextCasevacId >= 0)
        game::CMovementCursor::RestoreCasevacs(world.nextCasevacId, world.stations);
    // CAITeam::LoadSave 0x24f6c0 (after the mission script in CLoadSave's list): the third asset team gets its
    // saved members back. On the PS2 a loaded game does not run the scripts' OnActivate (CScript::SetActive 0x4cdc30
    // calls it only when the active bit changes, and the stream already set it), so the team stays in the squad and
    // on the HUD. Here OnActivate ran first and its RemoveThirdAsset took the members out, so they rejoin as the
    // chapters add them (CAIManager::AddThirdAssetMember) with what CHUDCmd::AddThirdAssetMember 0x1f3cd0 sets up:
    // the shared team inventory and the designators. A lesson's own LoadSave (Lesson5::MakeThirdAsset) has already
    // built Charlie when this runs.
    if (world.hasInven)
        for (int k = 0; k < 2; ++k)
            if (auto* inv = game::CInvenManager::Get()->GetTeamInven(k ? 3 : 0))
                for (int i = 0; i < 8; ++i) inv->SetQuantity(i, world.inven[k][i]);
    if (!world.charlie.empty() && !game::CAIManager::Get()->GetTeamByCRC(game::kTeam2)) {
        auto* first = world.charlie[0];
        auto* second = world.charlie.size() > 1 ? world.charlie[1] : nullptr;
        if (auto* team = game::CAIManager::Get()->AddThirdAssetMember(first, second)) {
            auto* designators = game::CHUDDesignatorManager::Get();
            designators->SetupThirdAssetDesignator(team);
            for (auto* member : {first, second}) {
                if (!member) continue;
                member->human->ShareInven(game::CInvenManager::Get()->GetTeamInven(3));
                designators->DynamicCreateDesignator(member);
            }
            MMI::BootLog("Checkpoint: third asset team restored with %zu members", team->soldiers.size());
        }
    }
    // CAITeam::LoadSave 0x24f6c0 restores the active membership independently of each
    // soldier's team pointer. Down alone leaves casualties in the D-pad and formation lists.
    auto* ai = game::CAIManager::Get();
    for (int t : {1, 2}) {
        auto* team = ai->GetTeamFromUI(t);
        const auto& roster = world.fireTeams[t - 1];
        const auto initial = team->soldiers;
        for (auto* s : initial) {
            const bool absent = roster ? std::find(roster->members.begin(), roster->members.end(), s) == roster->members.end()
                                       : s->IsDeadOrKnockedOut();
            if (absent) ai->RemoveCasualty(*s);
        }
        if (roster) {
            team->soldiers = roster->members;
            team->leader = roster->leader;
            for (auto* s : team->soldiers) s->leader = s == team->leader;
        }
    }
    // World17: CAISoldier::LoadSave 0x24d060 sets the role and the slot outright. Here the soldiers' Down / Rejoin
    // above moved the roles, so the saved ones are put back last, as the stream leaves them on the PS2.
    for (const auto& a : world.actors) {
        if (!a.ai) continue;
        a.actor->side = a.ai->side;
        a.actor->role = a.ai->role;
        a.actor->slot = a.ai->slot;
        a.actor->ammoCheckedFire = a.ai->ammoCheckedFire;
        a.actor->fovDot = a.ai->fovDot;
    }
    if (world.hasRecon) coop::ForEachView([&] { game::CHUDDesignatorManager::Get()->RestoreRecon(world.recon); });
    for (const auto& r : world.bmps)
        if (!r.vehicle->RestoreBMP(r.state)) MMI::BootLog("Checkpoint: BMP behaviour %08x not found", r.state.name);
    // OnSavePoint 0x2e4600 writes a 0.01 s wait for OnLoadedSavePoint
    // 0x2e4f60 into the save. Recreate it once, after restoring actors.
    if (auto* leader = world.responder) {
        for (const auto& script : sm->Scripts()) {
            auto* mission = dynamic_cast<CMissionScript*>(script.get());
            if (!mission || !mission->active) continue;
            QueueSaveReply(mission, leader);
            break;
        }
    }
    MMI::BootLog("Checkpoint: restored %zu action records, %zu actors, %zu props, %zu building parts, %zu windows",
                 world.actions.size(), world.actors.size(), world.props.size(), world.parts.size(), world.windows.size());
}
}  // namespace

// Stable actor IDs identify the squads and the briefing cast across loads.
static const char* SnapshotVersion(Checkpoint point) {
    if (point == Checkpoint::Training) return "FSW-Training-1";
    return point == Checkpoint::Kilo ? "FSW-Kilo-1" : "FSW-Oscar-1";
}

static Lesson5* ActiveLesson() {
    for (const auto& script : CScriptManager::Get()->Scripts())
        if (auto* lesson = dynamic_cast<Lesson5*>(script.get()); lesson && lesson->active) return lesson;
    return nullptr;
}

std::string CaptureCheckpoint(Checkpoint point, uint32_t responder) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(9) << SnapshotVersion(point) << ' ';
    {
        coop::PlayerScope primary(coop::Split() ? coop::Player::One : coop::current);
        out << game::CHUDCmd::Get()->GetCurrTeam() << ' ';
    }
    if (point == Checkpoint::Training) {
        auto* lesson = ActiveLesson();
        if (!lesson) return {};
        // References held outside the DLL's LoadSave bit stream. RequireTeam
        // can have an outstanding callback, and Charlie may be on a shoulder.
        auto* patient = lesson->m_710 ? lesson->m_710->human : nullptr;
        auto* carrier = patient && patient->carrier ? patient->carrier->aiSoldier : nullptr;
        uint64_t taught = 0;
        for (int key : lesson->m_670) taught |= uint64_t(1) << key;
        out << lesson->reportTeam << ' ' << lesson->m_22c.crc << ' ' << (carrier ? carrier->name : 0)
            << ' ' << taught << ' ';
    }
    for (int team : {1, 2}) {
        const auto* inv = game::CInvenManager::Get()->GetTeamInven(team);
        for (int i = 0; i < 8; ++i) out << inv->GetQuantity(i) << ' ';
    }
    for (auto* a : game::CAIManager::Get()->AllSoldiers()) {
        if (!a->body || a->side == 1 || !(a->actorFlags & 2)) continue;
        const auto& p = a->body->curPos;
        const auto* weapon = a->human ? a->human->weapons[0] : nullptr;
        out << a->name << ' ' << p.x << ' ' << p.y << ' ' << p.z << ' ' << a->body->curAngle << ' '
            << a->body->GetIdlePosture() << ' ' << (weapon ? weapon->clip : 0) << ' ';
    }
    out << '0';
    WriteWorld(out, responder);
    return out.str();
}

bool ReadCompletedScenes(std::istream& in, std::set<uint32_t>& scenes) {
    if ((in >> std::ws).eof()) return true;  // older snapshots end at the actor terminator
    std::string tag;
    if (!(in >> tag) || tag != "Scenes") return false;
    std::set<uint32_t> parsed;
    uint32_t name;
    while (in >> name && name) parsed.insert(name);
    if (!in || !(in >> std::ws).eof()) return false;
    scenes = std::move(parsed);
    return true;
}

// ApplyRules (0x13b100) grants two billion rounds or grenades. A save
// played on without the cheat can also contain a partially spent grant.
bool ReadCheckpointInventory(std::istream& in, int (&items)[8]) {
    for (int i = 0; i < 8; ++i) {
        const int limit = i == 0 || i == 1 || i == 4 ? 2000000000 : 1000000;
        if (!(in >> items[i]) || items[i] < 0 || items[i] > limit) return false;
    }
    return true;
}

static bool RestoreCheckpoint(Checkpoint point, const std::string& data) {
    std::istringstream in(data);
    in.imbue(std::locale::classic());
    std::string version;
    int team = 0, supplies[2][8]{};
    // CHUDLoadSave::LoadSave 0x20e6b0 saves the HUD's current team, the third asset's (3) included
    if (!(in >> version >> team) || version != SnapshotVersion(point) || team < 1 || team > 3) return false;
    int reportTeam = 0;
    uint64_t taught = 0;
    uint32_t next = 0, carrier = 0;
    auto* lesson = point == Checkpoint::Training ? ActiveLesson() : nullptr;
    if (point == Checkpoint::Training && (!lesson || !(in >> reportTeam >> next >> carrier >> taught) ||
        taught >> kActCount ||
        (reportTeam != 1 && reportTeam != 2))) return false;
    for (auto& inv : supplies)
        if (!ReadCheckpointInventory(in, inv)) return false;
    struct Actor {
        game::CAISoldier* soldier;
        scene::Vec3 pos;
        float heading;
        int idle, clip;
    };
    std::vector<Actor> actors;
    uint32_t name;
    auto* ai = game::CAIManager::Get();
    while (in >> name && name) {
        Actor r{};
        for (auto* s : ai->AllSoldiers())
            if (s->name == name && s->side != 1 && s->body) r.soldier = s;
        if (!r.soldier || !(in >> r.pos.x >> r.pos.y >> r.pos.z >> r.heading >> r.idle >> r.clip) ||
            std::fabs(r.pos.x) > 1000 || std::fabs(r.pos.y) > 1000 || std::fabs(r.pos.z) > 1000 ||
            std::fabs(r.heading) > 100 || r.clip < 0 || r.clip > 10000) return false;
        for (const auto& a : actors) if (a.soldier == r.soldier) return false;
        actors.push_back(r);
    }
    if (!in) return false;
    std::set<uint32_t> scenes;
    WorldState world;
    const bool hasWorld = !(in >> std::ws).eof() && in.peek() == 'W';
    if (hasWorld) {
        if (!ReadWorld(in, world)) return false;
        // A carry idle with no patient cannot take a move order. Refuse an incomplete
        // link before changing the level. Older lesson saves have a separate helper ID.
        for (const auto& a : world.actors) {
            if (!a.hasGear || a.damageState >= 4 || a.carried) continue;
            if (lesson && !world.fireTeams[0] && carrier == a.actor->name) continue;
            if (a.gear.idle == game::IDLE_KNL_CARRY || a.gear.idle == game::IDLE_STD_CARRY) return false;
        }
        // Older worlds only included an idle for active, non-hostile civilians in the roster.
        for (auto& a : world.actors) {
            if (a.civilianIdle != game::IDLE_NONE || !dynamic_cast<game::CCivilian*>(a.actor->body)) continue;
            for (const auto& r : actors)
                if (r.soldier == a.actor && r.idle >= game::CCivilian::Stand && r.idle <= game::CCivilian::Kneel)
                    a.civilianIdle = r.idle;
        }
    } else if (!in.eof() && (point != Checkpoint::Oscar || !ReadCompletedScenes(in, scenes))) return false;
    // A mission saved with the third asset selected needs its team in the save (World16).
    if (team == 3 && point != Checkpoint::Training && world.charlie.empty()) return false;
    for (int id : {1, 2}) {
        auto* squad = ai->GetTeamFromUI(id);
        if (!squad || squad->soldiers.empty()) return false;
        for (const auto* member : squad->soldiers)
            if (std::none_of(actors.begin(), actors.end(), [member](const Actor& a) {
                    return a.soldier == member;
                })) return false;
    }
    if (lesson) {
        if (!hasWorld || !world.hasMission || world.mission.bits.size() < 34) return false;
        game::CSoldier* helper = nullptr;
        if (carrier && !world.fireTeams[0]) {  // Before World18 only the lesson recorded a carrier.
            for (const auto& actor : world.actors)
                if (actor.actor->name == carrier && actor.damageState < 4) helper = actor.actor->human;
            if (!helper || !lesson->m_710 || !lesson->m_710->human || helper == lesson->m_710->human) return false;
        }
        CScriptManager::Get()->QueueRestore([state = std::move(world), lesson, reportTeam, next, helper, team, taught] {
            lesson->m_670.clear();
            for (int i = 0; i < kActCount; ++i)
                if (taught & (uint64_t(1) << i)) lesson->m_670.push_back(i);
            lesson->RestoreReportWait(reportTeam, next);
            ApplyWorld(state);
            if (helper) {
                auto* patient = lesson->m_710->human;
                patient->carrier = helper;
                helper->carried = patient;
                patient->bodyBlendTime = 1.25f;
            }
            RestoreViews(state, team);
        });
    } else if (hasWorld || point == Checkpoint::Report) {
        CScriptManager::Get()->QueueRestore([state = std::move(world), team, point, hasWorld] {
            if (hasWorld) ApplyWorld(state);
            if (point == Checkpoint::Report)
                for (const auto& script : CScriptManager::Get()->Scripts())
                    if (auto* mission = dynamic_cast<CMissionScript*>(script.get()); mission && mission->active)
                        mission->ResumeReport(state.nextCasevacId >= 0);
            if (hasWorld) RestoreViews(state, team);
        });
    }
    CScriptManager::Get()->completedBehaviors.insert(scenes.begin(), scenes.end());
    for (const auto& r : actors) {
        auto* body = r.soldier->body;
        body->curAngle = body->requestedDir = r.heading;
        body->SetCurrPosition(r.pos);
        if (auto* s = r.soldier->human) {
            if (!s->physicsActive) s->Activate();
            if (auto* weapon = s->weapons[0]) weapon->clip = r.clip;
            const int idle = r.idle >= 0 && r.idle <= game::IDLE_KNL_SIGHT ? r.idle : game::IDLE_KNL;
            s->ClearQueue();
            s->idleReq = idle;
            s->CreateTransition(idle, idle, 0, 0, 0, 0);
        }
    }
    for (int t : {1, 2}) {
        auto* inv = game::CInvenManager::Get()->GetTeamInven(t);
        for (int i = 0; i < 8; ++i) inv->SetQuantity(i, supplies[t - 1][i]);
    }
    if (!hasWorld) RestoreViews(world, team);
    return true;
}

// Mission reports also need the objective state and the manual conditions
// already satisfied on the way to the checkpoint.
static bool RestoreReport(const std::string& data) {
    std::istringstream in(data);
    in.imbue(std::locale::classic());
    std::string header;
    if (!std::getline(in, header) || !header.starts_with("FSW-Report-1 ")) return false;
    if (in.peek() == 'F') {
        if (!RestoreCheckpoint(Checkpoint::Report, data.substr(size_t(in.tellg())))) return false;
        MMI::BootLog("Resumed report %s", header.substr(13).c_str());
        return true;
    }
    // Legacy reports stored a subset of world state before the actor list.
    std::vector<game::LevelManualTrigger> states;
    std::vector<uint32_t> goals, down;
    uint32_t id;
    bool value;
    while (in >> id && id) {
        if (!(in >> value)) return false;
        states.push_back({id, value});
    }
    while (in >> id && id) goals.push_back(id);
    while (in >> id && id) down.push_back(id);
    std::set<uint32_t> completed;
    while (in >> id && id) completed.insert(id);
    if (!(in >> std::ws) || in.eof() || !RestoreCheckpoint(Checkpoint::Report, data.substr(size_t(in.tellg()))))
        return false;
    for (auto* actor : game::CAIManager::Get()->AllSoldiers())
        if (actor->side == 1 && actor->human && std::find(down.begin(), down.end(), actor->name) != down.end())
            actor->human->Down();
    auto* sm = CScriptManager::Get();
    sm->completedBehaviors = std::move(completed);
    for (auto state : states) sm->SetManualTrigger(state.initial, state.name);
    auto* objectives = game::CObjectiveManager::Get();
    objectives->DeActivateAllObjectives();
    for (auto goal : goals) objectives->ActivateObjective(goal, false);
    MMI::BootLog("Resumed report %s", header.substr(13).c_str());
    return true;
}

// CSavePointManager +0x1c. SavePointUsed 0x2e9170 advances the ID before
// saving. A declined or failed prompt leaves it at the last successful ID.
static unsigned s_trainingSlot = 0;

static bool SaveCheckpointFor(Checkpoint point, const std::string& label, uint32_t responder) {
    // The recorded report already succeeded. Do not prompt or rewrite it during playback.
    if (MissionHandler::PlayingReplay()) return true;
    if (coop::ContinuingSolo()) return false;
    if (coop::Active() && !coop::Hosting()) {
        UIMessageBox(CalcStrCRC("menu.InGame.saving.HostSavingGameAndReplay"), 0, 0x110);
        const bool saved = coop::SyncSavepoint(false);
        UIMessageBoxClose();
        return saved;
    }
    bool saved = false;
    if (RequestCheckpointSave(point, label.empty() ? nullptr : label.c_str())) {
        UIMessageBox(CalcStrCRC("menu.InGame.saving.SavingGameAndReplay"), CalcStrCRC("menu.Globals.DontTurnOffConsole"), 0x100);
        auto* profiles = CProfileManager::Get();
        const auto chapter = point == Checkpoint::Training ? CSettings::Get()->missionIndex
                                                           : CSettings::Get()->missionIndex1000;
        CLoadSaveFile recording;
        if (CSettings::Get()->saveReplays) MissionHandler::CaptureReplay(recording, true);
        if (point == Checkpoint::Report) {
            saved = profiles->WriteReport(chapter, label, CaptureCheckpoint(point, responder), &recording);
        } else if (point == Checkpoint::Training) {
            const auto slot = std::min(s_trainingSlot + 1, CProfileManager::MaxTrainingSlot);
            saved = profiles->WriteCheckpoint(point, CaptureCheckpoint(point, responder), chapter, slot, &recording);
            if (saved) {
                s_trainingSlot = slot;
                profiles->DeleteTrainingSaves(chapter, slot);
            }
        } else {
            saved = profiles->WriteCheckpoint(point, CaptureCheckpoint(point, responder), chapter, 0, &recording);
        }
        MMI_ProcessMenu(20);
        UIMessageBoxClose();
        if (!saved) {
            UIMessageBox(CalcStrCRC("menu.Error.SaveFail"), CalcStrCRC("menu.Error.SaveFailB"), 1, DoReturn);
            ProcessMenuAndWait(true);
        }
    }
    return coop::Active() ? coop::SyncSavepoint(saved) : saved;
}

bool SaveCheckpoint(Checkpoint point, const std::string& label) {
    return SaveCheckpointFor(point, label, 0);
}

bool DevRestoreCheckpoint(Checkpoint point, const std::string& snapshot) {
    const bool restored = RestoreCheckpoint(point, snapshot);
    if (restored) MissionHandler::MarkCheckpointStart(snapshot);
    CScriptManager::Get()->RunQueuedRestore();
    return restored;
}

bool ResumeCheckpoint(Checkpoint point) {
    const int slot = SelectedReportSlot();
    if (!ConsumeCheckpointDeployment()) return false;
    const auto& start = MissionHandler::ReplayStart();
    if (!start.empty()) return slot >= 0 ? RestoreReport(start) : RestoreCheckpoint(point, start);
    if (coop::Active()) {
        const auto& stream = coop::Snapshot();
        const bool ok = slot >= 0 ? RestoreReport(stream) : RestoreCheckpoint(point, stream);
        if (ok) {
            MissionHandler::MarkCheckpointStart(stream);
            coop::Restored();
            MMI::BootLog("Co-op restored %zu bytes for team %d", stream.size(), coop::DefaultTeam());
        }
        return ok;
    }
    // CLoadSaveFile::Open 0x1a9478: a save point that cannot be read shows menu.Error.LoadFail / LoadFailB with
    // Retry / Cancel (0x6c); Retry reads it again. Cancel goes on without it: the mission starts from its beginning,
    // as CSettings::LoadSavedGame 0x176358 starts it (save type 0) when the saved file cannot be selected.
    for (;;) {
        const auto chapter = point == Checkpoint::Training ? CSettings::Get()->missionIndex
                                                           : CSettings::Get()->missionIndex1000;
        auto* profiles = CProfileManager::Get();
        if (point == Checkpoint::Training) s_trainingSlot = std::max(0, profiles->LastTrainingSave(chapter));
        const auto snapshot = profiles->ReadCheckpoint(slot >= 0 ? Checkpoint::Report : point, chapter,
            slot >= 0 ? unsigned(slot) : point == Checkpoint::Training ? s_trainingSlot : 0);
        if (slot >= 0 ? RestoreReport(snapshot) : RestoreCheckpoint(point, snapshot)) {
            MissionHandler::MarkCheckpointStart(snapshot);
            return true;
        }
        MMI::BootLog("checkpoint: the save point (%zu bytes) cannot be restored: LoadFail", snapshot.size());
        UIMessageBox(CalcStrCRC("menu.Error.LoadFail"), CalcStrCRC("menu.Error.LoadFailB"), 0x6c, DoRetry, DoReturn);
        ProcessMenuAndWait(true);
        UIMessageBoxClose();
        if (!Retry || Waiting) return false;  // Cancel (or the platform stopped while it waited)
    }
}

namespace {
constexpr uint32_t kAlphaTeam = 0x61404271, kBravoTeam = 0x65815fc6;

struct SavePoint {
    CScript* owner = nullptr;
    uint32_t box = 0;
    Checkpoint point = Checkpoint::Kilo;
    std::string label;
    int state = 0;      // +0x18 (0 waiting, 1 asked, 2 both teams called, 3 answered, 4 refused; 5 declined here)
    float time = 0;     // since the last "both teams" call
    bool inside = false;
};
std::vector<std::unique_ptr<SavePoint>> s_savePoints;
// 0x2e8ce8 leaves the old records registered, but only one watch can prompt.
SavePoint* s_enabledPoint = nullptr;

void SetEnabledPoint(SavePoint* point) {
    s_enabledPoint = point;
    game::CMovementCursor::MissionAreas()->SetSavePoint(point ? point->box : 0);
}

}  // namespace

// ProximityTest 0x2e43b0 calls slot 12 (GetFeetPos) on both deep rosters.
// The root rosters here already include buddy-team members.
bool SavePointInRange(uint32_t box) {
    const auto* trigger = CScriptManager::Get()->GetTriggerBox(box);
    if (!trigger) return false;
    const auto centre = trigger->transform.Translation();
    auto* ai = game::CAIManager::Get();
    for (const auto crc : {kAlphaTeam, kBravoTeam}) {
        const auto* team = ai->GetTeamByCRC(crc);
        if (!team) continue;
        for (const auto* s : team->soldiers) {
            const auto d = s->GetFeetPos() - centre;
            if (std::sqrt(scene::Dot(d, d)) > 15.0f) return false;
        }
    }
    return true;
}

namespace {
bool TeamMoving(const game::CAITeam* team) {
    return team && std::any_of(team->soldiers.begin(), team->soldiers.end(),
                               [](const game::CAISoldier* s) { return s->human && s->human->IsMoving(); });
}

void Play(game::CAITeam* team, const char* scene) {
    // OnSavePoint 0x2e4600 queues its prompts behind any current exchange.
    if (team && team->leader)
        game::CCinematicManager::Get()->StartCinematic(team->leader, CalcStrCRC(scene), false, false,
                                                       nullptr, 1.0f, false, true);
}

// Only the direct answer (state 3) records a responder. After a refusal
// (state 4) the original queues the save without another radio exchange.
void SaveAndReload(SavePoint& sp, game::CAITeam* team) {
    SetEnabledPoint(nullptr);
    auto* responder = sp.state == 3 ? team->leader : nullptr;
    if (responder) QueueSaveReply(sp.owner, responder);
    const bool saved = (sp.point != Checkpoint::Report || CurrentChapterUnlocked()) &&
                       SaveCheckpointFor(sp.point, sp.label, responder ? responder->name : 0);
    MMI::BootLog("CMissionScript::OnSavePoint: %s %s", sp.label.empty() ? "point" : sp.label.c_str(),
                 saved ? "saved" : "not saved");
    if (!saved) {
        // a declined or failed save keeps the point for the next visit (OnExitSavePoint resets the state)
        sp.state = 5;
        SetEnabledPoint(&sp);
        return;
    }
    if (MissionHandler::PlayingReplay()) return;
    int slot = -1;
    if (sp.point == Checkpoint::Report) {
        const auto names = CProfileManager::Get()->ReportLabels(CSettings::Get()->missionIndex1000);
        slot = int(std::find(names.begin(), names.end(), sp.label) - names.begin());
    }
    // A reboot discards the action with the mission. ApplyWorld rebuilds
    // it from the snapshot. Otherwise the live action is still pending.
    ReloadFromSavePoint(slot, sp.point);
}

// OnSavePoint 0x2e4600 for one point while its box holds a soldier (the action stays: it runs every tick)
int UpdateSavePoint(SavePoint& sp, const CBoxTrigger& box, float dt) {
    auto* scripts = CScriptManager::Get();
    if (s_enabledPoint != &sp || scripts->aidDisabled) return 1;
    auto* team = game::CAIManager::Get()->GetTeamFromUI(box.enteredTeam);
    if (!team) return 1;
    const int ready = IsReadyToSave();
    if (ready == 4) return 1;
    const bool near = SavePointInRange(sp.box);
    const bool moving = TeamMoving(team);
    switch (sp.state) {
    case 2:
        sp.time += dt;
        if (!near) {
            if (sp.time > 30.0f && !moving) {
                Play(team, "S_BothTeamsSave");
                sp.time = 0;
            }
            break;
        }
        [[fallthrough]];
    case 0:
        if (moving) break;
        if (!near) {
            sp.state = 2;
            sp.time = 0;
            Play(team, "S_BothTeamsSave");
            break;
        }
        sp.state = 1;
        MMI::BootLog("CMissionScript::OnSavePoint: %08x asks to save", team->crc);
        Play(team, "S_SaveReportRequest");
        scripts->CreateScriptAction(sp.owner, ActionCRC("CMissionScript::OnRequestedSave"), [] {
            // 0x2e4eb8 looks up the enabled point when the dialogue ends.
            if (!CScriptManager::Get()->aidDisabled && s_enabledPoint && s_enabledPoint->state == 1)
                s_enabledPoint->state = 3;
            return 0;
        }, CreateTrigger<CCinematicTrigger>(0u));
        break;
    case 3:
        if (ready == 5 && near) {
            SaveAndReload(sp, team);
            break;
        }
        if (moving) break;
        MMI::BootLog("CMissionScript::OnSavePoint: not ready (%d)", ready);
        Play(team, ready == 1 ? "S_SaveReportNoAlpha" : ready == 2 ? "S_SaveReportNoBravo" :
                   ready == 3 ? "S_SaveReportNoEnemy" : "S_SaveReportNoWait");
        sp.state = 4;
        break;
    case 4:
        if (ready == 5 && near) SaveAndReload(sp, team);
        break;
    default:
        break;
    }
    return 1;
}
// The save point's two box actions (OnSavePoint while the box holds a soldier, OnExitSavePoint once it is empty) run
// every tick in the original; here an expression the script manager updates every tick carries them.
class CSavePointWatch final : public CExpression {
public:
    CSavePointWatch(SavePoint* point) : sp(point), box(point->box) {}
    const char* Name() const override { return "CSavePointWatch"; }
    bool Update(float dt) override {
        if (box.Update(dt)) {
            sp->inside = true;
            UpdateSavePoint(*sp, box, dt);
        } else if (sp->inside) {
            sp->inside = false;
            if (sp == s_enabledPoint) sp->state = 0;  // OnExitSavePoint 0x2e4e08
        }
        return false;
    }
private:
    SavePoint* sp;
    CBoxTrigger box;
};
}  // namespace

int IsReadyToSave() {
    // CScriptManager +0xe0 (OnLose / OnNoAid ran): never
    if (CScriptManager::Get()->aidDisabled) return 0;
    // CheckCinematicState (+0x51 bit 0): nothing playing
    if (!game::CCinematicManager::Get()->IsDone()) return 0;
    int ready = 5;
    auto lower = [&](int r) {
        if (r < ready) ready = r;
    };
    // CHUDLoadSave::IsReadyToSave 0x20e648: not while the HUD is cineractive (CHUDCmd +0x114 bit 12), and only
    // from the main or the blend camera (CCameraManagerImp::GetActiveCamID 1 or 10)
    if (const auto* hud = game::CHUDCmd::Get(); hud && (hud->flags & 0x1000)) return 0;
    if (const auto* cm = game::CCameraManager::Get(); cm && cm->Active() != game::kCamMain &&
                                                      cm->Active() != game::kCamBlend)
        return 0;
    // CMissionScript::IsReadyToSave 0x2e2e18: not while a casualty waits for aid (+0x188, OnNeedAid .. OnAided)
    for (const auto& script : CScriptManager::Get()->Scripts())
        if (const auto* mission = dynamic_cast<const CMissionScript*>(script.get()); mission && mission->NeedsAid())
            return 0;
    // CAIActor::IsReadyToSave 0x28fb58: an unfinished action other than a move or fire stops the save, a move delays it
    auto actions = [&](const std::vector<game::CAIAction*>& list) {
        int r = 5;
        for (const auto* a : list) {
            if (a->Finished()) continue;
            if (a->IsMove()) r = 4;
            else if (!a->IsFire()) return 0;
        }
        return r;
    };
    auto* ai = game::CAIManager::Get();
    for (const auto crc : {kAlphaTeam, kBravoTeam}) {
        auto* team = ai->GetTeamByCRC(crc);
        if (!team) continue;
        lower(actions(ai->TeamActions(*team)));
        for (auto* s : team->soldiers) {
            // CAISoldier::IsReadyToSave 0x24d2c0: an inactive body (CCFSoldierPhysics +0x120) or one that is out
            if (!s->human || !s->human->physicsActive || s->IsDeadOrKnockedOut()) continue;
            if (s->threatTracker.ChooseThreat()) {
                lower(crc == kAlphaTeam ? 1 : 2);
                continue;
            }
            // CRulesManager::ReadyToSave 0x19d810: the opposite of UnderFire 0x19d558
            if (s->IsUnderFire()) return 0;
            const int r = actions(s->actions);
            if (r == 0) return 0;
            // CAIOrator::Busy(gp 0x70ed24 = FLT_MAX): speaking or gesturing at any priority
            if (const auto* orator = game::CAIOratorManager::Get()->Find(s); orator && orator->Busy(FLT_MAX))
                lower(4);
            else lower(r);
        }
    }
    return ready;
}

// CSavePointManager +0x28: set by DisableSavePoints 0x2e9568 for the rest of the mission; AddSavePoint 0x2e8bb8 then
// adds nothing
static bool s_savePointsDisabled = false;

void RegisterSavePoint(CScript* owner, uint32_t box, Checkpoint point, const std::string& label) {
    // RegisterSavePoint 0x2e4fe0 skips Iron. AddSavePoint 0x2e8bb8 checks
    // the box before deactivation, even for a disabled or renamed point.
    if (s_savePointsDisabled || game::CRulesManager::CurrentDifficulty() == game::CRulesManager::Difficulty::iron)
        return;
    for (const auto& sp : s_savePoints)
        if (sp->box == box) return;
    auto sp = std::make_unique<SavePoint>();
    sp->owner = owner;
    sp->box = box;
    sp->point = point;
    sp->label = label;
    auto* raw = sp.get();
    s_savePoints.push_back(std::move(sp));
    SetEnabledPoint(raw);
    // CSavePoint::Enable 0x2e80e0 queues the announcement on Alpha's leader.
    game::CCinematicManager::Get()->StartCinematic(FindCharacterByRole(4, kAlphaTeam),
        CalcStrCRC("G_SaveAvailable"), false, false, nullptr, 1.0f, false, true);
    // the action never runs: its condition is the watch, which the script manager updates every tick
    CScriptManager::Get()->CreateScriptAction(owner, ActionCRC("CMissionScript::OnSavePoint"), [] { return 0; },
                                              CreateTrigger<CSavePointWatch>(raw));
}

void DisableSavePoint(uint32_t box) {
    if (s_enabledPoint && s_enabledPoint->box == box) SetEnabledPoint(nullptr);
}

void ResetSavePoints() {
    s_trainingSlot = 0;
    if (s_enabledPoint) SetEnabledPoint(nullptr);
    s_savePoints.clear();
    s_savePointsDisabled = false;
}

// CSavePointManager::DisableSavePoints 0x2e9568: RemoveAllSavePoints, no current point, +0x28 set
void DisableSavePoints() {
    SetEnabledPoint(nullptr);
    s_savePointsDisabled = true;
}

}  // namespace fsw::script
