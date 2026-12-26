#include "network/where.h"
#include "network/account.h"
#include "network/socket.h"
#include <mutex>
#include <optional>

namespace fsw::warriorspy {
namespace {
std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return out;
}

std::vector<std::string_view> words(std::string_view text) {
    std::vector<std::string_view> out;
    while (!text.empty()) {
        const size_t end = std::min(text.find(' '), text.size());
        if (end) out.push_back(text.substr(0, end));
        text.remove_prefix(std::min(end + 1, text.size()));
    }
    return out;
}

std::optional<Service> serviceNamed(std::string_view name) {
    if (name == "account") return Service::Account;
    if (name == "chat") return Service::Chat;
    if (name == "list") return Service::List;
    if (name == "reports") return Service::Master;
    if (name == "nat") return Service::NatNeg;
    return std::nullopt;
}

struct Known {
    Places places;
    bool answered = false;
    Clock::time_point asked{};
};
constexpr auto askAgain = 5min;
std::mutex mutex;
std::map<std::string, Known, std::less<>> known;  // by the server's name
}

bool mayMoveTo(std::string_view host, std::string_view other) {
    const std::string own = lower(host), to = lower(other);
    if (own.empty() || !validHostName(to)) return false;
    return to == own || (to.size() > own.size() + 1 && to.ends_with("." + own));
}

Places parsePlaces(std::string_view host, const std::vector<std::string>& fields) {
    Places out;
    for (const auto& field : fields) {
        const auto part = words(field);
        if (part.size() < 3) continue;
        const auto service = serviceNamed(part[0]);
        unsigned port = 0;
        for (char c : part[2]) port = c >= '0' && c <= '9' && port < 65536 ? port * 10 + unsigned(c - '0') : 65536;
        if (!service || out.contains(*service) || !port || port > 65535 || !mayMoveTo(host, part[1])) continue;
        Place place{lower(part[1]), static_cast<unsigned short>(port), {}};
        bool good = true;
        for (size_t i = 3; i < part.size(); ++i) {
            if (*service != Service::Account || !part[i].starts_with("key=")) continue;
            place.key = lower(part[i].substr(4));
            good = place.key.size() == 64 && place.key.find_first_not_of("0123456789abcdef") == std::string::npos;
        }
        if (good) out.emplace(*service, std::move(place));
    }
    return out;
}

void askPlaces(const std::string& server, std::string_view host, std::string_view game) {
    const auto name = lower(host);
    {
        std::lock_guard lock(mutex);
        auto& entry = known[name];
        const auto now = Clock::now();
        if (entry.answered || (entry.asked != Clock::time_point{} && now - entry.asked < askAgain)) return;
        entry.asked = now;
    }
    try {
        const auto fields = placesRequest(server, host, game);
        std::lock_guard lock(mutex);
        auto& entry = known[name];
        entry.answered = true;
        entry.places = parsePlaces(host, fields);
    } catch (const std::exception&) {
        // where they always were
    }
}

Place knownPlace(Service service, std::string_view host) {
    std::lock_guard lock(mutex);
    if (const auto entry = known.find(lower(host)); entry != known.end())
        if (const auto place = entry->second.places.find(service); place != entry->second.places.end())
            return place->second;
    return {std::string(host), port(service), {}};
}

Endpoint endpoint(Service service, std::string_view host, const std::string& server) {
    const auto place = knownPlace(service, host);
    if (place.host != host) try {
        return {addressText(resolveAddress(place.host, 0)), place.port};
    } catch (const std::exception&) {
        return {server, port(service)};
    }
    return {server, place.port};
}
}
