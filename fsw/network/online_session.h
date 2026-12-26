#pragma once
#include "network/lobby.h"
#include "network/handshake.h"
#include "network/news.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <deque>
#include <string_view>
#include <functional>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>

namespace fsw::coop {
// Only the worker touches Peer. Copy UI values at submission, then publish
// a snapshot for the menu thread. Keep polling while a text editor is open.
class OnlineSession {
public:
    using Peer = fsw::coop::Lobby;
    using Game = fsw::coop::Game;
    // gsListingGamesCallback 0x21fc10: match the host before filling the
    // 100 slots cleared at 0x21ef90. UpdateOptiMatch 0x1dcd30 skips full
    // rooms only after that. LAN and ad hoc use their own discovery lists.
    static void FilterRooms(std::vector<Game>& rooms, std::string_view filter, bool nearby) {
        if (!filter.empty()) {
            auto fold = [](char c) { return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : int(c); };
            std::erase_if(rooms, [&](const Game& room) {
                return std::search(room.name.begin(), room.name.end(), filter.begin(), filter.end(),
                    [&](char a, char b) { return fold(a) == fold(b); }) == room.name.end();
            });
        }
        if (!nearby && rooms.size() > 100) rooms.resize(100);
        std::erase_if(rooms, [](const Game& room) { return room.players >= room.capacity; });
    }

    // Builds the service on the worker thread (WarriorSpy account or ad hoc).
    using Factory = std::function<std::unique_ptr<Peer>()>;
    // A worker publishes the connected socket once. Only the menu thread
    // polls it, then transfers ownership to the running mission.
    struct Link {
        std::unique_ptr<fsw::warriorspy::Socket> socket;
        fsw::coop::Handshake handshake;
    };
    struct State {
        enum class Departure { None, HostLeft, Kicked };
        Departure departure = Departure::None;
        std::shared_ptr<Link> link;
        std::string map;
        bool busy = false, connected = false, staging = false, hosting = false;
        bool publicChat = false;
        int pingMs = 0;  // the room's measured round trip (LAN), 0 while unmeasured
        std::vector<Game> games;
        std::vector<std::string> players, ready, vr;
        std::string status;
        std::string nick;  // the signed-in name as the server returned it (ad hoc: as the other player sees it)
        // A sign-in that went by itself (network/sign_in.h) is under way: the menus go on, and an operation of the
        // player's follows it.
        bool quiet = false;
        // How the last sign-in with an account ended, and why the last connection did. The counts tell a new one.
        enum class SignIn { None, Done, Denied, UpdateRequired, InUse, Failed };
        SignIn signIn = SignIn::None;
        unsigned signIns = 0;
        enum class Loss { None, Broken, Elsewhere };
        Loss loss = Loss::None;
        unsigned losses = 0;
        int account = 0;       // the account's number, 0 for none
        bool keyed = false;    // signed in for good: the connection can be made again without the password
        std::string newer;  // WarriorSpy: the newest release when it is newer than this build (network/lobby.h)
        // The WarriorSpy friends list: signed in with an account (not a guest, not LAN / ad hoc), and the newest
        // list the server pushed (friendsKnown once the first one arrived).
        bool friendsReady = false, friendsKnown = false;
        std::vector<fsw::friends::Entry> friends;
        static constexpr size_t chatRows = 3;
        std::array<std::string, chatRows> chat;
        void appendChat(const std::string& sender, const std::string& message) {
            for (size_t i = 1; i < chat.size(); ++i) chat[i - 1] = std::move(chat[i]);
            chat.back() = sender + ": " + message;
        }
        void clearRoom() {
            staging = hosting = false;
            pingMs = 0;
            link.reset();
            players.clear();
            ready.clear();
            map.clear();
            chat = {};
        }
    };
    using Operation = std::function<void(Peer&, State&)>;
    // adhoc: two nearby handhelds without a server. The menus skip the
    // account screens and use the local wording for a lost connection.
    // lan: the same without accounts on the local network (network/lan.h); its
    // messages are the menu.port.lan.* keys.
    OnlineSession(Factory factory, bool adhoc, bool lan = false) : local(adhoc || lan), onLan(lan),
        worker([this, factory = std::move(factory)](std::stop_token stop) { run(stop, factory); }) {}
    bool adhoc() const { return local; }
    bool lan() const { return onLan; }
    // A port text key of this session's service: menu.port.adhoc.<name> or menu.port.lan.<name>.
    std::string portKey(const char* name) const { return std::string(onLan ? "menu.port.lan." : "menu.port.adhoc.") + name; }
    State read() const {
        std::lock_guard lock(mutex);
        return state;
    }
    bool broken() const {
        std::lock_guard lock(mutex);
        return failed;
    }
    // Whether the worker takes it. `quiet`: not the player's own wish (State::quiet).
    bool request(Operation op, bool quiet = false) {
        std::lock_guard lock(mutex);
        if (failed || (state.busy && (quiet || !state.quiet || pending))) return false;
        state.busy = true;
        state.quiet = quiet;
        pending = std::move(op);
        return true;
    }
    // What the sign-in keeps an eye on (cheaper than read()).
    struct SignInView {
        bool connected = false, busy = false, staging = false, keyed = false;
        State::SignIn signIn = State::SignIn::None;
        State::Loss loss = State::Loss::None;
        unsigned signIns = 0, losses = 0;
        int account = 0;
        std::string nick;
    };
    SignInView signInView() const {
        std::lock_guard lock(mutex);
        return {state.connected && !failed, state.busy, state.staging, state.keyed, state.signIn, state.loss,
                state.signIns, state.losses, state.account, state.nick};
    }
    // The public chat room is joined while a menu shows the lobby. In the background the worker also looks at the
    // connection less often.
    void setLobby(bool open, bool chat) {
        lobbyOpen = open;
        publicChat = open && chat;
    }

