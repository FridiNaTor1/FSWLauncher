#pragma once
// The gameplay path after NAT negotiation: direct UDP to the partner, or the
// WarriorSpy server's relay when punching fails (symmetric or carrier-grade
// NAT). The relay sees only sealed payloads: the two players agree on keys
// with X25519 through the server and seal every datagram with
// ChaCha20-Poly1305. The server authenticates its own session with a
// per-side HMAC key and enforces bandwidth caps (tools/warriorspy/server.py).
#include "network/socket.h"
#include "network/nat.h"
#include <array>
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>

namespace fsw::warriorspy {
class PortMapping;

// Server packets after the NAT negotiation header (magic, version 2, type).
enum RelayType : uint8_t {
    RelayRequest = 0x40,  // client: cookie, side, 0, X25519 key, game
    RelayReady = 0x41,    // server: cookie, side, token, side key, partner's X25519 key
    RelayOffer = 0x42,    // server: cookie, side (the partner asked for the relay)
    MappedPort = 0x43,    // client: cookie, side, external port (UPnP), game
    RelayData = 0x44,     // token, side, counter, sealed payload, tag, server MAC
};
inline constexpr size_t relayHeader = 25, relayTag = 16, relayMac = 16, relayLimit = maxDatagram;

struct RelayState;
struct RelayStateDeleter { void operator()(RelayState*) const; };

struct Link {
    enum class Route { Direct, Relay };
    Route route = Route::Direct;
    bool upnp = false;
    sockaddr_in peer{}, server{};
    std::string game, cookie;
    bool hosting = false;
    std::unique_ptr<RelayState, RelayStateDeleter> relay;
    std::unique_ptr<PortMapping> mapping;
    std::deque<std::string> inbox, outbox;
    Clock::time_point lastSend{}, lastRequest{}, requestDeadline{};
    bool requesting = false;
    // Relayed bytes in each direction including the relay framing.
    uint64_t relayedOut = 0, relayedIn = 0;
    Link();
    ~Link();
    Link(const Link&) = delete;
    Link& operator=(const Link&) = delete;
};

std::string header(char type, std::string_view cookie);
// Start (or repeat) the relay request from the gameplay socket.
void requestRelay(const Socket& socket, Link& link, Clock::time_point now);
// A server packet for this negotiation: an offer starts the request, a
// ready reply installs the keys. Returns true when it was consumed.
bool serverPacket(const Socket& socket, Link& link, std::string_view packet, Clock::time_point now);
bool relayActive(const Link& link);
// Seal / open one relay datagram (exposed for tests).
std::string relaySeal(Link& link, std::string_view payload);
std::optional<std::string> relayOpen(Link& link, std::string_view frame);
// Two links joined to each other without a server (tests).
void pairForTest(Link& a, Link& b);
}
