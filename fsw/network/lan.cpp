#include "network/lan.h"
#include "network/socket.h"

#include <algorithm>
#include <random>
#include <stdexcept>
#include <thread>
#ifndef _WIN32
#include <fcntl.h>
#include <sys/socket.h>
#endif
#ifdef __vita__
#include <psp2/net/net.h>
#include <psp2/net/netctl.h>
#elif !defined(_WIN32)
#include <ifaddrs.h>
#include <net/if.h>
#endif

namespace fsw::lan {
using namespace std::chrono_literals;

namespace {
constexpr std::string_view magic{"FSWL", 4};
// The original's FindGame is 13 bytes (CNetHandshake::GetSize type 2 on PAL and PC).
constexpr size_t findSize = 13;
constexpr size_t maxText = 300;

void put(std::string& out, uint32_t v) {
    for (int i = 0; i < 4; ++i) out += char(v >> (8 * i));
}
uint32_t word(std::string_view in, size_t at) {
    uint32_t v = 0;
    for (int i = 0; i < 4; ++i) v |= uint32_t(uint8_t(in[at + i])) << (8 * i);
    return v;
}
uint32_t Random() {
    static std::mt19937 engine{std::random_device{}()};
    uint32_t v;
    do v = engine(); while (!v);
    return v;
}
std::string IpText(uint32_t ip) {
    return std::to_string(ip >> 24) + '.' + std::to_string((ip >> 16) & 255) + '.' + std::to_string((ip >> 8) & 255) +
           '.' + std::to_string(ip & 255);
}
}

std::string Packet::encode() const {
    std::string out(1, char(type));
    out += magic;
    put(out, id);
    put(out, value);
    if (type == FindGame) return out;  // 13 bytes, as the original
    out += char(players);
    for (const auto* s : {&nick, &map, &text}) {
        out += s->substr(0, maxText);
        out += '\0';
    }
    return out;
}

std::optional<Packet> Packet::decode(std::string_view data) {
    if (data.size() < findSize || data.substr(1, 4) != magic) return std::nullopt;
    Packet p;
    p.type = Type(uint8_t(data[0]));
    p.id = word(data, 5);
    p.value = word(data, 9);
    switch (p.type) {
    case FindGame:
        return data.size() == findSize ? std::optional(p) : std::nullopt;
    case GameFound: case RequestJoin: case AcceptJoin: case DenyJoin: case Kick: case Leave:
    case Room: case Chat: case ChatAck: case GamePort: case Ping: case Pong:
        break;
    default:
        return std::nullopt;
    }
    if (data.size() < findSize + 1) return std::nullopt;
    p.players = uint8_t(data[findSize]);
    data.remove_prefix(findSize + 1);
    for (auto* s : {&p.nick, &p.map, &p.text}) {
        const auto end = data.find('\0');
        if (end == data.npos || end > maxText) return std::nullopt;
        *s = std::string(data.substr(0, end));
        data.remove_prefix(end + 1);
    }
    if (!data.empty()) return std::nullopt;
    return p;
}

// ---- the control socket: unconnected UDP with broadcast ----

#ifdef _WIN32
using Fd = SOCKET;
constexpr Fd noFd = INVALID_SOCKET;
void CloseFd(Fd fd) { closesocket(fd); }
#else
using Fd = int;
constexpr Fd noFd = -1;
void CloseFd(Fd fd) { ::close(fd); }
#endif

struct Lobby::Socket {
    Fd fd = noFd;
    Socket(uint16_t port, bool host) {
        warriorspy::startNetwork();
        fd = ::socket(AF_INET, SOCK_DGRAM, 0);
        if (fd == noFd) throw std::runtime_error("menu.port.lan.Unavailable");
        int on = 1;
        setsockopt(fd, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&on), sizeof on);
        // Several players on one machine: every host on the port sees the broadcast searches.
        if (host) setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&on), sizeof on);
#ifdef _WIN32
        u_long nb = 1;
        ioctlsocket(fd, FIONBIO, &nb);
#else
        fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
