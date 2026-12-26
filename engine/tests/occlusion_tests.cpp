// The occlusion buffer (scene/occlusion.h) against a full-size depth buffer: whatever it calls hidden or outside must not
// have a single pixel in the 960 x 544 picture.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <thread>
#include <utility>
#include <vector>

#include "render/behind_walls.h"
#include "scene/occlusion.h"
#include "scene/scene.h"
#include "scene/viewport.h"

using namespace fsw::scene;
using Triangle = OcclusionBuffer::Triangle;
using Result = OcclusionBuffer::Result;

static int g_failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++g_failures; } } while (0)

namespace {
constexpr int kW = 960, kH = 544;
constexpr float kExtend = 1.3235294f;

ViewportState Camera(const Vec3& at, float yaw, float pitch) {
    ZeroCameraView cam;
    cam.nearZ = .1f;
    cam.farZ = 400;
    const Vec3 forward{std::cos(yaw) * std::cos(pitch), std::sin(pitch), std::sin(yaw) * std::cos(pitch)};
    const Vec3 right = Normalize(Cross({0, 1, 0}, forward)), up = Cross(forward, right);
    cam.proj = {{{0, 0, 1.0002f, 1}, {0, 1.589f, 0, 0}, {1.1917f, 0, 0, 0}, {0, 0, -.10002f, 0}}};
    // depth in x, up in y, right in z
    const Vec3 axis[3] = {forward, up, right};
    for (int k = 0; k < 3; ++k) {
        cam.view.m[0][k] = axis[k].x;
        cam.view.m[1][k] = axis[k].y;
        cam.view.m[2][k] = axis[k].z;
        cam.view.m[3][k] = -Dot(axis[k], at);
    }
    ViewportState vp;
    XbSetCamera(&vp, cam);
    return vp;
}

struct Corner { double x, y, w; };
Corner Project(const ViewportState& vp, const Vec3& p) {
    double v[3], r[2];
    for (int k = 0; k < 3; ++k)
        v[k] = double(p.x) * vp.view.m[0][k] + double(p.y) * vp.view.m[1][k] + double(p.z) * vp.view.m[2][k] + vp.view.m[3][k];
    for (int k = 0; k < 2; ++k)
        r[k] = v[0] * vp.proj.m[0][k] + v[1] * vp.proj.m[1][k] + v[2] * vp.proj.m[2][k] + vp.proj.m[3][k] - 2048. * v[2];
    return {r[0] * (kW / (640. * kExtend)) + v[2] * (kW / 2), r[1] * (kH / 448.) + v[2] * (kH / 2), v[2]};
}

// The pixels whose centres lie in the triangle, as the GPU draws it
struct Picture {
    const ViewportState& vp;
    std::vector<float> depth = std::vector<float>(kW * kH, 1e9f);
    template<class F>
    void triangle(const Vec3 (&p)[3], int sides, F&& pixel) const {
        Corner in[3], c[4];
        for (int k = 0; k < 3; ++k) in[k] = Project(vp, p[k]);
        int n = 0;
        for (int k = 0; k < 3; ++k) {
            const Corner &a = in[k], &b = in[(k + 1) % 3];
            const double near = vp.nearZ;
            if (a.w > near) c[n++] = a;
            if ((a.w > near) != (b.w > near)) {
                const double s = (near - a.w) / (b.w - a.w);
                c[n++] = {a.x + (b.x - a.x) * s, a.y + (b.y - a.y) * s, near};
            }
        }
        for (int k = 0; k < n; ++k) c[k].x /= c[k].w, c[k].y /= c[k].w, c[k].w = 1 / c[k].w;
        for (int k = 1; k + 1 < n; ++k)
            pixels(c[0], c[k], c[k + 1], sides, [&](int i, double q) { pixel(i, float(1 / q)); });
    }
    // `w` holds 1 / distance here, which is linear on the screen.
    template<class F>
    static void pixels(const Corner& a, const Corner& b, const Corner& d, int sides, F&& pixel) {
        const double area = (b.x - a.x) * (d.y - a.y) - (d.x - a.x) * (b.y - a.y);
        if (area == 0 || !(sides & (area < 0 ? OcclusionBuffer::Front : OcclusionBuffer::Back))) return;
        const int x0 = std::max(0, int(std::floor(std::min({a.x, b.x, d.x})))), x1 = std::min(kW - 1, int(std::ceil(std::max({a.x, b.x, d.x}))));
        const int y0 = std::max(0, int(std::floor(std::min({a.y, b.y, d.y})))), y1 = std::min(kH - 1, int(std::ceil(std::max({a.y, b.y, d.y}))));
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                const double px = x + .5, py = y + .5;
                const double u = ((d.x - b.x) * (py - b.y) - (px - b.x) * (d.y - b.y)) / area;
                const double v = ((a.x - d.x) * (py - d.y) - (px - d.x) * (a.y - d.y)) / area;
                const double w = 1 - u - v;
                if (u < 0 || v < 0 || w < 0) continue;
                pixel(y * kW + x, u * a.w + v * b.w + w * d.w);
            }
    }
    void draw(const Triangle& t) {
        triangle(t.p, t.sides, [&](int i, float d) { depth[size_t(i)] = std::min(depth[size_t(i)], d); });
    }
    // A box inside a building: over its silhouette, the depth of the plane through its far end
    void block(const OcclusionBuffer::Box& b, const Vec3& eye) {
        const Vec3 to = eye - b.centre, n = Normalize(to);
        float far = std::sqrt(Dot(to, to));
        for (const Vec3& a : b.axis) far += std::fabs(Dot(n, a));
        sides(b, [&](const Vec3 (&t)[3]) {
            Corner c[3];
            for (int k = 0; k < 3; ++k) {
                c[k] = Project(vp, t[k]);
                c[k] = {c[k].x / c[k].w, c[k].y / c[k].w, -Dot(n, t[k] - eye) / (far * c[k].w)};  // <= 0: the ray misses the plane
            }
            pixels(c[0], c[1], c[2], 3, [&](int i, double q) {
                if (q > 0) depth[size_t(i)] = std::min(depth[size_t(i)], float(1 / q));
            });
        });
    }
    template<class F>
    static void sides(const OcclusionBuffer::Box& b, F&& f) {
        auto at = [&](int i) {
            return b.centre + b.axis[0] * (i & 1 ? 1.f : -1.f) + b.axis[1] * (i & 2 ? 1.f : -1.f) + b.axis[2] * (i & 4 ? 1.f : -1.f);
        };
        static constexpr int side[6][4] = {{0, 1, 3, 2}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 3, 7, 5}};
        for (const auto& s : side)
            for (int half = 0; half < 2; ++half) f({at(s[0]), at(s[half + 1]), at(s[half + 2])});
    }
    // The pixels of a solid box that nothing hides
    int visible(const OcclusionBuffer::Box& b) const {
        int count = 0;
        sides(b, [&](const Vec3 (&t)[3]) { triangle(t, 3, [&](int i, float d) { count += d < depth[size_t(i)]; }); });
        return count;
    }
};

