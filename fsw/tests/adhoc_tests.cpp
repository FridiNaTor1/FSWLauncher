// Ad hoc co-op without a Vita: the matching state of network/adhoc.h on
// mock stations, and the co-op session over the negotiated datagram link.
#include "network/adhoc.h"
#include "network/command_packet.h"
#include "network/handshake.h"
#include "network/session.h"
#include "network/team_order.h"
#include "network/turns.h"
#include "managers/random_manager.h"
#include "managers/replay_manager.h"

#include <chrono>
#include <future>
#include <iostream>
#include <thread>

using namespace fsw;
using namespace std::chrono_literals;
#define CHECK(x) do { if (!(x)) { std::cerr << "Failed line " << __LINE__ << ": " #x "\n"; return 1; } } while (0)

namespace {
template<class F> bool eventually(F condition, int tries = 300) {
    for (int i = 0; i < tries; ++i) {
        if (condition()) return true;
        std::this_thread::sleep_for(10ms);
    }
    return false;
}

std::unique_ptr<adhoc::Lobby> station(const std::shared_ptr<adhoc::Medium>& air, const char* nick) {
    auto lobby = std::make_unique<adhoc::Lobby>(adhoc::MockRadio(air, nick));
    lobby->listenFor = 400ms;
    lobby->refreshFor = 700ms;
    lobby->joinTimeout = 2s;
    lobby->linkTimeout = 3s;
    lobby->login({}, {});
    return lobby;
}

std::string error(const std::function<void()>& fn) {
    try { fn(); } catch (const std::runtime_error& e) { return e.what(); }
    return {};
}

int formats() {
    CHECK(adhoc::Format({0xa9fe0102}) == "169.254.1.2");
    CHECK(adhoc::Parse("169.254.1.2") == adhoc::Address{0xa9fe0102});
    CHECK(!adhoc::Parse("169.254.1") && !adhoc::Parse("1.2.3.256") && !adhoc::Parse("1.2.3.4 ") && !adhoc::Parse(""));
    const adhoc::Hello hello{"ALPHA", "-12,0,1,0,ALPHA,cv=7", 2};
    const auto decoded = adhoc::Hello::decode(hello.encode());
    CHECK(decoded && decoded->nick == "ALPHA" && decoded->map == hello.map && decoded->players == 2);
    CHECK(!adhoc::Hello::decode("FSWA") && !adhoc::Hello::decode(hello.encode() + "x") &&
          !adhoc::Hello::decode(adhoc::Hello{"", "m", 1}.encode()));
    std::cout << "Addresses and hello data passed\n";
    return 0;
}

// Discovery by nickname, join, ready flags, chat, removal, departure, a
// full room and a name clash.
struct Stopper {
    std::atomic<bool>& flag;
    ~Stopper() { flag = true; }
};

int matching() {
    auto air = adhoc::InProcessMedium();
    auto alpha = station(air, "ALPHA");
    auto bravo = station(air, "BRAVO");
    auto charlie = station(air, "CHARLIE");
    CHECK(alpha->nickname() == "ALPHA" && alpha->players().empty() && !alpha->inRoom());
    CHECK(alpha->chatChannel().empty());
    CHECK(bravo->list().empty());
    const std::string map = "-123,0,1,0,ALPHA,cv=9";
    alpha->hostGame(map);
    CHECK(alpha->inRoom() && alpha->players() == std::vector<std::string>{"ALPHA"} && alpha->hosting());
    // The host answers requests from its poll (the menus' worker thread).
    std::atomic<bool> stop = false;
    std::vector<coop::Message> hostChat;
    std::mutex chatMutex;
    // On a failed CHECK, stop and join the worker before destroying its shared state.
    std::future<void> host;
    Stopper stopper{stop};
    auto pump = [&](adhoc::Lobby& lobby) {
        return std::async(std::launch::async, [&] {
            while (!stop) {
                auto m = lobby.poll();
                if (!m.empty()) {
                    std::lock_guard lock(chatMutex);
                    hostChat.insert(hostChat.end(), m.begin(), m.end());
                }
                std::this_thread::sleep_for(5ms);
            }
        });
    };
    host = pump(*alpha);
    auto games = bravo->list();
    CHECK(games.size() == 1 && games[0].name == "ALPHA" && games[0].map == map && games[0].players == 1 &&
          games[0].capacity == 2);
    const auto stale = charlie->list();
    CHECK(stale.size() == 1);
    bravo->join(games[0]);
    CHECK(bravo->inRoom() && bravo->players() == (std::vector<std::string>{"ALPHA", "BRAVO"}));
    CHECK(eventually([&] { return alpha->players().size() == 2; }));
    CHECK(bravo->chatChannel() == "#adhoc");
    // A full host stops advertising. A request from the older listing is
    // declined.
    CHECK(error([&] { charlie->join(stale[0]); }) == "menu.port.adhoc.Full");
    CHECK(!charlie->inRoom());
    bravo->setReady(true);
    CHECK(eventually([&] { return alpha->ready("BRAVO"); }));
    CHECK(!alpha->allReady() && !bravo->allReady());
    bravo->say("HELLO");
    CHECK(eventually([&] {
        std::lock_guard lock(chatMutex);
        return hostChat.size() == 1 && hostChat[0].from == "BRAVO" && hostChat[0].text == "HELLO" &&
               hostChat[0].room == "#adhoc";
    }));
    stop = true;
    host.get();
    alpha->setReady(true);
    CHECK(eventually([&] { bravo->poll(); return bravo->allReady(); }));
    CHECK(alpha->allReady());
    std::cout << "Host listed by nickname, join, full room, ready and chat passed\n";

    // Removal: the guest leaves the room (the menus show "removed").
    alpha->kick("BRAVO");
    CHECK(alpha->players().size() == 1 && !alpha->ready("BRAVO"));
    CHECK(eventually([&] { bravo->poll(); return !bravo->inRoom() && bravo->players().size() == 1; }));
    CHECK(error([&] { bravo->kick("ALPHA"); }) != "");
    bravo->leave();
    // The room is open again. The host leaves: the guest keeps the room
    // with one player (the menus show "the host left").
    stop = false;
    host = pump(*alpha);
    CHECK(eventually([&] { games = bravo->list(); return games.size() == 1 && games[0].players == 1; }, 10));
    bravo->join(games[0]);
    stop = true;
    host.get();
    alpha->leave();
    CHECK(eventually([&] { bravo->poll(); return bravo->inRoom() && bravo->players().size() == 1; }));
    bravo->leave();
    CHECK(eventually([&] { return charlie->list().empty(); }, 10));
    std::cout << "Removal and host departure passed\n";

    // Same nickname: the guest renames itself so the menus can tell the two apart.
    auto twin = station(air, "ALPHA");
    alpha->hostGame(map);
    stop = false;
    host = pump(*alpha);
    CHECK(eventually([&] { games = twin->list(); return games.size() == 1; }, 10));
    twin->join(games[0]);
    CHECK(twin->nickname() == "ALPHA 2");
    CHECK(eventually([&] { return alpha->players() == std::vector<std::string>{"ALPHA", "ALPHA 2"}; }));
    // The host's station vanishes: keep-alive runs out on the guest.
    stop = true;
    host.get();
    alpha.reset();
    CHECK(eventually([&] { twin->poll(); return twin->players().size() == 1; }));
    std::cout << "Name clash and host timeout passed\n";
    return 0;
}

// The co-op session over the ad hoc link, as peer_tests runs it over a
// WarriorSpy socket: handshake to running, turns with both teams' orders.
int session() {
    auto air = adhoc::InProcessMedium();
    auto alpha = station(air, "ALPHA");
    auto bravo = station(air, "BRAVO");
    alpha->hostGame("123,0,1,0,ALPHA,cv=1");
    std::atomic<bool> stop = false;
    auto host = std::async(std::launch::async, [&] { while (!stop) { alpha->poll(); std::this_thread::sleep_for(5ms); } });
    Stopper stopper{stop};
    std::vector<coop::Game> games;
    CHECK(eventually([&] { games = bravo->list(); return games.size() == 1; }, 10));
    bravo->join(games[0]);
    stop = true;
    host.get();
    alpha->setReady(true);
    bravo->setReady(true);
    CHECK(eventually([&] { alpha->poll(); bravo->poll(); return alpha->allReady() && bravo->allReady(); }));
    auto task = std::async(std::launch::async, [&] { return alpha->negotiate(); });
    auto client = bravo->negotiate();
    auto server = task.get();
    CHECK(server && client);

    using namespace fsw::coop;
    CRandomManager random;
    Handshake hostSide(true), guestSide(false);
    auto now = Handshake::Clock::now();
    auto pump = [&](fsw::warriorspy::Socket& link, Handshake& side) {
        // Late probes from the negotiation are not session packets.
        while (link.ready(1000)) {
            if (side.receive(link, link.read(), now)) return true;
        }
        return false;
    };
    hostSide.begin(*server, now);
    CHECK(pump(*client, guestSide) && pump(*server, hostSide));
    hostSide.loaded(now, 123);
    guestSide.loaded(now, 123);
    now += 4s;
    guestSide.update(*client, now);
    CHECK(pump(*server, hostSide) && pump(*client, guestSide) && pump(*client, guestSide) && pump(*server, hostSide));
    CHECK(hostSide.phase() == Handshake::Phase::Running && guestSide.phase() == Handshake::Phase::Running);

    constexpr unsigned step = 66, duration = 5 * turnMs;
    const auto alphaOrder = Encode(1, {1,0,0});
    const auto bravoOrder = Encode(2, {0,0,1});
    Start({std::move(server), true, 123, 1}, std::move(hostSide), u"BRAVO");
    Turns partner({std::move(client), false, 123, 1});
    Queue(alphaOrder);
    partner.enqueue(bravoOrder);
    for (unsigned ms = 0; ms < duration; ms += step) {
        Turns::Orders due;
        CHECK(eventually([&] { return partner.poll(ms, ms, due) == Turns::Result::Ready; }));
        if (ms == 3 * turnMs) CHECK(due[0] == alphaOrder && due[1] == bravoOrder);
        else CHECK(due == Turns::Orders{});
        Frame result;
        CHECK(eventually([&] { return (result = Advance(ms, ms)) != Frame::Wait; }));
        CHECK(result == Frame::Advance);
    }
    ContinueSolo();
    Finish();
    std::cout << "Co-op session over the ad hoc link passed\n";
    return 0;
}
}

int main() try {
    return formats() || matching() || session();
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
