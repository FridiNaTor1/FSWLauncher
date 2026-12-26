#pragma once
// The eyes' size on a headset that computes for itself: the full one as long as its GPU keeps up, a smaller one for the
// moments when it does not (smoke in front of the face), never below `least`.
#include <algorithm>

namespace fsw::vk {

class EyeScale {
public:
    static constexpr int full = 100, least = 75, step = 5;  // per cent of the eyes' width and height
    // Shares of a display refresh. Above `high` the next pictures get smaller at once; they grow back one step at a time
    // when the larger size would have stayed below `low` for a while. (A headset raises its clocks from about 87 % of use
    // on, its own compositor's millisecond included, so that comes first.)
    static constexpr double high = .86, low = .79, calmMs = 1000, nextMs = 300;

    int percent() const { return m_percent; }

    // The GPU took `ms` for a picture at `drawn` per cent, on a display with a refresh every `periodMs`
    void measured(double ms, int drawn, double periodMs) {
        if (ms <= 0 || drawn <= 0 || periodMs <= 0) return;
        // (one slow picture is often somebody else's work in between)
        const double at = ms * double(full * full) / share(drawn);  // what the full size takes
        const double now = std::min(at, m_last);
        m_last = at;
        const auto fits = [&](int size, double limit) { return now * share(size) / double(full * full) <= limit * periodMs; };
        int size = m_percent;
        while (size > least && !fits(size, high)) size -= step;
        if (size < m_percent) {
            m_percent = size;
            m_calm = 0;
            m_wait = calmMs;
        } else if (m_percent < full && fits(m_percent + step, low)) {
            m_calm += periodMs;
            if (m_calm < m_wait) return;
            m_percent += step;
            m_calm = 0;
            m_wait = nextMs;
        } else {
            m_calm = 0;
        }
    }

private:
    // GPU time by size: the pixels' part shrinks with the area, a third (vertices, tiles) stays
    static double share(int size) { return full * full / 3. + size * size * 2 / 3.; }
    int m_percent = full;
    double m_last = 0, m_calm = 0, m_wait = calmMs;
};

}  // namespace fsw::vk
