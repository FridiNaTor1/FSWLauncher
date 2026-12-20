#pragma once
#include <cstddef>
#include <cstdint>
#include <deque>

namespace fsw::coop {
// CNetSyncHash (0x22f5b0): the PAL game hash is CRandomManager::HashState
// (0x196c68) sampled once per frame by CNetManager::UpdateGameSync. The
// object HashState / GetStateHash methods exist in the binary but nothing
// in PAL reaches them from the sync path.
//
// CNetSyncHistory (0x22f620). One entry per send turn (GetOnTime 0x227be0), in arrival
// order. Each side fills its half: AddLocal from SendCommands /
// SendHeartbeat, AddPeer from ProcessInGamePackets.
class SyncHistory {
public:
    void addLocal(uint32_t hash, uint32_t time);  // 0x22f650
    void addPeer(uint32_t hash, uint32_t time);   // 0x22f738
    // 0x22f820. Walk from the oldest entry while both halves are present.
    // Equal entries are dropped; the first unequal pair stays and the
    // result is false (UpdateGameSync then calls CAIManager::Resync).
    bool update();
    void clear();  // 0x22f8c8
    uint32_t lastAgreed() const { return agreed; }
    uint32_t mismatchTime() const { return mismatchAt; }
    size_t size() const { return entries.size(); }

private:
    struct Entry {
        uint32_t time;
        uint32_t local = 0, peer = 0;
        bool hasLocal = false, hasPeer = false;
    };
    Entry& at(uint32_t time);  // GetEntryAtTime 0x22f908, else a new tail entry
    std::deque<Entry> entries;
    uint32_t agreed = 0, mismatchAt = 0;
};
}
