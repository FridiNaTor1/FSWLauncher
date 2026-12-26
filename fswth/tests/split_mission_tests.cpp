// Split screen in a mission: two players, each with a window, a controller and pages of their own; the pause menu belongs
// to the one who opened it, and a lost controller stops the game for its player.
#include <cstdlib>
#include <string>
#include <vector>

#include "fswth/ai/actors/CAITeam.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/camera/CameraMisc.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/coop_save.h"
#include "fswth/main/MissionHandler.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/libraries/menu/menu/CUIMenuItemList.h"
#include "fswth/network/local_session.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/split_screen.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/tests/driver.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/ui/menusystem/MissionShells.h"
#include "fswth/ui/menusystem/SplitScreenMenu.h"

using namespace fswth;
using namespace fswth::driver;

namespace {

int g_Failures, g_Players = 2;
gamepad::State g_Pads[gamepad::PORTS];

bool Expect(const char *what, bool ok) {
    if (!ok) {
        std::printf("%7.2f %s\n", ZeroTime::GetSimTime().GetTimeMs() / 1000.0, what);
        g_Failures++;
    }
    return ok;
}

// One step; `button` is the player's, the others hold what g_Pads says
void Step(int player = -1, int button = -1) {
    frame::Begin();
    for (int i = 0; i < g_Players; i++) {
        gamepad::State pad = g_Pads[i];
        if (i == player && button >= 0) {
            if (button < gamepad::ANALOG_COUNT)
                pad.analog[button] = 255;
            else
                pad.buttons = static_cast<uint16_t>(button >> 8);
        }
        gamepad::Set(i, pad);
    }
    CApplicationManager::Get().Run();
}

void Tap(int player, int button, int wait = 30) {
    for (int i = 0; i < 3; i++)
        Step(player, button);
    for (int i = 0; i < wait; i++)
        Step();
}

enetstate WindowState(int player) {
    return CNetState::_Flow[player + 1]._State;
}

template <typename F>
bool Until(int steps, F &&is) {
    for (int i = 0; i < steps && !is(); i++)
        Step();
    return is();
}

CRC ViewedMan(int player) {
    const local_players::Scope turn(player);
    const CCore *core = CHUDCmd::Get().GetViewedCore();
    return core ? core->_cCoreName : CRC();
}

bool IsPaused() {
    return MissionHandler::Get()._bPaused;
}

// The selection of the player whose menu it is, in lists of one or more columns
bool Select(int entry, int player = 0) {
    const auto move = [&](int button) {
        for (int before = -1; Selected() != entry && Selected() != before;) {
            before = Selected();
            Tap(player, button, 12);
        }
        return Selected() == entry;
    };
    for (int column = 0; column < 4; column++) {
        if (move(DOWN) || move(UP) || (!column && move(LEFT)))
            return true;
        Tap(player, RIGHT, 12);
    }
    return Selected() == entry;
}

// Down the list of missions and maps to this one
bool ChooseLevel(CRC level) {
    for (const int button : {UP, DOWN})
        for (int i = 0; i < 40; i++) {
            CUIMenuItemList *list = CStateUpdate::Get()._pCurrentMenu->GetMenuItemList();
            CUIControl *entry = list->GetChild(list->GetSelectedItemIndex());
            if (entry && entry->_dataID == level.crc)
                return true;
            Tap(0, button, 10);
        }
    return false;
}

}  // namespace

