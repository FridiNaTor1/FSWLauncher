#pragma once
// The lessons of the first mission: its hints lock most of the orders until one has done what they say
#include <map>

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/objects/props/CAnimProp.h"
#include "fswth/tests/squad_pilot.h"

namespace fswth::pilot::lessons {


inline ZeroVector3 Locator(const char *name) {
    const CLocator *pLocator = CScriptManager::Get().GetLocator(CRC(name));
    if (!pLocator)
        Finish(1, (std::string("no locator ") + name).c_str());
    return OnGround(pLocator->_position);
}

// The team in view goes there with as many orders as it needs
inline bool GoTo(const char *name, float close = 2.5f) {
    const ZeroVector3 to = Locator(name);
    for (int i = 0; i < 6 && Viewed() && Flat(Feet(), to) > close; i++)
        if (Point(to, 80.0f)) {
            Order();
            WaitUntilThere();
        }
    const bool bThere = Viewed() && Flat(Feet(), to) <= close;
    Tell("%s %s", name, bThere ? "reached" : "not reached");
    return bThere;
}

// Both buddy teams to their corners, a sector for each, and together again
inline void BuddyTeams() {
    Point(Locator("LOC_F_CORNER1"), 6.0f);
    Order(fsw::input::kR1);
    Wait(30);
    Choose(fsw::input::kUp, 30);
    GoTo("LOC_F_CORNER1");
    Choose(fsw::input::kLeft, 30);
    GoTo("LOC_F_CORNER2");
    Wait(30);
    // Both men of a team count: into the middle of the corner's area when one of them stands beside it
    const auto areTaken = [] { return IsSet("ET_F_BOTH_CORNERS_TAKEN"); };
    for (int i = 0; i < 8 && !areTaken(); i++) {
        Choose(i % 2 ? fsw::input::kLeft : fsw::input::kUp, 30);
        TellAreas(2.0f);
        const ZeroVector3 corner = Locator(i % 2 ? "LOC_F_CORNER2" : "LOC_F_CORNER1");
        const std::vector<const CBoxTriggerParser *> areas = AreasAt(corner);
        const ZeroVector3 middle = areas.empty() ? corner : ZeroVector3(areas[0]->GetMatrix().posit___);
        const float part = static_cast<float>(i / 2) * 0.33f;
        if (Point(OnGround(corner + (middle - corner) * part), 80.0f)) {
            Order();
            WaitUntilThere();
            Wait(30);
        }
    }
    Tell("the corners are %s", areTaken() ? "taken" : "not taken");
    TellEnemies();
    const std::pair<uint16_t, const char *> SECTORS[] = {{fsw::input::kUp, "LOC_F_ALLEY_NORTH"}, {fsw::input::kLeft, "LOC_F_ALLEY_WEST"}};
    for (const auto &[team, name] : SECTORS) {
        Choose(team, 30);
        const ZeroVector3 at = Feet();
        Tell("team at %.1f %.1f, %s", at.x, at.z, name);
        FireAt(Locator(name));
    }
    for (int i = 0; i < 30 * 120 && !IsSet("ET_G_OBJ_REGROUP") && Hint() != CRC("PR_script.tutorial.buddy_regroup_use_leftstick"); i++)
        Step();
    TellEnemies();
    Tell("%s", HintText().c_str());
    Point(Locator("LOC_F_OBJ_REGROUP"), 80.0f);
    Pick(fsw::input::kCross, "REGROUP");
    WaitUntilThere();
}

inline bool g_bLessonsOver = false;  // from here on the enemies are fought as they come

// Not where one of ours or a neighbour stands, and what it did is seen before the next one goes
inline bool Grenade(const Enemy &enemy) {
    CAISoldier *pViewed = Viewed();
    for (auto *node = CSpawnManager::Get().GetCoreList().GetFirst(); node; node = node->GetNext())
        if (CAISoldier *pMan = node->info->GetAISoldier();
                pMan && !pMan->IsOut() && !pViewed->IsHostileTo(*pMan) && Flat(pMan->GetFeetPos(), enemy.pos) < 10.0f) {
            Tell("no grenade beside %08x", node->info->_cCoreName.crc);
            Wait(30);
            return false;
        }
    if (!ThrowGrenade(enemy.pos))
        return false;
    for (int i = 0; i < 30 * 5 && Alive(enemy); i++)
        Step();
    return true;
}

// Against the nearest enemy the team knows of: a fire sector that keeps him down, a grenade, a shot of the leader.
// False: there is none, or he has had his turns
inline std::map<uint32_t, int> g_Tries;

inline bool Fight() {
    static std::map<uint32_t, ZeroVector3> sectors;
    for (const Enemy &enemy : Enemies(60.0f)) {
        int &turn = g_Tries[enemy.core->_cCoreName.crc];
        if ((!enemy.known && !(enemy.exposed && enemy.away < 40.0f)) || turn >= 5)
            continue;
        const int now = turn++ % 3;
        if (now == 1 && enemy.away > 12.0f && enemy.away < 22.0f && IsUnlocked(CScriptManager::BUTTON_GRENADECURSOR) &&
                Grenade(enemy)) {
        } else if (now == 2 && enemy.exposed) {
            Precision(enemy);
        } else {
            // the same order once more would only make them take their places again
            ZeroVector3 &sector = sectors[enemy.core->_cCoreName.crc];
            if (turn == 1 || Flat(sector, enemy.pos) > 2.0f)
                FireAt(sector = enemy.pos);
            for (int i = 0; i < 30 * 6 && Alive(enemy); i++)
                Step();
        }
        Tell("fought %08x at %.1f m, turn %d: %s", enemy.core->_cCoreName.crc, enemy.away, turn, Alive(enemy) ? "still there" : "out");
        if (!Alive(enemy))
            turn = 0;  // the next one can have his name
        return true;
    }
    return false;
}

// A man of ours who is down and not carried
inline CAISoldier *Casualty() {
    CAISoldier *pViewed = Viewed();
    for (auto *node = CSpawnManager::Get().GetCoreList().GetFirst(); node; node = node->GetNext())
        if (CAISoldier *pMan = node->info->GetAISoldier(); pMan && pMan->IsOut() && !pViewed->IsHostileTo(*pMan) && !pMan->IsCarried())
            return pMan;
    return nullptr;
}

inline bool Carrying() {
    for (auto *node = CSpawnManager::Get().GetCoreList().GetFirst(); node; node = node->GetNext())
        if (CAISoldier *pMan = node->info->GetAISoldier(); pMan && pMan->IsCarried())
            return true;
    return false;
}

// Where enemies come out of a hole in the wall (or a cellar) that an explosion closes: a grenade into it
inline bool CloseHole() {
    static std::map<const CSpawnNode *, int> tries;
    if (!IsUnlocked(CScriptManager::BUTTON_GRENADECURSOR))
        return false;
    for (auto it = CSpawnManager::Get()._SpawnNodeList.GetHead(); it; it++) {
        CSpawnNode &node = *it;
        if (!node._bDestructible || node._eStatus != CSpawnNode::ACTIVE || !node.GetStartLocator())
            continue;
        const ZeroVector3 at = node.GetStartLocator()->_position, from = Feet();
        const float away = Flat(at, from);
        if (away > 25.0f || tries[&node] >= 30)
            continue;
        // a grenade that comes into the hole's cell closes it: the points in there
        CAICell *const pCell = CAICellmap::Get().GetCell(at, nullptr, 2.0f);
        if (!pCell)
            continue;
        ZeroVector3 low, high;
        pCell->GetBounds(low, high);
        std::vector<ZeroVector3> inside;
        for (int i = 0; i < 49; i++) {
            const ZeroVector3 point(low.x + (high.x - low.x) * static_cast<float>(i % 7 + 1) / 8.0f, at.y,
                    low.z + (high.z - low.z) * static_cast<float>(i / 7 + 1) / 8.0f);
            if (pCell->ContainsPoint(&point, false, nullptr, false, 2.0f))
                inside.push_back(point);
        }
        const auto seen = [&](const ZeroVector3 &feet) {
            const auto isFree = [&](const ZeroVector3 &point) {
                return CursorUtil::IsLineFree(feet + ZeroVector3(0.0f, 1.6f, 0.0f), point + ZeroVector3(0.0f, 0.3f, 0.0f));
            };
            // another one each time: a grenade rolls
            std::vector<ZeroVector3> open;
            std::copy_if(inside.begin(), inside.end(), std::back_inserter(open), isFree);
            return open.empty() ? inside.end() : std::find_if(inside.begin(), inside.end(), [&](const ZeroVector3 &point) {
                return Flat(point, open[static_cast<size_t>(tries[&node]) * 7 % open.size()]) < 0.001f;
            });
        };
        const int now = tries[&node]++;
        Tell("a hole at %.1f %.1f %.1f, %.1f m away, x %.1f..%.1f z %.1f..%.1f, %d points", at.x, at.y, at.z, away, low.x, high.x,
                low.z, high.z, static_cast<int>(inside.size()));
        auto aim = seen(from);
        if (away < 9.0f || aim == inside.end() || now % 3 == 2) {
            // to the nearest place that sees into it, out of the blast
            std::vector<ZeroVector3> places;
            for (float r = 9.0f; r < 19.0f; r += 2.0f)
                for (float angle = 0.0f; angle < 6.2f; angle += 0.2f) {
                    const ZeroVector3 place = OnGround(at + ZeroVector3(std::cos(angle) * r, 0.0f, std::sin(angle) * r));
                    if (std::fabs(place.y - from.y) < 1.0f && CAICellmap::Get().GetCell(place, nullptr, 1.0f) &&
                            seen(place) != inside.end())
                        places.push_back(place);
                }
            std::sort(places.begin(), places.end(),
                    [&](const ZeroVector3 &a, const ZeroVector3 &b) { return Flat(a, from) < Flat(b, from); });
            if (places.empty())
                continue;
            const ZeroVector3 to = places[static_cast<size_t>(now) * 7 % places.size()];
            Tell("  a place that sees into it: %.1f %.1f", to.x, to.z);
            if (Point(to, 80.0f)) {
                Order();
                WaitUntilThere();
            }
            aim = seen(Feet());
            if (aim == inside.end())
                aim = seen(to);
        }
        if (aim != inside.end() && ThrowGrenade(*aim, 0.3f))
            for (int i = 0; i < 30 * 6 && node._eStatus != CSpawnNode::DESTROYED; i++)
                Step();
        Tell("the hole is %s", node._eStatus == CSpawnNode::DESTROYED ? "closed" : "still open");
        return true;
    }
    return false;
}

// What the hint on the screen asks for. False: nothing to do
inline bool FollowHint(CRC hint) {
    const auto is = [&](const char *name) { return hint == CRC((std::string("PR_script.tutorial.") + name).c_str()); };
    const std::vector<Enemy> enemies = Enemies();
    if (is("move_use_leftstick") || is("move_press_a"))
        return MoveToLocator("LOC_A_OBJ_MEET_BRAVO");
    if ((is("fire_press_x") || is("fire_press_a")) && !enemies.empty()) {
        FireAt(enemies[0].pos);
        Wait(90);
        return true;
    }
    if ((is("grenades_hold_x") || is("grenades_press_a") || is("grenades_select_frag")) && !enemies.empty())
        return Grenade(enemies[0]), true;
    if (is("buddy_use_leftstick") || is("buddy_press_black_white"))
        return BuddyTeams(), true;
    if (is("buddy_regroup_use_leftstick") || is("buddy_regroup_hold_a")) {  // also when a sector has split them again
        Point(Locator("LOC_F_OBJ_REGROUP"), 80.0f);
        const bool bPicked = Pick(fsw::input::kCross, "REGROUP");
        WaitUntilThere();
        return bPicked;
    }
    // A team that has left its corner has to go back: the mark is there again
    if (is("buddy_split_buddyteam1") || is("buddy_split_buddyteam2")) {
        const bool bFirst = is("buddy_split_buddyteam2");
        const char *const corner = bFirst ? "LOC_F_CORNER1" : "LOC_F_CORNER2";
        Choose(bFirst ? fsw::input::kUp : fsw::input::kLeft, 30);
        const std::vector<Objective> marks = Objectives();
        if (std::any_of(marks.begin(), marks.end(), [&](const Objective &o) { return Flat(o.pos, Locator(corner)) < 2.0f; }))
            GoTo(corner);
        return true;
    }
    if (is("suppress_dpad_right"))
        return Choose(fsw::input::kRight), true;
    if (is("suppress_dpad_up"))
        return Choose(fsw::input::kUp), true;
    if (is("m203_press_dpad_down"))
        return Choose(fsw::input::kLeft), true;
    if ((is("suppress_suppress_hold_rtrigger") || is("suppress_suppress_press_a") || is("precision_hold_rtrigger") ||
                is("precision_hold_rtrigger_wait") || is("m203_hold_rtrigger")) && !enemies.empty()) {
        Precision(enemies[0]);
        return true;
    }
    if (is("m203_hold_rtrigger_safehouse")) {
        // the blue bull's-eye on the wall of the enemy's house
        const CAnimProp *pIcon = CPropManager::Get().FindAnimProp(CRC("GB_anim_targeticon_M203"));
        return pIcon && Precision(ZeroVector3(pIcon->_WorldMtx.posit___), [] { return IsSet("ET_G_DONE"); });
    }
    if (is("switching_use_leftstick") || is("switching_press_leftstick") || is("switching_select_bravo")) {
        // the other fire team is called to the cursor
        if (MovementCursor()._State == CMovementCursor::INACTIVE_ACTST)
            Point(Feet() + ZeroVector3(4.0f, 0.0f, 0.0f), 6.0f);
        Pick(fsw::input::kL3, "ALPHA", fsw::input::kCross);
        return true;
    }
    if (is("switching_press_y")) {
        g_bLessonsOver = true;
        return Choose(fsw::input::kTriangle, 60), true;
    }
    if (is("interiors_stairs_moveto") || is("interiors_stairs_enter")) {
        // the cursor on the steps nearest to the mark at their foot
        const ZeroVector3 foot = Locator("LOC_H_OBJ1_STAIRCASE");
        if (Flat(Feet(), foot) > 3.0f)
            return false;
        CAICellmap &cellmap = CAICellmap::Get();
        for (float away = 0.5f; away < 5.0f; away += 0.5f)
            for (int i = 0; i < 16; i++) {
                const float angle = static_cast<float>(i) * 0.3926991f;
                const ZeroVector3 at = foot + ZeroVector3(std::cos(angle) * away, 0.0f, std::sin(angle) * away);
                CAICell *pCell = cellmap.GetCell(at, nullptr, 2.0f);
                if (!pCell || !pCell->IsStairs())
                    continue;
                Point(at, 20.0f);
                Order();
                WaitUntilThere();
                Wait(60);
                return true;
            }
        return false;
    }
    if (is("casualty_moveleftstick") || is("casualty_holda") || is("casualty_selectpickup")) {
        CAISoldier *pDown = Casualty();
        if (!pDown || Fight())
            return pDown != nullptr;
        for (const Enemy &enemy : enemies)
            if (enemy.known && enemy.exposed)
                return false;
        const ZeroVector3 at = pDown->GetFeetPos();
        Tell("%08x lies at %.1f %.1f", pDown->_pCore->_cCoreName.crc, at.x, at.z);
        if (Flat(at, Feet()) > 12.0f) {
            Advance(at, 15.0f);
            return true;
        }
        Point(at, 80.0f);
        CursorTo(at, 0.2f, 60);
        if (Pick(fsw::input::kCross, "PICK"))
            WaitUntilThere();
        return true;
    }
    if (is("bradley_hold_y") || is("bradley_select_bradley") || is("bradley_reselect"))
        return Vehicle() || Take(2);
    if (is("switching_switchfrombradley"))
        return Take(0) || Take(1);
    if (is("finale_hold_y"))
        return Take(3);
    if ((is("bradley_use_leftstick") || is("bradley_press_a")) && Vehicle()) {
        const ZeroVector3 from = Vehicle()->GetWorldPos();
        const std::vector<Objective> marks = Objectives();
        const auto nearest = std::min_element(marks.begin(), marks.end(),
                [&](const Objective &a, const Objective &b) { return Flat(a.pos, from) < Flat(b.pos, from); });
        if (nearest == marks.end())
            return false;
        Drive(nearest->pos);
        return true;
    }
    if ((is("bradley_firesector_press_x") || is("bradley_firesector_press_a") || is("finale_50cal_firesector")) && !enemies.empty()) {
        FireAt(enemies[0].pos);
        Wait(90);
        return true;
    }
    if ((is("bradley_cannon_rtrigger") || is("bradley_cannon_press_a")) && Vehicle())
        for (const Enemy &enemy : enemies)
            if (Cannon(enemy.pos))
                return true;
    // the page's first report is sent with the page's own button
    if (is("reporting_press_back") || is("press_back_for_map")) {
        Choose(fsw::input::kSelect, 30);
        return true;
    }
    if (is("interiors_window_info") && !enemies.empty()) {
        FireAt(enemies[0].pos);
        for (int i = 0; i < 30 * 15 && Alive(enemies[0]); i++)
            Step();
        return true;
    }
    return false;
}

// The first part of the mission is gone through; from the vehicle on it is a mission like the others, with a few hints
inline bool IsOver() {
    return IsSet("ET_J_CUBBYGUYS_DONE");
}

// How often a hint is followed before the pilot goes its own way
struct Followed {
    CRC last, before;
    int repeated = 0;

