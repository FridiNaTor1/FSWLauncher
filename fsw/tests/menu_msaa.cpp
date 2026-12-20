// Compare RGB, ignoring the renderer's alpha channel. MSAA changes coverage along edges, so a changed
// pixel should lie in the colour range of its neighbours in the single-sample shot.
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "stb_image.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <memory>

namespace {
constexpr int width = 1920, height = 1080;
using Image = std::unique_ptr<stbi_uc, decltype(&stbi_image_free)>;

Image load(const char* file) {
    int w, h, channels;
    Image image(stbi_load(file, &w, &h, &channels, 3), stbi_image_free);
    if (!image || w != width || h != height) {
        std::fprintf(stderr, "Missing or invalid 1080p screenshot %s\n", file);
        std::exit(1);
    }
    return image;
}
}

int main(int argc, char** argv) {
    if (argc != 3) return 1;
    auto reference = load(argv[1]), actual = load(argv[2]);
    const auto* a = reference.get();
    const auto* b = actual.get();
    int changed = 0, outside = 0;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const int start = (y * width + x) * 3;
            bool different = false;
            for (int i = start; i < start + 3; ++i) {
                if (std::abs(a[i] - b[i]) <= 8) continue;  // quantisation and filtering
                different = true;
                int lo = a[i], hi = a[i];
                for (int dy = std::max(-y, -1); dy <= std::min(1, height - 1 - y); ++dy)
                    for (int dx = std::max(-x, -1); dx <= std::min(1, width - 1 - x); ++dx) {
                        const int v = a[i + (dy * width + dx) * 3];
                        lo = std::min(lo, v);
                        hi = std::max(hi, v);
                    }
                if (b[i] < lo - 8 || b[i] > hi + 8) {
                    ++outside;
                    break;
                }
            }
            changed += different;
        }
    }
    std::printf("%s: %d changed pixels, %d outside the local range\n", argv[2], changed, outside);
    // Allow isolated subpixel details absent at pixel centres. Reject identical shots (AA silently off),
    // widespread changes (>2%) or more than 0.05% outside the edge envelope.
    return changed == 0 || changed > width * height / 50 || outside > width * height / 2000;
}
