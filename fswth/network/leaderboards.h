#pragma once
// The leaderboards on WarriorSpy, where the original had Xbox Live's statistics: what one game brought is handed in when
// it ends, the server adds up and ranks. CLiveManager's Leaderboard functions and the pages stand on this. Nothing here
// waits: every request has a thread of its own, Update() brings what came of it.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "fswth/fwd.h"
#include "fsw/network/account.h"  // found without the network library's folder, too

namespace fswth::leaderboards {

using fsw::warriorspy::BoardLine;
using fsw::warriorspy::BoardResult;

void Update();  // once a frame, in the menus and in a mission
void End();

// ---- What counts ----
// A mission of the campaign played together can go on from a save, later and with others. What it began as goes with the
// save: a victory counts once, however often the last save is loaded, and only when it was played online from its start.

// A mission begins; pSave: from this save (a whole buffer of coop_save's), nullptr: at its start
void BeginMission(CBitStream *pSave);
// The end of a save's buffer belongs to this, the saves before it have zeros there. False: no room, and nothing written.
bool WriteRun(CBitStream &save);

struct Run {
    std::array<uint8_t, 16> id{};
    bool bOnline = false;  // from its start on
};
bool WriteRun(CBitStream &save, const Run &run);
bool ReadRun(CBitStream &save, Run &run);  // false: a save from before there was such a thing

// The game that has just ended, if it counts for the account that is signed in: kept in the profile until the server has it
void HandIn();
// Why the last one didn't, for the log and the tests; "" when it did
const std::string &WhyNot();

// ---- What waits for the server ----
struct Waiting {
    int account = 0;
    std::string host;  // the server that knows the account
    uint32_t made = 0;  // when, in seconds since 1970
    BoardResult result;
};
inline constexpr size_t kMostWaiting = 48;  // then the oldest one goes
const std::vector<Waiting> &GetWaiting();
// The form in the profile
void Write(const std::vector<Waiting> &waiting, CBitStream &stream);
std::vector<Waiting> Read(CBitStream &stream);

// ---- Reading ----
enum class View { Rank, Bottom, Around, Friends, Player };
struct Query {
    uint32_t board = 0;
    View view = View::Rank;
    int64_t at = 0;  // the first rank, the account, the first line of the friends; 0: 1 or the own account
    int count = 16;

    bool operator==(const Query &) const = default;
};
enum class State { None, Working, Done, NoServer, NotThere };  // NotThere: the server has no leaderboards
void Ask(const Query &query);  // instead of the one before
State GetState();
int64_t GetPlayers();
const std::vector<BoardLine> &GetLines();

// A player's place on a board, asked for in the background and again after a minute; 0xffffffff: not known (yet) or not on
// the board
uint32_t GetRank(int account, uint32_t board);

}  // namespace fswth::leaderboards
