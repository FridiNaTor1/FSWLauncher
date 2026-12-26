#pragma once
#include <algorithm>
#include <chrono>
#include <cerrno>
#include <stdexcept>
#include <string>
#include <string_view>
#include "network/net_platform.h"
#ifdef _WIN32
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include "platform/windows_clean.h"
#else
// (POSIX sockets; on the Vita the C library implements them on sceNet, network/vita_net.cpp starts it)
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <poll.h>
#include <unistd.h>
#endif
#include <memory>

namespace fsw::warriorspy {
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

inline void startNetwork() {
    net::start();  // the Vita's SceNet (before any C library address call, or newlib starts it with its own pool)
#ifdef _WIN32
    static struct Winsock {
        Winsock() {
            WSADATA data;
            if (WSAStartup(MAKEWORD(2,2), &data)) throw std::runtime_error("WSAStartup");
        }
        ~Winsock() { WSACleanup(); }
    } winsock;
#endif
}

// Loopback and RFC 1918: a LAN or local server. Players behind the same
// router reach each other on these addresses; UPnP is only tried otherwise.
inline bool privateAddress(uint32_t hostOrder) {
    return hostOrder >> 24 == 127 || hostOrder >> 24 == 10 || hostOrder >> 20 == 0xac1 || hostOrder >> 16 == 0xc0a8;
}

// A literal IPv4 address (as the server reports players). No DNS lookup.
// Unspecified, multicast and broadcast addresses never name a player.
inline sockaddr_in ipv4Address(std::string_view host, unsigned short port) {
    startNetwork();
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    if (host == "localhost") a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    else if (host.empty() || host.size() > 15 || host.find('\0') != host.npos ||
             inet_pton(AF_INET, std::string(host).c_str(), &a.sin_addr) != 1)
        throw std::invalid_argument("Invalid WarriorSpy address");
    const auto ip = ntohl(a.sin_addr.s_addr);
    if (ip >> 24 == 0 || ip >> 28 >= 0xe)
        throw std::invalid_argument("Invalid WarriorSpy address");
    return a;
}

// The server setting (fsw.ini [warriorspy] host): localhost, an IPv4
// address or a DNS name, resolved to its first IPv4 address.
inline bool validHostName(std::string_view host) {
    if (host.empty() || host.size() > 253 || host.front() == '.' || host.front() == '-' || host.back() == '-')
        return false;
    size_t label = 0;
    for (char c : host) {
        if (c == '.') {
            if (!label) return false;
            label = 0;
        } else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-') {
            if (++label > 63) return false;
        } else return false;
    }
    return label != 0 || host.back() == '.';
}
inline sockaddr_in resolveAddress(std::string_view host, unsigned short port) {
    try {
        return ipv4Address(host, port);
    } catch (const std::invalid_argument&) {
        if (!validHostName(host) || host.find_first_not_of("0123456789.") == host.npos)
            throw std::invalid_argument("Invalid WarriorSpy server name");
    }
    startNetwork();
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    addrinfo* found = nullptr;
    if (getaddrinfo(std::string(host).c_str(), nullptr, &hints, &found) || !found)
        throw std::runtime_error("Cannot find the WarriorSpy server");
    sockaddr_in a = *reinterpret_cast<const sockaddr_in*>(found->ai_addr);
    freeaddrinfo(found);
    a.sin_port = htons(port);
    const auto ip = ntohl(a.sin_addr.s_addr);
    if (ip >> 24 == 0 || ip >> 28 >= 0xe) throw std::runtime_error("Cannot find the WarriorSpy server");
    return a;
}
inline std::string addressText(const sockaddr_in& a) {
    char ip[INET_ADDRSTRLEN];
    if (!inet_ntop(AF_INET, &a.sin_addr, ip, sizeof ip)) throw std::runtime_error("Invalid address");
    return ip;
}
inline bool sameEndpoint(const sockaddr_in& a, const sockaddr_in& b) {
    return a.sin_addr.s_addr == b.sin_addr.s_addr && a.sin_port == b.sin_port;
}

