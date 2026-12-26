#pragma once
#include "network/command_packet.h"
#include "network/sync_hash.h"
#include "network/socket.h"

#include <array>
#include <functional>
#include <string_view>
#include <deque>
#include <map>
#include <memory>
#include <vector>

namespace fsw::coop {
class Handshake;
struct Launch {
    std::unique_ptr<warriorspy::Socket> socket;
    bool hosting;
    uint32_t mission;
    int difficulty;
};

// One per running mission. Poll even while simulation time is frozen.
class Turns {
public:
    using Clock = std::chrono::steady_clock;
    enum class Result { Ready, Waiting, Timeout };
    explicit Turns(Launch launch, Clock::time_point start = Clock::now());
    warriorspy::Socket& connection() { return *socket; }
    void reset(uint32_t mission, int difficulty) {
        *this = Turns({std::move(socket), local == 0, mission, difficulty});
    }
    void enqueue(std::string order);
    using Orders = std::array<std::string, 2>; // Alpha, Bravo
    Result poll(uint32_t gameMs, uint32_t hash, Orders& due, Clock::time_point now = Clock::now(),
                Handshake* control = nullptr, std::vector<CommandSet>* received = nullptr,
                const std::function<bool(std::string_view)>& other = {});
    // How long the partner's orders for this turn have been missing.
    Clock::duration stalled(Clock::time_point now) const { return blocked ? now - *blocked : Clock::duration::zero(); }
    // CNetManager::UpdateGameSync 0x22a428: false while the oldest pair of
    // hashes that both sides sent for the same turn disagrees.
    bool synced() { return sync.update(); }
    const SyncHistory& syncHistory() const { return sync; }
private:
    void receive(const CommandSet& set, std::vector<CommandSet>* received);
    std::unique_ptr<warriorspy::Socket> socket;
    unsigned local;
    std::deque<std::string> pending;
    std::deque<CommandSet> unacked;
    struct Entry {
        std::array<std::optional<CommandSet>, 2> teams;
    };
    std::map<uint32_t, Entry> history;
    uint32_t sent = 0, got = leadTurns, executed = 0;
    Clock::time_point resend;
    std::optional<Clock::time_point> blocked;
    SyncHistory sync;
};
}
