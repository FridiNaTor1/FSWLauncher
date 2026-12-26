// One player of a real-time co-op link test (tools/warriorspy/nattest.py
// runs two, on loopback or behind emulated NATs): guest login, host or join
// a staging room, NAT negotiation, then `seconds` of frame-locked turns at
// the game's pace with open-mic voice and one 100 KB replay trade from the host.
// FSW_LINK_STALL=<ms>: every three seconds this player stands still that long.
// FSW_LINK_ROOM=<text>: only a partner with the same text is met, for several pairs on one server.
// Prints the route (Direct / UPnP / Relay) and the traffic it saw.
#include "network/peer.h"
#include "network/socket.h"
#include "network/team_order.h"
#include "network/trade.h"
#include "network/turns.h"
#include "network/voice.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>

using namespace fsw::warriorspy;
using namespace fsw::coop;
using namespace std::chrono_literals;

namespace {
std::string replayFile() {
    std::string file(100000, 0);  // below the trade limit (Trade::maxSize)
    for (size_t i = 0; i < file.size(); ++i) file[i] = char((i * 2654435761u) >> 13);
    return file;
}
bool wait(Peer& peer, auto condition, std::chrono::seconds limit) {
    const auto until = Clock::now() + limit;
    while (Clock::now() < until) {
        peer.poll();
        if (condition()) return true;
        std::this_thread::sleep_for(20ms);
    }
    return false;
}
}

int main(int argc, char** argv) try {
    if (argc < 5) {
        std::fprintf(stderr, "coop_link_tests <server> <title key> host|guest <seconds> [route]\n");
        return 2;
    }
    const std::string server = argv[1], role = argv[3], expected = argc > 5 ? argv[5] : "";
    const bool hosting = role == "host";
    const int seconds = std::atoi(argv[4]);
    Peer peer(argv[2], server);
    peer.login("", "");
    const char* room = std::getenv("FSW_LINK_ROOM");
    const std::string map = std::string("-123,0,1,0,linktest") + (room ? room : "");
    if (hosting) {
        peer.hostGame(map);
        if (!wait(peer, [&] { return peer.players().size() == 2; }, 60s)) throw std::runtime_error("No guest");
    } else {
        bool joined = false;
        for (int i = 0; i < 300 && !joined; ++i) {
            for (const auto& game : peer.list())
                if (game.map == map && game.players == 1) {
                    std::printf("joining %s:%u lan %s:%u\n", game.address.c_str(), unsigned(game.port),
                                game.privateAddress.c_str(), unsigned(game.privatePort));
                    std::fflush(stdout);
                    peer.join(game);
                    joined = true;
                    break;
                }
            if (!joined) std::this_thread::sleep_for(200ms);
        }
        if (!joined) throw std::runtime_error("No host listed");
    }
    peer.setReady(true);
    if (!wait(peer, [&] { return peer.allReady(); }, 30s)) throw std::runtime_error("Partner not ready");
    const auto started = Clock::now();
    auto socket = peer.negotiate();
    const std::string route = socket->route();
    std::printf("route %s after %.1f s\n", route.c_str(),
                std::chrono::duration<double>(Clock::now() - started).count());
    std::fflush(stdout);

    Turns turns({std::move(socket), hosting, 123, 1});
    auto& link = turns.connection();
    Trade trade;
    Voice voice;
    std::vector<float> heard;
    voice.testOutput = &heard;
    const auto file = replayFile();
    uint32_t simMs = 0, executed = 0, orders = 0, received = 0;
    bool offered = false;
    const char* stallText = std::getenv("FSW_LINK_STALL");
    const std::chrono::milliseconds stall(stallText ? std::atoi(stallText) : 0);
    const auto begin = Clock::now();
    auto lastTick = begin, lastStall = begin;
    while (Clock::now() - begin < std::chrono::seconds(seconds)) {
        if (stall.count() && Clock::now() - lastStall >= 3s) {
            std::this_thread::sleep_for(stall);
            lastStall = Clock::now();
        }
        const auto now = Clock::now();
        if (voice.testInput.size() < 4800)
            for (int i = 0; i < 48000; ++i)
                voice.testInput.push_back(.2f * std::sin(6.2831853f * (hosting ? 440.f : 660.f) * float(i) / 48000));
        voice.update(link, now, Voice::Mode::OpenMic);
        trade.update(link, now);
        if (hosting && !offered && now - begin >= 3s) offered = trade.initiate(link, file, "Replay-Link", now);
        if (!hosting && trade.offerPending() && trade.status() == Trade::Status::Idle) trade.accept(link, now);
        Turns::Orders due;
        std::vector<CommandSet> sets;
        const auto result = turns.poll(simMs, 7, due, now, nullptr, &sets,
            [&](std::string_view packet) { return voice.receive(packet, now, false) || trade.receive(link, packet, now); });
        received += uint32_t(sets.size());
        if (result == Turns::Result::Timeout) throw std::runtime_error("Partner timed out");
        // The simulation only advances while the frame lock allows it.
        const auto elapsed = uint32_t(std::chrono::duration_cast<std::chrono::milliseconds>(now - lastTick).count());
        lastTick = now;
        if (result == Turns::Result::Ready) {
            const auto before = simMs / turnMs;
            simMs += std::min<uint32_t>(elapsed, turnMs);
            if (simMs / turnMs != before) {
                ++executed;
                if (executed % 4 == 0) {
                    turns.enqueue(Encode(hosting ? 1 : 2, {1, 0, 0}));
                    ++orders;
                }
            }
        }
        link.ready(10);
    }
    const bool traded = trade.status() == Trade::Status::Done && (hosting || trade.takeReceived() == file);
    std::printf("%s: %u turns, %u orders sent, %u orders received, voice frames %u received %u concealed, "
                "trade %s\n", role.c_str(), executed, orders, received, voice.framesReceived, voice.framesConcealed,
                traded ? "done" : "incomplete");
    const bool voiceOk = !Voice::available() || voice.framesReceived > 25u * unsigned(seconds) / 2;
    const bool ok = (expected.empty() || route == expected) && executed > 3u * unsigned(seconds) &&
                    received > 0 && voiceOk && traded;
    std::printf("%s %s\n", role.c_str(), ok ? "passed" : "FAILED");
    peer.logout();
    return ok ? 0 : 1;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s: %s\n", argc > 3 ? argv[3] : "link", error.what());
    return 1;
}
