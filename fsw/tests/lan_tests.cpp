// LAN co-op (network/lan.h): packets, then two and three players on this machine's loopback, with no server.
#include "network/lan.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

using namespace fsw;
using namespace std::chrono_literals;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); ++failures; } } while (0)

static void Packets() {
    lan::Packet find{lan::FindGame, 0x12345678, lan::version};
    const auto bytes = find.encode();
    CHECK(bytes.size() == 13);  // the original's FindGame size
    CHECK(bytes[0] == 2 && bytes.substr(1, 4) == "FSWL");
    auto back = lan::Packet::decode(bytes);
    CHECK(back && back->type == lan::FindGame && back->id == 0x12345678 && back->value == lan::version);
    lan::Packet game{lan::GameFound, 7, lan::version, 1};
    game.nick = "Alpha";
    game.map = "-123,0,1,0,Alpha,cv=9";
    back = lan::Packet::decode(game.encode());
    CHECK(back && back->nick == "Alpha" && back->map == game.map && back->players == 1);
    CHECK(!lan::Packet::decode("FSWL"));
    auto bad = game.encode();
    bad[2] = 'X';
    CHECK(!lan::Packet::decode(bad));
    bad = game.encode();
    bad.pop_back();
    CHECK(!lan::Packet::decode(bad));
    CHECK(!lan::Packet::decode(find.encode() + "x"));
    back = lan::Packet::decode(lan::Packet{lan::Pong, 5, 77}.encode());
    CHECK(back && back->type == lan::Pong && back->value == 77);

    // Subnet broadcasts (the Vita's from SceNetCtl's address and netmask).
    CHECK(lan::SubnetBroadcast(0xc0a80117u, 0xffffff00u) == 0xc0a801ffu);  // 192.168.1.23/24
    CHECK(lan::SubnetBroadcast(0x0a4d0002u, 0xffff0000u) == 0x0a4dffffu);  // 10.77.0.2/16
    CHECK(lan::SubnetBroadcast(0x7f000001u, 0xff000000u) == 0);            // loopback
    CHECK(lan::SubnetBroadcast(0x0a000001u, 0xffffffffu) == 0 && lan::SubnetBroadcast(0x0a000001u, 0xfffffffeu) == 0);
    CHECK(lan::SubnetBroadcast(0, 0xffffff00u) == 0);
    CHECK(lan::RoundTripMs(std::chrono::microseconds(80)) == 1);  // measured: never "unknown"
    CHECK(lan::RoundTripMs(std::chrono::microseconds(25499)) == 25 && lan::RoundTripMs(std::chrono::milliseconds(26)) == 26);
}

template<class F> static bool Until(F f, std::chrono::milliseconds limit = 5s) {
    const auto end = std::chrono::steady_clock::now() + limit;
    while (!f()) {
        if (std::chrono::steady_clock::now() > end) return false;
        std::this_thread::sleep_for(10ms);
    }
    return true;
}

