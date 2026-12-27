#include "network/warriorspy.h"
#include "network/account.h"
#include "network/nat.h"
#include "network/link.h"
#include "network/upnp.h"
#include "network/where.h"
#include "network/browser.h"
#include "network/icmp.h"
#include "network/lobby.h"
#include "network/way.h"
#include <array>
#include <atomic>
#include <iostream>
#include <thread>
using namespace fsw::warriorspy;
using namespace std::string_view_literals;
#define CHECK(x) do { if (!(x)) { std::cerr << "Failed " #x "\n"; return 1; } } while (0)

// The words of the online lists (network/way.h). The same cases as in the server's crates/proto/src/way.rs.
static int testQuality() {
    using Kind = Quality::Kind;
    struct Case {
        int player, host;
        Quality quality;
    };
    for (const auto& [player, far, quality] : {Case{5, 40, {Kind::Sure, 0}}, {40, 40, {Kind::Sure, 0}}, {40, 41, {Kind::AtLeast, 1}},
                                               {10, 120, {Kind::Sure, 1}}, {120, 130, {Kind::AtLeast, 2}}, {5, 295, {Kind::Sure, 2}},
                                               {150, 151, {}}, {20, 350, {Kind::Sure, 3}}, {20, 340, {}}}) {
        CHECK(judge({player, far, 0}) == quality);
        CHECK(judge({far, player, 0}) == quality);
    }
    CHECK(judge({0, 40, 0}) == Quality{} && judge({40, 0, 0}) == Quality{});
    CHECK(judge({0, 0, 10}) == Quality{});  // nothing to check the answer of a router against
    // With the ping of the host's router: at least 0, at most 300 between these two
    const auto pinged = [](int router) { return judge({150, 150, router}); };
    CHECK(pinged(0) == (Quality{Kind::AtLeast, 2}));
    CHECK(pinged(12) == (Quality{Kind::Likely, 0}) && pinged(81) == (Quality{Kind::Likely, 1}));
    CHECK(pinged(201) == (Quality{Kind::Sure, 2}) && pinged(320) == (Quality{Kind::Sure, 2}));
    CHECK(pinged(321) == pinged(0));  // cannot be
    // At least 180, at most 400
    CHECK(judge({100, 300, 159}) == Quality{} && judge({100, 300, 160}) == (Quality{Kind::Likely, 1}));
    CHECK(judge({100, 300, 250}) == (Quality{Kind::Likely, 2}) && judge({100, 300, 390}) == (Quality{Kind::Sure, 3}));

    CHECK(placeOf(1) == 0 && placeOf(80) == 0 && placeOf(81) == 1 && placeOf(200) == 1 && placeOf(201) == 2);
    CHECK(placeOf(300) == 2 && placeOf(301) == 3);
    CHECK(marked(Kind::Sure, u"GOOD") == u"GOOD" && marked(Kind::AtLeast, u"GOOD") == u"GOOD+");
    CHECK(marked(Kind::Likely, u"GOOD") == u"~GOOD" && marked(Kind::Unknown, u"GOOD") == u"?");
    CHECK(marked(Kind::Unknown, u"", u"Unknown") == u"Unknown");

    CHECK(hostPing("42") == 42 && hostPing("42 us=95") == 42 && hostPing("99999") == 99999);
    for (auto text : {"", "0", "-1", "+1", "off", "4.2", " 42", "100000", "42x", "99999999999999"}) CHECK(hostPing(text) == 0);
    return 0;
}

