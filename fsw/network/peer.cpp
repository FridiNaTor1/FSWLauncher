#include "network/peer.h"
#include "render/stereo.h"
#include "network/account.h"
#include "network/account_store.h"
#include "network/socket.h"
#include "network/browser.h"
#include "network/nat.h"
#include "network/news.h"
#include "network/way.h"
#include "network/where.h"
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
    void resolve() {
        server = addressText(resolveAddress(address, 0));
        askPlaces(server, address, game);
    }
    std::unique_ptr<Socket> open(Service service, int type, int first = 0) const {
        const auto at = endpoint(service, address, server);
        return std::make_unique<Socket>(at.address, at.port, type, first);
    }
    int id = 0;
    uint32_t publicIp = 0;
    std::unique_ptr<Socket> chat;
    Stream tx, rx;
    std::vector<Message> messages;
    std::vector<std::string> members;
    std::set<std::string> readyPlayers, vrPlayers;
    bool guest = false, keyed = false, elsewhere = false;
    std::string newer;  // the version check's newest release (account.h AccountReply::newerVersion)
    friends::Parser friends;
    void checkAvailability() const {
        const auto at = endpoint(Service::Master, address, server);
        const auto status = available(at.address, game, at.port);
        require(status != Availability::Maintenance, "WarriorSpy is under maintenance.");
        require(status != Availability::Disabled, "Online play is disabled.");
        require(status == Availability::Available, "WarriorSpy unavailable");
    }
    std::string lobby() const { return "#GSP!" + game; }
    std::unique_ptr<Socket> qr, master;
    Game selected;
    std::string cookie, taken;  // taken: the last one of them that a host has begun with
    int capacity = 2;               // places in the rooms this player opens (Peer::setCapacity)
    std::set<std::string> joined;   // (the request repeats when its answer was lost)
    std::vector<std::string> joiners;  // cookies of the players who joined a room for more than two
    bool changed = false;
    std::string instance, map;
    Clock::time_point heartbeat, keepalive;
    size_t reported = 0;
    int retries = 0;  // of the newest report, until the server has answered it
    bool listed = false;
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
            field("maxplayers", std::to_string(capacity));
        }
        packet.append(change == 2 ? 1 : 7, 0);
        qr->write(packet);
        reported = members.size();
        changed = false;
        retries = 1;
        heartbeat = keepalive = Clock::now();
    }
    void service() {
        if (!qr) return;
        if (qr->ready(0)) {
            auto packet = qr->read();
            if (packet.size() >= 21 && packet.starts_with("\xfe\xfd\x06") &&
                packet.substr(3,4) == instance && packet.substr(11,6) == nnMagic) {
                qr->write(char(7) + instance + packet.substr(7,4));
                // It comes again when our answer is lost: one that is dealt with is not another guest.
                if (const auto fresh = packet.substr(17,4); fresh != taken) cookie = fresh;
                if (joined.size() > 1024) joined.clear();
                if (const auto fresh = packet.substr(17,4); capacity > 2 && joined.insert(fresh).second) joiners.push_back(fresh);
            }
            if (packet.starts_with("\xfe\xfd\x01") && packet.size() >= 9 &&
                packet.substr(3,4) == instance && packet.back() == '\0') {
                qr->write(char(1) + instance + qrResponse(packet.substr(7, packet.size()-8), key) + '\0');
            }
            if (packet.starts_with("\xfe\xfd\x0a") && packet.substr(3,4) == instance) {
                retries = 0;
                listed = true;
            }
        }
        const auto now = Clock::now();
        // Until the server says that the report is there: it, the challenge or our answer may be lost.
        if (retries && now - heartbeat > std::min(2s * retries, 10s)) {
            const int next = retries < 6 ? retries + 1 : retries;
            require(listed || next != retries, "WarriorSpy host registration timed out");
            report(listed ? 1 : 3);
            retries = next;
        } else if ((members.size() != reported || changed) && now - heartbeat > (capacity > 2 ? 3s : 10s)) report(1);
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
        if (line.command == "434") elsewhere = true;  // then the server closes the connection
        if (line.command == "PING") send("PONG :" + args.back());
        if (line.command == "PRIVMSG" && args.size() == 2)
            messages.push_back({line.from, args[0], args[1]});
        if (line.command == "KICK" && args.size() >= 2 && args[0] == room) {
            if (args[1] == nick) {
                room.clear();
                members.clear();
                readyPlayers.clear();
                vrPlayers.clear();
                cookie.clear();
            } else {
                std::erase(members, args[1]);
                readyPlayers.erase(args[1]);
                vrPlayers.erase(args[1]);
            }
        }
        if (line.command == "QUIT" || (line.command == "PART" && args[0] == room)) {
            std::erase(members, line.from);
            readyPlayers.erase(line.from);
            vrPlayers.erase(line.from);
        }
        if (line.command == "702" && args.size() == 5 && args[1] == room &&
            args[3] == "BCAST" && args[4].starts_with("\\b_flags\\")) {
            if (args[4].find('r', 9) != std::string::npos) readyPlayers.insert(args[2]);
            else readyPlayers.erase(args[2]);
            if (args[4].find('v',9)!=std::string::npos) vrPlayers.insert(args[2]);
            else vrPlayers.erase(args[2]);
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
            if (line.command == "433")
                throw coop::SignInRefused(coop::SignInRefused::Why::InUse, "This account is playing on another device.");
            // "465 NAME NEWEST OLDEST :Update required": a room, or a guest's name
            if (line.command == "465" && line.args.size() >= 3) {
                NoteRefused(line.args[1], line.args[2]);
                throw coop::SignInRefused(coop::SignInRefused::Why::UpdateRequired, coop::updateRequiredKey);
            }
            require(line.command < "400" || line.command >= "600" || line.command == "434", "WarriorSpy request rejected");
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
namespace {
void refuseOutdated(const AccountReply& reply) {
    if (reply.status != AccountStatus::UpdateRequired) return;
    NoteRefused(reply.newerVersion, reply.minimumVersion);
    throw coop::SignInRefused(coop::SignInRefused::Why::UpdateRequired, coop::updateRequiredKey);
}
}

int Peer::createAccount(const std::string& nick, const std::string& password) {
    credentials(nick, password);
    auto& s = *state;
    s.resolve();
    s.checkAvailability();
    const auto reply = accountRequest(s.server, s.address, AccountOp::Create, s.game, nick, password);
    refuseOutdated(reply);
    require(reply.status == AccountStatus::Ok, accountMessage(reply.status));
    return reply.id;
}

namespace {
// The account channel's part of a sign-in. While accounts are remembered (network/account_store.h) a password also
// gets this device its key; the password itself is not kept then.
AccountReply proveAccount(const std::string& server, const std::string& host, const std::string& game,
                          const std::string& nick, const std::string& password, const std::string& key) {
    AccountReply reply;
    const bool wantKey = key.empty() && accountStore().active();
    if (wantKey) reply = accountRequest(server, host, AccountOp::Key, game, nick, password);
    // A server from before the device keys, or one that cannot store anything now: the password for this run, only the
    // name is remembered.
    if (!wantKey || reply.status == AccountStatus::BadRequest || reply.status == AccountStatus::Full)
        reply = accountRequest(server, host, AccountOp::Login, game, key.empty() ? nick : std::string(),
                               key.empty() ? password : key);
    using Why = coop::SignInRefused::Why;
    if (reply.status == AccountStatus::Denied && !key.empty()) accountStore().keyEnded(host, key);
    refuseOutdated(reply);
    if (reply.status != AccountStatus::Ok)
        throw coop::SignInRefused(reply.status == AccountStatus::Denied ? Why::Denied : Why::Other,
                                  accountMessage(reply.status));
    credentials(reply.nick, "-");
    accountStore().signedIn(host, reply.id, reply.nick, reply.key);
    const auto& stored = key.empty() ? reply.key : key;
    rememberAccount(reply.nick, stored.empty() ? password : std::string(), stored);  // cross-save reuses the sign-in
    return reply;
}
}

void Peer::login(const std::string& name, const std::string& password, bool appearOnline) {
    if (!name.empty() || !password.empty()) credentials(name, password);
    signIn(name, password, {}, appearOnline);
}

void Peer::loginWithKey(const std::string& key, bool appearOnline) {
    require(key.size() == 32, "Invalid WarriorSpy device key");
    signIn({}, {}, key, appearOnline);
}

void Peer::signIn(const std::string& name, const std::string& password, const std::string& key, bool appearOnline) {
    const bool guest = name.empty() && password.empty() && key.empty();
    // The original took the milliseconds since its start; two guests of the same millisecond would get one name.
    uint32_t guestId = 0;
    for (unsigned char c : nonce(4)) guestId = guestId << 8 | c;
    std::string nick = guest ? "fswps2" + std::to_string(guestId) : name;
    auto& s = *state;
    logout();
    s.resolve();
    s.checkAvailability();
    try {
        s.chat = s.open(Service::Chat, SOCK_STREAM);
        s.send("CRYPT des 1 " + s.game);
        auto secure = s.wait("705").args;
        require(secure.size() == 3);
        s.tx.init(secure[1], s.key);
        s.rx.init(secure[2], s.key);
        if (!guest) {
            // ciSendLogin 0x334b68 sent the password's MD5 digest. The password now
            // goes only through the encrypted account channel, which returns the
            // account's current name and a one-time ticket that LOGIN carries.
            const auto reply = proveAccount(s.server, s.address, s.game, nick, password, key);
            s.newer = reply.newerVersion;
            s.keyed = !key.empty() || !reply.key.empty();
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
        // An account's sign-in told the version. Servers from before this line ignore it.
        if (guest) s.send("VERSION " + clientBuild());
        s.send("NICK " + nick);
        s.wait("001");
        if (appearOnline) {
            s.enter(s.lobby());
            s.publicChannel = s.lobby();
        }
        if (guest) s.id = int(guestId & 0x7fffffffU) | 1;
        s.guest = guest;
        if (!guest) {
            s.send(friends::ListCommand());
            // Keys that this device does not need any more. The sign-in stands whatever becomes of them.
            for (const auto& old : accountStore().takeReturns(s.address)) try {
                endKey(s.server, s.address, s.game, old);
            } catch (const std::runtime_error&) {
            }
        }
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
    s.guest = s.keyed = s.elsewhere = false;
    s.newer.clear();
    s.friends = {};
    s.tx = {};
    s.rx = {};
}
std::vector<Game> Peer::list() {
    auto& s = *state;
    require(s.id > 0, "WarriorSpy is offline");
    const auto reports = endpoint(Service::Master, s.address, s.server);
    measureOwnWay(reports.address, reports.port, s.game);
    s.master = s.open(Service::List, SOCK_STREAM);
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
    s.qr = s.open(Service::Master, SOCK_DGRAM, 6500);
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
        s.send("MODE " + s.room + " +l " + std::to_string(s.capacity));
        s.listed = false;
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
        require(s.members.size() >= 2, "WarriorSpy host left");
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
    // Old servers only accept sr?h?. Always send the ordinary readiness first.
    if (stereo::enabled) {
        flags.insert(value ? 2 : 1, "v");
        s.send("SETCKEY " + s.room + " " + s.nick + " :\\b_flags\\" + flags);
    }
}
bool Peer::inVR(const std::string& nick) const { return state->vrPlayers.contains(nick); }
bool Peer::ready(const std::string& nick) const {
    return state->readyPlayers.contains(nick);
}
bool Peer::allReady() const {
    return state->members.size() == 2 && std::all_of(state->members.begin(), state->members.end(),
        [&](const auto& nick) { return ready(nick); });
}
void Peer::setCapacity(int players) {
    require(players >= 2 && players <= 64, "Invalid room size");
    state->capacity = players;
}
void Peer::updateGame(const std::string& map) {
    auto& s = *state;
    require(s.qr && map.size() <= 255 && map.find('\0') == map.npos, "No WarriorSpy staging room");
    s.changed |= map != s.map;
    s.map = map;
}
std::vector<std::string> Peer::takeJoiners() { return std::exchange(state->joiners, {}); }
Peer::Negotiation Peer::beginNegotiation(const std::string& joiner) {
    auto& s = *state;
    std::function<void()> askAgain;
    if (joiner.empty()) askAgain = requestJoin();
    return [at = endpoint(Service::NatNeg, s.address, s.server), game = s.game, cookie = joiner.empty() ? std::exchange(s.cookie, {}) : joiner,
            hosting = !joiner.empty(), askAgain] { return negotiateUdp(at.address, game, cookie, hosting, at.port, askAgain); };
}
// SBSendNatNegotiateCookieToServer 0x3450a0, master message type 2.
std::function<void()> Peer::requestJoin() {
    auto& s = *state;
    if (!s.master) list();
    auto dst = ipv4Address(s.selected.address, s.selected.port);
    s.cookie = nonce(4);
    std::string packet("\0\x13\x02", 3);
    packet.append(reinterpret_cast<const char*>(&dst.sin_addr), 4);
    packet.append(reinterpret_cast<const char*>(&dst.sin_port), 2);
    packet += std::string(nnMagic) + s.cookie;
    s.master->write(packet);
    // The connection goes with the negotiation, which may run on a thread of its own: the next join makes a new one.
    return [master = std::shared_ptr<Socket>(std::move(s.master)), packet] {
        try { master->write(packet); } catch (const std::runtime_error&) {}  // it was only once more
    };
}
std::unique_ptr<Socket> Peer::negotiate() {
    auto& s = *state;
    require(s.members.size() == 2, "Waiting for second player");
    std::function<void()> askAgain;
    if (s.qr) {
        auto until = Clock::now() + 15s;
        while (s.cookie.empty() && Clock::now() < until) {
            if (s.qr->ready(10)) s.service();
        }
        require(!s.cookie.empty(), "WarriorSpy cookie timed out");
        s.taken = s.cookie;
    } else {
        askAgain = requestJoin();
    }
    const auto at = endpoint(Service::NatNeg, s.address, s.server);
    return negotiateUdp(at.address, s.game, std::exchange(s.cookie, {}), bool(s.qr), at.port, askAgain);
}
void Peer::leave() {
    auto& s = *state;
    // Two hosts on one machine can reuse the same address, port and room.
    // Keep the reporting port until the server has removed this membership.
    if (s.qr) {
        // Nobody answers this one, and who misses it sees the game in the list for 90 s more: twice.
        try { s.report(2), s.report(2); } catch (const std::runtime_error&) {}
    }
    auto reporting = std::move(s.qr);
    auto room = std::exchange(s.room, {});
    const bool joined = std::find(s.members.begin(), s.members.end(), s.nick) != s.members.end();
    s.members.clear();
    s.cookie.clear();
    s.joiners.clear();
    s.joined.clear();
    s.readyPlayers.clear();
    s.vrPlayers.clear();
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
    if (s.elsewhere) throw coop::SignedInElsewhere("Signed in again on this device");
    if (s.chat && s.chat->ready(0)) s.buffer += s.rx.apply(s.chat->read());
    while (s.buffer.find("\r\n") != s.buffer.npos)
        s.dispatch(Line(readUntil(*s.chat, s.buffer, "\r\n", Clock::now(), s.rx)));
    require(s.buffer.size() <= 8192);
    s.service();
    return std::exchange(s.messages, {});
}
// The server measures the way to a host by the time its answers take.
void Peer::wait(std::chrono::milliseconds limit) {
    if (state->qr) state->qr->ready(int(limit.count()));
    else std::this_thread::sleep_for(limit);
}
void Peer::setPublicChat(bool on) {
    auto& s = *state;
    require(bool(s.chat), "WarriorSpy is offline");
    if (on == !s.publicChannel.empty()) return;
    if (on) {
        s.enter(s.lobby());
        s.publicChannel = s.lobby();
    } else {
        s.send("PART " + std::exchange(s.publicChannel, {}));
    }
}
bool Peer::keepsSignedIn() const { return state->keyed; }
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
unsigned Peer::friendsLists() const { return state->friends.lists; }
std::vector<friends::Reply> Peer::takeFriendReplies() { return std::exchange(state->friends.replies, {}); }
std::vector<friends::Ticket> Peer::takeFriendTickets() { return std::exchange(state->friends.tickets, {}); }
}