static void Session(uint16_t port) {
    // The host runs on its own thread, as the menus' network worker does.
    lan::Lobby host(port);
    std::atomic<int> step{0};
    std::atomic<bool> hostLinked{false};
    std::string hostGot;
    std::vector<std::string> hostChat;
    std::thread hostThread([&] {
        host.login("Alpha", {});
        host.hostGame("-123,0,1,0,Alpha,cv=9");
        step = 1;
        while (step < 9) {
            for (auto& m : host.poll()) hostChat.push_back(m.text);
            if (step == 3 && host.players().size() == 2) {
                host.setReady(true);
                host.say("hello bravo");
                step = 4;
            }
            if (step == 5 && host.allReady()) {
                auto link = host.negotiate();
                CHECK(Until([&] { return link->ready(0) && (hostGot = link->read()).rfind("FSWP", 0) != 0; }));
                link->write("from host");
                hostLinked = true;
                step = 6;
            }
            std::this_thread::sleep_for(10ms);
        }
        host.logout();
    });
    CHECK(Until([&] { return step >= 1; }));

    lan::Lobby guest(port);
    guest.broadcast = false;
    guest.searchAlso.push_back({0x7f000001u, port});
    guest.login("Alpha", {});  // the same name as the host: renamed on join
    const auto searchStart = lan::Clock::now();
    auto games = guest.list();
    const auto searchTime = lan::Clock::now() - searchStart;
    CHECK(games.size() == 1);
    if (games.size() != 1) { step = 9; hostThread.join(); return; }
    CHECK(games[0].name == "Alpha" && games[0].map == "-123,0,1,0,Alpha,cv=9" && games[0].players == 1);
    // The round trip includes the time until the host thread runs and answers.
    std::printf("search round trip %d ms\n", games[0].pingMs);
    CHECK(games[0].pingMs >= 1 && games[0].pingMs <= lan::RoundTripMs(searchTime));
    guest.join(games[0]);
    CHECK(guest.inRoom() && guest.nickname() == "Alpha 2");
    CHECK(guest.players().size() == 2 && guest.players()[0] == "Alpha");
    step = 3;

    // A third player is told the game is full; the listing shows two players.
    {
        lan::Lobby third(port);
        third.broadcast = false;
        third.searchAlso.push_back({0x7f000001u, port});
        third.login("Charlie", {});
        auto seen = third.list();
        CHECK(seen.size() == 1 && seen[0].players == 2);
        bool denied = false;
        third.joinTimeout = 2000ms;
        try { if (!seen.empty()) third.join(seen[0]); } catch (const std::runtime_error& e) {
            denied = std::string(e.what()) == "menu.port.lan.Full";
        }
        CHECK(denied && !third.inRoom());
    }

    std::vector<std::string> guestChat;
    auto pollGuest = [&] {
        for (auto& m : guest.poll()) guestChat.push_back(m.text);
    };
    // The first poll sends the keep-alive ping. Delay reading the answer to check
    // that the measured time includes the gap between polls, even on loopback.
    CHECK(guest.partnerPingMs() == 0);
    const auto pingStart = lan::Clock::now();
    pollGuest();
    constexpr auto gap = 40ms;
    std::this_thread::sleep_for(gap);
    CHECK(Until([&] { pollGuest(); return guest.partnerPingMs() > 0; }));
    const auto pingTime = lan::Clock::now() - pingStart;
    std::printf("room round trip %d ms\n", guest.partnerPingMs());
    CHECK(guest.partnerPingMs() >= gap.count() && guest.partnerPingMs() <= lan::RoundTripMs(pingTime));
    CHECK(Until([&] {
        pollGuest();
        return step >= 4 && guest.ready("Alpha") && !guestChat.empty();
    }));
    CHECK(!guestChat.empty() && guestChat[0] == "hello bravo");
    guest.say("hello alpha");
    guest.setReady(true);
    CHECK(guest.allReady());
    step = 5;
    auto link = guest.negotiate();
    link->write("from guest");
    std::string got;
    CHECK(Until([&] { return link->ready(0) && (got = link->read()).rfind("FSWP", 0) != 0; }));
    CHECK(got == "from host");
    CHECK(Until([&] { return hostLinked.load(); }));
    CHECK(hostGot == "from guest");
    CHECK(!hostChat.empty() && hostChat[0] == "hello alpha");

    // The host leaves: the guest's roster drops to one while its room stays (the menus: "host left").
    step = 9;
    hostThread.join();
    CHECK(Until([&] { guest.poll(); return guest.players().size() == 1; }));
    CHECK(guest.inRoom());
    guest.logout();
}

static void KickAndTimeout(uint16_t port) {
    lan::Lobby host(port), guest(port);
    host.partnerTimeout = guest.partnerTimeout = 600ms;
    host.login("Alpha", {});
    host.hostGame("-1,0,0,0,Alpha,cv=1");
    std::atomic<bool> stop{false};
    std::atomic<bool> kick{false};
    std::atomic<size_t> players{1};
    std::thread t([&] {
        while (!stop) {
            host.poll();
            players = host.players().size();
            if (kick && host.players().size() == 2) {
                host.kick(host.players()[1]);
                kick = false;
            }
            std::this_thread::sleep_for(10ms);
        }
    });
    guest.broadcast = false;
    guest.searchAlso.push_back({0x7f000001u, port});
    guest.login("Bravo", {});
    auto games = guest.list();
    CHECK(games.size() == 1);
    if (!games.empty()) {
        guest.join(games[0]);
        CHECK(Until([&] { guest.poll(); return players == 2; }));
        kick = true;
        CHECK(Until([&] { guest.poll(); return !guest.inRoom(); }));
        CHECK(guest.players().size() == 1);
        // join again, then vanish without a Leave: the host drops the partner after its timeout
        games = guest.list();
        CHECK(games.size() == 1 && games[0].players == 1);
        if (!games.empty()) guest.join(games[0]);
        CHECK(Until([&] { guest.poll(); return players == 2; }));
    }
    // The guest stops answering (a crash or a pulled cable): the host drops it after the timeout.
    CHECK(Until([&] { return players == 1; }, 3s));
    stop = true;
    t.join();
}

