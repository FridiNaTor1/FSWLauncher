// The co-op session tick rate (network/compat.h): the host announces 30 Hz when a Vita is in the session, else its
// own rate; the guest takes it from the final Start; game time per real time is the same at every rate; another
// protocol version or other content is refused at the load barrier with its reason.
#include "network/compat.h"
#include "network/handshake.h"
#include "network/socket.h"

#include <chrono>
#include <deque>
#include <functional>
#include <iostream>
#include <memory>
#include <stdexcept>

using namespace fsw::warriorspy;
using namespace std::chrono_literals;
#define CHECK(x) do { if (!(x)) { std::cerr << "Failed " #x " (line " << __LINE__ << ")\n"; return 1; } } while (0)

namespace {
struct Wire {
    std::deque<std::string> toA, toB;
};
struct Path final : DatagramPath {
    std::shared_ptr<Wire> wire;
    bool a;
    Path(std::shared_ptr<Wire> w, bool side) : wire(std::move(w)), a(side) {}
    std::deque<std::string>& inbox() { return a ? wire->toA : wire->toB; }
    bool ready(int) override { return !inbox().empty(); }
    std::string read() override {
        if (inbox().empty()) throw std::runtime_error("empty");
        auto d = std::move(inbox().front());
        inbox().pop_front();
        return d;
    }
    void write(std::string_view datagram) override { (a ? wire->toB : wire->toA).emplace_back(datagram); }
};

using fsw::coop::Handshake;
using Phase = Handshake::Phase;

struct Pair {
    std::shared_ptr<Wire> wire = std::make_shared<Wire>();
    Socket server{std::make_unique<Path>(wire, true)}, client{std::make_unique<Path>(wire, false)};
    Handshake host{true}, guest{false};
    Handshake::Time now = Handshake::Clock::now();
    // edit(packet) may change the guest's Loaded (to the host) or the host's final Start (to the guest)
    std::function<void(std::string&)> editLoaded, editStart;
    bool deliver(Socket& socket, Handshake& side, bool toHost) {
        if (!socket.ready(0)) return false;
        auto packet = socket.read();
        if (toHost && editLoaded && packet.size() == 0x1ec && packet[0] == Handshake::Loaded) editLoaded(packet);
        if (!toHost && editStart && packet.size() == 0x1ec && packet[0] == Handshake::Start &&
            guest.phase() == Phase::Loading)
            editStart(packet);
        return side.receive(socket, packet, now);
    }
    // the staging Start, both loaded, the guest's Loaded after four seconds, the final Start and its ACK
    void run(uint64_t hostContent = 7, uint64_t guestContent = 7) {
        host.begin(server, now);
        deliver(client, guest, false);
        deliver(server, host, true);
        host.loaded(now, hostContent);
        guest.loaded(now, guestContent);
        now += 4s;
        guest.update(client, now);
        for (int i = 0; i < 8; ++i) {
            deliver(server, host, true);
            deliver(client, guest, false);
        }
    }
};
}

