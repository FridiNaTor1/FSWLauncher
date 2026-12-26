#pragma once
#include "network/friends.h"
#include "network/socket.h"

#include <chrono>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace fsw::coop {
// The port text key the sign-in throws when WarriorSpy no longer accepts this build (AccountStatus::UpdateRequired);
// the online menus show it translated in a message box.
inline constexpr const char* updateRequiredKey = "menu.port.online.UpdateRequired";
// A game as the join list shows it: WarriorSpy's master server listing or
// an ad hoc host's hello.
struct Game {
    std::string name, address, map;
    uint16_t port = 0;
    // The host's LAN endpoint (localip0 / localport) as the master lists it.
    std::string privateAddress;
    uint16_t privatePort = 0;
    bool hasPrivate = false;
    int players = 0, capacity = 0;
    bool passwordRequired = false;
    int pingMs = 0; // 0 until measured (WarriorSpy: same public IP; LAN: the search round trip)
    int hostPing = 0; // the way between the host and the WarriorSpy server in ms, 0: not known (network/way.h)
};
struct Message { std::string from, room, text; };

// The server refused a sign-in; what() is the message for the menus.
struct SignInRefused : std::runtime_error {
    enum class Why { Denied, UpdateRequired, InUse, Other };
    SignInRefused(Why why, const std::string& message) : std::runtime_error(message), why(why) {}
    Why why;
};
// The connection ended because this device signed in to the same account again (another copy of the game).
struct SignedInElsewhere : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// The matchmaking service behind the co-op menus: sign in, host or join a
// two-player room, ready flags and chat, then the negotiated game path.
// All calls come from one network thread (ui/online_session.h).
class Lobby {
public:
    virtual ~Lobby() = default;
    virtual int createAccount(const std::string&, const std::string&) {
        throw std::runtime_error("Accounts are not available");
    }
    // Empty name AND password select the PAL temporary guest identity.
    virtual void login(const std::string& nick, const std::string& password, bool appearOnline = true) = 0;
    // With a device key (network/account_store.h) instead of the name and the password.
    virtual void loginWithKey(const std::string&, bool = true) { throw std::runtime_error("Accounts are not available"); }
    // The public chat room of the service, joined and left while signed in (login's appearOnline joins it, too).
    virtual void setPublicChat(bool) {}
    // The account's number (0: none) and whether it can sign in again without the password.
    virtual int accountId() const { return 0; }
    virtual bool keepsSignedIn() const { return false; }
    virtual void logout() = 0;
    virtual std::vector<Game> list() = 0;
    // map = signed mission CRC,headset (0/1),difficulty,private (0/1),description
    virtual void hostGame(const std::string& map, const std::string& password = {}) = 0;
    virtual void join(const Game& game, const std::string& password = {}) = 0;
    virtual void kick(const std::string& player) = 0;
    virtual bool inRoom() const = 0;
    virtual void setReady(bool value) = 0;
    virtual bool inVR(const std::string&) const { return false; }
    virtual bool ready(const std::string& nick) const = 0;
    virtual bool allReady() const = 0;
    // Called concurrently on both players once both are ready.
    virtual std::unique_ptr<warriorspy::Socket> negotiate() = 0;
    virtual void leave() = 0;
    // Empty: no public chat outside a room.
    virtual std::string chatChannel() const = 0;
    virtual void say(const std::string& message) = 0;
    virtual std::vector<Message> poll() = 0;
    // The signed-in name as the other side sees it (empty when offline).
    virtual const std::string& nickname() const = 0;
    virtual const std::vector<std::string>& players() const = 0;
    // The measured round trip to the room's other player in ms, 0 while unmeasured (WarriorSpy rates a game
    // from its listing instead, network/way.h).
    virtual int partnerPingMs() const { return 0; }
    // The worker's idle wait between polls; a service with its own socket returns as soon as a packet arrives.
    virtual void wait(std::chrono::milliseconds limit) { std::this_thread::sleep_for(limit); }
    // The WarriorSpy friends list (network/friends.h). LAN and ad hoc have none.
    virtual bool hasFriends() const { return false; }
    virtual void friendCommand(const std::string&) { throw std::runtime_error("Friends are not available"); }
    virtual const std::vector<friends::Entry>* friendsList() const { return nullptr; }
    virtual unsigned friendsLists() const { return 0; }  // how many lists arrived
    virtual std::vector<friends::Reply> takeFriendReplies() { return {}; }
    virtual std::vector<friends::Ticket> takeFriendTickets() { return {}; }
    // WarriorSpy's version check at the last sign-in: the newest release when it is newer than this build (still
    // allowed to play), else empty. A build the server no longer accepts fails to sign in with updateRequiredKey.
    virtual std::string newerVersion() const { return {}; }
};
}
