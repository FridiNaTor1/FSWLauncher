#include "fswth/network/live_service.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <random>
#include <stdexcept>
#include <thread>

#include "engine/once.h"
#include "fswth/network/wire.h"
#include "network/account_store.h"
#include "network/news.h"
#include "network/online_session.h"
#include "network/sign_in.h"
#include "network/socket.h"
#include "network/warriorspy.h"
#include "network/warriorspy_lobby.h"

namespace fswth::live_service {

namespace spy = fsw::warriorspy;
using Phase = spy::SignIn::Phase;

namespace {

// A negotiated way as the wire uses it
class SocketLink final : public wire::Link {
public:
    explicit SocketLink(std::unique_ptr<spy::Socket> socket) : _socket(std::move(socket)) {}
    bool Read(std::string &datagram) override {
        if (!_socket->ready(0))
            return false;
        datagram = _socket->read();
        return true;
    }
    void Write(std::string_view datagram) override { _socket->write(datagram); }

private:
    std::unique_ptr<spy::Socket> _socket;
};

// What the other threads bring. A session that has ended leaves its box behind: whatever still comes is thrown away.
struct Box {
    std::mutex mutex;
    std::vector<std::unique_ptr<spy::Socket>> sockets;
    int negotiating = 0;
    bool bFailed = false;
};

// The title's room: every guest who comes to the host gets a way of his own while the others play.
class Room final : public spy::PeerLobby {
public:
    explicit Room(std::string address) : PeerLobby(kTitleKey, std::move(address), std::string(kTitle)) {
        peer.setCapacity(kPlayers);
    }

    void Host(const std::string &map, const std::string &password, std::shared_ptr<Box> box) {
        _box.reset();
        peer.hostGame(map, password);
        _box = std::move(box);
    }
    void Show(const std::string &map) {
        if (_box)
            peer.updateGame(map);
    }
    void Join(const spy::Game &game, const std::string &password, const std::shared_ptr<Box> &box) {
        _box.reset();
        peer.join(game, password);
        Negotiate(peer.beginNegotiation(), box);
    }
    void leave() override {
        _box.reset();
        PeerLobby::leave();
    }
    std::vector<spy::Message> poll() override {
        auto messages = PeerLobby::poll();
        for (const std::string &joiner : peer.takeJoiners())
            if (_box)
                Negotiate(peer.beginNegotiation(joiner), _box);
        return messages;
    }

private:
    static void Negotiate(spy::Peer::Negotiation negotiation, std::shared_ptr<Box> box) {
        {
            std::lock_guard lock(box->mutex);
            if (box->negotiating >= 2 * kPlayers)
                return;
            box->negotiating++;
        }
        // Up to a minute, and nobody waits for it when the game ends first
        std::thread([negotiation = std::move(negotiation), box = std::move(box)] {
            std::unique_ptr<spy::Socket> socket;
            try {
                socket = negotiation();
            } catch (const std::exception &error) {
                std::printf("WarriorSpy: no way to the other machine: %s\n", error.what());
            }
            std::lock_guard lock(box->mutex);
            box->negotiating--;
            if (socket)
                box->sockets.push_back(std::move(socket));
            else
                box->bFailed = true;
        }).detach();
    }