struct Level {
    std::vector<std::vector<Triangle>> pieces;
    std::vector<OcclusionBuffer::Box> blocks;
    // A wall from `a` along `u` and `v` in nu x nv panels; `open` leaves panels out (windows and doors).
    template<class Open>
    void wall(std::vector<Triangle>& out, const Vec3& a, const Vec3& u, const Vec3& v, int nu, int nv, uint8_t sides,
              std::mt19937& rnd, Open&& open) {
        auto at = [&](int i, int j) { return a + u * (float(i) / float(nu)) + v * (float(j) / float(nv)); };
        for (int i = 0; i < nu; ++i)
            for (int j = 0; j < nv; ++j) {
                if (open(i, j)) continue;
                const Vec3 p[4] = {at(i, j), at(i + 1, j), at(i + 1, j + 1), at(i, j + 1)};
                const unsigned k = rnd() & 1;
                out.push_back({{p[k], p[k + 1], p[(k + 2) & 3]}, sides});
                out.push_back({{p[k], p[(k + 2) & 3], p[(k + 3) & 3]}, sides});
            }
    }
};

Level Town(std::mt19937& rnd) {
    auto real = [&](float a, float b) { return a + (b - a) * float(rnd() % 10001) * 1e-4f; };
    Level level;
    auto closed = [](int, int) { return false; };
    // the ground, in tiles that rise and fall a little
    std::vector<float> height(25 * 25);
    for (float& h : height) h = real(-.15f, .15f);
    for (int i = 0; i < 24; ++i) {
        auto& piece = level.pieces.emplace_back();
        for (int j = 0; j < 24; ++j) {
            auto at = [&](int x, int z) { return Vec3{float(x) * 5 - 60, height[size_t(x * 25 + z)], float(z) * 5 - 60}; };
            const Vec3 p[4] = {at(i, j), at(i, j + 1), at(i + 1, j + 1), at(i + 1, j)};
            piece.push_back({{p[0], p[1], p[2]}, OcclusionBuffer::Front});
            piece.push_back({{p[0], p[2], p[3]}, OcclusionBuffer::Front});
        }
    }
    for (int house = 0; house < 30; ++house) {
        const float angle = real(0, 6.283f), w = real(4, 14), d = real(4, 12), h = real(3, 11);
        const Vec3 x{std::cos(angle), 0, std::sin(angle)}, z{-x.z, 0, x.x}, up{0, 1, 0};
        const Vec3 origin{real(-55, 55), -.3f, real(-55, 55)};
        const uint8_t sides = rnd() % 3 ? OcclusionBuffer::Front : 3;
        const int floors = std::max(1, int(h / 3)), nu = std::max(1, int(w / 2.5f)), nd = std::max(1, int(d / 2.5f));
        const unsigned openings = rnd() % 4;
        const unsigned seed = rnd();
        auto windows = [&](int i, int j) { return openings && !((seed >> ((i * 5 + j * 3) & 15)) % (openings + 1)); };
        const Vec3 a = origin, b = origin + x * w, c = b + z * d, e = origin + z * d;
        auto* piece = &level.pieces.emplace_back();
        // wound so that the outside is the side drawn
        level.wall(*piece, b, x * -w, up * h, nu, floors, sides, rnd, windows);
        if (rnd() & 1) piece = &level.pieces.emplace_back();
        level.wall(*piece, c, z * -d, up * h, nd, floors, sides, rnd, closed);
        level.wall(*piece, e, x * w, up * h, nu, floors, sides, rnd, windows);
        if (rnd() & 1) piece = &level.pieces.emplace_back();
        level.wall(*piece, a, z * d, up * h, nd, floors, sides, rnd, windows);
        level.wall(*piece, a + up * h, z * d, x * w, nd, nu, sides, rnd, closed);
        // Every other house with the record of its inside, which may stick out of a wall
        if (house & 1) {
            auto& block = level.blocks.emplace_back();
            block.centre = origin + x * (w * .5f + real(-.2f, .2f)) + z * (d * .5f + real(-.2f, .2f));
            block.axis[0] = x * (w * .5f * real(.6f, 1.02f));
            block.axis[1] = up * (h * real(.6f, 1));
            block.axis[2] = z * (d * .5f * real(.6f, 1.02f));
        }
    }
    return level;
}

// The whole level, or as the scene does it: what is in the view from front to back, without what is hidden by then
unsigned Draw(OcclusionBuffer& buffer, const std::vector<OcclusionBuffer::Box>& pieces, bool ordered, const std::vector<bool>& gone = {}) {
    std::vector<std::pair<float, uint32_t>> seen;
    for (uint32_t i = 0; i < pieces.size(); ++i) {
        float nearest = 0;
        if (!gone.empty() && gone[i]) continue;
        if (ordered && !buffer.inView(pieces[i], &nearest)) continue;
        buffer.present(i);
        seen.push_back({nearest, i});
    }
    std::sort(seen.begin(), seen.end());
    unsigned hidden = 0;
    for (const auto& [nearest, i] : seen) {
        if (ordered && buffer.covered(pieces[i])) ++hidden;
        else buffer.draw(i, nearest);
    }
    return hidden;
}

// Those of the boxes that are gone by the balls around them
std::vector<bool> Balls(OcclusionBuffer& buffer, const std::vector<OcclusionBuffer::Box>& boxes) {
    std::vector<OcclusionBuffer::Ball> balls;
    for (const auto& b : boxes)
        balls.push_back({b.centre.x, b.centre.y, b.centre.z, std::sqrt(Dot(b.axis[0], b.axis[0]) + Dot(b.axis[1], b.axis[1]) + Dot(b.axis[2], b.axis[2]))});
    balls.resize((balls.size() + 3) / 4 * 4);
    std::vector<bool> gone;
    for (size_t i = 0; i < balls.size(); i += 4)
        for (unsigned k = 0, four = buffer.gone(&balls[i]); k < 4; ++k) gone.push_back(four >> k & 1);
    gone.resize(boxes.size());
    return gone;
}

