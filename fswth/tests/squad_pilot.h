// What it takes to lead the whole squad through a mission: teams, vehicles, ground that is marked off
#pragma once
#include <cxxabi.h>
#include <functional>
#include <map>

#include "fswth/tests/pilot.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/cinematics/CCinemaPlayElement.h"
#include "fswth/cinematics/CIncidentalCinematic.h"
#include "fswth/hud/cursors/HUDCursorPrecisionFire.h"
#include "fswth/hud/cursors/HUDCursorVehicleMove.h"
#include "fswth/hud/hud_indicators/HUDRadar.h"
#include "fswth/hud/hud_misc/HUDFacade.h"
#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CReportingManager.h"
#include "fswth/script/CGroupManager.h"

namespace fswth::pilot {

// A vehicle's way
inline std::vector<ZeroVector3> VehiclePath(ZeroVector3 from, ZeroVector3 to) {
    CAIPath path;
    ZeroList<ZeroVector3> points;
    std::vector<ZeroVector3> result;
    CAICellmap::Get()._bHideWeakCells = true;
    const auto found = CAIPathfinder::Get().Pathfind(&from, &to, &path, nullptr, true, false, nullptr, nullptr, nullptr, 5.0f,
            GRAPH_VEHICLES, true, nullptr);
    CAICellmap::Get()._bHideWeakCells = false;
    if (found == CAIAStar<unsigned short>::SEARCH_FAILURE)
        return result;
    path.GetPointPath(points);
    for (auto *node = points.GetFirst(); node; node = node->GetNext())
        result.push_back(node->info);
    return result;
}

// To the place nearest to the point that one can go to: a mark may hang in the air or stand in a wall
inline std::vector<ZeroVector3> PathNear(const ZeroVector3 &from, const ZeroVector3 &to) {
    ZeroList<CAICell *> cells;
    CAICellmap::Get().GetFullCellList(cells);
    std::vector<std::pair<float, ZeroVector3>> places;
    for (auto *node = cells.GetFirst(); node; node = node->GetNext())
        if (const ZeroVector3 pos = node->info->GetPos(); Flat(pos, to) < 40.0f)
            places.emplace_back(Flat(pos, to) + std::fabs(pos.y - to.y), pos);
    std::sort(places.begin(), places.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    for (size_t i = 0; i < std::min<size_t>(places.size(), 60); i++)
        if (std::vector<ZeroVector3> path = Path(from, places[i].second); !path.empty())
            return path;
    return {};
}

// Pushes the cursor to the point; how far away it stays
template <typename Cursor>
inline float PushCursor(Cursor &cursor, const ZeroVector3 &point, float close, int frames) {
    float best = 1e9f;
    int still = 0;
    for (int i = 0; i < frames; i++) {
        g_Hold = {};
        if (cursor._State == Cursor::INACTIVE_ACTST) {
            if (i % 20)  // the cursor comes when the stick leaves its middle
                g_Hold.ly = 1;
            TurnTo(point);
            Step();
            continue;
        }
        const ZeroVector3 at = cursor._PresentLocationData._WorldPos;
        const float away = Flat(point, at);
        if (away < close)
            break;
        if (away < best - 0.05f)
            best = away, still = 0;
        else if (++still > 25)
            break;
        ZeroVector3 ahead = at - ZeroVector3(cursor._CamMat.posit___);
        const float distance = ahead.GetLength();
        ahead = ahead * (1.0f / std::max(ahead.GetLengthXZ(), 0.01f));
        const ZeroVector3 way = point - at;
        constexpr float TIME = 0.033f * 4.0f;  // to be there in four frames
        const float y = (way.x * ahead.x + way.z * ahead.z) / ((s_VertSpeedFactor * distance + s_MinVertSpeed) * TIME);
        const float x = (way.x * cursor._Right2D.x + way.z * cursor._Right2D.z) /
                ((s_HorizSpeedFactor * distance + s_MinHorizSpeed) * TIME);
        const float most = std::max({1.0f, std::fabs(x), std::fabs(y)});
        g_Hold.lx = Stick(x / most);
        g_Hold.ly = Stick(-y / most);
        const ZeroVector3 &view = touch_hands::g_bOn && away > 4.0f ? point : at;
        if (std::fabs(AngleTo(view)) > 0.35f)
            TurnTo(view);
        touch_hands::g_pGround = &point;
        Step();
        touch_hands::g_pGround = nullptr;
    }
    g_Hold = {};
    return Flat(point, cursor._PresentLocationData._WorldPos);
}

// What the team and its soldiers are doing, or only what may not be interrupted
inline std::string Actions(CAITeam *pTeam, bool bAtomic) {
    std::string text;
    const auto add = [&](CAIActor *pActor, const char *who) {
        for (auto &queue : pActor->_ActionQueues)
            for (auto *node = queue.GetFirst(); node; node = node->GetNext())
                if (CAIAction *p = node->info.GetPtr(); p && !p->_bFinished && !p->_bVirtual && (!bAtomic || p->_bAtomic)) {
                    int status = 0;
                    char *name = abi::__cxa_demangle(typeid(*p).name(), nullptr, nullptr, &status);
                    text += std::string(" ") + who + ":" + (name ? name + 7 : "?");
                    std::free(name);
                }
    };
    add(pTeam, "team");
    for (CAITeam *pBuddies : pTeam->_pBuddyTeams)
        if (pBuddies)
            add(pBuddies, "half");
    for (auto *node = pTeam->_Soldiers.GetFirst(); node; node = node->GetNext())
        if (CAISoldier *pSoldier = node->info->GetAISoldier())
            add(pSoldier, "man");
    return text;
}

// A man on his way: what the way waits for
inline std::string OnTheWay(CAISoldier *pMan) {
    CAISoldierPathAction *pPath = pMan->GetPathActionPtr();
    if (!pPath)
        return {};
    char line[400];
    CHuman *pBody = pMan->_pSoldier;
    const ZeroVector3 at = pMan->GetFeetPos(), to = pPath->_Data._Target;
    CAIAction *pTeamAction = pPath->_Data._TeamAction.GetPtr();
    std::snprintf(line, sizeof line, " <%08x (%s) at %.2f %.2f to %.2f %.2f, path state %d, stuck %.1f s %d times, delay %.1f, team action %s, mode %d idle %d wanted %d, move wanted %d, moves %d>",
            pMan->_pCore->_cCoreName.crc, pBody->_DisplayName.GetString(), at.x, at.z, to.x, to.z, static_cast<int>(pPath->_State), pPath->_StuckTime,
            static_cast<int>(pPath->_StuckRetries), pPath->_Data._StartDelay, pTeamAction ? typeid(*pTeamAction).name() : "none", pBody->_pAnim->_Mode,
            pBody->_pAnim->_Idle, pBody->_IdleReq, pBody->_MoveReq, static_cast<int>(pBody->IsMoving()));
    std::string text = line;
    for (const auto &queue : pMan->_ActionQueues)
        for (auto *node = queue.GetFirst(); node; node = node->GetNext())
            if (CAIAction *pAction = node->info.GetPtr())
                text += std::string(" ") + typeid(*pAction).name() + (pAction->_bStarted ? "" : " (waits)");
    return text;
}

// The scenes that keep the player from giving orders, and what they are still at
inline std::string Scenes() {
    std::string text;
    char line[200];
    for (auto *node = CCinematicManager::Get()._NowPlayingCinematics.GetFirst(); node; node = node->GetNext()) {
        CIncidentalCinematic *pScene = node->info->GetIncidental();
        if (!pScene || !(pScene->_pSetup->_bRestrictOrders || pScene->_pSetup->_bCinematicMode))
            continue;
        std::snprintf(line, sizeof line, " %08x%s:", pScene->_Name.crc, pScene->_bKilled ? " (ending)" : "");
        text += line;
        for (auto *element = pScene->_UpdatingElementList.GetFirst(); element; element = element->GetNext()) {
            const CCinemaPlayElement *p = element->info;
            std::snprintf(line, sizeof line, " %d(%08x%s)", static_cast<int>(p->_pSetup->_DataType), p->_pSetup->_cName.crc, p->_bStarted ? "" : " not begun");
            text += line;
            if (CAISoldier *pMan = p->_pCore ? p->_pCore->GetAISoldier() : nullptr)
                text += OnTheWay(pMan);
        }
    }
    return text;
}

// Whether an order to where the cursor stands is worth giving, and whether to stop waiting for a team on its way
inline std::function<bool()> g_IsHot;  // whether the team goes firing ("HOT") instead of in formation
inline std::function<bool(const CMovementCursor &)> g_Accepts;
inline std::function<bool()> g_Interrupts;

// Until nobody of the team has moved for a second, or it is another one that is in view: that one
inline CAITeam *WaitUntilThere(CAITeam *pTeam) {
    ZeroVector3 last;
    for (int i = 0, still = 0; i < 30 * 40 && still < 30 && g_HUD->GetTeam() == pTeam && pTeam; i++) {
        Step();
        if (g_HUD->GetTeam() != pTeam || (g_Interrupts && g_Interrupts()))  // dissolved
            break;
        ZeroVector3 sum;
        for (auto *node = pTeam->_Soldiers.GetFirst(); node; node = node->GetNext())
            if (CAISoldier *pSoldier = node->info->GetAISoldier())
                sum += pSoldier->GetFeetPos();
        still = (sum - last).GetLength() < 0.02f && !pTeam->IsBusyAtomic(true) ? still + 1 : 0;
        last = sum;
    }
    return g_HUD->GetTeam();
}

// Marked off for the team in view
inline bool IsNoGo(const ZeroVector3 &point) {
    CMovementCursor &cursor = MovementCursor();
    CAISoldier *pViewed = Viewed();
    return pViewed && (cursor.IsTempNoGo(point, pViewed) || cursor.IsPermNoGo(point, pViewed));
}

// Whether the way leads through a place nobody may be sent to; a team that stands in one gets out of it
// if the cursor reaches the other side
inline bool CrossesNoGo(const std::vector<ZeroVector3> &path) {
    float gone = 0.0f;
    bool bOut = false;
    for (size_t i = 1; i < path.size(); i++) {
        const float piece = Flat(path[i - 1], path[i]);
        for (float at = 0.0f; at < piece; at += 1.5f) {
            const bool bNoGo = IsNoGo(path[i - 1] + (path[i] - path[i - 1]) * (at / piece));
            if (bNoGo && (bOut ? gone + at > 3.0f : gone + at > 18.0f))
                return true;
            bOut |= !bNoGo;
        }
        gone += piece;
    }
    return !bOut && gone > 3.0f;
}

// The way there, around such places if it can be done with one place between
inline std::vector<ZeroVector3> OpenPath(const ZeroVector3 &from, const ZeroVector3 &to) {
    const std::vector<ZeroVector3> direct = Path(from, to);
    if (direct.empty() || !CrossesNoGo(direct))
        return direct;
    static ZeroVector3 s_Goal, s_Between;  // stays with its choice
    static bool s_bChosen = false;
    if (s_bChosen && Flat(s_Goal, to) < 1.0f && Flat(s_Between, from) > 3.0f) {
        std::vector<ZeroVector3> path = Path(from, s_Between);
        if (!path.empty() && !CrossesNoGo(path))
            return path;
    }
    s_bChosen = false;
    ZeroList<CAICell *> cells;
    CAICellmap::Get().GetFullCellList(cells);
    std::vector<std::pair<float, ZeroVector3>> places;
    for (auto *node = cells.GetFirst(); node; node = node->GetNext())
        if (const ZeroVector3 pos = node->info->GetPos(); Flat(pos, from) > 3.0f)
            places.emplace_back(Flat(pos, from) + (IsNoGo(from) ? 0.0f : Flat(pos, to)), pos);  // out of it first
    std::sort(places.begin(), places.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    for (size_t i = 0; i < std::min<size_t>(places.size(), 1500); i++) {
        if (IsNoGo(places[i].second))
            continue;
        std::vector<ZeroVector3> path = Path(from, places[i].second);
        if (path.empty() || CrossesNoGo(path))
            continue;
        if (IsNoGo(from))
            return path;
        const std::vector<ZeroVector3> rest = Path(places[i].second, to);
        if (rest.empty() || CrossesNoGo(rest))
            continue;
        s_Goal = to, s_Between = places[i].second, s_bChosen = true;
        Tell("around what is off limits, by %.1f %.1f %.1f", s_Between.x, s_Between.y, s_Between.z);
        return path;
    }
    return direct;
}

// Sends the team towards the point, as far along its way as the cursor goes, and waits until it is there.
inline bool March(const ZeroVector3 &goal, float most = 25.0f) {
    CAITeam *pTeam = g_HUD->GetTeam();
    CAISoldier *pLeader = pTeam ? pTeam->GetLeader() : nullptr;
    if (!pLeader || !IsUnlocked(CScriptManager::ANALOG_MOVEMENT) || !IsUnlocked(CScriptManager::BUTTON_MOVEORDER))
        return false;
    for (int i = 0; i < 30 * 30 && !pTeam->GetRoot()->_bAllowOrders; i++)  // a scene
        Step();
    if (pTeam != g_HUD->GetTeam() || pLeader != pTeam->GetLeader())
        return false;
    if (touch_hands::g_bOn)
        most = std::max(most, touch_hands::g_Reach);
    const ZeroVector3 start = pLeader->GetFeetPos();
    std::vector<ZeroVector3> path = OpenPath(start, goal);
    if (path.empty())
        path = PathNear(start, goal);
    if (path.empty()) {
        Tell("no path to %.1f %.1f %.1f", goal.x, goal.y, goal.z);
        path.push_back(goal);
    }
    while (path.size() > 1 && Flat(path.front(), start) < 1.0f)
        path.erase(path.begin());
    // An order to where the team stands already leads nowhere: the next one goes past that corner
    static std::map<int, std::pair<ZeroVector3, int>> s_Stuck;
    auto &[stuckAt, stuckTimes] = s_Stuck[g_Player];
    if (Flat(stuckAt, start) > 1.0f)
        stuckTimes = 0;
    stuckAt = start;
    for (const float past = 1.5f * static_cast<float>(stuckTimes++ % 4); path.size() > 1 && Flat(path.front(), start) < past;)
        path.erase(path.begin());
    // The last steps with the cursor straight at the goal every other time: the way may end beside something it lies on
    static int s_Close = 0;
    if (Flat(start, goal) < 6.0f && ++s_Close % 2 && !IsNoGo(goal))
        path = {goal};
    const ZeroVector3 first = path.front();
    for (int i = 0; i < 60 && std::fabs(AngleTo(first)) > 0.3f; i++) {
        TurnTo(first);
        Step();
    }
    g_Hold = {};
    float gone = 0.0f;
    ZeroVector3 last = start;
    for (const ZeroVector3 &point : path) {
        ZeroVector3 to = point;
        const float piece = Flat(last, point);
        if (gone + piece > most)
            to = last + (point - last) * ((most - gone) / piece);
        gone += piece;
        last = point;
        if (PushCursor(MovementCursor(), to, 0.6f, 150) > 1.5f || gone >= most)
            break;
    }
    const CMovementCursor &cursor = MovementCursor();
    const auto isOffLimits = [&] {
        return cursor._CursorType == TEMP_NO_GO_CURSOR_TYPE || cursor._CursorType == PERM_NO_GO_CURSOR_TYPE;
    };
    if (cursor._State != CMovementCursor::INACTIVE_ACTST && isOffLimits()) {  // to the other side of it, or up to it
        const auto at = [&](float length) {
            ZeroVector3 from = start;
            for (const ZeroVector3 &point : path) {
                const float piece = Flat(from, point);
                if (length < piece)
                    return from + (point - from) * (length / piece);
                length -= piece;
                from = point;
            }
            return from;
        };
        const float reached = Flat(cursor._PresentLocationData._WorldPos, start);
        for (const float more : {4.0f, 8.0f, 12.0f, 16.0f, 20.0f, -3.0f, -6.0f, -9.0f, -12.0f}) {
            const ZeroVector3 to = at(reached + more);
            if (reached + more < 2.0f || IsNoGo(to))
                continue;
            if (PushCursor(MovementCursor(), to, 0.6f, 150) < 1.5f && !isOffLimits())
                break;
        }
        if (isOffLimits()) {
            Tell("off limits, towards %.1f %.1f %.1f", goal.x, goal.y, goal.z);
            Push(fsw::input::kCircle, 2, 30);
            return false;
        }
    }
    if (!Viewed() || !(pTeam = g_HUD->GetTeam()))  // down in the meantime
        return false;
    if (cursor._State == CMovementCursor::INACTIVE_ACTST) {
        Tell("no cursor%s%s", CHUDCmd::Get().IsBusyIndicatorShowing() ? (", busy:" + Actions(pTeam, true)).c_str() : "",
                pTeam->GetRoot()->_bAllowOrders ? "" : (", scene" + Scenes()).c_str());
        return false;
    }
    const ZeroVector3 target = cursor._PresentLocationData._LogicalPos;
    if (g_Accepts && !g_Accepts(cursor)) {
        Push(fsw::input::kCircle, 2, 4);
        return false;
    }
    const bool bHot = g_IsHot && Flat(target, start) > CRulesManager::Get().RANGE_HOTMOVE + 0.5f && g_IsHot();
    Tell("%s to %.1f %.1f %.1f, cursor %d, %.1f m%s", bHot ? "rush" : "order", target.x, target.y, target.z, static_cast<int>(cursor._CursorType), Flat(target, start),
            cursor._bAtValidPos ? "" : ", not valid");
    if (!bHot || !Pick(fsw::input::kCross, "HOT"))
        Push(fsw::input::kCross);
    pTeam = WaitUntilThere(pTeam);
    pLeader = pTeam ? pTeam->GetLeader() : nullptr;
    return pLeader && Flat(pLeader->GetFeetPos(), start) > 0.5f;
}

// Who stands in the squad's place Alpha, Bravo, Charlie or Delta (0..3)
struct Unit {
    CAITeam *pTeam = nullptr;
    CCore *pVehicle = nullptr;

    explicit operator bool() const { return pTeam || pVehicle; }
    bool IsViewed() const { return pTeam ? g_HUD->GetTeam() == pTeam : pVehicle && CHUDCmd::Get().GetViewedCore() == pVehicle; }
    ZeroVector3 GetPos() const { return pTeam ? pTeam->GetLeader()->GetFeetPos() : pVehicle->_pActor->GetWorldPos(); }
};

inline Unit GetUnit(int place) {
    CFactionManager &factions = CFactionManager::Get();
    const CRC groups[] = {factions.GetLocalAlpha(), factions.GetLocalBravo(), factions.GetLocalCharlie(), factions.GetLocalDelta()};
    Unit unit;
    if (groups[place] == CRC(0))
        return unit;
    unit.pTeam = CGroupManager::Get().FindTeamByGroup(groups[place]);
    if (unit.pTeam && (!unit.pTeam->GetLeader() || unit.pTeam->IsOut()))
        unit.pTeam = nullptr;
    if (!unit.pTeam)
        unit.pVehicle = HUDFacade::FindUserVehicle(groups[place]);
    if (unit.pVehicle && !HUDUtil::IsVehicleControllable(unit.pVehicle))
        unit.pVehicle = nullptr;
    return unit;
}

// Which of the players at this machine leads it
inline int GetLeadingPlayer(const Unit &unit) {
    for (int player = 0; player < local_players::Count(); player++) {
        const local_players::Scope turn(player);
        for (auto *node = CPlayerManager::Get().GetLocalPlayer()->_controlledCoreList.GetFirst(); node; node = node->GetNext())
            if (unit.pTeam ? node->info->_pActor && node->info->GetAISoldier() && node->info->GetAISoldier()->GetTeam() &&
                            node->info->GetAISoldier()->GetTeam()->GetRoot() == unit.pTeam : node->info == unit.pVehicle)
                return player;
    }
    return g_Player;
}

// Alpha and Bravo change places with a push; the others are picked on the map, which begins with the one looked at
inline bool Take(int place) {
    const Unit unit = GetUnit(place);
    if (!unit)
        return false;
    if (const int player = GetLeadingPlayer(unit); player != g_Player) {
        g_Hold = PadState();
        Act(player);
        Tell("player %d", player + 1);
        Wait(10);
    }
    for (int i = 0; i < 3 && !unit.IsViewed() && place < 2; i++)
        Push(fsw::input::kTriangle, 2, 30);
    if (!unit.IsViewed()) {
        Look(unit.GetPos());
        g_Hold.buttons = fsw::input::kTriangle;
        for (int k = 0; k < 25; k++)
            Raw();
        HUDRadar &map = *g_HUDRadar;
        const auto isPicked = [&] {
            CAITeam *pTeam = map._pSelectedTeam.GetAITeam();
            return unit.pTeam ? pTeam && pTeam->GetRoot() == unit.pTeam : map._pSelectedVehicleCore == unit.pVehicle;
        };
        if (touch_hands::g_bOn) {
            g_Hold = {};
            for (int k = 0; k < 4; k++)
                Raw();
            if (map._bVisible)
                touch_hands::g_Hands.TapMap(map.CalcScreenPos(unit.GetPos()));
            else
                Tell("the map does not open");
            for (int k = 0; k < 12; k++)
                Raw();
        }
        for (int i = 0; i < 6 && !touch_hands::g_bOn && (!isPicked() || !map._bVisible); i++) {  // from the one picked towards the one wanted
            CAITeam *pTeam = map._bVisible ? map._pSelectedTeam.GetAITeam() : g_HUD->GetTeam();
            CCore *pVehicle = map._bVisible ? map._pSelectedVehicleCore : CHUDCmd::Get().GetViewedCore();
            const ZeroVector3 from = pTeam && pTeam->GetLeader() ? pTeam->GetLeader()->GetFeetPos()
                    : pVehicle && pVehicle->_pActor ? pVehicle->_pActor->GetWorldPos() : map._WorldCenter;
            const ZeroVector3 way = (unit.GetPos() - from).GetNormalizeXZ();
            g_Hold.lx = Stick(way.Dot(map._Right2D));
            g_Hold.ly = Stick(-way.Dot(map._Front2D));
            for (int k = 0; k < 4; k++)
                Raw();
            g_Hold.lx = g_Hold.ly = 0x80;
            for (int k = 0; k < 8; k++)
                Raw();
        }
        g_Hold = {};
        for (int k = 0; k < 60 && !Playing(); k++)  // the map is a page
            Raw();
        Wait(30);
    }
    if (!unit.IsViewed())
        Tell("can't take over %d", place);
    return unit.IsViewed();
}

inline CAIVehicle *Vehicle() {
    CCore *pCore = CHUDCmd::Get().GetViewedCore();
    return pCore ? pCore->GetAIVehicle() : nullptr;
}

// Whether a vehicle may take this way
inline std::function<bool(const std::vector<ZeroVector3> &)> g_IsSafe;

// Sends the vehicle in view towards the point; how far it went. bOnlySafe: not when the cursor came to lie elsewhere, over a mine
inline float SendVehicle(const ZeroVector3 &goal, bool bStraight = false, bool bOnlySafe = false) {
    HUDCursorVehicleMove &cursor = *g_HUDCursorVehicleMove;
    CAIVehicle *pVehicle = Vehicle();
    if (!pVehicle)
        return 25.0f;  // lost in the meantime
    const ZeroVector3 start = pVehicle->GetWorldPos();
    std::vector<ZeroVector3> path;
    if (!bStraight)
        path = VehiclePath(start, goal);
    if (path.empty()) {
        if (!bStraight)
            Tell("no way for the vehicle");
        path.push_back(goal);
    }
    constexpr float NEAR = 7.0f, FAR = 25.0f;  // the vehicle covers what is nearer
    ZeroVector3 from = start;
    float gone = 0.0f;
    bool bLooked = false;
    for (const ZeroVector3 &point : path) {
        const float piece = Flat(from, point);
        if (gone + piece < NEAR && &point != &path.back()) {
            gone += piece;
            from = point;
            continue;
        }
        const ZeroVector3 to = gone + piece > FAR ? from + (point - from) * ((FAR - gone) / piece) : point;
        if (!bLooked)
            Look(to, 0.3f);
        bLooked = true;
        gone += piece;
        from = point;
        if (PushCursor(cursor, to, 0.8f, 150) > 2.0f || gone >= FAR)
            break;
    }
    const ZeroVector3 target = cursor._PresentLocationData._WorldPos;
    Tell("vehicle to %.1f %.1f %.1f%s", target.x, target.y, target.z, cursor.IsActive() ? "" : ", no cursor");
    if (const std::vector<ZeroVector3> way = VehiclePath(start, target); bOnlySafe && g_IsSafe && (way.empty() || !g_IsSafe(way))) {
        Tell("not over a mine");
        return 0.0f;
    }
    Push(fsw::input::kCross);
    for (int i = 0; i < 30 * 40 && Vehicle() == pVehicle && (i < 45 || pVehicle->GetVehiclePathActionPtr()); i++)
        Step();
    return Vehicle() == pVehicle ? Flat(pVehicle->GetWorldPos(), start) : FAR;
}

// The same, and out into the open first when something is in its way
inline float Drive(const ZeroVector3 &goal) {
    const float gone = SendVehicle(goal);
    static std::map<int, int> s_Tries;
    if (gone >= 1.5f || !Vehicle())
        return gone;
    const ZeroVector3 start = Vehicle()->GetWorldPos();
    std::vector<std::pair<float, int>> sides;  // where it was least often, then the nearest to the goal
    for (int side = 0; side < 8; side++) {
        const float angle = 0.7853982f * static_cast<float>(side);
        const ZeroVector3 open = start + ZeroVector3(std::cos(angle), 0.0f, std::sin(angle)) * 11.0f;
        sides.emplace_back(static_cast<float>(s_Tries[side]) * 1000.0f + Flat(open, goal), side);
    }
    std::sort(sides.begin(), sides.end());
    for (const auto &[order, side] : sides) {
        const float angle = 0.7853982f * static_cast<float>(side);
        const ZeroVector3 open = start + ZeroVector3(std::cos(angle), 0.0f, std::sin(angle)) * 11.0f;
        const std::vector<ZeroVector3> path = VehiclePath(start, open);
        float length = 0.0f;
        for (size_t k = 1; k < path.size(); k++)
            length += Flat(path[k - 1], path[k]);
        if (path.empty() || length > 14.0f || (g_IsSafe && !g_IsSafe(path)))
            continue;
        s_Tries[side]++;
        Tell("the vehicle is stuck at %.1f %.1f, out into the open", start.x, start.z);
        if (SendVehicle(open, false, true) > 4.0f)
            return SendVehicle(goal);
    }
    return gone;
}

// The vehicle in view aims its gun at the place and fires. False: the place can't be seen from there or the gun isn't ready.
inline bool Cannon(const ZeroVector3 &point) {
    CAIVehicle *pVehicle = Vehicle();
    if (!CursorUtil::IsLineFree(pVehicle->GetWorldPos() + ZeroVector3(0.0f, 3.0f, 0.0f), point + ZeroVector3(0.0f, 3.0f, 0.0f)))
        return false;
    Look(point, 0.2f);
    HUDCursorPrecisionFire &cursor = *g_HUDCursorPrecisionFire;
    bool bFired = false;
    for (int i = 0; i < 300 && Vehicle() == pVehicle && !bFired; i++) {
        g_Hold = {};
        g_Hold.buttons = fsw::input::kR2;
        uint16_t buttons = 0;
        if (HudState() == CRC("HUDStateVehiclePrecision") && cursor._State != HUD_PRECISION_STATE_ZOOM) {
            const ZeroVector3 way = point - ZeroVector3(cursor._Mat.posit___);
            const float turn = Angle(std::atan2(way.z, way.x) - cursor._Azimuth);
            const float tilt = std::atan2(way.y, way.GetLengthXZ()) - cursor._Inclination;
            if (std::fabs(turn) > 0.006f)
                g_Hold.rx = Stick(turn * 6.0f);
            if (std::fabs(tilt) > 0.006f)
                g_Hold.ry = Stick(-tilt * 6.0f);
            if (std::fabs(turn) < 0.01f && std::fabs(tilt) < 0.01f)
                buttons = fsw::input::kCross, bFired = true;
        } else if (i > 90) {
            break;
        }
        Step(buttons);
    }
    for (int i = 0; i < 30; i++)
        Step();
    g_Hold = {};
    Wait(30 * 8);
    Tell("the gun %s at %.1f %.1f %.1f", bFired ? "fired" : "did not fire", point.x, point.y, point.z);
    return bFired;
}

}  // namespace fswth::pilot