// One player in its own process (tools/lan/lantest.py: two network namespaces on one bridge, or two processes
// here): host or join by broadcast only, ready, the game path, 50 packets each way.
static int Role(bool hosting, uint16_t port) {
    lan::Lobby lobby(port);
    lobby.login(hosting ? "Alpha" : "Bravo", {});
    const std::string map = "-123,0,1,0,lantest,cv=1";
    if (hosting) {
        lobby.hostGame(map);
        if (!Until([&] { lobby.poll(); return lobby.players().size() == 2; }, 60s)) return std::puts("no guest"), 1;
    } else {
        bool joined = false;
        for (int i = 0; i < 30 && !joined; ++i)
            for (const auto& g : lobby.list())
                if (g.map == map) {
                    std::printf("found %s at %s:%u\n", g.name.c_str(), g.address.c_str(), unsigned(g.port));
                    lobby.join(g);
                    joined = true;
                    break;
                }
        if (!joined) return std::puts("no host found"), 1;
    }
    lobby.say(hosting ? "hi from host" : "hi from guest");
    lobby.setReady(true);
    std::string heard;
    if (!Until([&] {
            for (auto& m : lobby.poll()) heard = m.from + ": " + m.text;
            return lobby.allReady() && !heard.empty();
        }, 30s))
        return std::puts("partner not ready"), 1;
    std::printf("chat %s\n", heard.c_str());
    auto link = lobby.negotiate();
    int got = 0;
    for (int i = 0; i < 50; ++i) link->write("data" + std::to_string(i));
    Until([&] {
        while (link->ready(0))
            if (link->read().rfind("data", 0) == 0) ++got;
        return got == 50;
    }, 10s);
    std::printf("linked, received %d of 50\n", got);
    std::this_thread::sleep_for(500ms);  // the partner's last packets
    return got == 50 ? 0 : 1;
}

// Other versions on the LAN: an older host (a raw socket that answers only searches of version 2, as a protocol 2
// build does) is listed with its room, whose map has no ",pv=" (the join list shows it as an older version); this
// build's host answers an older build's search with the searcher's version, so the older build lists it too.
static void OtherVersions(uint16_t port) {
    const int old = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in at{};
    at.sin_family = AF_INET;
    at.sin_port = htons(port);
    at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    CHECK(old >= 0 && bind(old, reinterpret_cast<sockaddr*>(&at), sizeof at) == 0);
    timeval wait{0, 50000};
    setsockopt(old, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
    std::atomic<bool> stop{false};
    std::atomic<int> otherVersionFinds{0};
    std::thread oldHost([&] {
        char buf[1500];
        while (!stop) {
            sockaddr_in from{};
            socklen_t len = sizeof from;
            const auto n = recvfrom(old, buf, sizeof buf, 0, reinterpret_cast<sockaddr*>(&from), &len);
            if (n <= 0) continue;
            const auto p = lan::Packet::decode(std::string_view(buf, size_t(n)));
            if (!p || p->type != lan::FindGame) continue;
            if (p->value != 2) {
                ++otherVersionFinds;
                continue;
            }
            lan::Packet answer{lan::GameFound, p->id, 2, 1};
            answer.nick = "Oldtimer";
            answer.map = "-123,0,1,0,Oldtimer,go=0,cv=9";
            answer.text = "77";
            const auto bytes = answer.encode();
            sendto(old, bytes.data(), bytes.size(), 0, reinterpret_cast<sockaddr*>(&from), len);
        }
    });
    {
        lan::Lobby browser(uint16_t(port + 1));
        browser.broadcast = false;
        browser.searchAlso.push_back({0x7f000001u, port});
        browser.login("Bravo", {});
        const auto games = browser.list();
        CHECK(games.size() == 1 && games.front().name == "Oldtimer" && games.front().map.find(",pv=") == std::string::npos);
        CHECK(otherVersionFinds > 0);  // (and its own version's search too)
    }
    stop = true;
    oldHost.join();
    // this build's host and an older build's search (value 2): answered with value 2
    lan::Lobby host(uint16_t(port + 2));
    host.login("Alpha", {});
    host.hostGame("-123,0,1,0,Alpha,pv=3,go=0,cv=9");
    lan::Packet find{lan::FindGame, 0x4242, 2};
    const auto bytes = find.encode();
    sockaddr_in to = at;
    to.sin_port = htons(uint16_t(port + 2));
    CHECK(sendto(old, bytes.data(), bytes.size(), 0, reinterpret_cast<sockaddr*>(&to), sizeof to) == ssize_t(bytes.size()));
    std::optional<lan::Packet> answer;
    CHECK(Until([&] {
        host.poll();
        char buf[1500];
        const auto n = recv(old, buf, sizeof buf, MSG_DONTWAIT);
        if (n > 0) answer = lan::Packet::decode(std::string_view(buf, size_t(n)));
        return answer.has_value();
    }));
    CHECK(answer && answer->type == lan::GameFound && answer->id == 0x4242 && answer->value == 2 &&
          answer->map.find(",pv=3,") != std::string::npos);
    close(old);
}

int main(int argc, char** argv) {
    if (argc == 3) return Role(std::string(argv[1]) == "host", uint16_t(std::atoi(argv[2])));
    Packets();
    const uint16_t port = uint16_t(31000 + getpid() % 2000);
    Session(port);
    KickAndTimeout(uint16_t(port + 2100));
    OtherVersions(uint16_t(port + 4200));
    if (failures) std::fprintf(stderr, "%d failures\n", failures);
    else std::puts("lan_tests: OK");
    return failures ? 1 : 0;
}