// What came before the picture: nothing, eleven steps of the camera, the same and then a jump, or the same and then a third
// of the meshes is gone
enum class Before { Nothing, Steps, Jump, Gone };
void Towns(bool ordered, Before before = Before::Nothing) {
    const bool series = before != Before::Nothing;
    std::mt19937 rnd(20051214);
    auto real = [&](float a, float b) { return a + (b - a) * float(rnd() % 10001) * 1e-4f; };
    int tested = 0, hidden = 0, found = 0, wrong = 0, wrongPixels = 0, outside = 0, byBalls = 0;
    unsigned left = 0, blocks = 0, faces = 0, steps[12]{};
    for (int town = 0; town < 5; ++town) {
        const Level level = Town(rnd);
        OcclusionBuffer buffer;
        // (In every other town the pieces belong to things, two or three each)
        for (size_t i = 0; i < level.pieces.size(); ++i) buffer.add(level.pieces[i], town & 1 ? uint16_t(i / 3 + 1) : uint16_t(0));
        buffer.finish();
        CHECK(buffer.pieces().size() == level.pieces.size());
        size_t triangles = 0;
        for (const auto& p : level.pieces) triangles += p.size();
        CHECK(buffer.faces() > triangles / 3 && buffer.faces() < triangles);
        std::vector<OcclusionBuffer::Box> boxes;
        for (const auto& p : level.pieces) {
            Vec3 lo{1e9f, 1e9f, 1e9f}, hi = lo * -1.f;
            for (const auto& t : p)
                for (const Vec3& v : t.p)
                    lo = {std::min(lo.x, v.x), std::min(lo.y, v.y), std::min(lo.z, v.z)},
                    hi = {std::max(hi.x, v.x), std::max(hi.y, v.y), std::max(hi.z, v.z)};
            boxes.emplace_back((lo + hi) * .5f, (hi - lo) * .5f, Mat4{});
        }
        for (int view = 0; view < 8; ++view) {
            Vec3 eye{real(-45, 45), view % 3 ? real(1, 2.2f) : real(3, 14), real(-45, 45)};
            const float yaw = real(0, 6.283f), pitch = view % 3 ? real(-.15f, .15f) : real(-.7f, 0);
            const auto vp = Camera(eye, yaw, pitch);
            std::vector<bool> gone(level.pieces.size());
            if (before == Before::Gone) {
                std::mt19937 some(unsigned(town * 8 + view));
                for (size_t i = 0; i < gone.size(); ++i) gone[i] = some() % 3 == 0;
            }
            Picture picture{vp};
            for (size_t i = 0; i < level.pieces.size(); ++i)
                if (!gone[i])
                    for (const auto& t : level.pieces[i]) picture.draw(t);
            std::vector<OcclusionBuffer::Box> tests;
            for (int i = 0; i < 150; ++i) {
                Mat4 world;
                const float a = real(0, 6.283f), s = real(.2f, 1);
                world.m[0][0] = std::cos(a) * s, world.m[0][2] = std::sin(a) * s;
                world.m[2][0] = -std::sin(a) * s, world.m[2][2] = std::cos(a) * s;
                world.m[1][1] = s;
                world.m[3][0] = real(-55, 55), world.m[3][1] = real(0, 3), world.m[3][2] = real(-55, 55);
                const Vec3 centre{real(-1, 1), 0, 0};
                tests.emplace_back(centre, Vec3{real(.05f, 3), real(.05f, 2), real(.05f, 3)}, world);
            }
            const Vec3 aside = before == Before::Jump ? Vec3{9, 0, -7} : Vec3{};
            for (int step = series ? 11 : 0; step > 0; --step) {
                buffer.begin(Camera(eye + aside + Vec3{.12f, 0, -.08f} * float(step), yaw - .01f * float(step), pitch), kExtend, false);
                Draw(buffer, boxes, ordered);
                steps[step] += buffer.drawnFaces();
                // (What balls are behind is remembered as well)
                if (view & 2) Balls(buffer, tests);
                else for (const auto& box : tests) buffer.test(box);
            }
            buffer.begin(vp, kExtend, !series);
            if (view & 1) {
                for (const auto& b : level.blocks) {
                    // (one that reaches the near plane, .1, hides nothing)
                    bool behind = false;
                    Picture::sides(b, [&](const Vec3 (&t)[3]) {
                        for (const Vec3& p : t) behind |= Project(vp, p).w < .101;
                    });
                    if (!behind) picture.block(b, eye);
                    buffer.block(b);
                }
                blocks += buffer.drawnFaces();
            }
            const unsigned drawn = buffer.drawnFaces();
            left += Draw(buffer, boxes, ordered, gone);
            faces += buffer.drawnFaces() - drawn;
            const std::vector<bool> balls = Balls(buffer, tests);
            for (size_t i = 0; i < tests.size(); ++i) {
                const auto& box = tests[i];
                const int pixels = picture.visible(box);
                const auto r = buffer.test(box);
                byBalls += balls[i];
                CHECK(!balls[i] || (!pixels && r != Result::Visible));
                ++tested;
                hidden += !pixels;
                found += !pixels && r != Result::Visible;
                outside += r == Result::Outside;
                if (pixels && r != Result::Visible) {
                    ++wrong;
                    wrongPixels += pixels;
                    if (r == Result::Outside) CHECK(false);
                }
            }
        }
    }
    const unsigned first = steps[11], later = *std::max_element(steps, steps + 11);
    static constexpr const char* names[] = {"", ", after a few steps", ", after a jump", ", a third of it gone"};
    std::printf("%s%s: %d boxes, %d without a pixel, %d of them found (%d outside, %d by balls); %d wrong with %d pixels; "
                "%u pieces left out; %u faces, before that %u and later up to %u\n",
                ordered ? "front to back" : "all", names[int(before)], tested, hidden, found, outside, byBalls, wrong, wrongPixels, left, faces,
                first, later);
    CHECK(blocks > 20 && (!ordered || left > 80));
    CHECK(wrong == 0);
    CHECK(found * 20 > hidden * 19 && byBalls * 3 > found * 2);
    CHECK(before == Before::Nothing || before == Before::Jump || faces * 5 < first * 2);
    CHECK(later * 5 < first * 2 || !series);
}

