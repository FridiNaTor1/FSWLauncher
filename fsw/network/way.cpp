#include "network/way.h"
#include "network/icmp.h"
#include "network/lobby.h"
#include "network/socket.h"
#include "network/warriorspy.h"

#include <algorithm>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

namespace fsw::warriorspy {
std::u16string marked(Quality::Kind kind, std::u16string_view word, std::u16string_view unknown) {
    switch (kind) {
    case Quality::Kind::Sure: return std::u16string(word);
    case Quality::Kind::AtLeast: return std::u16string(word) + u"+";
    case Quality::Kind::Likely: return u"~" + std::u16string(word);
    case Quality::Kind::Unknown: break;
    }
    return std::u16string(unknown);
}

Quality judge(const Way& way, const Limits& limits) {
    using Kind = Quality::Kind;
    if (way.player <= 0 || way.host <= 0) return {};
    const int longest = way.player + way.host;  // exactly this over the relay, which is where the server is
    const int shortest = std::max(0, std::abs(way.player - way.host) - slowAnswer);
    const int worst = placeOf(longest, limits);
    if (placeOf(shortest, limits) == worst) return {Kind::Sure, worst};
    // An answer that cannot be is somebody else's, or not of this moment.
    if (way.router > 0 && way.router >= shortest - slowAnswer && way.router <= longest + slowAnswer) {
        const int place = placeOf(std::clamp(way.router, shortest, longest), limits);
        return {place == worst ? Kind::Sure : Kind::Likely, place};
    }
    if (worst == int(limits.size())) return {};
    return {Kind::AtLeast, worst};
}

namespace {
constexpr auto kept = 5min;         // how long a measured way counts
constexpr auto again = 15s;         // after a failure
constexpr auto seenFor = 2s;        // a line is on the screen until this long after it was drawn
constexpr size_t mostAtOnce = 16;   // routers
constexpr size_t mostKnown = 1024;
constexpr int questions = 5, rounds = 3;

struct Router {
    Clock::time_point seen{}, asked{};
    int ms = 0;
};
// The workers may outlive every menu: never destroyed.
struct Ways {
    std::mutex mutex;
    std::string server;  // where, of the game's own way
    Clock::time_point measured{}, tried{};
    int own = 0;
    bool measuring = false, pinging = false, refused = false, relay = false;
    std::map<std::string, Router> routers;
};
Ways& ways() {
    static auto* all = new Ways;
    return *all;
}

int milliseconds(Clock::duration d) {
    return std::max(1, int(std::chrono::ceil<std::chrono::milliseconds>(d).count()));
}

// The shortest time of an answer to "is the service there?", 0 without one
int askServer(const std::string& address, unsigned short at, const std::string& request) {
    int shortest = 0, lost = 0;
    std::unique_ptr<Socket> socket;
    for (int i = 0; i < questions && lost < 3; ++i) {
        try {
            // An answer doesn't say to which question it belongs: a new socket after one that got lost.
            if (!socket) socket = std::make_unique<Socket>(address, at, SOCK_DGRAM);
            const auto start = Clock::now();
            socket->write(request);
            bool answered = false;
            while (!answered) {
                const auto left = std::chrono::ceil<std::chrono::milliseconds>(start + 1s - Clock::now()).count();
                if (left <= 0 || !socket->ready(int(left))) break;
                answered = socket->read().starts_with("\xfe\xfd\x09");
            }
            if (!answered) throw std::runtime_error("No answer");
            const int ms = milliseconds(Clock::now() - start);
            shortest = shortest ? std::min(shortest, ms) : ms;
        } catch (const std::exception&) {
            socket.reset();
            ++lost;
        }
        std::this_thread::sleep_for(50ms);
    }
    return shortest;
}

// Some routers at a time, until every one on the screen was asked. With the pause, no more than 16 pings a second.
void askRouters() {
    Ways& all = ways();
    const auto echo = icmp::open();
    std::unique_lock lock(all.mutex);
    all.refused = !echo;
    while (echo) {
        const auto now = Clock::now();
        std::vector<std::string> names;
        std::vector<sockaddr_in> addresses;
        for (auto& [name, router] : all.routers) {
            if (names.size() == mostAtOnce) break;
            if (now - router.seen > seenFor || (router.asked != Clock::time_point{} && now - router.asked < kept)) continue;
            router.asked = now;
            names.push_back(name);
            addresses.push_back(ipv4Address(name, 0));
        }
        if (names.empty()) break;
        lock.unlock();
        std::vector<int> shortest(names.size());
        for (int i = 0; i < rounds; ++i) {
            const auto next = Clock::now() + 1s;
            const auto times = echo->round(addresses, 1s);
            for (size_t k = 0; k < names.size(); ++k)
                if (times[k] && (!shortest[k] || times[k] < shortest[k])) shortest[k] = times[k];
            std::this_thread::sleep_until(next);
        }
        lock.lock();
        for (size_t k = 0; k < names.size(); ++k) all.routers[names[k]].ms = shortest[k];
    }
    all.pinging = false;
}
}

void measureOwnWay(const std::string& address, unsigned short at, std::string_view title) {
    Ways& all = ways();
    const std::string server = address + ":" + std::to_string(at);
    std::lock_guard lock(all.mutex);
    const auto now = Clock::now();
    if (all.server != server) {
        all.server = server;
        all.own = 0;
        all.tried = {};
    }
    if (all.measuring || (all.own && now - all.measured < kept) || (all.tried != Clock::time_point{} && now - all.tried < again))
        return;
    all.tried = now;
    all.measuring = true;
    try {
        std::thread([server, address, at, request = AvailabilityCheck(title).request] {
            const int ms = askServer(address, at, request);
            Ways& all = ways();
            std::lock_guard lock(all.mutex);
            all.measuring = false;
            if (!ms || all.server != server) return;
            all.own = ms;
            all.measured = Clock::now();
        }).detach();
    } catch (const std::exception&) {  // no thread left: unknown for now
        all.measuring = false;
    }
}

int ownWay() {
    Ways& all = ways();
    std::lock_guard lock(all.mutex);
    return all.own;
}

void connectedOver(bool relay) {
    Ways& all = ways();
    std::lock_guard lock(all.mutex);
    all.relay = relay;
}

Quality qualityOf(const coop::Game& game) {
    return qualityOf(game.address, game.pingMs, game.hostPing);
}

Quality qualityOf(const std::string& address, int pingMs, int hostPing) {
    if (pingMs > 0) return {Quality::Kind::Sure, placeOf(pingMs)};
    Ways& all = ways();
    std::lock_guard lock(all.mutex);
    Way way{all.own, hostPing, 0};
    if (!pingRouters || all.relay || all.refused || !hostPing || judge(way).kind == Quality::Kind::Sure)
        return judge(way);
    const auto now = Clock::now();
    if (all.routers.size() >= mostKnown && !all.routers.contains(address))
        std::erase_if(all.routers, [&](const auto& one) { return now - one.second.seen > kept; });
    if (all.routers.size() >= mostKnown && !all.routers.contains(address)) return judge(way);
    Router& router = all.routers[address];
    router.seen = now;
    if (!all.pinging && (router.asked == Clock::time_point{} || now - router.asked >= kept)) {
        try {
            std::thread(askRouters).detach();
            all.pinging = true;
        } catch (const std::exception&) {
        }
    }
    way.router = router.ms;
    return judge(way);
}
}
