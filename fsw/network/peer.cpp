#include "network/peer.h"
#include "network/account.h"
#include "network/socket.h"
#include "network/browser.h"
#include "network/nat.h"
#include <openssl/evp.h>
#include <charconv>
#include <set>
#include <sstream>
#include <vector>
#include <utility>

namespace fsw::warriorspy {
namespace {
void require(bool ok, const char* why = "Invalid WarriorSpy reply") {
    if (!ok) throw std::runtime_error(why);
}
int number(std::string_view s) {
    int value = 0;
    auto end = s.data() + s.size();
    auto [p, ec] = std::from_chars(s.data(), end, value);
    require(ec == std::errc{} && p == end);
    return value;
}
void credentials(const std::string& nick, const std::string& password) {
    require(!nick.empty() && nick.size() <= 30 &&
        nick.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789[]`_^{|}-") == nick.npos,
        "Invalid WarriorSpy nickname");
    require(!password.empty() && password.size() <= 30 && password.find_first_of("\\\r\n\0",0,4) == password.npos,
        "Invalid WarriorSpy password");
}
void roomPassword(const std::string& password) {
    require(password.size() <= 30 && std::all_of(password.begin(), password.end(),
            [](unsigned char c) { return c > 32 && c < 127; }), "Invalid room password");
}
std::string digest(const std::string& password) {
    unsigned char md[EVP_MAX_MD_SIZE];
    unsigned int len;
    require(EVP_Digest(password.data(), password.size(), md, &len, EVP_md5(), nullptr) == 1,
            "Legacy Peer login digest unavailable");
    std::string result;
    constexpr char hex[] = "0123456789abcdef";
    for (unsigned i = 0; i < len; ++i) {
        result += hex[md[i] >> 4];
        result += hex[md[i] & 15];
    }
    return result;
}

// ciRplSecureKeyHandler 0x333f48, gs_prepare_key 0x32f738, gs_crypt 0x32f7c8.
struct Stream {
    uint8_t box[256]{}, x = 0, y = 0;
    bool active = false;
    void init(std::string challenge, const std::string& key) {
        require(!challenge.empty() && !key.empty());
        for (size_t i = 0; i < challenge.size(); ++i) challenge[i] ^= key[i % key.size()];
        for (int i = 0; i < 256; ++i) box[i] = 255 - i;
        uint8_t j = 0;
        for (int i = 0; i < 256; ++i) {
            j += box[i] + challenge[i % challenge.size()];
            std::swap(box[i], box[j]);
        }
        x = y = 0;
        active = true;
    }
    std::string apply(std::string data) {
        if (active) for (char& c : data) {
            y += box[++x];
            std::swap(box[x], box[y]);
            c ^= box[uint8_t(box[x] + box[y])];
        }
        return data;
    }
};
std::string mangle(uint32_t ip, bool staging) {
    std::string_view alphabet = staging ? "qJ1h4N9cP3lzD0Ka" : "aFl4uOD9sfWq1vGp";
    ip ^= 0xc3801dc7;
    std::string out;
    for (int i = 28; i >= 0; i -= 4) out += alphabet[(ip >> i) & 15];
    return out;
}
std::string readUntil(Socket& socket, std::string& buffer, std::string_view delim,
                      Clock::time_point deadline, Stream& stream) {
    for (;;) {
        auto at = buffer.find(delim);
        if (at != buffer.npos) {
            std::string line = buffer.substr(0, at);
            buffer.erase(0, at + delim.size());
            return line;
        }
        require(buffer.size() <= 8192);
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
        require(ms > 0 && socket.ready(int(ms)), "WarriorSpy timed out");
        buffer += stream.apply(socket.read());
    }
}
struct Line {
    std::string from, command;
    std::vector<std::string> args;
    explicit Line(const std::string& text) {
        std::istringstream input(text);
        input >> command;
        if (command.starts_with(':')) {
            from = command.substr(1, command.find('!') - 1);
            input >> command;
        }
        for (std::string part; input >> part;) {
            if (part.starts_with(':')) {
                std::string rest;
                std::getline(input, rest);
                args.push_back(part.substr(1) + rest);
                break;
            }
            args.push_back(part);
        }
    }
};
}

struct Peer::State {
    std::string key, address, game, nick, publicChannel, room, buffer;
    // The configured server resolved once per login, so every service
    // and the NAT negotiation reach the same machine.
    std::string server;
    void resolve() { server = addressText(resolveAddress(address, 0)); }
    int id = 0;
    uint32_t publicIp = 0;
    std::unique_ptr<Socket> chat;
    Stream tx, rx;
    std::vector<Message> messages;
    std::vector<std::string> members;
    std::set<std::string> readyPlayers;
    bool guest = false;
    std::string newer;  // the version check's newest release (account.h AccountReply::newerVersion)
    friends::Parser friends;
    void checkAvailability() const {
        const auto status = available(server, game);
        require(status != Availability::Maintenance, "WarriorSpy is under maintenance.");
        require(status != Availability::Disabled, "Online play is disabled.");
        require(status == Availability::Available, "WarriorSpy unavailable");
    }
    std::string lobby() const { return "#GSP!" + game; }
    std::unique_ptr<Socket> qr, master;
    Game selected;
    std::string cookie;
    std::string instance, map;
    Clock::time_point heartbeat, keepalive;
    size_t reported = 0;
    int retries = 0;
    // piMangleStagingRoom 0x321568 -> 0x3214a8: the host's public address
    // (host byte order), its private address (network byte order) and its
    // private reporting port. On a LAN both addresses are the same.
    std::string staging(const std::string& publicIp, const std::string& privateIp, uint16_t port) const {
        const auto pub = ipv4Address(publicIp, port).sin_addr.s_addr;
        const auto lan = ipv4Address(privateIp, port).sin_addr.s_addr;
        return lobby() + "!M" + mangle(ntohl(pub) ^ lan ^ port, true) + "M";
    }
    void report(int change) {
        auto local = qr->local();
        std::string packet = char(3) + instance;
        auto field = [&](std::string name, std::string value) {
            packet += name + '\0' + value + '\0';
        };
        char ip[INET_ADDRSTRLEN];
        require(inet_ntop(AF_INET, &local.sin_addr, ip, sizeof ip) != nullptr);
        field("localip0", ip);
        field("localport", std::to_string(ntohs(local.sin_port)));
        field("natneg", "1");
        if (change) field("statechanged", std::to_string(change));
        field("gamename", game);
        field("publicip", std::to_string(int32_t(publicIp)));
        field("publicport", std::to_string(ntohs(local.sin_port)));
        if (change != 2) {
            field("hostname", nick);
            field("gamemode", "openstaging");
            field("hostport", "15151");
            field("mapname", map);
            field("gametype", "");
            field("numplayers", std::to_string(members.size()));
            field("maxplayers", "2");
        }
        packet.append(change == 2 ? 1 : 7, 0);
        qr->write(packet);
        reported = members.size();
        heartbeat = keepalive = Clock::now();
    }
    void service() {
        if (!qr) return;
        if (qr->ready(0)) {
            auto packet = qr->read();
            if (packet.size() == 21 && packet.starts_with("\xfe\xfd\x06") &&
                packet.substr(3,4) == instance && packet.substr(11,6) == nnMagic) {
                qr->write(char(7) + instance + packet.substr(7,4));
                cookie = packet.substr(17,4);
            }
            if (packet.starts_with("\xfe\xfd\x01") && packet.size() >= 9 &&
                packet.substr(3,4) == instance && packet.back() == '\0') {
                qr->write(char(1) + instance + qrResponse(packet.substr(7, packet.size()-8), key) + '\0');
                retries = 0;
            }
        }
        const auto now = Clock::now();
        if (retries && now - heartbeat > 10s) {
            require(retries++ <= 3, "WarriorSpy host registration timed out");
            report(3);
        } else if (members.size() != reported && now - heartbeat > 10s) report(1);
        else if (now - heartbeat > 60s) report(0);
        else if (now - keepalive > 20s) {
            qr->write(char(8) + instance);
            keepalive = now;
        }
    }
    void send(const std::string& line) {
        require(bool(chat), "WarriorSpy is offline");
        chat->write(tx.apply(line + "\r\n"));
    }
    void dispatch(const Line& line) {
        const auto& args = line.args;
        if (args.empty()) return;
        if (friends.parse(line.command, args)) return;
        if (line.command == "PING") send("PONG :" + args.back());
        if (line.command == "PRIVMSG" && args.size() == 2)
            messages.push_back({line.from, args[0], args[1]});
        if (line.command == "KICK" && args.size() >= 2 && args[0] == room) {
            if (args[1] == nick) {
                room.clear();
                members.clear();
                readyPlayers.clear();
                cookie.clear();
            } else {
                std::erase(members, args[1]);
                readyPlayers.erase(args[1]);
            }
        }
        if (line.command == "QUIT" || (line.command == "PART" && args[0] == room)) {
            std::erase(members, line.from);
            readyPlayers.erase(line.from);
        }
        if (line.command == "702" && args.size() == 5 && args[1] == room &&
            args[3] == "BCAST" && args[4].starts_with("\\b_flags\\")) {
            if (args[4].find('r', 9) != std::string::npos) readyPlayers.insert(args[2]);
            else readyPlayers.erase(args[2]);
        }
        if (line.command == "JOIN" && args[0] == room &&
            std::find(members.begin(), members.end(), line.from) == members.end())
            members.push_back(line.from);
        if (line.command == "353" && args.size() >= 4 && args[2] == room) {
            members.clear();
            std::istringstream names(args.back());
            for (std::string name; names >> name;)
                members.push_back(name.starts_with('@') ? name.substr(1) : name);
        }
    }
    Line wait(std::string_view command, const std::string& departing = {}) {
        const auto deadline = Clock::now() + 60s;
        for (;;) {
            Line line(readUntil(*chat, buffer, "\r\n", deadline, rx));
            // Removal may race a voluntary PART on the same connection.
            if (command == "PART" && line.command == "KICK" && line.args.size() >= 2 &&
                line.args[0] == departing && line.args[1] == nick) return line;
            if (line.command == command && (departing.empty() ||
                (line.from == nick && !line.args.empty() && line.args[0] == departing))) return line;
            require(line.command < "400" || line.command >= "600", "WarriorSpy request rejected");
            dispatch(line);
        }
    }
    void enter(const std::string& channel, const std::string& password = {}) {
        send("JOIN " + channel + (password.empty() ? "" : " " + password));
        wait("366");
    }
};
Peer::Peer(std::string key, std::string address, std::string game) : state(std::make_unique<State>()) {
    require(!key.empty() && !game.empty() && game.size() <= 31 &&
            game.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") == game.npos);
    state->key = std::move(key);
    state->address = std::move(address);
    state->game = std::move(game);
}
Peer::~Peer() {
    try { logout(); } catch (...) { /* Socket destruction still closes the connections. */ }
}
int Peer::profile() const { return state->id; }
const std::string& Peer::newerVersion() const { return state->newer; }
const std::string& Peer::nickname() const { return state->nick; }
const std::vector<std::string>& Peer::players() const { return state->members; }

// GSEndCreate 0x1c3738 -> gpNewUserA -> search manager operation 6 (0x33f260)
// sent nick, a derived email and the password in clear text on TCP 29901.
// The native client sends the same nick and password through the encrypted
// account channel on that port instead (network/account.h).
int Peer::createAccount(const std::string& nick, const std::string& password) {
    credentials(nick, password);
    auto& s = *state;
    s.resolve();
    s.checkAvailability();
    const auto reply = accountRequest(s.server, s.address, AccountOp::Create, s.game, nick, password);
    require(reply.status != AccountStatus::UpdateRequired, coop::updateRequiredKey);
    require(reply.status == AccountStatus::Ok, accountMessage(reply.status));
    return reply.id;
}

void Peer::login(const std::string& name, const std::string& password, bool appearOnline) {
    const bool guest = name.empty() && password.empty();
    const auto tick = uint32_t(std::chrono::duration_cast<std::chrono::milliseconds>(
        Clock::now().time_since_epoch()).count());
    std::string nick = guest ? "fswps2" + std::to_string(tick) : name;
    if (!guest) credentials(nick, password);
    auto& s = *state;
    logout();
    s.resolve();
    s.checkAvailability();
    try {
        s.chat = std::make_unique<Socket>(s.server, port(Service::Chat), SOCK_STREAM);
        s.send("CRYPT des 1 " + s.game);
        auto secure = s.wait("705").args;
        require(secure.size() == 3);
        s.tx.init(secure[1], s.key);
        s.rx.init(secure[2], s.key);
        if (!guest) {
            // ciSendLogin 0x334b68 sent the password's MD5 digest. The password now
            // goes only through the encrypted account channel, which returns the
            // account's current name and a one-time ticket that LOGIN carries.
            const auto reply = accountRequest(s.server, s.address, AccountOp::Login, s.game, nick, password);
            require(reply.status != AccountStatus::UpdateRequired, coop::updateRequiredKey);
            require(reply.status == AccountStatus::Ok, accountMessage(reply.status));
            s.newer = reply.newerVersion;
            credentials(reply.nick, password);
            nick = reply.nick;
            std::string ticket;
            for (unsigned char c : reply.ticket) {
                ticket += "0123456789abcdef"[c >> 4];
                ticket += "0123456789abcdef"[c & 15];
            }
            s.send("LOGIN 0 * " + ticket + " :" + nick + "@" + nick + "@ps2.fsw.com");
            auto ids = s.wait("707").args;
            require(ids.size() >= 3);
            s.id = number(ids[2]);
            require(s.id == reply.id, "Invalid WarriorSpy reply");
            rememberAccount(nick, password);  // cross-save reuses this run's sign-in (memory only)
        }
        s.send("USRIP");
        auto addr = s.wait("302").args;
        require(!addr.empty() && addr.back().find('@') != std::string::npos);
        s.publicIp = ipv4Address(addr.back().substr(addr.back().rfind('@')+1), 0).sin_addr.s_addr;
        s.nick = nick;
        // piNewConnectOperation hashes a six-byte device identity rendered
        // as hex and padded with four zeros. Use a private process identity.
        static const std::string identity = [] {
            std::string hex;
            for (unsigned char c : nonce(6)) {
                hex += "0123456789ABCDEF"[c >> 4];
                hex += "0123456789ABCDEF"[c & 15];
            }
            return digest(hex + "0000");
        }();
        s.send("USER X" + mangle(s.publicIp, false) + "X|" + std::to_string(s.id) +
               " 127.0.0.1 " + s.address + " :" + identity);
        s.send("NICK " + nick);
        s.wait("001");
        if (appearOnline) {
            s.enter(s.lobby());
            s.publicChannel = s.lobby();
        }
        if (guest) s.id = int(tick & 0x7fffffffU) | 1;
        s.guest = guest;
        if (!guest) s.send(friends::ListCommand());
    } catch (...) {
        logout();
        throw;
    }
}
void Peer::logout() {
    auto& s = *state;
    if (s.chat) {
        try { leave(); } catch (const std::runtime_error&) {}
        try { s.send("QUIT :Later!"); } catch (const std::runtime_error&) {}
        s.chat.reset();
    }
    s.master.reset();
    s.id = 0;
    s.nick.clear();
    s.buffer.clear();
    s.publicChannel.clear();
    s.room.clear();
    s.members.clear();
    s.messages.clear();
    s.guest = false;
    s.newer.clear();
    s.friends = {};
    s.tx = {};
    s.rx = {};
}
std::vector<Game> Peer::list() {
    auto& s = *state;
    require(s.id > 0, "WarriorSpy is offline");
    s.master = std::make_unique<Socket>(s.server, port(Service::List), SOCK_STREAM);
    auto games = browse(*s.master, s.game, s.key);
    // UpdateOptiMatch treats peers sharing our public IP as a 1 ms connection.
    for (auto& game : games)
        if (ipv4Address(game.address, game.port).sin_addr.s_addr == s.publicIp) game.pingMs = 1;
    return games;
}
void Peer::hostGame(const std::string& map, const std::string& password) {
    roomPassword(password);
    size_t field = 0;
    for (int i = 0; i < 3; ++i) {
        field = map.find(',', field);
        require(field != map.npos, "Invalid WarriorSpy mission fields");
        ++field;
    }
    require(field + 1 < map.size() && map[field+1] == ',', "Invalid private flag");
    auto& s = *state;
    require(s.id > 0 && map.size() <= 255 && map.find('\0') == map.npos);
    leave();
    s.qr = std::make_unique<Socket>(s.server, port(Service::Master), SOCK_DGRAM, 6500);
    const auto local = s.qr->local();
    char ip[INET_ADDRSTRLEN];
    require(inet_ntop(AF_INET, &local.sin_addr, ip, sizeof ip) != nullptr);
    in_addr pub{};
    pub.s_addr = s.publicIp;
    char publicText[INET_ADDRSTRLEN];
    require(inet_ntop(AF_INET, &pub, publicText, sizeof publicText) != nullptr);
    s.room = s.staging(publicText, ip, ntohs(local.sin_port));
    s.map = map;
    s.map[field] = password.empty() ? '0' : '1';
    s.instance = nonce(4);
    try {
        s.enter(s.room, password);
        if (!password.empty()) s.send("MODE " + s.room + " +k " + password);
        setReady(false);
        s.send("MODE " + s.room + " +l 2");
        s.retries = 1;
        s.report(3);
    } catch (...) {
        leave();
        throw;
    }
}
void Peer::join(const Game& game, const std::string& password) {
    roomPassword(password);
    auto& s = *state;
    require(game.players < game.capacity, "WarriorSpy room full");
    leave();
    s.selected = game;
    // gsJoinGame: the private query port when the listing has a LAN address.
    s.room = s.staging(game.address, game.privateAddress.empty() ? game.address : game.privateAddress,
                       game.hasPrivate ? game.privatePort : game.port);
    try {
        s.enter(s.room, password);
        setReady(false);
        require(s.members.size() == 2, "WarriorSpy host left");
    } catch (...) {
        leave();
        throw;
    }
}
bool Peer::inRoom() const { return !state->room.empty(); }
void Peer::kick(const std::string& player) {
    auto& s = *state;
    require(s.qr && player != s.nick && std::find(s.members.begin(), s.members.end(), player) != s.members.end(),
            "Player unavailable");
    s.send("KICK " + s.room + " " + player);
}
// piSetLocalFlags 0x325028 -> chatSetChannelKeysA 0x335f08.
void Peer::setReady(bool value) {
    auto& s = *state;
    require(!s.room.empty(), "No WarriorSpy staging room");
    std::string flags = "s";
    if (value) flags += 'r';
    if (s.qr) flags += 'h';
    s.send("SETCKEY " + s.room + " " + s.nick + " :\\b_flags\\" + flags);
}
bool Peer::ready(const std::string& nick) const {
    return state->readyPlayers.contains(nick);
}
bool Peer::allReady() const {
    return state->members.size() == 2 && std::all_of(state->members.begin(), state->members.end(),
        [&](const auto& nick) { return ready(nick); });
}
std::unique_ptr<Socket> Peer::negotiate() {
    auto& s = *state;
    require(s.members.size() == 2, "Waiting for second player");
    if (s.qr) {
        auto until = Clock::now() + 15s;
        while (s.cookie.empty() && Clock::now() < until) {
            if (s.qr->ready(10)) s.service();
        }
        require(!s.cookie.empty(), "WarriorSpy cookie timed out");
    } else {
        if (!s.master) list();
        auto dst = ipv4Address(s.selected.address, s.selected.port);
        s.cookie = nonce(4);
        // SBSendNatNegotiateCookieToServer 0x3450a0, master message type 2.
        std::string packet("\0\x13\x02", 3);
        packet.append(reinterpret_cast<const char*>(&dst.sin_addr), 4);
        packet.append(reinterpret_cast<const char*>(&dst.sin_port), 2);
        s.master->write(packet + std::string(nnMagic) + s.cookie);
    }
    return negotiateUdp(s.server, s.game, std::exchange(s.cookie, {}), bool(s.qr));
}
void Peer::leave() {
    auto& s = *state;
    // Two hosts on one machine can reuse the same address, port and room.
    // Keep the reporting port until the server has removed this membership.
    if (s.qr) {
        try { s.report(2); } catch (const std::runtime_error&) {}
    }
    auto reporting = std::move(s.qr);
    auto room = std::exchange(s.room, {});
    const bool joined = std::find(s.members.begin(), s.members.end(), s.nick) != s.members.end();
    s.members.clear();
    s.cookie.clear();
    s.readyPlayers.clear();
    if (!room.empty() && joined) {
        s.send("PART " + room);
        s.wait("PART", room);
    }
}
std::string Peer::chatChannel() const {
    return state->room.empty() ? state->publicChannel : state->room;
}
void Peer::say(const std::string& message) {
    require(!message.empty() && message.size() <= 400 &&
            message.find_first_of("\r\n\0",0,3) == message.npos, "Invalid chat message");
    auto& s = *state;
    const auto channel = chatChannel();
    require(!channel.empty(), "No active WarriorSpy chat");
    s.send("PRIVMSG " + channel + " :" + message);
}
std::vector<Message> Peer::poll() {
    auto& s = *state;
    if (s.chat && s.chat->ready(0)) s.buffer += s.rx.apply(s.chat->read());
    while (s.buffer.find("\r\n") != s.buffer.npos)
        s.dispatch(Line(readUntil(*s.chat, s.buffer, "\r\n", Clock::now(), s.rx)));
    require(s.buffer.size() <= 8192);
    s.service();
    return std::exchange(s.messages, {});
}
bool Peer::hasFriends() const { return state->chat && state->id > 0 && !state->guest; }
void Peer::friendCommand(const std::string& line) {
    require(hasFriends(), "WarriorSpy is offline");
    require(!line.empty() && line.size() <= 80 && line.find_first_of("\r\n\0", 0, 3) == line.npos,
            "Invalid friends command");
    state->send(line);
}
const std::vector<friends::Entry>* Peer::friendsList() const {
    return state->friends.complete ? &state->friends.list : nullptr;
}
std::vector<friends::Reply> Peer::takeFriendReplies() { return std::exchange(state->friends.replies, {}); }
std::vector<friends::Ticket> Peer::takeFriendTickets() { return std::exchange(state->friends.tickets, {}); }
}