    // Friends: commands go out on the worker between operations (never blocked by a busy menu operation);
    // replies and accepted invites queue here until the menus take them.
    void friendCommand(std::string line) {
        if (line.empty()) return;
        std::lock_guard lock(mutex);
        if (friendLines.size() < 32) friendLines.push_back(std::move(line));
    }
    std::vector<fsw::friends::Reply> takeFriendReplies() {
        std::lock_guard lock(mutex);
        std::vector<fsw::friends::Reply> out(replies.begin(), replies.end());
        replies.clear();
        return out;
    }
    std::vector<fsw::friends::Ticket> takeFriendTickets() {
        std::lock_guard lock(mutex);
        std::vector<fsw::friends::Ticket> out(tickets.begin(), tickets.end());
        tickets.clear();
        return out;
    }
    // The friends menus' view of the session (cheaper than read(): no room list or chat).
    struct FriendsView {
        bool connected = false, ready = false, staging = false;
        size_t players = 0;
        std::vector<fsw::friends::Entry> list;
    };
    FriendsView friendsView() const {
        std::lock_guard lock(mutex);
        return {state.connected && !failed, state.friendsReady, state.staging, state.players.size(), state.friends};
    }
    // Another number after every change of the list (never 0).
    unsigned friendsRevision() const { return listed.load(); }
    // What friends see: a running mission (and its signed CRC), voice, appear online. Sent when it changes and
    // every few minutes (which also keeps an idle connection open).
    struct Presence {
        bool mission = false;
        int32_t crc = 0;
        bool voice = false, visible = true;
        bool operator==(const Presence&) const = default;
    };
    void setPresence(const Presence& p) {
        std::lock_guard lock(mutex);
        presence = p;
    }