    std::shared_ptr<Box> _box;
};

// One request to the connection's thread and what came of it
struct Request {
    std::mutex mutex;
    Result result = Result::Working;
    std::vector<spy::Game> list;
    uint32_t machine = 0;
    bool bOutdated = false;
};

struct State {
    bool bRunning = false;
    std::shared_ptr<spy::NewsFeed> news;
    SignInState signIn;
    bool bEntering = false;
    unsigned signIns = 0;
    std::deque<std::function<bool()>> waiting;  // what the connection had no time for yet
    std::shared_ptr<Request> search, host, join, asked;  // asked: the last of `host` and `join`
    std::shared_ptr<Box> box;
    std::vector<Game> games;
    std::string shown, password;
    bool bJoined = false;
    uint32_t joinedMachine = 0;
    int inviting = 0;  // whose invitation was accepted: the server sends the way in
    std::chrono::steady_clock::time_point ticketUntil;
    unsigned hostedOn = 0;  // the sign-in on whose connection the own game is listed
    std::vector<fsw::friends::Entry> friends;
    unsigned friendsRevision = 0, friendsSeen = 0;
};

State &Get() {
    return fsw::Once([]() -> auto & {
        static State state;
        return state;
    });
}

std::string RandomPassword() {
    std::random_device random;
    std::string text;
    for (int i = 0; i < 16; i++)
        text += "0123456789abcdefghjkmnpqrstvwxyz"[random() & 31];
    return text;
}

void Finish(Request &request, Result result) {
    std::lock_guard lock(request.mutex);
    request.result = result;
}

Result ResultOf(const std::shared_ptr<Request> &request) {
    if (!request)
        return Result::None;
    std::lock_guard lock(request->mutex);
    return request->result;
}

// In the order they were asked for; one the connection cannot take now waits for the next Update.
using Menus = fsw::coop::OnlineSession::State;
void Ask(std::shared_ptr<Request> request, std::function<void(Room &, Request &, Menus &)> work) {
    State &s = Get();
    s.waiting.emplace_back([request = std::move(request), work = std::move(work)] {
        const auto connection = spy::SignIn::get().current();
        if (!connection || !connection->signInView().connected) {
            if (request)
                Finish(*request, Result::Failed);
            return true;
        }
        return connection->request([request, work](fsw::coop::Lobby &lobby, Menus &menus) {
            auto unused = std::make_shared<Request>();
            Request &to = request ? *request : *unused;
            try {
                work(static_cast<Room &>(lobby), to, menus);
                Finish(to, Result::Done);
            } catch (const fsw::coop::SignInRefused &refused) {
                const bool bOutdated = refused.why == fsw::coop::SignInRefused::Why::UpdateRequired;
                std::printf("WarriorSpy: %s\n", bOutdated ? "a newer version is needed" : refused.what());
                {
                    std::lock_guard lock(to.mutex);
                    to.bOutdated = bOutdated;
                }
                Finish(to, Result::Failed);
            } catch (const fsw::coop::SignedInElsewhere &) {
                Finish(to, Result::Failed);
                throw;
            } catch (const std::exception &error) {
                std::printf("WarriorSpy: %s\n", error.what());
                Finish(to, Result::Failed);
            }
        });
    });
}

SignIn FromPhase(Phase phase) {
    switch (phase) {
    case Phase::SigningIn: return SignIn::Going;
    case Phase::Online: return SignIn::In;
    case Phase::Waiting: return SignIn::NoServer;
    case Phase::NeedsPassword: return SignIn::Denied;
    case Phase::InUse: return SignIn::InUse;
    case Phase::Elsewhere: return SignIn::Elsewhere;
    case Phase::UpdateRequired: return SignIn::UpdateRequired;
    case Phase::SignedOut: break;
    }
    return SignIn::Out;
}

void UpdateSignIn() {
    State &s = Get();
    spy::SignIn &signIn = spy::SignIn::get();
    const spy::SignIn::View view = signIn.view();
    const auto connection = signIn.current();
    s.signIn.account = view.account;
    s.signIn.name = view.nick;
    SignIn state = FromPhase(view.phase);
    if (s.bEntering && connection) {
        const auto seen = connection->signInView();
        if (seen.signIns == s.signIns || seen.busy) {
            state = SignIn::Going;
        } else {
            using How = fsw::coop::OnlineSession::State::SignIn;
            s.bEntering = false;
            s.signIn.message.clear();
            if (seen.signIn != How::Done) {
                s.signIn.message = connection->read().status;
                state = seen.signIn == How::Denied           ? SignIn::Denied
                        : seen.signIn == How::InUse          ? SignIn::InUse
                        : seen.signIn == How::UpdateRequired ? SignIn::UpdateRequired
                                                             : SignIn::Failed;
                s.signIn.state = state;
                return;
            }
        }
    } else if (state == SignIn::Out && s.signIn.state >= SignIn::Denied) {
        return;  // why it failed stays until the next try
    }
    s.signIn.state = state;
}

// Fields of the list's text, one after the other; a name may hold every letter as %XXXX.
void Put(std::string &out, uint32_t value) {
    char digits[12];
    out.append(digits, std::to_chars(digits, digits + sizeof digits, value, 16).ptr);
    out += ';';
}

bool Take(std::string_view &in, uint32_t &value) {
    const size_t end = in.find(';');
    if (end == in.npos || std::from_chars(in.data(), in.data() + end, value, 16).ptr != in.data() + end || !end)
        return false;
    in.remove_prefix(end + 1);
    return true;
}

}  // namespace

static void HostRoom();
static void JoinHost(const std::string &host, std::string password);

// The form of the first game's list (level, headset, difficulty, private, text), which the servers know; ours is the text.
std::string Write(const Game &game) {
    std::string out = std::to_string(static_cast<int32_t>(game.level)) + ",0,0," + (game.bPrivate ? "1" : "0") + ",";
    Put(out, game.version);
    Put(out, game.machine);
    Put(out, static_cast<uint32_t>(game.filled));
    Put(out, static_cast<uint32_t>(game.places));
    Put(out, game.bVersus | game.bCustom << 1 | game.bSpectators << 2 | game.bManualSlots << 3 | game.bRecycle << 4 |
                    game.bOpen << 5);
    for (const char16_t c : game.name) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == ' ')
            out += static_cast<char>(c);
        else
            for (int shift = 16; shift >= 0; shift -= 4)
                out += shift == 16 ? '%' : "0123456789abcdef"[c >> shift & 15];
    }
    return out;
}

