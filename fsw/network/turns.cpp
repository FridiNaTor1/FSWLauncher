#include "network/turns.h"
#include "network/handshake.h"

namespace fsw::coop {
using namespace std::chrono_literals;

Turns::Turns(Launch launch, Clock::time_point start) : socket(std::move(launch.socket)), local(launch.hosting ? 0 : 1),
                              resend(start) {
    if (!socket) throw std::invalid_argument("Missing negotiated co-op socket");
}

void Turns::enqueue(std::string order) {
    if (order.empty() || !order.front() || order.size() > 632)
        throw std::invalid_argument("Invalid co-op order");
    pending.push_back(std::move(order));
}

void Turns::receive(const CommandSet& set, std::vector<CommandSet>* received) {
    // Peer can be up to two turns ahead before its own frame lock stops it.
    if (!set.sent || set.sent > sent + leadTurns || set.command != set.sent + leadTurns ||
        set.command <= got || set.merged || (!set.orders.front() && !set.heartbeat())) return;
    auto& remote = history[set.command].teams[1-local];
    if (remote) return;
    remote = set;
    sync.addPeer(set.hash, set.sent);  // ProcessInGamePackets 0x22bef0
    if (received && !set.heartbeat()) received->push_back(set);
    if (set.heartbeat() && set.got <= sent + leadTurns)
        while (!unacked.empty() && unacked.front().command <= set.got) unacked.pop_front();
    // Never advance over a gap. A backup may close it before the new primary.
    while (true) {
        auto it = history.find(got + 1);
        if (it == history.end() || !it->second.teams[1-local]) break;
        ++got;
    }
}

Turns::Result Turns::poll(uint32_t gameMs, uint32_t hash, Orders& due, Clock::time_point now, Handshake* control,
                          std::vector<CommandSet>* received,
                          const std::function<bool(std::string_view)>& other) {
    due = {};
    const auto turn = gameMs / turnMs;
    if (turn < sent || turn > sent + 1) throw std::logic_error("Skipped co-op turn");
    // ProcessInGamePackets 0x22bef0 reads the backup before the current set.
    for (unsigned i = 0; i < 64 && socket->ready(0); ++i) {
        auto data = socket->read();
        // The trade and voice packets (CNetManager's packet loop).
        if (other && other(data)) continue;
        if (control && control->receive(*socket, data, now)) {
            if (control->phase() != Handshake::Phase::Running) return Result::Waiting;
            continue;
        }
        auto packet = Packet::decode(data);
        if (!packet) continue;
        if (packet->previous) receive(*packet->previous, received);
        receive(packet->current, received);
    }
    if (turn > sent) {
        // SendCommands 0x22c398 / GetHeartbeat 0x2279b8.
        CommandSet set{got, turn + leadTurns, turn, hash, std::string(1, 0)};
        if (!pending.empty()) {
            set.got = UINT32_MAX;
            set.orders = std::move(pending.front());
            pending.pop_front();
        }
        Packet packet{set, {}};
        if (!unacked.empty()) packet.previous = unacked.back();
        socket->write(packet.encode());
        history[set.command].teams[local] = set;
        sync.addLocal(set.hash, set.sent);  // GetOnTime in SendCommands and SendHeartbeat (0x22c530)
        unacked.push_back(std::move(set));
        sent = turn;
    } else if (now - resend >= 120ms) {
        // DoResends 0x22c668 uses the oldest two outstanding command sets.
        resend = now;
        if (!unacked.empty()) {
            Packet packet{unacked.front(), {}};
            if (unacked.size() > 1) packet = {unacked[1], unacked[0]};
            socket->write(packet.encode());
        }
    }
    // FrameLock_Begin 0x229820 and UpdateDropPlayer 0x22c780.
    if (turn >= got) {
        if (!blocked) blocked = now;
        return now - *blocked >= 20s ? Result::Timeout : Result::Waiting;
    }
    blocked.reset();
    if (turn > executed) {
        executed = turn;
        if (turn > leadTurns) {
            auto& teams = history.at(turn).teams;
            for (unsigned i = 0; i < 2; ++i)
                if (!teams[i]->heartbeat()) due[i] = std::move(teams[i]->orders);
            history.erase(turn);
        }
    }
    return Result::Ready;
}
}
