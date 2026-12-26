// One of two players between whom tools/warriorspy/pingtest.py puts routers and delays: what the online list says of a game's
// connection (network/way.h) against the round trip that is measured once the two are connected.
//   quality_client SERVER KEY host SECONDS [busy MS | slow]   hosts; busy: answers nothing for that long after the report;
//                                                             slow: looks for packets every 20 ms only, as 0.1.3 does
//   quality_client SERVER KEY guest [silent]                  reads the list, joins, measures and compares
//   quality_client SERVER KEY list                            reads the list for five seconds
#include "network/peer.h"
#include "network/socket.h"
#include "network/way.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

using namespace fsw::warriorspy;
using namespace std::chrono_literals;

namespace {
constexpr const char* kMap = "-123,0,1,0,quality";
constexpr const char16_t* kWords[] = {u"GREAT", u"GOOD", u"FAIR", u"POOR"};

std::string shown(const Quality& quality) {
    std::string text;
    for (char16_t c : marked(quality.kind, kWords[quality.place])) text += char(c);
    return text;
}

bool until(Peer& peer, auto condition, std::chrono::seconds limit) {
    for (const auto end = Clock::now() + limit; Clock::now() < end; peer.wait(20ms)) {
        peer.poll();
        if (condition()) return true;
    }
    return false;
}

std::unique_ptr<Socket> connect(Peer& peer) {
    peer.setReady(true);
    if (!until(peer, [&] { return peer.allReady(); }, 30s)) throw std::runtime_error("The other one is not ready");
    return peer.negotiate();
}

int playHost(Peer& peer, int seconds, int busyMs, bool slow) {
    const auto end = Clock::now() + std::chrono::seconds(seconds);
    peer.hostGame(kMap);
    std::this_thread::sleep_for(std::chrono::milliseconds(busyMs));
    while (peer.players().size() < 2) {
        if (Clock::now() > end) return 0;
        peer.poll();
        if (slow) std::this_thread::sleep_for(20ms);
        else peer.wait(20ms);
    }
    const auto socket = connect(peer);
    // Answers at once until the other one has gone.
    for (auto heard = Clock::now(); Clock::now() - heard < 5s;)
        if (socket->ready(100))
            if (const auto packet = socket->read(true); packet.starts_with("ping")) {
                heard = Clock::now();
                socket->write("pong" + packet.substr(4));
            }
    return 0;
}

// Fits the shown word to the measured time? A few ms at a limit don't count.
bool right(const Quality& quality, int ms) {
    const int best = placeOf(ms - 5), worst = placeOf(ms + 5);
    switch (quality.kind) {
    case Quality::Kind::Sure: return quality.place >= best && quality.place <= worst;
    case Quality::Kind::AtLeast: return quality.place >= best;
    default: return true;  // promises nothing
    }
}

int playGuest(Peer& peer, bool silent) {
    fsw::coop::Game game;
    pingRouters = false;  // first what follows from the server alone
    const auto start = Clock::now();
    std::string last;
    for (int i = 0; i < 40 && (game.address.empty() || !game.hostPing || i < 5); ++i) {
        for (const auto& one : peer.list())
            if (one.map == kMap) game = one;
        std::string now = game.address.empty() ? "no game" : shown(qualityOf(game));
        if (now != last) std::printf("%4.1f s: %s\n", std::chrono::duration<double>(Clock::now() - start).count(), now.c_str());
        last = std::move(now);
        std::this_thread::sleep_for(1s);
    }
    if (game.address.empty()) throw std::runtime_error("No game");
    const Quality plain = qualityOf(game);
    pingRouters = true;
    for (int i = 0; i < 60; ++i) {
        qualityOf(game);
        std::this_thread::sleep_for(100ms);
    }
    const Quality pinged = qualityOf(game);
    peer.join(game);
    const auto socket = connect(peer);
    std::vector<int> times;
    for (int i = 0; i < 40; ++i) {
        const auto sent = Clock::now();
        socket->write("ping" + std::to_string(i));
        while (Clock::now() - sent < 1500ms)
            if (socket->ready(50) && socket->read(true) == "pong" + std::to_string(i)) {
                times.push_back(int(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - sent).count()));
                break;
            }
    }
    if (times.size() < 10) throw std::runtime_error("No connection");
    std::sort(times.begin(), times.end());
    const int ms = times.front();  // what makes one longer here is the computer, not the way
    const bool relay = std::string(socket->route()) == "Relay";
    std::printf("route %s, server %d + %d ms, measured %d ms, usually %d (%d of 40 answered)\n", socket->route(), ownWay(), game.hostPing, ms,
                times[times.size() / 2], int(times.size()));
    const bool fits = right(plain, ms) && right(pinged, ms);
    const bool likely = pinged.kind != Quality::Kind::Likely || relay || right({Quality::Kind::Sure, pinged.place}, ms);
    // Without an answer of the router the word must stay; with one, over the relay, the memory of it must bring it back.
    const bool kept = (!silent || plain == pinged) && (!relay || qualityOf(game) == plain);
    const bool ok = fits && likely && kept;
    std::printf("list %s, with the router %s, in the game %s%s\n", shown(plain).c_str(), shown(pinged).c_str(),
                shown({Quality::Kind::Sure, placeOf(ms)}).c_str(), ok ? "" : "  WRONG");
    return ok ? 0 : 1;
}

int list(Peer& peer) {
    for (int i = 0; i < 5; ++i) {
        const auto games = peer.list();
        std::printf("%d games:", int(games.size()));
        for (const auto& game : games) std::printf(" %s", shown(qualityOf(game)).c_str());
        std::printf("\n");
        std::this_thread::sleep_for(1s);
    }
    return 0;
}
}

int main(int argc, char** argv) try {
    if (argc < 4) return 2;
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    const std::string role = argv[3], extra = argc > 5 ? argv[5] : "";
    Peer peer(argv[2], argv[1]);
    peer.login("", "");
    if (role == "host") return playHost(peer, std::atoi(argv[4]), extra == "busy" ? std::atoi(argv[6]) : 0, extra == "slow");
    if (role == "list") return list(peer);
    return playGuest(peer, argc > 4 && std::string(argv[4]) == "silent");
} catch (const std::exception& error) {
    std::printf("%s: %s\n", argc > 3 ? argv[3] : "", error.what());
    return 3;  // no connection, so nothing to compare
}