// A headset's eye as the camera of a Picture
ViewportState Camera(const fsw::stereo::Eye& eye) {
    ViewportState vp;
    vp.view = eye.view;
    vp.proj = {};
    const float w = eye.right - eye.left, h = eye.up - eye.down;
    vp.proj.m[0][0] = 640 * kExtend / w, vp.proj.m[2][0] = 2048 + 640 * kExtend * (-eye.left / w - .5f);
    vp.proj.m[1][1] = -448 / h, vp.proj.m[2][1] = 2048 + 448 * (eye.up / h - .5f);
    vp.proj.m[2][3] = 1, vp.proj.m[3][3] = 0;
    vp.nearZ = .04f;
    return vp;
}

// Where a head is and looks: `lean` turns it about its gaze
struct Head {
    Vec3 at;
    float yaw = 0, pitch = 0, lean = 0;
    fsw::stereo::Eye eye(int which) const {
        const Vec3 ahead{std::cos(yaw) * std::cos(pitch), std::sin(pitch), std::sin(yaw) * std::cos(pitch)};
        const Vec3 level = Normalize(Cross({0, 1, 0}, ahead)), above = Cross(ahead, level);  // (as Camera above)
        const float c = std::cos(lean), s = std::sin(lean);
        const Vec3 side = level * c + above * s, up = above * c - level * s, from = at + side * (which ? .032f : -.032f);
        fsw::stereo::Eye e;
        const Vec3 axis[3] = {side, up, ahead};
        for (int k = 0; k < 3; ++k) {
            e.view.m[0][k] = axis[k].x, e.view.m[1][k] = axis[k].y, e.view.m[2][k] = axis[k].z;
            e.view.m[3][k] = -Dot(axis[k], from);
        }
        e.left = which ? -.84f : -1.38f, e.right = which ? 1.38f : .84f, e.up = .97f, e.down = -1.43f;
        return e;
    }
};
// How somebody looks at a town: the height of the eyes, how far the head leans and how far it looks up and down
struct Posture {
    const char* name;
    float low, high, lean, tilt;
};
constexpr Posture kPostures[] = {{"standing", 1.2f, 1.9f, .05f, .5f}, {"lying", .25f, .45f, .4f, .3f}, {"crouching and leaning", .6f, 1, .8f, .4f},
                                 {"on a roof", 4, 12, .2f, .7f}, {"looking up and down", .3f, 1.9f, .3f, 1.3f}};

// Two eyes that walk through a town and look about: what the list leaves out has no pixel in either picture.
void Eyes() {
    using namespace fsw;
    std::mt19937 rnd(20041);
    auto real = [&](float a, float b) { return a + (b - a) * float(rnd() % 10001) * 1e-4f; };
    int asked = 0, unseen = 0, left = 0, wrong = 0, walls = 0;
    for (int town = 0; town < 4; ++town) {
        const Level made = Town(rnd);
        // Half of the pieces are doors, lamps and the like: they hide nothing
        auto level = std::make_shared<OcclusionLevel>();
        std::vector<uint8_t> solid;
        for (const auto& p : made.pieces) {
            level->add(p);
            Vec3 lo{1e9f, 1e9f, 1e9f}, hi = lo * -1.f;
            for (const auto& t : p)
                for (const Vec3& v : t.p)
                    lo = {std::min(lo.x, v.x), std::min(lo.y, v.y), std::min(lo.z, v.z)},
                    hi = {std::max(hi.x, v.x), std::max(hi.y, v.y), std::max(hi.z, v.z)};
            level->boxes.emplace_back((lo + hi) * .5f, (hi - lo) * .5f, Mat4{});
            solid.push_back(rnd() % 4 != 0);
        }
        level->finish();
        render::BehindWalls behind;
        for (int way = 0; way < 6; ++way) {
            const Posture& how = kPostures[way < 2 ? 0 : way - 1];
            Head head{{real(-45, 45), real(how.low, how.high), real(-45, 45)}, real(0, 6.283f)};
            const Vec3 step{real(-.1f, .1f), 0, real(-.1f, .1f)};
            for (int picture = 0; picture < 24; ++picture) {
                head.at = head.at + step, head.yaw += real(-.05f, .05f);
                head.pitch = std::clamp(head.pitch + real(-.15f, .15f) * how.tilt, -how.tilt, how.tilt);
                head.lean = std::clamp(head.lean + real(-.2f, .2f) * how.lean, -how.lean, how.lean);
                const stereo::Eye eyes[2] = {head.eye(0), head.eye(1)};
                render::DisplayList list;
                float view[4][4]{}, proj[4][4]{};
                proj[2][2] = 6000, proj[3][2] = 670000, proj[2][3] = 1;
                stereo::anchor.scene = 1;
                const uint16_t camera = list.useCamera(1, view, proj, 0);
                list.level = level;
                // One in five is gone from this picture (never the same ones), one is drawn with a camera of its own. Half of
                // what hides nothing comes as something that moves.
                std::vector<uint32_t> number(made.pieces.size());
                for (uint32_t i = 0; i < made.pieces.size(); ++i) {
                    if (!(rnd() % 5)) continue;
                    if (const auto& b = level->boxes[i]; !solid[i] && i % 2)
                        number[i] = list.addBoxed({0, camera, 0}, {{b.centre.x - b.axis[0].x, b.centre.y - b.axis[1].y, b.centre.z - b.axis[2].z},
                                                                   {b.centre.x + b.axis[0].x, b.centre.y + b.axis[1].y, b.centre.z + b.axis[2].z}});
                    else number[i] = list.addBoxed({i, camera, 0, false, solid[i] != 0});
                }
                const uint32_t other = list.addBoxed({0, 0, 0, false, false});
                behind.start(list, eyes[0], way == 1 ? nullptr : &eyes[1]);
                behind.finish();
                CHECK(!behind.hides(0) && !behind.hides(other) && !behind.hides(other + 1));
                walls += int(behind.count());
                if (picture % 4 != 3) continue;
                std::vector<int> pixels(made.pieces.size());
                for (int e = 0; e < (way == 1 ? 1 : 2); ++e) {
                    const auto vp = Camera(eyes[e]);
                    Picture all{vp};
                    // (what hides nothing in the buffer still stands in the picture, but not for this count)
                    for (size_t i = 0; i < made.pieces.size(); ++i)
                        if (number[i] && solid[i])
                            for (const auto& t : made.pieces[i]) all.draw(t);
                    for (size_t i = 0; i < made.pieces.size(); ++i)
                        if (number[i])
                            for (const auto& t : made.pieces[i])
                                all.triangle(t.p, t.sides, [&](int k, float d) { pixels[i] += d <= all.depth[size_t(k)] * 1.0001f; });
                }
                for (size_t i = 0; i < made.pieces.size(); ++i) {
                    if (!number[i]) continue;
                    ++asked;
                    unseen += !pixels[i];
                    left += behind.hides(number[i]);
                    if (pixels[i] && behind.hides(number[i])) ++wrong;
                }
            }
        }
    }
    stereo::anchor = {};
    std::printf("two eyes: %d pieces, %d without a pixel, %d left out, %d of them wrong\n", asked, unseen, left, wrong);
    CHECK(!wrong && walls > 0 && left * 10 > unseen * 6);
}

