// fx-ref: the full-screen effect passes (render/fs_effects.h) run by the GS-arithmetic CPU reference
// (engine/tests/reference/fx_cpu) on a draw target + Z buffer taken from a PCSX2 savestate, compared with the target
// the original produced. Checks the hand translation of the FSBLOOM / FSBLUR packets.
//
//   fx-ref brightness [--rect X Y W H] FRAME.png [FRAME.png ...]
//     Compare similarly framed captures without pixel alignment. Defaults to the entire image.
//     Use a rectangle in pixels from the top left to isolate sky or exclude bars and UI.
//     Report encoded luma percentiles and pixels reaching 255 or the top five-bit
//     band (248–255) in any channel. Band occupancy alone cannot prove clipping.
//   fx-ref grid FRAME.png [FRAME.png ...]
//     Count RGB components on the PAL five-bit grid in unscaled lossless captures.
//     A flat black frame also scores 100%. Use remap to verify the spatial pattern.
//   fx-ref checker FRAME.png [FRAME.png ...]
//     Mean even-minus-odd pixel parity by channel at output resolution. Opposite
//     phases cancel, so this detects a coherent checkerboard across the frame.
//   fx-ref checker-local FRAME.png [FRAME.png ...]
//     Scan every 32x32 patch for the largest absolute channel contrast.
//     Inspect the patch for scene detail.
//   fx-ref checker-pair [--require-alignment] BEFORE.png AFTER.png
//     Measure both aligned frames at the strongest local patch in BEFORE.
//   fx-ref checker-change [--require-alignment] BEFORE.png AFTER.png
//     Measure both at the largest absolute change in signed channel contrast.
//     Use aligned captures. A phase reversal also counts as a change.
//     Both paired commands warn if a nearby offset improves the 2x2-averaged
//     RGB match. This can also happen with blur. Coordinates stay fixed.
//     --require-alignment suppresses both measurements and returns 1 on a warning.
//   fx-ref pattern FRAME.png [FRAME.png ...]
//     Estimate PAL dither strength from a single uncropped automatic-aspect frame.
//     Scene detail can correlate with the matrix too. Use remap for an exact paired test.
//   fx-ref remap FULL.png DITHERED.png
//     Same static menu, automatic aspect and default brightness. Only change PS2 picture.
//     World effects change with that setting too, so use a scene without them.
//   fx-ref bloom IN EXPECTED OUT.png [intensity brightness scale]   IN / EXPECTED: prefixes of tools/pcsx2/gsmem.py raw
//   fx-ref blur IN EXPECTED OUT.png
//   fx-ref gpu NOFX.png DEPTH.png FX.png OUT.png [intensity brightness scale]
//
// IN.rgba / IN.z: the 640 x 448 target before the effect, EXPECTED.rgba after it (same game frame: see
// tools/pcsx2/pokestate.py). Prints per-channel differences over the frame and over the pixels the effect changed;
// OUT.png shows |ours - expected| x 8 (left) and |expected - in| x 8 (right).
// bloom: the input alpha is rebuilt as before FSBLOOM (0xff where Z = 0, the sky dome, else 0x80) because the
// reference states run FSBLOOM with a zero add (its alpha output overwrites the target's).
// gpu: checks the Vulkan backend against the reference: NOFX / FX are model-view --frame32 pictures of one scene
// without and with the effects (--no-fx), DEPTH its --depth24 picture; FSBLOOM then FSBLUR run on NOFX + DEPTH (alpha
// 0x80: no sky in these frames) and are compared with FX (RGB only: the frame's colour attachment keeps min(A, 0x80)).
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "reference/fx_cpu.h"
#include "render/display_remap.h"
#include "render/frame_layout.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

using namespace fsw;