bool Read(std::string_view text, Game &game) {
    int32_t level = 0;
    const char *const end = text.data() + text.size();
    const auto number = std::from_chars(text.data(), end, level);
    if (number.ec != std::errc{} || number.ptr == end || *number.ptr != ',')
        return false;
    size_t at = 0;
    for (int i = 0; i < 4; i++) {
        at = text.find(',', at);
        if (at == text.npos)
            return false;
        at++;
    }
    if (at < 2)
        return false;
    game.level = static_cast<uint32_t>(level);
    game.bPrivate = text[at - 2] == '1';
    text.remove_prefix(at);
    uint32_t filled, places, flags;
    if (!Take(text, game.version) || !Take(text, game.machine) || !Take(text, filled) || !Take(text, places) ||
            !Take(text, flags) || places > static_cast<uint32_t>(kPlayers) || filled > places)
        return false;
    game.filled = static_cast<int>(filled);
    game.places = static_cast<int>(places);
    game.bVersus = flags & 1;
    game.bCustom = flags & 2;
    game.bSpectators = flags & 4;
    game.bManualSlots = flags & 8;
    game.bRecycle = flags & 16;
    game.bOpen = flags & 32;
    game.name.clear();
    while (!text.empty() && game.name.size() < 31) {
        unsigned c = static_cast<unsigned char>(text[0]);
        size_t used = 1;
        if (c == '%') {
            if (text.size() < 5 || std::from_chars(text.data() + 1, text.data() + 5, c, 16).ptr != text.data() + 5)
                return false;
            used = 5;
        }
        if (c < 32)
            return false;
        game.name += static_cast<char16_t>(c);
        text.remove_prefix(used);
    }
    return true;
}

bool UseDevelopmentServer(const std::filesystem::path &folder) {
    const char *const host = std::getenv("FSW_WARRIORSPY_HOST");
    if (!host || !*host)
        return false;
    spy::host = host;
    if (const char *const key = std::getenv("FSW_WARRIORSPY_KEY"))
        spy::serverKey = key;
    spy::knownServers = folder / "warriorspy-servers.txt";  // trusted at first sight
    return true;
}

void Begin(const std::filesystem::path &accounts) {
    State &s = Get();
    s.bRunning = true;
    s.news = spy::SharedNewsFeed(kTitle);
    // At once: the page before the main menu waits a moment for it.
    spy::SignIn::get().begin(accounts, [address = spy::host] { return std::make_unique<Room>(address); }, {});
}

bool IsRunning() {
    return Get().bRunning;
}

spy::NewsFeed *GetNews() {
    return Get().news.get();
}

