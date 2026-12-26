#include "game/dev_player.h"
#include "dev_switch.h"
#include "game/dev_hands.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

#include "game/ai.h"
#include "game/ai_actions.h"
#include "game/ai_cellmap.h"
#include "game/camera.h"
#include "game/cinematic.h"
#include "game/hud_cmd.h"
#include "game/hud_gps.h"
#include "game/inven.h"
#include "game/ai_fire.h"
#include "game/level_data.h"
#include "game/movement_cursor.h"
#include "game/objective_manager.h"
#include "game/objects.h"
#include "game/target_cursor.h"
#include "interface/crc.h"
#include "main/cycle.h"
#include "main/settings.h"
#include "mmi/system.h"
#include "script/checkpoint.h"
#include "script/script_manager.h"

namespace fsw::game {
namespace {

std::vector<std::string> gScripts;  // the scripts that ran in the mission
void (*gOtherObserver)(const char*) = nullptr;

void ScriptRan(const char* name) {
    if (std::find(gScripts.begin(), gScripts.end(), name) == gScripts.end()) gScripts.push_back(name);
    if (gOtherObserver) gOtherObserver(name);
}

bool Alive(const CAISoldier& s) { return s.body && s.body->bodyState < 4 && (s.actorFlags & 2); }

float Distance(const scene::Vec3& a, const scene::Vec3& b) { return std::hypot(a.x - b.x, a.z - b.z); }

// The place itself, from the second try in vain on one nearby
scene::Vec3 Beside(const scene::Vec3& place, int tries) {
    if (tries < 2) return place;
    const float angle = 2.4f * float(tries), r = .7f * float(tries);
    return {place.x + r * std::cos(angle), place.y, place.z + r * std::sin(angle)};
}

// Somebody the teams must not hit (a recon man, a civilian, Charlie) at the target or in the line of fire
bool FriendNear(const scene::Vec3& from, const scene::Vec3& to, CAITeam* const (&teams)[4]) {
    const float length = Distance(from, to);
    if (length < 1) return false;
    const float x = (to.x - from.x) / length, z = (to.z - from.z) / length;
    for (const auto* s : CAIManager::Get()->AllSoldiers()) {
        if (s->side == 1 || !s->body || s->body->bodyState >= 6) continue;
        const auto& mine = [&](const CAITeam* team) {
            return team && std::find(team->soldiers.begin(), team->soldiers.end(), s) != team->soldiers.end();
        };
        if (mine(teams[1]) || mine(teams[2])) continue;
        const auto p = s->GetWorldPos();
        const float along = (p.x - from.x) * x + (p.z - from.z) * z, side = std::abs((p.z - from.z) * x - (p.x - from.x) * z);
        if (std::abs(p.y - (from.y + (to.y - from.y) * along / length)) > 3) continue;
        if (along > 1 && along < length + 8 && side < 1.5f + along * .06f) return true;
    }
    return false;
}

// What else the movement cursor asks before it sends the team (CMovementCursor::IsAtValidPos)
bool MayMove(const scene::Vec3& to) {
    return script::CScriptManager::Get()->GetMovementIsValid(to, CMovementCursor::kTypeNormal);
}

}  // namespace

bool DevPlayer::Ran(const std::string& name) {
    return std::any_of(gScripts.begin(), gScripts.end(), [&](const auto& s) { return s.find(name) != s.npos; });
}

// The nearest point to `to` the soldier can walk to: rings around it, at the heights a cell can have there
bool DevPlayer::FindWay(CAISoldier& soldier, scene::Vec3* to) {
    auto* map = CAICellmap::Get();
    const auto from = soldier.GetFeetPos();
    std::vector<scene::Vec3> path;
    for (float r = 0; r < 6.1f; r += 1.f)
        for (int a = 0; a < (r > 0 ? 12 : 1); ++a)
            for (float h : {0.f, .5f, -.5f, 1.f, -1.f, 2.f, -2.f, 3.5f, -3.5f}) {
                const scene::Vec3 p{to->x + r * std::cos(a * .5236f), from.y + h, to->z + r * std::sin(a * .5236f)};
                const auto* cell = map->GetCell(p);
                if (!cell || cell->IsBlocked() || !Pathfind(from, p, &soldier, true, &path, true)) continue;
                *to = p;
                return true;
            }
    return false;
}

std::unique_ptr<DevPlayer> DevPlayer::Create(int mission) {
    const char* files = fsw::DevSwitch("FSW_DEV_PLAYER");
    if (!files || !*files) return nullptr;
    std::istringstream list(files);
    std::string file;
    for (int i = 0; i <= mission; ++i)
        if (!std::getline(list, file, '|')) return nullptr;
    std::unique_ptr<DevPlayer> player(new DevPlayer);
    std::ifstream in(file);
    for (std::string line; std::getline(in, line);) {
        if (const auto comment = line.find('#'); comment != line.npos) line.resize(comment);
        std::istringstream words(line);
        Step step;
        if (!(words >> step.verb)) continue;
        for (std::string word; words >> word;) step.args.push_back(word);
        player->m_steps.push_back(std::move(step));
    }
    if (const char* out = fsw::DevSwitch("FSW_DEV_PLAYER_OUT")) player->m_out = std::fopen(out, mission ? "a" : "w");
    if (player->m_out && mission) std::fputs("|\n", player->m_out);
    gScripts.clear();
    if (fsw::cycle::devScript != ScriptRan) {
        gOtherObserver = fsw::cycle::devScript;
        fsw::cycle::devScript = ScriptRan;
    }
    MMI::BootLog("player: %zu steps", player->m_steps.size());
    return player;
}

DevPlayer::~DevPlayer() {
    if (m_out) std::fclose(m_out);
}

float DevPlayer::Number(size_t i, float otherwise) const {
    const auto& args = m_steps[m_at].args;
    return i < args.size() ? std::strtof(args[i].c_str(), nullptr) : otherwise;
}

void DevPlayer::Give(const char* format, ...) {
    char text[256];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof text, format, args);
    va_end(args);
    const auto order = std::to_string(m_tick) + ":" + text;
    std::vector<DevTeamOrder> given;
    if (!ParseDevTeamOrders(order.c_str(), &given)) {
        MMI::BootLog("player: malformed order %s", order.c_str());
        return;
    }
    // (what a person has no way to do is no part of a play that proves a mission)
    for (const auto& o : given)
        switch (o.kind) {
        case DevTeamOrder::KnockOut: case DevTeamOrder::Set: case DevTeamOrder::Warp: case DevTeamOrder::VehicleKill:
        case DevTeamOrder::VehicleHit:
            MMI::BootLog("player: t=%d NOT AN ORDER OF THE HUD: %s", m_tick, text);
            return;
        default: break;
        }
    m_orders->insert(m_orders->end(), given.begin(), given.end());
    if (given.empty() || given[0].kind != DevTeamOrder::Ammo) m_gaveAt = m_tick;
    if (!m_out) return;
    std::fprintf(m_out, "%s;\n", order.c_str());
    std::fflush(m_out);
}

