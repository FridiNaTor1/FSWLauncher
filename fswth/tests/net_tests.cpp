// Several machines in one game over the local network: each is a process of its own that goes through the menus of LAN,
// hosts or joins, plays and gives orders. Afterwards the hashes of every second must be the same on all of them.
//   th_net_tests [SCENARIO...]         runs them all or the named ones
// TH_NET_INSTALLS: installed copies with "|" in between, one for each machine in turn (Xbox, PC, PS2 in one game)
// TH_NET_FOLDER: where logs and hashes stay; TH_NET_OPTIONS: more options for every machine ("trace"); TH_TEST_PICTURES: where pictures of the lobby go
//   th_net_tests --machine KEY=VALUE…  one machine (started by the above); with "lan" it finds those on other computers
#include <SDL.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <map>
#include <memory>
#include <random>
#include <sstream>
#include <thread>
#include <vector>

#if !defined(_WIN32)
#include <signal.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#endif
#if defined(__linux__)
#include <sys/prctl.h>
#endif

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/hud_indicators/CHUDObjectiveBox.h"
#include "fswth/import/ps2sound.h"
#include "fswth/libraries/menu/menu/CUIMenu.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/loadsave/coop_save.h"
#include "fswth/main/GameWorld.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/main/MissionHandler.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/network/CLiveManager.h"
#include "fswth/network/CNetCommands.h"
#include "fswth/network/CNetHandshake.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/leaderboards.h"
#include "fswth/network/live_service.h"
#include "fswth/network/local_session.h"
#include "fswth/network/player_view.h"
#include "fswth/network/wire.h"
#include "fswth/runtime/files.h"
#include "fswth/runtime/hash_log.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/saves.h"
#include "fswth/runtime/own_work.h"
#include "fswth/runtime/step_log.h"
#include "fswth/runtime/xhv.h"
#include "fswth/script/CDefaultScript.h"
#include "fswth/script/behaviors/CCreateAITrigger.h"
#include "fswth/sound/speech_lengths.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/tests/driver.h"
#include "fswth/tests/heap_places.h"
#include "fswth/tests/pilot.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/ui/manager/CUILeaderBoardManager.h"
#include "fswth/ui/menusystem/NewsTicker.h"
#include "fswth/ui/menusystem/PortMenus.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/utility/CBitStream.h"
#include "network/account.h"
#include "network/news.h"
#include "network/warriorspy.h"
#include "fswth/utility/LocationStrings.h"

using namespace fswth;
using namespace fswth::driver;

