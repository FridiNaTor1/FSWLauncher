// How a player leads men who can be hurt: from cover to cover, nobody into fire that isn't held down, first the wounded,
// ammunition while there is some near by.
#pragma once
#include <set>

#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/tests/losses.h"
#include "fswth/tests/squad_pilot.h"

namespace fswth::pilot::careful {

inline bool g_bOn = false;

// What was tried when; a mission that begins again from a save begins without it
inline uint32_t g_LastCoverAt = 0, g_NoMedicBefore = 0, g_SuppliedAt = 0;
inline std::map<uint32_t, uint32_t> g_Suppressed, g_Seen, g_Sectors;  // an enemy, and when last
inline std::map<uint32_t, std::pair<int, uint32_t>> g_Rescues;

// What a lost mission has taught, kept over its next beginning: who was in sight of a man who fell, and where men fell
inline std::map<uint32_t, ZeroVector3> g_Learnt;
inline std::vector<ZeroVector3> g_Fallen;
inline uint32_t g_LearntOf = 0;  // how many times
inline std::set<uint32_t> g_Met;  // of those, who has been there this time

inline void Learn(CAISoldier *pFallen) {
    const ZeroVector3 at = pFallen->GetFeetPos();
    if (g_Fallen.size() < 200)
        g_Fallen.push_back(at);
    for (const Enemy &enemy : Enemies(110.0f))
        if (const ZeroVector3 eye = enemy.Man()->GetEyePos(true, true); CursorUtil::IsLineFree(at + ZeroVector3(0.0f, 1.4f, 0.0f), eye))
            g_Learnt[enemy.core->_cCoreName.crc] = eye;
}

inline void Forget() {
    g_Met.clear();
    g_LearntOf++;
    g_LastCoverAt = g_NoMedicBefore = g_SuppliedAt = 0;
    g_Suppressed.clear();
    g_Sectors.clear();
    g_Seen.clear();
    g_Rescues.clear();
}

// Who can hit a man there: enemies who are known or seen, not held down, with a line to him and no cover between
struct Danger {
    ZeroVector3 eye;
    float weight;
};

inline std::vector<Danger> Dangers() {
    std::vector<Danger> dangers;
    for (const Enemy &enemy : Enemies(110.0f)) {
        uint32_t &seen = g_Seen[enemy.core->_cCoreName.crc];
        if (enemy.known || enemy.exposed)
            seen = Now() + 1;
        const bool bLearnt = g_Learnt.contains(enemy.core->_cCoreName.crc);
        if (bLearnt)
            g_Met.insert(enemy.core->_cCoreName.crc);
        if (!bLearnt && (!seen || Now() > seen + 30000))
            continue;
        CAISoldier *pMan = enemy.Man();
        const bool bHeldDown = pMan->_RulesHelper.IsSuppressed(false) || (pMan->GetTeam() && pMan->GetTeam()->_RulesHelper.IsSuppressed(false));
        dangers.push_back({pMan->GetEyePos(true, true), bHeldDown ? 0.25f : 1.0f});
    }
    for (const auto &[name, eye] : g_Learnt)  // who isn't there yet
        if (!g_Met.contains(name))
            dangers.push_back({eye, 0.7f});
    return dangers;
}

inline float ExposureAt(const ZeroVector3 &feet, const std::vector<Danger> &dangers) {
    float sum = 0.0f;
    for (const Danger &danger : dangers)
        if (CursorUtil::IsLineFree(feet + ZeroVector3(0.0f, 1.4f, 0.0f), danger.eye) &&
                CRulesManager::Get().GetCoverageByPos(feet, danger.eye, nullptr, nullptr, false, true) != COVERAGE_FULL)
            sum += danger.weight;
    int fallen = 0;
    for (const ZeroVector3 &pos : g_Fallen)
        fallen += Flat(pos, feet) < 3.0f && std::fabs(pos.y - feet.y) < 3.0f;
    return sum + 0.5f * static_cast<float>(std::min(fallen, 4));
}

// Nobody is known yet: whoever comes stands ahead, so what covers towards there is the better place
inline std::vector<Danger> Ahead(const std::vector<ZeroVector3> &path, const ZeroVector3 &from) {
    ZeroVector3 last = from;
    float gone = 0.0f;
    for (const ZeroVector3 &point : path) {
        gone += Flat(last, point);
        last = point;
        if (gone > 45.0f)
            break;
    }
    const float x = last.x - from.x, z = last.z - from.z, length = std::sqrt(x * x + z * z);
    std::vector<Danger> dangers;
    if (length > 1.0f)
        for (const float angle : {-0.5f, 0.0f, 0.5f}) {
            const float c = std::cos(angle) * 50.0f / length, s = std::sin(angle) * 50.0f / length;
            dangers.push_back({from + ZeroVector3(x * c - z * s, 1.5f, x * s + z * c), 0.3f});
        }
    return dangers;
}

inline float ExposureAhead(const ZeroVector3 &feet, const std::vector<Danger> &ahead) {
    float sum = 0.0f;
    for (const Danger &danger : ahead)
        if (CRulesManager::Get().GetCoverageByPos(feet, danger.eye, nullptr, nullptr, false, true) != COVERAGE_FULL)
            sum += danger.weight;
    return sum;
}

inline float Shield() {  // the weakest of the team in view
    float least = 1.0f;
    ZeroList<CCore *> men;
    if (CAITeam *pTeam = g_HUD->GetTeam())
        pTeam->GetSoldiersDeep(men, false);
    for (auto *core = men.GetFirst(); core; core = core->GetNext())
        if (CAISoldier *pMan = core->info->GetAISoldier(); pMan && !pMan->IsOut())
            least = std::min(least, pMan->_RulesHelper._Shield);
    return least;
}

inline bool IsCarrying() {
    return g_HUD->GetTeam() && g_HUD->GetTeam()->GetRoot()->IsCarryingDeep();
}

// Good cover isn't left while somebody who can hit the way on is still in sight; two minutes long, then it has to go on
inline bool Stays() {
    static ZeroVector3 s_At;
    static uint32_t s_Since = 0, s_Mission = 0;
    CAISoldier *pViewed = Viewed();
    if (!pViewed)
        return false;
    const ZeroVector3 at = pViewed->GetFeetPos();
    if (Flat(at, s_At) > 6.0f || Now() < s_Since || s_Mission != g_LearntOf)
        s_At = at, s_Since = Now(), s_Mission = g_LearntOf;
    return Now() < s_Since + 120000 && !IsCarrying() && ExposureAt(at, Dangers()) < 0.6f;
}

inline bool IsHit() {  // somebody shoots at the team and it is not covered
    ZeroList<CCore *> men;
    if (CAITeam *pTeam = g_HUD->GetTeam())
        pTeam->GetSoldiersDeep(men, false);
    for (auto *core = men.GetFirst(); core; core = core->GetNext())
        if (CAISoldier *pMan = core->info->GetAISoldier(); pMan && !pMan->IsOut() && pMan->_RulesHelper._bShieldActive && pMan->_RulesHelper._Shield < 0.95f)
            return true;
    return false;
}

struct Stop {
    ZeroVector3 pos;
    float along, exposure;
};

// Places at walls, corners and things to hide behind, not far from the way
inline std::vector<Stop> Stops(const std::vector<ZeroVector3> &path, const ZeroVector3 &start, float most, float aside, const std::vector<Danger> &dangers) {
    std::vector<std::pair<ZeroVector3, float>> points;  // of the way, one a metre
    float gone = 0.0f;
    ZeroVector3 last = start;
    for (const ZeroVector3 &point : path) {
        const float piece = Flat(last, point);
        for (float at = 0.0f; at < piece && gone + at < most; at += 1.0f)
            points.emplace_back(last + (point - last) * (at / piece), gone + at);
        gone += piece;
        last = point;
        if (gone > most)
            break;
    }
    std::vector<Stop> stops;
    ZeroList<CAICell *> cells;
    CAICellmap::Get().GetFullCellList(cells);
    for (auto *node = cells.GetFirst(); node; node = node->GetNext()) {
        CAICell *pCell = node->info;
        if (pCell->IsStairs() || pCell->IsBlocked() || Flat(pCell->GetPos(), start) > most + 25.0f)
            continue;
        for (int i = 0; i < pCell->GetEdgeCount(); i++) {
            CAICellEdge *pEdge = pCell->GetEdge(static_cast<unsigned char>(i));
            if (pEdge->IsNoOrder())
                continue;
            const float length = pEdge->GetLength();
            const auto add = [&](float part) {
                const ZeroVector3 pos = pEdge->_v1 + (pEdge->_v2 - pEdge->_v1) * part + pEdge->GetNormal() * 0.45f;
                float along = -1.0f, away = aside;
                for (const auto &[point, at] : points)
                    if (const float d = Flat(point, pos); d < away && std::fabs(point.y - pos.y) < 2.5f)
                        away = d, along = at;
                if (along >= 0.0f && !IsNoGo(pos))
                    stops.push_back({pos, along - 0.5f * away, 0.0f});
            };
            if (pEdge->IsCover() && pEdge->_pCoverZone) {
                add(0.5f);
                if (length >= 3.0f)
                    add(0.15f), add(0.85f);
            } else if (pEdge->IsClosed() && !pEdge->IsDynamic() && !pEdge->IsWorldEdge() && length > 1.0f) {
                CAICellmap &map = CAICellmap::Get();
                for (const bool bHigh : {false, true})
                    if (CAICellEdge *pNext = map.FindSharedClosedEdge(pCell, pEdge, bHigh, nullptr, nullptr); pNext && map.IsCorner(pEdge, pNext, bHigh))
                        add(bHigh ? 1.0f - 0.5f / length : 0.5f / length);
            }
        }
    }
    std::sort(stops.begin(), stops.end(), [](const Stop &a, const Stop &b) { return a.along > b.along; });
    if (stops.size() > 160)
        stops.resize(160);
    for (Stop &stop : stops)
        stop.exposure = ExposureAt(stop.pos, dangers);
    return stops;
}

// To the first of these places that the cursor gets to; others than these are no use. Stops waiting when somebody opens fire
// on the way and the place is no longer good.
inline bool SendTo(std::vector<const Stop *> stops, int most) {
    std::vector<ZeroVector3> tried;
    for (const Stop *pStop : stops) {
        if (!Viewed() || static_cast<int>(tried.size()) >= most)
            return false;
        if (std::any_of(tried.begin(), tried.end(), [&](const ZeroVector3 &pos) { return Flat(pos, pStop->pos) < 2.5f; }))
            continue;
        if (Path(Feet(), pStop->pos).empty())
            continue;
        tried.push_back(pStop->pos);
        const uint32_t begun = Now();
        bool bSent = false;
        ZeroVector3 to;
        struct Hooks {
            ~Hooks() { g_Accepts = nullptr, g_Interrupts = nullptr; }  // the mission can end on the way
        } hooks;
        g_Accepts = [&](const CMovementCursor &cursor) {
            to = cursor._PresentLocationData._LogicalPos;
            const std::vector<Danger> dangers = Dangers();
            const float there = ExposureAt(to, dangers);
            bSent = Flat(to, pStop->pos) < 2.0f || (cursor._CursorType != MOVEMENT_CURSOR_TYPE && there <= pStop->exposure + 0.1f) ||
                    (!dangers.empty() && there == 0.0f && ExposureAt(Feet(), dangers) > 0.0f);
            if (!bSent)
                Tell("no order: the cursor is at %.1f %.1f, kind %d, exposure %.1f, wanted %.1f %.1f", to.x, to.z, static_cast<int>(cursor._CursorType), there,
                        pStop->pos.x, pStop->pos.z);
            return bSent;
        };
        g_Interrupts = [&] {
            return bSent && Now() > begun + 4000 && IsHit() && ExposureAt(to, Dangers()) > 0.5f;
        };
        const bool bMoved = March(pStop->pos, 35.0f);
        if (bSent)
            return bMoved;
    }
    return false;
}

inline std::vector<const Stop *> InOrder(const std::vector<Stop> &stops, const std::function<float(const Stop &)> &worth) {
    std::vector<std::pair<float, const Stop *>> list;
    for (const Stop &stop : stops)
        if (const float w = worth(stop); w > -1e8f)  // every new try prefers other places a little
            list.emplace_back(w + (g_LearntOf < 2 ? 0.0f : static_cast<float>((static_cast<uint32_t>(&stop - stops.data()) * 2654435761u + g_LearntOf * 40503u) >> 16 & 7) - 3.5f), &stop);
    std::sort(list.begin(), list.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
    std::vector<const Stop *> out;
    for (const auto &[w, pStop] : list)
        out.push_back(pStop);
    return out;
}

// Behind the nearest thing that covers the team from all it knows of. False: it stands well or there is nothing.
inline bool TakeCover(float reach = 18.0f) {
    CAISoldier *pViewed = Viewed();
    if (!pViewed || !g_HUD->GetTeam())
        return false;
    const std::vector<Danger> dangers = Dangers();
    const ZeroVector3 at = pViewed->GetFeetPos();
    if (dangers.empty() || (!IsHit() && ExposureAt(at, dangers) == 0.0f))
        return false;
    std::vector<ZeroVector3> around;
    for (int i = 0; i < 12; i++)
        around.push_back(at + ZeroVector3(std::cos(static_cast<float>(i) * 0.5236f), 0.0f, std::sin(static_cast<float>(i) * 0.5236f)) * (i % 2 ? reach * 0.5f : 3.0f));
    std::vector<Stop> stops = Stops(around, at, 1000.0f, reach * 0.6f, dangers);
    const float here = ExposureAt(at, dangers);
    if (Now() < g_LastCoverAt + 6000 && g_LastCoverAt)
        return false;
    g_LastCoverAt = Now();
    const auto places = InOrder(stops, [&](const Stop &stop) {
        const float way = Flat(stop.pos, at);
        return way < reach && way > 0.8f && stop.exposure < here ? -way - stop.exposure * 25.0f : -1e9f;
    });
    Tell("into cover, exposure %.1f, shield %.2f, %zu places", here, Shield(), places.size());
    return SendTo(places, 3);
}

// Until the men have got over it, if they stand well
inline void Recover(int seconds = 12) {
    for (int i = 0; i < seconds * 30 && Viewed() && Shield() < 0.9f && !(i % 30 == 29 && IsHit()); i++)
        Step();
}

// Towards the goal as far as the next good place. The same answer as March.
inline bool Advance(const ZeroVector3 &goal, float most) {
    CAISoldier *pViewed = Viewed();
    if (!pViewed)
        return false;
    if (TakeCover())
        return true;
    Recover();
    if (!(pViewed = Viewed()))
        return false;
    const std::vector<Danger> dangers = Dangers();
    const ZeroVector3 at = pViewed->GetFeetPos();
    if (Flat(at, goal) < 6.0f)
        return March(goal, most);
    std::vector<ZeroVector3> path = OpenPath(at, goal);
    if (path.empty())
        path = PathNear(at, goal);
    if (path.empty())
        return March(goal, most);
    const std::vector<Danger> ahead = Ahead(path, at);
    const std::vector<Stop> stops = Stops(path, at, std::min(most, 24.0f), 9.0f, dangers);
    const auto places = InOrder(stops, [&](const Stop &stop) {
        if (stop.along < 1.5f || Flat(stop.pos, at) < 1.5f)
            return -1e9f;
        return std::min(stop.along, 18.0f) - stop.exposure * 14.0f - ExposureAhead(stop.pos, ahead) * 10.0f;
    });
    return SendTo(places, dangers.empty() ? 7 : 4) || (Viewed() && March(goal, 12.0f));
}

// The whole team fires at who has just shown himself, before anything else is tried
inline bool Engage() {
    if (!IsUnlocked(CScriptManager::BUTTON_FIRESECTOR) || !Viewed() || IsCarrying())
        return false;
    for (const Enemy &enemy : Enemies(80.0f)) {
        if (!(enemy.known || g_Learnt.contains(enemy.core->_cCoreName.crc)) || !enemy.exposed)
            continue;
        uint32_t &when = g_Sectors[enemy.core->_cCoreName.crc];
        if (when && Now() < when + 25000)
            continue;
        when = Now();
        for (const Enemy &other : Enemies(80.0f))  // those beside him are in it too
            if (Flat(other.pos, enemy.pos) < 8.0f)
                g_Sectors[other.core->_cCoreName.crc] = Now();
        FireAt(enemy.pos);
        for (int i = 0; i < 30 * 4 && Alive(enemy) && Viewed() && !IsHit(); i++)
            Step();
        return true;
    }
    return false;
}

// The other team keeps the enemy's head down while the one in view goes on. True: its fire lies there.
inline bool Suppress(const Enemy &enemy) {
    int own = 0;
    while (own < 2 && !GetUnit(own).IsViewed())
        own++;
    if (own > 1 || !GetUnit(1 - own).pTeam)
        return false;
    const ZeroVector3 from = GetUnit(1 - own).GetPos();
    if (Flat(from, enemy.pos) > 80.0f || !CursorUtil::IsLineFree(from + ZeroVector3(0.0f, 1.4f, 0.0f), enemy.Man()->GetEyePos(true, true)))
        return false;
    if (uint32_t &when = g_Suppressed[enemy.core->_cCoreName.crc]; when && Now() < when + 45000)
        return false;
    else
        when = Now();
    if (!Take(1 - own))
        return false;
    Tell("the other team holds down %08x", enemy.core->_cCoreName.crc);
    FireAt(enemy.pos);
    return Take(own);
}

inline CAISoldier *FindCasualty() {
    CAISoldier *pViewed = Viewed(), *pBest = nullptr;
    for (auto *node = CSpawnManager::Get().GetCoreList().GetFirst(); node && pViewed; node = node->GetNext())
        if (CAISoldier *pMan = node->info->GetAISoldier(); pMan && pMan->_Side == pViewed->_Side && pMan->_bPlayable && pMan->_bActive && pMan->IsKOd() &&
                !pMan->IsCarried() && !pMan->_bSecure &&
                (!pBest || Flat(pMan->GetFeetPos(), pViewed->GetFeetPos()) < Flat(pBest->GetFeetPos(), pViewed->GetFeetPos())))
            pBest = pMan;
    return pBest;
}

inline CCASEVAC *FindAidPlace(const ZeroVector3 &at) {
    CCASEVAC *pBest = nullptr;
    for (auto it = CCASEVACManager::Get().GetFirst(); it; ++it)
        if (CCASEVAC *const p = *it; p->IsEnabled() && p->TakesCasualties() &&
                (!pBest || Flat(p->GetPosition(), at) < Flat(pBest->GetPosition(), at)))
            pBest = p;
    return pBest;
}

// Picks up who lies there and brings him to a medic. True: something was done about it.
inline bool Rescue() {
    CAISoldier *pViewed = Viewed();
    if (!pViewed)
        return false;
    if (IsCarrying()) {
        CCASEVAC *pPlace = FindAidPlace(pViewed->GetFeetPos());
        if (static uint32_t s_Told = 0; !pPlace && Now() / 30000 != s_Told) {
            s_Told = Now() / 30000;
            for (auto it = CCASEVACManager::Get().GetFirst(); it; ++it) {
                CAISoldier *pMedic = (*it)->GetMedicAI();
                Tell("aid place at %.1f %.1f: %s, medic %08x%s%s", (*it)->GetPosition().x, (*it)->GetPosition().z, (*it)->IsEnabled() ? "enabled" : "off",
                        (*it)->GetMedic() ? (*it)->GetMedic()->_cCoreName.crc : 0, pMedic ? "" : " (not there)", pMedic && pMedic->IsOut() ? " (down)" : "");
            }
        }
        if (!pPlace || Now() < g_NoMedicBefore)
            return false;
        const ZeroVector3 to = pPlace->GetPosition();
        Tell("to the medic at %.1f %.1f, %.0f m", to.x, to.z, Flat(to, pViewed->GetFeetPos()));
        const uint32_t begun = Now();
        float nearest = 1e9f;
        int still = 0;
        while (Viewed() && IsCarrying() && pPlace->IsEnabled() && still < 4 && Now() < begun + 400000) {
            const float away = Flat(pPlace->GetPosition(), Feet());
            if (away < 3.0f) {
                CAITeam *pTeam = g_HUD->GetTeam();
                Wait(30);
                Push(fsw::input::kCross, 2, 30);
                for (int i = 0; i < 90 * 30 && Viewed() && g_HUD->GetTeam() == pTeam && pTeam->GetRoot()->IsCarryingDeep(); i++)
                    Step();
                still++;
                if (IsCarrying())
                    March(pPlace->GetPosition(), 20.0f);
                continue;
            }
            Advance(pPlace->GetPosition(), 25.0f);
            const float now = Viewed() ? Flat(pPlace->GetPosition(), Feet()) : 0.0f;
            still = now < nearest - 1.0f ? 0 : still + 1;
            nearest = std::min(nearest, now);
        }
        if (IsCarrying())
            Tell("the wounded man is not taken"), g_NoMedicBefore = Now() + 60000;
        else
            Tell("the wounded man is with the medic");
        return true;
    }
    CAISoldier *pDown = FindCasualty();
    const CCASEVACManager &casevac = CCASEVACManager::Get();
    if (!pDown || !(casevac._bActivateCasevac || casevac._CASEVACHereList.GetCount() > 0))
        return false;
    if (ExposureAt(pDown->GetFeetPos(), Dangers()) >= 1.0f)  // first those who shoot there
        return false;
    auto &[tries, later] = g_Rescues[pDown->_pCore->_cCoreName.crc];
    if (tries >= 8 || Now() < later)
        return false;
    tries++;
    later = Now() + 5000;
    const ZeroVector3 at = pDown->GetFeetPos();
    Tell("%s lies at %.1f %.1f, %.0f m away", Losses::Describe(pDown->_pCore->_cCoreName.crc).c_str(), at.x, at.z, Flat(at, pViewed->GetFeetPos()));
    for (int i = 0; i < 6 && Viewed() && Flat(at, Feet()) > 10.0f; i++)
        Advance(at, 20.0f);
    if (!Viewed() || Flat(at, Feet()) > 14.0f || pDown->IsCarried())
        return true;
    Look(at, 0.3f);
    const std::vector<ZeroVector3> path = PathNear(Feet(), at);
    for (const ZeroVector3 &point : path)
        PushCursor(MovementCursor(), point, 0.5f, 90);
    PushCursor(MovementCursor(), at, 0.3f, 90);
    if (MovementCursor()._CursorType != AID_CURSOR_TYPE) {
        Tell("the cursor finds nobody there, kind %d", static_cast<int>(MovementCursor()._CursorType));
        Push(fsw::input::kCircle, 2, 20);
        return true;
    }
    if (!Pick(fsw::input::kCross, "PICK"))
        return true;
    for (int i = 0; i < 30 * 40 && Viewed() && !IsCarrying(); i++)
        Step();
    Tell("he is %s", IsCarrying() ? "on a shoulder" : "not picked up");
    if (IsCarrying())
        tries = 0;
    return true;
}

// Magazines: true when the team in view is short of them
inline bool IsShort() {
    ZeroList<CCore *> men;
    if (CAITeam *pTeam = g_HUD->GetTeam())
        pTeam->GetSoldiersDeep(men, false);
    for (auto *core = men.GetFirst(); core; core = core->GetNext()) {
        CSoldier *pBody = core->info->GetSoldier();
        CWeapon *pWeapon = pBody ? pBody->GetWeapon() : nullptr;
        if (!pWeapon || pWeapon->_pParams->bulletType == AMMO_NONE || !pBody->GetInventory())
            continue;
        const int have = pBody->GetInventory()->GetCount(pWeapon->_pParams->bulletType), most = pBody->GetInventory()->GetMaxCount(pWeapon->_pParams->bulletType);
        if (most > 0 && have * 4 < most)
            return true;
    }
    return false;
}

}  // namespace fswth::pilot::careful
