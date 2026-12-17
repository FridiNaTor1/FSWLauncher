#pragma once
// Best-effort UPnP port mapping on the host's router (Internet Gateway
// Device, WANIPConnection / WANPPPConnection) before NAT punching. Only
// LAN gateways are contacted, only expiring leases are requested, existing
// mappings are never replaced, and the mapping is removed again when the
// session ends.
#include "network/socket.h"
#include <memory>
#include <optional>

namespace fsw::warriorspy {
class PortMapping {
public:
    // Forward UDP `port` on the gateway to `lan` (our LAN address and the
    // same port). Null when no gateway answers in time or it refuses.
    static std::unique_ptr<PortMapping> open(const sockaddr_in& lan, std::chrono::milliseconds budget);
    ~PortMapping();
    PortMapping(const PortMapping&) = delete;
    PortMapping& operator=(const PortMapping&) = delete;
    uint16_t external = 0;
    static constexpr unsigned leaseSeconds = 1200;
private:
    PortMapping() = default;
    sockaddr_in control{};
    std::string path, service;
};
// Request and parsing pieces, exposed for the unit tests.
namespace upnp {
struct Url { std::string host; uint16_t port = 80; std::string path; };
std::optional<Url> parseUrl(std::string_view url);
std::string location(std::string_view ssdpReply);
// The WAN connection service type and its control URL in a description.
std::optional<std::pair<std::string, std::string>> controlService(std::string_view description);
std::string soap(std::string_view service, std::string_view action, std::string_view arguments);
}
}