#endif
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(host ? port : 0);
        if (bind(fd, reinterpret_cast<const sockaddr*>(&a), sizeof a) != 0) {
            CloseFd(fd);
            throw std::runtime_error("menu.port.lan.PortBusy");
        }
    }
    ~Socket() { CloseFd(fd); }
    void send(uint32_t ip, uint16_t port, std::string_view bytes) const {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(ip);
        a.sin_port = htons(port);
        sendto(fd, bytes.data(), int(bytes.size()), 0, reinterpret_cast<const sockaddr*>(&a), sizeof a);
    }
    bool receive(std::string& out, uint32_t& ip, uint16_t& port) const {
        char buf[2048];
        sockaddr_in a{};
#ifdef _WIN32
        int size = sizeof a;
#else
        socklen_t size = sizeof a;
#endif
        const auto n = recvfrom(fd, buf, sizeof buf, 0, reinterpret_cast<sockaddr*>(&a), &size);
        if (n <= 0 || a.sin_family != AF_INET) return false;
        out.assign(buf, size_t(n));
        ip = ntohl(a.sin_addr.s_addr);
        port = ntohs(a.sin_port);
        return true;
    }
    // Until a datagram is waiting or the time is up.
    void wait(std::chrono::milliseconds limit) const {
#ifdef _WIN32
        WSAPOLLFD p{fd, POLLRDNORM, 0};
        WSAPoll(&p, 1, int(limit.count()));
#else
        pollfd p{fd, POLLIN, 0};
        ::poll(&p, 1, int(limit.count()));
#endif
    }
};

uint32_t SubnetBroadcast(uint32_t address, uint32_t netmask) {
    if (!address || address >> 24 == 127 || ~netmask <= 1) return 0;
    return address | ~netmask;
}

int RoundTripMs(Clock::duration elapsed) {
    const auto us = std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count();
    return int(std::max<int64_t>(1, (us + 500) / 1000));
}

std::vector<uint32_t> BroadcastAddresses() {
    std::vector<uint32_t> out;
#if !defined(_WIN32) && !defined(__vita__)
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) == 0) {
        for (auto* i = list; i; i = i->ifa_next) {
            if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || !(i->ifa_flags & IFF_UP) ||
                !(i->ifa_flags & IFF_BROADCAST) || !i->ifa_broadaddr)
                continue;
            const auto ip = ntohl(reinterpret_cast<const sockaddr_in*>(i->ifa_broadaddr)->sin_addr.s_addr);
            if (ip && std::find(out.begin(), out.end(), ip) == out.end()) out.push_back(ip);
        }
        freeifaddrs(list);
    }
#elif defined(__vita__)
    // The Vita has one network interface (Wi-Fi): its subnet broadcast from SceNetCtl's address and netmask.
    const auto info = [](int code) -> uint32_t {
        SceNetCtlInfo value{};
        if (sceNetCtlInetGetInfo(code, &value) < 0) return 0;
        SceNetInAddr a{};
        const char* text = code == SCE_NETCTL_INFO_GET_NETMASK ? value.netmask : value.ip_address;
        if (sceNetInetPton(SCE_NET_AF_INET, text, &a) != 1) return 0;
        return sceNetNtohl(a.s_addr);
    };
    try {
        warriorspy::net::start();
        if (const auto ip = SubnetBroadcast(info(SCE_NETCTL_INFO_GET_IP_ADDRESS), info(SCE_NETCTL_INFO_GET_NETMASK)))
            out.push_back(ip);
    } catch (const warriorspy::net::Unavailable&) {
    }
#endif
    out.push_back(INADDR_BROADCAST);
    return out;
}

bool Available() { return true; }

Lobby::Lobby(uint16_t p) : port(p) {}

Lobby::~Lobby() {
    try { logout(); } catch (...) {}
}

void Lobby::login(const std::string& name, const std::string&, bool) {
    if (connected) return;
    nick = name;
    nick.erase(std::remove(nick.begin(), nick.end(), '\0'), nick.end());
    if (nick.size() > 32) nick.resize(32);
    if (nick.empty()) nick = "Player";
    connected = true;
    reset();
}

void Lobby::logout() {
    if (!connected) return;
    leave();
    connected = false;
}

void Lobby::reset() {
    room = false;
    partner.reset();
    localReady = false;
    roster.clear();
    map.clear();
    unacked.clear();
    chatSent = chatHeard = 0;
    token = 0;
    pings.clear();
    roundTrips.clear();
}

int Lobby::partnerPingMs() const {
    if (!partner || roundTrips.empty()) return 0;
    auto sorted = roundTrips;
    std::nth_element(sorted.begin(), sorted.begin() + sorted.size() / 2, sorted.end());
    return sorted[sorted.size() / 2];
}

