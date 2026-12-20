#pragma once
// [vita] movie_check = 1 (development): every in-game movie's prepared AVC (vita/video/) through the hardware decoder
// before the game starts, against the archive's own IPU frames. Every picture goes through the decoder in order
// (the samples converted, the pictures between them decoded only), then a loop restart, a jump and a step back.
// Each sample picture is compared with the IPU decode of the same frame (PSNR over R, G, B): a wrong, missing or
// damaged picture shows as a low value. One boot.log line per movie and a summary.
#include "bolt/bolt.h"
#include "media/ipustream.h"
#include "platform/vita_movie.h"
#include "video/video_table.h"
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <vector>

namespace fsw::vita {
inline double moviePsnr(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, int bpp) {
    double sum = 0;
    size_t n = 0;
    auto rgb = [bpp](const uint8_t* p, int c) -> int {
        if (bpp == 4) return p[c];
        const unsigned v = p[0] | p[1] << 8;
        return int((v >> (5 * c)) & 31) << 3;
    };
    for (size_t i = 0; i + bpp <= a.size(); i += bpp)
        for (int c = 0; c < 3; ++c) {
            const double d = rgb(&a[i], c) - rgb(&b[i], c);
            sum += d * d;
            ++n;
        }
    return sum ? 10.0 * std::log10(255.0 * 255.0 * double(n) / sum) : 99.0;
}

inline bool checkMovies(const std::filesystem::path& root) {
    MMI::BOLTLib* raw = nullptr;
    if (!MMI::OpenBOLTLib(&raw, MMI::DefaultBOLTProcs(), (root / "BOLT/MMIVIDEF.BLT").string())) {
        std::fprintf(stderr, "movie check: no BOLT/MMIVIDEF.BLT\n");
        return false;
    }
    auto close = [](MMI::BOLTLib* lib) { MMI::CloseBOLTLib(&lib); };
    std::unique_ptr<MMI::BOLTLib, decltype(close)> lib(raw, close);
    const bool usa = !lib->groups.empty() && lib->groups[0].entry.numMembers == 19;
    bool all = true;
    unsigned movies = 0;
    auto check = [&](const VideoEntry& v, int flags, bool full) {
        // flags 1: RGB32 (the shell's movies); 0: the IPU's dithered RGB16 (a mission's: Chapter 1's intro, the finale)
        MMI::IPUSTREAM stream(flags);
        if (!stream.Open(raw, MMI::BOLTId(0, uint32_t(VideoStreamMember(v, usa))))) {
            std::fprintf(stderr, "movie check %s: the IPU stream does not open; FAIL\n", v.name);
            return false;
        }
        const int w = stream.Width(), h = stream.Height(), n = stream.NumFrames(), bpp = stream.BytesPerPixel();
        const uint64_t start = sceKernelGetProcessTimeWide();
        AvcFrames frames;
        frames.name = v.name;
        if (!frames.open(root / ipuMoviePath(v.name), w, h, n, bpp)) {
            std::fprintf(stderr, "movie check %s: no prepared AVC for %dx%d x %d; FAIL\n", v.name, w, h, n);
            return false;
        }
        std::vector<uint8_t> ours(size_t(w) * h * bpp), ipu(ours.size());
        double worst = 99;
        int worstAt = -1, samples = 0;
        bool ok = true;
        auto sample = [&](int index) {
            if (!frames.decode(index, ours.data()) || !stream.DecodeFrameTo(index, ipu.data())) {
                std::fprintf(stderr, "movie check %s: picture %d failed\n", v.name, index);
                ok = false;
                return;
            }
            ++samples;
            const double psnr = moviePsnr(ours, ipu, bpp);
            if (psnr < worst) worst = psnr, worstAt = index;
        };
        // the first pictures, 16 across and the last 8 (the decoder's drain at the end), in increasing order: every
        // access unit goes through the decoder; then a loop's restart, a jump forward past the next IDR, a step back
        std::vector<int> order = {0, 1, 2};
        if (full) {
            for (int k = 1; k < 16; ++k) order.push_back(n * k / 16);
            for (int k = 8; k >= 1; --k) order.push_back(n - k);
        }
        int last = -1;
        for (int index : order) {
            if (index <= last || index >= n || !ok) continue;
            // (full: every picture before it through the decoder too, in order)
            for (int i = last + 1; full && i < index && ok; ++i)
                if (!frames.reach(i)) {
                    std::fprintf(stderr, "movie check %s: picture %d does not decode\n", v.name, i);
                    ok = false;
                }
            if (ok) sample(last = index);
        }
        const bool sequential = ok && (!full || last == n - 1);
        if (full)
            for (int index : {0, n / 2, n / 3, n / 3 + 1})
                if (ok) sample(index);
        const double ms = double(sceKernelGetProcessTimeWide() - start) / 1000.0;
        const bool pass = ok && sequential && worst >= 30.0;
        std::fprintf(stderr, "movie check %s: %dx%d, %d bytes per pixel, %s, %d compared, lowest PSNR %.1f dB "
                     "(picture %d), %s, %.0f ms; %s\n", v.name, w, h, bpp,
                     full ? "every picture through the decoder" : "first pictures", samples, worst, worstAt,
                     full ? (ok ? "seeks ok" : "seeks failed") : (ok ? "ok" : "failed"), ms, pass ? "PASS" : "FAIL");
        return pass;
    };
    for (const auto& v : kVideoTable) {
        if (v.type != 1 || v.member < 0 || v.panelReel()) continue;
        ++movies;
        all = check(v, 1, true) && all;
        all = check(v, 0, false) && all;
    }
    std::fprintf(stderr, "movie check: %u movies, %s\n", movies, all ? "all PASS" : "FAIL");
    return all;
}
}
