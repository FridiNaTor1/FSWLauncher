#include "network/sync_hash.h"

namespace fsw::coop {

SyncHistory::Entry& SyncHistory::at(uint32_t time) {
    for (auto& e : entries)
        if (e.time == time) return e;
    return entries.emplace_back(Entry{time});
}

void SyncHistory::addLocal(uint32_t hash, uint32_t time) {
    auto& e = at(time);
    e.local = hash;
    e.hasLocal = true;
}

void SyncHistory::addPeer(uint32_t hash, uint32_t time) {
    auto& e = at(time);
    e.peer = hash;
    e.hasPeer = true;
}

bool SyncHistory::update() {
    while (!entries.empty()) {
        const auto& e = entries.front();
        if (!e.hasLocal || !e.hasPeer) return true;
        if (e.local != e.peer) {
            mismatchAt = e.time;
            return false;
        }
        agreed = e.time;
        entries.pop_front();
    }
    return true;
}

void SyncHistory::clear() {
    entries.clear();
    agreed = mismatchAt = 0;
}
}
