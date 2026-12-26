#pragma once
// A controller's presses since the last step. A button that went down and up again while the game stood still (a level's
// data, a busy machine) shows in no read of its state: it is down for one step here. Presses that waited together come
// in the order they were made, with two steps between them: a menu has moved on, and drawn its page, before the next one
// counts. Without such a press nothing changes: the reads are the controller's own.
#include <algorithm>
#include <cstdint>
#include <deque>

namespace fsw::input {

class PressQueue {
public:
    static constexpr int32_t kKeptMs = 1000;  // an older one was meant for something else

    void add(int button, uint32_t ms) { m_waiting.push_back({button, ms}); }

    // Before each step's reads; isDown(button): the controller's state now
    template <class IsDown>
    void next(uint32_t ms, IsDown isDown) {
        m_shown = -1;
        while (!m_waiting.empty() && int32_t(ms - m_waiting.front().ms) > kKeptMs) m_waiting.pop_front();
        if (m_pause == 0 && !m_waiting.empty()) {
            const bool missed = std::any_of(m_waiting.begin(), m_waiting.end(), [&](const Press& p) { return !isDown(p.button); });
            if (missed || m_inTurn) {
                m_shown = m_waiting.front().button;
                m_waiting.pop_front();
                m_pause = kPause + 1;
            } else {
                m_waiting.clear();
            }
        }
        if (m_pause > 0) --m_pause;
        m_inTurn = m_pause > 0 || !m_waiting.empty();
        m_hidden = 0;
        for (const Press& p : m_waiting) m_hidden |= 1u << p.button;
    }

    // What the game sees of a button
    bool down(int button, bool isDown) const { return button == m_shown || (isDown && !(m_hidden >> button & 1)); }

private:
    static constexpr int kPause = 2;
    struct Press {
        int button;
        uint32_t ms;
    };
    std::deque<Press> m_waiting;
    int m_shown = -1, m_pause = 0;
    uint32_t m_hidden = 0;
    bool m_inTurn = false;
};

}  // namespace fsw::input