namespace {

using Clock = std::chrono::steady_clock;

std::map<std::string, std::string> g_Options;

int Number(const char *key, int otherwise = 0) {
    const auto it = g_Options.find(key);
    return it == g_Options.end() ? otherwise : std::atoi(it->second.c_str());
}

bool Is(const char *key) {
    return g_Options.count(key) != 0;
}

uint32_t Now() {
    return static_cast<uint32_t>(ZeroTime::GetSimTime().GetTimeMs());
}

const Clock::time_point g_Start = Clock::now();

void Tell(const char *format, auto... values) {
    std::printf("%7.2f %7.2f ", std::chrono::duration<double>(Clock::now() - g_Start).count(), Now() / 1000.0);
    std::printf(format, values...);
    std::printf("\n");
}

void Picture(const char *name);
void KeepReplay(bool bNow = false);

void TellPlayers() {
    for (const CNetPlayer &player : CNetManager::Get()._game._Player)
        if (!player._bEmpty)
            Tell("  %08x at %x%s%s%s%s, squads %x %x, wishes %x %x, faction %08x", player._UserID._UniqueID, player._inAddr.S_un.S_addr,
                    player._bHost ? ", host" : "", player._bLocal ? ", here" : "", player._bReady ? ", ready" : "",
                    player._bConnected ? ", connected" : "", player._SlotID[0], player._SlotID[1], player._SlorPriorities[0],
                    player._SlorPriorities[1], CUIPlayerManager::Get().GetLocalPlayer()._factionName.crc);
}

[[noreturn]] void Give(const char *what) {
    CNetManager &net = CNetManager::Get();
    Tell("FAILED: %s (state %d, net state %d, %u players)", what, State(), net._state, net._game._NumPlayers);
    TellPlayers();
    Tell("  selected %d, denied for reason %d", Selected(), net._denied);
    if (Is("online"))
        Tell("  sign-in %d: %s", static_cast<int>(live_service::GetSignIn().state), live_service::GetSignIn().message.c_str());
    Picture("failed");
    End(1, {});
}

// With "whole", which the scenarios have in which nobody is to go: so many players have to be there as long as it isn't 0
uint32_t g_Whole = 0;
double g_Longest = 0, g_LongestAt = 0;  // this machine's longest standstill, and the time of its mission then

// A lost connection is told at once, for from there each plays on alone and waits for the other in a lobby of its own.
void CheckWhole() {
    const uint32_t players = CNetManager::Get()._game._NumPlayers;
    if (!Is("whole") || players >= g_Whole)
        return;
    char what[160];
    std::snprintf(what, sizeof what, "connection lost at %.2f s, %u of %u players are left; longest standstill here %.1f s, at %.2f s",
            Now() / 1000.0, players, g_Whole, g_Longest, g_LongestAt);
    g_Whole = 0;
    step_log::Flush();
    KeepReplay(true);
    Give(what);
}

// What the machine has recorded so far. The missions after the first one have a number behind the name, like their hashes.
void KeepReplay(bool bNow) {
    static uint32_t s_Kept = 0;
    static int s_Mission = 1;
    if (!CReplayManager::Get().GetRecordStream() || !Is("user") || (!bNow && Now() >= s_Kept && Now() < s_Kept + 5000))
        return;
    s_Mission += Now() < s_Kept;
    s_Kept = Now();
    pilot::WriteRecording(g_Options["user"] + (s_Mission > 1 ? std::to_string(s_Mission) : "") + ".replay");
}

// Each second: the time of day in ms, the mission's and the frames so far, in HASHES.clock; a frame that took more than a second
// is told. That is how a machine that stood still differs from a message that was lost.
void KeepClock() {
    static std::ofstream s_File(g_Options["hashes"] + ".clock");
    static Clock::time_point s_Last = Clock::now(), s_Next = s_Last;
    static int s_Frames = 0;
    const Clock::time_point now = Clock::now();
    s_Frames++;
    if (now - s_Last > std::chrono::seconds(1))
        Tell("stood still for %.1f s", std::chrono::duration<double>(now - s_Last).count());
    if (const double still = std::chrono::duration<double>(now - s_Last).count(); still > g_Longest)
        g_Longest = still, g_LongestAt = Now() / 1000.0;
    s_Last = now;
    if (now < s_Next)
        return;
    s_Next = now + std::chrono::seconds(1);
    s_File << std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count() << ' ' << Now() << ' '
           << s_Frames << std::endl;
}

// The network needs its time: one frame in 33 ms, unless the step takes longer.
void Paced(int button = -1) {
    static Clock::time_point s_Next = Clock::now();
    std::this_thread::sleep_until(s_Next);
    s_Next = std::max(s_Next + std::chrono::milliseconds(Number("pace", 33)), Clock::now() - std::chrono::milliseconds(100));
    Frame(button);
    KeepReplay();
    KeepClock();
    CheckWhole();
    static enetstate s_Last = NETSTATE_LAST;
    if (State() != s_Last)
        Tell("state %d", s_Last = State());
    if (Is("trace") && frame::Count() % 30 == 0)
        TellPlayers();
}

// With pictures=FOLDER
void Picture(const char *name) {
    if (!Is("pictures"))
        return;
    display::TakePicture(std::filesystem::path(g_Options["pictures"]) / (std::string(name) + (Is("host") ? "0" : "1") + ".png"));
    Paced();
}

void Event(enetstateevent event, uint32_t branch = 0) {
    CNetState::Get().Update(event, branch, nullptr);
}

template <class Condition>
void WaitFor(const char *what, int seconds, Condition condition, int button = -1) {
    const Clock::time_point end = Clock::now() + std::chrono::seconds(seconds);
    for (int i = 0; !condition(); i++) {
        if (Clock::now() > end)
            Give(what);
        Paced(i % 20 < 3 ? button : -1);
    }
}

void WaitFor(enetstate state, int seconds, int button = -1) {
    char what[32];
    std::snprintf(what, sizeof what, "state %d", state);
    WaitFor(what, seconds, [&] { return State() == state; }, button);
}

// Where a session is opened, searched for and left to
enetstate SessionPage() {
    return Is("online") ? NETSTATE_MPMAINMENU : NETSTATE_LANMENU;
}

void Host(CRC level) {
    Event(NETSTATEEVENT_OK, Is("online") ? 2 : 0);
    WaitFor(NETSTATE_CREATEMATCHSETTINGS, 10);
    CNetState::Get().SetGameName(g_Options["game"].c_str());
    CNetState::Get().SetLevel(level);
    CSettings::Get().SetCurrentCampaign(CCampaignManager::Get().GetCampaignFromLevel(level));
    CSettings::Get()._currentLevel = level;
    globals._SelectedlevelName = level;
    Event(NETSTATEEVENT_OK, 0);
}

void Join() {
    int found = -1;
    WaitFor("the game in the list", 60, [&] {
        const CNetGameSearch &games = CNetManager::Get()._GameSearch;
        for (int i = 0; i < static_cast<int>(games._Count); i++)
            if ((Is("saved") || Narrow(games._Result[i]._wszGameName) == g_Options["game"]) && static_cast<int>(games._Result[i]._NumPlayers) < Number("players", 9))
                found = i;
        return found >= 0;
    });
    if (!g_Options["pictures"].empty()) {
        for (int i = 0; i < 10; i++)
            Paced();
        Picture("games");
    }
    const CNetGameSearchResult &result = CNetManager::Get()._GameSearch._Result[found];
    Tell("found '%s', %u of %u players", Narrow(result._wszGameName).c_str(), result._NumPlayers, result._MaxPlayers);
    Event(NETSTATEEVENT_OK, static_cast<uint32_t>(found + 1) << 16);
}

// The search online ends after 30 s when it has found nothing.
bool SearchOnline(bool bMust = true) {
    Event(NETSTATEEVENT_OK, 1);
    WaitFor(NETSTATE_OPTIMATCHSETTINGS, 10);
    for (int i = 0; i < 10; i++)
        Paced();
    Picture("search");
    Event(NETSTATEEVENT_OK, 0);
    WaitFor("a game in the list", 90, [&] {
        if (State() == NETSTATE_CREATEMATCHCONFIRM && bMust)
            Give("no game was found");
        return State() == NETSTATE_OPTIMATCH || State() == NETSTATE_CREATEMATCHCONFIRM;
    });
    if (State() != NETSTATE_OPTIMATCH)
        return false;
    for (int i = 0; i < Number("look", 30); i++)  // the ways to the hosts are measured meanwhile
        Paced();
    Picture("list");
    return true;
}

// The list of the games around is always there; a server has to be asked again, and knows only those that aren't in a mission
void JoinAgain() {
    if (!Is("online") || SearchOnline(false))
        Join();
}

// A letter as the keyboard gives it
void WriteLetter(char c) {
    const bool bCapital = c >= 'A' && c <= 'Z';
    const int key = c == '0' ? SDL_SCANCODE_0 : c <= '9' ? SDL_SCANCODE_1 + c - '1' : SDL_SCANCODE_A + c - (bCapital ? 'A' : 'a');
    g_Input.kbm.setKey(SDL_SCANCODE_LSHIFT, bCapital);
    g_Input.kbm.setKey(key, true);
    for (int i = 0; i < 3; i++)
        Paced();
    g_Input.kbm.setKey(key, false);
    g_Input.kbm.setKey(SDL_SCANCODE_LSHIFT, false);
    for (int i = 0; i < 3; i++)
        Paced();
}

void Write(const std::string &text) {
    WaitFor(NETSTATE_GAMESPY_REGISTRATION, 10);
    for (int i = 0; i < 20; i++)
        Paced();
    for (const char c : text)
        WriteLetter(c);
    Picture(("write" + std::to_string(text.size())).c_str());
    Press(gamepad::A);  // the cursor stands on "Accept"
    WaitFor(NETSTATE_GAMESPY_LOGIN, 10);
    for (int i = 0; i < 20; i++)
        Paced();
}

// The pages of the accounts by their buttons; the second start is signed in by itself.
void EnterOnline() {
    if (!Reach(NETSTATE_MAINMENU, gamepad::A))
        Give("no main menu");
    if (Is("again"))
        WaitFor("the sign-in in the background", 30, [] { return CLiveManager::Get().IsLoggedIn(); });
    Event(NETSTATEEVENT_OK, 3);
    WaitFor(NETSTATE_MULTIPLAYERUI, 10);
    for (int i = 0; i < 20; i++)
        Paced();
    Press(gamepad::A);
    if (!Is("again")) {
        WaitFor(NETSTATE_CHOOSEACCOUNT, 10);
        for (int i = 0; i < 20; i++)
            Paced();
        Picture("accounts");
        Press(gamepad::A);
        WaitFor(NETSTATE_GAMESPY_LOGIN, 10);
        for (int i = 0; i < 20; i++)
            Paced();
        Press(gamepad::A);
        // The host begins with two letters of its name: the page refuses that itself, and the name goes on from there.
        const std::string name = g_Options["name"];
        const size_t first = Is("host") && !Is("boards") ? 2 : name.size();
        Write(name.substr(0, first));
        Press(gamepad::A);  // the cursor went on to the password
        Write("Secret99");
        if (!Is("boards"))  // thtest.py has made that one
            Press(DOWN);
        if (first < name.size()) {
            Press(gamepad::A);
            for (int i = 0; i < 20; i++)
                Paced();
            Picture("shortname");
            if (live_service::GetSignIn().state == live_service::SignIn::Going || State() != NETSTATE_GAMESPY_LOGIN)
                Give("a name of two letters was sent");
            for (int i = 0; i < 3; i++)
                Press(UP);
            Press(gamepad::A);
            Write(name.substr(first));
            Press(DOWN);
            Press(DOWN);
        }
        Picture("account");
        Press(gamepad::A);
    }
    // Four accounts from one address in the same second can be more than the server takes: the page says so, and the
    // player tries again.
    for (int tries = 0; State() != NETSTATE_MPMAINMENU; tries++) {
        WaitFor("the sign-in", 60, [] {
            return State() == NETSTATE_MPMAINMENU || live_service::GetSignIn().state >= live_service::SignIn::Denied;
        });
        if (State() == NETSTATE_MPMAINMENU)
            break;
        Tell("not signed in (%d): %s", static_cast<int>(live_service::GetSignIn().state), live_service::GetSignIn().message.c_str());
        if (live_service::GetSignIn().state == live_service::SignIn::Denied || tries == 5)
            Give("no sign-in");
        for (int i = 0; i < 60; i++)
            Paced();
        Press(gamepad::A);
    }
    Tell("signed in as %s", CLiveManager::Get()._logon._loggedInUser.szGamertag);
    if (g_Options["name"] != CLiveManager::Get()._logon._loggedInUser.szGamertag)
        Give("another account");
    for (int i = 0; i < 20; i++)
        Paced();
    Picture("online");
}

void EnterLan() {
    if (!Reach(NETSTATE_MAINMENU, gamepad::A))
        Give("no main menu");
    Event(NETSTATEEVENT_OK, 3);
    WaitFor(NETSTATE_MULTIPLAYERUI, 10);
    Event(NETSTATEEVENT_OK, Is("adhoc") ? 4 : 2);
    WaitFor(NETSTATE_LANMENU, 10);
    for (int i = 0; i < 10; i++)
        Paced();  // the page takes nothing before its search has begun
}

// -1: the last one
void SelectEntry(int entry) {
    CUIControl *pList = CStateUpdate::Get()._pCurrentMenu->GetChild(1);
    if (entry < 0)
        entry = pList->_ControlList.count - 1;
    for (int i = 0; i < 200 && Selected() != entry; i++)
        Paced(i % 12 >= 3 ? -1 : Selected() < entry ? DOWN : UP);
}

void SelectBoard(int entry) {
    if (driver::SelectEntry(entry))
        return;
    Press(LEFT, 12);  // the page of the filters begins in the right column
    if (!driver::SelectEntry(entry))
        Give("the entry can't be chosen");
}

// With voice=N: every machine says a tone, another one each, and tells whose it hears.
constexpr float kTones[] = {400, 550, 700, 850};

void Speak(int tone) {
    std::vector<float> samples(48000);
    for (size_t i = 0; i < samples.size(); i++)
        samples[i] = 0.5f * std::sin(6.2831853f * kTones[tone] * static_cast<float>(i) / 48000.0f);
    voice_chat::SetTestVoice(std::move(samples));
    voice_chat::SetMode(voice_chat::Mode::OpenMicrophone);
}

// The tones heard for at least half of a second, "02": those of the machines 0 and 2
std::string Heard() {
    std::string tones;
    for (const auto &[address, samples] : voice_chat::GetHeard()) {
        if (samples.size() < 24000)
            continue;
        // By tenths of a second: on a busy computer some of them have a gap, and the last one may be nothing else.
        constexpr size_t kPart = 4800;
        int parts[std::size(kTones)] = {};
        for (size_t from = 0; from + kPart <= samples.size(); from += kPart) {
            for (size_t tone = 0; tone < std::size(kTones); tone++) {
                double re = 0, im = 0;
                for (size_t i = from; i < from + kPart; i++) {
                    const double phase = 6.283185307 * static_cast<double>(kTones[tone]) * static_cast<double>(i) / 48000.0;
                    re += static_cast<double>(samples[i]) * std::cos(phase);
                    im += static_cast<double>(samples[i]) * std::sin(phase);
                }
                parts[tone] += std::sqrt(re * re + im * im) / (kPart / 2) > 0.2;
            }
        }
        const auto most = std::ranges::max_element(parts);
        const int best = static_cast<int>(most - std::begin(parts));
        tones += *most >= 3 ? static_cast<char>('0' + best) : '?';
        Tell("hears %.1f s of machine %d, %.1f s of them clear", static_cast<double>(samples.size()) / 48000.0, best, *most / 10.0);
    }
    std::ranges::sort(tones);
    return tones;
}

void CheckHeard(const char *where, const std::string &expected) {
    if (const std::string tones = Heard(); tones != expected)
        Give(("hears '" + tones + "' " + where + ", not '" + expected + "'").c_str());
    voice_chat::ClearHeard();
}

// The lobby by its buttons
void Lobby(int players) {
    WaitFor(NETSTATE_FACTIONSELECTION, 40);
    if (Is("killlobby")) {
        for (int i = 0; i < 60; i++)
            Paced();
        Tell("is gone");
        std::_Exit(0);
    }
    if (Is("rejoin")) {
        g_Options.erase("rejoin");
        for (int i = 0; i < 60; i++)
            Paced();
        Event(NETSTATEEVENT_CANCEL);
        WaitFor(NETSTATE_LEAVEGAME, 10);
        Event(NETSTATEEVENT_OK);
        WaitFor(SessionPage(), 10);
        for (int i = 0; i < 10; i++)
            Paced();
        JoinAgain();
        Lobby(players);
        return;
    }
    // late: only when somebody has come and is gone again
    for (int most = 0, i = 0; Is("late") && i < 2000 && (most <= players || static_cast<int>(CNetManager::Get()._game._NumPlayers) != players); i++) {
        Paced();
        most = std::max(most, static_cast<int>(CNetManager::Get()._game._NumPlayers));
    }
    WaitFor("all players", 90, [&] { return static_cast<int>(CNetManager::Get()._game._NumPlayers) == players; });
    for (int i = 0; i < 60 + Number("slow", 0); i++)
        Paced();
    for (int i = 0; i < 12 * Number("side"); i++)
        Paced(i % 12 < 3 ? DOWN : -1);
    // A side first (its squads come by themselves), then the last entry: READY
    for (int i = 0; i < 40; i++)
        Paced(i < 3 ? static_cast<int>(gamepad::A) : -1);
    // Squads that nobody has to take are chosen on a page of their own.
    if (Is("optional")) {
        WaitFor(NETSTATE_SLOTSELECTION, 20, RIGHT);
        for (int i = 0; i < 30; i++)
            Paced();
        SelectEntry(0);
        for (int i = 0; i < 30; i++)
            Paced(i < 3 ? static_cast<int>(gamepad::A) : -1);
        Picture("slots");
    }
    SelectEntry(-1);
    Picture("lobby");
    WaitFor(NETSTATE_GAMELOBBY, 20, gamepad::A);
    Tell("ready");
    if (Is("voice"))
        CheckHeard("in the lobby", g_Options["lobby"]);
}

// Hosts whose games can't be joined, each for another reason, and a guest who tries them all: every time the page has to
// name the reason and lead back to the list.
struct Refusal {
    const char *name;
    CNetHandshakeDenyJoin::REASON reason;
};
constexpr Refusal kRefusals[] = {
        {"version", CNetHandshakeDenyJoin::OTHER_VERSION},
        {"content", CNetHandshakeDenyJoin::OTHER_CONTENT},
        {"original", CNetHandshakeDenyJoin::OTHER_CONTENT},  // the host runs with FSWTH_AS_ORIGINAL=1
        {"full", CNetHandshakeDenyJoin::FULL},
        {"locked", CNetHandshakeDenyJoin::LOCKED},
};

[[noreturn]] void Refuse(const std::filesystem::path &done) {
    WaitFor(NETSTATE_FACTIONSELECTION, 40);
    CNetGame &game = CNetManager::Get()._game;
    const std::string how = g_Options["refuse"];
    if (how == "version")
        game._Version++;
    else if (how == "content")
        game._Content ^= 1;
    else if (how == "full")
        game._MaxPlayers = game._NumPlayers;
    else if (how == "locked")
        game._bLocked = true;
    WaitFor("the guest", 300, [&] { return std::filesystem::exists(done); });
    End(0, {});
}

[[noreturn]] void TryAll(const std::filesystem::path &done) {
    const std::string game = g_Options["game"];
    for (const Refusal &refusal : kRefusals) {
        g_Options["game"] = game + refusal.name;
        // Before its refusal is set a game could be joined.
        const Clock::time_point end = Clock::now() + std::chrono::seconds(5);
        while (Clock::now() < end)
            Paced();
        Join();
        WaitFor(NETSTATE_JOINDENIED, 40);
        const auto reason = CNetManager::Get()._denied;
        Tell("%s: reason %d", refusal.name, reason);
        for (int i = 0; i < 60; i++)
            Paced();
        Picture(refusal.name);
        if (reason != refusal.reason)
            Give("another reason");
        WaitFor(SessionPage(), 20, gamepad::A);
        for (int i = 0; i < 10; i++)
            Paced();
    }
    std::ofstream(done) << "done";
    End(0, {});
}

uint32_t g_Began = 0;  // the mission's time when it ran
int g_Orders = 0;
float g_Walked = 0.0f;  // by the teams of this machine's players between two orders

CAITeam *TeamOf(CPlayer &player) {
    for (auto *node = player._controlledCoreList.first; node; node = node->next)
        if (CAISoldier *man = node->info->GetAISoldier(); man && man->GetTeam())
            return man->GetTeam()->GetRoot();
    return nullptr;
}

// Each player at this machine sends his team somewhere near.
void Order(std::minstd_rand &random) {
    ZeroList<CAICell *> cells;
    CAICellmap::Get().GetFullCellList(cells);
    for (int i = 0; i < local_players::Count(); i++) {
        CPlayer *const player = local_session::PlayerAt(i);
        CAITeam *const team = player ? TeamOf(*player) : nullptr;
        if (!team || !team->GetLeader())
            continue;
        const ZeroVector3 from = team->GetLeader()->GetFeetPos();
        static ZeroVector3 s_Last[local_players::kMax];
        if (g_Orders)
            g_Walked += std::hypot(from.x - s_Last[i].x, from.z - s_Last[i].z);
        s_Last[i] = from;
        std::vector<ZeroVector3> near;
        for (auto *node = cells.GetFirst(); node; node = node->GetNext()) {
            const ZeroVector3 pos = node->info->GetPos();
            if (std::hypot(pos.x - from.x, pos.z - from.z) < 15.0f && std::fabs(pos.y - from.y) < 2.0f)
                near.push_back(pos);
        }
        if (near.empty())
            continue;
        g_Orders++;
        local_players::Scope turn(i);
        CNetCommands::Get().SendMoveFast(team->_Label, MCommandOrder::MOVE_ORDER_CMDORD, BUDDY_TEAM_NONE, ZeroVector3(0.0f, 0.0f, 1.0f),
                nullptr, near[random() % near.size()], false, ZeroVector3(0.0f, 0.0f, 1.0f), false, nullptr, 0xffffffffu);
    }
}

#if !defined(_WIN32)
// This whole process stands still for so many ms, its network thread too.
void Freeze(int ms) {
    const pid_t self = getpid();
    if (fork() == 0) {
        const timespec time{ms / 1000, ms % 1000 * 1000000L};
        nanosleep(&time, nullptr);
        kill(self, SIGCONT);
        _exit(0);
    }
    raise(SIGSTOP);
}
#else
void Freeze(int ms) {
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}
#endif

// An order that the scripts are to see is noted for a few steps of the game. It must not grow older in the pictures in which
// the machine only waits for the others: the scripts of the one that waits longer would miss it.
void NoteOrder(bool bWaits) {
    static int s_Age = -1;
    ZeroList<LookAhead *> &notes = CCreateAITrigger::s_LookAheadActions;
    if (bWaits && s_Age >= 0 && (!notes.GetFirst() || notes.GetFirst()->info->_age != s_Age))
        Give("a noted order grows older while the machine waits");
    if (!notes.GetFirst()) {
        char none[sizeof(LookAhead::_buf)] = {};
        CCreateAITrigger::s_bLookAhead = true;
        CCreateAITrigger::AddLookAhead(none, sizeof(none));
    }
    s_Age = notes.GetFirst()->info->_age;
}

// The guest of "comeback" has heard that the mission runs: written by it, for the host has to play on until then.
std::filesystem::path Refused() {
    return std::filesystem::path(g_Options["hashes"]).parent_path() / "comeback.refused";
}

// Where the session's save is on this machine
std::filesystem::path SaveFile() {
    const std::string folder = saves::Folder(CProfileManager::Get()._currentProfile._name._buf);
    return files::Resolve((folder + coop_save::GetFileName(CSettings::Get()._currentCampaign)).c_str());
}

// To that second of the mission, or with a number below zero so many more from where it begins
// There is no room for the level: a page says so, and the way on leads out of the game
void LeaveWithoutMemory() {
    if (!heap_places::Refuse(size_t{4} << 20))
        Give("not on this system");
    WaitFor(NETSTATE_DOWNLOADEDLEVELCORRUPT, 120);
    if (!heap_places::HasRefused() || GetLevelFailure() != LevelFailure::MEMORY)
        Give("another reason");
    Tell("has no memory for the level");
    for (int i = 0; i < 20; i++)
        Paced();
    Picture("nomemory");
    WaitFor(SessionPage(), 20, gamepad::A);
}

void Play(const std::string &hashes, int seconds) {
    WaitFor("the start of the mission", 240, [] { return State() != NETSTATE_GAMELOBBY && State() != NETSTATE_FACTIONSELECTION; },
            Is("host") ? static_cast<int>(gamepad::A) : -1);
    if (Is("killload")) {
        Tell("is gone");
        std::_Exit(0);
    }
    if (Is("nomemory")) {
        g_Options.erase("nomemory");
        LeaveWithoutMemory();
        return;
    }
    hash_log::Open(hashes);
    if (Is("steps"))
        step_log::Open(hashes + ".steps", 120);
    own_work::g_bCheck = Is("own");
    if (Is("party"))
        local_players::SetCount(1 + Number("party"));
    WaitFor("players", 300, [] { return CPlayerManager::Get()._PlayerList.count != 0 && State() == NETSTATE_MULTIPLAYERLOOP; }, gamepad::A);
    Tell("the mission runs, %d players", CPlayerManager::Get()._PlayerList.count);
    g_Whole = CNetManager::Get()._game._NumPlayers;
    std::minstd_rand random(static_cast<unsigned>(Number("seed", 1)));
    g_Began = Now();
    const uint32_t end = seconds < 0 ? g_Began + static_cast<uint32_t>(-seconds) * 1000 : static_cast<uint32_t>(seconds) * 1000;
    uint32_t nextOrder = g_Began + 4000, last = Now();
    int waited = 0, longest = 0, frames = 0, heard = 0;
    Clock::time_point stop = Clock::now() + std::chrono::seconds(4 * std::abs(seconds) + 120);
    int players = CPlayerManager::Get()._PlayerList.count;
    uint32_t session = CNetManager::Get()._game._NumPlayers;
    const bool bUntilRefused = Is("comeback") && Is("host");
    bool bTold = false;
    for (int still = 0; Now() < end || (bUntilRefused && !std::filesystem::exists(Refused())); frames++) {
        if (Clock::now() > stop)
            Give("the mission does not go on");
        Paced(frames % 40 < 3 ? static_cast<int>(gamepad::A) : -1);
        still = Now() == last ? still + 1 : 0;
        waited += still != 0;
        longest = std::max(longest, still);
        last = Now();
        if (State() == NETSTATE_MPSCORESUMMARY)  // lost
            break;
        if (Now() + 3000 > end)
            g_Whole = 0;  // who is through sooner may go
        if (Is("notes"))
            NoteOrder(still != 0);
        if (State() == NETSTATE_MPLOSTHOST || State() == SessionPage()) {
            Tell("out of the game");
            hash_log::Close();
            if (State() == NETSTATE_MPLOSTHOST) {
                for (int i = 0; i < 60; i++)
                    Paced();
                Picture("out");
            }
            End(Is("expectout") ? 0 : 1, {});
        }
        if (CPlayerManager::Get()._PlayerList.count != players)
            Tell("%d players", players = CPlayerManager::Get()._PlayerList.count);
        if (const uint32_t now = CNetManager::Get()._game._NumPlayers; now != session) {
            Tell("%u players in the session", session = now);
            Picture("gone");
        }
        if (still == 100)
            Picture("waits");
        // Near the end of its time: "Saving..." may come into it, then it is there once more
        if (HUDObjectiveBox->_NoticeTimer > 0.0f && HUDObjectiveBox->_NoticeTimer < 1.0f && !bTold) {
            Tell("is told of it");
            bTold = true;
            Picture("told");
        }
        if (Now() >= nextOrder) {
            Order(random);
            nextOrder += 3000;
        }
        // As the script's autosave: every machine at the same moment, and one of them writes the file.
        if (Is("save") && Now() >= static_cast<uint32_t>(Number("save") * 1000)) {
            Tell("saves%s", coop_save::IsWriter() ? "" : ", the host has the file");
            // full: as if the disk were. A folder that isn't empty is where the save's new file would be.
            if (Is("full") && coop_save::IsWriter())
                std::filesystem::create_directories(SaveFile() += ".tmp/full");
            // From a game that somebody has changed with the debug menu, alone or with a second player at his machine
            if (g_Options.erase("debugged") && coop_save::IsWriter())
                CScoreManager::Get()._bDebugUsed = true;
            CSettings::Get().Save(false, !coop_save::IsWriter());
            g_Options.erase("save");
        }
        // As the script when the last man is down: the same turn everywhere
        if (Is("lost") && Now() >= static_cast<uint32_t>(Number("lost") * 1000) - 500) {
            Tell("is lost");
            ZeroList<CRC> winners;
            winners.Append(CRC(1));
            CDefaultScript::Get().EndGame(CRC(), CRC(), 0, 1.0f, nullptr, winners, CRC(), false);
            g_Options.erase("lost");
        }
        if (Is("freeze") && Now() >= static_cast<uint32_t>(Number("freeze") * 1000)) {
            Tell("stands still for %d ms", Number("for", 3000));
            Freeze(Number("for", 3000));
            Tell("goes on");
            g_Options.erase("freeze");
        }
        // A mission's voices: from the 3rd second to the 10th by the sides, then one of them is not wanted any more
        if (Is("voice") && Now() >= 3000 && heard == 0) {
            voice_chat::ClearHeard();
            heard++;
        }
        if (Is("voice") && Now() >= 10000 && heard == 1) {
            CheckHeard("in the mission", g_Options["hears"]);
            if (Is("mutes"))
                for (uint32_t i = 0; i < CNetManager::Get()._game.GetNumPlayers(); i++)
                    if (CNetPlayer *other = CNetManager::Get()._game.GetPlayerByIndex(i); !other->_bLocal)
                        other->SetMute(true);
            heard++;
        }
        if (Is("voice") && Now() >= 11000 && heard == 2) {
            voice_chat::ClearHeard();
            heard++;
        }
        if (Is("voice") && Now() >= 15000 && heard == 3) {
            CheckHeard("after somebody was muted", g_Options["then"]);
            heard++;
        }
        if (Is("differ") && Now() >= static_cast<uint32_t>(Number("differ") * 1000)) {
            Tell("goes its own way");
            CRandomManager::Get()._missionRand._seed ^= 1;
            g_Options.erase("differ");
        }
        if (Is("kill") && Now() >= static_cast<uint32_t>(Number("kill") * 1000)) {
            Tell("is gone");
            std::fflush(nullptr);
            std::_Exit(0);
        }
        // By the pages of the pause menu, to come again
        if (Is("away") && Now() >= static_cast<uint32_t>(Number("away") * 1000)) {
            Tell("goes away");
            g_Options.erase("away");
            hash_log::Close();
            Event(NETSTATEEVENT_OK);
            WaitFor(NETSTATE_MPINGAMELOBBYMENU, 10);
            Event(NETSTATEEVENT_OK, 1);
            WaitFor(NETSTATE_ENDGAME, 10);
            Event(NETSTATEEVENT_OK);
            WaitFor(SessionPage(), 120);
            return;
        }
        if (Is("leave") && Now() >= static_cast<uint32_t>(Number("leave") * 1000)) {
            Tell("leaves");
            hash_log::Close();
            CNetManager::Get().LeaveGame();
            for (int i = 0; i < 10; i++)
                Paced();
            End(0, {});
        }
    }
    hash_log::Close();
    own_work::g_bCheck = false;
    if (own_work::CountChanges())
        Give("what a machine does for its own player changes the game");
    const wire::Statistics s = wire::GetStatistics();
    Tell("%d orders, %.1f m", g_Orders, g_Walked);
    for (int i = 0; i < local_players::Count(); i++)
        if (const CPlayer *player = local_session::PlayerAt(i))
            Tell("player %d: %d squads, %d men", i, player->_slotList.count, player->_controlledCoreList.count);
    if (Is("alone") && Is("saves") && !coop_save::Exists(CSettings::Get()._currentCampaign))
        Give("the partner has no save");
    if (Is("told") && (!bTold || HUDObjectiveBox->_NoticeText != CRC(g_Options["told"] == "left" ? "ui.port.mp.partnerleft" : "ui.port.mp.connectionlost")))
        Give("what is told about the partner who is gone");
    if (Is("alone") && local_session::PlayerAt(0)->_slotList.count != 2)
        Give("the partner's squad is not taken over");
    if (seconds >= 30 && g_Walked < 3.0f)
        Give("the orders do nothing");
    Tell("%d frames, %d of them waited, %d in a row; %llu packets out (%llu bytes), %llu in, %llu passed on", frames, waited, longest,
            static_cast<unsigned long long>(s.sent), static_cast<unsigned long long>(s.bytesSent),
            static_cast<unsigned long long>(s.received), static_cast<unsigned long long>(s.forwarded));
    if (Is("notes") && !Is("for") && longest < 15)
        Give("the machine has not waited");
    // The others may need this machine's last turns.
    for (int i = 0; i < 60; i++)
        Paced();
}

// The install, but its spoken lines are all longer, as in another language: the same files but for the speech banks, which
// are silent and say a lower rate in their head. A PS2's are in its archives, there the reader says it.
std::filesystem::path OtherLanguage(const std::filesystem::path &install, const std::filesystem::path &folder) {
    if (!std::filesystem::exists(install / "audio")) {
        import::g_TestSpeechRate = 18000;
        return install;
    }
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder / "audio");
    for (const auto &entry : std::filesystem::directory_iterator(install))
        if (entry.path().filename() != "audio")
            std::filesystem::create_symlink(entry.path(), folder / entry.path().filename());
    for (const auto &entry : std::filesystem::directory_iterator(install / "audio")) {
        const std::filesystem::path to = folder / "audio" / entry.path().filename();
        if (!entry.path().filename().string().starts_with("speech")) {
            std::filesystem::create_symlink(entry.path(), to);
            continue;
        }
        std::vector<char> head(0x10000);
        std::ifstream(entry.path(), std::ios::binary).read(head.data(), static_cast<std::streamsize>(head.size()));
        uint32_t format;
        std::memcpy(&format, &head[76], 4);
        format = (format & ~(0x3ffffffu << 5)) | 18000u << 5;
        std::memcpy(&head[76], &format, 4);
        std::ofstream(to, std::ios::binary).write(head.data(), static_cast<std::streamsize>(head.size()));
        std::filesystem::resize_file(to, entry.file_size());
    }
    return folder;
}