    // The shell rebuilds its controls before the server can acknowledge
    // PART. Publish the lobby immediately and keep input disabled until
    // the worker has released the old room and its reporting port.
    void leaveRoom() {
        std::lock_guard lock(mutex);
        if (!state.staging || state.busy || failed) return;
        state.clearRoom();
        state.busy = true;
        pending = [](Peer& peer, State& next) {
            next.clearRoom();
            peer.leave();
        };
    }

private:
    void run(std::stop_token stop, const Factory& factory) {
        State next;
        bool slept = false, asked = false;
        unsigned listsBefore = 0, listsShown = 0, changed = 1;
        std::chrono::steady_clock::time_point askTime;
        try {
            const auto service = factory();
            if (!service) throw std::runtime_error(local ? portKey("Unavailable") : "Not available");
            Peer& peer = *service;
            while (!stop.stop_requested()) {
                Operation op;
                {
                    std::lock_guard lock(mutex);
                    op = std::exchange(pending, {});
                }
                if (op) {
                    // (perhaps another connection from here on, which counts its lists from the start)
                    askTime = std::chrono::steady_clock::now();
                    asked = false;
                    listsShown = 0;
                    next.status.clear();
                    try {
                        op(peer, next);
                    } catch (const std::exception& error) {
                        next.status = error.what();
                    }
                }
                if (next.connected) try {
                    if (slept && next.keyed && !peer.inRoom()) throw std::runtime_error("The device slept");
                    if (!next.staging && peer.hasFriends() && publicChat != next.publicChat) {
                        peer.setPublicChat(publicChat);
                        next.publicChat = publicChat;
                    }
                    if (peer.hasFriends()) {
                        std::vector<std::string> lines;
                        Presence wanted;
                        {
                            std::lock_guard lock(mutex);
                            lines = std::exchange(friendLines, {});
                            wanted = presence;
                        }
                        for (const auto& line : lines) peer.friendCommand(line);
                        const auto now = std::chrono::steady_clock::now();
                        if (!presenceSent || wanted != sentPresence || now - presenceTime > std::chrono::minutes(4)) {
                            peer.friendCommand(fsw::friends::PresenceCommand(wanted.mission, wanted.crc, wanted.voice,
                                                                             wanted.visible));
                            sentPresence = wanted;
                            presenceSent = true;
                            presenceTime = now;
                        }
                        // Is the server still there? It answers with the list. A network that went away without a
                        // word would leave the connection open for a quarter of an hour.
                        if (next.keyed && !peer.inRoom()) {
                            if (asked && peer.friendsLists() != listsBefore) asked = false;
                            if (asked && now - askTime > std::chrono::seconds(30)) throw std::runtime_error("No answer");
                            if (!asked && now - askTime > std::chrono::minutes(4)) {
                                listsBefore = peer.friendsLists();
                                peer.friendCommand(fsw::friends::ListCommand());
                                asked = true;
                                askTime = now;
                            }
                        } else {
                            asked = false;
                            askTime = now;
                        }
                    } else {
                        presenceSent = false;
                    }
                    for (const auto& m : peer.poll())
                        if (m.room == peer.chatChannel()) next.appendChat(m.from, m.text);
                    // A host can wait for another guest. Guests cannot
                    // inherit a departed host's channel or advertisement.
                    if (next.staging && !next.hosting && peer.players().size() < 2) {
                        next.departure = peer.inRoom() ? State::Departure::HostLeft : State::Departure::Kicked;
                        peer.leave();
                        next.clearRoom();
                        next.status.clear();
                    }
                    next.friendsReady = peer.hasFriends();
                    const auto* list = peer.friendsList();
                    next.friendsKnown = list != nullptr;
                    if (const unsigned lists = list ? peer.friendsLists() : 0; lists != listsShown || !list) {
                        if (list) next.friends = *list;
                        else next.friends.clear();
                        listsShown = lists;
                        ++changed;
                    }
                    {
                        auto r = peer.takeFriendReplies();
                        auto t = peer.takeFriendTickets();
                        std::lock_guard lock(mutex);
                        replies.insert(replies.end(), r.begin(), r.end());
                        tickets.insert(tickets.end(), t.begin(), t.end());
                        while (replies.size() > 32) replies.pop_front();
                        while (tickets.size() > 8) tickets.pop_front();
                    }
                    next.players = peer.players();
                    next.pingMs = next.staging ? peer.partnerPingMs() : 0;
                    if (!next.staging || !peer.allReady()) next.link.reset();
                    next.ready.clear();
                    next.vr.clear();
                    for (const auto& player : next.players) {
                        if (peer.ready(player)) next.ready.push_back(player);
                        if (peer.inVR(player)) next.vr.push_back(player);
                    }
                } catch (const std::runtime_error& error) {
                    // The account menu stays open. Drop the old room and any
                    // action queued during poll, but keep accepting new logins.
                    const auto loss = dynamic_cast<const SignedInElsewhere*>(&error) ? State::Loss::Elsewhere
                                                                                     : State::Loss::Broken;
                    const State before = std::exchange(next, {});
                    peer.logout();
                    next.signIn = before.signIn;
                    next.signIns = before.signIns;
                    next.loss = loss;
                    next.losses = before.losses + 1;
                    asked = false;
                    listsShown = 0;
                    ++changed;
                    // A restart the server announced (network/news.h) explains the lost connection.
                    const auto restart = local ? std::nullopt : fsw::warriorspy::AnnouncedRestart();
                    next.status = local ? portKey("Lost") : before.keyed ? ""  // (network/sign_in.h says how it goes on)
                        : restart && *restart <= fsw::warriorspy::RestartNear ? "menu.port.online.Restarting"
                        : "Connection lost. Sign in again.";
                    presenceSent = false;
                    std::lock_guard lock(mutex);
                    pending = {};
                    friendLines.clear();
                    state = next;
                    listed = changed;
                    continue;
                }
                {
                    std::lock_guard lock(mutex);
                    if (!pending) {
                        state = next;
                        listed = changed;
                    }
                }
                const auto before = std::chrono::system_clock::now();
                peer.wait(std::chrono::milliseconds(local || lobbyOpen || next.staging ? 20 : 200));
                // Nothing here takes this long: the device slept, and the server may have given up on it.
                slept = std::chrono::system_clock::now() - before > std::chrono::seconds(20);
            }
            peer.logout();
        } catch (const std::exception& error) {
            std::lock_guard lock(mutex);
            failed = true;
            state = {};
            state.status = local ? error.what() : "Connection failed. Go back and retry.";
        }
    }
    mutable std::mutex mutex;
    const bool local, onLan;
    bool failed = false;
    State state;
    Operation pending;
    std::vector<std::string> friendLines;
    std::deque<fsw::friends::Reply> replies;
    std::deque<fsw::friends::Ticket> tickets;
    Presence presence, sentPresence;  // presence: the menus' wish; sentPresence: the worker's last PRESENCE
    bool presenceSent = false;
    std::chrono::steady_clock::time_point presenceTime;
    std::atomic<bool> lobbyOpen{false}, publicChat{false};
    std::atomic<unsigned> listed{1};
    std::jthread worker;
};
}