// The strip of finer rows at the horizon: with it as well nothing is hidden that has a pixel, whoever looks; it hides more from
// somebody who lies; and a series of pictures has it only while it is worth its time.
void Strip() {
    using namespace fsw;
    using View = OcclusionView<160, 160, 8>;
    using Result = View::Result;
    std::mt19937 rnd(20260324);
    auto real = [&](float a, float b) { return a + (b - a) * float(rnd() % 10001) * 1e-4f; };
    struct Count { int asked = 0, unseen = 0, hidden = 0, finer = 0, wrong = 0; } counts[std::size(kPostures)];
    for (int town = 0; town < 4; ++town) {
        const Level made = Town(rnd);
        auto level = std::make_shared<OcclusionLevel>();
        std::vector<OcclusionLevel::Box> boxes;
        for (const auto& p : made.pieces) {
            level->add(p);
            Vec3 lo{1e9f, 1e9f, 1e9f}, hi = lo * -1.f;
            for (const auto& t : p)
                for (const Vec3& v : t.p)
                    lo = {std::min(lo.x, v.x), std::min(lo.y, v.y), std::min(lo.z, v.z)},
                    hi = {std::max(hi.x, v.x), std::max(hi.y, v.y), std::max(hi.z, v.z)};
            boxes.emplace_back((lo + hi) * .5f, (hi - lo) * .5f, Mat4{});
        }
        level->finish();
        auto view = std::make_unique<View>();
        view->of(level);
        // Things of a hand's or a man's size that lie and stand about
        std::vector<OcclusionLevel::Box> things, many;
        for (int i = 0; i < 3000; ++i) {
            const Vec3 half{real(.05f, .8f), real(.05f, 1), real(.05f, .8f)};
            (i < 400 ? things : many).emplace_back(Vec3{real(-58, 58), half.y + real(0, .3f), real(-58, 58)}, half, Mat4{});
        }
        const auto draw = [&](const Head& head, bool all) {
            const stereo::Eye e = head.eye(0);
            view->begin(e.view, e.left, e.right, e.up, e.down, .04f, all);
            std::vector<std::pair<float, uint32_t>> order;
            for (uint32_t i = 0; i < boxes.size(); ++i)
                if (float nearest; view->inView(boxes[i], &nearest)) view->present(i), order.push_back({nearest, i});
            std::sort(order.begin(), order.end());
            for (const auto& [nearest, i] : order)
                if (!view->covered(boxes[i])) view->draw(i, nearest);
        };
        for (size_t how = 0; how < std::size(kPostures); ++how) {
            const Posture& p = kPostures[how];
            Count& count = counts[how];
            for (int n = 0; n < 5; ++n) {
                const Head head{{real(-45, 45), real(p.low, p.high), real(-45, 45)}, real(0, 6.283f), real(-p.tilt, p.tilt), real(-p.lean, p.lean)};
                draw(head, true);
                const auto vp = Camera(head.eye(0));
                Picture picture{vp};
                for (const auto& piece : made.pieces)
                    for (const auto& t : piece) picture.draw(t);
                for (const auto& thing : things) {
                    const Result r = view->test(thing);
                    const int pixels = picture.visible(thing);
                    if (r == Result::Outside) {
                        count.wrong += pixels != 0;
                        continue;
                    }
                    ++count.asked, count.unseen += !pixels, count.hidden += r == Result::Hidden;
                    count.wrong += pixels && r == Result::Hidden;
                }
                count.finer += int(view->finerBoxes());
            }
        }
        // A series: tried for eight pictures, then again after ninety, and at once for an eye that sinks
        Head lying;
        unsigned most = 0;
        for (int n = 0; n < 40; ++n) {
            const Head head{{real(-45, 45), .3f, real(-45, 45)}, real(0, 6.283f)};
            draw(head, true);
            for (const auto& thing : many) view->test(thing);
            if (view->finerBoxes() > most) most = view->finerBoxes(), lying = head;
        }
        Head standing = lying;
        standing.at.y = 1.7f;
        // How many of the next n pictures have it, with the many things and without
        const auto pictures = [&](const Head& head, int n, bool there) {
            int with = 0;
            for (int i = 0; i < n; ++i) {
                draw(head, false);
                with += view->fineTop() >= 0;
                if (there)
                    for (const auto& thing : many) view->test(thing);
            }
            return with;
        };
        CHECK(most > 30);
        CHECK(pictures(standing, 8, false) == 8 && pictures(standing, 91, false) == 0 && pictures(standing, 8, false) == 8);
        CHECK(pictures(standing, 20, false) == 0 && pictures(lying, 8, false) == 8 && pictures(lying, 20, false) == 0);
        CHECK(pictures(standing, 8, true) == 8 && pictures(lying, 200, true) == 200);
        CHECK(pictures(lying, 8, false) == 8 && pictures(lying, 90, false) == 0);
    }
    // A wall 10 m ahead whose side or top ends in a face too narrow for a cell: what peeps out past that is seen.
    int peeping = 0, hidden = 0;
    for (int n = 0; n < 400; ++n) {
        const bool top = n & 1;
        const float end = float(n / 2) * .003f - .3f, narrow = end + .02f;
        auto level = std::make_shared<OcclusionLevel>();
        const auto at = [&](float along, float across) { return top ? Vec3{10, along, across} : Vec3{10, across, along}; };
        for (const auto& [from, to] : {std::pair(-8.f, end), std::pair(end, narrow)}) {
            const Vec3 p[4] = {at(from, -8), at(from, 8), at(to, 8), at(to, -8)};
            level->add(std::vector<Triangle>{{{p[0], p[1], p[2]}, 3}, {{p[0], p[2], p[3]}, 3}});
        }
        level->finish();
        CHECK(level->faces() == 2);
        auto view = std::make_unique<View>();
        view->of(level);
        const stereo::Eye e = Head{{0, 0, -.032f}}.eye(0);  // (its own place: 0, 0, 0)
        view->begin(e.view, e.left, e.right, e.up, e.down, .04f, true);
        view->present(0), view->present(1);
        view->draw(0, 10), view->draw(1, 10);
        for (const float across : {-3.f, 0.f, .1f, 3.f})
            for (const float along : {narrow * 2 + .025f, end * 2 - .7f}) {
                Vec3 thing = at(along, across);
                thing.x = 20;
                (along > end * 2 ? peeping : hidden) += view->test({thing, {.02f, .02f, .02f}, Mat4{}}) == Result::Hidden;
            }
    }
    CHECK(!peeping && hidden == 1600);
    for (size_t how = 0; how < std::size(kPostures); ++how) {
        const Count& c = counts[how];
        std::printf("finer rows, %s: %d things, %d without a pixel, %d hidden, %d of them only by the rows; %d wrong\n", kPostures[how].name, c.asked, c.unseen,
                    c.hidden, c.finer, c.wrong);
        CHECK(!c.wrong && c.hidden * 10 > c.unseen * 8);
    }
    CHECK(counts[1].finer > 100);
}

