#pragma once

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

namespace fsw::display {
using Size = std::pair<int, int>;
using Modes = std::vector<Size>;
inline constexpr int frameCaps[] = {0, 30, 50, 60, 120, 144, 165, 240};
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
