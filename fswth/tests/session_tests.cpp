// Several players at one machine in one session: each one's orders go through the command stream under their own name and
// take effect for their own team only, and the same orders give the same mission again.
#include <cmath>
#include <string>
#include <vector>

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/path/CAIPathfinder.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/network/CNetCommands.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetSyncHash.h"
#include "fswth/network/local_session.h"
#include "fswth/network/player_view.h"
#include "fswth/runtime/hash_log.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/split_screen.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/tests/driver.h"
#include "fswth/ui/manager/CPlayerManager.h"

using namespace fswth;
using namespace fswth::driver;

namespace {

int g_Failures = 0;

bool Expect(const char *what, bool ok) {
    if (!ok) {
        std::printf("%7.2f %s\n", ZeroTime::GetSimTime().GetTimeMs() / 1000.0, what);
        g_Failures++;
    }
    return ok;
}

uint32_t Now() {
    return static_cast<uint32_t>(ZeroTime::GetSimTime().GetTimeMs());
}

CAITeam *TeamOf(CPlayer &player) {
    for (auto *node = player._controlledCoreList.first; node; node = node->next)
        if (CAISoldier *man = node->info->GetAISoldier(); man && man->GetTeam())
            return man->GetTeam()->GetRoot();
    return nullptr;
}

ZeroVector3 PlaceOf(CAITeam &team) {
    return team.GetLeader()->GetFeetPos();
}

float Flat(const ZeroVector3 &a, const ZeroVector3 &b) {
    return std::hypot(a.x - b.x, a.z - b.z);
}

// Open ground about as far away as asked for, without a long way round
ZeroVector3 PlaceNear(const ZeroVector3 &from, float distance) {
    ZeroList<CAICell *> cells;
    CAICellmap::Get().GetFullCellList(cells);
    ZeroVector3 best = from;
    float miss = 1e9f;
    for (auto *node = cells.GetFirst(); node; node = node->GetNext()) {
        const ZeroVector3 pos = node->info->GetPos();
        const float off = std::fabs(Flat(pos, from) - distance) + 4.0f * std::fabs(pos.y - from.y);
        ZeroVector3 start = from, end = pos;
        CAIPath path;
        if (off >= miss || CAIPathfinder::Get().Pathfind(&start, &end, &path, nullptr, true, false, nullptr, nullptr, nullptr, 0.0f,
                    GRAPH_PEOPLE, true, nullptr) == CAIAStar<unsigned short>::SEARCH_FAILURE)
            continue;
        ZeroList<ZeroVector3> points;
        path.GetPointPath(points);
        float length = 0.0f;
        ZeroVector3 last = from;
        for (auto *point = points.GetFirst(); point; point = point->GetNext())
            length += Flat(point->info, last), last = point->info;
        if (length < 1.2f * distance)
            best = pos, miss = off;
    }
    return best;
}

}  // namespace

