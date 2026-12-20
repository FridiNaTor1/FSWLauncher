#include "network/warriorspy.h"
#include "network/socket.h"
#include <array>
#include <cstdlib>

namespace fsw::warriorspy {
// GSIStartAvailableCheckA 0x326360. The four reserved bytes are zero-initialised.
AvailabilityCheck::AvailabilityCheck(std::string_view game) : request(5, '\0') {
    if (game.empty() || game.size() > 58 || game.find('\0') != game.npos)
        throw std::invalid_argument("Invalid WarriorSpy title");
    request[0] = 9;
    request.append(game).push_back('\0');
}

// 0x326450, 0x326520. The connected datagram socket filters by source IP and port.
void AvailabilityCheck::receive(std::string_view packet) {
    if (result != Availability::Waiting || packet.size() < 7 || !packet.starts_with("\xfe\xfd\x09")) return;
    result = packet[6] & 1 ? Availability::Disabled :
             packet[6] & 2 ? Availability::Maintenance : Availability::Available;
}

bool AvailabilityCheck::sendDue(uint32_t now) {
    if (result != Availability::Waiting || (sends && now - lastSend <= 2000)) return false;
    if (sends == 2) {
        result = Availability::Available; // SDK falls through to Peer when the probe times out.
        return false;
    }
    lastSend = now;
    ++sends;
    return true;
}

unsigned short port(Service service) {
    static const std::array<unsigned short, 5> ports = [] {
        std::array<unsigned short, 5> p{27900, 27901, 29901, 6667, 28910};
        const char* env = std::getenv("FSW_WARRIORSPY_PORTS");
        std::string_view text = env ? env : "";
        for (size_t i = 0; i < p.size() && !text.empty(); ++i) {
            const size_t comma = std::min(text.find(','), text.size());
            unsigned value = 0;
            bool digits = comma > 0;
            for (char c : text.substr(0, comma)) {
                if (c < '0' || c > '9' || value > 65535) digits = false;
                else value = value * 10 + unsigned(c - '0');
            }
            if (digits && value > 0 && value < 65536) p[i] = static_cast<unsigned short>(value);
            text.remove_prefix(std::min(comma + 1, text.size()));
        }
        return p;
    }();
    return ports[static_cast<size_t>(service)];
}

Availability available(std::string_view address, std::string_view game) {
    AvailabilityCheck check(game);
    try {
        Socket socket(address, port(Service::Master), SOCK_DGRAM);
        const auto start = Clock::now();
        while (check.result == Availability::Waiting) {
            if (check.sendDue(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-start).count()))
                socket.write(check.request);
            if (check.result == Availability::Waiting && socket.ready(10)) check.receive(socket.read());
        }
    } catch (const std::runtime_error&) {
        return Availability::Available; // As for failed socket creation in GSIAvailableCheckThink.
    }
    return check.result;
}
}