void Update() {
    State &s = Get();
    if (!s.bRunning)
        return;
    spy::SignIn &signIn = spy::SignIn::get();
    signIn.tick();
    UpdateSignIn();
    while (!s.waiting.empty() && s.waiting.front()())
        s.waiting.pop_front();
    if (s.box) {
        if (s.join) {
            std::lock_guard lock(s.join->mutex);
            s.joinedMachine = s.join->machine;
        }
        std::vector<std::unique_ptr<spy::Socket>> sockets;
        bool bFailed;
        {
            std::lock_guard lock(s.box->mutex);
            sockets.swap(s.box->sockets);
            bFailed = std::exchange(s.box->bFailed, false);
        }
        for (auto &socket : sockets)
            wire::AddLink(std::make_unique<SocketLink>(std::move(socket)), s.join ? s.joinedMachine : 0);
        if (s.join && !sockets.empty())
            s.bJoined = true;
        else if (s.join && bFailed && !s.bJoined)
            Finish(*s.join, Result::Failed);
    }
    if (const auto connection = signIn.current()) {
        // The connection broke and is there again: the game that went on without it comes back into the list.
        if (s.signIn.state == SignIn::In && s.host && ResultOf(s.host) != Result::Working
                && connection->signInView().signIns != s.hostedOn)
            HostRoom();
        for (const fsw::friends::Ticket &ticket : connection->takeFriendTickets())
            if (s.inviting && ticket.id == s.inviting)
                JoinHost(ticket.host, "~" + ticket.token);
        if (s.inviting && std::chrono::steady_clock::now() > s.ticketUntil) {
            s.inviting = 0;
            Finish(*s.join, Result::Failed);
        }
        if (const unsigned revision = connection->friendsRevision(); revision != s.friendsSeen) {
            s.friendsSeen = revision;
            s.friends = connection->friendsView().list;
            s.friendsRevision++;
        }
    } else if (!s.friends.empty()) {
        s.friends.clear();
        s.friendsRevision++;
    }
}

void End() {
    State &s = Get();
    if (!s.bRunning)
        return;
    CloseGame();
    s.waiting.clear();
    spy::SignIn::get().end();
    s = {};
}

std::vector<Account> GetAccounts() {
    std::vector<Account> accounts;
    for (const spy::StoredAccount &stored : spy::accountStore().list(spy::host))
        accounts.push_back({stored.id, stored.nick, stored.key.empty()});
    return accounts;
}

bool AreAccountsReachable() {
    return spy::accountStore().reachable();
}

const SignInState &GetSignIn() {
    return Get().signIn;
}

bool Choose(int account) {
    State &s = Get();
    if (!s.bRunning)
        return false;
    spy::SignIn &signIn = spy::SignIn::get();
    if (s.signIn.state == SignIn::In && s.signIn.account == account)
        return true;
    s.signIn.message.clear();
    if (!signIn.choose(account))
        return false;
    s.bEntering = false;
    s.signIn.state = SignIn::Going;
    return true;
}

void Enter(std::string name, std::string password, bool bCreate) {
    State &s = Get();
    if (!s.bRunning)
        return;
    spy::SignIn &signIn = spy::SignIn::get();
    s.signIns = signIn.session()->signInView().signIns;
    signIn.signIn(std::move(name), std::move(password), bCreate);
    s.bEntering = signIn.view().phase == Phase::SigningIn;
    s.signIn.message.clear();
    s.signIn.state = s.bEntering ? SignIn::Going : SignIn::Failed;
}

void SignOut() {
    State &s = Get();
    if (!s.bRunning)
        return;
    CloseGame();
    s.bEntering = false;
    s.signIn = {};
    spy::SignIn::get().signOut();
}

void Remove(int account) {
    if (Get().bRunning)
        spy::SignIn::get().remove(account);
}

void Hurry() {
    if (Get().bRunning)
        spy::SignIn::get().hurry();
}

void Search() {
    State &s = Get();
    s.search = std::make_shared<Request>();
    Ask(s.search, [](Room &room, Request &request, Menus &) {
        auto list = room.list();
        std::lock_guard lock(request.mutex);
        request.list = std::move(list);
    });
}

Result GetSearchResult() {
    State &s = Get();
    const Result result = ResultOf(s.search);
    if (result == Result::Done) {
        s.games.clear();
        for (const spy::Game &entry : s.search->list) {
            Game game;
            if (!Read(entry.map, game))
                continue;
            game.host = entry.name;
            game.pingMs = entry.pingMs;
            game.address = entry.address;
            game.hostPing = entry.hostPing;
            s.games.push_back(std::move(game));
        }
        s.search.reset();
    } else if (result == Result::Failed) {
        s.games.clear();
        s.search.reset();
    }
    return result;
}

const std::vector<Game> &GetGames() {
    return Get().games;
}

spy::Quality GetQuality(uint32_t machine) {
    for (const Game &game : Get().games)
        if (game.machine == machine)
            return spy::qualityOf(game.address, game.pingMs, game.hostPing);
    return {};
}

static void HostRoom() {
    State &s = Get();
    s.host = s.asked = std::make_shared<Request>();
    if (const auto connection = spy::SignIn::get().current())
        s.hostedOn = connection->signInView().signIns;
    Ask(s.host, [map = s.shown, password = s.password, box = s.box](Room &room, Request &, Menus &menus) {
        room.Host(map, password, box);
        menus.staging = menus.hosting = true;
    });
}