// The HUD on the team an order is for. Changing to it takes a tick of its own: a scene can start with the change, and
// the HUD takes no orders in a scene.
bool DevPlayer::Look(int team) {
    const auto* hud = CHUDCmd::Get();
    if (team > 2 || !hud->state || hud->GetCurrTeam() == team || m_looked == m_tick - 1) return true;
    m_looked = m_tick;
    Give("view:%d", team);
    return false;
}

void DevPlayer::LogFallen() {
    for (const auto* s : CAIManager::Get()->AllSoldiers()) {
        if (s->side != 1 || !s->body) continue;
        const bool down = s->body->bodyState >= 4;
        auto known = std::find_if(m_fallen.begin(), m_fallen.end(), [&](const auto& f) { return f.first == s->name; });
        if (known == m_fallen.end()) {
            m_fallen.push_back({s->name, down});
            continue;
        }
        if (down && !known->second) {
            const auto p = s->GetWorldPos();
            MMI::BootLog("player: t=%d %08x falls at %.1f %.1f %.1f", m_tick, s->name, p.x, p.y, p.z);
        }
        known->second = down;
    }
}

void DevPlayer::LogObjectives() const {
    const auto* objectives = CObjectiveManager::Get();
    for (unsigned i = 0; i < objectives->GetCount(); ++i) {
        if (!objectives->IsActive(i)) continue;
        const auto p = objectives->GetObjectivePosition(i);
        MMI::BootLog("player:   objective %08x at %.1f %.2f %.1f", objectives->At(i).crc, p.x, p.y, p.z);
    }
}

