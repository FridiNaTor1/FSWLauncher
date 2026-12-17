#pragma once
// Ad hoc co-op: two nearby handhelds without a server or an internet
// connection. Matching finds and joins a host, a datagram port between the
// two carries the same co-op session as WarriorSpy (handshake, turns, sync
// hash, save-point transfer, trade, voice).
#include "network/lobby.h"
#include "network/socket.h"

#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fsw::adhoc {
using Clock = std::chrono::steady_clock;

// A station: the IPv4 address the system assigns in ad hoc mode.
struct Address {
    uint32_t ip = 0;
    friend auto operator<=>(const Address&, const Address&) = default;
};
std::string Format(Address address);
std::optional<Address> Parse(std::string_view text);

// The handler events of sceNetAdhocMatching, by their system numbers.
enum class Event : int { Hello = 1, Request, Leave, Deny, Cancel, Accept, Established, Timeout, Error, Bye, Data,
                         DataAck, DataTimeout };
struct Notice {
    Event type;
    Address from;
    std::string opt;
};

// The platform's ad hoc stack. The lobby calls it from one network thread;
// only connect()'s link moves to the game thread.
class Radio {
public:
    virtual ~Radio() = default;
    // Joins the ad hoc network and returns this station. Throws
    // std::runtime_error with the text the menus show.
    virtual Address open() = 0;
    virtual void close() = 0;
    // The system nickname, or empty.
    virtual std::string nickname() { return {}; }
    // A matching context for two members: the host (parent) advertises
    // the hello data, a client (child) sees hellos and asks to join.
    virtual void start(bool host, std::string_view hello) = 0;
    virtual void setHello(std::string_view hello) = 0;
    virtual void stop() = 0;
    // A client's join request, or the host's acceptance of a request.
    virtual void select(Address target, std::string_view opt) = 0;
    // Declines a request, withdraws one, or leaves an established member.
    virtual void cancel(Address target, std::string_view opt) = 0;
    // Reliable and in order, to an established member.
    virtual void send(Address target, std::string_view data) = 0;
    virtual std::vector<Notice> poll() = 0;
    // The game's datagram port to one station.
    virtual std::unique_ptr<warriorspy::DatagramPath> connect(Address peer) = 0;
};

// The hello a host advertises and a client's join request.
struct Hello {
    std::string nick, map;
    int players = 1;
    std::string encode() const;
    static std::optional<Hello> decode(std::string_view data);
};

// The co-op menus' service over a Radio: hosts by nickname, join requests,
// ready flags and chat in the room, then the datagram link.
class Lobby final : public coop::Lobby {
public:
    explicit Lobby(std::unique_ptr<Radio> radio);
    ~Lobby() override;
    void login(const std::string& nick, const std::string& password, bool appearOnline = true) override;
    void logout() override;
    std::vector<coop::Game> list() override;
    void hostGame(const std::string& map, const std::string& password = {}) override;
    void join(const coop::Game& game, const std::string& password = {}) override;
    void kick(const std::string& player) override;
    bool inRoom() const override { return room; }
    void setReady(bool value) override;
    bool ready(const std::string& nick) const override;
    bool allReady() const override;
    std::unique_ptr<warriorspy::Socket> negotiate() override;
    void leave() override;
    std::string chatChannel() const override { return room ? "#adhoc" : std::string(); }
    void say(const std::string& message) override;
    std::vector<coop::Message> poll() override;
    const std::vector<std::string>& players() const override { return roster; }
    const std::string& nickname() const override { return nick; }
    bool hosting() const { return mode == Mode::Host; }

    // Timings (tests shorten them).
    std::chrono::milliseconds listenFor{1500}, refreshFor{1100}, hostsExpire{2500}, joinTimeout{8000},
                              linkTimeout{10000};
private:
    enum class Mode { Idle, Browse, Host, Guest };
    struct Seen {
        Hello hello;
        Clock::time_point last;
    };
    void handle(const Notice& notice, std::vector<coop::Message>& messages);
    void browse();
    void dropPartner();
    void reset();
    std::unique_ptr<Radio> radio;
    Address self;
    std::string nick;
    bool connected = false, room = false, kicked = false;
    Mode mode = Mode::Idle;
    Clock::time_point browsing;
    std::map<Address, Seen> hosts;
    std::optional<Address> partner, pending;
    std::string partnerNick, pendingNick, map;
    bool localReady = false, partnerReady = false;
    std::vector<std::string> roster;
};

// Mock stations for tests and two desktop instances: the matching protocol
// and datagrams over a medium that delivers frames between stations.
class Medium {
public:
    static constexpr uint32_t broadcast = 0xffffffff;
    virtual ~Medium() = default;
    virtual Address attach() = 0;
    virtual void detach(Address station) = 0;
    virtual void send(Address from, Address to, std::string_view frame) = 0;
    // One frame for this station, waiting up to ms.
    virtual bool receive(Address station, Address& from, std::string& frame, int ms) = 0;
};
// All stations in this process.
std::shared_ptr<Medium> InProcessMedium();
// Up to eight processes on this machine, UDP on 127.0.0.1 (desktop only).
std::shared_ptr<Medium> LoopbackMedium(uint16_t firstPort = 47110);
std::unique_ptr<Radio> MockRadio(std::shared_ptr<Medium> medium, std::string nickname = {});

// The platform's radio: the Vita's ad hoc mode; on desktop the loopback
// mock when FSW_DEV_ADHOC is set, otherwise none.
std::unique_ptr<Radio> SystemRadio();
bool Available();
}
