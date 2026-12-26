#include "network/adhoc_radio.h"

#include <algorithm>
#include <condition_variable>
#include <cstdlib>
#include <deque>
#include <map>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>
#if !defined(__vita__) && !defined(_WIN32)
#include <arpa/inet.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#include "dev_switch.h"

namespace fsw::adhoc {
using namespace std::chrono_literals;

std::string Format(Address a) {
    return std::to_string(a.ip >> 24) + '.' + std::to_string((a.ip >> 16) & 255) + '.' +
           std::to_string((a.ip >> 8) & 255) + '.' + std::to_string(a.ip & 255);
}

std::optional<Address> Parse(std::string_view text) {
    uint32_t ip = 0;
    for (int part = 0; part < 4; ++part) {
        if (text.empty() || text.front() < '0' || text.front() > '9') return std::nullopt;
        unsigned value = 0;
        size_t digits = 0;
        while (digits < text.size() && text[digits] >= '0' && text[digits] <= '9' && digits < 3)
            value = value * 10 + unsigned(text[digits++] - '0');
        if (value > 255) return std::nullopt;
        ip = ip << 8 | value;
        text.remove_prefix(digits);
        if (part < 3) {
            if (text.empty() || text.front() != '.') return std::nullopt;
            text.remove_prefix(1);
        }
    }
    if (!text.empty()) return std::nullopt;
    return Address{ip};
}

namespace {
// Frame kinds between mock stations.
enum : char { HelloFrame = 'H', SelectFrame = 'S', CancelFrame = 'C', DataFrame = 'D', ByeFrame = 'B',
              KeepFrame = 'K', PortFrame = 'P' };

class Hub final : public Medium {
public:
    Address attach() override {
        std::lock_guard lock(mutex);
        const Address a{0x0a000001 + next++};
        queues[a];
        return a;
    }
    void detach(Address station) override {
        std::lock_guard lock(mutex);
        queues.erase(station);
    }
    void send(Address from, Address to, std::string_view frame) override {
        {
            std::lock_guard lock(mutex);
            for (auto& [station, queue] : queues)
                if (station != from && (to.ip == broadcast || station == to))
                    queue.push_back({from, std::string(frame)});
        }
        changed.notify_all();
    }
    bool receive(Address station, Address& from, std::string& frame, int ms) override {
        std::unique_lock lock(mutex);
        auto has = [&] {
            auto it = queues.find(station);
            return it != queues.end() && !it->second.empty();
        };
        if (!has() && (ms <= 0 || !changed.wait_for(lock, std::chrono::milliseconds(ms), has))) return false;
        auto& queue = queues[station];
        from = queue.front().first;
        frame = std::move(queue.front().second);
        queue.pop_front();
        return true;
    }
private:
    std::mutex mutex;
    std::condition_variable changed;
    uint32_t next = 0;
    std::map<Address, std::deque<std::pair<Address, std::string>>> queues;
};

// One station: the frames for the matching context and the game port
// arrive together, so both readers share the receive path.
struct Station {
    std::shared_ptr<Medium> medium;
    Address self;
    std::mutex mutex;
    std::deque<std::pair<Address, std::string>> matching;
    std::map<Address, std::deque<std::string>> port;
    // Read frames for up to ms, or until one for the game port arrives
    // from `from` (if given).
    void pump(int ms, std::optional<Address> from = std::nullopt) {
        const auto until = Clock::now() + std::chrono::milliseconds(ms);
        while (true) {
            Address source;
            std::string frame;
            const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until - Clock::now()).count();
            if (!medium->receive(self, source, frame, int(std::max<long long>(left, 0)))) return;
            if (frame.empty()) continue;
            std::lock_guard lock(mutex);
            if (frame[0] == PortFrame) {
                port[source].push_back(frame.substr(1));
                if (from && source == *from) return;
            } else {
                matching.emplace_back(source, std::move(frame));
            }
        }
    }
};

class MockLink final : public warriorspy::DatagramPath {
public:
    MockLink(std::shared_ptr<Station> s, Address peer) : station(std::move(s)), peer(peer) {}
    bool ready(int ms) override {
        // The station's matching thread reads the medium too. Look in
        // short slices so a packet it took is seen at once.
        const auto until = Clock::now() + std::chrono::milliseconds(ms);
        while (!has()) {
            const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until - Clock::now()).count();
            if (left <= 0) return false;
            station->pump(int(std::min<long long>(left, 2)), peer);
        }
        return true;
    }
    std::string read() override {
        if (!ready(0)) throw std::runtime_error("No ad hoc packet");
        std::lock_guard lock(station->mutex);
        auto& queue = station->port[peer];
        auto packet = std::move(queue.front());
        queue.pop_front();
        return packet;
    }
    void write(std::string_view bytes) override {
        station->medium->send(station->self, peer, std::string(1, PortFrame) + std::string(bytes));
    }
private:
    bool has() {
        std::lock_guard lock(station->mutex);
        auto it = station->port.find(peer);
        return it != station->port.end() && !it->second.empty();
    }
    std::shared_ptr<Station> station;
    Address peer;
};