void DevPlayer::Fight() {
    m_contacts = 0;
    for (int t : {1, 2}) m_enemy[t] = nullptr, m_enemyDistance[t] = 1e9f;
    for (auto* s : CAIManager::Get()->AllSoldiers()) {
        if (s->side != 1 || !Alive(*s)) continue;
        if (Tries(s->name) == kGivenUp) continue;
        const auto p = s->GetWorldPos();
        bool near = false;
        for (int t : {1, 2}) {
            if (!m_team[t]) continue;
            const float d = Distance(p, m_pos[t]);
            if (d > m_range) continue;
            const auto* leader = m_team[t]->leader;
            if (d > 12 && !leader->HaveLOS({p.x, p.y + 1.2f, p.z}, {m_pos[t].x, m_pos[t].y + 1.5f, m_pos[t].z}, false, false)) continue;
            near = true;
            if (d < m_enemyDistance[t]) m_enemyDistance[t] = d, m_enemy[t] = s;
        }
        m_contacts += near;
    }
    if (m_contacts) {
        m_contactAt = m_tick;
        if (m_fightFrom < 0) {
            m_fightFrom = m_tick;
            MMI::BootLog("player: t=%d contact, %d enemies", m_tick, m_contacts);
        }
    }
    if (CeaseFire() || m_fightFrom < 0) return;
    if (m_tick - m_contactAt > Ticks(45)) {
        MMI::BootLog("player: t=%d the fight ends after %d ticks", m_tick, m_tick - m_fightFrom);
        m_fightFrom = -1;
        for (int t : {1, 2}) m_ordered[t] = -10000;
        return;
    }
    if (!m_contacts) return;
    const int age = m_tick - m_fightFrom, turn = Ticks(150), throws = Ticks(210);
    for (int t : {1, 2}) {
        if (!m_enemy[t] || m_still[t] < Ticks(20) || m_tick - m_fired[t] < turn) continue;
        const auto p = m_enemy[t]->GetWorldPos();
        if (FriendNear(m_pos[t], p, m_team)) continue;
        if (!Look(t)) return;
        m_fired[t] = m_tick, m_target[t] = m_enemy[t]->name;
        Give("fire:%d:%d:%.2f,%.2f,%.2f", t, (m_tick / turn + t) & 1, p.x, p.y + 1.f, p.z);
        break;
    }
    if (m_tick - m_grenadeAt > throws && age > Ticks(60)) {
        const int t = (m_tick / throws & 1) ? 1 : 2;
        if (m_enemy[t] && m_enemyDistance[t] > 11 && m_enemyDistance[t] < 34) {
            const auto p = m_enemy[t]->GetWorldPos();
            const bool smoke = m_tick / (2 * throws) & 1;
            if (FriendNear(m_pos[t], p, m_team)) return;
            // behind a parapet or at a window only a grenade reaches him: the launcher, where the grenadier sees him
            if (!smoke && Launch(t, *m_enemy[t])) return;
            for (auto* s : m_team[t]->soldiers) {
                if (s->role != 1 && s->role != 2) continue;
                const auto from = s->GetWorldPos();
                const float yaw = std::atan2(p.z - from.z, p.x - from.x);
                float miss = 1e9f, power = 0;
                for (int i = 1; i <= 20; ++i) {
                    CGrenadeCursor cursor;
                    cursor.item = 1, cursor.yaw = yaw, cursor.power = float(i) * .05f, cursor.tossSlot = -1;
                    cursor.Update(*s, 0);
                    if (cursor.count < 2) continue;
                    const auto& end = cursor.points[cursor.count - 1];
                    const float d = std::hypot(Distance(end, p), end.y - p.y + 1);
                    if (d < miss) miss = d, power = cursor.power;
                }
                if (miss > 4) continue;
                if (!Look(t)) return;
                m_grenadeAt = m_tick;
                Give("grenade:%d:%d:%d:%.3f:%.2f", t, s->role, smoke ? 2 : 1, yaw, power);
                break;
            }
        }
    }
    if (age <= Ticks(float(m_fightTicks))) return;
    const auto* enemy = m_enemy[m_enemyDistance[1] < m_enemyDistance[2] ? 1 : 2];
    Flank(*enemy);
}

// The grenadier's launcher (CHUDGrenadeState, D-pad down): only where the grenade gets close to the enemy and nobody of
// ours stands there
bool DevPlayer::Launch(int team, const CAISoldier& enemy) {
    const CAISoldier* shooter = nullptr;
    for (const auto* s : m_team[team]->soldiers)
        if (s->role == 2 && !s->IsDeadOrKnockedOut()) shooter = s;
    if (!shooter || !CInvenManager::Get()->GetTeamInven(team)->GetQuantity(4)) return false;
    const auto eye = SoldierEyePos(shooter), at = enemy.GetWorldPos();
    for (float height : {1.f, .4f, 1.6f, 0.f, 2.2f}) {
        const scene::Vec3 aim{at.x, at.y + height, at.z};
        const auto hit = GenerateTargetPointFromRay(eye, scene::Normalize(aim - eye), nullptr, true, true, 100.f);
        if (std::hypot(Distance(hit, at), hit.y - at.y - 1) > 3) continue;
        const auto& all = CAIManager::Get()->AllSoldiers();
        if (std::any_of(all.begin(), all.end(), [&](const auto* s) {
                return s->side != 1 && s->body && std::hypot(Distance(s->GetWorldPos(), hit), s->GetWorldPos().y - hit.y) < 9;
            }))
            return false;
        if (!Look(team)) return true;
        m_grenadeAt = m_tick;
        Give("launch:%d:%.2f,%.2f,%.2f", team, aim.x, aim.y, aim.z);
        return true;
    }
    return false;
}

// A team fires at the place until it is told to stop, also at friends who come there once the enemy is down. True while
// the tick is needed for it.
bool DevPlayer::CeaseFire() {
    for (int t : {1, 2}) {
        if (!m_target[t]) continue;
        const auto& all = CAIManager::Get()->AllSoldiers();
        const auto enemy = std::find_if(all.begin(), all.end(), [&](const auto* s) { return s->name == m_target[t] && Alive(*s); });
        if (enemy != all.end() && m_tick - m_contactAt <= Ticks(45) &&
            !(m_team[t] && FriendNear(m_pos[t], (*enemy)->GetWorldPos(), m_team)))
            continue;
        if (m_team[t] && !Look(t)) return true;
        if (m_team[t]) Give("cancel:%d", t);
        m_target[t] = 0, m_fired[t] = -10000;
        return true;
    }
    return false;
}

int& DevPlayer::Tries(uint32_t name) {
    for (auto& enemy : m_enemies)
        if (enemy.first == name) return enemy.second;
    m_enemies.push_back({name, 0});
    return m_enemies.back().second;
}