namespace {

bool ReadAll(const std::string& path, std::vector<uint32_t>* out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    out->assign(640 * 448, 0);
    const size_t got = std::fread(out->data(), 4, out->size(), f);
    std::fclose(f);
    return got == out->size();
}

bool ReadPng(const char* path, std::vector<uint32_t>* out) {
    int w = 0, h = 0, n = 0;
    unsigned char* d = stbi_load(path, &w, &h, &n, 4);
    if (!d) return false;
    const bool ok = w == 640 && h == 448;
    if (ok) {
        out->resize(size_t(w) * size_t(h));
        std::memcpy(out->data(), d, out->size() * 4);
    }
    stbi_image_free(d);
    return ok;
}

struct Region { int x, y, width, height; };

int ReportBrightness(const char* path, const Region* region) {
    int w, h;
    auto* rgb = stbi_load(path, &w, &h, nullptr, 3);
    if (!rgb) {
        std::fprintf(stderr, "fx-ref brightness: cannot read %s\n", path);
        return 2;
    }
    const Region r = region ? *region : Region{0, 0, w, h};
    if (r.width <= 0 || r.height <= 0 || r.x > w - r.width || r.y > h - r.height) {
        std::fprintf(stderr, "fx-ref brightness: rectangle empty or outside %s (%dx%d)\n", path, w, h);
        stbi_image_free(rgb);
        return 2;
    }
    const size_t pixels = size_t(r.width) * r.height;
    std::array<size_t, 256> histogram{};
    size_t saturated = 0, topBand = 0;
    for (int y = r.y; y < r.y + r.height; ++y) {
        const auto* p = rgb + 3 * (size_t(y) * w + r.x);
        for (int x = 0; x < r.width; ++x, p += 3) {
            // Rec. 709 weights on display codes, rounded to the nearest level.
            ++histogram[(2126 * p[0] + 7152 * p[1] + 722 * p[2] + 5000) / 10000];
            const auto peak = std::max({p[0], p[1], p[2]});
            if (peak == 255) ++saturated;
            if (peak >= 248) ++topBand;
        }
    }
    stbi_image_free(rgb);
    auto percentile = [&](unsigned percent) {
        const uint64_t rank = (uint64_t(pixels) * percent + 99) / 100;
        size_t count = 0;
        for (int level = 0; level < 256; ++level) {
            count += histogram[level];
            if (count >= rank) return level;
        }
        return 255;
    };
    if (region) std::printf("%dx%d+%d+%d ", r.width, r.height, r.x, r.y);
    std::printf("%s luma p10/p50/p90/p99 %d %d %d %d any channel at 255 %.3f%% at 248-255 %.3f%%\n",
                path, percentile(10), percentile(50), percentile(90), percentile(99),
                100.0 * double(saturated) / double(pixels), 100.0 * double(topBand) / double(pixels));
    return 0;
}

int ReportGrid(const char* path) {
    int w, h;
    auto* rgb = stbi_load(path, &w, &h, nullptr, 3);
    if (!rgb) {
        std::fprintf(stderr, "fx-ref grid: cannot read %s\n", path);
        return 2;
    }
    const size_t samples = size_t(w) * h * 3;
    size_t aligned = 0;
    for (size_t i = 0; i < samples; ++i) {
        if ((rgb[i] & 7) == 0) ++aligned;
    }
    stbi_image_free(rgb);
    std::printf("%s RGB component samples on 5-bit grid %.3f%%\n", path, 100.0 * double(aligned) / double(samples));
    return 0;
}

// Pair complete diagonals only. Horizontal and vertical stripes cancel
// even for an odd-sized capture, as do constant and linear gradients.
std::array<double, 3> CheckerContrast(const uint8_t* rgb, size_t stride, int w, int h) {
    int64_t contrast[3] = {};
    for (int y = 0; y + 1 < h; y += 2) {
        const auto* p = rgb + size_t(y) * stride;
        for (int x = 0; x + 1 < w; x += 2, p += 6) {
            for (size_t c = 0; c < 3; ++c)
                contrast[c] += p[c] - p[c + 3] + p[stride + c + 3] - p[stride + c];
        }
    }
    const double samples = 2.0 * (w / 2) * (h / 2);
    return {contrast[0] / samples, contrast[1] / samples, contrast[2] / samples};
}

struct CheckerPatch {
    int x, y;
};

constexpr int kPatchSide = 32;

CheckerPatch StrongestPatch(const uint8_t* rgb, size_t stride, int w, int h, const uint8_t* other = nullptr) {
    // Slide a signed sum down each column, then across the row. The even
    // window size means entering and leaving pixels have the same sign.
    std::vector<std::array<int, 3>> columns(w);
    CheckerPatch best{};
    int peak = 0;
    for (int y = 0; y < h; ++y) {
        const auto* row = rgb + y * stride;
        const auto* old = y >= kPatchSide ? row - kPatchSide * stride : nullptr;
        const auto* next = other ? other + y * stride : nullptr;
        const auto* previous = next && old ? next - kPatchSide * stride : nullptr;
        std::array<int, 3> sum{};
        for (int x = 0; x < w; ++x) {
            const int sign = (x + y) % 2 ? -1 : 1;
            for (int c = 0; c < 3; ++c) {
                const int i = 3 * x + c;
                // Subtract before accumulating to cancel unchanged detail without
                // rounding or clipping negative differences to eight bits.
                int delta = row[i] - (old ? old[i] : 0);
                if (next) delta -= next[i] - (previous ? previous[i] : 0);
                columns[x][c] += sign * delta;
                if (y + 1 < kPatchSide) continue;
                sum[c] += columns[x][c];
                if (x >= kPatchSide) sum[c] -= columns[x - kPatchSide][c];
                if (x + 1 >= kPatchSide && std::abs(sum[c]) > peak) {
                    peak = std::abs(sum[c]);
                    best = {x + 1 - kPatchSide, y + 1 - kPatchSide};
                }
            }
        }
    }
    return best;
}

void PrintChecker(const char* path, const uint8_t* rgb, int w, int h, const CheckerPatch* patch) {
    const size_t stride = size_t(w) * 3;
    std::array<double, 3> result{};
    if (patch) {
        constexpr int side = kPatchSide;
        const int px = patch->x, py = patch->y;
        result = CheckerContrast(rgb + py * stride + px * 3, stride, side, side);
        // Report parity relative to the frame even at odd edge offsets.
        if ((px + py) % 2) for (double& channel : result) channel = -channel;
        std::printf("%s %dx%d+%d+%d", path, side, side, px, py);
    } else {
        result = CheckerContrast(rgb, stride, w, h);
        std::printf("%s", path);
    }
    std::printf(" checker RGB contrast %.5f %.5f %.5f\n", result[0], result[1], result[2]);
}

bool CheckAlignment(const char* path, const uint8_t* before, const uint8_t* after, int w, int h, CheckerPatch patch) {
    // Average adjacent 2x2 blocks to cancel alternating contrast, including
    // phase reversals. Keep sums integral until reporting error per channel.
    constexpr int radius = 12;
    const size_t stride = size_t(w) * 3;
    auto error = [&](int dx, int dy) {
        int sum = 0;
        for (int y = patch.y; y < patch.y + kPatchSide; y += 2) {
            const auto* a = before + y * stride + patch.x * 3;
            const auto* b = after + (y + dy) * stride + (patch.x + dx) * 3;
            for (int x = 0; x < kPatchSide * 3; x += 6) {
                for (int c = x; c < x + 3; ++c) {
                    auto block = [&](const uint8_t* p) {
                        return p[c] + p[c + 3] + p[stride + c] + p[stride + c + 3];
                    };
                    sum += std::abs(block(a) - block(b));
                }
            }
        }
        return sum;
    };
    const int original = error(0, 0);
    int best = original, dx = 0, dy = 0;
    for (int j = std::max(-radius, -patch.y); j <= std::min(radius, h - kPatchSide - patch.y); ++j) {
        for (int i = std::max(-radius, -patch.x); i <= std::min(radius, w - kPatchSide - patch.x); ++i) {
            if (!best) break;
            const int candidate = error(i, j);
            if (candidate < best) {
                best = candidate;
                dx = i;
                dy = j;
            }
        }
    }
    constexpr double samples = kPatchSide * kPatchSide * 3;
    if (best < original)
        std::fprintf(stderr, "%s: check alignment at (%d,%d), 2x2 RGB MAE %.4f falls to %.4f at offset (%+d,%+d)\n",
                     path, patch.x, patch.y, original / samples, best / samples, dx, dy);
    return best == original;
}

int MeasureChecker(const char* path, bool local, const char* second = nullptr, bool change = false,
                   bool requireAlignment = false) {
    const int side = local ? kPatchSide : 2;
    int w, h;
    auto* rgb = stbi_load(path, &w, &h, nullptr, 3);
    if (!rgb || w < side || h < side) {
        std::fprintf(stderr, "fx-ref checker: need at least %dx%d pixels in %s\n", side, side, path);
        stbi_image_free(rgb);
        return 2;
    }
    int w2, h2;
    auto* other = second ? stbi_load(second, &w2, &h2, nullptr, 3) : nullptr;
    if (second && (!other || w2 != w || h2 != h)) {
        std::fprintf(stderr, "fx-ref checker: %s unreadable or frame dimensions differ\n", second);
        stbi_image_free(rgb);
        stbi_image_free(other);
        return 2;
    }
    CheckerPatch patch{};
    if (local) patch = StrongestPatch(rgb, size_t(w) * 3, w, h, change ? other : nullptr);
    const bool aligned = !other || CheckAlignment(second, rgb, other, w, h, patch);
    const bool report = aligned || !requireAlignment;
    if (report) {
        PrintChecker(path, rgb, w, h, local ? &patch : nullptr);
        if (other) PrintChecker(second, other, w, h, &patch);
    }
    stbi_image_free(rgb);
    stbi_image_free(other);
    return report ? 0 : 1;
}

template<bool local>
int ReportChecker(const char* path) {
    return MeasureChecker(path, local);
}

int ReportPattern(const char* path) {
    int w, h;
    auto* rgb = stbi_load(path, &w, &h, nullptr, 3);
    if (!rgb) {
        std::fprintf(stderr, "fx-ref pattern: cannot read %s\n", path);
        return 2;
    }
    const auto layout = render::ComputeFrameLayout(w, h);
    const int rw = int(std::round(layout.rectW)), rh = int(std::round(layout.rectH));
    const int left = int(std::round(layout.rectX)), top = int(std::round(layout.rectY));
    constexpr int width = render::kDisplayWidth, height = render::kDisplayHeight;
    if (rw < width || rh < height) {
        std::fprintf(stderr, "fx-ref pattern: %s cannot resolve the PAL grid\n", path);
        stbi_image_free(rgb);
        return 2;
    }
    // Sample one pixel per display cell in the central 4:3 region. Counting every
    // output pixel would overweight the larger cells at non-integer scales.
    // Fit mean RGB against DIMX with an intercept. Each complete tile has the
    // same distribution, so a constant tile contributes zero to the numerator.
    int64_t product = 0, energy = 0;
    for (int y = 0; y < height; ++y) {
        const int py = top + int((y + 0.5) * rh / height);
        for (int x = 0; x < width; ++x) {
            const int px = left + int((x + 0.5) * rw / width);
            const auto* pixel = rgb + (size_t(py) * w + px) * 3;
            const int weight = 2 * render::kDitherMatrix[y & 3][x & 3] + 1;  // twice (DIMX - mean)
            product += weight * (pixel[0] + pixel[1] + pixel[2]);
            energy += weight * weight;
        }
    }
    stbi_image_free(rgb);
    std::printf("%s RGB levels per DIMX step %.5f\n", path, 2.0 * double(product) / (3.0 * double(energy)));
    return 0;
}

// Compare the final output against the PAL matrix at each pixel centre. Floor also
// handles negative display coordinates in the extended left margin.
int CheckRemap(const char* full, const char* dithered) {
    int w, h, dw, dh;
    auto* src = stbi_load(full, &w, &h, nullptr, 3);
    auto* dst = stbi_load(dithered, &dw, &dh, nullptr, 3);
    if (!src || !dst || w != dw || h != dh) {
        std::fprintf(stderr, "fx-ref remap: need two readable pictures of equal size\n");
        stbi_image_free(src);
        stbi_image_free(dst);
        return 2;
    }
    const auto layout = render::ComputeFrameLayout(w, h);
    const int left = int(std::round(layout.rectX)), top = int(std::round(layout.rectY));
    const double rw = std::round(double(layout.rectW));
    const double rh = std::round(double(layout.rectH));
    size_t differences = 0;
    for (int y = 0; y < h; ++y) {
        const int dy = int(std::floor((y - top + 0.5) * render::kDisplayHeight / rh));
        for (int x = 0; x < w; ++x) {
            const int dx = int(std::floor((x - left + 0.5) * render::kDisplayWidth / rw));
            const size_t pixel = (size_t(y) * w + x) * 3;
            for (size_t c = pixel; c < pixel + 3; ++c) {
                if (render::Remap16Channel(src[c], dx, dy) == dst[c]) continue;
                ++differences;
                break;
            }
        }
    }
    stbi_image_free(src);
    stbi_image_free(dst);
    std::printf("%dx%d: %zu pixels differ from PAL remap\n", w, h, differences);
    return differences ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc >= 3) {
        const std::string command = argv[1];
        if (command == "brightness") {
            Region region{};
            int first = 2;
            if (std::strcmp(argv[first], "--rect") == 0) {
                if (argc < 8) {
                    std::fprintf(stderr, "expected --rect X Y W H FRAME.png [FRAME.png ...]\n");
                    return 2;
                }
                ++first;
                for (int* field : {&region.x, &region.y, &region.width, &region.height}) {
                    const char* value = argv[first++];
                    const char* end = value + std::strlen(value);
                    const auto result = std::from_chars(value, end, *field);
                    if (result.ec != std::errc{} || result.ptr != end || *field < 0) {
                        std::fprintf(stderr, "invalid rectangle coordinate: %s\n", value);
                        return 2;
                    }
                }
            }
            int status = 0;
            for (int i = first; i < argc; ++i) status |= ReportBrightness(argv[i], first == 2 ? nullptr : &region);
            return status;
        }
        auto report = command == "checker" ? ReportChecker<false> : command == "checker-local" ? ReportChecker<true>
                                         : command == "pattern" ? ReportPattern
                                         : command == "grid" ? ReportGrid : nullptr;
        if (report) {
            int status = 0;
            for (int i = 2; i < argc; ++i) status |= report(argv[i]);
            return status;
        }
    }
    const bool change = argc >= 2 && std::strcmp(argv[1], "checker-change") == 0;
    const bool pair = change || (argc >= 2 && std::strcmp(argv[1], "checker-pair") == 0);
    if (argc == 5 && pair && std::strcmp(argv[2], "--require-alignment") == 0)
        return MeasureChecker(argv[3], true, argv[4], change, true);
    if (argc == 4 && pair) return MeasureChecker(argv[2], true, argv[3], change);
    if (argc == 4 && std::strcmp(argv[1], "remap") == 0) return CheckRemap(argv[2], argv[3]);
    if (argc < 5 || pair) {
        std::fprintf(stderr, "usage: fx-ref brightness [--rect X Y W H] FRAME.png [FRAME.png ...]\n"
                             "       fx-ref grid FRAME.png [FRAME.png ...]\n"
                             "       fx-ref checker|checker-local FRAME.png [FRAME.png ...]\n"
                             "       fx-ref checker-pair|checker-change [--require-alignment] BEFORE.png AFTER.png\n"
                             "       fx-ref pattern FRAME.png [FRAME.png ...]\n"
                             "       fx-ref remap FULL.png DITHERED.png\n"
                             "       fx-ref bloom|blur IN EXPECTED OUT.png [intensity brightness scale]\n"
                             "       fx-ref gpu NOFX.png DEPTH.png FX.png OUT.png [intensity brightness scale]\n");
        return 2;
    }
    const std::string kind = argv[1];
    ref::FxImage frame;
    frame.width = 640, frame.height = 448;
    std::vector<uint32_t> z, expected;
    if (kind == "gpu") {
        if (argc < 6 || !ReadPng(argv[2], &frame.px) || !ReadPng(argv[3], &z) || !ReadPng(argv[4], &expected)) {
            std::fprintf(stderr, "fx-ref gpu: cannot read the pictures (640 x 448)\n");
            return 1;
        }
        for (uint32_t& p : frame.px) p = (p & 0xffffff) | 0x80u << 24;
        for (uint32_t& p : z) p &= 0xffffff;
        const std::vector<uint32_t> input = frame.px;
        render::BloomParams bp;
        if (argc > 8) bp.intensity = float(std::atof(argv[6])), bp.brightness = float(std::atof(argv[7])), bp.intensityScale = float(std::atof(argv[8]));
        ref::RunFxCpu(render::BloomPasses(bp, render::FxFrame{}), &frame, z);
        std::vector<ref::FxImage> blurTargets;
        ref::RunFxCpu(render::BlurPasses(render::BlurParams{}, render::FxFrame{}), &frame, z, &blurTargets);
        if (const char* at = std::getenv("FX_REF_AT")) {  // "x,y": the blur's render targets around a frame pixel
            int px = 0, py = 0;
            std::sscanf(at, "%d,%d", &px, &py);
            for (size_t t = 0; t < blurTargets.size(); ++t)
                for (int x = px / 2 - 2; x <= px / 2 + 2; ++x)
                    std::printf("  target %zu (%d, %d): %08x\n", t + 1, x, py / 2, blurTargets[t].px[size_t(py / 2) * 320 + size_t(x)]);
            for (int x = px - 3; x <= px + 3; ++x) std::printf("  frame (%d, %d): %08x z %06x\n", x, py, frame.px[size_t(py) * 640 + size_t(x)], z[size_t(py) * 640 + size_t(x)]);
        }
        long hist[3][6] = {}, changed = 0, changedExact = 0;
        double sum[3] = {}, sumChanged = 0;
        std::vector<uint8_t> img(size_t(1280) * 448 * 3);
        for (size_t i = 0; i < frame.px.size(); ++i) {
            bool effect = false, exact = true;
            for (int c = 0; c < 3; ++c) {
                const int o = int((frame.px[i] >> (8 * c)) & 0xff), e = int((expected[i] >> (8 * c)) & 0xff),
                          in = int((input[i] >> (8 * c)) & 0xff);
                const int d = std::abs(o - e);
                hist[c][d == 0 ? 0 : d <= 1 ? 1 : d <= 2 ? 2 : d <= 4 ? 3 : d <= 8 ? 4 : 5]++;
                sum[c] += d;
                effect |= o != in;
                exact &= d == 0;
                sumChanged += d;
                const size_t x = i % 640, y = i / 640;
                img[(y * 1280 + x) * 3 + size_t(c)] = uint8_t(std::min(255, d * 8));
                img[(y * 1280 + 640 + x) * 3 + size_t(c)] = uint8_t(std::min(255, std::abs(e - in) * 8));
            }
            if (effect) ++changed, changedExact += exact ? 1 : 0;
        }
        if (std::getenv("FX_REF_OUTLIERS")) {  // where the backend differs by more than 8
            int shown = 0;
            for (size_t i = 0; i < frame.px.size() && shown < 40; ++i) {
                int dmax = 0;
                for (int c = 0; c < 3; ++c)
                    dmax = std::max(dmax, std::abs(int((frame.px[i] >> (8 * c)) & 0xff) - int((expected[i] >> (8 * c)) & 0xff)));
                if (dmax <= 8) continue;
                std::printf("  (%zu, %zu) reference %06x backend %06x input %06x z %06x\n", i % 640, i / 640,
                            frame.px[i] & 0xffffff, expected[i] & 0xffffff, input[i] & 0xffffff, z[i]);
                ++shown;
            }
        }
        for (int c = 0; c < 3; ++c)
            std::printf("fx-ref gpu %c: mean |d| %.3f, |d| = 0: %ld, 1: %ld, 2: %ld, 3-4: %ld, 5-8: %ld, > 8: %ld\n", "RGB"[c],
                        sum[c] / (640.0 * 448.0), hist[c][0], hist[c][1], hist[c][2], hist[c][3], hist[c][4], hist[c][5]);
        std::printf("fx-ref gpu: %ld pixels changed by the reference, the backend equal on %ld\n", changed, changedExact);
        (void)sumChanged;
        stbi_write_png(argv[5], 1280, 448, 3, img.data(), 1280 * 3);
        return 0;
    }
    if (!ReadAll(std::string(argv[2]) + ".rgba", &frame.px) || !ReadAll(std::string(argv[2]) + ".z", &z) ||
        !ReadAll(std::string(argv[3]) + ".rgba", &expected)) {
        std::fprintf(stderr, "fx-ref: cannot read the dumps\n");
        return 1;
    }
    const std::vector<uint32_t> input = frame.px;
    render::FxSetup setup;
    if (kind == "bloom") {
        render::BloomParams bp;
        bp.intensity = argc > 5 ? float(std::atof(argv[5])) : 0.10977362f;
        bp.brightness = argc > 6 ? float(std::atof(argv[6])) : 0.91503263f;
        bp.intensityScale = argc > 7 ? float(std::atof(argv[7])) : 1.5f;
        for (size_t i = 0; i < frame.px.size(); ++i) frame.px[i] = (frame.px[i] & 0xffffff) | (z[i] == 0 ? 0xffu : 0x80u) << 24;
        uint8_t a = 0, b = 0;
        render::BloomFix(bp, &a, &b);
        std::printf("fx-ref bloom: FIX first copy %u, final add %u\n", a, b);
        setup = render::BloomPasses(bp, render::FxFrame{});
    } else {
        setup = render::BlurPasses(render::BlurParams{}, render::FxFrame{});
    }
    ref::RunFxCpu(setup, &frame, z);
    long hist[4][6] = {};
    long changed = 0, changedExact = 0;
    double sum[4] = {}, sumChanged[3] = {};
    std::vector<uint8_t> img(size_t(1280) * 448 * 3);
    for (int y = 0; y < 448; ++y)
        for (int x = 0; x < 640; ++x) {
            const size_t i = size_t(y) * 640 + size_t(x);
            const uint32_t o = frame.px[i], e = expected[i], in = input[i];
            bool effect = false, exact = true;
            for (int c = 0; c < 4; ++c) {
                const int d = std::abs(int((o >> (8 * c)) & 0xff) - int((e >> (8 * c)) & 0xff));
                hist[c][d == 0 ? 0 : d <= 1 ? 1 : d <= 2 ? 2 : d <= 4 ? 3 : d <= 8 ? 4 : 5]++;
                sum[c] += d;
                if (c < 3) {
                    const int de = std::abs(int((e >> (8 * c)) & 0xff) - int((in >> (8 * c)) & 0xff));
                    effect |= de != 0;
                    exact &= d == 0;
                    img[(size_t(y) * 1280 + size_t(x)) * 3 + size_t(c)] = uint8_t(std::min(255, d * 8));
                    img[(size_t(y) * 1280 + 640 + size_t(x)) * 3 + size_t(c)] = uint8_t(std::min(255, de * 8));
                }
            }
            if (effect) {
                ++changed;
                changedExact += exact ? 1 : 0;
                for (int c = 0; c < 3; ++c) sumChanged[c] += std::abs(int((o >> (8 * c)) & 0xff) - int((e >> (8 * c)) & 0xff));
            }
        }
    const char* names = "RGBA";
    for (int c = 0; c < 4; ++c)
        std::printf("fx-ref %s %c: mean |d| %.3f, |d| = 0: %ld, 1: %ld, 2: %ld, 3-4: %ld, 5-8: %ld, > 8: %ld\n", kind.c_str(),
                    names[c], sum[c] / (640.0 * 448.0), hist[c][0], hist[c][1], hist[c][2], hist[c][3], hist[c][4], hist[c][5]);
    std::printf("fx-ref %s: %ld pixels changed by the original's effect, ours equal on %ld, mean |d| there R %.3f G %.3f "
                "B %.3f\n", kind.c_str(), changed, changedExact, changed ? sumChanged[0] / double(changed) : 0.0,
                changed ? sumChanged[1] / double(changed) : 0.0, changed ? sumChanged[2] / double(changed) : 0.0);
    stbi_write_png(argv[4], 1280, 448, 3, img.data(), 1280 * 3);
    return 0;
}