// The host ends the mission; through the pages of the score all are back in the lobby, for the mission that is next.
void BackToLobby(bool bWon, CRC level, bool bSaved) {
    g_Whole = Number("players", 2);
    if (CNetManager::Get()._isHost)
        CNetCommands::Get().SendMPSetup(bWon ? 4 : 6);
    if (const int behind = Number("behind")) {
        // Stands still when the others don't need this machine's orders any more: the host is through with the results and
        // has named the mission before they are seen here.
        for (const uint32_t until = Now() + 400; State() != NETSTATE_MPSCORESUMMARY && Now() < until;)
            Paced();
        std::this_thread::sleep_for(std::chrono::seconds(behind));
    }
    WaitFor(NETSTATE_MPSCORESUMMARY, 120, gamepad::A);
    for (int i = 0; i < Number("slow"); i++)
        Paced();
    WaitFor(NETSTATE_FACTIONSELECTION, 120, gamepad::A);
    const CNetGame &game = CNetManager::Get()._game;
    // Whoever was behind has to know it before the host does anything else there ("stay").
    WaitFor("the next mission", Is("behind") ? 10 : 20, [&] { return game._crcLevel == level && game._bSavepoint == bSaved; });
    for (int i = 0; i < 60; i++)
        Paced();
    Picture(bWon ? "next" : "saved");
    Tell("in the lobby again, %s", bSaved ? "with the save" : "the next mission");
    for (int i = 0; i < 30 * Number("stay"); i++)
        Paced();
}

// How many results of this account wait for the server
int Waiting() {
    const auto &waiting = leaderboards::GetWaiting();
    return static_cast<int>(std::count_if(waiting.begin(), waiting.end(), [](const leaderboards::Waiting &entry) {
        return entry.account == live_service::GetSignIn().account; }));
}

// The game that has just ended is on the leaderboard, as the `games`th one there. A server without leaderboards (the one
// of tools/warriorspy) leaves all of them waiting in the profile.
void CheckResults(uint32_t board, int games) {
    if (!games) {  // broken off: nothing was even kept
        if (!leaderboards::GetWaiting().empty())
            Give("a game that was broken off is handed in");
        return;
    }
    if (!leaderboards::WhyNot().empty())
        Give(leaderboards::WhyNot().c_str());
    if (!SDL_getenv("WARRIORSPY_SERVER")) {
        for (int i = 0; i < 90; i++)
            Paced();
        if (Waiting() != games)
            Give("the results do not wait");
        Tell("%d results wait", games);
        return;
    }
    WaitFor("the server to take the result", 60, [] { return !Waiting(); });
    leaderboards::Ask({board, leaderboards::View::Player, 0, 1});
    WaitFor("the leaderboard", 30, [] { return leaderboards::GetState() != leaderboards::State::Working; });
    const auto &lines = leaderboards::GetLines();
    if (leaderboards::GetState() != leaderboards::State::Done || lines.size() != 1)
        Give("not on the leaderboard");
    std::string numbers;
    for (const int64_t number : lines[0].columns)
        numbers += " " + std::to_string(number);
    Tell("board %u: rank %lld of %lld, %lld games, rating %lld,%s", board, static_cast<long long>(lines[0].rank),
            static_cast<long long>(leaderboards::GetPlayers()), static_cast<long long>(lines[0].games),
            static_cast<long long>(lines[0].rating), numbers.c_str());
    if (lines[0].games != games || lines[0].name != g_Options["name"])
        Give("another number of games");
}

// A second game with the same profile has kept a result since this one looked.
void OtherGameKeeps(uint32_t board) {
    leaderboards::Waiting entry;
    entry.account = live_service::GetSignIn().account;
    entry.host = fsw::warriorspy::host;
    entry.made = static_cast<uint32_t>(std::time(nullptr));
    entry.result.id.fill(static_cast<uint8_t>(entry.account));
    entry.result.board = board;
    entry.result.columns = {50, 0, 0, 1, 0, 0};
    entry.result.counters.assign(32, 0);
    entry.result.counters[0] = 1;
    entry.result.seconds = 600;
    entry.result.content = "1a2b";
    entry.result.session.assign(16, static_cast<char>(entry.account));
    CBitStream stream(64 * 1024);
    leaderboards::Write({entry}, stream);
    CProfileManager &profiles = CProfileManager::Get();
    if (!profiles.SaveStream(&stream, "Leaderboards", profiles._currentProfile))
        Give("the other game's result");
}

// One game to its end: who has an account is on the leaderboard then. With server=: in the middle of the game thtest.py
// takes the server "away", lets its disk be "full" or its configuration not list the mission ("unlisted"), and brings it
// back after the game; the results wait for it. later=SECONDS: this program goes on until it asks again by itself, else
// the next start of the program does.
void PlayResult(CRC level) {
    const std::string hashes = g_Options["hashes"], lost = g_Options["lost"], server = g_Options["server"];
    const char *const file = std::getenv("FSW_TEST_SERVER");
    const auto here = [] { return live_service::GetSignIn().state == live_service::SignIn::In; };
    const auto again = [&] {
        WaitFor("the server to go", 25, [&] { return !here(); });
        live_service::Hurry();
        WaitFor("the server to come back", 120, here);
    };
    const uint32_t board = static_cast<uint32_t>(CCampaignManager::Get().GetLeaderBoardID(level));
    int games = 1;
    if (!server.empty()) {
        if (!file)
            Give("only with thtest.py");
        g_Options.erase("lost");
        Play(hashes, 8);
        if (!Is("shared")) {
            OtherGameKeeps(board);
            games++;
        }
        if (Is("host"))
            std::ofstream(file) << server;
        if (server == "away")
            WaitFor("the server to go", 25, [&] { return !here(); });
        else if (server == "unlisted")
            again();
        g_Options["lost"] = lost;
    }
    Play(server.empty() ? hashes : hashes + "2", static_cast<int>(Number("lost")));
    WaitFor(NETSTATE_MPSCORESUMMARY, 60);
    if (!server.empty()) {
        for (int i = 0; i < (server == "away" ? 150 : 600); i++)
            Paced();
        if (Waiting() != games)
            Give(leaderboards::WhyNot().empty() ? "the results do not wait" : leaderboards::WhyNot().c_str());
        Tell("%d results wait", games);
        if (Is("later") && server == "unlisted")
            for (const Clock::time_point end = Clock::now() + std::chrono::seconds(3610); Clock::now() < end;)
                Paced();
        if (Is("host"))
            std::filesystem::remove(file);
        if (server != "full")
            again();
        if (Is("later"))
            WaitFor("the time to ask again", static_cast<int>(Number("later")), [] { return !Waiting(); });
        else
            leaderboards::End();
        for (int i = 0; i < 5; i++)
            Paced();  // the profile is read again
    }
    CheckResults(board, games);
    if (!Is("accounts") || !SDL_getenv("WARRIORSPY_SERVER"))
        return;
    // The other's result may come a moment later.
    WaitFor("the board", 30, [&] {
        static int s_Pause = 0;
        if (leaderboards::GetState() == leaderboards::State::Working || ++s_Pause % 15)
            return false;
        const bool bAll = leaderboards::GetPlayers() == Number("accounts");
        if (!bAll)
            leaderboards::Ask({board});
        return bAll;
    });
    for (int i = 0; i < 60; i++)
        Paced();
}