// Behind his cover an enemy does not fall to fire from the front. One team after the other takes a new place around
// him, where it can see him, while the other goes on firing.
void DevPlayer::Flank(const CAISoldier& enemy) {
    if (m_tick - m_flankAt <= Ticks(300)) return;
    auto& tries = Tries(enemy.name);
    const auto p = enemy.GetWorldPos();
    while (tries < kPlaces) {
        const int n = tries, t = m_team[1 + (n & 1)] ? 1 + (n & 1) : 2 - (n & 1);
        static constexpr float distance[] = {14, 9, 19, 32, 6, 12, 25, 40};
        const float angle = float(n) * 2.4f, r = distance[n % 8];
        scene::Vec3 place{p.x + r * std::cos(angle), p.y, p.z + r * std::sin(angle)};
        auto* leader = m_team[t]->leader;
        if (!FindWay(*leader, &place) || Distance(place, m_pos[t]) < 2 || CMovementCursor::Get()->NoGoAt(place, false) || !MayMove(place) ||
            !leader->HaveLOS({p.x, p.y + 1.2f, p.z}, {place.x, place.y + 1.5f, place.z}, false, false)) {
            ++tries;
            continue;
        }
        if (!Look(t)) return;
        ++tries;
        m_flankAt = m_tick;
        MMI::BootLog("player: t=%d team %d goes around %08x at %.1f %.1f, place %d", m_tick, t, enemy.name, p.x, p.z, n);
        Give("move:%d:%.2f,%.2f,%.2f", t, place.x, place.y, place.z);
        return;
    }
    MMI::BootLog("player: t=%d %08x at %.1f %.1f %.1f is NOT DOWN", m_tick, enemy.name, p.x, p.y, p.z);
    tries = kGivenUp;
}

// hunt: after the enemies nearby one by one, whether the teams see them or not
void DevPlayer::Hunt() {
    if (m_tick - m_began > Ticks(Number(1, 9000))) return Next("time");
    if (!Hunt(Number(0, 60))) Next("nobody left");
}

// false: nobody within the metres who has not been given up
bool DevPlayer::Hunt(float nearest) {
    if (m_fightFrom >= 0 && m_contacts) return true;
    const CAISoldier* next = nullptr;
    for (const auto* s : CAIManager::Get()->AllSoldiers()) {
        if (s->side != 1 || !Alive(*s) || Tries(s->name) == kGivenUp) continue;
        for (int t : {1, 2})
            if (const float d = m_team[t] ? Distance(s->GetWorldPos(), m_pos[t]) : 1e9f; d < nearest) nearest = d, next = s;
    }
    if (next) Flank(*next);
    return next != nullptr;
}

void DevPlayer::Next(const char* why) {
    MMI::BootLog("player: t=%d step %zu ends: %s", m_tick, m_at + 1, why);
    ++m_at;
    m_began = -1;
    for (int t : {1, 2, 3}) m_ordered[t] = -10000;
}

void DevPlayer::Until() {
    const auto& step = m_steps[m_at];
    if (step.args.empty() || Ran(step.args[0])) return Next("it ran");
    if (m_tick - m_began < Ticks(Number(1, 3000))) return;
    LogEnemies();
    Next("NOT SEEN");
}

void DevPlayer::LogEnemies() const {
    for (const auto* s : CAIManager::Get()->AllSoldiers()) {
        if (s->side != 1 || !Alive(*s)) continue;
        const auto p = s->GetWorldPos();
        const float d = std::min(Distance(p, m_pos[1]), Distance(p, m_pos[2]));
        const char* name = InvertCRC(s->name);
        if (d < 120)
            MMI::BootLog("player:   enemy %08x %s at %.1f %.1f %.1f, %.0f m%s", s->name, name ? name : "?", p.x, p.y, p.z, d,
                         s->body->invincible ? ", invincible" : "");
    }
}

void DevPlayer::Pickup() {
    const auto& step = m_steps[m_at];
    const int t = std::clamp(int(Number(0, 1)), 1, 3);
    if (!m_team[t] || step.args.size() < 2) return Next("no team");
    for (const auto* s : m_team[t]->soldiers)
        if (s->human && s->human->carried) return Next("lifted");
    if (m_tick - m_ordered[t] <= Ticks(300) || !Look(t)) return;
    if (m_tries++ > 6) return Next("GIVEN UP");
    m_ordered[t] = m_tick;
    Give("pickup:%d:%s", t, step.args[1].c_str());
}

