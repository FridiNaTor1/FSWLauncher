#pragma once
#include "network/friends.h"
#include "network/lobby.h"
#include "network/warriorspy.h"
#include <functional>
#include <memory>
#include <vector>

namespace fsw::warriorspy {
class Socket;
using Game = coop::Game;
using Message = coop::Message;

// One Peer per local player. Blocking SDK operations run on the caller's network thread.
// poll() services incoming room messages and host reporting between operations.
class Peer {
public:
    explicit Peer(std::string key, std::string address = host, std::string game = std::string(title));
    ~Peer();
    int createAccount(const std::string& nick, const std::string& password);
    // Empty name AND password select the PAL temporary guest identity.
    // Appearing offline skips public chat. Hosting still advertises the room.
    void login(const std::string& nick, const std::string& password, bool appearOnline = true);
    // The account of a device key (network/account_store.h).
    void loginWithKey(const std::string& key, bool appearOnline = true);
    // Joins or leaves the title's public chat room.
    void setPublicChat(bool on);
    // This sign-in can be repeated without the password.
    bool keepsSignedIn() const;
    void logout();
    std::vector<Game> list();
    // map = signed mission CRC,headset (0/1),difficulty,private (0/1),description
    // The fourth map field is set from the room password before reporting.
    void hostGame(const std::string& map, const std::string& password = {});
    void join(const Game& game, const std::string& password = {});
    void kick(const std::string& player);
    bool inRoom() const;
    void setReady(bool value);
    bool inVR(const std::string& nick) const;
    bool ready(const std::string& nick) const;
    bool allReady() const;
    // Called concurrently on both peers after join. The returned connected
    // datagram socket is owned by the caller (network/socket.h).
    std::unique_ptr<Socket> negotiate();
    // Rooms for more than two players, whose game starts at the join: everybody negotiates with the host alone, and
    // the host with each of them as they come. The places of a room (before hostGame; the title's section of the
    // server's configuration must allow as many).
    void setCapacity(int players);
    // The host's listing changes: `map` as in hostGame, with the private flag as it is to be.
    void updateGame(const std::string& map);
    // The host: the players who asked for a path since the last call.
    std::vector<std::string> takeJoiners();
    // The way to one of them, or (without a name) a guest's to the host. The result does the work wherever it is
    // called, which can take a minute: on a thread of its own, without this Peer.
    using Negotiation = std::function<std::unique_ptr<Socket>()>;
    Negotiation beginNegotiation(const std::string& joiner = {});
    void leave();
    std::string chatChannel() const;
    void say(const std::string& message);
    std::vector<Message> poll();
    // Until the server has a question for the host of a room, or `limit`; poll() answers it.
    void wait(std::chrono::milliseconds limit);
    int profile() const;
    // The signed-in name as the server knows it (the account's current
    // name, which the website can change; empty when offline).
    const std::string& nickname() const;
    const std::vector<std::string>& players() const;
    // The friends list (network/friends.h): signed in with an account, not as a guest.
    bool hasFriends() const;
    // Sends one friends command line (friends::*Command); replies and list updates arrive through poll().
    void friendCommand(const std::string& line);
    // The newest list the server pushed (null before the first one).
    const std::vector<friends::Entry>* friendsList() const;
    unsigned friendsLists() const;  // how many lists arrived
    std::vector<friends::Reply> takeFriendReplies();
    std::vector<friends::Ticket> takeFriendTickets();
    // The version check at sign-in (account.h): the newest release when it is newer than this build, else empty.
    const std::string& newerVersion() const;
private:
    void signIn(const std::string& nick, const std::string& password, const std::string& key, bool appearOnline);
    std::function<void()> requestJoin();  // the result: the same once more
    struct State;
    std::unique_ptr<State> state;
};
}
