#include "reference/fx_cpu.h"

#include <utility>

#include <algorithm>
#include <cmath>

namespace fsw::ref {
namespace {

using namespace fsw::render;

uint32_t Ch(uint32_t c, int i) { return (c >> (8 * i)) & 0xff; }

uint32_t Fetch(const FxImage& img, int x, int y) {
    x = std::clamp(x, 0, img.width - 1);
    y = std::clamp(y, 0, img.height - 1);
    return img.px[size_t(y) * size_t(img.width) + size_t(x)];
}

// GS bilinear: u, v in texels (texel k centred on k + 0.5), 4-bit weights
uint32_t Sample(const FxImage& img, float u, float v, bool linear, bool clutAlpha) {
    auto clut = [](uint32_t a) { return a < 2 ? 0x80u : a >> 1; };
    if (!linear) {
        uint32_t c = Fetch(img, int(std::floor(u)), int(std::floor(v)));
        if (clutAlpha) c = (c & 0xffffff) | clut(c >> 24) << 24;
        return c;
    }
    const int U = int(std::floor(u * 16.0f)) - 8, V = int(std::floor(v * 16.0f)) - 8;
    const int x = U >> 4, y = V >> 4, fu = U & 15, fv = V & 15;
    uint32_t t[4] = {Fetch(img, x, y), Fetch(img, x + 1, y), Fetch(img, x, y + 1), Fetch(img, x + 1, y + 1)};
    if (clutAlpha)
        for (uint32_t& c : t) c = (c & 0xffffff) | clut(c >> 24) << 24;
    const int w[4] = {(16 - fu) * (16 - fv), fu * (16 - fv), (16 - fu) * fv, fu * fv};
    uint32_t out = 0;
    for (int i = 0; i < 4; ++i) {
        int s = 0;
        for (int k = 0; k < 4; ++k) s += int(Ch(t[k], i)) * w[k];
        out |= uint32_t(std::min(s >> 8, 255)) << (8 * i);
    }
    return out;
}

int Factor(BlendFactor f, int as, int ad, int fix) {
    switch (f) {
    case BlendFactor::Zero: return 0;
    case BlendFactor::One: return 128;
    case BlendFactor::SrcAlpha: return as;
    case BlendFactor::OneMinusSrcAlpha: return 128 - as;
    case BlendFactor::DstAlpha: return ad;
    case BlendFactor::OneMinusDstAlpha: return 128 - ad;
    case BlendFactor::Constant: return fix;
    case BlendFactor::OneMinusConstant: return 128 - fix;
    }
    return 0;
}

// The four GS equations the effects use, recognised from the native blend: Cs F, Cs F + Cd, (Cd - Cs) F + Cs
int Blend(const BlendDesc& b, int cs, int cd, int as, int ad) {
    const int fix = int(std::lround(b.constant * 128.0f));
    if (b.src == BlendFactor::OneMinusConstant || b.src == BlendFactor::OneMinusDstAlpha) {
        const int c = b.src == BlendFactor::OneMinusConstant ? fix : ad;
        return std::clamp((((cd - cs) * c) >> 7) + cs, 0, 255);
    }
    const int v = ((cs * Factor(b.src, as, ad, fix)) >> 7) + ((cd * Factor(b.dst, as, ad, fix)) >> 7);
    return std::clamp(v, 0, 255);
}

}  // namespace

void RunFxCpu(const FxSetup& setup, FxImage* frame, const std::vector<uint32_t>& z, std::vector<FxImage>* targetsOut) {
    std::vector<FxImage> targets;
    for (const FxTargetDesc& t : setup.targets) {
        FxImage img;
        img.width = t.width, img.height = t.height;
        img.px.assign(size_t(t.width) * size_t(t.height), 0);
        targets.push_back(img);
    }
    for (const FxPass& p : setup.passes) {
        FxImage& dst = p.target == 0 ? *frame : targets[size_t(p.target - 1)];
        // the source as it is when the pass starts (the passes never read what they write)
        const FxImage src = p.source == FxSource::Frame ? *frame
                            : p.source == FxSource::Target ? targets[size_t(p.sourceTarget - 1)] : FxImage{};
        for (const FxQuad& q : p.quads) {
            const int px0 = std::max(0, int(std::ceil(q.x0))), px1 = std::min(dst.width, int(std::ceil(q.x1)));
            const int py0 = std::max(0, int(std::ceil(q.y0))), py1 = std::min(dst.height, int(std::ceil(q.y1)));
            const float dudx = (q.u1 - q.u0) / (q.x1 - q.x0), dvdy = (q.v1 - q.v0) / (q.y1 - q.y0);
            for (int y = py0; y < py1; ++y)
                for (int x = px0; x < px1; ++x) {
                    uint32_t& d = dst.px[size_t(y) * size_t(dst.width) + size_t(x)];
                    const uint32_t zb = p.target == 0 ? z[size_t(y) * size_t(dst.width) + size_t(x)] : 0;
                    if (p.mode == FxMode::DepthAlpha) {
                        const uint32_t a = ((zb >> 8) & 0xfe) | ((d >> 24) & 1);
                        d = (d & 0xffffff) | a << 24;
                        continue;
                    }
                    const float u = q.u0 + (float(x) - q.x0) * dudx, v = q.v0 + (float(y) - q.y0) * dvdy;
                    uint32_t c = 0;
                    const uint32_t col = uint32_t(p.colour[0]) | uint32_t(p.colour[1]) << 8 | uint32_t(p.colour[2]) << 16 |
                                         uint32_t(p.colour[3]) << 24;
                    if (p.mode == FxMode::Colour) {
                        c = col;
                    } else if (p.mode == FxMode::AlphaClut) {
                        const uint32_t t = Sample(src, u, v, p.linear, true);
                        c = (Fetch(src, x, y) & 0xffffff) | (t & 0xff000000u);
                    } else {
                        const uint32_t t = Sample(src, u, v, p.linear, false);
                        if (p.mode == FxMode::Decal) {
                            c = (t & 0xffffff) | (p.texAlpha ? t & 0xff000000u : col & 0xff000000u);
                        } else {
                            c = 0;
                            for (int i = 0; i < 3; ++i) c |= std::min((Ch(col, i) * Ch(t, i)) >> 7, 255u) << (8 * i);
                            c |= (p.texAlpha ? std::min((Ch(col, 3) * Ch(t, 3)) >> 7, 255u) : Ch(col, 3)) << 24;
                        }
                    }
                    const uint32_t as = c >> 24;
                    if (!AlphaTestPasses(p.alphaTest, p.alphaRef, as)) continue;
                    if (p.target == 0 && p.depthTest != CompareOp::Always) {
                        bool pass = true;
                        switch (p.depthTest) {
                        case CompareOp::Greater: pass = p.depthZ > zb; break;
                        case CompareOp::GreaterOrEqual: pass = p.depthZ >= zb; break;
                        case CompareOp::Never: pass = false; break;
                        default: break;
                        }
                        if (!pass) continue;
                    }
                    uint32_t out = c;
                    if (p.blend.enable) {
                        out = as << 24;
                        for (int i = 0; i < 3; ++i)
                            out |= uint32_t(Blend(p.blend, int(Ch(c, i)), int(Ch(d, i)), int(as), int(Ch(d, 3)))) << (8 * i);
                    }
                    uint32_t mask = 0;
                    for (int i = 0; i < 4; ++i)
                        if (p.colourMask & (1u << i)) mask |= 0xffu << (8 * i);
                    d = (d & ~mask) | (out & mask);
                }
        }
    }
    if (targetsOut) *targetsOut = std::move(targets);
}

}  // namespace fsw::ref
