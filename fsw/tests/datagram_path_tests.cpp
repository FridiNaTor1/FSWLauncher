// The co-op session on a Socket built from a DatagramPath (the Vita's ad-hoc transport): the handshake reaches
// Running over two in-memory paths, and a lost partner surfaces as std::runtime_error from read().
#include "network/handshake.h"
#include "network/socket.h"
#include "network/trade.h"

#include <chrono>
#include <deque>
#include <iostream>
#include <memory>
#include <stdexcept>

using namespace fsw::warriorspy;
using namespace std::chrono_literals;
#define CHECK(x) do { if (!(x)) { std::cerr << "Failed " #x "\n"; return 1; } } while (0)

namespace {
struct Wire {
    std::deque<std::string> toA, toB;
    bool closed = false;
};
struct Path final : DatagramPath {
    std::shared_ptr<Wire> wire;
    bool a;
    Path(std::shared_ptr<Wire> w, bool side) : wire(std::move(w)), a(side) {}
    std::deque<std::string>& inbox() { return a ? wire->toA : wire->toB; }
    bool ready(int) override { return wire->closed || !inbox().empty(); }
    std::string read() override {
        if (inbox().empty()) throw std::runtime_error("partner gone");
        auto d = std::move(inbox().front());
        inbox().pop_front();
        return d;
    }
    void write(std::string_view datagram) override { (a ? wire->toB : wire->toA).emplace_back(datagram); }
};
}

int main() try {
    using fsw::coop::Handshake;
    auto wire = std::make_shared<Wire>();
    Socket server(std::make_unique<Path>(wire, true)), client(std::make_unique<Path>(wire, false));
    Handshake host(true), guest(false);
    auto now = Handshake::Clock::now();
    auto pump = [&](Socket& socket, Handshake& side) {
        return socket.ready(0) && side.receive(socket, socket.read(), now);
    };
    host.begin(server, now);
    CHECK(pump(client, guest) && pump(server, host));
    host.loaded(now, 123);
    guest.loaded(now, 123);
    now += 4s;
    guest.update(client, now);
    CHECK(pump(server, host) && pump(client, guest) && pump(client, guest) && pump(server, host));
    CHECK(host.phase() == Handshake::Phase::Running && guest.phase() == Handshake::Phase::Running);
    // An older retry must still be ACKed after the next savepoint, but
    // never deliver its stale decision. The same applies to movie timers.
    host.saved(server, true, now);
    const auto first = wire->toB.front();
    CHECK(pump(client, guest) && guest.takeSavepoint() == true && pump(server, host));
    host.saved(server, false, now);
    CHECK(pump(client, guest) && guest.takeSavepoint() == false && pump(server, host));
    CHECK(guest.receive(client, first, now) && !guest.takeSavepoint() && pump(server, host));
    CHECK(host.updateMovie(server, now, true) && guest.updateMovie(client, now, true));
    now += 1s;
    CHECK(host.updateMovie(server, now, true) && client.ready(0));
    const auto beat = client.read();
    CHECK(guest.receive(client, beat, now) && pump(server, host));
    CHECK(guest.receive(client, beat, now + 19s) && pump(server, host));
    CHECK(!guest.updateMovie(client, now + 20s, true));
    CHECK(pump(server, host) && pump(client, guest));
    // Replay trade over the same path. Hold all chunk ACKs to distinguish
    // sender progress from receiver progress, then cancel in flight.
    using fsw::coop::Trade;
    Trade sender, receiver;
    auto next = [&](Socket& socket, Trade& side) {
        return socket.ready(0) && side.receive(socket, socket.read(), now);
    };
    CHECK(sender.initiate(server, std::string(5000, 'x'), "Test", now));
    const auto offer = wire->toB.front();
    CHECK(next(client, receiver) && next(server, sender));
    CHECK(receiver.accept(client, now) && next(server, sender) && next(client, receiver));
    CHECK(sender.progress() == 0);
    CHECK(next(server, sender) && next(client, receiver));  // ready and its ACK
    CHECK(wire->toB.size() == 7 && sender.progress() == 1722.f / 5000 && receiver.progress() == 0);
    CHECK(next(client, receiver) && receiver.progress() == 246.f / 5000);
    CHECK(sender.cancel(server, now));
    while (client.ready(0)) CHECK(next(client, receiver));
    CHECK(receiver.status() == Trade::Status::Idle && !receiver.offerPending() && receiver.progress() == 0);
    CHECK(receiver.receive(client, offer, now) && !receiver.offerPending());
    wire->closed = true;
    bool lost = false;
    try {
        (void)client.read();
    } catch (const std::runtime_error&) {
        lost = true;
    }
    CHECK(client.ready(0) && lost);
    std::cout << "datagram path: handshake running, partner loss reported\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << "\n";
    return 1;
}