// The own way, against a server that takes its time and loses an answer; then a list with it.
static int testWays() {
    Socket server(SOCK_DGRAM);
    auto at = server.local();
    std::atomic<bool> stop = false;
    std::atomic<int> asked = 0;
    std::thread thread([&] {
        while (!stop) {
            if (!server.ready(20)) continue;
            sockaddr_in from;
            if (!server.receiveFrom(from).starts_with("\x09") || ++asked == 2) continue;
            std::this_thread::sleep_for(std::chrono::milliseconds(asked == 1 ? 60 : 30));
            server.sendTo(from, "\xfe\xfd\x09\0\0\0\0"sv);
        }
    });
    const auto until = [](auto done) {
        for (int i = 0; i < 1000 && !done(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        return done();
    };
    fsw::coop::Game game;
    game.address = "127.0.0.1";
    game.hostPing = 60;
    CHECK(pingRouters);  // as released; without it first
    pingRouters = false;
    const bool before = qualityOf(game) == Quality{};
    measureOwnWay("127.0.0.1", ntohs(at.sin_port), title);
    measureOwnWay("127.0.0.1", ntohs(at.sin_port), title);  // once is enough
    const bool measured = until([] { return ownWay() != 0; });
    stop = true;
    thread.join();
    std::cout << "own way " << ownWay() << " ms, " << asked << " questions\n";
    // (30 ms and what a busy machine adds: GitHub's Macs took 94)
    CHECK(before && measured && ownWay() >= 30 && ownWay() < 140 && asked == 5);
    CHECK(qualityOf(game) == (Quality{Quality::Kind::AtLeast, 1}));
    game.hostPing = 0;
    CHECK(qualityOf(game) == Quality{});
    game.pingMs = 1;  // in the same house
    CHECK(qualityOf(game) == (Quality{Quality::Kind::Sure, 0}));

    // The router of the host is asked only if the player wants that, and if the system lets a game do it.
    game.pingMs = 0;
    game.hostPing = 60;
    if (!fsw::icmp::open()) {
        std::cout << "no pings on this system\n";
        return 0;
    }
    pingRouters = true;
    CHECK(until([&] { return qualityOf(game) == (Quality{Quality::Kind::Likely, 0}); }));
    connectedOver(true);
    CHECK(qualityOf(game) == (Quality{Quality::Kind::AtLeast, 1}));
    connectedOver(false);
    pingRouters = false;
    CHECK(qualityOf(game) == (Quality{Quality::Kind::AtLeast, 1}));
    const auto echo = fsw::icmp::open();
#ifdef __APPLE__
    const char* second = "127.0.0.1";  // a Mac answers at this one address of its loopback only
#else
    const char* second = "127.0.0.2";
#endif
    const auto times = echo->round({ipv4Address("127.0.0.1", 0), ipv4Address(second, 0)}, std::chrono::seconds(1));
    for (int time : times) std::cout << "own ping " << time << " ms\n";
    CHECK(times.size() == 2 && times[0] >= 1 && times[0] < 100 && times[1] >= 1);
    CHECK(echo->round({}, std::chrono::seconds(1)).empty());
    return 0;
}

int main() {
    if (testQuality() || testWays()) return 1;
    CHECK(peerAddress("10.0.2.2", "127.0.0.1") == "10.0.2.2");
    CHECK(peerAddress("localhost", "127.0.0.2") == "127.0.0.2");
    CHECK(peerAddress("10.0.2.2", "192.168.0.7") == "192.168.0.7");
    AvailabilityCheck probe("test");
    CHECK(probe.request == "\x09\0\0\0\0test\0"sv);
    CHECK(probe.sendDue(0));
    CHECK(!probe.sendDue(2000));
    CHECK(probe.sendDue(2001));
    CHECK(!probe.sendDue(4001) && probe.result == Availability::Waiting);
    CHECK(!probe.sendDue(4002) && probe.result == Availability::Available);
    for (int i = 0; i < 4; ++i) {
        AvailabilityCheck p(title);
        p.receive("\xfe\xfd\x09");
        p.receive("\xfe\xfd\x08\0\0\0\0"sv);
        CHECK(p.result == Availability::Waiting);
        std::string packet("\xfe\xfd\x09\0\0\0\0"sv);
        packet.back() = char(i);
        p.receive(packet);
        CHECK(p.result == (i & 1 ? Availability::Disabled : i ? Availability::Maintenance : Availability::Available));
    }
    // Players are literal addresses from the server; any unicast IPv4.
    for (auto ip : {"localhost", "127.0.0.1", "10.1.2.3", "172.31.255.1", "192.168.0.1", "203.0.113.7", "8.8.4.4"})
        CHECK(ipv4Address(ip, 27900).sin_port == htons(27900));
    for (auto ip : {"", "example.invalid", "0.0.0.0", "0.1.2.3", "224.0.0.1", "255.255.255.255", "1.2.3", "1.2.3.4.5"}) {
        try { ipv4Address(ip, 1); return 1; } catch (const std::invalid_argument&) {}
    }
    CHECK(privateAddress(0x7f000001) && privateAddress(0xc0a80001) && privateAddress(0x0a000001) &&
          privateAddress(0xac100001) && !privateAddress(0xac200001) && !privateAddress(0xcb007101));
    // The server setting may be a DNS name. Literal addresses resolve without a lookup.
    CHECK(resolveAddress("203.0.113.9", 6667).sin_addr.s_addr == ipv4Address("203.0.113.9", 0).sin_addr.s_addr);
    CHECK(resolveAddress("localhost", 1).sin_addr.s_addr == htonl(INADDR_LOOPBACK));
    for (auto name : {"warriorspy.example.org", "a-b.c1.example", "x", "fsw.example."})
        CHECK(validHostName(name));
    for (auto name : {"", "-a.example", "a..b", "a b", "a_b.example", "a/b", "1.2.3.400", "a\nb", ".a"})
        CHECK(!validHostName(name) || std::string_view(name).find_first_not_of("0123456789.") == std::string_view::npos);
    for (auto name : {"a b", "1.2.3.400", "http://x", "a..b"}) {
        try { resolveAddress(name, 1); return 1; } catch (const std::invalid_argument&) {}
    }
    // The public server is compiled in, and it must always show its own key (a configured key never re-pins it).
    CHECK(defaultHost == "warriorspy.fridinator.fo"sv && validHostName(defaultHost));
    CHECK(defaultKey.size() == 64 && defaultKey.find_first_not_of("0123456789abcdef") == std::string_view::npos);
    CHECK(host == defaultHost);
    serverKey = std::string(64, 'a');
    using Keys = std::vector<std::string>;
    CHECK(pinnedKeys(defaultHost)[0] == defaultKey && pinnedKeys("WarriorSpy.Fridinator.FO") == pinnedKeys(defaultHost));
    CHECK(pinnedKeys(defaultHost).size() == (spareKey.empty() ? 1u : 2u));
    CHECK(spareKey.find_first_not_of("0123456789abcdef") == std::string_view::npos && spareKey != defaultKey);
    CHECK(pinnedKeys("127.0.0.1") == Keys{serverKey});
    std::array<uint8_t, 32> shown;
    shown.fill(0xbb);
    CHECK(!acceptServerKey("127.0.0.1", shown) && !acceptServerKey(defaultHost, shown));
    // Either of two keys is good, for a server that had to change its own.
    serverKey += "," + std::string(64, 'B');
    CHECK(pinnedKeys("127.0.0.1") == (Keys{std::string(64, 'a'), std::string(64, 'b')}));
    CHECK(acceptServerKey("127.0.0.1", shown) && !acceptServerKey(defaultHost, shown));
    shown.fill(0xaa);
    CHECK(acceptServerKey("127.0.0.1", shown));
    shown[31] = 0;
    CHECK(!acceptServerKey("127.0.0.1", shown));
    serverKey.clear();
    CHECK(pinnedKeys("127.0.0.1").empty());

    // Names for new accounts: the website's rule. A later server's statuses still say something.
    for (auto name : {"Bob", "Sergeant", "a23456789012345Z", "A11"}) CHECK(validNewName(name));
    for (auto name : {"", "ab", "a2345678901234567", "bad_name", "a b", "[xyz]", "J\xc3\xb3n", "9lives"})
        CHECK(!validNewName(name));
    CHECK(std::string_view(accountMessage(AccountStatus(77))).starts_with("WarriorSpy refused"));

    // Where the services are: only the server's own name and names under it.
    CHECK(mayMoveTo("play.example.org", "play.example.org") && mayMoveTo("Play.example.org", "chat.play.Example.org") &&
          mayMoveTo("play.example.org", "a.b.play.example.org") && mayMoveTo("127.0.0.1", "127.0.0.1"));
    for (auto name : {"example.org", "chat.example.org", "xplay.example.org", "play.example.org.evil.net", "evil.net",
                      ".play.example.org", "", "10.0.0.1", "play.example.org."})
        CHECK(!mayMoveTo("play.example.org", name));
    CHECK(!mayMoveTo("", "") && !mayMoveTo("0.0.1", "127.0.0.1.evil"));
    const std::string key(64, 'c');
    const auto places = parsePlaces("play.example.org", {
        "chat chat.play.example.org 6668", "chat second.play.example.org 1", "list evil.net 28910", "reports play.example.org 0",
        "nat play.example.org 27902 region=eu more", "hologram play.example.org 5", "", "chat", "account a.play.example.org 443 key=" + key});
    CHECK(places.size() == 3);
    CHECK(places.at(Service::Chat).host == "chat.play.example.org" && places.at(Service::Chat).port == 6668);
    CHECK(places.at(Service::NatNeg).port == 27902 && places.at(Service::NatNeg).key.empty());
    CHECK(places.at(Service::Account).key == key);
    for (auto port : {"-1", "65536", "99999999999999999999", "12x", "0"})
        CHECK(parsePlaces("h", {std::string("chat h ") + port}).empty());
    CHECK(parsePlaces("h", {"account h 5 key=12"}).empty());
    CHECK(knownPlace(Service::Chat, "play.example.org").host == "play.example.org" &&
          endpoint(Service::Chat, "play.example.org", "203.0.113.9").address == "203.0.113.9");

    // UPnP: SSDP location, description parsing and LAN-only control URLs.
    CHECK(upnp::location("HTTP/1.1 200 OK\r\nST: x\r\nLocation:  http://192.168.1.1:5000/rootDesc.xml \r\n\r\n") ==
          "http://192.168.1.1:5000/rootDesc.xml");
    auto url = upnp::parseUrl("http://192.168.1.1:5000/rootDesc.xml");
    CHECK(url && url->host == "192.168.1.1" && url->port == 5000 && url->path == "/rootDesc.xml");
    CHECK(upnp::parseUrl("http://10.0.0.1/") && upnp::parseUrl("http://10.0.0.1/")->port == 80);
    for (auto bad : {"http://8.8.8.8:80/x", "https://192.168.1.1/x", "http://router.local/x", "http://192.168.1.1:0/x",
                     "http://192.168.1.1:99999/x", "http://192.168.1.1/a b"})
        CHECK(!upnp::parseUrl(bad));
    const std::string description =
        "<root><device><serviceList><service><serviceType>urn:schemas-upnp-org:service:Layer3Forwarding:1</serviceType>"
        "<controlURL>/l3f</controlURL></service></serviceList><deviceList><device><serviceList><service>\n"
        "<serviceType>urn:schemas-upnp-org:service:WANIPConnection:1</serviceType>\n"
        "<controlURL> /ctl/IPConn </controlURL></service></serviceList></device></deviceList></device></root>";
    auto service = upnp::controlService(description);
    CHECK(service && service->first == "urn:schemas-upnp-org:service:WANIPConnection:1" && service->second == "/ctl/IPConn");
    CHECK(!upnp::controlService("<root><service><serviceType>x</serviceType></service></root>"));
    const auto body = upnp::soap("urn:schemas-upnp-org:service:WANIPConnection:1", "AddPortMapping", "<A>1</A>");
    CHECK(body.find("<u:AddPortMapping xmlns:u=\"urn:schemas-upnp-org:service:WANIPConnection:1\"><A>1</A></u:AddPortMapping>") !=
          std::string::npos);

    // The server's answers to a relay request may grow; shorter ones and another game's are none.
    {
        Socket socket(SOCK_DGRAM);
        const auto answer = [&](std::string packet, std::string_view cookie = "abcd") {
            Link link;
            link.hosting = true;
            link.game = "fswps2pal";
            link.cookie = cookie;
            link.server = socket.local();
            return serverPacket(socket, link, packet, Clock::now()) && (relayActive(link) || link.requesting);
        };
        // (any 32 bytes are a partner's key)
        const std::string ready = header(char(RelayReady), "abcd") + char(1) + std::string(8, 't') + std::string(64, 'k');
        const std::string offer = header(char(RelayOffer), "abcd") + char(1);
        CHECK(ready.size() == 85 && offer.size() == 13);
        CHECK(answer(ready) && answer(ready + "relay.example.org 1") && answer(offer) && answer(offer + "more"));
        CHECK(!answer(ready.substr(0, 84)) && !answer(offer.substr(0, 12)) && !answer(ready, "else"));
    }

    // A partner who still knocks gets an answer; two who both play don't send one ping to and fro for ever.
    {
        Socket host(SOCK_DGRAM), guest(SOCK_DGRAM);
        const auto address = [](const Socket& socket) { return ipv4Address("127.0.0.1", ntohs(socket.local().sin_port)); };
        const auto play = [&](Socket& socket, const Socket& other) {
            auto* link = new Link;
            link->cookie = "abcd";
            link->peer = address(other);
            socket.attach(link);
        };
        const auto ping = [](int seen, int through) { return header(7, "abcd") + "target" + char(seen) + char(through); };
        play(host, guest);
        for (const int seen : {0, 1}) {
            guest.sendTo(address(host), ping(seen, 0));
            CHECK(!host.ready(100) && guest.poll(1000));
            sockaddr_in from{};
            CHECK(guest.receiveFrom(from) == ping(1, 1));
        }
        guest.sendTo(address(host), ping(1, 0));  // late ones, which come when he plays too
        guest.sendTo(address(host), ping(0, 0));
        play(guest, host);
        for (int i = 0; i < 4; ++i) {
            host.ready(20);
            guest.ready(20);
        }
        CHECK(!host.poll(50) && !guest.poll(50));
        guest.write("turn 1");
        CHECK(host.ready(1000) && host.read() == "turn 1");
        // Any number of packets that aren't the game's: the caller comes back.
        for (int i = 0; i < 100; ++i) guest.sendTo(address(host), ping(1, 1));
        CHECK(!host.ready(0) && host.poll(0));
        CHECK(!host.ready(50) && !host.poll(0));
    }

    // Relay framing: sealed both ways, tamper, replay and reordering.
    {
        Link host, guest;
        host.hosting = true;
        host.game = guest.game = "fswps2pal";
        host.cookie = guest.cookie = "abcd";
        pairForTest(host, guest);
        CHECK(relayActive(host) && relayActive(guest));
        const auto first = relaySeal(host, "turn 1");
        CHECK(first.size() == relayHeader + 6 + relayTag + relayMac && first.find("turn 1") == std::string::npos);
        auto opened = relayOpen(guest, first);
        CHECK(opened && *opened == "turn 1");
        CHECK(!relayOpen(guest, first));          // replayed
        CHECK(!relayOpen(host, first));           // own direction
        const auto a = relaySeal(guest, "a"), b = relaySeal(guest, "b"), c = relaySeal(guest, std::string(relayLimit, 'c'));
        CHECK(relayOpen(host, b) == "b" && relayOpen(host, a) == "a" && !relayOpen(host, a));  // reordered once
        auto damaged = c;
        damaged[relayHeader + 3] ^= 1;
        CHECK(!relayOpen(host, damaged));
        auto relabelled = c;
        relabelled[16] = 1;  // claims to come from the host side
        CHECK(!relayOpen(host, relabelled));
        CHECK(relayOpen(host, c) && relayOpen(host, c) == std::nullopt);
        CHECK(relayOpen(host, relaySeal(guest, "")) == std::string());  // keepalive
        try { relaySeal(host, std::string(relayLimit + 1, 'x')); return 1; } catch (const std::runtime_error&) {}
        // Old counters outside the 64-datagram window are refused.
        std::vector<std::string> burst;
        for (int i = 0; i < 70; ++i) burst.push_back(relaySeal(host, "x"));
        CHECK(relayOpen(guest, burst.back()) && !relayOpen(guest, burst.front()) && relayOpen(guest, burst[69 - 63]));
    }
    std::cout << "WarriorSpy addresses, UPnP parsing and relay framing passed\n";
}
