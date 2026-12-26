#pragma once

#include <algorithm>
#include <cmath>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace fsw::display {
using Size = std::pair<int, int>;
using Modes = std::vector<Size>;
// The defaults of a phone: 60 frames a second, at most 900 lines scaled to the display (notes/ANDROID.md).
#ifdef __ANDROID__
inline constexpr int defaultCap = 60;
constexpr int defaultHeight(int native) { return native > 900 ? 900 : 0; }
#else
inline constexpr int defaultCap = 0;
constexpr int defaultHeight(int) { return 0; }
#endif
inline constexpr int frameCaps[] = {0, 30, 50, 60, 120, 144, 165, 240};
// Ten Hammers' choices, the same numbers with the display's own rate as the first and no limit as the last one: only that
// one leaves the display's rhythm. In its launcher page and its DISPLAY page.
struct Rate {
    int fps;  // 0: the display's, or without a limit
    bool vsync;
};
inline constexpr Rate rates[] = {{0, true}, {30, true}, {50, true}, {60, true}, {120, true}, {144, true}, {165, true}, {240, true}, {0, false}};
// The choice a file's values count as: another limit is the nearest one
constexpr int rateIndex(int fps, bool vsync) {
    constexpr int last = int(std::size(rates)) - 1;
    if (fps <= 0) return vsync ? 0 : last;
    int best = 1;
    for (int i = 2; i < last; ++i)
        if (std::max(rates[i].fps, fps) - std::min(rates[i].fps, fps) < std::max(rates[best].fps, fps) - std::min(rates[best].fps, fps)) best = i;
    return best;
}
inline constexpr double ratios[] = {0, 4.0/3, 16.0/9, 16.0/10, 21.0/9, 32.0/9};
inline const std::vector<std::string> aspects{"Screen", "4:3", "16:9", "16:10", "21:9", "32:9"};

inline std::string dimensions(Size size) {
    return std::to_string(size.first) + " x " + std::to_string(size.second);
}

struct Screen {
    Size native{1280, 720};
    Modes modes;

    double ratio(int aspect) const {
        return aspect ? ratios[aspect] : double(native.first) / native.second;
    }

    Modes choices(int aspect, bool window) const {
        const double r = ratio(aspect);
        Modes sizes{{0, 0}};
        auto add = [&](int height) {
            sizes.emplace_back(int(std::lround(height * r)), height);
        };
        for (int h : {480, 540, 600, 720, 768, 800, 900, 1080, 1200, 1440, 1600, 1800, 2160}) add(h);
        add(native.second);
        if (window) {
            for (auto [w, h] : modes) {
                // "21:9" monitors include both 2560x1080 and 3440x1440.
                if (w > 0 && h > 0 && (std::abs(w - h * r) <= 1 ||
                    (aspect == 4 && std::abs(w - h * r) <= h * r * .03)))
                    sizes.emplace_back(w, h);
            }
        }
        std::sort(sizes.begin(), sizes.end());
        sizes.erase(std::unique(sizes.begin(), sizes.end()), sizes.end());
        return sizes;
    }

    Size nearest(int aspect, int height, bool window) const {
        if (!height) return {};
        const auto sizes = choices(aspect, window);
        return *std::min_element(sizes.begin() + 1, sizes.end(), [height](Size a, Size b) {
            return std::abs(a.second - height) < std::abs(b.second - height);
        });
    }
};
} // namespace fsw::display