class MockPort final : public Port {
public:
    explicit MockPort(std::shared_ptr<Station> s) : station(std::move(s)) {}
    void send(Address to, std::string_view bytes) override {
        station->medium->send(station->self, to, std::string(1, PortFrame) + std::string(bytes));
    }
    bool receive(std::string& bytes, Address& from) override {
        std::lock_guard lock(station->mutex);  // (the station's own thread reads the medium)
        for (auto& [peer, queue] : station->port)
            if (!queue.empty()) {
                from = peer;
                bytes = std::move(queue.front());
                queue.pop_front();
                return true;
            }
        return false;
    }
private:
    std::shared_ptr<Station> station;
};

// sceNetAdhocMatching's behaviour for two members: hellos from the host
// while it has room, request / accept / decline, keep-alive and timeout.
// Like the system's matching thread, a thread of its own keeps the hellos
// and keep-alives going whether or not the lobby polls.
class Mock final : public Radio {
public:
    Mock(std::shared_ptr<Medium> m, std::string nick) : medium(std::move(m)), name(std::move(nick)) {}
    ~Mock() override { close(); }
    Address open() override {
        if (!station) {
            station = std::make_shared<Station>();
            station->medium = medium;
            station->self = medium->attach();
            ticker = std::jthread([this](std::stop_token stop) {
                while (!stop.stop_requested()) {
                    station->pump(10);
                    tick();
                }
            });
        }
        return station->self;
    }
    void close() override {
        if (!station) return;
        stop();
        ticker = {};
        medium->detach(station->self);
        station.reset();
    }
    std::string nickname() override { return name; }
    void start(bool asHost, std::string_view data) override {
        stop();
        std::lock_guard lock(mutex);
        running = true;
        host = asHost;
        hello = data;
        nextHello = Clock::now();
    }
    void setHello(std::string_view data) override {
        std::lock_guard lock(mutex);
        hello = data;
    }
    void stop() override {
        std::lock_guard lock(mutex);
        if (!running || !station) return;
        for (const auto& [peer, state] : peers) frame(peer, ByeFrame);
        peers.clear();
        running = false;
    }
    void select(Address target, std::string_view opt) override {
        std::lock_guard lock(mutex);
        if (!running) return;
        auto it = peers.find(target);
        if (host) {
            if (it == peers.end() || it->second.state != State::Incoming) return;
            it->second.state = State::Established;
            frame(target, SelectFrame);
            notices.push_back({Event::Established, target, {}});
        } else {
            peers[target] = {State::Requested, Clock::now()};
            frame(target, SelectFrame, opt);
        }
    }
    void cancel(Address target, std::string_view opt) override {
        std::lock_guard lock(mutex);
        if (!running) return;
        frame(target, CancelFrame, opt);
        peers.erase(target);
    }
    void send(Address target, std::string_view data) override {
        std::lock_guard lock(mutex);
        auto it = peers.find(target);
        if (it != peers.end() && it->second.state == State::Established) frame(target, DataFrame, data);
    }
    std::vector<Notice> poll() override {
        std::lock_guard lock(mutex);
        return std::exchange(notices, {});
    }
    std::unique_ptr<warriorspy::DatagramPath> connect(Address peer) override {
        if (!station) throw std::runtime_error("menu.port.adhoc.Lost");
        return std::make_unique<MockLink>(station, peer);
    }
    std::unique_ptr<Port> port() override {
        if (!station) throw std::runtime_error("menu.port.adhoc.Lost");
        return std::make_unique<MockPort>(station);
    }
private:
    enum class State { Requested, Incoming, Established };
    struct Peer {
        State state;
        Clock::time_point heard;
    };
    void tick() {
        std::deque<std::pair<Address, std::string>> frames;
        {
            std::lock_guard lock(station->mutex);
            frames.swap(station->matching);
        }
        std::lock_guard lock(mutex);
        const auto now = Clock::now();
        for (auto& [from, data] : frames) receive(from, data, now);
        if (!running) return;
        const bool full = std::any_of(peers.begin(), peers.end(),
                                      [](const auto& p) { return p.second.state == State::Established; });
        if (host && !full && now >= nextHello) {
            frame({Medium::broadcast}, HelloFrame, hello);
            nextHello = now + 300ms;
        }
        if (now >= nextKeep) {
            for (const auto& [peer, state] : peers)
                if (state.state == State::Established) frame(peer, KeepFrame);
            nextKeep = now + 300ms;
        }
        for (auto it = peers.begin(); it != peers.end();) {
            if (now - it->second.heard > 2500ms) {
                notices.push_back({Event::Timeout, it->first, {}});
                it = peers.erase(it);
            } else {
                ++it;
            }
        }
    }
    void frame(Address to, char kind, std::string_view data = {}) {
        medium->send(station->self, to, std::string(1, kind) + std::string(data));
    }
    void receive(Address from, const std::string& data, Clock::time_point now) {
        if (!running) return;
        const auto body = data.substr(1);
        auto it = peers.find(from);
        if (it != peers.end()) it->second.heard = now;
        switch (data[0]) {
        case HelloFrame:
            if (!host) notices.push_back({Event::Hello, from, body});
            break;
        case SelectFrame:
            if (host && it == peers.end()) {
                peers[from] = {State::Incoming, now};
                notices.push_back({Event::Request, from, body});
            } else if (!host && it != peers.end() && it->second.state == State::Requested) {
                it->second.state = State::Established;
                notices.push_back({Event::Accept, from, {}});
                notices.push_back({Event::Established, from, {}});
            }
            break;
        case CancelFrame:
            if (it == peers.end()) break;
            notices.push_back({it->second.state == State::Established ? Event::Leave :
                               it->second.state == State::Requested ? Event::Deny : Event::Cancel, from, body});
            peers.erase(it);
            break;
        case DataFrame:
            if (it != peers.end() && it->second.state == State::Established)
                notices.push_back({Event::Data, from, body});
            break;
        case ByeFrame:
            if (it != peers.end()) peers.erase(it);
            notices.push_back({Event::Bye, from, {}});
            break;
        default:
            break;
        }
    }
    std::shared_ptr<Medium> medium;
    std::shared_ptr<Station> station;
    std::string name, hello;
    std::mutex mutex;
    bool running = false, host = false;
    Clock::time_point nextHello{}, nextKeep{};
    std::map<Address, Peer> peers;
    std::vector<Notice> notices;
    std::jthread ticker;  // last: stops before the members above go
};
}