// The menus' worker sleeps here between polls: in a room, a packet wakes it at once, so the partner's pings and
// the searches' answers are not held back by the poll interval.
void Lobby::wait(std::chrono::milliseconds limit) {
    if (socket && (mode == Mode::Host || mode == Mode::Guest)) socket->wait(limit);
    else std::this_thread::sleep_for(limit);
}

void Lobby::open(bool host) {
    socket.reset();
    socket = std::make_unique<Socket>(port, host);
    holdBroadcast(true);
}

void Lobby::close() {
    socket.reset();
    holdBroadcast(false);
}

void Lobby::holdBroadcast(bool on) {
    if (on == holding) return;
    holding = on;
    if (holdBroadcasts) holdBroadcasts(on);
}

void Lobby::send(uint32_t ip, uint16_t to, const Packet& p) {
    if (socket) socket->send(ip, to, p.encode());
}

void Lobby::sendPartner(const Packet& p) {
    if (partner) send(partner->ip, partner->port, p);
}

// CNetManager::UpdateGameSearch (PC 0x100351c0): the client's FindGame goes to the broadcast address; every
// host answers with its game, tagged with the search id. Ten Hammers collects the answers in a list
// (CNetGameSearch::AddLAN 0x665720) instead of joining the first: the menus show them as the online browser.
std::vector<coop::Game> Lobby::list() {
    if (!connected) throw std::runtime_error("menu.port.lan.Lost");
    if (room) return {};
    if (mode != Mode::Browse || !socket) {
        open(false);
        mode = Mode::Browse;
    }
    found.clear();
    searches.clear();
    const auto targets = broadcast ? BroadcastAddresses() : std::vector<uint32_t>{};
    const auto until = Clock::now() + listenFor;
    auto next = Clock::now();
    std::vector<coop::Message> ignored;
    while (Clock::now() < until) {
        if (Clock::now() >= next) {
            // Each resend is a new search id, so an answer's round trip is measured against the send it answers.
            uint32_t id;
            do id = Random(); while (searches.count(id));
            searches[id] = Clock::now();
            // (versions 1 and 2 answer only a search of their own version)
            for (uint32_t v = 1; v <= version; ++v) {
                const Packet find{FindGame, id, v};
                for (auto ip : targets) send(ip, port, find);
                send(INADDR_LOOPBACK, port, find);  // a host on this machine
                for (auto [ip, p] : searchAlso) send(ip, p, find);
            }
            next = Clock::now() + 300ms;
        }
        receive(ignored);
        const auto left = std::min(next, until) - Clock::now();
        if (left > 0ms) socket->wait(std::chrono::ceil<std::chrono::milliseconds>(left));
    }
    searches.clear();
    std::vector<coop::Game> games;
    for (auto& [key, f] : found) games.push_back(f.game);
    return games;
}

// CNetManager::HostLANGame (PAL 0x229aa0, PC 0x10034b90): the host's sockets open and it waits in the lobby
// (state 3), answering searches.
void Lobby::hostGame(const std::string& advertised, const std::string&) {
    if (!connected) throw std::runtime_error("menu.port.lan.Lost");
    leave();
    reset();
    open(true);
    map = advertised;
    mode = Mode::Host;
    room = true;
    roster = {nick};
    token = 0;
    instance = Random();
}

// The joining side of UpdateGameSearch / UpdateRequestJoin (PAL 0x22aef8): RequestJoin to the host, then
// Accept (the host's player and game) or Deny, 8 s at most.
void Lobby::join(const coop::Game& chosen, const std::string&) {
    if (!connected) throw std::runtime_error("menu.port.lan.Lost");
    if (room) leave();
    if (mode != Mode::Browse || !socket) open(false);
    mode = Mode::Browse;
    reset();
    const auto ip = warriorspy::ipv4Address(chosen.address, chosen.port);
    const uint32_t hostIp = ntohl(ip.sin_addr.s_addr);
    // The menus tell the players apart by name.
    if (chosen.name == nick) nick += " 2";
    token = Random();
    Packet request{RequestJoin, token, version};
    request.nick = nick;
    const auto deadline = Clock::now() + joinTimeout;
    auto next = Clock::now();
    while (!room) {
        if (Clock::now() > deadline) {
            token = 0;
            throw std::runtime_error("menu.port.lan.NoAnswer");
        }
        if (Clock::now() >= next) {
            send(hostIp, chosen.port, request);
            next = Clock::now() + 250ms;
        }
        std::string data;
        uint32_t from = 0;
        uint16_t fromPort = 0;
        while (socket->receive(data, from, fromPort)) {
            auto p = Packet::decode(data);
            if (!p || p->id != token || from != hostIp || fromPort != chosen.port) continue;
            if (p->type == DenyJoin) {
                token = 0;
                throw std::runtime_error(p->value == 2 ? "menu.port.lan.Version" : "menu.port.lan.Full");
            }
            if (p->type != AcceptJoin) continue;
            partner = Partner{hostIp, chosen.port, p->nick, false, Clock::now()};
            map = p->map;
            mode = Mode::Guest;
            room = true;
            roster = {partner->nick, nick};
        }
        if (!room) std::this_thread::sleep_for(10ms);
    }
}