int main() try {
    using fsw::coop::SessionTickRate;
    using fsw::coop::NeededTickRate;
    // the rule: the lowest rate a machine needs, else the host's own
    CHECK(NeededTickRate(true) == 30 && NeededTickRate(false) == 0);
    CHECK(SessionTickRate(60, 0, 0) == 60 && SessionTickRate(50, 0, 0) == 50);
    CHECK(SessionTickRate(60, 0, 30) == 30 && SessionTickRate(50, 30, 0) == 30 && SessionTickRate(60, 30, 30) == 30);
    CHECK(SessionTickRate(0, 0, 0) == 0 && SessionTickRate(45, 0, 0) == 0);
    CHECK(SessionTickRate(60, 0, 45) == 60);  // a need this build does not know is not taken
    std::cout << "Session rate rule passed\n";

    // Game speed: 66 ms of game time per 66 ms of real time whatever the polling rate (and a slow 20 fps machine).
    for (int hz : {30, 50, 60, 20}) {
        fsw::coop::StepClock clock;
        const auto start = fsw::coop::StepClock::Clock::time_point{} + 1000h;
        const auto period = std::chrono::nanoseconds(1000000000LL / hz);
        int steps = 0;
        for (int tick = 0; tick < hz * 600; ++tick) {  // ten minutes
            const auto now = start + tick * period;
            if (!clock.due(now)) continue;
            clock.advance(now);
            ++steps;
        }
        const int expected = 600000 / 66;  // 9090.9
        if (steps < expected - 1 || steps > expected + 1) {
            std::cerr << hz << " Hz: " << steps << " steps in ten minutes, expected " << expected << "\n";
            return 1;
        }
    }
    {
        // more than one step behind (a stall): the schedule starts again instead of catching up in a burst
        fsw::coop::StepClock clock;
        const auto t = fsw::coop::StepClock::Clock::time_point{} + 1000h;
        clock.advance(t);
        CHECK(!clock.due(t + 65ms) && clock.due(t + 66ms));
        clock.advance(t + 500ms);
        CHECK(!clock.due(t + 565ms) && clock.due(t + 566ms));
    }
    std::cout << "Fixed 66 ms steps at 30 / 50 / 60 / 20 Hz polling: same game speed\n";

    // Vita guest (needs 30) with a 60 Hz desktop host: both run the session at 30.
    {
        Pair p;
        p.host.tickRates(60, 0);
        p.guest.tickRates(60, 30);
        p.run();
        CHECK(p.host.phase() == Phase::Running && p.guest.phase() == Phase::Running);
        CHECK(p.host.sessionRate() == 30 && p.guest.sessionRate() == 30);
    }
    // Vita host with a 50 Hz (PAL) desktop guest: 30.
    {
        Pair p;
        p.host.tickRates(60, 30);
        p.guest.tickRates(50, 0);
        p.run();
        CHECK(p.host.phase() == Phase::Running && p.guest.sessionRate() == 30 && p.host.sessionRate() == 30);
    }
    // Two desktops: the host's own rate (50) for both.
    {
        Pair p;
        p.host.tickRates(50, 0);
        p.guest.tickRates(60, 0);
        p.run();
        CHECK(p.guest.phase() == Phase::Running && p.guest.sessionRate() == 50 && p.host.sessionRate() == 50);
    }
    std::cout << "Host announces the session rate in the final Start, the guest takes it\n";

    // A protocol 1 / 2 guest ("FSW1" tag): the host refuses it as another version before the clock starts.
    {
        Pair p;
        p.editLoaded = [](std::string& packet) { packet[11] = '1'; };
        p.run();
        CHECK(p.host.refusal() == Handshake::Refusal::Version && p.host.phase() != Phase::Running);
        CHECK(p.guest.phase() != Phase::Running && p.guest.refusal() == Handshake::Refusal::Version);
    }
    // A legacy zero-filled tag: another version too.
    {
        Pair p;
        p.editLoaded = [](std::string& packet) { packet.replace(8, 16, 16, char(0)); };
        p.run();
        CHECK(p.host.refusal() == Handshake::Refusal::Version && p.host.phase() != Phase::Running);
    }
    // Same protocol, other content (mission data, gameplay options): refused as content on both sides.
    {
        Pair p;
        p.run(7, 8);
        CHECK(p.host.refusal() == Handshake::Refusal::Content && p.host.phase() != Phase::Running);
        CHECK(p.guest.phase() != Phase::Running && p.guest.refusal() == Handshake::Refusal::Content);
    }
    // A final Start with a rate this build cannot run: the guest refuses.
    {
        Pair p;
        p.editStart = [](std::string& packet) { packet[20] = 45; };
        p.run();
        CHECK(p.guest.refusal() == Handshake::Refusal::TickRate && p.guest.phase() != Phase::Running);
        CHECK(p.guest.sessionRate() == 0 && p.host.refusal() == Handshake::Refusal::TickRate);
    }
    std::cout << "Other versions and other content refused at the load barrier with the reason\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << "Exception: " << e.what() << "\n";
    return 1;
}