    // True: another one. Two that take turns, like those of the two Buddy Teams, are one: each asks for the other
    bool Is(CRC hint) {
        if (hint == last)
            return false;
        if (hint != before || hint == CRC())
            repeated = 0;
        before = last;
        last = hint;
        return true;
    }
    bool Again() { return last != CRC() && repeated++ < 6 && FollowHint(last); }
};

// One thing at a time: what the hint asks for, whoever is in sight, the way to the next mark. False: nothing to do for a while
inline bool Next() {
    static int idle = 0;
    static Followed followed;
    static ZeroVector3 ordered(0.0f, 0.0f, 0.0f), from(0.0f, 0.0f, 0.0f);
    g_bLesson = true;
    if (followed.Is(Hint())) {
        TellEnemies();
        Tell("%s", HintText().c_str());
    }
    if (followed.Again())
        return true;
    g_bLessonsOver |= IsUnlocked(CScriptManager::BUTTON_SWITCH);  // also after a load
    if (g_bLessonsOver && (Fight() || CloseHole()))
        return true;
    std::vector<Objective> objectives;
    for (const Objective &o : Objectives())
        if (!o.objective->IsObjectiveSecondary())
            objectives.push_back(o);
    CAISoldier *pViewed = Viewed();
    if (objectives.empty() || !pViewed) {
        if (++idle % 600 == 0) {
            Tell("nothing to do");
            TellEnemies();
            followed.repeated = 0;
            g_Tries.clear();
        }
        Step();
        return idle < 600;
    }
    const ZeroVector3 at = pViewed->GetFeetPos();
    const auto casevac = std::find_if(objectives.begin(), objectives.end(), [](const Objective &o) {
        return o.objective->GetObjectiveDescription() == CRC("PR_script.obj.casevac_carryhere");
    });
    if (casevac != objectives.end() && objectives.size() > 1) {
        if (Carrying() && Flat(casevac->pos, at) < 3.0f) {  // "Press and hold {A}": the medic takes him
            Point(casevac->pos);
            const bool bPicked = Pick(fsw::input::kCross, "CASEVAC") || Pick(fsw::input::kCross, "AID");
            for (int i = 0; bPicked && i < 60 * 30 && Viewed() && Carrying(); i++)
                Step();
            Tell(Viewed() && Carrying() ? "the wounded man is not taken" : "the wounded man is with the medic");
            Wait(10);
            return true;
        }
        if (Carrying())
            objectives = {*casevac};
        else
            objectives.erase(casevac);
    }
    const ZeroVector3 next = std::min_element(objectives.begin(), objectives.end(),
            [&](const Objective &a, const Objective &b) { return Flat(a.pos, at) < Flat(b.pos, at); })->pos;
    // Once more only if the last order brought him nearer: beside a wall the men line up away from the point
    // and after a while without progress whatever the distance
    const bool bAgain = idle % 30 == 29;
    if (bAgain || (Flat(next, at) >= 1.5f && (Flat(next, ordered) > 0.1f || Flat(from, at) > 1.0f))) {
        idle = bAgain ? idle + 1 : 0;
        ordered = next;
        from = at;
        if (!Advance(OnGround(next), g_bLessonsOver ? 15.0f : 60.0f))
            Wait(10);
        return true;
    }
    // there, but not where the mission wants us
    if (++idle % 6 == 3)
        for (const CBoxTriggerParser *pArea : AreasAt(OnGround(next)))
            if (!const_cast<CBoxTriggerParser *>(pArea)->PointInside(at)) {
                const ZeroVector3 middle(pArea->GetMatrix().posit___), way = middle - at;
                const float much = std::min(1.0f, static_cast<float>(idle / 6 + 1) * 0.6f / std::max(way.GetLengthXZ(), 0.1f));
                const ZeroVector3 to = OnGround(at + way * much);
                Tell("further into %08x (%.1f %.1f)", pArea->_cName.crc, middle.x, middle.z);
                CursorTo(to, 0.2f, 60);
                g_Way = {to};
                Order();
                Wait(60);
                break;
            }
    if (idle % 20 == 0) {
        Tell("waiting");
        for (auto *node = CSpawnManager::Get().GetCoreList().GetFirst(); node; node = node->GetNext()) {
            CAISoldier *pMan = node->info->GetAISoldier();
            if (!pMan || !pMan->_bPlayable || !pMan->_pSoldier || !pMan->_pSoldier->GetSoldier())
                continue;
            CSoldier *pBody = pMan->_pSoldier->GetSoldier();
            if (!pMan->IsOut() && !pBody->_pCarriedBody && !pMan->IsCarried())
                continue;
            Tell("  %s: state %d at %.1f %.1f%s%s, carries %08x, team %d%s", static_cast<const char *>(pBody->_DisplayName), pBody->_DmgState,
                    pMan->GetFeetPos().x, pMan->GetFeetPos().z, pMan->IsCarried() ? ", is carried" : "", pMan->_bSecure ? ", secure" : "",
                    pBody->_pCarriedBody ? pBody->_pCarriedBody->_cCoreName.crc : 0, pMan->GetTeam() ? pMan->GetTeam()->GetSoldierCount(true) : -1,
                    pMan->GetTeam() && g_HUD->GetTeam() && pMan->GetTeam()->GetRoot() == g_HUD->GetTeam()->GetRoot() ? ", the one in view" : "");
        }
        TellAreas();
        TellEnemies();
    }
    Wait(10);
    return true;
}

}  // namespace fswth::pilot::lessons