std::shared_ptr<Medium> InProcessMedium() { return std::make_shared<Hub>(); }

#if !defined(__vita__) && !defined(_WIN32)
namespace {
// Eight UDP ports on 127.0.0.1 stand for eight stations within radio
// range. A broadcast goes to each of the other seven.
class Loopback final : public Medium {
public:
    static constexpr unsigned stations = 8;
    explicit Loopback(uint16_t port) : first(port) {}
    ~Loopback() override {
        for (auto& [station, fd] : sockets) ::close(fd);
    }
    Address attach() override {
        std::lock_guard lock(mutex);
        for (unsigned i = 0; i < stations; ++i) {
            const int fd = ::socket(AF_INET, SOCK_DGRAM, 0);
            if (fd < 0) break;
            const auto a = address(i);
            if (::bind(fd, reinterpret_cast<const sockaddr*>(&a), sizeof a) == 0) {
                const Address station{0x0a000001 + i};
                sockets[station] = fd;
                return station;
            }
            ::close(fd);
        }
        throw std::runtime_error("No free ad hoc test station");
    }
    void detach(Address station) override {
        std::lock_guard lock(mutex);
        if (auto it = sockets.find(station); it != sockets.end()) {
            ::close(it->second);
            sockets.erase(it);
        }
    }
    void send(Address from, Address to, std::string_view frame) override {
        const int fd = socketOf(from);
        if (fd < 0) return;
        for (unsigned i = 0; i < stations; ++i) {
            const Address target{0x0a000001 + i};
            if (target == from || (to.ip != broadcast && to != target)) continue;
            const auto a = address(i);
            ::sendto(fd, frame.data(), frame.size(), 0, reinterpret_cast<const sockaddr*>(&a), sizeof a);
        }
    }
    bool receive(Address station, Address& from, std::string& frame, int ms) override {
        const int fd = socketOf(station);
        if (fd < 0) return false;
        pollfd p{fd, POLLIN, 0};
        if (::poll(&p, 1, std::max(ms, 0)) <= 0) return false;
        char buffer[2048];
        sockaddr_in source{};
        socklen_t size = sizeof source;
        const auto n = ::recvfrom(fd, buffer, sizeof buffer, MSG_DONTWAIT, reinterpret_cast<sockaddr*>(&source), &size);
        if (n <= 0) return false;
        const unsigned index = ntohs(source.sin_port) - first;
        if (index >= stations) return false;
        from = Address{0x0a000001 + index};
        frame.assign(buffer, size_t(n));
        return true;
    }
private:
    sockaddr_in address(unsigned index) const {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(uint16_t(first + index));
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        return a;
    }
    int socketOf(Address station) {
        std::lock_guard lock(mutex);
        auto it = sockets.find(station);
        return it == sockets.end() ? -1 : it->second;
    }
    uint16_t first;
    std::mutex mutex;
    std::map<Address, int> sockets;
};
}

