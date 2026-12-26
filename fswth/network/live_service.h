#pragma once
// What Xbox Live was for the original: accounts, the list of games and the ways between the players' machines. Here it
// is WarriorSpy, with the first game's client (fsw/network): the same accounts, a title and so a list of its own.
// CLiveLogon, CSession, the match queries and CLiveFriends stand on this where they called XONLINE. Nothing here waits:
// the work is done on the connection's own thread, Update() brings what came of it.
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "fsw/network/friends.h"  // found without the network library's folder, too
#include "fsw/network/way.h"

namespace fsw::warriorspy {
class NewsFeed;
}

namespace fswth::live_service {

// A section [title:fswth] of the server's configuration: this key, accounts=fswps2pal, players=8
inline constexpr std::string_view kTitle = "fswth";
inline constexpr char kTitleKey[] = "WSFTH1";
inline constexpr int kPlayers = 8;

// Development builds and tests: the server that FSW_WARRIORSPY_HOST names instead of the public one; false without it.
bool UseDevelopmentServer(const std::filesystem::path &folder);
// The accounts file: the account used last signs in by itself from here on.
void Begin(const std::filesystem::path &accounts);
void Update();
void End();
bool IsRunning();
fsw::warriorspy::NewsFeed *GetNews();  // the ticker's; null: not running

struct Account {
    int id = 0;
    std::string name;
    bool bNeedsPassword = false;
};
std::vector<Account> GetAccounts();  // of this device, the one used last first
bool AreAccountsReachable();  // false: their file is there, but it can't be read or written now

enum class SignIn { Out, Going, In, Denied, NoServer, InUse, Elsewhere, UpdateRequired, Failed };
struct SignInState {
    SignIn state = SignIn::Out;
    int account = 0;
    std::string name;
    std::string message;  // the server's own words for a refused name or password
};
const SignInState &GetSignIn();
bool Choose(int account);  // false: its password is needed
void Enter(std::string name, std::string password, bool bCreate);
void SignOut();
void Remove(int account);
void Hurry();  // the online pages are open: no long pause before the next try

// A game as the list shows it. `machine` is the host's address in the session (wire.h), 0 until it has one.
struct Game {
    uint32_t machine = 0;
    std::string host;
    std::u16string name;
    uint32_t level = 0, version = 0;
    bool bVersus = false, bCustom = false, bSpectators = false, bManualSlots = false, bRecycle = false;
    bool bPrivate = false, bOpen = false;  // open: somebody can join now
    int filled = 0, places = 0;
    int pingMs = 0;            // 0: not known
    std::string address;       // for GetQuality: the host's, and its way to the server in ms
    int hostPing = 0;
};

enum class Result { None, Working, Done, Failed };

void Search();
Result GetSearchResult();
const std::vector<Game> &GetGames();
// What is known by now of the way to a game's host (fsw/network/way.h): asked while the game is on the screen
fsw::warriorspy::Quality GetQuality(uint32_t machine);

// The own game
void Host(const Game &game);
Result GetHostResult();
void Show(const Game &game);  // it changed
void CloseGame();  // also the one that was joined

// The way to a game's host: when it is done the host is on the wire. A friend's game is the one he hosts, or the one of
// his invitation, which is accepted with it and leads into a private game too.
void Join(uint32_t machine);
void JoinFriend(int account, const std::string &name, bool bInvited);
Result GetJoinResult();
bool WasOutdated();  // the last game could not be hosted or joined because the server wants a newer version
uint32_t GetJoinedMachine();

// Friends (fsw/network/friends.h)
const std::vector<fsw::friends::Entry> &GetFriends();
uint32_t GetFriendsRevision();  // another number after every change
void FriendCommand(const std::string &line);
std::vector<fsw::friends::Reply> TakeReplies();
void ShowPresence(bool bMission, uint32_t level, bool bVoice, bool bVisible);

// For the tests: a game's text on the server's list and back
std::string Write(const Game &game);
bool Read(std::string_view text, Game &game);

}  // namespace fswth::live_service