// With pilot: th_campaign_tests' pilot on every machine, through its controller only.
}  // namespace
namespace fswth::pilot {
void PlayOverNetwork(bool bVersus, int mission, bool bCareful, bool bHunts);
}
namespace {

void Protect() {
    if (Is("invincible") && !Is("hurt"))
        pilot::ProtectOwnMen();
}

// Against each other: from `fallen=SECONDS` on every man of the last player's side goes down as soon as he is there, on
// every machine in the same step, until nobody comes any more. The round has to end by itself then.
void FellMen() {
    static uint32_t s_Last;
    if (!Is("fallen") || Now() < Number("fallen") * 1000u || Now() < s_Last + 500)
        return;
    s_Last = Now();
    const auto *pLast = CPlayerManager::Get()._PlayerList.GetFirst();
    while (pLast && pLast->next)
        pLast = pLast->next;
    CFactionManager &factions = CFactionManager::Get();
    if (!pLast)
        return;
    int count = 0;
    for (auto *node = CSpawnManager::Get()._CoreList.GetFirst(); node; node = node->GetNext()) {
        CCore *pCore = node->info;
        CSlot *pSlot = factions.GetSlot(pCore);
        CFaction *pFaction = pSlot ? factions.GetFaction(pSlot) : nullptr;
        CAISoldier *pMan = pCore->_pActor ? pCore->_pActor->GetSoldierPtr() : nullptr;
        if (!pMan || !pFaction || pFaction->_crcFactionName != pLast->info->_cFactionName || pMan->_pSoldier->_DmgState >= DMG_IMMOBILE)
            continue;
        if (Is("leader") && !pLast->info->_slotList.Find(pSlot))
            continue;
        pMan->SetDamageState(CRulesManager::Get().ChooseWound(pMan, nullptr), nullptr, true, DAMAGE_SCORE_TYPE(7));
        count++;
    }
    if (count)
        Tell("%d men of %08x fall", count, pLast->info->_cFactionName.crc);
}

// After each frame of the pilot
bool WaitForTurn() {
    static Clock::time_point s_Next = Clock::now();
    static uint32_t s_Last;
    static int s_Waited;
    std::this_thread::sleep_until(s_Next);
    s_Next = std::max(s_Next + std::chrono::milliseconds(Number("pace", 33)), Clock::now() - std::chrono::milliseconds(100));
    KeepReplay();
    KeepClock();
    CheckWhole();
    Protect();
    FellMen();
    if (State() == NETSTATE_MPLOSTHOST)
        Give("the host is lost");
    if (Is("won") && Now() >= Number("won") * 1000u) {
        g_Options.erase("won");
        for (int i = 0; i < 160000; i++)  // as many as in a quarter of an hour: the numbers must not come round
            CNetHandshake handshake(1);
        CNetCommands::Get().SendMPSetup(4);
    }
    const bool bWaits = Now() == s_Last && pilot::Playing() && ++s_Waited < 300;
    if (!bWaits)
        s_Waited = 0;
    s_Last = Now();
    return bWaits;
}

// The pages of the scores, the lobby, and the next round of the same session
void RoundOver() {
    hash_log::Close();
    pilot::g_Again = nullptr;
    if (touch_hands::g_bOn)
        touch_hands::g_Hands.Tell();
    touch_hands::g_bOn = false;
    const CScoreManager &scores = CScoreManager::Get();
    Tell("the round is over at %.2f s, won by %08x, own side %08x", Now() / 1000.0, static_cast<uint32_t>(scores._cWinningFaction.crc),
            static_cast<uint32_t>(CUIPlayerManager::Get().GetLocalPlayer()._factionName.crc));
    if (pilot::g_CheckRound && !pilot::g_CheckRound())
        Tell("the score has other numbers than were seen");
    // A mission that is lost goes on from the last save
    const bool bLost = !Is("versus") && scores._cWinningFaction != CUIPlayerManager::Get().GetLocalPlayer()._factionName;
    if (scores._bGameAborted)
        Give("the round is broken off");
    g_Options["pace"] = "33";
    const std::string name = "round" + (Is("versus") ? g_Options["versus"] : "coop");
    for (const auto &[page, button] : {std::pair{"a", static_cast<int>(gamepad::RIGHT_TRIGGER)}, {"b", static_cast<int>(gamepad::RIGHT_TRIGGER)}, {"c", -1}}) {
        for (int i = 0; i < 60; i++)
            Paced();
        Picture((name + page).c_str());
        if (button >= 0)
            Press(button);
    }
    for (int i = 0; i < Number("slow"); i++)
        Paced();
    // By itself into the next round, or to the page of the sides
    WaitFor("the lobby or the next round", 120,
            [] { return State() == NETSTATE_FACTIONSELECTION || (Is("versus") && State() == NETSTATE_GAMELOBBY); }, gamepad::A);
    Tell("back in the lobby");
    if (State() == NETSTATE_FACTIONSELECTION)
        Lobby(Number("players", 2));
    g_Options.erase("round");
    g_Options.erase("invincible");
    Play(g_Options["hashes"] + "2", bLost ? -12 : 12);
    if (g_Began > 2000 && !bLost)
        Give("not from its start");
    End(0, {});
}

void PlayRound() {
    WaitFor("the start of the mission", 240, [] { Protect(); return State() != NETSTATE_GAMELOBBY && State() != NETSTATE_FACTIONSELECTION; },
            Is("host") ? static_cast<int>(gamepad::A) : -1);
    hash_log::Open(g_Options["hashes"]);
    WaitFor("players", 300, [] { Protect(); return CPlayerManager::Get()._PlayerList.count != 0 && State() == NETSTATE_MULTIPLAYERLOOP; }, gamepad::A);
    Tell("the round runs, %d players", CPlayerManager::Get()._PlayerList.count);
    g_Whole = CNetManager::Get()._game._NumPlayers;
    if (Is("fast"))  // than the clock; not in the lobby, whose buttons are pressed for real
        g_Options["pace"] = "2";
    pilot::g_Again = WaitForTurn;
    pilot::g_RoundOver = RoundOver;
    pilot::g_Seconds = Number("round");
    if (Is("from")) {  // a picture in each of the seconds from=N to=M
        pilot::g_Pictures = g_Options["pictures"];
        pilot::g_PictureFrom = Number("from");
        pilot::g_PictureTo = Number("to", pilot::g_PictureFrom);
    }
    touch_hands::g_bOn = Is("touch");
    touch_hands::g_Reach = 45.0f;
    pilot::PlayOverNetwork(Is("versus"), Number(Is("versus") ? "versus" : "level"), Is("hurt"), Is("hunt"));
}

// Out of the lobby by its page, the guests first
void LeaveLobby() {
    WaitFor(NETSTATE_FACTIONSELECTION, 40);
    if (CNetManager::Get()._isHost)
        WaitFor("the guest to go", 40, [] { return CNetManager::Get()._game._NumPlayers == 1; });
    for (int i = 0; i < 60; i++)
        Paced();
    Event(NETSTATEEVENT_CANCEL);
    WaitFor(NETSTATE_LEAVEGAME, 10);
    Event(NETSTATEEVENT_OK);
    WaitFor(SessionPage(), 10);
    for (int i = 0; i < 10; i++)
        Paced();
}

// The page of a new game by its buttons: on with the save, or from the mission's start when there is a save, which asks
void HostByButtons(bool bSaved) {
    Event(NETSTATEEVENT_OK, Is("online") ? 2 : 0);
    WaitFor(NETSTATE_CREATEMATCHSETTINGS, 10);
    CNetState::Get().SetGameName(g_Options["game"].c_str());
    for (int i = 0; i < 30; i++)
        Paced();
    SelectEntry(bSaved ? 7 : 6);
    Picture("create");
    Press(gamepad::A);
    if (bSaved)
        return;
    WaitFor(NETSTATE_RESTARTOVERWRITEMSG, 10);
    for (int i = 0; i < 30; i++)
        Paced();
    Picture("overwrite");
    Press(RIGHT);
    Press(gamepad::A);
}

// The programs were ended after the save, or the partner left after it and has come again.
void GoOn(const std::string &hashes, int saved) {
    Lobby(Number("players", 2));
    Play(hashes, saved + 8);
    Tell("the mission went on at %.2f s", g_Began / 1000.0);
    if (g_Began + 2000 < saved * 1000u || g_Began > saved * 1000u + 5000)
        Give("not from the save");
}

// The network's save with two players at the host's machine, who play on and save again for the network
void PlaySplit(CRC campaign) {
    const uint32_t saved = static_cast<uint32_t>(Number("saved")) * 1000;
    const CRC level = coop_save::GetLevel(campaign);
    if (level == CRC())
        Give("the network's save is not there");
    const auto open = [](enetstate page, int entry) {
        return driver::SelectEntry(entry) && Reach(page, gamepad::A, 1) && (Press(-1), true);
    };
    if (!open(NETSTATE_MULTIPLAYERUI, 3) || !open(NETSTATE_SPLITSCREEN, 2) || !split_screen_menu::Join({true, -1}))
        Give("no page SPLIT SCREEN with two players");
    Press(-1);
    if (!driver::SelectEntry(4))
        Give("the save is not offered");
    Picture("split");
    Press(gamepad::A);
    const auto plays = [] { return local_players::Count() == 2 && pilot::Playing() && CPlayerManager::Get()._PlayerList.count == 2; };
    WaitFor("the mission", 240, plays);
    const uint32_t began = Now();
    if (began + 2000 < saved || began > saved + 5000)
        Give("not from the save");
    for (auto *player = CPlayerManager::Get()._PlayerList.GetFirst(); player; player = player->GetNext())
        if (!player->info->_slotList.count || !player->info->_controlledCoreList.count)
            Give("a player without a squad");
    while (Now() < saved + 6000)
        Paced();
    CSettings::Get().Save(true, false);
    if (coop_save::GetLevel(campaign) != level)
        Give("not saved");
    Tell("two players at one machine went on at %.2f s and saved at %.2f s", began / 1000.0, Now() / 1000.0);
}

// The game may be gone, not there yet or in its mission: back to the list and again
uint32_t g_Refused = 0;  // for these reasons (CNetHandshakeDenyJoin), a bit each
void JoinWhenOpen() {
    const Clock::time_point end = Clock::now() + std::chrono::seconds(120);
    while (State() != NETSTATE_FACTIONSELECTION) {
        if (Clock::now() > end)
            Give("the lobby");
        if (State() == SessionPage()) {
            for (int i = 0; i < 180; i++)
                Paced();
            JoinAgain();
        }
        for (int i = 0; i < 60 && State() != NETSTATE_FACTIONSELECTION; i++) {
            Paced(i % 20 >= 3 || State() == SessionPage() ? -1  // no answer: whether to make a game instead
                    : State() == NETSTATE_CREATEMATCHCONFIRM ? static_cast<int>(gamepad::B) : static_cast<int>(gamepad::A));
            if (State() == NETSTATE_JOINDENIED)
                g_Refused |= 1u << CNetManager::Get()._denied;
        }
    }
}

// The guest goes away after the save; the host plays on, ends the mission and is back in the lobby, where the guest comes
// again. Both go on from the save.
void PlayComeback() {
    const std::string hashes = g_Options["hashes"];
    const int saved = Number("save");
    Play(hashes, 20);
    if (Is("host")) {
        Picture("wants");
        BackToLobby(false, CSettings::Get()._currentLevel, true);
    } else {
        // Too early: the host hears of it, and the page says so.
        if (!Is("online")) {
            Join();
            WaitFor(NETSTATE_JOINDENIED, 40);
            if (CNetManager::Get()._denied != CNetHandshakeDenyJoin::RUNNING)
                Give("another reason");
        }
        std::ofstream(Refused()) << "refused";
        for (int i = 0; i < 20; i++)
            Paced();
        Picture("running");
        JoinWhenOpen();
    }
    GoOn(hashes + "2", saved);
}

// Several against each other: one leaves ("away"), or has no memory for the level. He can't come in while the others play on,
// and is there again for their next round.
void PlayReturns() {
    const std::string hashes = g_Options["hashes"];
    const bool bAway = Is("away") || Is("nomemory");  // before it is done
    const int players = Number("players");
    Play(hashes, 60);
    if (bAway) {
        Join();
        WaitFor(NETSTATE_JOINDENIED, 40);
        if (CNetManager::Get()._denied != CNetHandshakeDenyJoin::RUNNING)
            Give("another reason");
        for (int i = 0; i < 20; i++)
            Paced();
        Picture("round");
        g_Refused = 0;
        JoinWhenOpen();
        if (!(g_Refused >> CNetHandshakeDenyJoin::FULL & 1))
            Give("the full game was not full");
    } else {
        if (static_cast<int>(CNetManager::Get()._game._NumPlayers) != players - 1)
            Give("the one who left is still there, or another has gone");
        // The host ends the round. Those who were in it are ready for the next one at once; he begins it when all are there.
        if (Is("host"))
            CNetCommands::Get().SendMPSetup(6);
        WaitFor(NETSTATE_MPSCORESUMMARY, 120, gamepad::A);
        WaitFor(NETSTATE_GAMELOBBY, 120, gamepad::A);
        // For a while there is no place, although the lobby is open: he has to stay outside.
        CNetGame &game = CNetManager::Get()._game;
        const uint32_t places = game._MaxPlayers;
        if (Is("host"))
            game._MaxPlayers = game._NumPlayers;
        for (int i = 0; i < 600; i++)
            Paced();
        if (static_cast<int>(game._NumPlayers) != players - 1)
            Give("somebody came into a full game");
        if (Is("host"))
            game._MaxPlayers = places;
        WaitFor("the one who left", 90, [&] { return static_cast<int>(CNetManager::Get()._game._NumPlayers) == players; });
        Tell("he is there again");
        // The host presses START all the time (Play), and nothing may begin before the newcomer has chosen and is ready.
        while (Is("host") && State() == NETSTATE_GAMELOBBY) {
            const bool bReady = game.IsEveryoneReady();
            Paced(gamepad::A);
            Paced();
            if (State() != NETSTATE_GAMELOBBY && !bReady)
                Give("begun without the newcomer");
        }
    }
    if (bAway)
        Lobby(players);
    Play(hashes + "2", 30);
}

// Ended with a save, then begun again without it
void PlaySaved(const CCampaign &campaign, int index) {
    const std::string hashes = g_Options["hashes"];
    // The campaigns are read again with the menus.
    const CRC name = campaign._DisplayName, next = Is("online") ? campaign.GetLevel(index + 2).displayName : CRC();
    GoOn(hashes, Number("saved"));
    if (Is("online")) {
        // The second mission is won after a new start of both programs, with the save of the ones before
        BackToLobby(true, next, false);
        if (leaderboards::WhyNot() != g_Options["refused"])
            Give(leaderboards::WhyNot().empty() ? "it counts" : leaderboards::WhyNot().c_str());
        CheckResults(0, Number("games"));
        return;
    }
    if (Is("alone"))
        return;
    BackToLobby(false, CSettings::Get()._currentLevel, true);
    LeaveLobby();
    if (Is("host")) {
        HostByButtons(false);
    } else {
        JoinWhenOpen();
    }
    Lobby(Number("players", 2));
    Play(hashes + "2", 12);
    if (g_Began > 2000)
        Give("not from its start");
    if (coop_save::Exists(name) || coop_save::HasKept())
        Give("the save that was given up");
}

// The host's save as this guest can't use it: cut off (1), of an older version (2), of a level whose objects have other numbers (3)
void SpoilSave(std::string &data) {
    const int how = Number("spoil");
    CBitStream stream(320000);
    if (how == 1) {
        data.resize(data.size() / 2);
    } else if (CProfileManager::Unpack({data.begin(), data.end()}, &stream)) {
        // campaign, mission, begin, version, number
        stream.SeekBit((how == 2 ? 3 : 4) * 32);
        stream.WriteI32(how == 2 ? 0 : 0x12345678);
        stream.SeekBit(static_cast<int>((data.size() - sizeof(XCALCSIG_SIGNATURE)) * 8));
        const std::vector<unsigned char> packed = CProfileManager::Pack(&stream);
        data.assign(packed.begin(), packed.end());
    }
    Tell("the save is spoiled");
}

// In the lobby: every player's rank, and on a page of its own the figures of the one that is selected
void LookUpPlayers() {
    WaitFor(NETSTATE_FACTIONSELECTION, 40);
    for (int i = 0; i < 30; i++)
        Paced();
    Press(gamepad::LEFT_TRIGGER, 10);
    WaitFor(NETSTATE_PLAYERS, 10);
    CUIPlayerManager &players = CUIPlayerManager::Get();
    WaitFor("the ranks", 30, [&] {
        for (unsigned int i = 0; i < players._playerCount; i++)
            if (players.GetPlayer(i)._rank == 0xffffffff)
                return false;
        return players._playerCount != 0;
    });
    Picture("ranks");
    const int last = static_cast<int>(players._playerCount) - 1;
    CUIMenuManager::Get().GetTopMenu()->GetMenuItemList()->SetSelectedItem(last);
    const std::string name = Narrow(players.GetPlayer(last)._playerName);
    const uint32_t rank = players.GetPlayer(last)._rank;
    Press(gamepad::X, 10);
    WaitFor(NETSTATE_LEADERBOARDPLAYERINFO, 40);
    for (int i = 0; i < 20; i++)
        Paced();
    Picture("lookup");
    CUILeaderBoardManager &board = CUILeaderBoardManager::Get();
    if (board._playerCount != 1 || Narrow(board.GetPlayer(0)._name) != name || board.GetPlayer(0)._rank != rank)
        Give("another player's page");
    Tell("%s has rank %u", name.c_str(), rank);
    Press(gamepad::B, 10);
    WaitFor(NETSTATE_PLAYERS, 10);
    Press(gamepad::RIGHT_TRIGGER, 10);
    WaitFor(NETSTATE_FACTIONSELECTION, 10);
}

// The save as the program before the leaderboards has written it: nothing but zeros where a mission's number is
void AgeSave() {
    CProfileManager &profiles = CProfileManager::Get();
    CBitStream stream(320000);
    leaderboards::Run run;
    if (!profiles.GetSavedGame(&stream) || !leaderboards::ReadRun(stream, run) || !run.bOnline)
        Give("the save has no number");
    const uint32_t size = stream.GetBitSize();
    std::memset(static_cast<unsigned char *>(stream.GetBuffer()) + size / 8 - 22 - 24, 0, 24);
    stream.SeekBit(size - 22 * 8);
    if (leaderboards::ReadRun(stream, run) || !profiles.SaveSavedGame(&stream))
        Give("the save as it was before");
}

// The campaign together: a mission with a save, ended and begun again from there, won, and the next one
void PlayCampaign(const CCampaign &campaign, int index) {
    const std::string hashes = g_Options["hashes"];
    const uint32_t saved = static_cast<uint32_t>(Number("save")) * 1000;
    // The campaigns are read again with the menus.
    const CRC name = campaign._DisplayName, level = campaign.GetLevel(index).displayName, next = campaign.GetLevel(index + 1).displayName;
    Play(hashes, 20);
    if (Is("full") && Is("host")) {
        if (!coop_save::HasKept() || std::filesystem::exists(SaveFile()))
            Give("a save that can't be written stays in memory");
        std::filesystem::remove_all(SaveFile() += ".tmp");
        g_Options.erase("full");
    }
    BackToLobby(false, level, true);
    if (Is("online"))
        CheckResults(0, 0);
    if (Is("oldsave") && Is("host"))
        AgeSave();
    Lobby(Number("players", 2));
    Play(hashes + "2", 24);
    Tell("the mission went on at %.2f s", g_Began / 1000.0);
    if (g_Began + 2000 < saved || g_Began > saved + 5000)
        Give("not from the save");
    BackToLobby(true, next, false);
    // A victory from a save that does not count, and then the next mission does
    const int before = Is("refused") ? 0 : 1;
    if (Is("online"))
        CheckResults(0, before);
    if (Is("refused") && leaderboards::WhyNot() != g_Options["refused"])
        Give(("refused: " + leaderboards::WhyNot()).c_str());
    if (Is("online") && SDL_getenv("WARRIORSPY_SERVER") && before)
        LookUpPlayers();
    if (coop_save::Exists(name) || coop_save::HasKept())
        Give("the save of the mission that is won");
    Lobby(Number("players", 2));
    g_Options["save"] = "8";
    g_Options["lost"] = "12";
    Play(hashes + "3", 12);
    if (g_Began > 2000)
        Give("not from its start");
    if (Is("online")) {
        // Lost, and from the save once more: every attempt is a game
        CheckResults(0, before + 1);
        WaitFor(NETSTATE_FACTIONSELECTION, 120, gamepad::A);
        WaitFor("the save", 20, [] { return CNetManager::Get()._game._bSavepoint; });
        Lobby(Number("players", 2));
        g_Options["lost"] = "20";
        Play(hashes + "4", 20);
        CheckResults(0, before + 2);
    }
    if (Is("host") && !coop_save::Exists(name))
        Give("no save");
}

// tour=N: so many missions in one sitting, each with a save, ended and begun again from there, and won
void PlayTour(const CCampaign &campaign, int index) {
    const std::string hashes = g_Options["hashes"];
    const int missions = Number("tour"), seconds = Number("seconds", 20), saved = Number("save", 12);
    std::vector<CRC> levels;  // the campaigns are read again with the menus
    for (int i = 0; i <= missions; i++)
        levels.push_back(campaign.GetLevel(index + i).displayName);
    for (int i = 0; i < missions; i++) {
        if (i)
            Lobby(Number("players", 2));
        g_Options["save"] = std::to_string(saved);
        Play(hashes + (i ? std::to_string(2 * i + 1) : ""), seconds);
        BackToLobby(false, levels[i], true);
        Lobby(Number("players", 2));
        Play(hashes + std::to_string(2 * i + 2), seconds + 4);
        if (g_Began + 2000 < saved * 1000u || g_Began > saved * 1000u + 5000)
            Give("not from the save");
        BackToLobby(true, levels[i + 1], false);
        Tell("%d of %d missions", i + 1, missions);
    }
}

// ---- The pages of the leaderboards, on the boards that thtest.py has filled ----

constexpr int kRanked = 41, kFew = 5, kOwnRank = 21;  // of the campaign, of BOARD_FEW and of this account; as in thtest.py

std::string OnPage() {
    const CUILeaderBoardManager &board = CUILeaderBoardManager::Get();
    std::string text = "at " + std::to_string(board._selectedPlayerIndex) + " of " + std::to_string(board._leaderboardsize) + ", from "
            + std::to_string(board._pivot) + ":";
    for (auto it = const_cast<ZeroList<CLBPlayer *> &>(board._playerList).GetHead(); it.GetNode(); ++it)
        text += " " + std::to_string((*it)->_rank) + " " + Narrow((*it)->_name);
    return text;
}

const CLBPlayer &OwnLine() {
    CUILeaderBoardManager &board = CUILeaderBoardManager::Get();
    if (board._selectedPlayerIndex < board._pivot || board._selectedPlayerIndex >= board._pivot + board._playerCount)
        Give("the line that is selected is not there");
    return board.GetPlayer(board._selectedPlayerIndex - board._pivot);
}

// To the list of the board with this number, from the page of the missions
void OpenBoard(int leaderboard) {
    const CCampaignManager &campaigns = CCampaignManager::Get();
    int entry = 0;
    while (entry < campaigns._campaignCount && campaigns._campaigns[entry]._Levels->leaderboard != leaderboard)
        entry++;
    WaitFor(NETSTATE_LEADERBOARDCAMPAIGNSELECTION, 10);
    for (int i = 0; i < 20; i++)
        Paced();
    SelectBoard(entry);
    Press(gamepad::A);
    WaitFor(NETSTATE_LEADERBOARDDISPLAY, 60);
    for (int i = 0; i < 20; i++)
        Paced();
    Tell("board %d: %s", leaderboard, OnPage().c_str());
}

// The page of the filters: ranks or friends (0, 1), then the top, the own place or the bottom (4, 5, 6), then the button
void Filter(int which, int order) {
    Press(gamepad::X);
    WaitFor(NETSTATE_LEADERBOARDFILTER, 10);
    for (int i = 0; i < 40; i++)
        Paced();  // the own rank comes from the server
    for (const int entry : {which, order, 7}) {
        SelectBoard(entry);
        if (entry == 7)
            Picture(("filter" + std::to_string(which) + std::to_string(order)).c_str());
        Press(gamepad::A);
    }
    WaitFor(NETSTATE_LEADERBOARDDISPLAY, 60);
    for (int i = 0; i < 20; i++)
        Paced();
    Tell("filter %d %d: %s", which, order, OnPage().c_str());
}

void PlayBoards() {
    CUILeaderBoardManager &board = CUILeaderBoardManager::Get();
    const auto expect = [](const char *what, bool bRight) {
        if (!bRight)
            Give(what);
    };
    SelectBoard(5);
    Press(gamepad::A);
    WaitFor(NETSTATE_LEADERBOARDCAMPAIGNSELECTION, 10);
    for (int i = 0; i < 20; i++)
        Paced();
    Picture("maps");
    OpenBoard(0);
    Picture("top");
    expect("the first piece", board._leaderboardsize == kRanked && board._playerCount == 16 && OwnLine()._rank == 1);
    // Down to the last one, through all the pieces, and no further
    for (int i = 0; i < kRanked + 3; i++) {
        Press(DOWN, 4);
        WaitFor(NETSTATE_LEADERBOARDDISPLAY, 60);
        expect("the way down", OwnLine()._rank == static_cast<uint32_t>(std::min(i + 2, kRanked)));
    }
    Tell("down: %s", OnPage().c_str());
    Picture("last");
    for (int i = 0; i < kRanked + 3; i++) {
        Press(UP, 4);
        WaitFor(NETSTATE_LEADERBOARDDISPLAY, 60);
        expect("the way up", OwnLine()._rank == static_cast<uint32_t>(std::max(kRanked - 1 - i, 1)));
    }
    Tell("up: %s", OnPage().c_str());
    // The mouse: a click on a line shows the player of that line.
    int width = 0, height = 0;
    display::TargetSize(width, height);
    const auto point = [&](int line) {
        ZeroVector3 min(1e7f, 1e7f, 1e7f), max(-1e7f, -1e7f, -1e7f);
        CUIMenuManager::Get().GetTopMenu()->GetMenuItemList()->GetChild(line)->GetChild(0)->GetExtents(min, max);
        g_Input.kbm.hasMousePosition = true;
        // from the menus' 640 x 480 in the middle of the picture
        const float scale = static_cast<float>(height) / 480.0f;
        g_Input.kbm.mouseX = static_cast<int>((min.x + max.x - 640.0f) / 2 * scale) + width / 2;
        g_Input.kbm.mouseY = static_cast<int>((min.y + max.y) / 2 * scale);
        for (int i = 0; i < 5; i++)
            Paced();
    };
    point(5);
    g_Input.kbm.mouseButtons = 1u << SDL_BUTTON_LEFT;
    for (int i = 0; i < 3; i++)
        Paced();
    g_Input.kbm.mouseButtons = 0;
    WaitFor(NETSTATE_LEADERBOARDPLAYERINFO, 10);
    expect("the line that was clicked", OwnLine()._rank == 6);
    for (int i = 0; i < 20; i++)
        Paced();
    Press(gamepad::B);
    WaitFor(NETSTATE_LEADERBOARDDISPLAY, 10);
    for (int i = 0; i < 20; i++)
        Paced();
    expect("the same line again", OwnLine()._rank == 6);
    g_Input.kbm = {};
    Press(DOWN, 4);
    expect("the way on from there", OwnLine()._rank == 7);
    Filter(0, 5);
    Picture("own");
    expect("the own place", OwnLine()._rank == kOwnRank && Narrow(OwnLine()._name) == g_Options["name"]);
    Press(gamepad::A);
    WaitFor(NETSTATE_LEADERBOARDPLAYERINFO, 10);
    for (int i = 0; i < 20; i++)
        Paced();
    Picture("player");
    Press(gamepad::B);
    WaitFor(NETSTATE_LEADERBOARDDISPLAY, 10);
    Filter(0, 6);
    expect("the bottom", OwnLine()._rank == kRanked);
    Filter(1, 4);
    Picture("friends");
    expect("the friends", board._playerCount == 4);
    Filter(1, 5);
    expect("the own place among the friends", OwnLine()._rank == kOwnRank);
    Press(gamepad::B);
    // Fewer than a page
    OpenBoard(12);
    for (int i = 0; i < kFew + 3; i++)
        Press(DOWN, 4);
    Picture("few");
    expect("the few", board._playerCount == kFew && OwnLine()._rank == kFew && board._pivot == 0);
    Press(gamepad::B);
    OpenBoard(13);
    Picture("empty");
    expect("the empty one", board._playerCount == 0);
    Press(gamepad::B);
    // A server that takes the call and never answers, then none at all: no picture waits for it, and B leads back.
    if (const char *silent = std::getenv("FSW_TEST_SILENT_SERVER")) {
        const std::string host = fsw::warriorspy::host;
        fsw::warriorspy::host = silent;
        WaitFor(NETSTATE_LEADERBOARDCAMPAIGNSELECTION, 10);
        for (int i = 0; i < 20; i++)
            Paced();
        SelectBoard(0);
        Press(gamepad::A);
        WaitFor(NETSTATE_LEADERBOARDDOWNLOADSTATS, 10);
        std::chrono::duration<double> longest{};
        for (int i = 0; i < 90; i++) {
            const Clock::time_point start = Clock::now();
            Frame();
            longest = std::max<std::chrono::duration<double>>(longest, Clock::now() - start);
            std::this_thread::sleep_for(std::chrono::milliseconds(33));
        }
        Picture("waits");
        Tell("the longest frame beside a silent server: %.1f ms", longest.count() * 1000);
        expect("the page of the waiting", State() == NETSTATE_LEADERBOARDDOWNLOADSTATS
                && CUIMenuManager::Get().GetTopMenu()->_nameCRC == CRC("LeaderBoardsAccessUI"));
        expect("a frame that waited", longest.count() < 0.5);
        Press(gamepad::B);
        fsw::warriorspy::host = "127.0.0.2";  // nobody there
        OpenBoard(0);
        Picture("noserver");
        expect("no connection", leaderboards::GetState() == leaderboards::State::NoServer && !board._playerCount);
        fsw::warriorspy::host = host;
        Press(gamepad::B);
        OpenBoard(0);
        expect("the server again", board._leaderboardsize == kRanked);
    }
}

// One stands still for longer than the others wait: each plays on alone, ends the mission and is back in a lobby of its own.
// The guest leaves its lobby and finds the host's; both play the mission together again.
void PlayMeetAgain(CRC level) {
    const std::string hashes = g_Options["hashes"];
    Play(hashes + "-alone", 55);
    if (CNetManager::Get()._game._NumPlayers != 1 || !CNetManager::Get()._isHost)
        Give("the partner is still there");
    g_Options.erase("told");
    BackToLobby(false, level, CProfileManager::Get().HasSave());  // the mission saves by itself, and each did it alone
    if (!Is("host")) {
        LeaveLobby();
        JoinWhenOpen();
    }
    Lobby(2);
    Play(hashes, -12);
    if (local_session::PlayerAt(0)->_slotList.count != 1)
        Give("the partner is not there");
}

// What thtest.py's server is to do from here on
void TellServer(const std::string &what) {
    const char *const file = std::getenv("FSW_TEST_SERVER");
    if (!file)
        Give("only with thtest.py");
    std::ofstream(file) << what;
}

// The page that says why, and that it says so because of the version
void Outdated(const char *picture) {
    WaitFor(NETSTATE_JOINDENIED, 40);
    if (CNetManager::Get()._denied != CNetHandshakeDenyJoin::OUTDATED)
        Give("refused for another reason");
    for (int i = 0; i < 40; i++)
        Paced();
    if (FindMenu(CRC("MPJoinDeniedUI"))->GetChild(0)->GetChild(0)->Visible(0, false))
        Give("the page also says that the game can't be joined");
    Tell("%s: %s", picture, Narrow(news_ticker::UpdateRequired().c_str()).c_str());
    Picture(picture);
}

// A release comes out while two play the one before it, with 150 seconds of the hour left: the menus say so, the mission goes
// on over the end of that time, and afterwards nothing can be hosted or joined. The third machine has the new version.
void PlayNewest(CRC level) {
    const std::string hashes = g_Options["hashes"], game = g_Options["game"];
    const std::filesystem::path late = std::filesystem::path(hashes).parent_path() / (game + ".late"),
                                done = std::filesystem::path(hashes).parent_path() / (game + ".done");
    const auto left = [] { return fsw::warriorspy::AnnouncedRelease().value_or(fsw::warriorspy::NewerRelease{}).seconds.value_or(-1); };
    if (!news_ticker::IsShown())
        Give("no ticker");
    if (Is("version")) {
        WaitFor("the end of the hour", 600, [&] { return std::filesystem::exists(late); });
        if (left() >= 0)
            Give("the newest version is told to update");
        g_Options["game"] = game + "new";
        Host(level);
        WaitFor(NETSTATE_FACTIONSELECTION, 40);
        WaitFor("the old one", 200, [&] { return std::filesystem::exists(done); });
        return;
    }
    if (left() >= 0)
        Give("a newer release before there is one");
    if (Is("host"))
        TellServer("newest 9.0.1 150");
    WaitFor("the warning", 90, [&] { return left() > 0; });
    for (int i = 0; i < 300; i++)  // the line comes in from the right
        Paced();
    const std::string warned = Narrow(news_ticker::UpdateLine().c_str());
    Tell("%s", warned.c_str());
    Picture("warning");
    if (Is("host")) {
        Host(level);
    } else {
        SearchOnline();
        Join();
    }
    Lobby(2);
    if (left() <= 0)
        Give("too late");
    Play(hashes, 75);
    WaitFor("the end of the hour", 90, [&] { return left() == 0; });
    for (int i = 0; i < 60; i++)
        Paced();
    if (State() != NETSTATE_MULTIPLAYERLOOP || news_ticker::IsShown())
        Give("the mission went on over the end of the hour, without a word");
    BackToLobby(false, level, CProfileManager::Get().HasSave());
    for (int i = 0; i < 300; i++)
        Paced();
    const std::string over = Narrow(news_ticker::UpdateLine().c_str());
    Tell("%s", over.c_str());
    if (!news_ticker::IsShown() || over.empty() || over == warned)
        Give("the lobby says nothing");
    Picture("over");
    g_Whole = 0;
    LeaveLobby();
    if (!Is("host"))
        return;
    std::ofstream(late) << "late";
    Host(level);
    Outdated("hosting");
    WaitFor(SessionPage(), 20, gamepad::A);
    for (int i = 0; i < 10; i++)
        Paced();
    SearchOnline();
    g_Options["game"] = game + "new";
    Join();
    Outdated("joining");
    std::ofstream(done) << "done";
}

// After it: the old version doesn't sign in any more, neither by itself nor with a new account. Then the release is taken back.
void SignInOutdated() {
    const auto wait = [](int frames) {
        for (int i = 0; i < frames; i++)
            Paced();
    };
    if (!Reach(NETSTATE_MAINMENU, gamepad::A))
        Give("no main menu");
    WaitFor("the refusal", 30, [] { return live_service::GetSignIn().state == live_service::SignIn::UpdateRequired; });
    if (State() != NETSTATE_MAINMENU)
        Give("a box that nobody asked for");
    const auto enter = [&] {
        Event(NETSTATEEVENT_OK, 3);
        WaitFor(NETSTATE_MULTIPLAYERUI, 10);
        wait(20);
        Press(gamepad::A);
        WaitFor(NETSTATE_CHOOSEACCOUNT, 10);
        wait(20);
    };
    enter();
    Press(gamepad::A);  // another account
    WaitFor(NETSTATE_GAMESPY_LOGIN, 10);
    wait(20);
    Picture("why");
    Press(gamepad::B);
    WaitFor(NETSTATE_CHOOSEACCOUNT, 10);
    wait(20);
    Press(DOWN);
    Press(gamepad::A);
    WaitFor(NETSTATE_NETWORKERROR, 30);
    wait(40);
    Tell("%s", Narrow(news_ticker::UpdateRequired().c_str()).c_str());
    Picture("signin");
    TellServer("newest 0.0.1 0");
    wait(60);
    if (!Reach(NETSTATE_MAINMENU, gamepad::A))
        Give("no way back");
    enter();
    Press(DOWN);
    Press(gamepad::A);
    WaitFor(NETSTATE_MPMAINMENU, 30);
    WaitFor("the end of the announcement", 90, [] { return news_ticker::UpdateLine().empty(); });
}

// draws=5: every fifth step has a picture; draws=5+2: two steps later each time; draws=0: none; draws=-7: uneven, by that seed
bool Draws(int step) {
    static const int s_nEvery = Number("draws"), s_nFrom = std::atoi(g_Options["draws"].substr(g_Options["draws"].find('+') + 1).c_str());
    if (s_nEvery < 0)
        return std::minstd_rand(static_cast<unsigned>(step * 8 - s_nEvery))() / 64 % 4 == 0;
    return s_nEvery && (step + s_nEvery - (g_Options["draws"].find('+') == std::string::npos ? 0 : s_nFrom)) % s_nEvery == 0;
}

// In a playback, which has no player of its own, between some of the steps: what a machine does for the one in front of it.
// With "own" (own_work::g_bCheck) every change to the game that comes of it is told as well.
void WorkForPlayer(int step) {
    static std::minstd_rand s_Random(5);
    if (!player_view::Several() || s_Random() / 64 % 3 == 0)
        return;
    const own_work::Scope own("the questions of the interface");
    CMovementCursor &cursor = MovementCursor();
    const auto state = cursor._State;
    const ZeroVector3 place = cursor._PresentLocationData._LogicalPos;
    ZeroList<CCore *> men;
    CAIManager::Get().GetHumanTargetList(men);
    player_view::Any([&](const player_view::View &view) {
        CAITeam *const pTeam = view.GetTeam();
        if (!pTeam)
            return false;
        if (view.Has(player_view::MOVE_CURSOR)) {
            // What the others know of it is rounded to centimetres
            const auto part = [&] { return (static_cast<int>(s_Random() / 64 % 101) - 50) * 0.0001f; };
            cursor._State = CMovementCursor::MOVEMENT_ACTST;
            cursor._PresentLocationData._LogicalPos = view.cursorPos + ZeroVector3(part(), 0.0f, part());
            CAIManager::Get()._LiveFormation.ComputeOwn(pTeam->FindHandle());
        }
        for (auto it = men.GetHead(); it; it++) {
            CAISoldier *const pMan = (*it)->GetAISoldier();
            if (!pMan || pMan->IsOut())
                continue;
            CRulesManager::Get().GetTotalCoverage(pMan, pTeam, nullptr, true);
            CRulesManager::Get().GetCoverage(pMan, pTeam->GetLeader(), nullptr, step % 2 != 0, true);
        }
        return false;
    }, player_view::CURSOR);
    cursor._State = state;
    cursor._PresentLocationData._LogicalPos = place;
}

int Machine() {
    const std::filesystem::path install = Install();
    const std::filesystem::path user = g_Options["user"];
    // A computer with much to do stands still for longer than a player's: only the scenarios about that wait as the game does.
    if (Is("whole"))
        CNetManager::s_nPatience = Number("patience", 60) * 1000;
    wire::Conditions conditions;
    if (Is("line") && !wire::ParseConditions(g_Options["line"], conditions))
        Give("what is this line");
    if (Is("online")) {
        if (!live_service::UseDevelopmentServer(user))
            Give("the tests know no server: tools/warriorspy/thtest.py starts one");
        if (Is("version"))
            fsw::warriorspy::clientVersionOverride = g_Options["version"];
        live_service::Begin(user / "warriorspy-accounts.txt");
    } else if (Is("reachable")) {
        live_service::UseDevelopmentServer(user);
        live_service::Begin(user / "warriorspy-accounts.txt");
    }
    if (Is("language"))
        SDL_setenv("FSW_TEST_TH_INSTALL", OtherLanguage(install, user / "language").string().c_str(), 1);
    g_RealTime = true;
    if (Is("voice"))
        Speak(Number("voice"));
    if (Is("clock"))
        g_SoundClock = static_cast<unsigned>(Number("clock"));
    if (Is("text"))
        LocationSetConsoleLanguage(static_cast<TLanguage>(Number("text")));
    if (Is("load")) {
        // In a session this machine needs so many seconds more for every level, and for the menus after it
        g_LevelLoaded = [] {
            if (CNetManager::Get()._state != MULTIPLAYER_GAME_STATE_NONE)
                std::this_thread::sleep_for(std::chrono::seconds(Number("load")));
        };
        // The network goes on behind the loading bar, except where the steps are fixed (UpdateLoadingBar), as they are here
        speech_lengths::g_AfterLoading = [] { CNetState::Get().Update(NETSTATEEVENT_NONE, 0, nullptr); };
    }
    if (Is("firstpicture"))  // so many seconds for the first picture of every level in a session
        CNetManager::s_pFirstPicture = [] {
            if (CNetManager::Get()._epoch)
                std::this_thread::sleep_for(std::chrono::seconds(Number("firstpicture")));
        };
    g_Lan = Is("lan");
    if (!Start(user, g_Options["pictures"]))
        Give("no start");
    if (!g_Lan)
        wire::SetTestPort(static_cast<uint16_t>(Number("port")));
    if (Is("party")) {
        std::vector<std::string> names;
        for (int i = 0; i < Number("party"); i++)
            names.push_back("GUEST " + std::to_string(i + 1));
        local_session::SetParty(names);
    }
    if (Is("split")) {
        PlaySplit(CCampaignManager::Get().GetCampaign(CCampaignManager::Get().GetDefaultCampaign())._DisplayName);
        End(0, {});
    }
    if (Is("newest") && g_Options["newest"] == "refused") {
        SignInOutdated();
        End(0, {});
    }
    if (Is("online"))
        EnterOnline();
    else
        EnterLan();
    if (Is("boards")) {
        PlayBoards();
        End(0, {});
    }
    wire::SetConditions(conditions);
    if (Is("spoil"))
        CNetManager::s_OnSave = SpoilSave;
    CCampaignManager &campaigns = CCampaignManager::Get();
    // A mission of the campaign, or with versus=N a map of the multiplayer campaigns, counted through all of them
    const CCampaign *pCampaign = &campaigns.GetCampaign(campaigns.GetDefaultCampaign());
    int index = Number("level", 1);
    if (Is("versus")) {
        index = Number("versus");
        for (int i = 0; i < campaigns._campaignCount; i++) {
            pCampaign = &campaigns._campaigns[i];
            if (pCampaign->_bMultiplayer && index < pCampaign->_LevelCount)
                break;
            index -= pCampaign->_bMultiplayer ? pCampaign->_LevelCount : 0;
        }
    }
    if (Is("list")) {
        for (int c = 0; c < campaigns._campaignCount; c++) for (int i = 0; i < campaigns._campaigns[c]._LevelCount; i++) {
            const CamLevel &level = campaigns._campaigns[c]._Levels[i];
            std::string sides;
            for (int k = 0; k < level.count; k++)
                sides += " " + std::to_string(level.factions[k].count);
            if (const CamChapter &chapter = campaigns._campaigns[c]._Chapters[0]; !i && campaigns._campaigns[c]._bMultiplayer)
                for (int p = 0; p < chapter.paramCount; p++) {
                    const CamParam &param = chapter.params[p];
                    std::string line = Narrow(campaigns._campaigns[c].GetString(param.displayName)) + ":";
                    for (int k = 0; k < param.count; k++)
                        line += " [" + Narrow(campaigns._campaigns[c].GetString(param.keys[k])) + "]";
                    Tell("  option %d %s", p, line.c_str());
                }
            Tell("%s %d %s %08x:%s squads", campaigns._campaigns[c]._bMultiplayer ? "versus" : "together", i, level.file, CRC(level.displayName).crc,
                    sides.c_str());
        }
        End(0, {});
    }
    const CRC level = pCampaign->GetLevel(index).displayName;
    if (Is("draws"))
        g_pDraws = Draws;
    const std::filesystem::path done = std::filesystem::path(g_Options["hashes"]).parent_path() / (g_Options["game"] + ".done");
    if (Is("refuse")) {
        g_Options["game"] += g_Options["refuse"];
        Host(level);
        Refuse(done);
    }
    if (Is("tryall"))
        TryAll(done);
    if (Is("newest")) {
        PlayNewest(level);
        End(0, {});
    }
    if (Is("host") && Is("saved"))
        HostByButtons(true);
    else if (Is("host"))
        Host(level);
    else {
        if (Is("online"))
            SearchOnline();
        Join();
    }
    if (Is("saved")) {
        PlaySaved(*pCampaign, index);
        End(0, {});
    }
    Lobby(Number("players", 2));
    if (Is("campaign"))
        PlayCampaign(*pCampaign, index);
    else if (Is("tour"))
        PlayTour(*pCampaign, index);
    else if (Is("comeback"))
        PlayComeback();
    else if (Is("returns"))
        PlayReturns();
    else if (Is("meetagain"))
        PlayMeetAgain(level);
    else if (Is("round"))
        PlayRound();
    else if (Is("result"))
        PlayResult(level);
    else
        Play(g_Options["hashes"], Number("seconds", 40));
    if (Is("reachable")) {  // a game over the local network has nothing to ask the server
        BackToLobby(false, level, CProfileManager::Get().HasSave());
        g_Whole = 0;
        LeaveLobby();
        if (const auto *news = live_service::GetNews(); news->answers() || !news->error().empty())
            Give("the server was asked for the news");
    }
    End(0, {});
}

std::string ReadAll(const std::string &name) {
    std::ifstream file(name, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

// --replay replay=FILE.replay [with FILE.save] user=FOLDER [hashes=FILE] [invincible] [language] [pictures=FOLDER [every=SECONDS]]: a session as one machine recorded it, on this one alone, without
// network or pilot and as fast as it goes, from whatever copy of the game. The playback ends at the first second whose state
// is another one than in the session.
int Replay() {
    pilot::g_bEndless = Is("endless");
    const std::filesystem::path install = Install();
    if (Is("language"))
        SDL_setenv("FSW_TEST_TH_INSTALL", OtherLanguage(install, std::filesystem::path(g_Options["user"]) / "language").string().c_str(), 1);
    if (!Start(g_Options["user"], g_Options["pictures"]))
        Give("no start");
    const std::string from = g_Options["replay"], data = ReadAll(from);
    CReplayHeader header;
    if (data.size() < sizeof(header))
        Give("no such replay");
    std::memcpy(static_cast<void *>(&header), data.data(), sizeof(header));
    CSettings::Get()._currentLevel = header._kData._levelName;
    // The profile keeps the difficulty: hard against each other as the lobby has it, else the pilot's easy one
    CCampaignManager &campaigns = CCampaignManager::Get();
    const bool bVersus = campaigns.GetCampaign(campaigns.GetCampaignFromLevel(header._kData._levelName))._bMultiplayer;
    CRulesManager::Get().SetDifficulty(bVersus ? DIFFICULTY_HARD : DIFFICULTY_EASY);
    CBitStream stream(static_cast<uint32_t>(data.size()) + 0x100);
    stream.WriteData(data.data(), static_cast<uint32_t>(data.size()));
    const std::string save = ReadAll(std::filesystem::path(from).replace_extension(".save").string());
    if (!save.empty())
        files::Write(g_szReplayFileName, {save.begin(), save.end()});
    wchar name[8] = {'N', 'E', 'T'};
    ZeroWideStrT<64> wide;
    wide.Set(name);
    if (!CProfileManager::Get().SaveReplay(&stream, wide))
        Give("the replay is not kept");
    if (Is("hashes"))
        hash_log::Open(g_Options["hashes"]);
    if (Is("steps"))
        step_log::Open(g_Options["hashes"] + ".steps");
    if (Is("draws"))
        g_pDraws = Draws;
    if (!Reach(NETSTATE_PLAYMENU, gamepad::A, 1))
        Give("no play menu");
    Press(UP);
    Press(RIGHT);
    Press(gamepad::A);
    if (State() != NETSTATE_REPLAYSELECTION)
        Give("no page of replays");
    CReplayManager &replays = CReplayManager::Get();
    for (int i = 0; i < 6000 && !replays.GetPlaybackStream(); i++) {
        Protect();
        Frame(i % 40 < 3 ? static_cast<int>(gamepad::A) : -1);
    }
    uint32_t last = 0, picture = 0;
    int steps = 0;
    while (replays.GetPlaybackStream()) {
        last = Now();
        Protect();
        if (Is("pictures") && last >= picture) {
            char name[16];
            std::snprintf(name, sizeof(name), "%05u.png", last / 1000);
            display::TakePicture(std::filesystem::path(g_Options["pictures"]) / name);
            picture = last + 1000 * static_cast<uint32_t>(Number("every", 30));
        }
        Frame();
        if (Is("own")) {
            WorkForPlayer(++steps);
            own_work::g_bCheck = steps % 4 == 0;  // it takes as long as the step
        }
    }
    hash_log::Close();
    own_work::g_bCheck = false;
    if (own_work::CountChanges())
        Give("what a machine does for its own player changes the game");
    const uint32_t end = static_cast<uint32_t>(header._kData._lPlaybackTime);
    Tell("played to %.2f s of %.2f", last / 1000.0, end / 1000.0);
    End(last + 40 < end, {});
}

#if !defined(_WIN32)

struct Scenario {
    const char *name;
    std::vector<std::string> machines;  // each one's options
    std::string all;                    // everybody's
    size_t compared = 8;                // so many machines' hashes, from the first
};

// Two or more machines; "|" stands between two options
const std::vector<Scenario> &Scenarios() {
    static const std::vector<Scenario> s_All = {
            {"two", {"host", ""}, "players=2|seconds=60"},
            {"languages", {"host", "language"}, "players=2|seconds=60|replayed"},
            {"adhoc", {"host|side=0", "side=1", "side=1"}, "players=3|seconds=60|versus=1|adhoc"},
            // The host's sounds never end, so that all voices are taken and lines get none; the guest's are over at once.
            {"sounds", {"host|clock=0", "clock=60"}, "players=2|seconds=60"},
            // The first mission's hints wait for what is on the screen; the guest's has a picture only every fifth step
            {"draws", {"host", "draws=5"}, "players=2|seconds=75|level=0"},
            // Whether a place in memory is given again (heap_places.h), and what a machine does for its own player, can't change the game;
            // the recording of it goes the same way with either
            {"places", {"host|places=last", "places=never|draws=-3"}, "players=2|seconds=75|level=0|replayed=own"},
            {"campaign", {"host", ""}, "players=2|campaign|save=12"},
            // The host's disk is full at the save: both go on from the one in its memory
            {"campaignfull", {"host|full", ""}, "players=2|campaign|save=12"},
            // The guest is through the scores first and hears of the next mission in the lobby
            {"campaignslow", {"host|slow=90", ""}, "players=2|campaign|save=12"},
            // After "campaign": two players at one machine go on from its last save, and from theirs two programs over the network
            {"campaignsplit", {"host"}, "split|saved=8", 0},
            // After "campaign" too, before "campaignagain", which gives the save up: a guest who can't use the save hears of it and leaves, the host goes on
            {"campaigncutagain", {"host|alone", "expectout|spoil=1"}, "again|players=2|saved=14", 0},
            {"campaignoldagain", {"host|alone", "expectout|spoil=2"}, "again|players=2|saved=14", 0},
            {"campaignotheragain", {"host|alone", "expectout|spoil=3"}, "again|players=2|saved=14", 0},
            {"campaignagain", {"host", ""}, "again|players=2|saved=14"},
            // The host has chosen and is ready before the guest has a side
            {"slowguest", {"host", "slow=150"}, "players=2|seconds=5"},
            {"slowhost", {"host|slow=150", ""}, "players=2|seconds=5"},
            // One of them loads for longer than anybody waits for a word: 11 s more for each of three levels and the menus between, and 25 s
            {"loadguest", {"host", "load=11"}, "players=2|campaign|save=12"},
            {"loadhost", {"host|load=11", ""}, "players=2|campaign|save=12"},
            {"loadguestlong", {"host|side=0", "side=1|load=25"}, "players=2|seconds=10|versus=3"},
            {"loadhostlong", {"host|side=0|load=25", "side=1"}, "players=2|seconds=10|versus=3"},
            // ... or for its first picture
            {"pictureguest", {"host", "firstpicture=11"}, "players=2|campaign|save=12"},
            {"picturehost", {"host|side=0|firstpicture=11", "side=1"}, "players=2|seconds=10|versus=3"},
            {"badlobby", {"host", ""}, "players=2|seconds=5|line=delay=50,jitter=50,loss=10,reorder=10"},
            {"bad50", {"host", ""}, "players=2|seconds=60|line=delay=25,jitter=10,loss=1,reorder=2"},
            {"bad150", {"host", ""}, "players=2|seconds=60|line=delay=75,jitter=30,loss=3,reorder=5"},
            {"bad300", {"host", ""}, "players=2|seconds=60|line=delay=150,jitter=50,loss=5,reorder=5"},
            {"guestleaves", {"host|alone|told=left", "leave=20"}, "players=2|seconds=60"},
            {"guestgone", {"host|alone|told=lost", "kill=20"}, "players=2|seconds=60|line=delay=25,jitter=10,loss=2,reorder=2"},
            {"hostgone", {"host|kill=20", "alone|saves|told=lost"}, "players=2|seconds=60|save=12"},
            {"hostloadgone", {"host|killload", "alone|told=lost"}, "players=2|seconds=60", 0},
            {"comeback", {"host", "away=15"}, "players=2|comeback|save=12"},
            {"returns", {"host|side=0", "side=0|away=20", "side=1"}, "players=3|returns|versus=5"},
            {"meetagain", {"host", "freeze=40|for=9000"}, "players=2|meetagain|told=lost"},
            {"hostmeetsagain", {"host|freeze=40|for=9000", ""}, "players=2|meetagain|told=lost"},
            {"hostleaves", {"host|leave=20", "alone|told=left"}, "players=2|seconds=60"},
            {"differs", {"host|expectout", "expectout|differ=10"}, "players=2|seconds=30", 1},
            {"denied", {"refuse=version", "refuse=content", "refuse=original", "refuse=full", "refuse=locked", "tryall"}, "", 0},
            {"standsstill", {"host", "freeze=15|for=3000"}, "players=2|seconds=60"},
            // Orders noted for the scripts while the host waits for the guest; then the host's recording, played alone
            {"waits", {"host|notes", "notes|freeze=8|for=2000"}, "players=2|seconds=60|replayed"},
            {"rejoin", {"host", "rejoin"}, "players=2|seconds=10|line=delay=25,jitter=10,loss=2,reorder=2"},
            {"lobbygone", {"host|side=0|late", "side=1|late", "killlobby"}, "players=2|seconds=20|versus=1", 2},
            {"loadgone", {"host|side=0", "side=1", "side=1|killload"}, "players=3|seconds=20|versus=1", 2},
            // One of them has no memory for the level and leaves by the page that says so: the others play on, and he comes again
            {"nomemory", {"host|side=0", "side=1", "side=0|nomemory"}, "players=3|returns|versus=5"},
            {"nomemoryguest", {"host|alone|told=left", "nomemory"}, "players=2|seconds=60"},
            {"nomemoryhost", {"host|nomemory", "alone|told=left"}, "players=2|seconds=60"},
            {"four", {"host|side=0", "side=1", "side=2|optional", "side=3|optional"}, "players=4|seconds=60|versus=3|line=delay=25,jitter=10,loss=1,reorder=2"},
            {"party", {"host|side=0|party=1", "side=1|party=1"}, "players=4|seconds=60|versus=0"},
            // Everybody hears everybody in the lobby and in a mission only the own side; machine 1 mutes machine 0.
            {"voice", {"host|side=0|voice=0|lobby=123|hears=1|then=", "side=0|voice=1|lobby=023|hears=0|then=|mutes",
                              "side=1|voice=2|lobby=013|hears=3|then=3", "side=1|voice=3|lobby=012|hears=2|then=2"},
                    "players=4|seconds=20|versus=1|line=delay=25,jitter=10,loss=1,reorder=2"},
            {"eight", {"host|side=0|party=1", "side=1|party=1", "side=0|party=1", "side=1|party=1"}, "players=8|seconds=60|versus=1"},
            // Over a WarriorSpy server of their own (tools/warriorspy/thtest.py)
            {"online", {"host|name=Host", "name=Guest"}, "online|players=2|seconds=40"},
            // After "online" on the same server: the accounts are there and sign in by themselves
            {"onlineagain", {"host|name=Host", "name=Guest"}, "online|again|players=2|seconds=20"},
            // Only the newest release plays online (PlayNewest)
            {"onlinenewest", {"host|name=Old", "name=Older", "name=New|version=9.0.1"}, "online|newest|players=2|level=2", 2},
            {"onlinenewestagain", {"host|name=Old"}, "online|newest=refused|players=1", 0},
            {"onlinelan", {"host", ""}, "reachable|players=2|seconds=5"},
            // The pages, on boards that thtest.py fills; before others put their results there
            {"onlineboards", {"host|name=Reader"}, "online|boards|players=1", 0},
            {"onlinecampaign", {"host|name=Leader", "name=Partner"}, "online|players=2|campaign|save=12"},
            // After it, with its profiles: the mission of its last save is won. As its fourth game.
            {"onlinecampaignagain", {"host|name=Leader", "name=Partner"}, "online|again|players=2|saved=8|games=4"},
            // The server is away when the game ends
            {"onlineoutage", {"host|name=Anna", "name=Berta"}, "online|result|server=away|players=2|lost=28"},
            // Two programs with one profile, which end at the same moment
            {"onlineshared", {"host|name=Karin", "name=Laura"}, "online|result|shared|server=away|players=2|lost=28"},
            // It can't write; it doesn't know this version of the mission
            {"onlinefull", {"host|name=Clara", "name=Doris"}, "online|result|server=full|players=2|lost=28"},
            {"onlineunlisted", {"host|name=Edith", "name=Frida"}, "online|result|server=unlisted|players=2|lost=40"},
            // The host's save comes from a changed game, from the program before the leaderboards: nobody's victory counts
            {"onlinedebugged", {"host|name=Greta", "name=Helga"}, "online|players=2|campaign|save=12|debugged|refused=the debug menu was used"},
            {"onlineoldsave", {"host|name=Irene", "name=Julia"}, "online|players=2|campaign|save=12|oldsave|refused=not played online from its start"},
            // One of the two leaves, the other one goes on: only for this one does it count
            {"onlinestays", {"host|kill=8|name=Goes", "alone|name=Stays"}, "online|result|players=2|lost=28", 0},
            // Somebody without an account plays at the first one's machine
            {"onlineparty", {"host|side=0|party=1|name=Owner", "side=1|name=Rival"}, "online|result|players=3|versus=1|accounts=2|lost=15"},
            {"onlinefour", {"host|side=0|name=Host", "side=1|name=Second", "side=2|optional|name=Third", "side=3|optional|name=Fourth"},
                    "online|players=4|seconds=40|versus=3"},
            {"onlineeight", {"host|side=0|name=Able", "side=1|name=Baker", "side=0|name=Charlie", "side=1|name=Dog", "side=0|name=Easy",
                                    "side=1|name=Fox", "side=0|name=George", "side=1|name=Item"},
                    "online|players=8|seconds=60|versus=1"},
            {"onlinevoice", {"host|side=0|voice=0|lobby=123|hears=1|then=|name=Anna", "side=0|voice=1|lobby=023|hears=0|then=|mutes|name=Bert",
                                    "side=1|voice=2|lobby=013|hears=3|then=3|name=Carl", "side=1|voice=3|lobby=012|hears=2|then=2|name=Dora"},
                    "online|players=4|seconds=20|versus=1"},
            {"onlineguestgone", {"host|alone|name=Host", "kill=20|name=Goner"}, "online|players=2|seconds=60"},
            {"onlinehostgone", {"host|kill=20|name=Host", "alone|saves|name=Guest"}, "online|players=2|seconds=60|save=12"},
            // Rounds to the end of their rules, faster than the clock, and the next one: MO_MPStartMonastery, PR_MPProjectsRidealong,
            // BD_MPEndBusDepot; then a mission of the campaign to its victory
            {"round4", {"host|side=0", "side=1"}, "players=2|round=2400|fast|versus=4"},
            // Four sides with a squad each that nobody has to take
            {"round3", {"host|side=0", "side=1", "side=2|optional", "side=3|optional"}, "players=4|round=2400|fast|versus=3"},
            {"round5", {"host|side=0", "side=1", "side=0", "side=1"}, "players=4|round=2400|fast|versus=5"},
            {"round6", {"host|side=0", "side=1", "side=0", "side=1"}, "players=4|round=2400|fast|versus=6"},
            {"onlineround", {"host|side=0|name=First", "side=1|name=Other"}, "online|players=2|round=2400|fast|versus=5"},
            {"nextmission", {"host|won=20|slow=40", ""}, "players=2|round=3600|fast|invincible|level=1"},
            // The mission with three squads
            {"behind", {"host|stay=15", "behind=2", "behind=5"}, "players=3|tour=1|invincible|level=0"},
            {"mission", {"host", ""}, "players=2|round=3600|fast|invincible|level=1"},
            // The host has only the touch screen: its orders go to places that a stick's cursor would have to walk to
            {"touch", {"host|touch", ""}, "players=2|round=3600|fast|invincible|level=1"},
            // The only mission with three squads
            {"mission3", {"host", "", ""}, "players=3|round=3600|fast|invincible|level=0"},
            {"thirdgone", {"host|side=0", "side=1", "side=1|kill=20"}, "players=3|seconds=60|versus=2|line=delay=50,jitter=20,loss=3,reorder=5"},
    };
    return s_All;
}

std::vector<std::string> Split(const std::string &text, char at) {
    std::vector<std::string> parts;
    std::stringstream stream(text);
    for (std::string part; std::getline(stream, part, at);)
        if (!part.empty())
            parts.push_back(part);
    return parts;
}

// By the time of the mission: everything of the line that has to be the same
std::map<long, std::string> ReadHashes(const std::filesystem::path &file) {
    std::map<long, std::string> lines;
    std::ifstream stream(file);
    for (std::string line; std::getline(stream, line);) {
        const size_t time = line.find("\"time\": "), random = line.find("\"random\": "), frame = line.find("\"frame\"");
        if (time != std::string::npos && random != std::string::npos && line.back() == '}')
            lines[std::atol(line.c_str() + time + 8)] = line.substr(0, frame) + line.substr(random);
    }
    return lines;
}

int Compare(const std::vector<std::filesystem::path> &files) {
    std::vector<std::map<long, std::string>> all;
    if (files.empty())
        return 0;
    for (const auto &file : files)
        all.push_back(ReadHashes(file));
    for (size_t i = 1; i < all.size(); i++) {
        int same = 0;
        for (const auto &[time, line] : all[i]) {
            const auto other = all[0].find(time);
            if (other == all[0].end())
                continue;
            if (other->second != line) {
                std::printf("    machine %zu differs at %.2f s after %d equal seconds\n      %s\n      %s\n", i, time / 1000.0, same,
                        other->second.c_str(), line.c_str());
                return 1;
            }
            same++;
        }
        std::printf("    machine %zu: %d seconds equal\n", i, same);
        if (same < 4) {
            std::printf("    too few\n");
            return 1;
        }
    }
    return 0;
}

// Nobody goes away in it, on purpose or because he is given up.
bool StaysWhole(const Scenario &scenario) {
    std::string all = scenario.all;
    for (const std::string &machine : scenario.machines)
        all += "|" + machine;
    for (const std::string &option : Split(all, '|'))
        for (const char *goes : {"alone", "expectout", "nomemory", "kill", "leave", "away", "comeback", "meetagain", "rejoin", "refuse", "split", "saved", "late", "load", "firstpicture"})
            if (option.starts_with(goes))
                return false;
    return true;
}

void TellStandstills(const std::vector<std::filesystem::path> &logs) {
    for (size_t i = 0; i < logs.size(); i++) {
        std::ifstream log(logs[i]);
        for (std::string line; std::getline(log, line);)
            if (line.find("stood still") != std::string::npos || line.find("connection lost") != std::string::npos)
                std::printf("    machine %zu: %s\n", i, line.c_str());
    }
}

int Run(const Scenario &scenario, const char *program, const std::filesystem::path &folder) {
    std::printf("%s\n", scenario.name);
    std::vector<pid_t> machines;
    std::vector<std::filesystem::path> hashes, logs;
    for (size_t i = 0; i < scenario.machines.size(); i++) {
        const std::string name = scenario.name + std::to_string(i);
        // "...again" and "...split" go on with the profiles of the scenario before them.
        const std::string whole = scenario.name;
        const bool bGoesOn = whole.ends_with("again") || whole.ends_with("split");
        const std::string user = (!bGoesOn ? whole : whole.starts_with("campaign") ? "campaign" : whole.substr(0, whole.size() - 5))
                + (whole.ends_with("shared") ? "" : std::to_string(i));
        if (!bGoesOn)
            std::filesystem::remove_all(folder / user);
        std::filesystem::create_directories(folder / user);
        hashes.push_back(folder / (name + ".jsonl"));
        for (const char *mission : {"", "2", "3"})
            std::filesystem::remove(hashes.back().string() + mission);
        std::filesystem::remove(folder / "comeback.refused");
        logs.push_back(folder / (name + ".log"));
        std::vector<std::string> arguments = {program, "--machine", "user=" + (folder / user).string(), "hashes=" + hashes.back().string(),
                "seed=" + std::to_string(i + 1), "game=TEST " + std::to_string(getpid()), "port=" + std::to_string(20000 + getpid() % 12000)};
        if (const char *pictures = std::getenv("TH_TEST_PICTURES"))
            arguments.push_back(std::string("pictures=") + pictures);
        for (const std::string &part : {scenario.all, scenario.machines[i]})
            for (const std::string &option : Split(part, '|'))
                arguments.push_back(option);
        if (StaysWhole(scenario))
            arguments.push_back("whole");
        // Last, for these count: "level=5" for another mission
        if (const char *more = std::getenv("TH_NET_OPTIONS"))
            for (const std::string &option : Split(more, '|'))
                arguments.push_back(option);
        const pid_t child = fork();
        if (child == 0) {
#if defined(__linux__)
            prctl(PR_SET_PDEATHSIG, SIGKILL);
#endif
            if (const char *installs = std::getenv("TH_NET_INSTALLS")) {
                const std::vector<std::string> copies = Split(installs, '|');
                if (!copies.empty())
                    setenv("FSW_TEST_TH_INSTALL", copies[i % copies.size()].c_str(), 1);
            }
            std::vector<char *> pointers;
            for (std::string &argument : arguments)
                pointers.push_back(argument.data());
            pointers.push_back(nullptr);
            if (!std::freopen(logs.back().c_str(), "w", stdout) || dup2(1, 2) < 0)
                _exit(126);
            // For all machines but the first one, like tools/th-state/shuffle.c
            if (const char *library = std::getenv("TH_NET_PRELOAD"); library && i)
                setenv("LD_PRELOAD", library, 1);
            // The first one compares what the game keeps from step to step, the others only use it: that makes no difference
            if (i)
                setenv("KEPT_ANSWERS", "0", 0);
            // Read before main()
            if (scenario.machines[i] == "refuse=original")
                setenv("FSWTH_AS_ORIGINAL", "1", 1);
            if (scenario.machines[i].ends_with("|touch"))
                setenv("FSW_DEV_TOUCH", "1", 1);
            // Any scenario of a LAN game, over the stations that stand for handhelds (TH_NET_OPTIONS=adhoc)
            if (std::find(arguments.begin(), arguments.end(), "adhoc") != arguments.end())
                setenv("FSW_DEV_ADHOC", std::to_string(34000 + getppid() % 12000).c_str(), 1);
            // TH_NET_DEBUG=1: machine 1 in a debugger, which writes to its log where it crashed
            if (const char *debug = std::getenv("TH_NET_DEBUG"); debug && std::atoi(debug) == static_cast<int>(i)) {
                std::vector<char *> gdb;
                static char s_Gdb[][8] = {"gdb", "-batch", "-ex", "run", "-ex", "bt 16", "--args"};
                for (char *argument : s_Gdb)
                    gdb.push_back(argument);
                gdb.insert(gdb.end(), pointers.begin(), pointers.end());
                execvp(gdb[0], gdb.data());
            }
            execv("/proc/self/exe", pointers.data());
            execv(program, pointers.data());
            _exit(127);
        }
        machines.push_back(child);
    }
    int failures = 0;
    Clock::time_point end = Clock::now() + std::chrono::seconds(scenario.all.find("round=3600") != std::string::npos ? 3600 : 900);
    if (const char *more = std::getenv("TH_NET_OPTIONS"); more && std::strstr(more, "later="))
        end += std::chrono::hours(2);
    std::vector<bool> done(machines.size());
    for (size_t left = machines.size(); left;) {
        for (size_t i = 0; i < machines.size(); i++) {
            int status = 0;
            if (done[i] || waitpid(machines[i], &status, WNOHANG) == 0)
                continue;
            done[i] = true;
            left--;
            if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
                std::printf("    machine %zu ended with status %x\n", i, static_cast<unsigned>(status));
                failures++;
                end = std::min(end, Clock::now() + std::chrono::seconds(30));  // the others have nobody to play with
                std::ifstream log(logs[i]);
                std::vector<std::string> lines;
                for (std::string line; std::getline(log, line);)
                    if (line.find("perf:") == std::string::npos)
                        lines.push_back(line);
                // Enough for the last turns' parts (CNetSyncHash::LogParts) and what came before them
                for (size_t n = lines.size() > 40 ? lines.size() - 40 : 0; n < lines.size(); n++)
                    std::printf("      %s\n", lines[n].c_str());
            }
        }
        if (Clock::now() > end) {
            std::printf("    takes too long\n");
            for (size_t i = 0; i < machines.size(); i++)
                if (!done[i])
                    kill(machines[i], SIGKILL), waitpid(machines[i], nullptr, 0);
            TellStandstills(logs);
            return failures + 1;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    if (failures)
        TellStandstills(logs);
    hashes.resize(std::min(hashes.size(), scenario.compared));
    std::vector<std::filesystem::path> first;
    for (size_t i = 0; i < hashes.size(); i++)
        if (scenario.machines[i].find("nomemory") == std::string::npos)
            first.push_back(hashes[i]);
    failures += Compare(first);
    for (const char *mission : {"2", "3"}) {  // the missions after the first one
        std::vector<std::filesystem::path> files = hashes;
        for (std::filesystem::path &file : files)
            file += mission;
        if (!files.empty() && std::filesystem::exists(files[0]))
            failures += Compare(files);
    }
    // Machine 0's recording of the session, played on the copy of the game that the last one has; with "replayed=own" in both extremes
    const bool bOwn = scenario.all.ends_with("|replayed=own");
    for (const char *places : {"last", "never"}) {
        if (scenario.all.find("replayed") == std::string::npos || failures || (!bOwn && !std::strcmp(places, "never")))
            break;
        const std::filesystem::path again = folder / (std::string(scenario.name) + "-replay");
        std::filesystem::remove_all(again);
        std::vector<std::string> arguments = {program, "--replay", "replay=" + std::filesystem::path(logs[0]).replace_extension(".replay").string(),
                "user=" + again.string(), "hashes=" + again.string() + ".jsonl"};
        if (scenario.machines.back() == "language")
            arguments.push_back("language");
        if (bOwn) {
            arguments.push_back("own");
            arguments.push_back(std::string("places=") + places);
        }
        std::vector<char *> pointers;
        for (const std::string &argument : arguments)
            pointers.push_back(const_cast<char *>(argument.c_str()));
        pointers.push_back(nullptr);
        const pid_t child = fork();
        if (child == 0) {
#if defined(__linux__)
            prctl(PR_SET_PDEATHSIG, SIGKILL);
#endif
            execv("/proc/self/exe", pointers.data());
            _exit(127);
        }
        int status = 0;
        waitpid(child, &status, 0);
        if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
            std::printf("    the recording ended with status %x\n", static_cast<unsigned>(status));
            failures++;
        }
        failures += Compare({hashes[0], again.string() + ".jsonl"});
    }
    return failures;
}

#endif

}  // namespace

int main(int argc, char **argv) {
    std::setvbuf(stdout, nullptr, _IOLBF, 1024);
    if (argc > 1 && (!std::strcmp(argv[1], "--machine") || !std::strcmp(argv[1], "--replay"))) {
        for (int i = 2; i < argc; i++) {
            const std::string option = argv[i];
            const size_t at = option.find('=');
            g_Options[option.substr(0, at)] = at == std::string::npos ? "" : option.substr(at + 1);
        }
        if (Is("places") && !heap_places::Set(g_Options["places"] == "last" ? heap_places::LAST : heap_places::NEVER))
            return 77;
        g_ReplaySize = 0x1000000;
        return !std::strcmp(argv[1], "--replay") ? Replay() : Machine();
    }
#if defined(_WIN32)
    std::puts("skipped: this test starts itself several times, which is only written for POSIX");
    return 77;
#else
    Install();
    // The logs and hashes stay where TH_NET_FOLDER says.
    const char *const keep = std::getenv("TH_NET_FOLDER");
    const std::filesystem::path folder = keep ? std::filesystem::path(keep) : NewUserFolder();
    std::filesystem::create_directories(folder);
    int failures = 0, run = 0;
    for (const Scenario &scenario : Scenarios()) {
        if (argc > 1 ? std::none_of(argv + 1, argv + argc, [&](const char *name) { return !std::strcmp(name, scenario.name); }) : scenario.all.starts_with("online"))
            continue;
        run++;
        failures += Run(scenario, argv[0], folder);
    }
    if (!run) {
        std::puts("no such scenario");
        failures++;
    }
    if (!keep) {
        std::error_code ignored;
        std::filesystem::remove_all(folder, ignored);
    }
    std::printf("%d failures\n", failures);
    return failures != 0;
#endif
}
