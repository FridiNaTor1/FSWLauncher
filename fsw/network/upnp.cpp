#include "network/upnp.h"
#include <cstdlib>
#include <cstring>
#ifndef _WIN32
#include <fcntl.h>
#endif
#include "dev_switch.h"

namespace fsw::warriorspy {
namespace upnp {
namespace {
std::string lower(std::string_view text) {
    std::string out(text);
    for (char& c : out) if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return out;
}
// The text of the first <tag>...</tag> in `xml` from `from`, else empty.
std::string element(std::string_view xml, std::string_view tag, size_t from = 0, size_t* end = nullptr) {
    const std::string open = "<" + std::string(tag) + ">", close = "</" + std::string(tag) + ">";
    const auto a = xml.find(open, from);
    if (a == xml.npos) return {};
    const auto b = xml.find(close, a + open.size());
    if (b == xml.npos) return {};
    if (end) *end = b + close.size();
    auto text = xml.substr(a + open.size(), b - a - open.size());
    while (!text.empty() && (text.front() == ' ' || text.front() == '\n' || text.front() == '\r' || text.front() == '\t'))
        text.remove_prefix(1);
    while (!text.empty() && (text.back() == ' ' || text.back() == '\n' || text.back() == '\r' || text.back() == '\t'))
        text.remove_suffix(1);
    return std::string(text);
}
}

std::optional<Url> parseUrl(std::string_view url) {
    if (lower(url.substr(0, 7)) != "http://") return std::nullopt;
    url.remove_prefix(7);
    Url out;
    const auto slash = url.find('/');
    auto authority = url.substr(0, slash);
    out.path = slash == url.npos ? "/" : std::string(url.substr(slash));
    const auto colon = authority.find(':');
    out.host = std::string(authority.substr(0, colon));
    if (colon != authority.npos) {
        const auto digits = authority.substr(colon + 1);
        if (digits.empty() || digits.size() > 5 || digits.find_first_not_of("0123456789") != digits.npos) return std::nullopt;
        const auto port = std::atoi(std::string(digits).c_str());
        if (port <= 0 || port > 65535) return std::nullopt;
        out.port = uint16_t(port);
    }
    if (out.path.find_first_of(" \r\n") != out.path.npos) return std::nullopt;
    try {
        // Gateways are on the LAN: never follow a reply to another network.
        if (!privateAddress(ntohl(ipv4Address(out.host, out.port).sin_addr.s_addr))) return std::nullopt;
    } catch (const std::invalid_argument&) {
        return std::nullopt;
    }
    return out;
}

std::string location(std::string_view reply) {
    size_t at = 0;
    while (at < reply.size()) {
        auto end = reply.find("\r\n", at);
        if (end == reply.npos) end = reply.size();
        const auto line = reply.substr(at, end - at);
        if (lower(line.substr(0, 9)) == "location:") {
            auto value = line.substr(9);
            while (!value.empty() && value.front() == ' ') value.remove_prefix(1);
            while (!value.empty() && value.back() == ' ') value.remove_suffix(1);
            return std::string(value);
        }
        at = end + 2;
    }
    return {};
}

std::optional<std::pair<std::string, std::string>> controlService(std::string_view xml) {
    for (const char* kind : {"WANIPConnection:2", "WANIPConnection:1", "WANPPPConnection:1"}) {
        const std::string type = std::string("urn:schemas-upnp-org:service:") + kind;
        size_t at = 0;
        while (at < xml.size()) {
            size_t end = 0;
            const auto service = element(xml, "service", at, &end);
            if (!end) break;
            if (element(service, "serviceType") == type) {
                auto control = element(service, "controlURL");
                if (!control.empty()) return std::pair{type, control};
            }
            at = end;
        }
    }
    return std::nullopt;
}

std::string soap(std::string_view service, std::string_view action, std::string_view arguments) {
    return "<?xml version=\"1.0\"?>\r\n<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
           "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body><u:" + std::string(action) +
           " xmlns:u=\"" + std::string(service) + "\">" + std::string(arguments) + "</u:" + std::string(action) +
           "></s:Body></s:Envelope>\r\n";
}
}

namespace {
using Deadline = Clock::time_point;
int remaining(Deadline deadline) {
    return int(std::max<long long>(0, std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count()));
}
#ifdef _WIN32
using Handle = SOCKET;
constexpr Handle invalid = INVALID_SOCKET;
void closeHandle(Handle h) { closesocket(h); }
bool pollFor(Handle h, short events, int ms) {
    WSAPOLLFD p{h, events, 0};
    return WSAPoll(&p, 1, ms) > 0;
}
#else
using Handle = int;
constexpr Handle invalid = -1;
void closeHandle(Handle h) { close(h); }
bool pollFor(Handle h, short events, int ms) {
    pollfd p{h, events, 0};
    return ::poll(&p, 1, ms) > 0;
}
#endif
struct Owned {
    Handle h = invalid;
    ~Owned() { if (h != invalid) closeHandle(h); }
};
// One HTTP/1.1 exchange with Connection: close and a deadline. Returns the
// status code and body, or 0 on any failure. Replies are capped at 64 KiB.
int http(const sockaddr_in& to, const std::string& request, Deadline deadline, std::string* body, sockaddr_in* local = nullptr) {
    Owned s;
    s.h = socket(AF_INET, SOCK_STREAM, 0);
    if (s.h == invalid) return 0;
#ifdef _WIN32
    u_long nonblocking = 1;
    ioctlsocket(s.h, FIONBIO, &nonblocking);
#else
    fcntl(s.h, F_SETFL, fcntl(s.h, F_GETFL) | O_NONBLOCK);
#endif
    connect(s.h, reinterpret_cast<const sockaddr*>(&to), sizeof to);
    if (!pollFor(s.h, POLLOUT, remaining(deadline))) return 0;
    int error = 0;
#ifdef _WIN32
    int size = sizeof error;
    getsockopt(s.h, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &size);
#else
    socklen_t size = sizeof error;
    getsockopt(s.h, SOL_SOCKET, SO_ERROR, &error, &size);
#endif
    if (error) return 0;
    if (local) {
#ifdef _WIN32
        int length = sizeof *local;
#else
        socklen_t length = sizeof *local;
#endif
        getsockname(s.h, reinterpret_cast<sockaddr*>(local), &length);
    }
    std::string_view out = request;
    while (!out.empty()) {
        if (!pollFor(s.h, POLLOUT, remaining(deadline))) return 0;
        const auto n = send(s.h, out.data(), int(out.size()), 0);
        if (n <= 0) return 0;
        out.remove_prefix(size_t(n));
    }
    std::string reply;
    char buf[4096];
    while (reply.size() < 65536) {
        if (!pollFor(s.h, POLLIN, remaining(deadline))) return 0;
        const auto n = recv(s.h, buf, sizeof buf, 0);
        if (n < 0) return 0;
        if (n == 0) break;
        reply.append(buf, size_t(n));
    }
    if (!reply.starts_with("HTTP/1.") || reply.size() < 12) return 0;
    const auto split = reply.find("\r\n\r\n");
    if (body) *body = split == reply.npos ? std::string() : reply.substr(split + 4);
    return std::atoi(reply.substr(9, 3).c_str());
}
std::string hostHeader(const sockaddr_in& to) {
    return addressText(to) + ":" + std::to_string(ntohs(to.sin_port));
}
int action(const sockaddr_in& control, const std::string& path, const std::string& service,
           const char* name, const std::string& arguments, Deadline deadline, std::string* body = nullptr) {
    const auto xml = upnp::soap(service, name, arguments);
    const std::string request = "POST " + path + " HTTP/1.1\r\nHost: " + hostHeader(control) +
        "\r\nContent-Type: text/xml; charset=\"utf-8\"\r\nSOAPAction: \"" + service + "#" + name +
        "\"\r\nContent-Length: " + std::to_string(xml.size()) + "\r\nConnection: close\r\n\r\n" + xml;
    return http(control, request, deadline, body);
}
std::string mappingKey(uint16_t port) {
    return "<NewRemoteHost></NewRemoteHost><NewExternalPort>" + std::to_string(port) +
           "</NewExternalPort><NewProtocol>UDP</NewProtocol>";
}
// SSDP search target: the standard multicast group, or a unicast address in
// FSW_UPNP_SSDP=ip:port (tests run a gateway double on a private network).
sockaddr_in searchTarget() {
    if (const char* text = fsw::DevSwitch("FSW_UPNP_SSDP")) {
        std::string_view value(text);
        const auto colon = value.rfind(':');
        if (colon != value.npos) {
            try {
                return ipv4Address(value.substr(0, colon), uint16_t(std::atoi(std::string(value.substr(colon + 1)).c_str())));
            } catch (const std::invalid_argument&) {}
        }
    }
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(1900);
    inet_pton(AF_INET, "239.255.255.250", &a.sin_addr);
    return a;
}
}

std::unique_ptr<PortMapping> PortMapping::open(const sockaddr_in& lan, std::chrono::milliseconds budget) try {
    const auto deadline = Clock::now() + budget;
    startNetwork();
    Socket search(SOCK_DGRAM);
    const auto target = searchTarget();
    const std::string request = "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\n"
                                "MX: 1\r\nST: urn:schemas-upnp-org:device:InternetGatewayDevice:1\r\n\r\n";
    search.sendTo(target, request);
    // Search answers name the description; the first usable gateway wins.
    while (search.poll(remaining(deadline))) {
        sockaddr_in from{};
        const auto reply = search.receiveFrom(from);
        const auto url = upnp::parseUrl(upnp::location(reply));
        if (!url) continue;
        const auto at = ipv4Address(url->host, url->port);
        if (at.sin_addr.s_addr != from.sin_addr.s_addr) continue;
        std::string description;
        sockaddr_in local{};
        const std::string get = "GET " + url->path + " HTTP/1.1\r\nHost: " + hostHeader(at) + "\r\nConnection: close\r\n\r\n";
        if (http(at, get, deadline, &description, &local) != 200) continue;
        const auto found = upnp::controlService(description);
        if (!found) continue;
        std::unique_ptr<PortMapping> mapping(new PortMapping);
        mapping->service = found->first;
        mapping->control = at;
        mapping->path = found->second;
        if (!mapping->path.starts_with('/')) {
            const auto absolute = upnp::parseUrl(mapping->path);
            if (!absolute) continue;
            mapping->control = ipv4Address(absolute->host, absolute->port);
            if (mapping->control.sin_addr.s_addr != at.sin_addr.s_addr) continue;
            mapping->path = absolute->path;
        }
        // Our address as the gateway sees it: the interface that reached it.
        const auto client = local.sin_addr.s_addr ? local.sin_addr : lan.sin_addr;
        sockaddr_in inside{};
        inside.sin_addr = client;
        const auto port = ntohs(lan.sin_port);
        // Leave any existing mapping of this port alone, ours or not.
        if (action(mapping->control, mapping->path, mapping->service, "GetSpecificPortMappingEntry",
                   mappingKey(port), deadline) == 200)
            return nullptr;
        const auto arguments = mappingKey(port) + "<NewInternalPort>" + std::to_string(port) +
            "</NewInternalPort><NewInternalClient>" + addressText(inside) +
            "</NewInternalClient><NewEnabled>1</NewEnabled><NewPortMappingDescription>FSW co-op"
            "</NewPortMappingDescription><NewLeaseDuration>" + std::to_string(leaseSeconds) + "</NewLeaseDuration>";
        if (action(mapping->control, mapping->path, mapping->service, "AddPortMapping", arguments, deadline) != 200)
            return nullptr;
        mapping->external = port;
        return mapping;
    }
    return nullptr;
} catch (const std::exception&) {
    return nullptr;
}

PortMapping::~PortMapping() {
    if (!external) return;
    action(control, path, service, "DeletePortMapping", mappingKey(external), Clock::now() + 1s);
}
}
