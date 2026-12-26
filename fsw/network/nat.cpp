#include "network/nat.h"
#include "dev_switch.h"
#include "network/link.h"
#include "network/upnp.h"
#include "network/warriorspy.h"
#include "network/way.h"
#include <array>
#include <cstdio>
#include <cstdlib>

namespace fsw::warriorspy {
// A server reached through a host alias (for example an Android emulator's
// gateway) can see a player on its own loopback interface. That endpoint is
// local to the server, not to the guest. Retain the negotiated UDP port.
std::string peerAddress(const std::string& server, const std::string& reported) {
    const auto loopback = [](const std::string& ip) {
        return (ntohl(ipv4Address(ip, 0).sin_addr.s_addr) >> 24) == 127;
    };
    return loopback(reported) && !loopback(server) ? server : reported;
}

// NNBeginNegotiationWithSocket 0x329ae0. Type 0 uses the gameplay socket,
// types 1 and 2 use a second socket. Both NAT services live at the server.
// On the internet the host first asks its router for a UPnP mapping. When
// punching fails (symmetric or carrier-grade NAT), or the partner reports
// that it failed, both join the server's encrypted relay (network/link.h).
std::unique_ptr<Socket> negotiateUdp(const std::string& address, const std::string& game,
                                     const std::string& cookie, bool hosting, unsigned short at,
                                     const std::function<void()>& askAgain) {
    auto play = std::make_unique<Socket>(SOCK_DGRAM);
    Socket control(address, at, SOCK_DGRAM);
    auto link = std::make_unique<Link>();
    link->server = ipv4Address(address, at);
    link->game = game;
    link->cookie = cookie;
    link->hosting = hosting;
    // The LAN address of the gameplay socket: the interface that reaches
    // the server, with the gameplay port. Players behind one router use it.
    auto local = control.local();
    local.sin_port = play->local().sin_port;
    const bool internet = !privateAddress(ntohl(link->server.sin_addr.s_addr));
    const char* force = fsw::DevSwitch("FSW_WARRIORSPY_RELAY");  // dev: skip punching
    const bool forceRelay = force && std::string_view(force) == "1";
    std::string mapped;
    if (hosting && internet && upnpEnabled && !forceRelay) {
        link->mapping = PortMapping::open(local, 2s);
        if (link->mapping) {
            const auto port = link->mapping->external;
            mapped = header(char(MappedPort), cookie) + char(hosting) + char(0) + char(port >> 8) + char(port & 255) +
                     game + '\0';
        }
    }
    // The answer to INIT 1 is where the partner is. The server says it once to each INIT 1, and it can be lost: so that one is
    // repeated until then, acknowledged or not. So is the guest's word to the host, which may never have heard of it.
    std::array<bool,3> ack{};
    const auto start = Clock::now();
    auto retry = start, wordRetry = start + 2s;
    std::chrono::milliseconds gap = 500ms, wordGap = 4s;
    std::string target;
    while (Clock::now() < start + 60s && target.empty()) {
        if (askAgain && Clock::now() >= wordRetry && wordGap <= 16s) {
            askAgain();
            wordRetry += wordGap;
            wordGap *= 2;
        }
        if (Clock::now() >= retry) {
            if (Clock::now() - start > 15s && !ack[0] && !ack[1] && !ack[2]) break;  // no server
            if (!mapped.empty() && !ack[0]) play->sendTo(link->server, mapped);
            for (int i = 0; i < 3; ++i) {
                if (ack[i] && i != 1) continue;
                auto request = header(0, cookie) + char(i) + char(hosting) + char(1);
                request.append(reinterpret_cast<const char*>(&local.sin_addr), 4);
                request.append(reinterpret_cast<const char*>(&local.sin_port), 2);
                if (i != 2) request[19] = request[20] = 0;
                if (i == 0) play->sendTo(link->server, request + game + '\0');
                else control.write(request + game + '\0');
            }
            retry = Clock::now() + gap;
            if (Clock::now() - start > 2s) gap = std::min(gap * 3 / 2, 4000ms);
        }
        for (auto* sock : {play.get(), &control}) {
            if (!sock->poll(5)) continue;
            std::string packet;
            if (sock == play.get()) {
                sockaddr_in from{};
                packet = play->receiveFrom(from);
                if (!sameEndpoint(from, link->server)) continue;
            } else packet = control.read(true);
            if (packet.size() >= 21 && packet.starts_with(header(1, cookie)) && uint8_t(packet[12]) < 3)
                ack[uint8_t(packet[12])] = true;
            if (packet.size() >= 21 && packet.starts_with(header(2, cookie))) {
                packet[7] = 3;
                control.write(packet.substr(0,21));
            }
            if (packet.size() >= 20 && packet.starts_with(header(5, cookie)) && !packet[19]) {
                target = packet.substr(12,6);
                control.write(header(6, cookie) + char(0) + char(hosting) + std::string(7,0));
            }
        }
    }
    if (target.empty()) throw std::runtime_error("WarriorSpy negotiation timed out");
    char ip[INET_ADDRSTRLEN];
    if (!inet_ntop(AF_INET, target.data(), ip, sizeof ip)) throw std::runtime_error("Invalid peer");
    link->peer = ipv4Address(peerAddress(address, ip), (uint8_t(target[4]) << 8) | uint8_t(target[5]));

    // 0x329960, 0x32a020. Each side reports whether it saw the other's ping.
    // A relay offer from the server means the partner gave up on punching.
    bool seen = false;
    static const bool trace = std::getenv("FSW_NAT_TRACE");  // dev: print the punching exchange
    if (trace) std::fprintf(stderr, "punch: peer %s:%u local %s:%u\n", addressText(link->peer).c_str(), ntohs(link->peer.sin_port), addressText(local).c_str(), ntohs(local.sin_port));
    for (int i = 0; i < 20 && !forceRelay && !link->requesting; ++i) {
        play->sendTo(link->peer, header(7, cookie) + target + char(seen) + char(0));
        const auto until = Clock::now() + 700ms;
        std::string ping;
        while (Clock::now() < until && ping.empty() && !link->requesting) {
            auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(until - Clock::now()).count();
            if (ms <= 0 || !play->poll(int(ms))) break;
            sockaddr_in from{};
            auto packet = play->receiveFrom(from);
            if (trace) std::fprintf(stderr, "punch: %u bytes from %s:%u\n", unsigned(packet.size()), addressText(from).c_str(), ntohs(from.sin_port));
            if (sameEndpoint(from, link->server)) serverPacket(*play, *link, packet, Clock::now());
            else if (from.sin_addr.s_addr == link->peer.sin_addr.s_addr &&
                     packet.size() == 20 && packet.starts_with(header(7, cookie))) {
                // A NAT can give the partner's punching flow another port
                // than its flow to the server (conntrack clashes, symmetric
                // mappings). Its ping carries our cookie: answer that port.
                link->peer = from;
                ping = std::move(packet);
            } else if (sameEndpoint(from, link->peer)) ping = std::move(packet);
        }
        if (ping.size() != 20 || !ping.starts_with(header(7, cookie))) continue;
        if (ping[18]) {
            if (!seen) play->sendTo(link->peer, header(7, cookie) + target + char(1) + char(1));
            link->upnp = bool(link->mapping);
            connectedOver(false);
            play->attach(link.release());
            return play;
        }
        seen = true;
    }
    // Relay: the request repeats every 500 ms until the server pairs both
    // players (or 10 s pass). Late direct pings are ignored from here on.
    requestRelay(*play, *link, Clock::now());
    while (!relayActive(*link)) {
        const auto now = Clock::now();
        if (now >= link->requestDeadline) throw std::runtime_error("WarriorSpy peer did not respond");
        requestRelay(*play, *link, now);
        if (!play->poll(50)) continue;
        sockaddr_in from{};
        auto packet = play->receiveFrom(from);
        if (sameEndpoint(from, link->server)) serverPacket(*play, *link, packet, Clock::now());
    }
    play->attach(link.release());
    return play;
}
}