// support: the call for artillery or the helicopter, as the grenade cursor's INDIRECT makes it: only when the mission offers
// it, with the cursor on a place it marks as a target
void DevPlayer::Support() {
    const auto* areas = CMovementCursor::MissionAreas();
    const int t = std::clamp(int(Number(0, 1)), 1, 2);
    if (areas->supportAvailable && m_team[t] && CHUDCmd::Get()->state) {
        std::vector<uint32_t> boxes(areas->targetTriggers.begin(), areas->targetTriggers.end());
        if (areas->supportArea) boxes.push_back(areas->supportArea);
        for (const auto name : boxes) {
            const auto* box = script::CScriptManager::Get()->GetTriggerBox(name);
            if (!box) continue;
            auto place = box->transform.Translation();
            if (!FindWay(*m_team[t]->leader, &place) || !CMovementCursor::Get()->IsTargetPos(place) || !MayMove(place)) continue;
            if (!Look(t)) return;
            MMI::BootLog("player: t=%d support for team %d at %.1f %.1f, area %08x", m_tick, t, place.x, place.z, name);
            Give("support:%d", t);
            return Next("called");
        }
    }
    if (m_tick - m_began > Ticks(Number(1, 3000))) Next(areas->supportAvailable ? "NO WAY for the support cursor" : "NO SUPPORT offered");
}

// auto: the next active objective; false when there is nothing to walk to in this tick
bool DevPlayer::ChooseObjective() {
    const auto* objectives = CObjectiveManager::Get();
    if (m_tick - m_began > Ticks(Number(0, 6000))) {
        Next("time");
        return false;
    }
    if (m_steps[m_at].args.size() > 1 && Ran(m_steps[m_at].args[1])) {
        m_goal = 0;
        Next("it ran");
        return false;
    }
    if (m_goal != 0) {
        const int i = objectives->FindObjective(m_goal);
        if (i < 0 || !objectives->IsActive(unsigned(i))) m_goal = 0, m_phase = 0, m_ordered[1] = m_ordered[2] = -10000;
    }
    for (unsigned i = 0; m_goal == 0 && i < objectives->GetCount(); ++i) {
        const auto crc = objectives->At(i).crc;
        if (!objectives->IsActive(i) || std::find(m_visited.begin(), m_visited.end(), crc) != m_visited.end()) continue;
        const auto p = objectives->GetObjectivePosition(i);
        MMI::BootLog("player: t=%d to objective %08x at %.1f %.2f %.1f", m_tick, crc, p.x, p.y, p.z);
        m_goal = crc, m_phase = m_tries = m_moves = m_charlieTries = m_fetched = 0, m_arrived = -1;
    }
    if (m_goal != 0) {
        m_idleFrom = -1;
        return true;
    }
    // No objective asks for anything: mostly somebody is still up. Then once more from the first.
    if (m_idleFrom < 0) {
        m_idleFrom = m_tick;
        MMI::BootLog("player: t=%d looks for enemies", m_tick);
        LogEnemies();
        for (auto& enemy : m_enemies) enemy.second = 0;
    }
    if (m_tick - m_idleFrom > Ticks(300) && (!Hunt(80) || m_tick - m_idleFrom > Ticks(9000))) {
        m_idleFrom = -1;
        m_visited.clear();
        if (objectives->GetCount() == 0) Next("no objective left");
    }
    return false;
}

// A man can be left behind: called back while he passes a wreck he may stand where no path begins, and he only moves
// again for a place he can walk straight to (CAIPathfinder::Pathfind). The team goes to him then; true if it was sent.
bool DevPlayer::Fetch() {
    if (m_fetched >= 6) return false;
    for (int t : {1, 2}) {
        if (!m_team[t]) continue;
        for (auto* s : m_team[t]->soldiers) {
            if (!s->body || s->body->bodyState >= 6 || !s->actions.empty()) continue;
            const auto at = s->GetFeetPos();
            if (Distance(at, m_pos[t]) < 12) continue;
            for (int i = 0; i < 24; ++i) {
                const int k = i + m_fetched * 5;
                const float r = 2.f + float(i / 8), a = float(k % 8) * .7854f;
                scene::Vec3 p{at.x + r * std::cos(a), at.y, at.z + r * std::sin(a)};
                const auto wanted = p;
                if (!FindWay(*s, &p) || Distance(p, wanted) > .5f || !FindWay(*m_team[t]->leader, &p) ||
                    Distance(p, wanted) > .5f || CMovementCursor::Get()->NoGoAt(p, false) || !MayMove(p)) continue;
                ++m_fetched;
                MMI::BootLog("player: t=%d team %d fetches %08x, left behind at %.1f %.1f", m_tick, t, s->name, at.x, at.z);
                m_lead = t, m_phase = m_tries = m_moves = 0, m_arrived = -1;
                m_ordered[t] = m_tick, m_still[t] = 0;
                Give("move:%d:%.2f,%.2f,%.2f", t, p.x, p.y, p.z);
                return true;
            }
        }
    }
    return false;
}