//   th_split_mission_tests [LEVEL [PICTURES]]     LEVEL: a mission's number or v0, v1.. for a versus map; pictures: a
//   folder; the size is SIZE, the number of players PLAYERS, WINDOWS beside, above, row or quarters
int main(int argc, char **argv) {
    Install();
    const std::filesystem::path user = NewUserFolder(), pictures = argc > 2 ? argv[2] : "";
    const auto picture = [&](const char *name) {
        if (!pictures.empty()) {
            display::TakePicture((pictures / (std::string(name) + ".png")).string());
            Step();
            Step();
        }
    };
    const std::string what = argc > 1 ? argv[1] : "1";
    const bool versus = what[0] == 'v';
    const int index = std::atoi(what.c_str() + versus);
    if (const char *players = std::getenv("PLAYERS"))
        g_Players = std::atoi(players);
    if (const char *windows = std::getenv("WINDOWS")) {
        split_screen::Options options = split_screen::GetOptions();
        options.pair = windows[0] == 'b' ? split_screen::Pair::SIDE_BY_SIDE : split_screen::Pair::ABOVE;
        options.row = windows[0] == 'r';
        options.wide = windows[0] != 'q';
        split_screen::SetOptions(options);
    }
    if (!Expect("no main menu", Start(user, pictures.empty() ? pictures : pictures / "start.png")))
        End(g_Failures, user);

    // From the main menu, without having played before: MULTIPLAYER, SPLIT SCREEN
    g_Pads[0].connected = true;
    const auto open = [&](enetstate page, int entry) {
        const bool there = Select(entry);
        Tap(0, gamepad::A, 0);
        const bool is = there && Until(120, [&] { return State() == page; });
        if (!is)
            std::printf("page %d, entry %d of %d\n", State(), Selected(), entry);
        for (int i = 0; i < 40; i++)
            Step();
        return is;
    };
    Expect("the multiplayer menu", open(NETSTATE_MULTIPLAYERUI, 3));
    Expect("its page", open(NETSTATE_SPLITSCREEN, 2));
    Expect("one player, who has opened it", split_screen_menu::GetPlayers().size() == 1);
    picture("page-1");
    if (index > 1 && !versus)
        CProfileManager::Get().SetAllChaptersDone();
    Expect("the levels", open(NETSTATE_MPCAMPAIGNSELECTION, 0));
    CCampaignManager &campaigns = CCampaignManager::Get();
    const CCampaign &campaign = versus ? campaigns.GetVersusCampaign(index) : campaigns.GetCoopCampaign(0);
    const CamLevel &level = campaign.GetLevel(versus ? 0 : index);
    picture("page-levels");
    if (!Expect("the level is in the list", ChooseLevel(level.displayName)))
        End(g_Failures, user);
    Tap(0, gamepad::A);
    if (!versus && Expect("how hard", State() == NETSTATE_MPDIFFICULTYSELECTION))
        Tap(0, gamepad::A);
    Expect("back on the page", Until(120, [&] { return State() == NETSTATE_SPLITSCREEN; }));
    Expect("nobody plays alone", !split_screen_menu::CanBegin());
    for (int i = 1; i < g_Players; i++) {
        g_Pads[i].connected = true;
        Step();
        Expect("another player joins", split_screen_menu::Join({true, -1}));
    }
    Step();
    if (versus) {
        const int side = split_screen_menu::GetPlayers()[1].side;
        Expect("the second player is on another side", side != split_screen_menu::GetPlayers()[0].side);
    } else {
        Expect("a third one finds no place", !split_screen_menu::Join({true, -1}) || g_Players > 2);
    }
    for (int i = 0; i < 30; i++)
        Step();
    picture("page-all");
    Expect("START", Select(3));
    const auto playing = [] {
        if (!split_screen::IsActive() || split_screen::IsWhole() || g_HUDStateMachine->_bSystemLocked)
            return false;
        for (int i = 0; i < g_Players; i++)
            if (WindowState(i) != State() || ViewedMan(i) == CRC())
                return false;
        return true;
    };
    // Some maps show the game for a moment before their film
    for (int i = 0, steady = 0; i < 12000 && steady < 150; i++) {
        Step(0, i % 40 < 3 ? static_cast<int>(gamepad::A) : -1);
        steady = playing() ? steady + 1 : 0;
    }
    const enetstate loop = State();
    std::printf("%.2f s: state %d, windows %d %d\n", ZeroTime::GetSimTime().GetTimeMs() / 1000.0, loop, WindowState(0), WindowState(1));
    if (!Expect("two windows with the game", playing())) {
        std::printf("whole %d, locked %d\n", split_screen::IsWhole(), g_HUDStateMachine->_bSystemLocked);
        for (int i = 0; i < g_Players; i++)
            {
                const local_players::Scope turn(i);
                const CPlayer *player = CPlayerManager::Get().GetLocalPlayer();
                std::printf("spectator %d, no attach %d; ", g_HUD->_SpectatorMode, g_HUD->_bDoNotAutoAttach);
                std::printf("window %d: page %d, man %08x, side %08x, %d slots, %d men\n", i, WindowState(i), ViewedMan(i).crc,
                        player ? player->_cFactionName.crc : 0, player ? player->_slotList.count : -1, player ? player->_controlledCoreList.count : -1);
            }
        picture("play");
        End(g_Failures, user);
    }
    for (int i = 0; i < 90; i++)
        Step();
    Expect("each player has a man of their own", ViewedMan(0) != ViewedMan(1));
    picture("play");

    // The second player pauses
    const uint32_t before = static_cast<uint32_t>(ZeroTime::GetSimTime().GetTimeMs());
    Tap(1, START);
    Expect("START opens the menu", State() != loop && mission_shells::IsOpen());
    Expect("it is the second player's", mission_shells::GetOwner() == 1);
    Expect("the game stands still", IsPaused());
    const enetstate menu = State();
    for (int i = 0; i < 90; i++)
        Step();
    picture("pause");
    std::printf("menu %d, stopped after %u ms\n", menu, static_cast<uint32_t>(ZeroTime::GetSimTime().GetTimeMs()) - before);
    const int entry = Selected();
    Tap(0, DOWN);
    Tap(0, gamepad::B);
    Expect("the first player's buttons do nothing in it", State() == menu && Selected() == entry);
    Tap(1, DOWN);
    Expect("the second player's do", Selected() != entry);
    Tap(1, gamepad::B);
    Expect("back in the game", Until(300, [&] { return State() == loop && !IsPaused(); }));
    Expect("the menu belongs to nobody", !mission_shells::IsOpen() && mission_shells::GetOwner() == 0);
    for (int i = 0; i < 60; i++)
        Step();

    // The second player's camera goes the way they choose in that menu, the first one's as before
    if (!versus) {
        const auto controls = [](int player) {
            const local_players::Scope turn(player);
            return std::pair(GetCamFlags(), GetLookSpeed());
        };
        const auto change = [&](int player) {
            Tap(player, START);
            Expect("OPTIONS", Select(2, player));
            Tap(player, gamepad::A);
            Expect("the options", Until(60, [] { return State() == NETSTATE_OPTIONS; }) && Select(2, player));
            Tap(player, gamepad::A);
            Expect("the controller's", Until(60, [] { return State() == NETSTATE_CONTROLLEROPTIONS; }));
            Expect("the camera's tilt", Select(5, player));
            Tap(player, gamepad::A);
            Expect("its speed", Select(7, player));
            Tap(player, RIGHT);
            picture(player ? "controls-2" : "controls-1");
            for (int i = 0; i < 3 && State() != loop; i++)
                Tap(player, gamepad::B, 60);
            Expect("in the game again", Until(300, [&] { return State() == loop && !IsPaused(); }));
        };
        const auto first = controls(0);
        change(1);
        Expect("the second player's camera", controls(1) == std::pair(first.first ^ 6, first.second + 0.25f));
        Expect("the first one's is as it was", controls(0) == first);
        change(0);
        Expect("the first player's camera", controls(0) == controls(1));
    }

    // Pages of their own. The team leader takes out the GPS once his team stands
    const auto stands = [](int player) {
        const local_players::Scope turn(player);
        CAITeam *team = g_HUD->GetTeam();
        return team && g_HUD->IsTeamIdle() && team->IsIdleDeep() && !team->IsBusyAtomic(true);
    };
    // Not an insurgent whose group has an order if there is another: his next goal ends what he does, the GPS too. And
    // not a team with a man who keeps the pose of the opening film until he is told to go
    int other = 1;
    for (int i = g_Players - 1; i > 0; i--) {
        const local_players::Scope turn(i);
        CCore *viewed = CHUDCmd::Get()._pViewedCore;
        CGroupMemberScript *member = viewed ? viewed->GetGroupMemberScript() : nullptr;
        if (member && !member->GetCurrentOrder()._bCustomOrder && g_HUD->GetTeam() && g_HUD->GetTeam()->IsIdleDeep())
            other = i;
    }
    std::printf("pages of player %d\n", other + 1);
    Expect("the other player's team stands", Until(1800, [&] { return stands(other); }));
    // The game refuses them for a moment when something else goes on
    const auto reports = [](int player) {
        for (int i = 0; i < 5; i++) {
            Tap(player, gamepad::BACK << 8);
            if (Until(300, [&] { return WindowState(player) == NETSTATE_REPORTING; }))
                return true;
        }
        return false;
    };
    Expect("the other player's reports", reports(other));
    Expect("not the first one's", WindowState(0) == loop && State() == loop && !IsPaused());
    for (int i = 0; i < 90; i++)
        Step();
    picture("reports");
    Tap(other, gamepad::X);
    Expect("from the reports to the objectives", Until(60, [&] { return WindowState(other) == NETSTATE_OBJECTIVES; }));
    Expect("the first player's team stands", Until(1800, [&] { return stands(0); }));
    Expect("both have pages open", reports(0) && WindowState(other) == NETSTATE_OBJECTIVES);
    for (int i = 0; i < 60; i++)
        Step();
    picture("both");
    Tap(other, gamepad::B);
    Expect("the other player's closes", Until(100, [&] { return WindowState(other) == loop; }) && WindowState(0) == NETSTATE_REPORTING);
    Tap(0, gamepad::B);
    Expect("the first player's closes", Until(100, [&] { return WindowState(0) == loop; }));
    for (int i = 0; i < 60; i++)
        Step();

    // The second player's controller goes
    g_Pads[1].connected = false;
    Expect("a lost controller stops the game", Until(20, [&] { return State() == NETSTATE_XBCONTROLLERLOST && IsPaused(); }));
    Expect("it is the second player's", mission_shells::GetOwner() == 1);
    for (int i = 0; i < 60; i++)
        Step();
    picture("lost");
    Tap(0, START);
    Expect("nobody else can go on", State() == NETSTATE_XBCONTROLLERLOST);
    g_Pads[1].connected = true;
    Tap(1, START);
    Expect("the game goes on with it", Until(60, [&] { return State() == loop && !IsPaused(); }));
    for (int i = 0; i < 60; i++)
        Step();
    picture("after");

    // Out of the mission from the second player's menu, back to the page with everybody
    const auto leave = [&] {
        Tap(1, START);
        Expect("the menu again", State() == menu && mission_shells::GetOwner() == 1);
        Expect("QUIT", Select(3, 1));
        Tap(1, gamepad::A, 60);
        Expect("asks once more", State() != menu && State() != loop);
        picture("quit");
        Expect("yes", Select(1, 1));
        Tap(1, gamepad::A);
        if (versus) {
            Expect("the end is told", Until(300, [&] { return State() == NETSTATE_MPSCORESUMMARY; }));
            for (int i = 0; i < 60; i++)
                Step();
            picture("ended");
            Tap(0, gamepad::A);
        }
        if (!Expect("out of the mission", Until(3000, [&] { return State() == NETSTATE_SPLITSCREEN; })))
            std::printf("page %d\n", State());
        for (int i = 0; i < 60; i++)
            Step();
        Expect("one player again", local_players::Count() == 1 && !split_screen::IsActive() && !mission_shells::GetOwner());
        Expect("all are still there", split_screen_menu::GetPlayers().size() == static_cast<size_t>(g_Players));
    };
    if (versus) {
        leave();
        picture("left");
    } else {
        // The mission is saved, left and goes on: the same players with the same squads
        const auto squads = [] {
            std::vector<std::vector<uint32_t>> all;
            for (int i = 0; i < 2; i++) {
                const local_players::Scope turn(i);
                const CPlayer *player = CPlayerManager::Get().GetLocalPlayer();
                all.emplace_back();
                for (auto *node = player->_slotList.first; node; node = node->next)
                    all.back().push_back(node->info->_crcSlotName.crc);
                for (auto *node = player->_controlledCoreList.first; node; node = node->next)
                    all.back().push_back(node->info->_cCoreName.crc);
            }
            return all;
        };
        const CRC campaign = CSettings::Get()._currentCampaign, mission = CSettings::Get()._currentLevel;
        const auto now = [] { return static_cast<uint32_t>(ZeroTime::GetSimTime().GetTimeMs()); };
        const auto goOn = [&] {
            Expect("CONTINUE", Select(4));
            Tap(0, gamepad::A);
            return Expect("the save is played", Until(3000, [&] { return playing(); }));
        };
        const auto before = squads();
        const std::vector<CRC> viewed = {ViewedMan(0), ViewedMan(1)};
        CSettings::Get().Save(true, false);
        const uint32_t saved = now();
        for (int i = 0; i < 90; i++)
            Step();
        leave();
        Expect("the save is that of two players", coop_save::GetLevel(campaign) == mission);
        local_session::End();
        Expect("a single player has none", !CProfileManager::Get().HasSave(campaign));
        picture("page-continue");
        if (goOn()) {
            Expect("it goes on from there", now() >= saved && now() < saved + 5000);
            Expect("the same squads", squads() == before);
            Expect("the first player sees the same man", ViewedMan(0) == viewed[0]);
            Expect("the second player one of theirs", ViewedMan(1) != CRC() && ViewedMan(1) != viewed[0]);
            for (int i = 0; i < 90; i++)
                Step();
            picture("loaded");
        }
        leave();
        const int order[] = {1, 0};
        coop_save::SetOrder(order);
        if (goOn()) {
            const auto after = squads();
            Expect("the places changed", after[0] == before[1] && after[1] == before[0]);
        }
        leave();

        // Who starts anew is asked first
        Expect("START again", Select(3));
        Tap(0, gamepad::A);
        Expect("the save would be lost", Until(60, [] { return State() == NETSTATE_RESTARTOVERWRITEMSG; }));
        for (int i = 0; i < 30; i++)
            Step();
        picture("overwrite");
        Expect("no", Select(0));
        Tap(0, gamepad::A, 60);
        Expect("back on the page with the save", State() == NETSTATE_SPLITSCREEN && coop_save::Exists(campaign));
        Expect("START once more", Select(3));
        Tap(0, gamepad::A, 60);
        Expect("yes, it may go", Select(1));
        Tap(0, gamepad::A, 0);
        Expect("the mission begins", Until(1200, [&] { return State() != NETSTATE_SPLITSCREEN && State() != NETSTATE_RESTARTOVERWRITEMSG; }));
        Expect("the save is gone", !coop_save::Exists(campaign));
    }
    std::printf("%d failures, %u frames\n", g_Failures, frame::Count());
    End(g_Failures, user);
}