// Single walls 10 m ahead, seen along +x
void Walls() {
    const auto vp = Camera({0, 0, 0}, 0, 0);
    auto quad = [](std::vector<Triangle>& out, float x, float z0, float z1, float y0, float y1, uint8_t sides) {
        const Vec3 p[4] = {{x, y0, z0}, {x, y0, z1}, {x, y1, z1}, {x, y1, z0}};
        out.push_back({{p[0], p[1], p[2]}, sides});
        out.push_back({{p[0], p[2], p[3]}, sides});
    };
    auto box = [](float x, float y, float z, float half) { return OcclusionBuffer::Box({x, y, z}, {half, half, half}, Mat4{}); };
    auto drawn = [&](const std::vector<std::vector<Triangle>>& pieces) {
        OcclusionBuffer b;
        for (const auto& p : pieces) b.add(p);
        b.finish();
        b.begin(vp, kExtend);
        Draw(b, std::vector<OcclusionBuffer::Box>(pieces.size()), false);
        return b;
    };
    std::vector<Triangle> wall;
    quad(wall, 10, -4, 4, -3, 3, 3);
    {
        auto b = drawn({wall});
        CHECK(b.faces() == 1 && b.drawnFaces() == 1);
        CHECK(b.test(box(15, 0, 0, 1)) == Result::Hidden);
        CHECK(b.test(box(15, 0, 5.2f, 1)) == Result::Visible);   // past the wall's edge
        CHECK(b.test(box(8, 0, 0, 1)) == Result::Visible);       // in front of it
        CHECK(b.test(box(10.5f, 0, 0, 1)) == Result::Visible);   // in it
        CHECK(b.test(box(-5, 0, 0, 1)) == Result::Outside);      // behind the camera
        CHECK(b.test(box(15, 0, 40, 1)) == Result::Outside);     // beside the picture
        CHECK(b.test(box(0, 0, 0, 2)) == Result::Visible);       // around the camera
    }
    // One of the two sides is drawn.
    std::vector<Triangle> front, back;
    quad(front, 10, -4, 4, -3, 3, OcclusionBuffer::Front);
    quad(back, 10, -4, 4, -3, 3, OcclusionBuffer::Back);
    const bool one = drawn({front}).test(box(15, 0, 0, 1)) == Result::Hidden, two = drawn({back}).test(box(15, 0, 0, 1)) == Result::Hidden;
    CHECK(one != two);
    // Two meshes that share an edge are one wall; with a gap of 5 cm the box behind it may be seen.
    std::vector<Triangle> left, right, apart;
    quad(left, 10, -4, .2f, -3, 3, 3);
    quad(right, 10, .2f, 4, -3, 3, 3);
    quad(apart, 10, .25f, 4, -3, 3, 3);
    CHECK(drawn({left, right}).test(box(15, 0, 0, 1)) == Result::Hidden);
    CHECK(drawn({left, apart}).test(box(15, 0, 0, 1)) == Result::Visible);
    CHECK(drawn({left}).test(box(15, 0, 0, 1)) == Result::Visible);
    // A long wall that starts behind the camera
    std::vector<Triangle> beside;
    {
        const Vec3 p[4] = {{-20, -3, 2}, {60, -3, 2}, {60, 5, 2}, {-20, 5, 2}};
        beside.push_back({{p[0], p[1], p[2]}, 3});
        beside.push_back({{p[0], p[2], p[3]}, 3});
    }
    auto b = drawn({beside});
    CHECK(b.drawnFaces() == 1);
    CHECK(b.test(box(20, 0, 6, 1)) == Result::Hidden);
    CHECK(b.test(box(20, 0, -6, 1)) == Result::Visible);
    // Nothing to draw
    OcclusionBuffer empty;
    empty.finish();
    empty.begin(vp, kExtend);
    CHECK(empty.test(box(15, 0, 0, 1)) == Result::Visible);
    CHECK(empty.test(box(-5, 0, 0, 1)) == Result::Outside);
    // A building's inside from 8 m to 12 m hides what lies past it, but nothing that it touches.
    auto inside = [&](const OcclusionBuffer::Box& block) {
        empty.begin(vp, kExtend);
        empty.block(block);
        return empty;
    };
    auto house = inside(OcclusionBuffer::Box({10, 0, 0}, {2, 3, 4}, Mat4{}));
    CHECK(house.test(box(15, 0, 0, 1)) == Result::Hidden);
    CHECK(house.test(box(13, 0, 0, 1)) == Result::Visible);
    CHECK(house.test(box(10, 0, 0, 1)) == Result::Visible);
    CHECK(house.test(box(8, 0, 0, .1f)) == Result::Visible);
    CHECK(house.test(box(15, 0, 7, 1)) == Result::Visible);
    CHECK(house.test(box(5, 0, 0, 1)) == Result::Visible);
    CHECK(inside(OcclusionBuffer::Box({1, 0, 0}, {2, 3, 4}, Mat4{})).test(box(15, 0, 0, 1)) == Result::Visible);  // around the camera
    CHECK(inside(OcclusionBuffer::Box({-10, 0, 0}, {2, 3, 4}, Mat4{})).test(box(15, 0, 0, 1)) == Result::Visible);  // behind it
    // One and a half houses: together with the wall in front of its other half
    {
        OcclusionBuffer both;
        std::vector<Triangle> half;
        quad(half, 9, -5, 0, -4, 4, 3);
        both.add(half);
        both.finish();
        both.begin(vp, kExtend);
        both.present(0);
        both.draw(0, 9);
        CHECK(both.test(box(16, 0, 0, 1)) == Result::Visible);
        both.block(OcclusionBuffer::Box({10, 0, 2}, {2, 3, 3}, Mat4{}));
        CHECK(both.test(box(16, 0, 0, 1)) == Result::Hidden);
    }
}
// Every vertex of a skin lies in SkinBox, however the bones are turned.
// The cells of a box: at least those of all pixels that it would have if nothing hid it
void Cells() {
    std::mt19937 rnd(20051214);
    auto real = [&](float a, float b) { return a + (b - a) * float(rnd() % 10001) * 1e-4f; };
    int boxes = 0, close = 0, outside = 0, wrong = 0;
    double cells = 0, needed = 0;
    const Level level = Town(rnd);
    OcclusionBuffer buffer;
    for (const auto& p : level.pieces) buffer.add(p);
    buffer.finish();
    for (int view = 0; view < 40; ++view) {
        const auto vp = Camera({real(-45, 45), real(1, 8), real(-45, 45)}, real(0, 6.283f), real(-.6f, .2f));
        buffer.begin(vp, kExtend);
        for (int i = 0; i < 60; ++i) {
            Mat4 world;
            const float a = real(0, 6.283f);
            world.m[0][0] = std::cos(a), world.m[0][2] = std::sin(a);
            world.m[2][0] = -std::sin(a), world.m[2][2] = std::cos(a);
            world.m[3][0] = real(-50, 50), world.m[3][1] = real(0, 5), world.m[3][2] = real(-50, 50);
            const OcclusionBuffer::Box box({0, 0, 0}, {real(.05f, 6), real(.05f, 3), real(.05f, 6)}, world);
            float nearest;
            const bool in = buffer.inView(box, &nearest);
            OcclusionBuffer::Cells at{0, 0, 0, 0};
            const bool known = in && buffer.cellsOf(box, &at);
            int x0 = kW, x1 = -1, y0 = kH, y1 = -1;
            Picture::sides(box, [&](const Vec3 (&t)[3]) {
                Picture{vp, {}}.triangle(t, 3, [&](int k, float) {
                    x0 = std::min(x0, k % kW), x1 = std::max(x1, k % kW), y0 = std::min(y0, k / kW), y1 = std::max(y1, k / kW);
                });
            });
            const bool any = x1 >= 0;
            if (!in) {
                ++outside;
                CHECK(!any);
                continue;
            }
            if (!known) {
                ++close;
                continue;
            }
            ++boxes;
            constexpr int kX = kW / OcclusionBuffer::kWidth, kY = kH / OcclusionBuffer::kHeight;
            CHECK(at.left >= 0 && at.right < OcclusionBuffer::kWidth && at.top >= 0 && at.bottom < OcclusionBuffer::kHeight);
            wrong += any && (x0 / kX < at.left || x1 / kX > at.right || y0 / kY < at.top || y1 / kY > at.bottom);
            cells += double(std::max(at.right - at.left + 1, 0)) * std::max(at.bottom - at.top + 1, 0);
            if (any) needed += double(x1 / kX - x0 / kX + 1) * (y1 / kY - y0 / kY + 1);
        }
    }
    std::printf("cells of %d boxes: %d wrong, %.1f each where %.1f have a pixel; %d boxes too close to say, %d beside the picture\n", boxes, wrong,
                cells / boxes, needed / boxes, close, outside);
    CHECK(!wrong && boxes > 500 && cells < needed * 2);
}