// auto: Charlie (an engineer, rangers) follows once the first team is there; true while nobody else has to move
bool DevPlayer::AtObjective(const scene::Vec3& to) {
    if (m_team[3] && m_phase >= 1 && Distance(m_pos[3], to) > 3.5f && m_tick - m_ordered[3] > Ticks(150) &&
        m_still[3] > Ticks(45) && m_charlieTries < 12) {
        auto p = Beside(to, m_charlieTries);
        m_ordered[3] = m_tick, m_still[3] = 0, m_arrived = -1;
        const bool way = FindWay(*m_team[3]->leader, &p);
        MMI::BootLog("player: t=%d Charlie is %.1f m from the objective%s", m_tick, Distance(m_pos[3], to), way ? "" : ", no way");
        ++m_charlieTries;
        if (way) Give("move:3:%.2f,%.2f,%.2f", p.x, p.y, p.z);
        return true;
    }
    if (m_phase != 2) return false;
    if (m_arrived < 0) m_arrived = m_tick;
    if (m_tick - m_arrived > Ticks(900)) {
        MMI::BootLog("player: t=%d nothing happens at objective %08x", m_tick, m_goal);
        // (where everybody is: a condition may ask for all to have come, or to have left a place)
        for (int t : {1, 2, 3})
            if (m_team[t])
                for (const auto* s : m_team[t]->soldiers) {
                    const auto p = s->GetFeetPos();
                    MMI::BootLog("player:   team %d %08x at %.1f %.1f %.1f, state %d, %zu actions", t, s->name, p.x, p.y, p.z,
                                 s->body ? s->body->bodyState : -1, s->actions.size());
                }
        if (Fetch()) return true;
        m_visited.push_back(m_goal), m_goal = 0;
    }
    return true;
}

void DevPlayer::Go() {
    const auto& verb = m_steps[m_at].verb;
    const bool automatic = verb == "auto";
    if (automatic && !ChooseObjective()) return;
    if (m_fightFrom >= 0 && m_contacts) return;
    const auto* objectives = CObjectiveManager::Get();
    scene::Vec3 to{Number(0, 0), 0, Number(1, 0)};
    float reach = Number(2, 6);
    if (const auto& args = m_steps[m_at].args; verb != "obj" && !automatic && !args.empty() && std::isalpha(uint8_t(args[0][0]))) {
        const auto* scripts = script::CScriptManager::Get();
        const auto name = CalcStrCRC(args[0].c_str());
        const auto* box = scripts->GetTriggerBox(name);
        const auto* place = scripts->GetSpawnLocator(name);
        if (!box && !place) return Next("NO SUCH PLACE");
        to = box ? box->transform.Translation() : place->pos, reach = Number(1, 6);
    }
    if (verb == "obj") {
        unsigned i = 0;
        while (i < objectives->GetCount() && !objectives->IsActive(i)) ++i;
        if (i >= objectives->GetCount()) return Next("no objective");
        to = objectives->GetObjectivePosition(i), reach = Number(0, 6);
    }
    if (automatic) {
        to = objectives->GetObjectivePosition(unsigned(objectives->FindObjective(m_goal))), reach = 5;
        if (AtObjective(to)) return;
    }
    const bool alone = verb == "goa" || verb == "gob" || verb == "goc";
    const int t = alone ? verb[2] - 'a' + 1 : m_phase == 0 ? m_lead : 3 - m_lead;
    if (!m_team[t]) return Next("no team");
    const auto give_up = [&](const char* why) {
        if (automatic) m_visited.push_back(m_goal), m_goal = 0;
        else Next(why);
    };
    const float d = Distance(m_pos[t], to);
    const bool there = d < (m_phase ? reach + 4 : reach);
    if ((there && m_still[t] > Ticks(6)) || (m_ordered[t] > 0 && m_moves >= 3 && m_still[t] > Ticks(75))) {
        MMI::BootLog("player: t=%d team %d %s, %.1f m away at %.1f %.1f", m_tick, t, there ? "is there" : "is STUCK", d,
                     m_pos[t].x, m_pos[t].z);
        m_tries = m_moves = 0;
        if (alone) return Next("moved");
        if (!m_phase) {
            m_phase = 1;
            return;
        }
        m_lead = 3 - m_lead;
        if (automatic) m_phase = 2;
        else Next("moved");
        return;
    }
    if (m_tick - m_ordered[t] <= Ticks(150) || m_still[t] <= Ticks(45) || !Look(t)) return;
    ++m_tries;
    m_ordered[t] = m_tick;
    const float side = m_phase ? 2.f : 0.f;
    auto goal = Beside({to.x + side, to.y, to.z + side}, m_tries - 1);
    if (!FindWay(*m_team[t]->leader, &goal)) {
        MMI::BootLog("player: t=%d team %d has no way from %.1f %.1f to %.1f %.1f", m_tick, t, m_pos[t].x, m_pos[t].z, goal.x, goal.z);
        if (m_tries > 4) return give_up("NO WAY");
    }
    if (m_tries > 8) return give_up("REFUSED");
    // (a closed area may open again; one behind the teams stays closed)
    const auto* closed = CMovementCursor::Get()->NoGoAt(goal, false);
    if (!closed && MayMove(goal)) {
        ++m_moves, m_still[t] = 0;
        return Give("move:%d:%.2f,%.2f,%.2f", t, goal.x, goal.y, goal.z);
    }
    MMI::BootLog("player: t=%d the cursor refuses %.1f %.1f, area %08x", m_tick, goal.x, goal.z, closed ? closed->area : 0);
    if (m_tries > 6) give_up("REFUSED by the cursor");
}

