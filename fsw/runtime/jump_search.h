#pragma once
// Development (FSW_DEV_JUMPS): what stands still between two ticks and jumps at the next one while everything around it
// moves evenly. The picture at the very start of the way between two ticks has to be the older tick's own picture. Where
// it isn't, something is not placed between the ticks, or has just appeared, gone out or changed its look.
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace fsw::jumps {

struct Spot {
    int x0, y0, x1, y1;  // pixels, the end not included
    int pixels, most;    // those that differ, and the largest difference
    int run = 1;         // for how many ticks there has been one here
};

// The places where two pictures (RGBA) differ by more than `least`, each at least `few` pixels in one 16 x 16 square
inline std::vector<Spot> Differences(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, int width, int height,
                                     int least = 16, int few = 12) {
    constexpr int kCell = 16;
    const int across = (width + kCell - 1) / kCell, down = (height + kCell - 1) / kCell;
    struct Cell { int pixels = 0, most = 0; };
    std::vector<Cell> cells(size_t(across) * size_t(down));
    if (a.size() != b.size() || a.size() < size_t(width) * size_t(height) * 4) return {};
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const size_t at = (size_t(y) * size_t(width) + size_t(x)) * 4;
            int by = 0;
            for (size_t k = 0; k < 3; ++k) by = std::max(by, std::abs(int(a[at + k]) - b[at + k]));
            if (by <= least) continue;
            Cell& c = cells[size_t(y / kCell) * size_t(across) + size_t(x / kCell)];
            ++c.pixels, c.most = std::max(c.most, by);
        }
    std::vector<Spot> spots;
    std::vector<int> open;
    for (int i = 0; i < int(cells.size()); ++i) {
        if (cells[size_t(i)].pixels < few) continue;
        Spot s{width, height, 0, 0, 0, 0, 1};
        open.assign(1, i);
        while (!open.empty()) {
            const int at = open.back(), cx = at % across, cy = at / across;
            open.pop_back();
            Cell& c = cells[size_t(at)];
            if (!c.pixels) continue;
            s.x0 = std::min(s.x0, cx * kCell), s.y0 = std::min(s.y0, cy * kCell);
            s.x1 = std::max(s.x1, std::min(width, (cx + 1) * kCell)), s.y1 = std::max(s.y1, std::min(height, (cy + 1) * kCell));
            s.pixels += c.pixels, s.most = std::max(s.most, c.most);
            c.pixels = 0;
            for (int y = std::max(0, cy - 1); y <= std::min(down - 1, cy + 1); ++y)
                for (int x = std::max(0, cx - 1); x <= std::min(across - 1, cx + 1); ++x)
                    if (cells[size_t(y) * size_t(across) + size_t(x)].pixels) open.push_back(y * across + x);
        }
        spots.push_back(s);
    }
    std::sort(spots.begin(), spots.end(), [](const Spot& x, const Spot& y) { return x.pixels > y.pixels; });
    return spots;
}

// What moves once a tick is there again at the next tick; what has appeared or gone out is not.
inline void Follow(std::vector<Spot>& spots, const std::vector<Spot>& before) {
    constexpr int kNear = 8;
    for (Spot& s : spots)
        for (const Spot& o : before)
            if (s.x0 < o.x1 + kNear && o.x0 < s.x1 + kNear && s.y0 < o.y1 + kNear && o.y0 < s.y1 + kNear) s.run = std::max(s.run, o.run + 1);
}

// The place in several pictures beside each other, with some of what is around it
inline std::vector<uint8_t> Beside(std::initializer_list<const std::vector<uint8_t>*> pictures, int width, int height, const Spot& s,
                                   int* outWidth, int* outHeight) {
    const auto range = [](int from, int to, int end, int least) {
        const int more = std::max(24, (least - (to - from) + 1) / 2);
        return std::pair{std::max(0, from - more), std::min(end, to + more)};
    };
    const auto [x0, x1] = range(s.x0, s.x1, width, 200);
    const auto [y0, y1] = range(s.y0, s.y1, height, 200);
    const int w = x1 - x0, h = y1 - y0, step = w + 4;
    *outWidth = step * int(pictures.size()) - 4, *outHeight = h;
    std::vector<uint8_t> out(size_t(*outWidth) * size_t(h) * 4, 255);
    int n = 0;
    for (const auto* p : pictures) {
        for (int y = 0; y < h; ++y)
            std::copy_n(p->data() + (size_t(y0 + y) * size_t(width) + size_t(x0)) * 4, size_t(w) * 4,
                        out.data() + (size_t(y) * size_t(*outWidth) + size_t(n * step)) * 4);
        ++n;
    }
    return out;
}

}  // namespace fsw::jumps
