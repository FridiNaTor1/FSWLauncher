#pragma once
// The WarriorSpy friends list (native addition; tools/warriorspy/server.py "Friends").
// The PAL build keeps the Xbox friends menus (CUIFriendsManager 0x1d89d8..) but its buddy service never logs in
// (CLiveFriends::Init 0x21e8b8 / MyConnect 0x21e840 return 0). The port feeds those menus from the WarriorSpy
// server: an entry is an Xbox friend (_XONLINE_FRIEND: XUID -> the account id, gamertag -> the account name, the
// XONLINE_FRIENDSTATE flags) plus where the friend is (activity, the signed mission CRC it reported).
#include <cstdint>
#include <string>
#include <vector>

namespace fsw::friends {
// XONLINE_FRIENDSTATE_FLAG_* as CUIFriendsManager tests them.
enum Flag : uint32_t {
    Online = 0x1,
    Playing = 0x2,
    Voice = 0x8,
    Joinable = 0x10,
    SentInvite = 0x4000000,
    ReceivedInvite = 0x8000000,
    InviteAccepted = 0x10000000,
    InviteRejected = 0x20000000,
    SentRequest = 0x40000000,
    ReceivedRequest = 0x80000000,
};
enum class Activity { Menus = 0, Lobby = 1, Room = 2, Mission = 3 };
struct Entry {
    int id = 0;
    std::string name;
    uint32_t flags = 0;
    Activity activity = Activity::Menus;
    int32_t mission = 0;  // the signed mission CRC (0: none)
    bool operator==(const Entry&) const = default;
};
// A command's result (server FRIEND_* codes).
enum class Status { Ok = 0, Invalid = 1, Denied = 2, Full = 3, Limited = 4 };
struct Reply {
    std::string op;  // ADD, ACCEPT, REJECT, BLOCK, REMOVE, INVITE, UNINVITE, ANSWER, FRIENDS
    Status status = Status::Ok;
    int id = 0;
};
// An accepted game invite: join `host`'s room with the one-time `token` as its password.
struct Ticket {
    int id = 0;
    std::string host, token;
};

// The Peer command lines; empty when an argument is not acceptable.
std::string ListCommand();
std::string AddCommand(const std::string& name);
// op: ACCEPT, REJECT, BLOCK, REMOVE, INVITE, UNINVITE
std::string IdCommand(const char* op, int id);
std::string AnswerCommand(int id, bool accept);
std::string PresenceCommand(bool mission, int32_t crc, bool voice, bool visible);

// Parses one server line's numeric reply into the matching output; false when it is not a friends reply.
// 820 adds to `partial`; 821 moves `partial` into `list` (and sets `complete`).
struct Parser {
    std::vector<Entry> partial, list;
    std::vector<Reply> replies;
    std::vector<Ticket> tickets;
    bool complete = false;
    unsigned lists = 0;  // how many lists arrived
    bool parse(const std::string& command, const std::vector<std::string>& args);
};
}
