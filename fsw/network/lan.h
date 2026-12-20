#pragma once
// LAN co-op without a server: the original's system link flow (PC / Xbox CNetManager::HostLANGame,
// JoinLANGame, UpdateGameSearch, the host's broadcast answer; PAL keeps the code with g_SystemLinkEnabled 0).
// A joining player broadcasts a FindGame handshake (type 2, 13 bytes, a random id at 5); each host answers
// with its game (type 3); the player asks the chosen host to join (type 4) and gets Accept (5) or Deny (6);
// Kick (8) and Leave (9) end the room. Then the same co-op session as online (handshake, turns, sync hash,
// save-point transfer, trade, voice) runs over a direct UDP path between the two (notes/WARRIORSPY.md, "LAN").
#include "network/compat.h"
#include "network/lobby.h"

#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fsw::lan {
using Clock = std::chrono::steady_clock;

// The original's sockets: the broadcast socket on UDP 1002 (Ten Hammers CNetManager::Init, PAL's second
// CNetSocket 0x3ea), game traffic on 1001. Ports below 1024 need privileges on Linux / Android, so the port
// keeps the original's number above them: 11002.
constexpr uint16_t discoveryPort = 11002;
// Packet version = the co-op protocol version (network/compat.h): both players need the same port build. A host
// answers every search with its room (echoing the searcher's version, so an older build lists it too and sees the
// room's other version); a search asks for every version up to this one, so this build lists older hosts as well.
// The join list refuses another version by the room's ",pv=" (ui::JoinRestriction); RequestJoin is still denied.
constexpr uint32_t version = coop::protocolVersion;

// The packets (byte 0 the original's CNetHandshake type, 1..4 "FSWL", then the fields), for the tests.
enum Type : uint8_t { FindGame = 2, GameFound = 3, RequestJoin = 4, AcceptJoin = 5, DenyJoin = 6, Kick = 8,
                      Leave = 9,
                      // port additions for the WarriorSpy-style room: ready flag + keep-alive, chat, game port
                      Room = 0x40, Chat = 0x41, ChatAck = 0x42, GamePort = 0x43,
                      // the room's round trip: Ping with a sequence number, answered at once by Pong
                      Ping = 0x44, Pong = 0x45 };
struct Packet {
    Packet() = default;
    Packet(Type t, uint32_t i, uint32_t v = 0, uint8_t n = 0) : type(t), id(i), value(v), players(n) {}
    Type type{};
    uint32_t id = 0;        // FindGame / GameFound: the search id; otherwise the room token
    uint32_t value = 0;     // version, ready flag, chat sequence, deny reason, game port, ping sequence
    uint8_t players = 0;
    std::string nick, map, text;
    std::string encode() const;
    static std::optional<Packet> decode(std::string_view data);
};

// The platform's broadcast addresses (every IPv4 interface's, then 255.255.255.255), host order.
std::vector<uint32_t> BroadcastAddresses();
// An interface's subnet broadcast (address | ~netmask), 0 for none (loopback, a /31 or /32, no address).
uint32_t SubnetBroadcast(uint32_t address, uint32_t netmask);
// A round trip in whole milliseconds as the join list rates it: at least 1 (0 means "not measured").
int RoundTripMs(Clock::duration elapsed);

// The co-op menus' service on the LAN: hosts found by broadcast, one guest per host, ready flags and chat in
// the room, then the direct game path.
class Lobby final : public coop::Lobby {
public:
    explicit Lobby(uint16_t port = discoveryPort);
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
    std::string chatChannel() const override { return room ? "#lan" : std::string(); }
    void say(const std::string& message) override;
    std::vector<coop::Message> poll() override;
    const std::vector<std::string>& players() const override { return roster; }
    const std::string& nickname() const override { return nick; }
    // The median of the room's last round trips (Ping / Pong on the keep-alive), 0 before the first.
    int partnerPingMs() const override;
    void wait(std::chrono::milliseconds limit) override;
    bool hosting() const { return mode == Mode::Host; }

    // Timings (tests shorten them). The original waits 8 s for the host's answer (CNetTimeout in
    // UpdateGameSearch, CLIENT_WAITING_TO_BE_ACCEPTED_INTO_GAME on PC).
    std::chrono::milliseconds listenFor{1200}, keepAlive{300}, partnerTimeout{3000}, joinTimeout{8000},
                              linkTimeout{10000};
    // Extra unicast search targets (tests: another loopback port); broadcast = false keeps a test off the LAN.
    std::vector<std::pair<uint32_t, uint16_t>> searchAlso;
    bool broadcast = true;

private:
    enum class Mode { Idle, Browse, Host, Guest };
    struct Socket;
    struct Partner {
        uint32_t ip = 0;
        uint16_t port = 0;
        std::string nick;
        bool ready = false;
        Clock::time_point heard;
        uint16_t gamePort = 0;
    };
    void open(bool host);
    void close();
    void holdBroadcast(bool on);
    bool holding = false;
    void send(uint32_t ip, uint16_t port, const Packet& p);
    void sendPartner(const Packet& p);
    void receive(std::vector<coop::Message>& messages);
    void handle(const Packet& p, uint32_t ip, uint16_t port, std::vector<coop::Message>& messages);
    void service(std::vector<coop::Message>& messages);
    void dropPartner();
    void reset();
    uint16_t port;
    std::unique_ptr<Socket> socket;
    std::string nick, map;
    bool connected = false, room = false;
    Mode mode = Mode::Idle;
    uint32_t token = 0;
    // The searches of the current list() by id (a new id each resend), for each answer's round trip.
    std::map<uint32_t, Clock::time_point> searches;
    // The room's pings in flight by sequence, and the last round trips.
    uint32_t pingSeq = 0;
    std::map<uint32_t, Clock::time_point> pings;
    std::vector<int> roundTrips;
    struct Found { coop::Game game; Clock::time_point heard; };
    std::map<std::string, Found> found;  // by the host's instance id
    uint32_t instance = 0;
    std::optional<Partner> partner;
    bool localReady = false;
    std::vector<std::string> roster;
    Clock::time_point nextKeep{};
    // chat: outgoing lines until acknowledged, the last line received
    uint32_t chatSent = 0, chatHeard = 0;
    std::map<uint32_t, std::string> unacked;
};

// The platform's broadcast receive switch, on while the LAN search or a LAN host is open (Android: the Wi-Fi
// MulticastLock, set by the runtime; elsewhere none is needed).
inline void (*holdBroadcasts)(bool on) = nullptr;

// LAN play needs sockets (desktop and Android; the Vita through its sceNet layer).
bool Available();
}
