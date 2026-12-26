#pragma once
// YuvFrameToRgba (the IPU colour conversion, IpuCsc) for the Vita's menu panels and the check of its movies (the
// movies themselves are converted by the texture unit), with the same bytes out.
// Red only depends on (Y, Cr) and blue on (Y, Cb): two 64 KiB tables filled from IpuCsc itself. Green is IpuCsc's
// value in integer thousandths, with its double arithmetic on exact halves. Exhaustively checked against IpuCsc
// for every Y, Cb, Cr. The per-pixel double-precision call into ipu.cpp cost 54 ms per 640x480 picture on the
// console, this 36 ms on one core (an all-integer version with three 64-bit multiplies per pixel was slower).
#include "media/ipu.h"
#include "media/mpeg2video.h"
#include <cstdint>
#include <memory>

namespace MMI {
class FastYuvToRgba {
    struct Tables {
        uint8_t r[256][256];  // [cr][y]
        uint8_t b[256][256];  // [cb][y]
        double y[256], gcb[256], gcr[256];
        int yFixed[256];  // 1164 * (Y - 16), Y below 16 as 16
    };
    std::unique_ptr<Tables> t;

    static uint8_t Green(double v) {
        // ipu.cpp Csc's channel() and Clamp8
        const int whole = int(v);
        const int rounded = whole + (v - whole >= 0.5);
        return uint8_t(rounded < 0 ? 0 : rounded > 255 ? 255 : rounded);
    }

    // Green in thousandths: round half up as Csc's channel() does, without a divide (the Cortex-A9 has none). A
    // sum of exactly x.5 is where the double arithmetic can land just below the half: those take IpuCsc's formula.
    template<class Exact>
    static uint8_t GreenFixed(int n, Exact exact) {
        if (n < 0) return 0;
        const uint32_t m = uint32_t(n) + 500;
        const uint32_t q = uint32_t((uint64_t(m) * 0x10624DD3u) >> 38);  // m / 1000 for m < 2^32
        if (m == q * 1000) return exact();
        return uint8_t(q > 255 ? 255 : q);
    }

public:
    FastYuvToRgba() : t(std::make_unique<Tables>()) {
        for (int y = 0; y < 256; ++y) {
            t->y[y] = 1.164 * (y < 16 ? 0 : y - 16);
            t->yFixed[y] = 1164 * (y < 16 ? 0 : y - 16);
            for (int c = 0; c < 256; ++c) {
                uint8_t r, g, b;
                IpuCsc(y, c, c, &r, &g, &b);
                t->r[c][y] = r;
                t->b[c][y] = b;
            }
        }
        for (int c = 0; c < 256; ++c) {
            t->gcb[c] = 0.391 * (c - 128);
            t->gcr[c] = 0.813 * (c - 128);
        }
    }

    // One pixel, the same bytes as IpuCsc (the IPU's macroblock conversion, ipu.cpp CscRgb32 / CscRgb16).
    void pixel(int y, int cb, int cr, uint8_t* r, uint8_t* g, uint8_t* b) const {
        const Tables& k = *t;
        *r = k.r[cr][y];
        *b = k.b[cb][y];
        *g = GreenFixed(k.yFixed[y] - 391 * (cb - 128) - 813 * (cr - 128),
                        [&] { return Green(k.y[y] - k.gcb[cb] - k.gcr[cr]); });
    }

    // One set of tables for every user (built on first use, 128 KiB).
    static const FastYuvToRgba& Shared() {
        static const FastYuvToRgba shared;
        return shared;
    }

    // Rows [first, last) of f into rgba (pitch in pixels, defaults to f.width), alpha 0x80 as YuvFrameToRgba.
    void rows(const YuvFrame& f, uint8_t* rgba, int first, int last, int pitch = 0) const {
        if (!pitch) pitch = f.width;
        const Tables& k = *t;
        for (int row = first; row < last; ++row) {
            const uint8_t* yl = f.y + size_t(row) * f.yStride;
            const uint8_t* cbl = f.cb + size_t(row / 2) * f.cStride;
            const uint8_t* crl = f.cr + size_t(row / 2) * f.cStride;
            uint8_t* o = rgba + size_t(row) * pitch * 4;
            for (int x = 0; x < f.width; x += 2) {
                const int cb = cbl[x / 2], cr = crl[x / 2];
                const uint8_t* rr = k.r[cr];
                const uint8_t* bb = k.b[cb];
                const double gcb = k.gcb[cb], gcr = k.gcr[cr];
                const int chroma = -391 * (cb - 128) - 813 * (cr - 128);
                for (int i = 0; i < 2 && x + i < f.width; ++i, o += 4) {
                    const int y = yl[x + i];
                    o[0] = rr[y];
                    o[1] = GreenFixed(k.yFixed[y] + chroma, [&] { return Green(k.y[y] - gcb - gcr); });
                    o[2] = bb[y];
                    o[3] = 0x80;
                }
            }
        }
    }

    // Rows [first, last) of f as the IPU's RGB16 output (IpuCore::CscRgb16 with the IDEC command's dither and no
    // alpha thresholds, the game's in-mission movies): little-endian A1B5G5R5, pitch in pixels.
    void rows16(const YuvFrame& f, uint8_t* out, int first, int last, int pitch = 0) const {
        if (!pitch) pitch = f.width;
        const Tables& k = *t;
        auto five = [](int v, int d) {
            v += d;
            return uint32_t(v < 0 ? 0 : v > 255 ? 255 : v) >> 3;
        };
        for (int row = first; row < last; ++row) {
            const uint8_t* yl = f.y + size_t(row) * f.yStride;
            const uint8_t* cbl = f.cb + size_t(row / 2) * f.cStride;
            const uint8_t* crl = f.cr + size_t(row / 2) * f.cStride;
            const int* dither = kIpuDither[row & 3];
            uint8_t* o = out + size_t(row) * pitch * 2;
            for (int x = 0; x < f.width; x += 2) {
                const int cb = cbl[x / 2], cr = crl[x / 2];
                const uint8_t* rr = k.r[cr];
                const uint8_t* bb = k.b[cb];
                const double gcb = k.gcb[cb], gcr = k.gcr[cr];
                const int chroma = -391 * (cb - 128) - 813 * (cr - 128);
                for (int i = 0; i < 2 && x + i < f.width; ++i, o += 2) {
                    const int y = yl[x + i], d = dither[(x + i) & 3];
                    const int g = GreenFixed(k.yFixed[y] + chroma, [&] { return Green(k.y[y] - gcb - gcr); });
                    const uint32_t v = five(rr[y], d) | five(g, d) << 5 | five(bb[y], d) << 10 | 0x8000u;
                    o[0] = uint8_t(v);
                    o[1] = uint8_t(v >> 8);
                }
            }
        }
    }
};
}  // namespace MMI