void DevPlayer::Play() {
    if (m_at >= m_steps.size()) {
        if (m_fightFrom >= 0) return;
        MMI::BootLog("player: t=%d all steps done, Alpha at %.1f %.1f, Bravo at %.1f %.1f", m_tick, m_pos[1].x, m_pos[1].z,
                     m_pos[2].x, m_pos[2].z);
        m_done = true;
        return;
    }
    const auto& step = m_steps[m_at];
    const auto& verb = step.verb;
    if (m_began < 0) {
        m_began = m_tick, m_phase = m_tries = m_moves = 0;
        std::string text = verb;
        for (const auto& a : step.args) text += " " + a;
        MMI::BootLog("player: t=%d step %zu: %s; Alpha at %.1f %.1f, Bravo at %.1f %.1f", m_tick, m_at + 1, text.c_str(),
                     m_pos[1].x, m_pos[1].z, m_pos[2].x, m_pos[2].z);
        LogObjectives();
    }
    if (verb == "wait") {
        if (m_tick - m_began >= Ticks(Number(0, 60))) Next("time");
    } else if (verb == "later") {
        if (++m_phase > Ticks(Number(0, 60))) Next("time");
    } else if (verb == "fight") {
        m_fightTicks = int(Number(0, 450));
        Next("set");
    } else if (verb == "range") {
        m_range = Number(0, 45);
        Next("set");
    } else if (verb == "order" && !step.args.empty()) {
        Give("%s", step.args[0].c_str());
        Next("given");
    } else if (verb == "save") {
        const auto chapter = CSettings::Get()->missionIndex1000;
        auto* profile = CProfileManager::Get();
        const bool ok = chapter ? profile->WriteReport(chapter, "Romeo", script::CaptureCheckpoint(Checkpoint::Report), nullptr)
                                : profile->WriteCheckpoint(Checkpoint::Kilo, script::CaptureCheckpoint(Checkpoint::Kilo), chapter, 0, nullptr);
        Next(ok ? "saved" : "NOT SAVED");
    } else if (verb == "hunt") {
        Hunt();
    } else if (verb == "until") {
        Until();
    } else if (verb == "support") {
        Support();
    } else if (verb == "pickup") {
        Pickup();
    } else if (verb == "go" || verb == "goa" || verb == "gob" || verb == "goc" || verb == "obj" || verb == "auto") {
        Go();
    } else {
        Next("UNKNOWN STEP");
    }
}

// What a step of try is to move
std::array<float, 3> DevPlayer::Seen(const std::string& what) const {
    const auto three = [](const scene::Vec3& v) { return std::array<float, 3>{v.x, v.y, v.z}; };
    if (what == "cursor") return three(CMovementCursor::Get()->loc.pos);
    if (what == "facing") return CMovementCursor::Get()->formOrientSet ? three(CMovementCursor::Get()->facing) : std::array<float, 3>{};
    if (what == "aim") return three(CTargetCursor::Get()->rows[0]);
    if (what == "arc") {
        const auto& arc = CHUDCmd::Get()->grenade;
        return {arc.yaw, arc.power, 0};
    }
    if (what == "map") {
        const auto& gps = CHUDGPSManager::Get()->ForTeam(CHUDCmd::Get()->GetCurrTeam());
        return {gps.centre[0], gps.centre[1], 0};
    }
    return three(GetVideoCamera()->local.Row(0));
}

