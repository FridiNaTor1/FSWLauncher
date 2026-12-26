// One of two players who find each other over and over (tools/warriorspy/jointest.py): how often does a join succeed when
// packets are lost, and what goes wrong otherwise?
//   join_client SERVER KEY host NAME [eight]            hosts until it is stopped
//   join_client SERVER KEY guest NAME ROUNDS [eight]    joins NAME's game so many times; a line for each
// eight: the way of games for more than two, where the host answers every cookie (Ten Hammers); the others wait in the room
// until both are ready.
#include "network/peer.h"
#include "network/socket.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>

using namespace fsw::warriorspy;
using namespace std::chrono_literals;

namespace {
using Time = std::chrono::steady_clock;

double since(Time::time_point start) { return std::chrono::duration<double>(Time::now() - start).count(); }

bool until(Peer& peer, auto condition, std::chrono::seconds limit) {
    for (const auto end = Time::now() + limit; Time::now() < end; std::this_thread::sleep_for(20ms)) {
        peer.poll();
        if (condition()) return true;
    }
    return false;
}

void answer(Socket& socket) {
    for (auto heard = Time::now(); Time::now() - heard < 4s;)
        if (socket.ready(100))
            if (const auto packet = socket.read(true); packet.starts_with("ping")) {
                heard = Time::now();
                socket.write("pong");
            }
}

// A game for everyone who comes; a new one after each guest, as a host does who goes back to the menu.
void hosting(const char* server, const char* key, const std::string& name, bool eight) {
    for (int round = 0;; ++round) try {
        Peer peer(key, server, eight ? "fswth" : std::string(title));
        peer.login("", "");
        if (eight) peer.setCapacity(8);
        peer.hostGame("-123,0,1,0," + name + " " + std::to_string(round));
        if (eight) {
            std::string joiner;
            if (!until(peer, [&] {
                    if (const auto joiners = peer.takeJoiners(); !joiners.empty()) joiner = joiners.back();
                    return !joiner.empty();
                }, 600s)) continue;
            // The lobby goes on meanwhile.
            std::unique_ptr<Socket> socket;
            std::string error;
            bool done = false;
            std::thread other([&, negotiation = peer.beginNegotiation(joiner)] {
                try {
                    if ((socket = negotiation())) answer(*socket);
                } catch (const std::exception& e) { error = e.what(); }
                done = true;
            });
            until(peer, [&] { return done; }, 90s);
            other.join();
            if (!error.empty()) std::printf("host: %s\n", error.c_str());
            continue;
        }
        if (!until(peer, [&] { return peer.players().size() == 2; }, 600s)) continue;
        peer.setReady(true);
        if (!until(peer, [&] { return peer.allReady(); }, 30s)) throw std::runtime_error("the guest is not ready");
        answer(*peer.negotiate());
    } catch (const std::exception& error) {
        std::printf("host: %s\n", error.what());
        std::this_thread::sleep_for(500ms);
    }
}

// The newest of the host's games; an older one is left over from a host whose good-bye was lost.
bool find(Peer& peer, const std::string& name, int& last, Game& found, int& left) {
    int newest = -1;
    left = 0;
    for (const auto& game : peer.list()) {
        const auto at = game.map.find(",0," + name + " ");
        if (at == game.map.npos) continue;
        const int round = std::atoi(game.map.c_str() + at + 4 + name.size());
        left += round <= last;
        if (round > newest) newest = round, found = game;
    }
    if (newest <= last) return false;
    last = newest;
    return true;
}

void joining(const char* server, const char* key, const std::string& name, int rounds, bool eight) {
    int last = -1;
    for (int round = 0; round < rounds; ++round) {
        double seen = 0, joined = 0;
        int left = 0;
        auto start = Time::now();
        const char* step = "list";
        try {
            Peer peer(key, server, eight ? "fswth" : std::string(title));
            peer.login("", "");
            if (eight) peer.setCapacity(8);
            Game game;
            while (!find(peer, name, last, game, left)) {
                if (since(start) > 100) throw std::runtime_error("no game in the list");
                std::this_thread::sleep_for(500ms);
            }
            seen = since(start);
            step = "room";
            peer.join(game);
            start = Time::now();
            std::unique_ptr<Socket> socket;
            if (eight) {
                step = "way";
                socket = peer.beginNegotiation()();
            } else {
                peer.setReady(true);
                if (!until(peer, [&] { return peer.allReady(); }, 30s)) throw std::runtime_error("the host is not ready");
                step = "way";
                start = Time::now();
                socket = peer.negotiate();
            }
            joined = since(start);
            step = "talk";
            int heard = 0;
            for (int i = 0; i < 40 && heard < 3; ++i) {
                socket->write("ping");
                if (socket->ready(500) && socket->read(true) == "pong") ++heard;
            }
            if (heard < 3) throw std::runtime_error("connected, but nothing arrives");
            std::printf("ok %.1f %.1f %d %s\n", seen, joined, left, socket->route());
        } catch (const std::exception& error) {
            std::printf("failed %.1f %.1f %d %s: %s\n", seen, since(start), left, step, error.what());
        }
    }
}
}

int main(int argc, char** argv) {
    if (argc < 5) return 2;
    std::setvbuf(stdout, nullptr, _IOLBF, 1024);
    const bool eight = std::string(argv[argc - 1]) == "eight";
    if (std::string(argv[3]) == "host") hosting(argv[1], argv[2], argv[4], eight);
    else joining(argv[1], argv[2], argv[4], argc > 5 ? std::atoi(argv[5]) : 10, eight);
}