//   th_session_tests [LEVEL]     the entry of the campaign, 1 (the first with co-op) by default
int main(int argc, char **argv) {
    Install();
    const std::filesystem::path user = NewUserFolder();
    const int index = argc > 1 ? std::atoi(argv[1]) : 1;
    if (!Expect("no start", Start(user, {}, false, "BD_StartBusDepot.pak")))
        End(g_Failures, user);
    for (int i = 0; i < 100 && !CCampaignManager::_pCampaignManager; i++)
        Frame();
    if (!Expect("no campaigns", CCampaignManager::_pCampaignManager != nullptr))
        End(g_Failures, user);
    CCampaign &campaign = CCampaignManager::Get().GetCampaign(CCampaignManager::Get().GetDefaultCampaign());
    const CamLevel &level = campaign.GetLevel(index);
    const CamFaction &faction = level.GetSinglePlayerFaction();
    std::printf("level %d %s: %d slots of its own side\n", index, level.file, faction.count);
    CSettings::Get().SetCommandLineLevel(level.file);

    const CRC noLevel("nothing of this name");
    const local_session::LocalPlayer both[] = {{"ONE"}, {"TWO"}};
    const local_session::LocalPlayer twice[] = {{"ONE", {}, {faction.slots[0].name}}, {"TWO", {}, {faction.slots[0].name}}};
    Expect("a level that does not exist is refused", !local_session::Start(noLevel, both));
    Expect("one slot for two players is refused", !local_session::Start(level.displayName, twice));
    if (!Expect("the session starts", local_session::Start(level.displayName, both)))
        End(g_Failures, user);
    split_screen::SetPlayers({0, 1});
    for (int i = 0; i < 6000 && !CPlayerManager::Get()._PlayerList.count; i++)
        Frame(i % 40 < 3 ? static_cast<int>(gamepad::A) : -1);
    for (int i = 0; i < 300; i++)
        Frame(i % 40 < 3 ? static_cast<int>(gamepad::A) : -1);
    std::printf("state %d, %d players, %.2f s\n", State(), CPlayerManager::Get()._PlayerList.count, Now() / 1000.0);
    Expect("two players", CPlayerManager::Get()._PlayerList.count == 2);
    CPlayer *players[2] = {local_session::PlayerAt(0), local_session::PlayerAt(1)};
    if (!Expect("both are there", players[0] && players[1] && players[0] != players[1]))
        End(g_Failures, user);
    for (int i = 0; i < 2; i++) {
        local_players::Scope turn(i);
        Expect("IndexOf", local_session::IndexOf(players[i]) == i);
        Expect("GetLocalPlayer is the one whose turn it is", CPlayerManager::Get().GetLocalPlayer() == players[i]);
        std::printf("player %d: %d slots, %d men\n", i, players[i]->_slotList.count, players[i]->_controlledCoreList.count);
    }
    CAITeam *teams[2] = {TeamOf(*players[0]), TeamOf(*players[1])};
    if (!Expect("a team each", teams[0] && teams[1] && teams[0] != teams[1]))
        End(g_Failures, user);
    // The mission's own opening leads both teams first.
    for (int still = 0, i = 0; still < 300 && i < 6000; i++) {
        const ZeroVector3 before[] = {PlaceOf(*teams[0]), PlaceOf(*teams[1])};
        Frame();
        const bool bStill = Flat(before[0], PlaceOf(*teams[0])) < 0.001f && Flat(before[1], PlaceOf(*teams[1])) < 0.001f;
        still = bStill && Now() > 30000 ? still + 1 : 0;
    }
    // What the scripts know about the screens came with the commands, one view for each player.
    Expect("a view for each player", player_view::End() - player_view::Begin() == 2);
    for (int i = 0; i < 2; i++) {
        const CCore *const pLeader = teams[i]->GetLeader()->_pCore;
        const player_view::View *const pView = player_view::Of(pLeader);
        Expect("the view of the player who leads the team", pView && pView->LocalIndex() == i);
        Expect("no views of somebody else's men", !pView || !pView->pViewed || pView->pViewed->_pControllingPlayer == players[i]);
    }
    const auto pressed = CScriptManager::Get()._CatchButton;
    CScriptManager::Get()._CatchButton = static_cast<CScriptManager::TUIActionID>(0);
    {
        local_players::Scope turn(1);
        player_view::Press(3, 0, 0);
    }
    Expect("a button waits for its turn", CScriptManager::Get()._CatchButton == static_cast<CScriptManager::TUIActionID>(0));
    bool bArrived = false;
    for (int i = 0; i < 40 && !bArrived; i++) {
        Frame();
        bArrived = CScriptManager::Get()._CatchButton == static_cast<CScriptManager::TUIActionID>(3);
    }
    Expect("the second player's button reaches the scripts", bArrived);
    CScriptManager::Get()._CatchButton = pressed;
    if (const char *file = std::getenv("TH_TEST_HASHES"))
        hash_log::Open(file);

    // First the second player alone: the first one's team stays. Then both in the same turn: neither order is lost.
    for (const bool bBoth : {false, true}) {
        ZeroVector3 from[2], to[2];
        for (int i = 0; i < 2; i++) {
            from[i] = PlaceOf(*teams[i]);
            to[i] = PlaceNear(from[i], 12.0f);
            if (!bBoth && i == 0)
                continue;
            local_players::Scope turn(i);
            CNetCommands::Get().SendMoveFast(teams[i]->_Label, MCommandOrder::MOVE_ORDER_CMDORD, BUDDY_TEAM_NONE,
                    ZeroVector3(0.0f, 0.0f, 1.0f), nullptr, to[i], false, ZeroVector3(0.0f, 0.0f, 1.0f), false, nullptr, 0xffffffffu);
        }
        Expect("each player's orders wait in their own set",
                CNetManager::Get()._CommandSet[0].IsEmpty() == !bBoth && !CNetManager::Get()._CommandSet[1].IsEmpty());
        for (int i = 0; i < 400; i++)
            Frame();
        for (int i = 0; i < 2; i++) {
            const ZeroVector3 at = PlaceOf(*teams[i]);
            std::printf("team %08x from %.2f %.2f to %.2f %.2f, now at %.2f %.2f\n", teams[i]->_Label.crc, from[i].x, from[i].z,
                    to[i].x, to[i].z, at.x, at.z);
            if (!bBoth && i == 0)
                Expect("the team nobody ordered stays", Flat(at, from[i]) < 1.0f);
            else
                Expect("the team goes where its player says", Flat(at, to[i]) < 3.0f);
        }
    }
    for (int i = 0; i < 300; i++)
        Frame();
    hash_log::Close();
    local_session::End();
    Expect("the session is over", !CNetState::Get().IsMultiplayer() && !local_session::IsRunning());
    End(g_Failures, user);
}