void Skins() {
    std::mt19937 rnd(7);
    auto real = [&](float a, float b) { return a + (b - a) * float(rnd() % 10001) * 1e-4f; };
    auto turned = [&](float s) {
        Mat4 m;
        const Vec3 x = Normalize({real(-1, 1), real(-1, 1), real(.1f, 1)}), y = Normalize(Cross(x, {real(-1, 1), 1, 0})), z = Cross(x, y);
        const Vec3 rows[3] = {x * s, y * s, z * s};
        for (int i = 0; i < 3; ++i) m.m[i][0] = rows[i].x, m.m[i][1] = rows[i].y, m.m[i][2] = rows[i].z;
        for (int k = 0; k < 3; ++k) m.m[3][k] = real(-3, 3);
        return m;
    };
    for (int round = 0; round < 200; ++round) {
        std::vector<Node> nodes(9);
        std::vector<int> bones;
        std::vector<Mat4> bind;
        for (int i = 0; i < 8; ++i) {
            nodes[size_t(i)].dirty = false;
            nodes[size_t(i)].world = turned(real(.5f, 1.5f));
            bones.push_back(i);
            bind.push_back(turned(1));
        }
        nodes[8].bones = bones;
        Mesh mesh;
        MeshGeometry g;
        g.skinned = true;
        for (int i = 0; i < 60; ++i) {
            auto& v = g.vertices.emplace_back();
            for (float& f : v.pos) f = real(-2, 2);
            const unsigned shares = 1 + rnd() % 3;
            v.flags = shares << 8;
            for (auto& b : v.bones) b = uint8_t(rnd() % 7);
            v.weights[0] = real(0, 1);
            v.weights[1] = real(0, 1 - v.weights[0]);
        }
        OcclusionBuffer::Box box;
        CHECK(!SkinBox(nodes, nodes[8], mesh, g, &box));
        g.measureReach(bind.data(), bind.size());
        CHECK(g.reach.size() == bind.size() && g.reach[7] == 0);
        CHECK(SkinBox(nodes, nodes[8], mesh, g, &box));
        for (const auto& v : g.vertices) {
            Vec3 p[3];
            for (int k = 0; k < 3; ++k)
                p[k] = TransformPoint(TransformPoint({v.pos[0], v.pos[1], v.pos[2]}, bind[v.bones[k]]), nodes[v.bones[k]].world);
            const unsigned shares = v.flags >> 8;
            const Vec3 at = shares == 1 ? p[0] : shares == 2 ? p[1] + (p[0] - p[1]) * v.weights[0]
                          : p[0] * v.weights[0] + p[1] * v.weights[1] + p[2] * (1 - v.weights[0] - v.weights[1]);
            CHECK(std::fabs(at.x - box.centre.x) <= box.axis[0].x && std::fabs(at.y - box.centre.y) <= box.axis[1].y &&
                  std::fabs(at.z - box.centre.z) <= box.axis[2].z);
        }
        nodes[3].flags = 2;  // a part that is switched off leaves its triangles' other corners where they are
        mesh.palette = true;
        CHECK(!SkinBox(nodes, nodes[8], mesh, g, &box));
    }
}

