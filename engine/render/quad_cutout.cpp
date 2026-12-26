#include "render/quad_cutout.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace fsw::render {
namespace {
// The bilinear filter reaches one texel, and this much further is safe for the samples of a pixel at the edge: large quads
// (kMagnified) have at least three pixels for each texel.
constexpr float kReach = 1.25f, kMagnified = 3;

using Corners = std::vector<std::array<float, 2>>;
// What is left of a convex shape where x * nx + y * ny >= from
void clip(Corners& shape, float nx, float ny, float from) {
    Corners out;
    for (size_t i = 0; i < shape.size(); ++i) {
        const auto &p = shape[i], &q = shape[(i + 1) % shape.size()];
        const float a = p[0] * nx + p[1] * ny - from, b = q[0] * nx + q[1] * ny - from;
        if (a >= 0) out.push_back(p);
        if ((a >= 0) != (b >= 0)) out.push_back({p[0] + (q[0] - p[0]) * (a / (a - b)), p[1] + (q[1] - p[1]) * (a / (a - b))});
    }
    shape.swap(out);
}
}  // namespace

bool WholeQuads(const Vertex* v, size_t n) {
    if (!n || n % 6) return false;
    static constexpr float uv[6][2] = {{0, 0}, {1, 0}, {0, 1}, {1, 0}, {0, 1}, {1, 1}};
    for (size_t i = 0; i < n; i += 6)
        for (size_t j = 0; j < 6; ++j) {
            const Vertex &x = v[i + j], &first = v[i];
            if (x.s != uv[j][0] || x.t != uv[j][1] || x.q != 1 || x.r != first.r || x.g != first.g || x.b != first.b ||
                x.a != first.a || x.fog != first.fog || x.r > 128 || x.g > 128 || x.b > 128)
                return false;
        }
    return true;
}

std::shared_ptr<const Cutout> Cutout::make(int width, int height, const uint8_t* alpha) {
    if (width < 1 || height < 1) return nullptr;
    // The bounds of the texels from each alpha on, across, down and along both diagonals (in texture coordinates)
    struct Bounds {
        float lo[4] = {9, 9, 9, 9}, hi[4] = {-9, -9, -9, -9};
        void add(const Bounds& b) {
            for (int k = 0; k < 4; ++k) lo[k] = std::min(lo[k], b.lo[k]), hi[k] = std::max(hi[k], b.hi[k]);
        }
    };
    std::array<Bounds, std::size(kLeast)> bounds;
    const float du = 1.f / float(width), dv = 1.f / float(height);
    size_t i = 0;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x, ++i) {
            const unsigned a = alpha[i];
            if (!a) continue;
            const size_t level = size_t(std::upper_bound(std::begin(kLeast), std::end(kLeast), a) - std::begin(kLeast)) - 1;
            auto place = [&](int px, int py) {
                const float u = (float(px) + .5f) * du, v = (float(py) + .5f) * dv;
                Bounds b;
                b.lo[0] = b.hi[0] = u, b.lo[1] = b.hi[1] = v, b.lo[2] = b.hi[2] = u + v, b.lo[3] = b.hi[3] = u - v;
                bounds[level].add(b);
            };
            place(x, y);
            // (a repeating texture's edges are filtered with the opposite ones)
            const int wx = x == 0 ? width : x == width - 1 ? -1 : x, wy = y == 0 ? height : y == height - 1 ? -1 : y;
            if (wx != x) place(wx, y);
            if (wy != y) place(x, wy);
            if (wx != x && wy != y) place(wx, wy);
        }
    for (size_t k = bounds.size() - 1; k-- > 0;) bounds[k].add(bounds[k + 1]);
    auto out = std::make_shared<Cutout>();
    out->m_width = width, out->m_height = height;
    float least = 1;  // the smallest shape's area
    for (size_t k = 0; k < bounds.size(); ++k) {
        const Bounds& b = bounds[k];
        if (b.lo[0] > b.hi[0]) continue;
        const float ru = kReach * du, rv = kReach * dv;
        Corners shape{{0, 0}, {1, 0}, {1, 1}, {0, 1}};
        clip(shape, 1, 0, b.lo[0] - ru), clip(shape, -1, 0, -b.hi[0] - ru);
        clip(shape, 0, 1, b.lo[1] - rv), clip(shape, 0, -1, -b.hi[1] - rv);
        clip(shape, 1, 1, b.lo[2] - ru - rv), clip(shape, -1, -1, -b.hi[2] - ru - rv);
        clip(shape, 1, -1, b.lo[3] - ru - rv), clip(shape, -1, 1, -b.hi[3] - ru - rv);
        // (corners that fell together)
        Shape& s = out->m_shapes[k];
        for (const auto& c : shape) {
            const auto near = [&](const float* o) { return std::abs(o[0] - c[0]) + std::abs(o[1] - c[1]) < 1e-5f; };
            if (s.count && (near(s.at[s.count - 1]) || near(s.at[0]))) continue;
            if (s.count == 8) break;
            s.at[s.count][0] = c[0], s.at[s.count][1] = c[1];
            ++s.count;
        }
        float area = 0;
        for (int c = 0, d = s.count - 1; c < s.count; d = c++) area += (s.at[d][0] * s.at[c][1] - s.at[c][0] * s.at[d][1]) / 2;
        least = std::min(least, area);
    }
    return least < .9f ? out : nullptr;
}