std::shared_ptr<Medium> LoopbackMedium(uint16_t firstPort) { return std::make_shared<Loopback>(firstPort); }

// Development: FSW_DEV_ADHOC=1 shows the ad hoc entry on desktop and joins
// the loopback stations; FSW_DEV_ADHOC_NICK names this player. A number above
// 1023 is the stations' first port, for tests beside each other.
std::unique_ptr<Radio> SystemRadio() {
    if (!Available()) return {};
    const char* nick = fsw::DevSwitch("FSW_DEV_ADHOC_NICK");
    const int port = std::atoi(fsw::DevSwitch("FSW_DEV_ADHOC"));
    return MockRadio(port > 1023 ? LoopbackMedium(uint16_t(port)) : LoopbackMedium(), nick ? nick : "");
}
bool Available() { return fsw::DevSwitch("FSW_DEV_ADHOC") != nullptr; }
#elif !defined(__vita__)
std::shared_ptr<Medium> LoopbackMedium(uint16_t) { throw std::runtime_error("No ad hoc test stations"); }
std::unique_ptr<Radio> SystemRadio() { return {}; }
bool Available() { return false; }
#endif

std::unique_ptr<Radio> MockRadio(std::shared_ptr<Medium> medium, std::string nickname) {
    return std::make_unique<Mock>(std::move(medium), std::move(nickname));
}
}
