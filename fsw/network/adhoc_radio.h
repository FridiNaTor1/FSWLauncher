#pragma once
// A handheld's ad hoc network: the stations near by, without a server, an access point or an internet connection.
// Matching finds a host, a datagram port between the stations carries the game. Both games use it: the first one's
// co-op of two with its lobby (network/adhoc.h), Ten Hammers below its sessions (fswth/network/wire.h).
#include "network/socket.h"

#include <chrono>
#include <cstdint>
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

// Datagrams to and from any station. Nothing here waits; what can't be sent is lost.
class Port {
public:
    virtual ~Port() = default;
    virtual void send(Address to, std::string_view bytes) = 0;
    virtual bool receive(std::string& bytes, Address& from) = 0;
};

// The platform's ad hoc stack. One thread at a time calls it; only connect()'s link and the port may go to another one.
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
    // The same port to every station: a game of more than two asks nobody to join by matching, the hellos only say
    // where the hosts are.
    virtual std::unique_ptr<Port> port() = 0;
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
