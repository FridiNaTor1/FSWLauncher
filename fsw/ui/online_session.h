#pragma once
#include "network/lobby.h"
#include "network/handshake.h"
#include "network/news.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <deque>
#include <string_view>
#include <functional>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>

namespace ui {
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
        std::vector<std::string> players, ready;
        std::string status;
        std::string nick;  // the signed-in name as the server returned it (ad hoc: as the other player sees it)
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
    void request(Operation op) {
        std::lock_guard lock(mutex);
        if (state.busy || failed) return;
        state.busy = true;
        pending = std::move(op);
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
                    next.status.clear();
                    try {
                        op(peer, next);
                    } catch (const std::exception& error) {
                        next.status = error.what();
                    }
                }
                if (next.connected) try {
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
                    if (list) next.friends = *list;
                    else next.friends.clear();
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
                    for (const auto& player : next.players)
                        if (peer.ready(player)) next.ready.push_back(player);
                } catch (const std::runtime_error&) {
                    // The account menu stays open. Drop the old room and any
                    // action queued during poll, but keep accepting new logins.
                    peer.logout();
                    next = {};
                    // A restart the server announced (network/news.h) explains the lost connection.
                    const auto restart = local ? std::nullopt : fsw::warriorspy::AnnouncedRestart();
                    next.status = local ? portKey("Lost")
                        : restart && *restart <= fsw::warriorspy::RestartNear ? "menu.port.online.Restarting"
                        : "Connection lost. Sign in again.";
                    presenceSent = false;
                    std::lock_guard lock(mutex);
                    pending = {};
                    friendLines.clear();
                    state = next;
                    continue;
                }
                {
                    std::lock_guard lock(mutex);
                    if (!pending) state = next;
                }
                peer.wait(std::chrono::milliseconds(20));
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
    std::jthread worker;
};
}
