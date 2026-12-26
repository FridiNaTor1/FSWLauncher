#include "game/dev_orders.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <typeinfo>

#include "game/ai.h"
#include "game/ai_actions.h"
#include "game/ai_fire.h"
#include "game/camera.h"
#include "game/cinematic.h"
#include "game/movement_cursor.h"
#include "game/hud_cmd.h"
#include "game/inven.h"
#include "game/objects.h"
#include "game/target_cursor.h"
#include "game/weapon.h"
#include "game/players.h"
#include "interface/crc.h"
#include "network/session.h"
#include "network/team_order.h"
#include "mmi/system.h"
#include "scene/det_math.h"
#include "script/script.h"

namespace fsw::game {

namespace {
std::vector<std::string> Split(const std::string& s, char c) {
    std::vector<std::string> r;
    size_t a = 0;
    for (;;) {
        const size_t b = s.find(c, a);
        r.push_back(s.substr(a, b == std::string::npos ? std::string::npos : b - a));
        if (b == std::string::npos) break;
        a = b + 1;
    }
    return r;
}
bool Int(const std::string& s, int* v) {
    char* e = nullptr;
    const long x = std::strtol(s.c_str(), &e, 10);
    if (s.empty() || *e) return false;
    *v = int(x);
    return true;
}
bool Floats(const std::string& s, float* v, int n) {
    const auto p = Split(s, ',');
    if (int(p.size()) != n) return false;
    for (int i = 0; i < n; ++i) {
        char* e = nullptr;
        v[i] = std::strtof(p[size_t(i)].c_str(), &e);
        if (p[size_t(i)].empty() || *e) return false;
    }
    return true;
}
}  // namespace

bool ParseDevOrders(const char* spec, std::vector<DevOrder>* out) {
    if (!spec) return false;
    std::vector<DevOrder> r;
    for (const std::string& o : Split(spec, ';')) {
        if (o.empty()) continue;
        const auto f = Split(o, ':');
        if (f.size() != 6 && f.size() != 7) return false;
        DevOrder d;
        float dir[2];
        if (!Int(f[0], &d.tick) || !Int(f[1], &d.soldier) || !Int(f[2], &d.move) || !Int(f[3], &d.idle) ||
            !Floats(f[4], dir, 2))
            return false;
        if (d.tick < 0 || d.soldier < 0 || d.move < 0 || d.move >= MOVE_COUNT || d.idle < IDLE_NONE ||
            d.idle >= IDLE_COUNT)
            return false;
        d.dx = dir[0], d.dz = dir[1];
        for (const std::string& p : Split(f[5], '/')) {
            float v[3];
            if (!Floats(p, v, 3)) return false;
            d.points.push_back({v[0], v[1], v[2]});
        }
        if (f.size() == 7) {
            if (f[6] != "short") return false;
            d.shortMove = true;
        }
        r.push_back(std::move(d));
    }
    out->insert(out->end(), r.begin(), r.end());
    return true;
}

int ApplyDevOrders(GameSimWorld& sim, const std::vector<DevOrder>& orders, int tick) {
    int given = 0;
    for (const DevOrder& d : orders) {
        if (d.tick != tick) continue;
        int i = 0;
        CSoldier* s = nullptr;
        for (auto& o : sim.objects) {
            auto* h = dynamic_cast<CHuman*>(o.get());
            if (!h) continue;
            if (i++ == d.soldier) {
                s = dynamic_cast<CSoldier*>(h);
                break;
            }
        }
        if (!s || !s->tables) {
            std::fprintf(stderr, "FSW_DEV_ORDERS: human %d is not a soldier\n", d.soldier);
            continue;
        }
        // Match CAISoldierMoveAction::Setup (0x260e58) when the replay
        // reaches a path before the casualty has been handed over. The
        // kneeling carry posture has no parent for a normal run transition.
        const bool carrying = s->carried && !s->dropping;
        given += s->SetPath(d.points, carrying ? MOVE_CARRY : d.move, carrying ? IDLE_KNL_CARRY : d.idle,
                            {d.dx, 0.0f, d.dz}, d.shortMove) ? 1 : 0;
    }
    return given;
}

// a script name, or 0x and the soldier's name CRC (as `where` prints it)
static CAISoldier* FindDevSoldier(const std::string& name) {
    if (name.size() > 2 && name[0] == '0' && name[1] == 'x') {
        const auto crc = uint32_t(std::strtoul(name.c_str() + 2, nullptr, 16));
        for (auto* s : CAIManager::Get()->AllSoldiers())
            if (s->name == crc) return s;
        return nullptr;
    }
    return script::FindEntityByName(name.c_str());
}

bool ParseDevTeamOrders(const char* spec, std::vector<DevTeamOrder>* out) {
    if (!spec) return false;
    std::vector<DevTeamOrder> r;
    for (const std::string& o : Split(spec, ';')) {
        if (o.empty()) continue;
        const auto f = Split(o, ':');
        DevTeamOrder d;
        if (f.size() < 2 || !Int(f[0], &d.tick) || d.tick < 0) return false;
        float p[3];
        if (f[1] == "move" && f.size() == 4 && Int(f[2], &d.team) && Floats(f[3], p, 3)) {
            d.kind = DevTeamOrder::Move;
            d.pos = {p[0], p[1], p[2]};
        } else if (f[1] == "pickup" && f.size() == 4 && Int(f[2], &d.team)) {
            d.kind = DevTeamOrder::Pickup;
            d.name = f[3];
        } else if ((f[1] == "ko" || f[1] == "kill") && f.size() == 3) {
            d.kind = DevTeamOrder::KnockOut;
            d.count = f[1] == "kill" ? 6 : 4;
            d.name = f[2];
        } else if (f[1] == "ammo" && (f.size() == 4 || (f.size() == 5 && Int(f[4], &d.role))) && Int(f[2], &d.team) &&
                   Int(f[3], &d.count)) {
            d.kind = DevTeamOrder::Ammo;
        } else if (f[1] == "fire" && f.size() == 5 && Int(f[2], &d.team) && Int(f[3], &d.count) &&
                   Floats(f[4], p, 3)) {
            d.kind = DevTeamOrder::Fire;
            d.pos = {p[0], p[1], p[2]};
        } else if (f[1] == "launch" && f.size() == 4 && Int(f[2], &d.team) && Floats(f[3], p, 3)) {
            d.kind = DevTeamOrder::Launch;
            d.pos = {p[0], p[1], p[2]};
        } else if (f[1] == "cancel" && f.size() == 3 && Int(f[2], &d.team)) {
            d.kind = DevTeamOrder::Cancel;
        } else if (f[1] == "view" && f.size() == 3 && Int(f[2], &d.team)) {
            d.kind = DevTeamOrder::View;
        } else if (f[1] == "cover" && f.size() == 3 && Int(f[2], &d.team)) {
            d.kind = DevTeamOrder::Cover;
        } else if (f[1] == "fallback" && f.size() == 4 && Int(f[2], &d.team) && Floats(f[3], p, 3)) {
            d.kind = DevTeamOrder::Fallback;
            d.pos = {p[0], p[1], p[2]};
        } else if (f[1] == "grenade" && f.size() == 7 && Int(f[2], &d.team) && Int(f[3], &d.role) &&
                   Int(f[4], &d.count) && Floats(f[5], &d.yaw, 1) && Floats(f[6], &d.power, 1)) {
            d.kind = DevTeamOrder::Grenade;
        } else if (f[1] == "bound" && f.size() == 6 && Int(f[2], &d.team) && Int(f[3], &d.count) &&
                   Floats(f[4], p, 3)) {
            d.kind = DevTeamOrder::Bound;
            d.pos = {p[0], p[1], p[2]};
            if (!Floats(f[5], p, 3)) return false;
            d.target = {p[0], p[1], p[2]};
        } else if (f[1] == "warp" && f.size() == 4 && Int(f[2], &d.team) && Floats(f[3], p, 3)) {
            d.kind = DevTeamOrder::Warp;
            d.pos = {p[0], p[1], p[2]};
        } else if (f[1] == "support" && f.size() == 3 && Int(f[2], &d.team)) {
            d.kind = DevTeamOrder::Support;
        } else if (f[1] == "vkill" && f.size() == 3 && !f[2].empty()) {
            d.kind = DevTeamOrder::VehicleKill;
            d.name = f[2];
        } else if (f[1] == "vhit" && f.size() == 3 && !f[2].empty()) {
            d.kind = DevTeamOrder::VehicleHit;
            d.name = f[2];
        } else if (f[1] == "set" && f.size() == 3 && !f[2].empty()) {
            d.kind = DevTeamOrder::Set;
            d.name = f[2];
        } else if (f[1] == "where" && f.size() == 2) {
            d.kind = DevTeamOrder::Where;
        } else if (f[1] == "who" && f.size() == 2) {
            d.kind = DevTeamOrder::Who;
        } else if (f[1] == "cam" && f.size() == 2) {
            d.kind = DevTeamOrder::Cam;
        } else {
            return false;
        }
        r.push_back(d);
    }
    *out = std::move(r);
    return true;
}

namespace {
// The targeting box the HUD's cursor gives (its origin beside the leader's head, the cone of its kind: 0 fire, 2 a
// bounding move's target, 7 the launcher), aimed at the point. The cone is the fire sector: without one a team fires
// at everybody it sees, also at friends behind it.
CTargetBoxInfo DevAimBox(const CAISoldier& viewer, scene::Vec3 at, int kind) {
    CTargetCursor cursor;
    cursor.kind = kind;
    cursor.eye = cursor.origin = SoldierEyePos(&viewer);
    for (int pass = 0; pass < 2; ++pass) {
        const auto to = at - cursor.origin;
        cursor.yaw = scene::det::Atan2(to.z, to.x);
        cursor.pitch = scene::det::Atan2(to.y, scene::det::Hypot(to.x, to.z));
        if (!pass) cursor.DetermineSideOffset();
        cursor.UpdateMat();
    }
    cursor.UpdateTargetBoxInfo();
    cursor.box.viewerPos = viewer.GetWorldPos();
    return cursor.box;
}

// In a co-op session the HUD queues its orders (coop::Queue) for the turn both machines run them in; a team the
// local player does not command would end the session (Dispatch rejects it), so it is skipped here.
bool DevQueued(int tick, int team) {
    if (!coop::QueuedOrders()) return false;
    if (!coop::CanCommand(team))
        MMI::BootLog("FSW_DEV_TEAMORDERS: t=%d team %d is the partner's, order skipped", tick, team);
    return true;
}
}  // namespace

void ApplyDevTeamOrders(const std::vector<DevTeamOrder>& orders, int tick) {
    auto* ai = CAIManager::Get();
    for (const auto& d : orders) {
        if (d.tick != tick) continue;
        switch (d.kind) {
        case DevTeamOrder::Move: {
            MCommandOrder m;
            m.team = d.team;
            m.pos = d.pos;
            if (!DevQueued(tick, d.team)) ai->HandleCommandOrder(m);
            else if (coop::CanCommand(d.team)) coop::Queue(coop::Encode(m));
            MMI::BootLog("FSW_DEV_TEAMORDERS: t=%d move team %d to %.2f %.2f %.2f", tick, d.team, d.pos.x, d.pos.y,
                         d.pos.z);
            break;
        }
        case DevTeamOrder::Pickup: {
            auto* casualty = FindDevSoldier(d.name);
            MCommandOrder m;
            m.special = true;
            m.team = d.team;
            m.interaction = casualty;
            if (casualty) m.pos = casualty->GetWorldPos();
            if (casualty && !DevQueued(tick, d.team)) ai->HandleCommandOrder(m);
            else if (casualty && coop::CanCommand(d.team)) coop::Queue(coop::Encode(m));
            MMI::BootLog("FSW_DEV_TEAMORDERS: t=%d pickup %s by team %d%s", tick, d.name.c_str(), d.team,
                         casualty ? "" : " (not found)");
            break;
        }
        case DevTeamOrder::KnockOut:
            if (auto* s = FindDevSoldier(d.name)) s->QueueDamageState(d.count);
            MMI::BootLog("FSW_DEV_TEAMORDERS: t=%d %s %s", tick, d.count == 6 ? "kill" : "knock out", d.name.c_str());
            break;
        case DevTeamOrder::Ammo:
            if (auto* inven = CInvenManager::Get()->GetTeamInven(d.team)) inven->SetQuantity(d.role, d.count);
            if (!d.role) MMI::BootLog("FSW_DEV_TEAMORDERS: t=%d team %d rounds %d", tick, d.team, d.count);
            break;
        case DevTeamOrder::Fire: {
            auto* team = ai->GetTeamFromUI(d.team);
            if (!team || !team->leader) break;
            MFireOrder m;
            m.type = d.count;
            m.team = d.team;
            m.box = DevAimBox(*team->leader, d.pos, 0);
            if (!DevQueued(tick, d.team)) ai->HandleFireOrder(m);
            else if (coop::CanCommand(d.team)) coop::Queue(coop::Encode(m));
            MMI::BootLog("FSW_DEV_TEAMORDERS: t=%d fire type %d team %d at %.2f %.2f %.2f", tick, m.type, d.team,
                         d.pos.x, d.pos.y, d.pos.z);
            break;
        }
        case DevTeamOrder::Launch: {
            // CHUDGrenadeState::HandleButton, the confirmed M203 aim
            auto* team = ai->GetTeamFromUI(d.team);
            CAISoldier* shooter = nullptr;
            if (team)
                for (auto* s : team->soldiers)
                    if (s->role == 2 && !s->IsDeadOrKnockedOut()) shooter = s;
            if (!shooter || !CInvenManager::Get()->GetTeamInven(d.team)->GetQuantity(4)) {
                MMI::BootLog("FSW_DEV_TEAMORDERS: t=%d launch team %d: no grenadier or no grenade", tick, d.team);
                break;
            }
            const auto box = DevAimBox(*shooter, d.pos, 7);
            const auto point = GenerateTargetPointFromRay(box.pos, box.dir, nullptr, true, true, 100.0f);
            bool given = true;
            if (!DevQueued(tick, d.team)) given = ai->HandleSoldierFireOrder(*shooter, point, box.cosine);
            else if (coop::CanCommand(d.team)) coop::Queue(coop::Encode(coop::SoldierOrder::Special, shooter->name, box));
            MMI::BootLog("FSW_DEV_TEAMORDERS: t=%d launch team %d at %.2f %.2f %.2f%s", tick, d.team, point.x, point.y,
                         point.z, given ? "" : ", refused");
            break;
        }
        case DevTeamOrder::Cancel:
            // the HUD's cancel press for the team (CHUDTeamState::ProcessCancel)
            if (auto* hud = CHUDCmd::Get(); hud && hud->state) {
                if (hud->GetCurrTeam() != d.team) hud->SwitchTeams(d.team, true);
                MMI::BootLog("FSW_DEV_TEAMORDERS: t=%d cancel team %d (flags %x)", tick, d.team,
                             hud->teamFlags[d.team & 3]);
                hud->state->HandleButton(*hud, 1, 10);
            }
            break;
        case DevTeamOrder::View:
            if (auto* hud = CHUDCmd::Get(); hud && hud->state && hud->GetCurrTeam() != d.team) hud->SwitchTeams(d.team, true);
            break;
        case DevTeamOrder::Bound: {
            // the movement cursor with the target cursor's box (CHUDCmd::SendMoveOrder's bound case)
            auto* team = ai->GetTeamFromUI(d.team);
            if (!team || !team->leader) break;
            MCommandOrder m;
            m.team = d.team;
            m.fast = false;
            m.pos = d.pos;
            m.target = {DevAimBox(*team->leader, d.target, 2), d.count == 1};
            if (!DevQueued(tick, d.team)) ai->HandleCommandOrder(m);
            else if (coop::CanCommand(d.team)) coop::Queue(coop::Encode(m));
            MMI::BootLog("FSW_DEV_TEAMORDERS: t=%d bound team %d to %.2f %.2f %.2f %s %.2f %.2f %.2f", tick, d.team,
                         d.pos.x, d.pos.y, d.pos.z, d.count == 1 ? "suppressing" : "covering", d.target.x, d.target.y,
                         d.target.z);
            break;
        }
        case DevTeamOrder::Cover:
            // the held Circle (CHUDCmd::SendTeamTakeCover -> MTakeCoverOrder)
            if (!DevQueued(tick, d.team)) ai->HandleTakeCoverOrder(d.team);
            else if (coop::CanCommand(d.team)) coop::Queue(coop::Encode(coop::TeamOrder::Cover, d.team));
            MMI::BootLog("FSW_DEV_TEAMORDERS: t=%d take cover team %d", tick, d.team);
            break;
        case DevTeamOrder::Fallback:
            if (!DevQueued(tick, d.team)) ai->HandleFallbackOrder(d.team, d.pos);
            else if (coop::CanCommand(d.team)) coop::Queue(coop::EncodeFallback(d.team, d.pos));
            MMI::BootLog("FSW_DEV_TEAMORDERS: t=%d fall back team %d along %.2f %.2f %.2f", tick, d.team, d.pos.x,
                         d.pos.y, d.pos.z);
            break;
        case DevTeamOrder::Grenade: {
            auto* team = ai->GetTeamFromUI(d.team);
            CAISoldier* thrower = nullptr;
            if (team)
                for (auto* s : team->soldiers)
                    if (s->role == d.role) thrower = s;
            if (!thrower || !thrower->human) {
                MMI::BootLog("FSW_DEV_TEAMORDERS: t=%d grenade team %d role %d: no thrower", tick, d.team, d.role);
                break;
            }
            // (CHUDCmd::IsOKToOpenGrenadeCursor 0x1f6820: no order while a man of the team is ducking from a grenade. The
            // order's handler does not look, and a thrower who is ducking himself would then wait for ever.)
            if (ai->IsBusyAtomic(*team)) {
                MMI::BootLog("FSW_DEV_TEAMORDERS: t=%d grenade team %d role %d: the team is busy", tick, d.team, d.role);
                break;
            }
            CGrenadeCursor cursor;
            cursor.item = d.count;
            cursor.yaw = d.yaw;
            cursor.power = d.power;
            cursor.tossSlot = -1;  // (Open's TossOffset without opening the HUD's cursor: CalcPath takes the slot's)
            cursor.Update(*thrower, 0);
            if (cursor.count < 2) break;
            bool given = true;
            if (!DevQueued(tick, d.team))
                given = ai->HandleGrenadeOrder(*thrower, cursor.points[1], cursor.item, cursor.tossSlot,
                                               cursor.velocity);
            else if (coop::CanCommand(d.team)) coop::Queue(coop::Encode(*thrower, cursor, cursor.item));
            // the packet's side code (+0x38: the cursor's +0x378, 1 / 2 for the leaning throws) and high-toss bool
            // (+0x1c, the cursor's +0x374)
            const int code = cursor.tossSlot == 6 ? 1 : cursor.tossSlot == 7 ? 2 : 0;
            const auto& a = cursor.points[1];
            const auto& v = cursor.velocity;
            const auto& e = cursor.points[cursor.count - 1];
            MMI::BootLog("FSW_DEV_TEAMORDERS: t=%d grenade %d:%d:%d:%d:%d:%.4f,%.4f,%.4f:%.4f,%.4f,%.4f:%.4f,%.4f,%.4f "
                         "(%08x slot %d%s)",
                         tick, d.team, d.role, cursor.item, code, int(cursor.highToss), a.x, a.y, a.z, v.x, v.y, v.z,
                         e.x, e.y, e.z, thrower->name, cursor.tossSlot, given ? "" : ", refused");
            break;
        }
        case DevTeamOrder::Set: {
            const int n = script::CScriptManager::Get()->SetManualTrigger(true, CalcStrCRC(d.name.c_str()));
            MMI::BootLog("FSW_DEV_TEAMORDERS: t=%d set %s (%d manual triggers)", tick, d.name.c_str(), n);
            break;
        }
        case DevTeamOrder::Support: {
            // the indirect fire call CHUDCmd makes for the team (support command confirmed at a valid target)
            auto* team = ai->GetTeamFromUI(d.team);
            auto* areas = CMovementCursor::MissionAreas();
            if (!team || !areas) break;
            areas->supportCaller = team->crc;
            areas->supportRequested = true;
            areas->supportAvailable = false;
            MMI::BootLog("FSW_DEV_TEAMORDERS: t=%d support call team %d", tick, d.team);
            break;
        }
        case DevTeamOrder::VehicleKill: {
            auto* car = dynamic_cast<CVehicle*>(CPropManager::Get()->FindGenericProp(CalcStrCRC(d.name.c_str())));
            if (car) car->Kill();
            MMI::BootLog("FSW_DEV_TEAMORDERS: t=%d vkill %s%s", tick, d.name.c_str(), car ? "" : " (not found)");
            break;
        }
        case DevTeamOrder::VehicleHit: {
            auto* car = dynamic_cast<CVehicle*>(CPropManager::Get()->FindGenericProp(CalcStrCRC(d.name.c_str())));
            if (car && (car->damageMask & 4)) ++car->artilleryHits;  // (InflictDamage's explosion of type 4 and up)
            MMI::BootLog("FSW_DEV_TEAMORDERS: t=%d vhit %s%s", tick, d.name.c_str(),
                         !car ? " (not found)" : (car->damageMask & 4) ? "" : " (no artillery damage)");
            break;
        }
        case DevTeamOrder::Warp: {
            auto* team = ai->GetTeamFromUI(d.team);
            if (!team) break;
            float dx = 0;
            for (auto* s : team->soldiers) {
                if (!s->body) continue;
                s->body->SetCurrPosition(d.pos + scene::Vec3{dx, 0, 0});
                dx += 1.0f;
            }
            MMI::BootLog("FSW_DEV_TEAMORDERS: t=%d warp team %d to %.2f %.2f %.2f", tick, d.team, d.pos.x, d.pos.y,
                         d.pos.z);
            break;
        }
        case DevTeamOrder::Where:
            for (int ui : {1, 2}) {
                auto* team = ai->GetTeamFromUI(ui);
                if (!team) continue;
                for (auto* s : team->soldiers) {
                    const auto p = s->GetWorldPos();
                    const auto* gun = s->human ? s->human->weapons[0] : nullptr;
                    MMI::BootLog("FSW_DEV_TEAMORDERS: t=%d team %d role %d %08x at %.2f %.2f %.2f state %d clip %d idle %d",
                                 tick, ui, s->role, s->name, p.x, p.y, p.z, s->body ? s->body->bodyState : -1,
                                 gun ? gun->clip : -1, s->human ? s->human->GetIdlePosture() : -1);
                }
                if (auto* inven = CInvenManager::Get()->GetTeamInven(ui))
                    MMI::BootLog("FSW_DEV_TEAMORDERS: t=%d team %d rounds %d", tick, ui, inven->GetQuantity(0));
            }
            // the ragdolls and the weapons on the ground
            for (auto* s : ai->AllSoldiers()) {
                auto* h = s->human;
                if (!h) continue;
                if (h->RagdollActive())
                    MMI::BootLog("FSW_DEV_TEAMORDERS: t=%d %08x body at %.2f %.2f %.2f", tick, s->name, h->lodPos.x,
                                 h->lodPos.y, h->lodPos.z);
                const auto* gun = h->weapons[0];
                if (gun && gun->dropped && !gun->droppedBody.motion.empty()) {
                    const auto w = gun->droppedBody.motion.front().world.Translation();
                    MMI::BootLog("FSW_DEV_TEAMORDERS: t=%d %08x weapon on the ground at %.3f %.3f %.3f (%s)",
                                 tick, s->name, w.x, w.y, w.z, gun->droppedBody.Sleeping() ? "asleep" : "awake");
                }
            }
            break;
        case DevTeamOrder::Who:
            // every soldier: side, damage state, position and threat contacts (name:lost/timeLeft)
            for (auto* s : ai->AllSoldiers()) {
                const auto p = s->GetWorldPos();
                std::string contacts;
                for (const auto& c : s->threatTracker.Contacts()) {
                    char b[64];
                    std::snprintf(b, sizeof b, "%s%08x:%d%d:%.4g", contacts.empty() ? "" : ",",
                                  c.target ? c.target->name : 0u, c.lost ? 1 : 0, c.timeLeft > 0 ? 1 : 0, c.rating);
                    contacts += b;
                }
                // the actor's actions (CAIActor +0x20), as combatcap.py lists the original's by vtable
                std::string actions;
                for (const auto* a : s->actions) {
                    const char* n = typeid(*a).name();
                    while (*n >= '0' && *n <= '9') ++n;
                    actions += actions.empty() ? n : std::string(",") + n;
                }
                const auto aim = s->human ? s->human->BurstAim() : scene::Vec3{};
                // the team pool's assignment (combatcap.py --assignments' A line)
                const auto* assigned = s->ActiveTeam() ? s->ActiveTeam()->threatPool.GetAssignedThreat(*s) : nullptr;
                contacts += assigned && assigned->target ? " asg " : "";
                if (assigned && assigned->target) {
                    char b[16];
                    std::snprintf(b, sizeof b, "%08x", assigned->target->name);
                    contacts += b;
                }
                const auto* gun = s->human ? s->human->weapons[0] : nullptr;
                MMI::BootLog("FSW_DEV_TEAMORDERS: t=%d who %08x side %d hostile %x state %d at %.2f %.2f %.2f aim %.2f %.2f "
                             "%.2f clip %d idle %d fire %d thr %s flags %x act %s", tick, s->name, s->side, unsigned(s->hostileSides),
                             s->body ? s->body->bodyState : -1, p.x, p.y, p.z, aim.x, aim.y, aim.z, gun ? gun->clip : -1,
                             s->human ? s->human->GetIdlePosture() : -1, s->threatTracker.FireStatus(), contacts.c_str(),
                             unsigned(s->actorFlags), actions.c_str());
            }
            // the manager's action tree (CAIManager +0x4cc and the sub-action lists, as combatcap.py's A / S lines)
            {
                struct Walk {
                    static void Print(int tick, const CAIAction& a, int depth) {
                        const char* n = typeid(a).name();
                        while (*n >= '0' && *n <= '9') ++n;
                        const auto* s = a.actor.soldier;
                        MMI::BootLog("FSW_DEV_TEAMORDERS: t=%d action %*s%s soldier %08x flags %x", tick, depth * 2, "",
                                     n, s ? s->name : 0u, unsigned(a.flags));
                        if (const auto* c = dynamic_cast<const CAICompoundAction*>(&a))
                            for (const auto& sub : c->subs) Print(tick, *sub, depth + 1);
                    }
                };
                for (const auto& a : ai->Actions()) Walk::Print(tick, *a, 0);
            }
            break;
        case DevTeamOrder::Cam: {
            // the camera as camwatch.py reads it in PCSX2: the cinematic, the letterbox, the active camera, the main
            // camera's state / viewed / reference / follow nodes, vertical offset, cinematic zoom and the view
            const auto* cine = CCinematicManager::Get();
            auto* cams = CCameraManager::Get();
            const auto& m = *cams->Main();
            const auto& v = cams->CurrentMatrix();
            const auto at = v.Translation();
            MMI::BootLog("FSW_DEV_TEAMORDERS: t=%d cam cine %08x blk %d %s border %d active %d st %d view %d/%d ref %d/%d "
                         "fol %d vo %.2f %.2f cz %.2f at %.2f %.2f %.2f tgt %.2f %.2f %.2f look %.2f %.2f %.2f",
                         tick, cine->Current(), cine->Block(), cine->Cineractive() ? "cineractive" : "normal",
                         script::CScript::BordersVisible() ? 1 : 0, cams->Active(), m.state, m.viewed, m.viewedTarget,
                         m.reference, m.referenceTarget, m.follow, m.vertExtra, m.vertTarget, m.cineZoom, at.x, at.y,
                         at.z, m.physics.target.x, m.physics.target.y, m.physics.target.z, m.physics.lookat.x,
                         m.physics.lookat.y, m.physics.lookat.z);
            break;
        }
        }
    }
}

}  // namespace fsw::game