const Cutout::Shape& Cutout::shape(unsigned least) const {
    static constexpr Shape nothing{};
    if (least > 255) return nothing;
    const auto at = std::upper_bound(std::begin(kLeast), std::end(kLeast), std::max(least, 1u));
    return m_shapes[size_t(at - std::begin(kLeast)) - 1];
}

bool CutQuads(const Vertex* v, size_t n, const Cutout& cutout, unsigned passes, float scaleX, float scaleY,
              std::vector<Vertex>& out) {
    const size_t start = out.size();
    bool cut = false;
    for (size_t i = 0; i + 6 <= n; i += 6) {
        const Vertex &a = v[i], &b = v[i + 1], &c = v[i + 2], &d = v[i + 5];
        const unsigned least = a.a ? (passes * 128 + a.a - 1u) / a.a : 256;
        const auto& shape = cutout.shape(least);
        if (!shape.count) {
            cut = true;
            continue;
        }
        // Large on the screen, or with a corner behind the camera
        const auto flat = [&](float Vertex::*m) {
            return std::abs(a.*m + d.*m - b.*m - c.*m) <= 1e-4f * (std::abs(a.*m) + std::abs(b.*m) + std::abs(c.*m) + std::abs(d.*m));
        };
        const auto length = [&](const Vertex& p, const Vertex& q) {
            if (p.w <= 1e-4f || q.w <= 1e-4f) return 1e9f;
            return std::hypot((p.x / p.w - q.x / q.w) * scaleX, (p.y / p.w - q.y / q.w) * scaleY);
        };
        const bool large = std::min(length(a, b), length(c, d)) >= kMagnified * float(cutout.width()) &&
                           std::min(length(a, c), length(b, d)) >= kMagnified * float(cutout.height());
        if (!large || !flat(&Vertex::x) || !flat(&Vertex::y) || !flat(&Vertex::z) || !flat(&Vertex::w)) {
            out.insert(out.end(), v + i, v + i + 6);
            continue;
        }
        cut = true;
        const auto corner = [&](int k) {
            const float s = shape.at[k][0], t = shape.at[k][1];
            const auto blend = [&](float Vertex::*m) { return a.*m + (b.*m - a.*m) * s + (c.*m - a.*m) * t; };
            Vertex o = a;
            o.x = blend(&Vertex::x), o.y = blend(&Vertex::y), o.z = blend(&Vertex::z), o.w = blend(&Vertex::w);
            o.s = s, o.t = t;
            return o;
        };
        Vertex corners[8];
        for (int k = 0; k < shape.count; ++k) corners[k] = corner(k);
        for (int k = 2; k < shape.count; ++k) out.insert(out.end(), {corners[0], corners[k - 1], corners[k]});
    }
    if (!cut) out.resize(start);
    return cut;
}

}  // namespace fsw::render