// The same camera, once as the first game gives it and once by its clip space: the same answers
void ClipSpace() {
    std::mt19937 rnd(20060324);
    auto real = [&](float a, float b) { return a + (b - a) * float(rnd() % 10001) * 1e-4f; };
    const Level level = Town(rnd);
    OcclusionBuffer view, clipped;
    for (const auto& p : level.pieces) view.add(p), clipped.add(p);
    view.finish(), clipped.finish();
    const std::vector<OcclusionBuffer::Box> all(level.pieces.size());
    int hidden = 0, other = 0;
    for (int n = 0; n < 12; ++n) {
        const Vec3 eye{real(-45, 45), real(1, 4), real(-45, 45)};
        const auto vp = Camera(eye, real(0, 6.283f), real(-.3f, .1f));
        const Corner zero = Project(vp, {0, 0, 0});
        float clip[3][4];
        for (int k = 0; k < 4; ++k) {
            const Corner c = k == 3 ? zero : Project(vp, {float(k == 0), float(k == 1), float(k == 2)});
            const Corner from = k == 3 ? Corner{0, 0, 0} : zero;
            const double w = c.w - from.w;
            clip[0][k] = float((c.x - from.x) / (kW / 2) - w);
            clip[1][k] = float(w - (c.y - from.y) / (kH / 2));
            clip[2][k] = float(w);
        }
        view.begin(vp, kExtend), clipped.begin(clip, eye, vp.nearZ);
        Draw(view, all, false), Draw(clipped, all, false);
        for (int i = 0; i < 400; ++i) {
            const OcclusionBuffer::Box box({real(-55, 55), real(0, 3), real(-55, 55)}, {real(.05f, 3), real(.05f, 2), real(.05f, 3)}, Mat4{});
            const auto a = view.test(box), b = clipped.test(box);
            hidden += a == Result::Hidden, other += a != b;
        }
    }
    std::printf("by its clip space: %d hidden, %d answers of 4800 are others\n", hidden, other);
    CHECK(hidden > 500 && other <= 2);  // (rounding, at a box's edge)
}

// Two threads ask at the same time, each for a half of the things, once the picture is closed: the answers are those of one who asks
// for all of the open one, and so are the pictures that come after it, for which the faces that hid something are noted
void Askers() {
    std::mt19937 rnd(20060404);
    auto real = [&](float a, float b) { return a + (b - a) * float(rnd() % 10001) * 1e-4f; };
    const Level level = Town(rnd);
    OcclusionBuffer one, two;
    for (const auto& p : level.pieces) one.add(p), two.add(p);
    one.finish(), two.finish();
    const std::vector<OcclusionBuffer::Box> all(level.pieces.size());
    std::vector<OcclusionBuffer::Box> boxes;
    for (int i = 0; i < 2000; ++i) boxes.emplace_back(Vec3{real(-55, 55), real(0, 3), real(-55, 55)}, Vec3{real(.05f, 3), real(.05f, 2), real(.05f, 3)}, Mat4{});
    using Answers = std::vector<uint8_t>;
    // Every second box is asked for by the ball around it as well
    const auto ask = [&](OcclusionBuffer& buffer, size_t begin, size_t end, int asker, int boxAsker, Answers& answers) {
        for (size_t i = begin; i < end; i += 4) {
            OcclusionBuffer::Ball balls[4];
            for (size_t k = 0; k < 4; ++k) {
                const auto& b = boxes[i + k];
                balls[k] = {b.centre.x, b.centre.y, b.centre.z, std::sqrt(Dot(b.axis[0], b.axis[0]) + Dot(b.axis[1], b.axis[1]) + Dot(b.axis[2], b.axis[2]))};
            }
            const unsigned gone = i / 4 % 2 ? buffer.gone(balls, asker) : 0;
            for (size_t k = 0; k < 4; ++k) answers[i + k] = uint8_t(gone >> k & 1 ? 3 : int(buffer.test(boxes[i + k], 0, boxAsker)));
        }
    };
    int hidden = 0, answers = 0, cells = 0, faces = 0;
    unsigned drawn = 0;
    Vec3 eye{real(-20, 20), 1.7f, real(-20, 20)};
    float yaw = 0;
    for (int n = 0; n < 200; ++n) {
        eye = eye + Vec3{std::cos(yaw), 0, std::sin(yaw)} * .1f, yaw += .02f;
        const auto vp = Camera(eye, yaw, -.05f);
        for (auto* buffer : {&one, &two}) buffer->begin(vp, kExtend, false), Draw(*buffer, all, false);
        two.close();
        faces += one.drawnFaces() != two.drawnFaces(), drawn += one.drawnFaces();
        for (int y = 0; y < OcclusionBuffer::kHeight; ++y)
            for (int x = 0; x < OcclusionBuffer::kWidth; ++x) cells += one.cell(x, y) != two.cell(x, y);
        Answers a(boxes.size()), b(boxes.size());
        ask(one, 0, boxes.size(), 0, OcclusionBuffer::kAtOnce, a);
        std::thread other([&] { ask(two, boxes.size() / 2, boxes.size(), 1, 1, b); });
        ask(two, 0, boxes.size() / 2, 0, 0, b);
        other.join();
        for (size_t i = 0; i < boxes.size(); ++i) answers += a[i] != b[i], hidden += a[i] > 1;
    }
    std::printf("two askers: %d hidden, %u faces drawn; %d answers, %d cells, %d pictures' faces are others\n", hidden, drawn, answers, cells, faces);
    CHECK(hidden > 10000 && !answers && !cells && !faces);
}
}  // namespace

int main() {
    Walls();
    ClipSpace();
    Askers();
    Cells();
    Skins();
    Towns(false);
    Towns(true);
    for (auto before : {Before::Steps, Before::Jump, Before::Gone}) Towns(false, before), Towns(true, before);
    Eyes();
    Strip();
    if (g_failures) {
        std::fprintf(stderr, "%d failures\n", g_failures);
        return 1;
    }
    std::puts("occlusion_tests ok");
    return 0;
}