void Host(const Game &game) {
    State &s = Get();
    s.join.reset();
    s.bJoined = false;
    s.box = std::make_shared<Box>();
    s.shown = Write(game);
    s.password = game.bPrivate ? RandomPassword() : std::string();
    HostRoom();
}

Result GetHostResult() {
    return ResultOf(Get().host);
}

void Show(const Game &game) {
    State &s = Get();
    std::string map = Write(game);
    if (!s.host || map == s.shown)
        return;
    s.shown = map;
    Ask(nullptr, [map = std::move(map)](Room &room, Request &, Menus &) { room.Show(map); });
}

// Of the own game or somebody else's: the room is left, the ways that are there belong to the wire.
void CloseGame() {
    State &s = Get();
    if (!s.host && !s.join)
        return;
    s.host.reset();
    s.join.reset();
    s.box.reset();
    s.bJoined = false;
    s.joinedMachine = 0;
    s.inviting = 0;
    Ask(nullptr, [](Room &room, Request &, Menus &menus) {
        menus.clearRoom();
        room.leave();
    });
}

static void JoinWith(std::function<const spy::Game *(const std::vector<spy::Game> &)> find, std::string password) {
    State &s = Get();
    s.inviting = 0;
    s.host.reset();
    s.box = std::make_shared<Box>();
    s.bJoined = false;
    s.joinedMachine = 0;
    s.join = s.asked = std::make_shared<Request>();
    Ask(s.join, [find = std::move(find), password = std::move(password), box = s.box](Room &room, Request &request, Menus &menus) {
        // The list anew: the player may have looked at the old one for long, and the request goes out on its connection.
        const auto list = room.list();
        const spy::Game *const game = find(list);
        Game read;
        if (!game || !Read(game->map, read) || !read.machine)
            throw std::runtime_error("The game is gone");
        {
            std::lock_guard lock(request.mutex);
            request.machine = read.machine;
        }
        room.Join(*game, password, box);
        menus.staging = true;
        menus.hosting = false;
    });
}

void Join(uint32_t machine) {
    JoinWith([machine](const std::vector<spy::Game> &list) -> const spy::Game * {
        for (const spy::Game &game : list)
            if (Game read; Read(game.map, read) && read.machine == machine)
                return &game;
        return nullptr;
    }, {});
}

static void JoinHost(const std::string &host, std::string password) {
    JoinWith([host](const std::vector<spy::Game> &list) -> const spy::Game * {
        const auto at = std::find_if(list.begin(), list.end(), [&](const spy::Game &game) { return game.name == host; });
        return at == list.end() ? nullptr : &*at;
    }, std::move(password));
}

void JoinFriend(int account, const std::string &name, bool bInvited) {
    if (!bInvited) {
        JoinHost(name, {});
        return;
    }
    State &s = Get();
    CloseGame();
    s.join = s.asked = std::make_shared<Request>();
    s.inviting = account;
    s.ticketUntil = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    FriendCommand(fsw::friends::AnswerCommand(account, true));
}

Result GetJoinResult() {
    const State &s = Get();
    const Result result = ResultOf(s.join);
    return result == Result::Done && !s.bJoined ? Result::Working : result;
}

bool WasOutdated() {
    const auto &asked = Get().asked;
    if (!asked)
        return false;
    std::lock_guard lock(asked->mutex);
    return asked->bOutdated;
}

uint32_t GetJoinedMachine() {
    return Get().joinedMachine;
}

const std::vector<fsw::friends::Entry> &GetFriends() {
    return Get().friends;
}

uint32_t GetFriendsRevision() {
    return Get().friendsRevision;
}

void FriendCommand(const std::string &line) {
    if (const auto connection = spy::SignIn::get().current(); connection && Get().bRunning)
        connection->friendCommand(line);
}

std::vector<fsw::friends::Reply> TakeReplies() {
    const auto connection = spy::SignIn::get().current();
    return connection ? connection->takeFriendReplies() : std::vector<fsw::friends::Reply>();
}

void ShowPresence(bool bMission, uint32_t level, bool bVoice, bool bVisible) {
    if (const auto connection = spy::SignIn::get().current(); connection && Get().bRunning)
        connection->setPresence({bMission, static_cast<int32_t>(level), bVoice, bVisible});
}

}  // namespace fswth::live_service