// The steps that are played with the pad: true while there is one. The next begins in the tick the last one ends.
bool DevPlayer::Lesson(float step) {
    for (; m_at < m_steps.size(); ++m_at, m_began = -1) {
        const auto& [verb, args] = m_steps[m_at];
        if (verb != "lesson" && verb != "pad" && verb != "walk" && verb != "place" && verb != "await" &&
            verb != "try" && verb != "expect")
            return false;
        if (!m_pupil) m_pupil = std::make_unique<DevPupil>();
        const bool first = m_began < 0;
        if (first) m_began = m_tick;
        const int age = m_tick - m_began;
        if (verb == "lesson") {
            if (args.empty() || !Ran(args[0])) return m_pupil->Tick(m_tick, step), true;
        } else if (verb == "pad") {
            if (age < std::max(1, int(Number(0, 0) * m_rate + .5f)))
                return m_pupil->Hold(m_tick, step, args.size() > 1 ? args[1] : "-",
                                     {Number(2, 0), Number(3, 0), Number(4, 0), Number(5, 0)}, Number(0, 0) > .5f), true;
        } else if (verb == "try" && args.size() > 1) {
            const auto now = Seen(args[0]);
            if (first) m_before = now;
            if (age < std::max(1, int(Number(1, 0) * m_rate + .5f))) {
                const bool cursor = args[0] == "cursor";
                const float sticks[4] = {Number(3, 0), Number(4, 0), Number(5, 0), Number(6, 0)};
                static constexpr float rest[4] = {};
                if (cursor) m_pupil->Hold(m_tick, step, args.size() > 2 ? args[2] : "-", rest);
                else m_pupil->Hold(m_tick, step, args.size() > 2 ? args[2] : "-", sticks);
                if (cursor) m_pupil->Point({sticks[0], CMovementCursor::Get()->loc.pos.y, sticks[1]});
                return true;
            }
            float most = 0;
            for (size_t i = 0; i < now.size(); ++i) most = std::max(most, std::abs(now[i] - m_before[i]));
            MMI::BootLog("player: t=%d %s from %.2f %.2f %.2f to %.2f %.2f %.2f%s", m_tick, args[0].c_str(), m_before[0], m_before[1],
                         m_before[2], now[0], now[1], now[2], most > .02f ? "" : " NOT MOVED");
        } else if (verb == "expect" && !args.empty()) {
            const auto* hud = CHUDCmd::Get();
            const auto* s = hud->State();
            const char* name = s == &CHUDInactiveState::s_Instance ? "team" : s == &CHUDMoveCursorState::s_Instance ? "move"
                : s == &CHUDTeamTargetingState::s_Instance ? "aim" : s == &CHUDGPSState::s_Instance ? "gps"
                : s == &CHUDGrenadeState::s_Instance ? (hud->flags & 0x2000 ? "support" : "grenade")
                : s == &CHUDSoldierTargetingState::s_Instance ? "soldieraim" : s && s->GetSuperstate() == 2 ? "soldier" : "none";
            MMI::BootLog("player: t=%d state %s%s%s", m_tick, name, args[0] == name ? "" : " NOT ", args[0] == name ? "" : args[0].c_str());
        } else if (verb == "await") {
            if (!args.empty() && !Ran(args[0])) {
                if (age == int(300 * m_rate)) MMI::BootLog("player: t=%d %s NOT SEEN", m_tick, args[0].c_str());
                if (age < int(300 * m_rate)) return m_pupil->Hold(m_tick, step, "-", {}), true;
            }
        } else {
            // (with fingers or a mouse a walk is one of many short legs)
            const bool late = age > int((verb == "walk" && hands::Which() != hands::Kind::Pad ? 300 : 120) * m_rate);
            const scene::Vec3 to{Number(0, 0), 0, Number(1, 0)};
            if (!(verb == "walk" ? m_pupil->Walk(m_tick, step, to, first) : m_pupil->Place(m_tick, step, to, first)) && !late)
                return true;
            const auto* team = CAIManager::Get()->GetTeamFromUI(CHUDCmd::Get()->GetCurrTeam());
            const auto p = team && team->leader ? team->leader->GetFeetPos() : scene::Vec3{};
            MMI::BootLog("player: t=%d %s for %d ticks, the team stands at %.1f %.1f%s", m_tick, verb.c_str(), age, p.x, p.z, late ? " STUCK" : "");
        }
        m_pupil->Rest();
    }
    m_done = true;
    MMI::BootLog("player: t=%d all steps done", m_tick);
    return true;
}

void DevPlayer::Tick(int tick, float step, std::vector<DevTeamOrder>* orders) {
    m_tick = tick, m_orders = orders;
    s_done = m_at;
    if (step > 0) m_rate = std::round(1 / step);
    if (m_done || tick < 5) return;
    if (Lesson(step)) return;
    LogFallen();
    // The HUD takes no orders in a scene of its own (the outro of Epilogue 2 runs for 140 s). Some that leave the HUD
    // on only end when the teams walk on (Chapter 4, the destroyed tank).
    auto* scenes = CCinematicManager::Get();
    if (scenes->IsDone()) m_sceneFrom = -1;
    else if (m_sceneFrom < 0) m_sceneFrom = tick;
    if (m_sceneFrom >= 0 && (scenes->Cineractive() || tick - m_sceneFrom < Ticks(3000))) {
        if (tick - m_sceneFrom == Ticks(9000)) MMI::BootLog("player: t=%d a scene DOES NOT END", tick);
        return;
    }
    for (int t : {1, 2, 3}) {
        auto* team = CAIManager::Get()->GetTeamFromUI(t);
        m_team[t] = team && team->leader && !team->soldiers.empty() ? team : nullptr;
        if (!m_team[t]) continue;
        m_pos[t] = team->leader->GetWorldPos();
        if (Distance(m_pos[t], m_last[t]) > .05f) m_still[t] = 0, m_last[t] = m_pos[t];
        else ++m_still[t];
    }
    if (tick - m_ammoAt > Ticks(900)) {
        m_ammoAt = tick;
        for (int t : {1, 2})
            if (m_team[t]) {
                Give("ammo:%d:900", t);
                for (int item : {1, 2, 4}) Give("ammo:%d:%d:%d", t, CInvenManager::Get()->Template().GetQuantity(item), item);
            }
    }
    if (m_tick - m_gaveAt > Ticks(1800) && m_tick - m_silentAt > Ticks(1800)) {
        m_silentAt = m_tick;
        MMI::BootLog("player: t=%d no order for %d ticks: step %zu phase %d tries %d contacts %d fight %d looked %d; Alpha %.1f %.1f "
                     "still %d ordered %d, Bravo %.1f %.1f still %d ordered %d",
                     m_tick, m_tick - m_gaveAt, m_at + 1, m_phase, m_tries, m_contacts, m_fightFrom, m_looked, m_pos[1].x,
                     m_pos[1].z, m_still[1], m_ordered[1], m_pos[2].x, m_pos[2].z, m_still[2], m_ordered[2]);
    }
    Fight();
    if (m_looked != tick) Play();
}

}  // namespace fsw::game
