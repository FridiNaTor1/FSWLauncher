#include "network/command_packet.h"
#include "network/sync_hash.h"

#include <iostream>
#include <stdexcept>
using namespace fsw::coop;
#define CHECK(x) do { if (!(x)) { std::cerr << #x << " failed\n"; return 1; } } while (false)
int main() {
    // Private PAL probe called GetHeartbeat with newly reset lag, then
    // CNetPacket with the same set twice at network turn 52.
    CommandSet beat{2, 54, 52, 2969779498u, std::string(1, '\0')};
    auto pair = Packet{beat, beat}.encode();
    CHECK(pair.size() == 1304 && pair[0] == 42 && pair[21] == 42);
    CHECK(pair[4] == 2 && pair[8] == 54 && pair[12] == 52);
    CHECK(pair.substr(0,21) == pair.substr(21,21) && pair.find_first_not_of('\0',42) == pair.npos);
    auto decoded = Packet::decode(pair);
    CHECK(decoded && decoded->current == beat && decoded->current.heartbeat() && decoded->previous == beat);
    beat.orders = std::string("\x12\0\x02\0",4);
    beat.merged = true;
    auto single = Packet{beat, {}}.encode();
    decoded = Packet::decode(single);
    CHECK(decoded && !decoded->previous && decoded->current == beat && !decoded->current.heartbeat());
    CHECK(!Packet::decode(single.substr(1)));
    CHECK(!Packet::decode(std::string(1304,0)));
    single.back() = 1;
    CHECK(!Packet::decode(single));
    pair[21] = 2;
    CHECK(!Packet::decode(pair));
    pair[1] = 6;
    CHECK(!Packet::decode(pair));
    beat.orders.resize(632, 'x');
    decoded = Packet::decode(Packet{beat,beat}.encode());
    CHECK(decoded && decoded->previous == beat);
    beat.orders.push_back('x');
    try { Packet{beat,{}}.encode(); return 1; } catch (const std::invalid_argument&) {}
    // CNetSyncHistory 0x22f620: entries in arrival order, compared only
    // once both halves arrived; the first unequal pair stays.
    SyncHistory sync;
    sync.addLocal(7, 3);
    CHECK(sync.update() && sync.size() == 1);
    sync.addLocal(8, 4);
    sync.addPeer(8, 4);
    CHECK(sync.update() && sync.size() == 2 && sync.lastAgreed() == 0);  // turn 3 still lacks the peer
    sync.addPeer(7, 3);
    CHECK(sync.update() && sync.size() == 0 && sync.lastAgreed() == 4);
    sync.addPeer(1, 5);
    sync.addLocal(2, 5);
    sync.addLocal(3, 6);
    sync.addPeer(3, 6);
    CHECK(!sync.update() && !sync.update() && sync.mismatchTime() == 5 && sync.size() == 2);
    sync.clear();
    CHECK(sync.update() && sync.size() == 0 && sync.lastAgreed() == 0);
}
