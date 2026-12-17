#pragma once
#include <algorithm>
#include <cstdint>
#include <deque>

namespace fsw::coop {
// CNetRetransmitSocket::IsDuplicate 0x22e300 compares the full sequence
// word. Evict the oldest only when the list already holds 0xc9 entries.
// Repeats get an ACK (RecvFrom 0x22e058) without refreshing their age.
class ControlHistory {
public:
    bool contains(uint32_t id) const {
        return std::find(ids.begin(), ids.end(), id) != ids.end();
    }
    void remember(uint32_t id) {
        if (ids.size() == 0xc9) ids.pop_front();
        ids.push_back(id);
    }
private:
    std::deque<uint32_t> ids;
};
}  // namespace fsw::coop