// The gameplay path after NAT negotiation (network/link.cpp): direct UDP to
// the partner, or the server's encrypted relay. Socket forwards to it.
struct Link;
class Socket;
void destroyLink(Link* link);
bool linkReady(const Socket& socket, Link& link, int ms);
std::string linkRead(const Socket& socket, Link& link);
void linkWrite(const Socket& socket, Link& link, std::string_view bytes);
// The largest datagram a session may send: what one relay frame carries.
inline constexpr size_t maxDatagram = 1400;
const char* linkRoute(const Link& link);
struct LinkDeleter { void operator()(Link* link) const { destroyLink(link); } };

// A datagram transport that is not a system socket (the Vita's ad-hoc PDP between two handhelds). The co-op
// session (turns, handshake, trade, voice) uses only Socket::ready / read / write, so a Socket built on a path runs
// the same protocol. read() returns one whole datagram and throws std::runtime_error when the partner is gone.
struct DatagramPath {
    virtual ~DatagramPath() = default;
    virtual bool ready(int ms) = 0;
    virtual std::string read() = 0;
    virtual void write(std::string_view datagram) = 0;
};

// The native session owns its negotiated endpoint and socket lifetime.
// This replaces PAL CNetSessionKey (0x22ea28..0x22eb50, a flag and
// address records) and the fixed BOLT socket slots at 0x22ec88.
class Socket {
#ifdef _WIN32
    SOCKET fd = INVALID_SOCKET;
#else
    int fd = -1;
#endif
    std::unique_ptr<Link, LinkDeleter> link;
    std::unique_ptr<DatagramPath> transport;
public:
    explicit Socket(std::unique_ptr<DatagramPath> datagrams) : transport(std::move(datagrams)) {}
    // An unconnected datagram socket on an ephemeral port (NAT negotiation).
    explicit Socket(int type) {
        startNetwork();
        fd = socket(AF_INET, type, 0);
        if (!valid()) throw std::runtime_error("Cannot create WarriorSpy socket");
        sockaddr_in a{};
        a.sin_family = AF_INET;
        if (bind(fd, reinterpret_cast<const sockaddr*>(&a), sizeof a) != 0) {
            closeSocket();
            throw std::runtime_error("Cannot bind WarriorSpy socket");
        }
    }
    Socket(std::string_view address, unsigned short port, int type, unsigned short firstPort = 0)
        : Socket(resolveAddress(address, port), type, firstPort) {}
    Socket(const sockaddr_in& remote, int type, unsigned short firstPort = 0) {
        startNetwork();
        fd = socket(AF_INET, type, 0);
        if (!valid()) throw std::runtime_error("Cannot create WarriorSpy socket");
        if (firstPort) {
            sockaddr_in a{};
            a.sin_family = AF_INET;
            for (unsigned i = 0; i < 100; ++i) {
                a.sin_port = htons(firstPort + i);
                if (bind(fd, reinterpret_cast<const sockaddr*>(&a), sizeof a) == 0) break;
                if (i == 99) {
                    closeSocket();
                    throw std::runtime_error("No free WarriorSpy reporting port");
                }
            }
        }
        if (connect(fd, reinterpret_cast<const sockaddr*>(&remote), sizeof(remote)) != 0) {
            closeSocket();
            throw std::runtime_error("Cannot connect to WarriorSpy");
        }
    }
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;
    ~Socket() {
        link.reset();
        closeSocket();
    }
private:
    bool valid() const {
#ifdef _WIN32
        return fd != INVALID_SOCKET;
#else
        return fd >= 0;
#endif
    }
    void closeSocket() {
        if (!valid()) return;
#ifdef _WIN32
        closesocket(fd);
        fd = INVALID_SOCKET;
#else
        close(fd);
        fd = -1;
#endif
    }
public:
    void attach(Link* path) { link.reset(path); }
    Link* path() const { return link.get(); }
    // "Direct", "UPnP" or "Relay" for a negotiated gameplay socket, else "".
    const char* route() const { return link ? linkRoute(*link) : ""; }
    void connectPeer(const std::string& address, uint16_t port) {
        const auto remote = ipv4Address(address, port);
        if (connect(fd, reinterpret_cast<const sockaddr*>(&remote), sizeof(remote)) != 0)
            throw std::runtime_error("Cannot connect to WarriorSpy peer");
    }
    sockaddr_in remote() const {
        sockaddr_in a{};
#ifdef _WIN32
        int size = sizeof(a);
#else
        socklen_t size = sizeof(a);
#endif
        if (getpeername(fd, reinterpret_cast<sockaddr*>(&a), &size)) throw std::runtime_error("getpeername");
        return a;
    }
    sockaddr_in local() const {
        sockaddr_in a{};
#ifdef _WIN32
        int size = sizeof(a);
#else
        socklen_t size = sizeof(a);
#endif
        if (getsockname(fd, reinterpret_cast<sockaddr*>(&a), &size)) throw std::runtime_error("getsockname");
        return a;
    }
    bool poll(int ms) const {
#ifdef _WIN32
        WSAPOLLFD p{fd, POLLRDNORM, 0};
        return WSAPoll(&p, 1, ms) > 0;
#else
        pollfd p{fd, POLLIN, 0};
        return ::poll(&p, 1, ms) > 0;
#endif
    }
    bool ready(int ms) const {
        if (transport) return transport->ready(ms);
        return link ? linkReady(*this, *link, ms) : poll(ms);
    }
    void write(std::string_view bytes) const {
        if (transport) return transport->write(bytes);
        if (link) return linkWrite(*this, *link, bytes);
        while (!bytes.empty()) {
#ifdef MSG_NOSIGNAL
            constexpr int flags = MSG_NOSIGNAL;
#else
            constexpr int flags = 0;
#endif
            auto n = send(fd, bytes.data(), static_cast<int>(bytes.size()), flags);
            if (n <= 0) throw std::runtime_error("WarriorSpy send failed");
            bytes.remove_prefix(n);
        }
    }
    // A datagram the session can do without (voice, headset poses). If it cannot be sent, it is lost, as on the wire:
    // it never ends the session. A lost connection shows at the next turn or handshake packet.
    void writeOptional(std::string_view bytes) const {
        if (bytes.size() > maxDatagram) return;
        try {
            write(bytes);
        } catch (const std::runtime_error&) {
        }
    }
    std::string read(bool negotiating = false) const {
        if (transport) return transport->read();
        if (link) return linkRead(*this, *link);
        char buf[8192];
        auto n = recv(fd, buf, sizeof(buf), 0);
        // A connected UDP socket can see an ICMP refusal while the other
        // player is still switching from the NAT service to our address.
#ifdef _WIN32
        if (negotiating && n < 0 && WSAGetLastError() == WSAECONNRESET) return {};
#else
        if (negotiating && n < 0 && errno == ECONNREFUSED) return {};
#endif
        if (n <= 0) throw std::runtime_error("WarriorSpy connection lost");
        return {buf, static_cast<size_t>(n)};
    }
    // Unconnected datagrams. A send failure is a lost packet, as on the wire.
    void sendTo(const sockaddr_in& to, std::string_view bytes) const {
        sendto(fd, bytes.data(), static_cast<int>(bytes.size()), 0,
               reinterpret_cast<const sockaddr*>(&to), sizeof to);
    }
    // An empty result is no packet (including ICMP refusals of earlier sends).
    std::string receiveFrom(sockaddr_in& from) const {
        char buf[2048];
#ifdef _WIN32
        int size = sizeof(from);
#else
        socklen_t size = sizeof(from);
#endif
        from = {};
        auto n = recvfrom(fd, buf, sizeof(buf), 0, reinterpret_cast<sockaddr*>(&from), &size);
        if (n <= 0 || from.sin_family != AF_INET) return {};
        return {buf, static_cast<size_t>(n)};
    }
};
}