void Lobby::kick(const std::string& player) {
    if (mode != Mode::Host || !partner || player != partner->nick)
        throw std::runtime_error("Only the host can remove a player");
    for (int i = 0; i < 3; ++i) sendPartner({Kick, token, 0});
    dropPartner();
}

void Lobby::setReady(bool value) {
    if (!room) return;
    localReady = value;
    sendPartner({Room, token, value});
}

bool Lobby::ready(const std::string& name) const {
    if (name == nick) return room && localReady;
    return partner && name == partner->nick && partner->ready;
}

bool Lobby::allReady() const { return room && partner && localReady && partner->ready; }

void Lobby::say(const std::string& message) {
    if (!partner) return;
    unacked[++chatSent] = message.substr(0, maxText);
    Packet p{Chat, token, chatSent};
    p.text = unacked[chatSent];
    sendPartner(p);
}

void Lobby::dropPartner() {
    if (partner) roster.erase(std::remove(roster.begin(), roster.end(), partner->nick), roster.end());
    partner.reset();
    pings.clear();
    roundTrips.clear();
    unacked.clear();
    chatSent = chatHeard = 0;
    if (mode == Mode::Host) token = 0;
}

void Lobby::leave() {
    if (partner) for (int i = 0; i < 3; ++i) sendPartner({Leave, token, 0});
    close();
    mode = Mode::Idle;
    found.clear();
    reset();
}

void Lobby::receive(std::vector<coop::Message>& messages) {
    if (!socket) return;
    std::string data;
    uint32_t ip = 0;
    uint16_t from = 0;
    for (int n = 0; n < 256 && socket->receive(data, ip, from); ++n)
        if (auto p = Packet::decode(data)) handle(*p, ip, from, messages);
}

void Lobby::handle(const Packet& p, uint32_t ip, uint16_t from, std::vector<coop::Message>& messages) {
    const bool fromPartner = partner && partner->ip == ip && partner->port == from && p.id == token;
    switch (p.type) {
    case FindGame:
        // The host's answer (PC 0x10035120): its game, tagged with the searcher's id.
        if (mode == Mode::Host) {
            Packet answer{GameFound, p.id, p.value, uint8_t(partner ? 2 : 1)};
            answer.nick = nick;
            answer.map = map;
            answer.text = std::to_string(instance);
            send(ip, from, answer);
        }
        break;
    case GameFound:
        if (const auto sent = searches.find(p.id); mode == Mode::Browse && sent != searches.end()) {
            // The join list's Connection column: the best round trip of this search's answers.
            const int ms = RoundTripMs(Clock::now() - sent->second);
            if (auto f = found.find(p.text); f != found.end()) {
                f->second.game.pingMs = std::min(f->second.game.pingMs, ms);
                break;
            }
            coop::Game g;
            g.name = p.nick;
            g.address = IpText(ip);
            g.port = from;
            g.map = p.map;
            g.players = p.players;
            g.capacity = 2;
            g.pingMs = ms;
            // One host answers on every interface the search reached (loopback, the LAN): list it once.
            found.try_emplace(p.text, Found{std::move(g), Clock::now()});
        }
        break;
    case RequestJoin: {
        // UpdateStartNewGame (PAL 0x22ac48): Accept while fewer than two players, else Deny.
        if (mode != Mode::Host) break;
        if (p.value != version) {
            send(ip, from, {DenyJoin, p.id, 2});
            break;
        }
        const bool again = partner && partner->ip == ip && partner->port == from && token == p.id;
        if (partner && !again) {
            send(ip, from, {DenyJoin, p.id, 1});
            break;
        }
        if (!again) {
            token = p.id;
            partner = Partner{ip, from, p.nick == nick ? p.nick + " 2" : p.nick, false, Clock::now()};
            roster = {nick, partner->nick};
        }
        Packet accept{AcceptJoin, token, version, 2};
        accept.nick = nick;
        accept.map = map;
        send(ip, from, accept);
        if (localReady) sendPartner({Room, token, 1});
        break;
    }
    case Room:
        if (!fromPartner) break;
        partner->ready = p.value != 0;
        partner->heard = Clock::now();
        break;
    case Chat:
        if (!fromPartner) break;
        partner->heard = Clock::now();
        sendPartner({ChatAck, token, p.value});
        if (p.value > chatHeard) {
            chatHeard = p.value;
            messages.push_back({partner->nick, chatChannel(), p.text});
        }
        break;
    case ChatAck:
        if (fromPartner) unacked.erase(p.value);
        break;
    case GamePort:
        if (!fromPartner) break;
        partner->heard = Clock::now();
        partner->gamePort = uint16_t(p.value);
        break;
    case Ping:
        if (!fromPartner) break;
        partner->heard = Clock::now();
        sendPartner({Pong, token, p.value});
        break;
    case Pong:
        if (!fromPartner) break;
        partner->heard = Clock::now();
        if (const auto sent = pings.find(p.value); sent != pings.end()) {
            roundTrips.push_back(RoundTripMs(Clock::now() - sent->second));
            if (roundTrips.size() > 8) roundTrips.erase(roundTrips.begin());
            pings.erase(sent);
        }
        break;
    case Kick:
        if (fromPartner && mode == Mode::Guest) {
            // The menus report a removal: the room closes before the roster drops.
            room = false;
            dropPartner();
        }
        break;
    case Leave:
        if (!fromPartner) break;
        dropPartner();
        break;
    default:
        break;
    }
}

