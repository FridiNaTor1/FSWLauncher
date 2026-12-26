#include "scene/occlusion.h"
#include "platform/prefetch.h"
#include "render/frame_layout.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <tuple>
#include <utility>

namespace fsw::scene {
namespace {
// The same corner in two meshes differs by the rounding of their matrices: equal to 2 mm.
struct Corner {
    int32_t x, y, z;
    uint32_t index;
    explicit Corner(const Vec3& p, uint32_t i)
        : x(int32_t(std::lround(p.x * 512))), y(int32_t(std::lround(p.y * 512))), z(int32_t(std::lround(p.z * 512))), index(i) {}
    bool same(const Corner& o) const { return x == o.x && y == o.y && z == o.z; }
    bool operator<(const Corner& o) const { return std::tie(x, y, z, index) < std::tie(o.x, o.y, o.z, o.index); }
};
// An edge in its face's winding, from the welded corner `a` to `b`
struct Edge {
    uint32_t a, b, owner;  // owner: face * stride + the edge's number
    bool operator<(const Edge& o) const { return std::tie(a, b, owner) < std::tie(o.a, o.b, o.owner); }
};
// Calls f(owner) for every edge from a to b until it returns true.
template<class F>
void eachEdge(const std::vector<Edge>& edges, uint32_t a, uint32_t b, F&& f) {
    for (auto it = std::lower_bound(edges.begin(), edges.end(), Edge{a, b, 0}); it != edges.end() && it->a == a && it->b == b; ++it)
        if (f(it->owner)) return;
}
float Area(const Vec3& a, const Vec3& b, const Vec3& c) {
    const Vec3 n = Cross(b - a, c - a);
    return .5f * std::sqrt(Dot(n, n));
}
constexpr float kNearer = .3f;   // metres
Vec3 EyeOf(const Mat4& view) {
    const Vec3 at = view.Translation();
    return {-Dot(at, view.Row(0)), -Dot(at, view.Row(1)), -Dot(at, view.Row(2))};
}
#if defined(__ARM_NEON)
// The first n of eight cells
alignas(16) constexpr uint16_t kFirst[8][8] = {
    {}, {0xffff}, {0xffff, 0xffff}, {0xffff, 0xffff, 0xffff}, {0xffff, 0xffff, 0xffff, 0xffff},
    {0xffff, 0xffff, 0xffff, 0xffff, 0xffff}, {0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff},
    {0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff}};
#endif
}  // namespace

size_t OcclusionLevel::add(std::span<const Triangle> triangles, uint16_t group) {
    const size_t index = m_pieces.size();
    m_pieces.emplace_back();
    m_groups.push_back(group);
    for (const auto& t : triangles) {
        // A part of a quad that is large enough stays for now.
        if (!t.sides || !(Area(t.p[0], t.p[1], t.p[2]) >= kArea * .25f)) continue;
        m_triangles.push_back(t);
        m_from.push_back(uint32_t(index));
    }
    return index;
}

void OcclusionLevel::finish(size_t limit) {
    const size_t count = m_triangles.size();
    // One number for each corner of the level
    std::vector<uint32_t> weld(count * 3);
    std::vector<Vec3> position;
    {
        std::vector<Corner> corners;
        corners.reserve(count * 3);
        for (size_t t = 0; t < count; ++t)
            for (int k = 0; k < 3; ++k) corners.emplace_back(m_triangles[t].p[k], uint32_t(t * 3 + size_t(k)));
        std::sort(corners.begin(), corners.end());
        for (size_t i = 0; i < corners.size(); ++i) {
            if (!i || !corners[i].same(corners[i - 1])) position.push_back(m_triangles[corners[i].index / 3].p[corners[i].index % 3]);
            weld[corners[i].index] = uint32_t(position.size() - 1);
        }
    }

    struct Polygon {
        uint32_t p[4];
        uint32_t piece;
        float area;
        uint8_t sides;
    };
    std::vector<Polygon> polygons;
    polygons.reserve(count);
    {
        std::vector<Edge> edges;
        edges.reserve(count * 3);
        for (size_t t = 0; t < count; ++t)
            for (size_t k = 0; k < 3; ++k) edges.push_back({weld[t * 3 + k], weld[t * 3 + (k + 1) % 3], uint32_t(t * 3 + k)});
        std::sort(edges.begin(), edges.end());
        std::vector<uint8_t> used(count);
        for (size_t t = 0; t < count; ++t) {
            const uint32_t* const id = &weld[t * 3];
            if (used[t] || id[0] == id[1] || id[1] == id[2] || id[2] == id[0]) continue;
            used[t] = 1;
            const Vec3 normal = Normalize(Cross(position[id[1]] - position[id[0]], position[id[2]] - position[id[0]]));
            // The two triangles of a quad share its diagonal, their longest edge.
            uint32_t other = 0, corner = 0;
            size_t shared = 3;
            float longest = 0;
            for (size_t k = 0; k < 3; ++k) {
                const uint32_t a = id[k], b = id[(k + 1) % 3], c = id[(k + 2) % 3];
                const Vec3 along = position[b] - position[a];
                if (Dot(along, along) <= longest) continue;
                eachEdge(edges, b, a, [&](uint32_t owner) {
                    const uint32_t u = owner / 3, d = weld[u * 3 + (owner % 3 + 2) % 3];
                    if (used[u] || m_from[u] != m_from[t] || m_triangles[u].sides != m_triangles[t].sides || d == a || d == b)
                        return false;
                    if (std::fabs(Dot(position[d] - position[a], normal)) > .005f) return false;
                    // The outline a, d, b, c must not turn back at the ends of the diagonal.
                    auto turns = [&](uint32_t from, uint32_t at, uint32_t to) {
                        const Vec3 in = position[at] - position[from], out = position[to] - position[at];
                        return Dot(Cross(in, out), normal) >= -.001f * std::sqrt(Dot(in, in) * Dot(out, out));
                    };
                    if (!turns(c, a, d) || !turns(d, b, c) || !turns(a, d, b)) return false;
                    longest = Dot(along, along);
                    shared = k;
                    other = u;
                    corner = d;
                    return true;
                });
            }
            Polygon face{{id[0], id[1], id[2], id[2]}, m_from[t], Area(position[id[0]], position[id[1]], position[id[2]]),
                         m_triangles[t].sides};
            if (shared < 3) {
                used[other] = 1;
                const uint32_t a = id[shared], b = id[(shared + 1) % 3], c = id[(shared + 2) % 3];
                face.area += Area(position[a], position[corner], position[b]);
                face.p[0] = a, face.p[1] = corner, face.p[2] = b, face.p[3] = c;
            }
            if (face.area >= kArea) polygons.push_back(face);
        }
    }
    std::vector<Triangle>().swap(m_triangles);
    std::vector<uint32_t>().swap(m_from);
    limit = std::min<size_t>(limit, kNone);
    if (polygons.size() > limit) {
        std::vector<float> sizes;
        for (const auto& f : polygons) sizes.push_back(f.area);
        std::nth_element(sizes.begin(), sizes.begin() + std::ptrdiff_t(limit), sizes.end(), std::greater<>());
        const float least = sizes[limit];
        std::erase_if(polygons, [&](const Polygon& f) { return f.area <= least; });
    }

    // Each piece's largest first, so that a picture can stop at the first that is too small for its distance
    std::stable_sort(polygons.begin(), polygons.end(), [](const Polygon& a, const Polygon& b) {
        return a.piece != b.piece ? a.piece < b.piece : a.area > b.area;
    });
    std::vector<Edge> edges;
    edges.reserve(polygons.size() * 4);
    m_faces.reserve(polygons.size());
    for (const auto& f : polygons) {
        if (f.piece >= kNone) break;
        auto& piece = m_pieces[f.piece];
        if (!piece.faces++) piece.firstFace = uint32_t(m_faces.size());
        auto& face = m_faces.emplace_back();
        for (int k = 0; k < 4; ++k) {
            const Vec3& v = position[f.p[k]];
            face.x[k] = v.x, face.y[k] = v.y, face.z[k] = v.z;
            face.next[k] = kNone;
            if (f.p[k] != f.p[(k + 1) & 3]) edges.push_back({f.p[k], f.p[(k + 1) & 3], uint32_t(m_faces.size() * 4 - 4 + size_t(k))});
        }
        face.area = f.area;
        face.piece = uint16_t(f.piece);
        face.sides = f.sides;
        face.triangle = f.p[2] == f.p[3];
    }
    std::sort(edges.begin(), edges.end());
    const bool things = std::any_of(m_groups.begin(), m_groups.end(), [](uint16_t g) { return g != 0; });
    for (const auto& e : edges) {
        const uint32_t face = e.owner / 4;
        const uint16_t piece = m_faces[face].piece;
        int best = -1;
        eachEdge(edges, e.b, e.a, [&](uint32_t owner) {
            const Face& other = m_faces[owner / 4];
            if (owner / 4 == face || !(other.sides & m_faces[face].sides)) return false;
            const int rank = !things || other.piece == piece ? 2 : m_groups[other.piece] == m_groups[piece] ? 1 : 0;
            if (rank > best) best = rank, m_faces[face].next[e.owner % 4] = uint16_t(owner / 4);
            return best == 2;
        });
    }
    std::vector<uint16_t>().swap(m_groups);
}

#define VIEW template<int Width, int Height, int Strip>
#define View OcclusionView<Width, Height, Strip>

VIEW void View::of(std::shared_ptr<const OcclusionLevel> level) {
    m_level = std::move(level);
    m_faces = m_level->m_faces.data();
    m_pieces = m_level->m_pieces.data();
    const size_t pieces = m_level->m_pieces.size(), faces = m_level->m_faces.size();
    m_present.assign(pieces, 0);
    m_state.assign(faces, 0);
    m_passed.assign(pieces, uint16_t(m_turn - kRound));
    m_worth.assign(faces, 0);
    m_keeps.assign(pieces, 0);
    m_kept.clear();
    std::memset(m_behind, 0, sizeof m_behind);
}

// The mesh programs' projection (DrawPlanes in scene.cpp): the view's z is the distance, x and y lie around 2048.
VIEW void View::begin(const ViewportState& vp, float hExtend, bool all) {
    const auto& p = vp.proj.m;
    const float sx = kWidth / (render::kFrameWidth * hExtend), sy = kHeight / render::kFrameHeight;
    const Vec3 axis[3] = {{sx * p[0][0], sx * p[1][0], sx * (p[2][0] - 2048.f) + kWidth * .5f},
                          {sy * p[0][1], sy * p[1][1], sy * (p[2][1] - 2048.f) + kHeight * .5f},
                          {0, 0, 1}};
    const float offset[3] = {sx * p[3][0], sy * p[3][1], 0};
    set(m_frame, vp.view, axis, offset);
    const float size = std::fabs(sx * p[0][0] * sy * p[1][1] - sx * p[1][0] * sy * p[0][1]);
    start(EyeOf(vp.view), vp.nearZ, size > 0 ? 1.f / size : 0.f, all);
}
VIEW void View::begin(const Mat4& view, float left, float right, float up, float down, float nearZ, bool all) {
    auto show = [](Frame& frame, const Mat4& v, float l, float r, float u, float d) {
        const float sx = kWidth / (r - l), sy = kHeight / (u - d);
        const Vec3 axis[3] = {{sx, 0, -l * sx}, {0, -sy, u * sy}, {0, 0, 1}};
        set(frame, v, axis, {});
        return 1.f / std::fabs(sx * sy);
    };
    float cell = show(m_frame, view, left, right, up, down);
    int fineTop = -1;
    if constexpr (kFine) {
        m_edges = m_frame;
        // The way up, as the eye sees it: turned about the gaze until it leans to neither side
        const float x = view.m[1][0], y = view.m[1][1], n = std::sqrt(x * x + y * y);
        if (n > .2f) {
            const float c = y / n, s = x / n;
            Mat4 upright = view;
            for (int i = 0; i < 4; ++i) upright.m[i][0] = view.m[i][0] * c - view.m[i][1] * s, upright.m[i][1] = view.m[i][0] * s + view.m[i][1] * c;
            float l = 1e9f, r = -1e9f, u = -1e9f, d = 1e9f;
            for (const float a : {left, right})
                for (const float b : {up, down}) {
                    l = std::min(l, a * c - b * s), r = std::max(r, a * c - b * s);
                    u = std::max(u, a * s + b * c), d = std::min(d, a * s + b * c);
                }
            const float horizon = (u + view.m[1][2] / n) * kHeight / (u - d);  // its row
            if (horizon > kAbove - Strip && horizon < kHeight + kAbove && (all || strip(EyeOf(view)))) {
                cell = show(m_frame, upright, l, r, u, d);
                fineTop = std::clamp(int(horizon) - kAbove, 0, kHeight - Strip);
                std::memset(m_fine, 0, sizeof m_fine);
            }
        }
    }
    m_fineTop = fineTop;
    start(EyeOf(view), nearZ, cell, all);
}
// Does the series' next picture have the strip? (Only asked when the horizon is in it.)
VIEW bool View::strip(const Vec3& eye) {
    if (always) return always > 0;
    const Vec3 way = eye - m_tried;
    if (m_fineTop >= 0 && m_finer >= kPays) m_tries = kRound;
    else if (--m_tries < -kRest || std::fabs(way.y) > .3f || Dot(way, way) > 9) m_tries = kRound;
    if (m_tries <= 0) return false;
    m_tried = eye;
    return true;
}
// `axis`: a point of the view -> Eye
VIEW void View::set(Frame& frame, const Mat4& view, const Vec3 (&axis)[3], const float (&offset)[3]) {
    for (int k = 0; k < 3; ++k) {
        for (int i = 0; i < 4; ++i) frame.m[i][k] = Dot(view.Row(i), axis[k]) + (i == 3 ? offset[k] : 0.f);
        frame.offset[k][0] = frame.m[3][k];
    }
}

VIEW void View::begin(const float (&clip)[3][4], const Vec3& eye, float nearZ, bool all) {
    for (int i = 0; i < 4; ++i) {
        m_frame.m[i][0] = kWidth * .5f * (clip[0][i] + clip[2][i]);
        m_frame.m[i][1] = kHeight * .5f * (clip[2][i] - clip[1][i]);
        m_frame.m[i][2] = clip[2][i];
    }
    for (int k = 0; k < 3; ++k) m_frame.offset[k][0] = m_frame.m[3][k];
    m_edges = m_frame;
    m_fineTop = -1;
    const Vec3 x{clip[0][0], clip[0][1], clip[0][2]}, y{clip[1][0], clip[1][1], clip[1][2]};
    const float size = kWidth * .5f * kHeight * .5f * std::sqrt(Dot(x, x) * Dot(y, y));
    start(eye, nearZ, size > 0 ? 1.f / size : 0.f, all);
}

VIEW void View::start(const Vec3& eye, float nearZ, float cellArea, bool all) {
    m_cellArea = cellArea;
    m_near = std::max(nearZ, .05f) * 1.01f;
    const Vec3 before = m_eye;
    m_eye = eye;
    const auto size = [&](float x, float y, float w) {
        const auto& m = m_frame.m;
        const Vec3 v{m[0][0] * x + m[0][1] * y + m[0][2] * w, m[1][0] * x + m[1][1] * y + m[1][2] * w, m[2][0] * x + m[2][1] * y + m[2][2] * w};
        return std::sqrt(Dot(v, v));
    };
    m_size[0] = size(1, 0, 0), m_size[1] = size(0, 1, 0), m_size[2] = size(0, 0, 1);
    m_edge[0] = size(1, 0, kPixel), m_edge[1] = size(-1, 0, kWidth + kPixel);
    m_edge[2] = size(0, 1, kPixel), m_edge[3] = size(0, -1, kHeight + kPixel);
    keepBehind();
    m_all = all;
    m_face = kNone;
    if (!all) {
        // What hides what depends on where the camera is, not on where it looks.
        const Vec3 way = m_eye - before;
        m_turns = 1 + unsigned(std::min(std::sqrt(Dot(way, way)) / kTurn, float(kRound - 1)));
        m_turn = uint16_t(m_turn + m_turns);
        std::erase_if(m_kept, [&](uint16_t face) {
            if (uint16_t(m_turn - face) % kRound >= m_turns || --m_worth[face]) return false;
            --m_keeps[m_faces[face].piece];
            return true;
        });
    }
    std::memset(m_cells, 0, sizeof m_cells);
    m_closed = false;
    m_drawn = 0, m_finer = 0;
    if (++m_picture == 1u << 12) {
        std::fill(m_present.begin(), m_present.end(), uint16_t(0));
        std::fill(m_state.begin(), m_state.end(), uint16_t(0));
        m_picture = 1;
    }
}

VIEW inline typename View::Eye View::project(const Vec3& p) const {
    const auto& m = m_frame.m;
    return {p.x * m[0][0] + p.y * m[1][0] + p.z * m[2][0] + m[3][0], p.x * m[0][1] + p.y * m[1][1] + p.z * m[2][1] + m[3][1],
            p.x * m[0][2] + p.y * m[1][2] + p.z * m[2][2] + m[3][2]};
}
VIEW inline typename View::Eyes View::eyes(const Box& box, const Frame& frame) {
    static_assert(sizeof(Box) == 12 * sizeof(float));
    const F4x3 p = F4x3::load(&box.centre.x);
    const auto& m = frame.m;
    return {p.x * m[0][0] + p.y * m[1][0] + p.z * m[2][0] + F4::load(frame.offset[0]),
            p.x * m[0][1] + p.y * m[1][1] + p.z * m[2][1] + F4::load(frame.offset[1]),
            p.x * m[0][2] + p.y * m[1][2] + p.z * m[2][2] + F4::load(frame.offset[2])};
}

VIEW bool View::inView(const Box& box, float* nearest) const {
    const Eyes e = eyes(box, kFine ? m_edges : m_frame);
    const float farthest = Reach(e.w, e.w, e.w, e.w).first();
    *nearest = 2 * e.w.first() - farthest;
    // Left, right, top, bottom
    const F4 inside = Reach(e.x + e.w * kPixel, e.w * (kWidth + kPixel) - e.x, e.y + e.w * kPixel, e.w * (kHeight + kPixel) - e.y);
    return farthest >= 0 && inside.least() >= 0;
}

// Where the box's eight corners are on the screen: four on either side of the first axis
VIEW inline typename View::Place View::placeOf(const Eyes& e) {
    alignas(16) static constexpr float one[4] = {-1, 1, -1, 1}, two[4] = {-1, -1, 1, 1};
    const F4 s = F4::load(one), t = F4::load(two);
    auto middle = [&](const F4& v) { return v.lane<0>() + v.lane<2>() * s + v.lane<3>() * t; };
    const F4 w = middle(e.w), x = middle(e.x), y = middle(e.y);
    const F4 aw = e.w.template lane<1>(), ax = e.x.template lane<1>(), ay = e.y.template lane<1>();
    const F4 q0 = (w - aw).inverse(), q1 = (w + aw).inverse();
    const F4 xa = (x - ax) * q0, xb = (x + ax) * q1, ya = (y - ay) * q0, yb = (y + ay) * q1;
    return {std::max(Min(xa, xb).least() - kPixel, 0.f), std::min(Max(xa, xb).most() + kPixel, kWidth - .01f),
            std::max(Min(ya, yb).least() - kPixel, 0.f), std::min(Max(ya, yb).most() + kPixel, kHeight - .01f)};
}

VIEW bool View::cellsOf(const Box& box, Cells* cells) const {
    const Eyes e = eyes(box, m_frame);
    if (!(2 * e.w.first() - Reach(e.w, e.w, e.w, e.w).first() > .05f)) return false;
    const auto [x0, x1, y0, y1] = placeOf(e);
    // (Past a corner of the picture: none)
    *cells = x0 <= x1 && y0 <= y1 ? Cells{int(x0), int(x1), int(y0), int(y1)} : Cells{0, -1, 0, -1};
    return true;
}

VIEW bool View::covered(const Box& box, float nearer, int asker) {
    const Eyes e = eyes(box, m_frame);
    const float nearest = 2 * e.w.first() - Reach(e.w, e.w, e.w, e.w).first() - kNearer;
    if (!(nearest > 1.01f)) return false;
    const int32_t q = int32_t((1.f / nearest + nearer) * 65536.f) + 1;
    const auto [x0, x1, y0, y1] = placeOf(e);
    if (!(x0 <= x1 && y0 <= y1)) return true;  // past a corner of the picture
    const int first = int(x0), count = int(x1) - first + 1, row = int(y0), last = int(y1);
    if constexpr (kFine) {
        const int end = m_fineTop + Strip;
        if (m_fineTop >= 0 && row < end && last >= m_fineTop) {
            const float top = float(m_fineTop);
            const int fine = int(x0 * kAcross), finely = int(x1 * kAcross) - fine + 1;
            const int from = int(std::max((y0 - top) * kDown, 0.f)), to = std::min(int((y1 - top) * kDown), kFineRows - 1);
            if (!behind<kWidth>(m_cells, first, count, row, m_fineTop - 1, q) || !behind<kWidth>(m_cells, first, count, end, last, q)) return false;
            // A row that is covered as it is needs no look at its finer ones.
            const int begin = std::max(row, m_fineTop), stop = std::min(last + 1, end);
            const auto rows = [&](int r) { return std::pair(std::max(from, (r - m_fineTop) * kDown), std::min(to, (r - m_fineTop) * kDown + kDown - 1)); };
            uint32_t finer = 0;
            for (int r = begin; r < stop; ++r) {
                if (behind<kWidth>(m_cells, first, count, r, r, q)) continue;
                const auto [f, l] = rows(r);
                if (!behind<kFineWidth>(m_fine, fine, finely, f, l, q)) return false;
                finer |= 1u << (r - m_fineTop);
            }
            m_finer += finer != 0;
            if (!m_all) {
                keep<kWidth>(m_by, first, count, row, m_fineTop - 1);
                keep<kWidth>(m_by, first, count, end, last);
                for (int r = begin; r < stop; ++r) {
                    const auto [f, l] = rows(r);
                    if (finer >> (r - m_fineTop) & 1) keep<kFineWidth>(m_fineBy, fine, finely, f, l);
                    else keep<kWidth>(m_by, first, count, r, r);
                }
            }
            return true;
        }
    }
    if (!(m_closed && behindBlocks(first, first + count - 1, row, last, q)) && !behind<kWidth>(m_cells, first, count, row, last, q)) return false;
    if (asker != kAtOnce) note(asker, first, first + count - 1, row, last);
    else if (!m_all) keep<kWidth>(m_by, first, count, row, last);
    return true;
}

// What is behind the ball's cells is behind the ball: they are those of the box around it, in x, y and w
VIEW unsigned View::gone(const Ball* four, int asker) {
    static_assert(sizeof(Ball) == 4 * sizeof(float));
    F4 px = F4::load(&four[0].x), py = F4::load(&four[1].x), pz = F4::load(&four[2].x), r = F4::load(&four[3].x);
    Transpose(px, py, pz, r);
    const auto& m = m_frame.m;
    const auto along = [&](int k) { return px * m[0][k] + py * m[1][k] + pz * m[2][k] + F4::all(m[3][k]); };
    const F4 x = along(0), y = along(1), w = along(2), zero = F4::all(0), pixel = F4::all(kPixel);
    const F4 before = x + w * kPixel, past = w * (kWidth + kPixel) - x, above = y + w * kPixel, below = w * (kHeight + kPixel) - y;
    const F4 inside = Min(Min(Min(before + r * m_edge[0], past + r * m_edge[1]), Min(above + r * m_edge[2], below + r * m_edge[3])), w + r * m_size[2]);
    const F4 nearest = w - r * m_size[2];
    // (Where it isn't well ahead of the eye these are of no use, but numbers)
    const F4 a = Max(F4::all(1), nearest).inverse(), b = Max(F4::all(1), w + r * m_size[2]).inverse();
    const auto from = [&](F4 v, float reach) { return Max(zero, Min(F4::all(1e6f), Min((v - r * reach) * a, (v - r * reach) * b) - pixel)); };
    const auto to = [&](F4 v, float reach, float end) { return Min(F4::all(end), Max(F4::all(-1e6f), Max((v + r * reach) * a, (v + r * reach) * b) + pixel)); };
    const F4 x0 = from(x, m_size[0]), x1 = to(x, m_size[0], kWidth - .01f), y0 = from(y, m_size[1]), y1 = to(y, m_size[1], kHeight - .01f);
    const F4 ahead = Max(F4::all(1), nearest - F4::all(kNearer));
    alignas(16) float in[4], any[4];
    alignas(16) int32_t first[4], end[4], row[4], last[4], q[4], far[4];
    inside.store(in), Min(x1 - x0, y1 - y0).store(any);
    x0.store(first), x1.store(end), y0.store(row), y1.store(last);
    (ahead.inverse() * 65536.f).store(q), (Min(ahead, F4::all(1e6f)) * 1024.f).store(far);
    unsigned gone = 0;
    for (int k = 0; k < 4; ++k) {
        bool is = std::bit_cast<int32_t>(in[k]) < 0;
        if (!is && far[k] > 1035) {  // (1.01 m, as for a box)
            is = std::bit_cast<int32_t>(any[k]) < 0;
            if (!is && ((m_closed && behindBlocks(first[k], end[k], row[k], last[k], q[k] + 1)) ||
                        behind<kWidth>(m_cells, first[k], end[k] - first[k] + 1, row[k], last[k], q[k] + 1))) {
                is = true;
                note(asker, first[k], end[k], row[k], last[k]);
            }
        }
        gone |= unsigned(is) << k;
    }
    return gone;
}
// Something is behind these cells
VIEW void View::note(int asker, int first, int end, int row, int last) {
    for (int i = first >> 5; i <= end >> 5 && !m_all; ++i) {
        const uint32_t cells = (i == first >> 5 ? ~0u << (first & 31) : ~0u) & (i == end >> 5 ? ~0u >> (31 - (end & 31)) : ~0u);
        for (int j = row; j <= last; ++j) m_behind[asker][j][i] |= cells;
    }
}
VIEW void View::keep(uint16_t face) {
    if (!m_worth[face]) m_kept.push_back(face), ++m_keeps[m_faces[face].piece];
    m_worth[face] = kKept;
}
VIEW void View::keepBehind() {
    uint16_t before = kNone;
    for (int row = 0; row < kHeight; ++row)
        for (int i = 0; i < kWords; ++i) {
            uint32_t cells = 0;
            for (auto& behind : m_behind) cells |= std::exchange(behind[row][i], 0u);
            for (; cells; cells &= cells - 1) {
                const uint16_t face = m_by[row][i * 32 + std::countr_zero(cells)];
                if (face != before && face != kNone) keep(before = face);
            }
        }
}
// Is every one of these cells covered by something nearer than q?
VIEW template<int W>
inline bool View::behind(const uint16_t (*in)[W + 8], int first, int count, int row, int last, int32_t q) {
#if defined(__ARM_NEON)
    const uint16x8_t past = vmvnq_u16(vld1q_u16(kFirst[count & 7]));
    for (; row <= last; ++row) {
        const uint16_t* cells = in[row] + first;
        uint16x8_t least = vdupq_n_u16(0xffff);
        int n = count;
        for (; n >= 8; n -= 8, cells += 8) least = vminq_u16(least, vld1q_u16(cells));
        if (n) least = vminq_u16(least, vorrq_u16(vld1q_u16(cells), past));
        uint16x4_t m = vpmin_u16(vget_low_u16(least), vget_high_u16(least));
        m = vpmin_u16(m, m);
        if (vget_lane_u16(vpmin_u16(m, m), 0) <= q) return false;
    }
#else
    for (; row <= last; ++row)
        for (int k = first; k < first + count; ++k)
            if (in[row][k] <= q) return false;
#endif
    return true;
}

VIEW void View::close() {
    for (int j = 0; j < kBlockRows; ++j)
        for (int i = 0; i < kBlocks; ++i) {
            const int row = j * kBlock, last = std::min(row + kBlock, kHeight) - 1;
            const uint16_t* cells = &m_cells[row][i * kBlock];
#if defined(__ARM_NEON)
            uint16x8_t least = vld1q_u16(cells);
            for (int r = row; r < last; ++r) least = vminq_u16(least, vld1q_u16(cells += kWidth + 8));
            uint16x4_t m = vpmin_u16(vget_low_u16(least), vget_high_u16(least));
            m = vpmin_u16(m, m);
            vst1_lane_u16(&m_least[j][i], vpmin_u16(m, m), 0);
#else
            uint16_t least = 0xffff;
            for (int r = row; r <= last; ++r, cells += kWidth + 8)
                for (int k = 0; k < kBlock; ++k) least = std::min(least, cells[k]);
            m_least[j][i] = least;
#endif
        }
    m_closed = true;
}
// Yes: every one of these cells is covered by something nearer than q. No: ask the cells themselves
VIEW inline bool View::behindBlocks(int first, int end, int row, int last, int32_t q) const {
    const int left = first / kBlock, count = end / kBlock - left + 1;
#if defined(__ARM_NEON)
    const uint16x8_t past = vmvnq_u16(vld1q_u16(kFirst[count & 7]));
    uint16x8_t least = vdupq_n_u16(0xffff);
    for (int j = row / kBlock; j <= last / kBlock; ++j) {
        const uint16_t* cells = m_least[j] + left;
        int n = count;
        for (; n >= 8; n -= 8, cells += 8) least = vminq_u16(least, vld1q_u16(cells));
        if (n) least = vminq_u16(least, vorrq_u16(vld1q_u16(cells), past));
    }
    uint16x4_t m = vpmin_u16(vget_low_u16(least), vget_high_u16(least));
    m = vpmin_u16(m, m);
    return vget_lane_u16(vpmin_u16(m, m), 0) > q;
#else
    for (int j = row / kBlock; j <= last / kBlock; ++j)
        for (int k = left; k < left + count; ++k)
            if (m_least[j][k] <= q) return false;
    return true;
#endif
}

// The faces in these cells hid something. (Most cells name none: it is known of theirs.)
VIEW template<int W>
void View::keep(const uint16_t (*names)[W + 8], int first, int count, int row, int last) {
#if defined(__ARM_NEON)
    const uint16x8_t past = vmvnq_u16(vld1q_u16(kFirst[count & 7]));
    uint16x8_t none = vdupq_n_u16(0xffff);
    for (int r = row; r <= last; ++r) {
        const uint16_t* by = names[r] + first;
        int n = count;
        for (; n >= 8; n -= 8, by += 8) none = vandq_u16(none, vld1q_u16(by));
        if (n) none = vandq_u16(none, vorrq_u16(vld1q_u16(by), past));
    }
    if (vget_lane_u64(vreinterpret_u64_u16(vand_u16(vget_low_u16(none), vget_high_u16(none))), 0) == ~uint64_t(0)) return;
#endif
    uint16_t before = kNone;
    for (; row <= last; ++row)
        for (int k = first; k < first + count; ++k) {
            const uint16_t face = names[row][k];
            if (face == before || face == kNone) continue;
            keep(before = face);
        }
}

// Twice the area with its sign, from the diagonals. (With the last corner twice, a triangle's.)
VIEW float View::area(const Corners& c) {
    const F4 p = (c.x.across() - c.x) * (c.y.across() - c.y).next();
    return p.first() + p.next().first();
}

// Thinner than a cell: it covers none, and what lies behind may show past it.
VIEW inline bool View::thin(const F4& x, const F4& y, float area, bool triangle) {
    return area * area < (x * x + y * y).most() * (triangle ? 1.f : 4.f);
}

// The face on the screen and what it is good for; 0: it neither covers a cell nor continues another face
VIEW inline uint8_t View::look(const Face& face, Corners* out, float* area) const {
    const F4 x = F4::load(face.x), y = F4::load(face.y), z = F4::load(face.z);
    const auto& m = m_frame.m;
    const F4 w = x * m[0][2] + y * m[1][2] + z * m[2][2] + F4::all(m[3][2]);
    if (!(w.least() > m_near)) return w.most() > m_near ? Cut : 0;
    const F4 q = w.inverse();
    *out = {(x * m[0][0] + y * m[1][0] + z * m[2][0] + F4::all(m[3][0])) * q,
            (x * m[0][1] + y * m[1][1] + z * m[2][1] + F4::all(m[3][1])) * q, q};
    *area = View::area(*out);
    const uint8_t side = *area < 0 ? Front : Back;
    if (!(face.sides & side)) return 0;
    const F4 dx = out->x.next() - out->x, dy = out->y.next() - out->y;
    uint8_t good = thin(dx, dy, *area, face.triangle) ? 0 : side | Coarse;
    if (kFine && m_fineTop >= 0 && out->y.most() > float(m_fineTop) && out->y.least() < float(m_fineTop + Strip) &&
        (good || !thin(dx * kAcross, dy * kDown, *area * (kAcross * kDown), face.triangle)))
        good |= side | Finer;
    return good;
}

// The same for a face that may not have had its turn
VIEW uint8_t View::side(size_t index) {
    auto& state = m_state[index];
    if (state >> 4 != m_picture) {
        const Face& face = m_faces[index];
        uint8_t seen = 0;
        if (m_present[face.piece] == m_picture) {
            Corners c;
            float area;
            seen = look(face, &c, &area);
        }
        state = uint16_t(m_picture << 4 | (seen == Cut ? 0 : seen));
    }
    return state & 15;
}

VIEW void View::draw(size_t index, float nearest) {
    const Piece piece = m_pieces[index];
    const float distance = std::max(nearest, m_near);
    const float least = kLeast * m_cellArea * distance * distance;
    // (one that was not in the last round's pictures comes with all of its faces)
    const bool all = m_all || uint16_t(m_turn - m_passed[index]) >= kRound;
    if (!m_all) m_passed[index] = m_turn;
    const uint32_t end = piece.firstFace + piece.faces;
    for (uint32_t f = piece.firstFace, share = uint32_t(index); f < end; ++share) {
        const uint32_t next = std::min(f + kShare, end);
        const bool turn = all || (m_turn - share) % kRound < m_turns;
        if (!turn && !m_keeps[index]) {
            f = next;
            continue;
        }
        for (; f < next; ++f) {
            const Face& face = m_faces[f];
            if (!turn && !m_worth[f]) continue;
            if (face.area < least) return;
            if (turn && f + 2 < end) {
                Prefetch(&m_faces[f + 2]);
                Prefetch(m_faces[f + 2].z);
            }
            m_face = m_worth[f] == kKept ? kNone : uint16_t(f);
            Corners c;
            float area;
            const uint8_t seen = look(face, &c, &area);
            m_state[f] = uint16_t(m_picture << 4 | (seen == Cut ? 0 : seen));
            if (seen == Cut) clipped(face);
            if (!seen || seen == Cut) continue;
            if (c.x.most() <= 0 || c.x.least() >= kWidth || c.y.most() <= 0 || c.y.least() >= kHeight) continue;
            // An edge that ends at a face too thin for the cells is an outline there, not for the finer ones.
            unsigned outline = 0, fine = 0;
            for (int k = 0; k < 4; ++k) {
                const unsigned other = face.next[k] == kNone ? 0 : side(face.next[k]);
                const bool same = (other & seen & Sides) != 0;
                outline |= unsigned(!same || !(other & Coarse)) << k;
                fine |= unsigned(!same || !(other & Finer)) << k;
            }
            if (seen & Coarse) fillCells(c, outline, area);
            if (kFine && (seen & Finer)) fillFine(c, fine, area);
        }
    }
}

// A face with corners on both sides of the near plane: the part in front of it, all of its edges outlines
VIEW void View::clipped(const Face& face) {
    const int count = face.triangle ? 3 : 4;
    Eye e[4];
    for (int k = 0; k < count; ++k) e[k] = project({face.x[k], face.y[k], face.z[k]});
    float x[8], y[8], q[8];
    int n = 0;
    auto put = [&](const Eye& p) { x[n] = p.x / p.w, y[n] = p.y / p.w, q[n++] = 1.f / p.w; };
    for (int k = 0; k < count; ++k) {
        const Eye &a = e[k], &b = e[(k + 1) % count];
        if (a.w > m_near) put(a);
        if ((a.w > m_near) != (b.w > m_near)) {
            const float s = (m_near - a.w) / (b.w - a.w);
            put({a.x + (b.x - a.x) * s, a.y + (b.y - a.y) * s, m_near});
        }
    }
    if (n < 3) return;
    // Up to five corners: a quad and what is left, whose shared edge is no outline
    for (int k = n; k < 4; ++k) x[k] = x[n - 1], y[k] = y[n - 1], q[k] = q[n - 1];
    const Corners first{F4::load(x), F4::load(y), F4::load(q)};
    const float size = area(first);
    if (size != 0 && (face.sides & (size < 0 ? Front : Back))) fillCells(first, n > 4 ? 0b0111u : 0b1111u, size), fillFine(first, n > 4 ? 0b0111u : 0b1111u, size);
    if (n < 5) return;
    const float rx[4] = {x[0], x[3], x[4], x[4]}, ry[4] = {y[0], y[3], y[4], y[4]}, rq[4] = {q[0], q[3], q[4], q[4]};
    const Corners rest{F4::load(rx), F4::load(ry), F4::load(rq)};
    const float more = area(rest);
    if (more != 0 && (face.sides & (more < 0 ? Front : Back))) fillCells(rest, 0b1110, more), fillFine(rest, 0b1110, more);
}

// The cells of a convex face. `outline`: a bit per edge, `area`: twice its area with sign
VIEW inline void View::fillCells(const Corners& c, unsigned outline, float area) {
    fill<kWidth, kHeight, 1, 1>(m_cells, m_by, c, outline, area);
}
VIEW inline void View::fillFine(const Corners& c, unsigned outline, float area) {
    if constexpr (kFine) {
        if (m_fineTop < 0) return;
        const F4 y = (c.y - F4::all(float(m_fineTop))) * kDown;
        if (y.most() > 0 && y.least() < kFineRows)
            fill<kFineWidth, kFineRows, kAcross, kDown>(m_fine, m_fineBy, {c.x * kAcross, y, c.q}, outline, area * (kAcross * kDown));
    }
}
VIEW template<int W, int H, int Across, int Down>
void View::fill(uint16_t (*into)[W + 8], uint16_t (*names)[W + 8], const Corners& c, unsigned outline, float area) {
    float top = std::max(c.y.least(), 0.f), bottom = std::min(c.y.most(), float(H));
    if (!(top < bottom)) return;
    // Per edge the column where it crosses a row: at + slope * y, moved inwards at an outline by half a cell in both
    // directions and by a pixel
    constexpr float in = .5f + kPixel * Across, down = (.5f + kPixel * Down) / in;
    alignas(16) static constexpr float insets[16][4] = {
        {0, 0, 0, 0}, {in, 0, 0, 0}, {0, in, 0, 0}, {in, in, 0, 0}, {0, 0, in, 0}, {in, 0, in, 0}, {0, in, in, 0}, {in, in, in, 0},
        {0, 0, 0, in}, {in, 0, 0, in}, {0, in, 0, in}, {in, in, 0, in}, {0, 0, in, in}, {in, 0, in, in}, {0, in, in, in}, {in, in, in, in}};
    const float* const inset = insets[outline];
    alignas(16) float x[4], y[4], q[4], dx[4], dy[4], slopes[4], ats[4], moves[4];
    {
        const F4 ex = c.x.next() - c.x, ey = c.y.next() - c.y, slope = ex * ey.inverse();
        c.x.store(x), c.y.store(y), c.q.store(q), ex.store(dx), ey.store(dy), slope.store(slopes);
        (c.x - c.y * slope).store(ats);
        ((Across == Down ? Abs(slope) + F4::all(1) : Abs(slope) * down + F4::all(1)) * F4::load(inset)).store(moves);
    }
    F4 left[4], right[4], leftSlope[4], rightSlope[4];
    int lefts = 0, rights = 0;
    const float turn = area > 0 ? 1.f : -1.f;
    for (int k = 0; k < 4; ++k) {
        if (dy[k] == 0) {
            if (dx[k] * turn > 0) top = std::max(top, y[k] + inset[k] * down);
            else if (dx[k] * turn < 0) bottom = std::min(bottom, y[k] - inset[k] * down);
        } else if (dy[k] * turn > 0) {
            right[rights] = F4::all(ats[k] - moves[k] + .5f), rightSlope[rights++] = F4::all(slopes[k]);
        } else {
            left[lefts] = F4::all(ats[k] + moves[k] + .5f), leftSlope[lefts++] = F4::all(slopes[k]);
        }
    }
    if (!(top < bottom)) return;
    const int firstRow = int(top + .5f), rows = int(bottom + .5f) - firstRow;
    if (rows <= 0) return;
    // First cell and end of every row, four at a time
    alignas(16) int32_t from[H + 4], to[H + 4];
    {
        alignas(16) static constexpr float four[4] = {.5f, 1.5f, 2.5f, 3.5f};
        F4 at = F4::all(float(firstRow)) + F4::load(four);
        const F4 low = F4::all(.5f), high = F4::all(W + .5f), step = F4::all(4);
        for (int row = 0; row < rows; row += 4, at = at + step) {
            F4 a = low, b = high;
            for (int k = 0; k < lefts; ++k) a = Max(a, left[k] + leftSlope[k] * at);
            for (int k = 0; k < rights; ++k) b = Min(b, right[k] + rightSlope[k] * at);
            Min(a, high).store(from + row);
            Max(b, F4::all(0)).store(to + row);
        }
    }
    // 1 / distance is linear on the screen: its slopes from the two diagonals. In 24-bit fractions; the cells hold the
    // upper 16.
    const float ax = x[2] - x[0], ay = y[2] - y[0], aq = q[2] - q[0], bx = x[3] - x[1], by = y[3] - y[1], bq = q[3] - q[1];
    const float scale = 16777216.f / area;
    const float slopeX = (aq * by - bq * ay) * scale, slopeY = (ax * bq - bx * aq) * scale;
    const uint32_t stepX = uint32_t(int32_t(slopeX)), stepY = uint32_t(int32_t(slopeY));
    // The first cell's value, less the way to its farthest corner and what the whole steps lose over the picture
    constexpr int lost = std::max(512, W + H + 128);
    uint32_t start = 0;
    int startRow = -1, startCell = 0;
#if defined(__ARM_NEON)
    alignas(16) const int32_t ramp[4] = {0, int32_t(stepX), int32_t(stepX * 2), int32_t(stepX * 3)};
    const int32x4_t ramps = vld1q_s32(ramp), step4 = vdupq_n_s32(int32_t(stepX * 4)), step8 = vdupq_n_s32(int32_t(stepX * 8));
    const uint16x8_t self = vdupq_n_u16(m_face);
#endif
    for (int row = 0; row < rows; ++row) {
        const int first = from[row], end = to[row];
        if (first >= end) continue;
        if (startRow < 0) {
            startRow = row, startCell = first;
            start = uint32_t(int32_t(q[0] * 16777216.f + (float(first) + .5f - x[0]) * slopeX + (float(firstRow + row) + .5f - y[0]) * slopeY -
                                     .5f * (std::fabs(slopeX) + std::fabs(slopeY))) - lost);
        }
        const uint32_t value = start + uint32_t(first - startCell) * stepX + uint32_t(row - startRow) * stepY;
        uint16_t* cells = into[firstRow + row] + first;
        uint16_t* by = names[firstRow + row] + first;
#if defined(__ARM_NEON)
        int32x4_t v = vaddq_s32(vdupq_n_s32(int32_t(value)), ramps);
        for (int n = end - first; n > 0; n -= 8, cells += 8, v = vaddq_s32(v, step8)) {
            uint16x8_t depth = vcombine_u16(vqshrun_n_s32(v, 8), vqshrun_n_s32(vaddq_s32(v, step4), 8));
            if (n < 8) depth = vandq_u16(depth, vld1q_u16(kFirst[n]));
            const uint16x8_t before = vld1q_u16(cells);
            if (!m_all) vst1q_u16(by, vbslq_u16(vcgtq_u16(depth, before), self, vld1q_u16(by))), by += 8;
            vst1q_u16(cells, vmaxq_u16(before, depth));
        }
#else
        uint32_t v = value;
        for (int n = end - first; n > 0; --n, ++cells, ++by, v += stepX) {
            const int32_t depth = std::min(int32_t(v) >> 8, int32_t(0xffff));
            if (depth <= *cells) continue;
            *cells = uint16_t(depth);
            if (!m_all) *by = m_face;
        }
#endif
    }
    ++m_drawn;
}

VIEW void View::block(const Box& box) {
    m_face = kNone;
    const Vec3 to = m_eye - box.centre;
    const float distance = std::sqrt(Dot(to, to));
    if (!(distance > 0)) return;
    const Vec3 n = to * (1.f / distance);
    float far = distance;  // from the eye to the box's end along -n
    float seen[3];         // the one of two opposite faces that the eye sees, if any
    for (int k = 0; k < 3; ++k) {
        const float along = Dot(to, box.axis[k]), half = Dot(box.axis[k], box.axis[k]);
        seen[k] = along > half ? 1.f : along < -half ? -1.f : 0.f;
        far += std::fabs(Dot(n, box.axis[k]));
    }
    float x[8], y[8], q[8];
    for (int i = 0; i < 8; ++i) {
        Vec3 p = box.centre;
        for (int k = 0; k < 3; ++k) p = i >> k & 1 ? p + box.axis[k] : p - box.axis[k];
        const Eye e = project(p);
        if (!(e.w > m_near)) return;  // Next to the camera or around it
        // Not the corner's own depth but that of its ray at the plane through the far end
        const float near = 1.f / e.w;
        x[i] = e.x * near, y[i] = e.y * near, q[i] = near * Dot(n, m_eye - p) / far;
    }
    Corners face[3];
    float size[3];
    bool drawn[3];
    for (int k = 0; k < 3; ++k) {
        const int u = 1 << (k + 1) % 3, v = 1 << (k + 2) % 3, at = seen[k] > 0 ? 1 << k : 0;
        const int i[4] = {at, at | u, at | u | v, at | v};
        const float fx[4] = {x[i[0]], x[i[1]], x[i[2]], x[i[3]]}, fy[4] = {y[i[0]], y[i[1]], y[i[2]], y[i[3]]},
                    fq[4] = {q[i[0]], q[i[1]], q[i[2]], q[i[3]]};
        face[k] = {F4::load(fx), F4::load(fy), F4::load(fq)};
        size[k] = area(face[k]);
        drawn[k] = seen[k] != 0 && !thin(face[k].x.next() - face[k].x, face[k].y.next() - face[k].y, size[k], false);
    }
    for (int k = 0; k < 3; ++k) {
        if (!drawn[k]) continue;
        const int u = (k + 1) % 3, v = (k + 2) % 3;
        // An edge that another face shares is no outline.
        const bool outline[4] = {!(drawn[v] && seen[v] < 0), !(drawn[u] && seen[u] > 0),
                                 !(drawn[v] && seen[v] > 0), !(drawn[u] && seen[u] < 0)};
        const unsigned edges = unsigned(outline[0]) | unsigned(outline[1]) << 1 | unsigned(outline[2]) << 2 | unsigned(outline[3]) << 3;
        fillCells(face[k], edges, size[k]), fillFine(face[k], edges, size[k]);
    }
}
#undef View
#undef VIEW

template class OcclusionView<120, 68>;
#ifndef __vita__
template class OcclusionView<160, 160, 8>;
#endif

}  // namespace fsw::scene
