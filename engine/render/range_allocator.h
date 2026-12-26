#pragma once
// Places in a buffer that many things share: the first gap that is large enough; what is given back joins its neighbours.
#include <algorithm>
#include <cstdint>
#include <iterator>
#include <map>

namespace fsw::render {
class RangeAllocator {
public:
    static constexpr uint32_t kNone = UINT32_MAX;
    RangeAllocator() = default;
    explicit RangeAllocator(uint32_t size) : m_size(size) {
        if (size) m_gaps.emplace(0, size);
    }
    // The first element of `count` of them, kNone: no gap is large enough
    uint32_t take(uint32_t count) {
        const auto gap = std::find_if(m_gaps.begin(), m_gaps.end(), [&](const auto& g) { return g.second >= count; });
        if (!count || gap == m_gaps.end()) return kNone;
        const auto [first, size] = *gap;
        const auto after = m_gaps.erase(gap);
        if (size > count) m_gaps.emplace_hint(after, first + count, size - count);
        return first;
    }
    void give(uint32_t first, uint32_t count) {
        if (!count) return;
        auto next = m_gaps.lower_bound(first);
        if (next != m_gaps.end() && first + count == next->first) {
            count += next->second;
            next = m_gaps.erase(next);
        }
        if (next != m_gaps.begin())
            if (const auto before = std::prev(next); before->first + before->second == first) {
                before->second += count;
                return;
            }
        m_gaps.emplace_hint(next, first, count);
    }
    uint32_t size() const { return m_size; }
    bool empty() const { return m_gaps.size() == 1 && m_gaps.begin()->second == m_size; }  // nothing is taken

private:
    uint32_t m_size = 0;
    std::map<uint32_t, uint32_t> m_gaps;  // first element, count
};
}  // namespace fsw::render