void Lobby::service(std::vector<coop::Message>& messages) {
    receive(messages);
    const auto now = Clock::now();
    if (partner && now - partner->heard > partnerTimeout) dropPartner();
    if (partner && now >= nextKeep) {
        sendPartner({Room, token, localReady});
        // The lobby's Connection line: a ping on every keep-alive; unanswered ones expire with the partner.
        std::erase_if(pings, [&](const auto& ping) { return now - ping.second > partnerTimeout; });
        pings[++pingSeq] = now;
        sendPartner({Ping, token, pingSeq});
        for (const auto& [seq, line] : unacked) {
            Packet p{Chat, token, seq};
            p.text = line;
            sendPartner(p);
        }
        nextKeep = now + keepAlive;
    }
}

std::vector<coop::Message> Lobby::poll() {
    std::vector<coop::Message> messages;
    if (!connected || mode == Mode::Idle || mode == Mode::Browse) return messages;
    service(messages);
    return messages;
}

// The game path: each side opens a UDP socket, tells the other its port over the room, then both send probes
// until each has seen the other's (the session's own packets follow).
std::unique_ptr<warriorspy::Socket> Lobby::negotiate() {
    if (!allReady()) throw std::runtime_error("menu.port.lan.NoResponse");
    constexpr std::string_view probe{"FSWP", 4};
    auto game = std::make_unique<warriorspy::Socket>(SOCK_DGRAM);
    const uint16_t local = ntohs(game->local().sin_port);
    const auto deadline = Clock::now() + linkTimeout;
    auto next = Clock::now();
    bool connectedGame = false, seen = false;
    std::vector<coop::Message> ignored;
    while (Clock::now() < deadline) {
        service(ignored);
        if (!partner) break;
        if (!connectedGame && partner->gamePort) {
            game->connectPeer(IpText(partner->ip), partner->gamePort);
            connectedGame = true;
        }
        if (Clock::now() >= next) {
            sendPartner({GamePort, token, local});
            if (connectedGame) game->write(std::string(probe) + char(seen));
            next = Clock::now() + 100ms;
        }
        if (!connectedGame || !game->poll(10)) {
            std::this_thread::sleep_for(5ms);
            continue;
        }
        const auto packet = game->read(true);
        if (packet.size() != probe.size() + 1 || !packet.starts_with(probe)) continue;
        if (packet.back()) {
            for (int i = 0; i < 3; ++i) game->write(std::string(probe) + char(1));
            return game;
        }
        seen = true;
    }
    throw std::runtime_error("menu.port.lan.NoResponse");
}
}
