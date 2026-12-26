#include "network/adhoc.h"

#include <algorithm>
#include <stdexcept>
#include <thread>
#include <utility>

namespace fsw::adhoc {
using namespace std::chrono_literals;

// "FSWA", a version byte, then nick, map and the player count separated by
// zero bytes. The map is the WarriorSpy room field, so the menus check the
// mission and its content version the same way.
namespace {
constexpr std::string_view helloMagic{"FSWA\1", 5};
// Matching data in a room: ready flag, chat line, removal notice.
constexpr char readyData = 'R', chatData = 'T', kickData = 'K';
// The first packets on the game port: both sides send until each has seen
// the other, then the session's own packets follow.
constexpr std::string_view probeMagic{"FSWP", 4};
}

std::string Hello::encode() const {
    std::string out(helloMagic);
    out += nick;
    out += '\0';
    out += map;
    out += '\0';
    out += char('0' + std::clamp(players, 0, 9));
    return out;
}

std::optional<Hello> Hello::decode(std::string_view data) {
    if (!data.starts_with(helloMagic)) return std::nullopt;
    data.remove_prefix(helloMagic.size());
    const auto a = data.find('\0');
    if (a == data.npos) return std::nullopt;
    const auto b = data.find('\0', a + 1);
    if (b == data.npos || b + 2 != data.size()) return std::nullopt;
    const char count = data[b + 1];
    if (a == 0 || a > 32 || count < '0' || count > '9') return std::nullopt;
    Hello h;
    h.nick = std::string(data.substr(0, a));
    h.map = std::string(data.substr(a + 1, b - a - 1));
    h.players = count - '0';
    return h;
}

Lobby::Lobby(std::unique_ptr<Radio> r) : radio(std::move(r)) {
    if (!radio) throw std::runtime_error("menu.port.adhoc.Unavailable");
}

Lobby::~Lobby() {
    try { logout(); } catch (...) {}
}

void Lobby::login(const std::string& name, const std::string&, bool) {
    if (connected) return;
    self = radio->open();
    connected = true;
    nick = name.empty() ? radio->nickname() : name;
    nick.erase(std::remove(nick.begin(), nick.end(), '\0'), nick.end());
    if (nick.size() > 32) nick.resize(32);
    if (nick.empty()) nick = "Player";
    reset();
}

void Lobby::logout() {
    if (!connected) return;
    leave();
    radio->close();
    connected = false;
}

void Lobby::reset() {
    room = kicked = false;
    partner.reset();
    pending.reset();
    partnerNick.clear();
    pendingNick.clear();
    map.clear();
    localReady = partnerReady = false;
    roster.clear();
}

void Lobby::browse() {
    if (mode == Mode::Browse) return;
    if (mode != Mode::Idle) radio->stop();
    radio->start(false, {});
    mode = Mode::Browse;
    browsing = Clock::now();
    hosts.clear();
}

std::vector<coop::Game> Lobby::list() {
    if (!connected) throw std::runtime_error("menu.port.adhoc.Lost");
    if (room) return {};
    browse();
    // Hosts repeat their hello. Listen long enough to hear each one, on a
    // refresh too.
    const auto until = std::max(browsing + listenFor, Clock::now() + refreshFor);
    std::vector<coop::Message> ignored;
    while (Clock::now() < until) {
        for (const auto& n : radio->poll()) handle(n, ignored);
        std::this_thread::sleep_for(20ms);
    }
    for (const auto& n : radio->poll()) handle(n, ignored);
    std::vector<coop::Game> games;
    const auto now = Clock::now();
    for (const auto& [address, seen] : hosts) {
        if (now - seen.last > hostsExpire) continue;
        coop::Game game;
        game.name = seen.hello.nick;
        game.address = Format(address);
        game.map = seen.hello.map;
        game.players = seen.hello.players;
        game.capacity = 2;
        games.push_back(std::move(game));
    }
    return games;
}

void Lobby::hostGame(const std::string& advertised, const std::string&) {
    if (!connected) throw std::runtime_error("menu.port.adhoc.Lost");
    leave();
    reset();
    map = advertised;
    radio->start(true, Hello{nick, map, 1}.encode());
    mode = Mode::Host;
    room = true;
    roster = {nick};
}

void Lobby::join(const coop::Game& game, const std::string&) {
    if (!connected) throw std::runtime_error("menu.port.adhoc.Lost");
    const auto address = Parse(game.address);
    if (!address) throw std::runtime_error("menu.port.adhoc.NoAnswer");
    if (room) leave();
    browse();
    reset();
    pending = *address;
    pendingNick = game.name;
    // The menus tell the players apart by name.
    if (game.name == nick) nick += " 2";
    radio->select(*address, Hello{nick, game.map, 1}.encode());
    const auto deadline = Clock::now() + joinTimeout;
    std::vector<coop::Message> ignored;
    while (!room) {
        if (Clock::now() > deadline) {
            radio->cancel(*address, {});
            pending.reset();
            throw std::runtime_error("menu.port.adhoc.NoAnswer");
        }
        for (const auto& n : radio->poll()) {
            if (n.from == *address && (n.type == Event::Deny || n.type == Event::Cancel || n.type == Event::Leave ||
                                       n.type == Event::Bye || n.type == Event::Timeout || n.type == Event::Error)) {
                pending.reset();
                throw std::runtime_error(n.opt == "full" ? "menu.port.adhoc.Full" : "menu.port.adhoc.Declined");
            }
            handle(n, ignored);
        }
        if (!room) std::this_thread::sleep_for(10ms);
    }
    map = game.map;
}

void Lobby::kick(const std::string& player) {
    if (mode != Mode::Host || !partner || player != partnerNick) throw std::runtime_error("Only the host can remove a player");
    radio->send(*partner, std::string(1, kickData));
    radio->cancel(*partner, "kicked");
    dropPartner();
}

void Lobby::setReady(bool value) {
    if (!room) return;
    localReady = value;
    if (partner) radio->send(*partner, std::string{readyData, value ? '1' : '0'});
}

bool Lobby::ready(const std::string& name) const {
    if (name == nick) return room && localReady;
    return partner && name == partnerNick && partnerReady;
}

bool Lobby::allReady() const { return partner && localReady && partnerReady; }

void Lobby::say(const std::string& message) {
    if (partner) radio->send(*partner, chatData + message);
}

void Lobby::dropPartner() {
    if (partner) roster.erase(std::remove(roster.begin(), roster.end(), partnerNick), roster.end());
    partner.reset();
    partnerNick.clear();
    partnerReady = false;
    if (mode == Mode::Host) radio->setHello(Hello{nick, map, 1}.encode());
}

void Lobby::leave() {
    if (mode == Mode::Guest && partner) radio->cancel(*partner, {});
    if (mode != Mode::Idle) radio->stop();
    mode = Mode::Idle;
    hosts.clear();
    reset();
}

void Lobby::handle(const Notice& n, std::vector<coop::Message>& messages) {
    switch (n.type) {
    case Event::Hello:
        if (mode == Mode::Browse)
            if (auto hello = Hello::decode(n.opt)) hosts[n.from] = {std::move(*hello), Clock::now()};
        break;
    case Event::Request: {
        // One guest. A second request while the first is pending or
        // joined is declined.
        const auto request = Hello::decode(n.opt);
        if (mode != Mode::Host || partner || (pending && *pending != n.from) || !request || request->nick == nick) {
            // (a guest with the host's name renames itself before asking)
            radio->cancel(n.from, "full");
            break;
        }
        pending = n.from;
        pendingNick = request->nick;
        radio->select(n.from, {});
        break;
    }
    case Event::Established:
        if (!pending || *pending != n.from) break;
        partner = n.from;
        partnerNick = pendingNick;
        pending.reset();
        if (mode == Mode::Host) {
            roster = {nick, partnerNick};
            radio->setHello(Hello{nick, map, 2}.encode());
        } else {
            mode = Mode::Guest;
            room = true;
            roster = {partnerNick, nick};
        }
        if (localReady) radio->send(n.from, std::string{readyData, '1'});
        break;
    case Event::Leave: case Event::Bye: case Event::Timeout: case Event::Cancel: case Event::Deny: case Event::Error:
        if (mode == Mode::Browse || n.type == Event::Bye) hosts.erase(n.from);
        if (pending && *pending == n.from) {
            pending.reset();
            pendingNick.clear();
        }
        if (!partner || *partner != n.from) break;
        if (mode == Mode::Guest) {
            // The roster drops to one: the menus report a departed host,
            // or a removal when the host sent its notice first.
            if (kicked || n.opt == "kicked") room = false;
            roster.erase(std::remove(roster.begin(), roster.end(), partnerNick), roster.end());
            partner.reset();
            partnerReady = false;
        } else {
            dropPartner();
        }
        break;
    case Event::Data:
        if (!partner || *partner != n.from || n.opt.empty()) break;
        if (n.opt[0] == readyData && n.opt.size() == 2) partnerReady = n.opt[1] == '1';
        else if (n.opt[0] == chatData) messages.push_back({partnerNick, chatChannel(), n.opt.substr(1)});
        else if (n.opt[0] == kickData && mode == Mode::Guest) kicked = true;
        break;
    default:
        break;
    }
}

std::vector<coop::Message> Lobby::poll() {
    std::vector<coop::Message> messages;
    if (!connected || mode == Mode::Idle) return messages;
    for (const auto& n : radio->poll()) handle(n, messages);
    return messages;
}

std::unique_ptr<warriorspy::Socket> Lobby::negotiate() {
    if (!partner || !allReady()) throw std::runtime_error("menu.port.adhoc.NoResponse");
    auto link = radio->connect(*partner);
    bool seen = false;
    const auto deadline = Clock::now() + linkTimeout;
    auto next = Clock::now();
    while (Clock::now() < deadline) {
        if (Clock::now() >= next) {
            link->write(std::string(probeMagic) + char(seen));
            next = Clock::now() + 100ms;
        }
        if (!link->ready(20)) continue;
        const auto packet = link->read();
        if (packet.size() != probeMagic.size() + 1 || !packet.starts_with(probeMagic)) continue;
        if (packet.back()) {
            // The other side has seen ours. Tell it that we have seen its
            // probes too (more than once: a datagram can be lost) and stop.
            for (int i = 0; i < 3; ++i) link->write(std::string(probeMagic) + char(1));
            return std::make_unique<warriorspy::Socket>(std::move(link));
        }
        seen = true;
    }
    throw std::runtime_error("menu.port.adhoc.NoResponse");
}
}
