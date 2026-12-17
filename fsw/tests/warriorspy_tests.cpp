#include "network/warriorspy.h"
#include "network/account.h"
#include "network/nat.h"
#include "network/link.h"
#include "network/upnp.h"
#include <iostream>
using namespace fsw::warriorspy;
using namespace std::string_view_literals;
#define CHECK(x) do { if (!(x)) { std::cerr << "Failed " #x "\n"; return 1; } } while (0)
int main() {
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
    CHECK(pinnedKey(defaultHost) == defaultKey && pinnedKey("WarriorSpy.Fridinator.FO") == defaultKey);
    CHECK(pinnedKey("127.0.0.1") == serverKey);
    serverKey.clear();
    CHECK(pinnedKey("127.0.0.1").empty());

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
