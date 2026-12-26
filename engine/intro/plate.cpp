// Pandemic's plate falls onto the wall; a second later its name tears away, a line of light runs down it, the mask turns into the
// soldier and the frame into the badge's ring; then the words, and at the end it all burns out. Everything lies in the plate's units (960 x 1441).
#include <algorithm>
#include <array>

#include "intro/data/film_places.h"
#include "intro/film_kinds.h"
#include "intro/film_times.h"
#include "intro/painter.h"

namespace fsw::intro {
namespace {

constexpr float kView = 2049;                     // units over the picture's height
constexpr Point kMiddle{480, 720.5f}, kFace{480, 495};
constexpr float kFar = 3000;                      // from the eye to the wall
constexpr int kSteps = 32;                        // of the change (tools/intro/textures.py)
constexpr float kPi = 3.14159265f, kEdge = 128 / 255.f;

float After(float t, float from, float fall) { return t < from ? 0 : std::exp(-(t - from) / fall); }
float Burn(float t) { return Ease(kGlare - 0.01f, kGlare + 0.05f, t); }            // the light on the badge at the end

// Where the plate is
struct Pose {
    float near, scale, yaw, pitch, shakeX, shakeY;
    explicit Pose(float t) {
        near = Ease(kBreak + 0.10f, kBreak + 0.60f, t) * (1 - Ease(kLock - 0.02f, kLock + 0.44f, t));      // closer while the face changes
        const float in = Clamp01((t - (kHit - 0.10f)) / 0.10f), hit = After(t, kHit, 0.11f);
        scale = Mix(1.9f, 1, in * in * in) * (1 - 0.030f * After(t, kHit, 0.07f) * std::cos((t - kHit) * 42));
        scale *= 1 + 0.034f * Clamp01((t - kHit) / 5.6f);
        scale *= 1 - 0.018f * After(t, kLock, 0.08f) * std::cos((t - kLock) * 45);
        scale *= 1 + 0.012f * After(t, kWordAt, 0.07f) * std::cos((t - kWordAt) * 45);
        const float shake = 0.006f * (hit + 0.45f * After(t, kWordAt, 0.08f) + 0.7f * After(t, kBreak, 0.09f));
        shakeX = std::sin(t * 71) * shake, shakeY = std::cos(t * 83) * shake;
        const float settle = Ease(kLock - 0.3f, kLock + 1.4f, t);
        yaw = (0.17f * std::sin((t - 7.7f) * 0.70f) + 0.12f * hit) * (1 - 0.55f * settle);
        pitch = (-0.045f * std::cos((t - 7.0f) * 0.5f) + 0.05f * hit) * (1 - 0.6f * settle);
    }
    // A point of the plate, `depth` units behind its face: clip space, with the distance as w
    void Place(const Painter& p, Point at, float depth, float (&out)[4]) const {
        const float cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
        const float x = at.x - kMiddle.x, y = at.y - kMiddle.y;
        const float nx = sy, ny = -cy * sp, nz = cy * cp;                  // the plate's back
        const float X = x * cy + nx * depth, Y = x * sy * sp + y * cp + ny * depth, Z = -x * sy * cp + y * sp + nz * depth;
        const float w = (Z + kFar) / kFar, k = scale / (kView * w);
        const float zoom = 1 + 0.42f * near;
        const Point q{(X * k - shakeX) * zoom, (Y * k - shakeY + 0.110f * near) * zoom}, c = p.ToClip(q);
        out[0] = c.x * w, out[1] = c.y * w, out[2] = 0, out[3] = w;
    }
    Point OnScreen(Point at) const {                                       // without the turn: for shadows and light
        const float zoom = 1 + 0.42f * near;
        return {((at.x - kMiddle.x) * scale / kView - shakeX) * zoom, ((at.y - kMiddle.y) * scale / kView - shakeY + 0.110f * near) * zoom};
    }
    float Pixels(const Painter& p) const { return scale * (1 + 0.42f * near) / (kView * p.Pixel()); }  // a unit has so many
};

// The outline goes from the plate to the square to the ring; the thin line inside it too
struct Outline {
    Point middle = kMiddle, half{480, 720.5f};
    float corner = 0, thinX, thinY, thinCorner;
    explicit Outline(float t) {
        const float x = Clamp01((t - (kTear + 0.16f)) / (kLock - (kTear + 0.16f))), m = x * x * x * (x * (6 * x - 15) + 10), round = m * m * (3 - 2 * m);
        if (t >= kTear) middle = kFace, half = {480, Mix(495, 480, m)};
        corner = 480 * round;
        thinX = Mix(451.5f, 448, m), thinY = Mix(466.5f, 448, m), thinCorner = 448 * round;
    }
};

struct Break {                                     // the signal tears the plate for a moment
    float strong;
    int tick;
    float At(float y) const {                      // so far this line of the plate is pulled aside, in units
        if (strong < 0.004f) return 0;
        const int band = int(y / 95 + 3 * Chance(tick, 3) + 10);
        const float jump = Chance(band, tick) > 0.62f ? Chance(band + 5, tick + 1) - 0.5f : 0;
        return strong * (jump * 260 + 9 * (Chance(int(y / 7.6f + 100), tick + 2) - 0.5f));
    }
};

using Vertex = Painter::Vertex;
using Numbers = Painter::Numbers;
void Set(Numbers& n, int row, float x, float y, float z, float w) { n.v[row][0] = x, n.v[row][1] = y, n.v[row][2] = z, n.v[row][3] = w; }

// A piece of the plate's plane, in lines when it is torn
template <class F>
void Plane(Painter& p, const Pose& pose, const Break& tear, float x0, float y0, float x1, float y1, float depth, F fill) {
    const int rows = tear.strong < 0.004f ? 1 : int((y1 - y0) / 7.6f) + 1;
    for (int row = 0; row < rows; row++) {
        const float a = Mix(y0, y1, float(row) / float(rows)), b = Mix(y0, y1, float(row + 1) / float(rows)), d = tear.At(0.5f * (a + b));
        const Point at[4] = {{x0, a}, {x1, a}, {x1, b}, {x0, b}};
        Vertex v[4]{};
        for (int i = 0; i < 4; i++) {
            pose.Place(p, {at[i].x - d, at[i].y}, depth, v[i].place);
            fill(v[i], at[i]);
        }
        p.Quad(v);
    }
}

template <class F>
void Piece(Painter& p, const Pose& pose, float x0, float y0, float x1, float y1, float aside, float depth, F fill) {
    const Point at[4] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
    Vertex v[4]{};
    for (int i = 0; i < 4; i++) pose.Place(p, {at[i].x - aside, at[i].y}, depth, v[i].place), fill(v[i], at[i]);
    p.Quad(v);
}

// Half the width of a box with round corners, at a line `dy` from its middle; none: -1
float HalfWidth(float dy, Point half, float corner) {
    dy = std::fabs(dy);
    if (dy > half.y) return -1;
    const float in = std::max(dy - (half.y - corner), 0.f);
    return half.x - corner + std::sqrt(std::max(corner * corner - in * in, 0.f));
}

// The plate from line to line: from, to, how far aside, and half the widths of what its face covers for certain, of all of it, and of
// the picture within the thin line
template <class F>
void Rows(const Break& tear, const Outline& o, bool whole, float bottom, F row) {
    constexpr float kLine = 7.6f, kTop = -4, kCovered = 20, kWithin = 6;
    const bool torn = tear.strong >= 0.004f;
    const Point thin{o.thinX - kWithin, o.thinY - kWithin};
    const auto widths = [&](float y, float& covered, float& all, float& within) {
        const float dy = y - o.middle.y;
        covered = HalfWidth(dy, {o.half.x - kCovered, o.half.y - kCovered}, std::max(o.corner - kCovered, 0.f));
        all = HalfWidth(dy, {o.half.x + 4, o.half.y + 4}, o.corner + 4);
        within = whole && y > 975 ? (y >= 993 && y <= 1410 ? 450.f : -1.f) : HalfWidth(y - kFace.y, thin, std::max(o.thinCorner - kWithin, 0.f));
    };
    float at[260];
    int count = 0;
    const float end = bottom + 4;
    const auto add = [&](float y) { if (y > kTop && y < end) at[count++] = y; };
    at[count++] = kTop, at[count++] = end;
    if (torn)
        for (float y = kTop + kLine; y < end; y += kLine) add(y);
    if (whole) add(975), add(993), add(1410);
    if (!torn) {
        for (const float half : {o.half.y - kCovered}) add(o.middle.y - half), add(o.middle.y + half);
        add(kFace.y - thin.y), add(kFace.y + thin.y);
        if (o.corner > 0)
            for (int i = 1; i < 24; i++) add(kFace.y - thin.y * std::cos(kPi * float(i) / 24));
    }
    std::sort(at, at + count);
    for (int i = 0; i + 1 < count; i++) {
        const float a = at[i], b = at[i + 1];
        if (b - a < 0.01f) continue;
        float c0, a0, w0, c1, a1, w1, cm, am, wm;
        widths(a + 0.002f, c0, a0, w0), widths(b - 0.002f, c1, a1, w1);
        widths(std::clamp(o.middle.y, a, b), cm, am, wm);
        const float all = std::max({a0, a1, am});
        if (all <= 0) continue;
        row(a, b, torn ? tear.At(kTop + (std::floor((0.5f * (a + b) - kTop) / kLine) + 0.5f) * kLine) : 0.f, std::min(c0, c1), all, std::min({w0, w1, all}));
    }
}

void Face(Painter& p, float t, const Pose& pose, const Break& tear, float share) {
    const Outline o(t);
    const float px = pose.Pixels(p) / 1.1f;
    const bool whole = t < kTear;
    const float bottom = whole ? 1441.f : 990.f, m = 4;
    const float settle = Ease(kLock - 0.3f, kLock + 1.4f, t), in = Clamp01((t - (kHit - 0.10f)) / 0.10f);
    Point lamp{480 + 330 * std::sin(t * 0.55f - 4.3f), 380 + 170 * std::cos(t * 0.43f - 3.2f)};
    lamp.x = Mix(lamp.x, 420, settle), lamp.y = Mix(lamp.y, 330, settle);
    // while the badge only hangs there its light breathes a little, and hangs loose
    const float idle = Ease(kWordAt + 0.4f, kWordAt + 1.0f, t);
    lamp.x += idle * 90 * std::sin(t * 2.9f), lamp.y += idle * 60 * std::sin(t * 3.7f);
    const float ground = 0.30f + idle * 0.035f * std::sin(t * 5.1f), hot = 0.95f * After(t, kHit, 0.34f) + 0.10f * After(t, kTick, 0.12f) + 2.6f * Burn(t);
    const bool small = p.Set().small;
    // the side
    Numbers n;
    Set(n, 0, o.middle.x, o.middle.y, o.half.x, o.half.y);
    Set(n, 1, o.corner, px, 0, 0);
    p.Use(FILM_SIDE, Painter::Mode::Over, {}, n);
    const int sides = t < kHit ? 0 : p.Set().sides;
    for (int k = sides; k >= 1; k--) {
        const float depth = 34.f * float(k) / float(sides);
        if (small) {                                                           // what the face covers is left out
            Rows(tear, o, whole, bottom, [&](float a, float b, float d, float inner, float outer, float) {
                const auto fill = [&](Vertex& v, Point at) {
                    v.uv[0] = at.x, v.uv[1] = at.y, v.k[0] = 0.2f * hot, v.k[1] = share, v.k[2] = 1 - 0.5f * depth / 34;
                };
                if (inner <= 0) return Piece(p, pose, 480 - outer, a, 480 + outer, b, d, depth, fill);
                Piece(p, pose, 480 - outer, a, 480 - inner, b, d, depth, fill), Piece(p, pose, 480 + inner, a, 480 + outer, b, d, depth, fill);
            });
            continue;
        }
        Plane(p, pose, tear, -m, -m, 960 + m, bottom + m, depth, [&](Vertex& v, Point at) {
            v.uv[0] = at.x, v.uv[1] = at.y, v.k[0] = 0.2f * hot, v.k[1] = share, v.k[2] = 1 - 0.5f * depth / 34;
        });
    }
    // the face
    n = {};
    Set(n, 0, o.middle.x, o.middle.y, o.half.x, o.half.y);
    Set(n, 1, o.corner, px, share, whole);
    Set(n, 2, o.thinX, o.thinY, o.thinCorner, ground);
    Set(n, 3, lamp.x, lamp.y, 0.10f + 0.90f * in * in, hot);
    gpu::Handle first = p.Picture(0), second = 0;
    if (t < kChangeFrom) {
        Set(n, 4, -1, 0, 0, 0), Set(n, 5, 2 * kEdge, 0, 0, 0);             // (nothing is white: 1 - what is black)
    } else if (t >= kChangeTo) {
        Set(n, 4, 0, 1, 0, 0);
    }
    Set(n, 6, 1 / 1024.f, 1 / 1024.f, 32 / 1024.f, 17 / 1024.f);
    if (t >= kChangeFrom && t < kChangeTo) {
        const float at = (t - kChangeFrom) / (kChangeTo - kChangeFrom) * (kSteps - 1);
        const int a = std::min(int(at), kSteps - 2), b = a + 1;
        n.v[4][a % 4] = 1 - (at - float(a)), n.v[5][b % 4] = at - float(a);
        for (const auto& [row, step] : {std::pair{6, a / 4}, std::pair{7, b / 4}})
            Set(n, row, 1 / 960.f, 1 / 960.f / 8, 0, (float(step) - 15 / 960.f) / 8);
        first = second = p.Picture(4);
    }
    const float x1 = Clamp01((t - kGlint) / 0.75f), x2 = Clamp01((t - kSweep) / 0.80f), sweep = x2 > 0 ? x2 : x1;
    const float scan = t > kTear - 0.02f && t < kTear + 0.72f ? 1.f : 0.f;
    Set(n, 8, 2300 * sweep - 980, sweep > 0 && sweep < 1 ? 1.f : 0.f, 40 + 920 * (t - kChangeFrom - 0.02f) / 0.60f, scan);
    const float turns = t < kLock ? (t - kHit) * 0.85f : (t - kLock) * 0.95f;
    const float run = t < kHit ? 0 : t < kLock ? (t < kHit + 0.5f ? 1.f : std::exp(-(t - kHit - 0.5f) / 0.35f)) : 1.2f * (1 - Ease(kLock + 1.1f, kLock + 1.45f, t));
    Set(n, 9, std::sin(turns * 2 * kPi), -std::cos(turns * 2 * kPi), 2.6f * run, 0);
    const auto plane = [&](int kind, float from, float to) {
        const Place& w = kPandemic;
        p.Use(kind, Painter::Mode::Over, {first, second, p.Picture(3), p.Dust()}, n);
        Plane(p, pose, tear, -m, from, 960 + m, to, 0, [&](Vertex& v, Point at) {
            v.uv[0] = at.x, v.uv[1] = at.y;
            v.uv[2] = (at.x - w.x) / (w.step * 1024), v.uv[3] = (at.y - w.y) / (w.step * 512);
        });
    };
    if (!small) return plane(FILM_PLATE, -m, bottom + m);
    const float lx = lamp.x - 780, ly = lamp.y - 1395, away = std::sqrt(lx * lx + ly * ly);
    n.v[1][3] = n.v[9][2], n.v[9][2] = lx / away, n.v[9][3] = ly / away;
    // Its edge and the thin line in it take the long program, the picture within them a short one
    const std::array<gpu::Handle, 4> pictures{first, second, p.Picture(3), p.Dust()}, name{p.Picture(3), 0, 0, p.Dust()};
    const int within = n.v[8][1] > 0 ? FILM_INSIDE_SWEEP : n.v[8][3] > 0 ? FILM_INSIDE_LINE : FILM_INSIDE;
    const auto over = share < 1 ? Painter::Mode::Over : Painter::Mode::Opaque;
    Numbers letters = n;
    Set(letters, 4, 1, 0, 0, 0), Set(letters, 5, 0, 0, 0, 0);
    for (const bool panel : {false, true}) {
        if (panel && !whole) break;
        p.Use(panel ? FILM_PANEL : FILM_FACE, Painter::Mode::Over, pictures, n);
        const auto edge = [&](Vertex& v, Point at) {
            const Place& w = kPandemic;
            v.uv[0] = at.x, v.uv[1] = at.y, v.uv[2] = (at.x - w.x) / (w.step * 1024), v.uv[3] = (at.y - w.y) / (w.step * 512);
        };
        Rows(tear, o, whole, bottom, [&](float a, float b, float d, float, float outer, float inner) {
            if ((a + b > 2 * 975) != panel && whole) return;
            if (inner <= 0) return Piece(p, pose, 480 - outer, a, 480 + outer, b, d, 0, edge);
            Piece(p, pose, 480 - outer, a, 480 - inner, b, d, 0, edge), Piece(p, pose, 480 + inner, a, 480 + outer, b, d, 0, edge);
        });
        p.Use(within, over, panel ? name : pictures, panel ? letters : n);
        const auto picture = [&](Vertex& v, Point at) {
            const Place& w = kPandemic;
            v.uv[0] = at.x, v.uv[1] = at.y;
            v.k[0] = panel ? (at.x - w.x) / (w.step * 1024) : at.x * n.v[6][0] + n.v[6][2], v.k[1] = panel ? (at.y - w.y) / (w.step * 512) : at.y * n.v[6][1] + n.v[6][3];
            v.k[2] = at.x * n.v[7][0] + n.v[7][2], v.k[3] = at.y * n.v[7][1] + n.v[7][3];
        };
        Rows(tear, o, whole, bottom, [&](float a, float b, float d, float, float, float inner) {
            if (((a + b > 2 * 975) != panel && whole) || inner <= 0) return;
            const float lap = share < 1 ? 0.f : 0.6f;                          // no gap where three corners meet
            Piece(p, pose, 480 - inner - lap, a - (tear.strong < 0.004f ? lap : 0), 480 + inner + lap, b, d, 0, picture);
        });
    }
}

// A slice of something that comes or goes as lines of light: pulled 0 .. 1
struct Slice { float shift, wide, thin; };
Slice Pulled(float pull, float chance, bool right, float reach, float more, float wide, float thin) {
    return {(right ? 1.f : -1.f) * pull * (reach + more * chance), 1 + wide * pull, 1 - thin * pull};
}

void NameLeaves(Painter& p, float t, const Pose& pose) {
    if (t < kTear || t >= kTear + 0.60f) return;
    const float u = (t - kTear) / 0.50f, px = pose.Pixels(p) / 1.1f;
    const Place& w = kPandemic;
    constexpr float kSlice = 15.2f;
    for (int i = 0; i < 30; i++) {
        const float r = Chance(i, 11), go = Clamp01((u - 0.30f * r) / 0.70f), pull = go * go;
        const float show = 1 - Ease(0.30f, 0.85f, go);
        if (show <= 0) continue;
        const Slice s = Pulled(pull, r, Chance(i, 47) > 0.5f, 500, 1100, 9, 0.88f);
        const float top = 985 + kSlice * float(i), mid = top + kSlice / 2;
        const float y0 = mid - kSlice / 2 * s.thin, y1 = mid + kSlice / 2 * s.thin;
        const auto quad = [&](float x0, float x1, Painter::Mode mode, Colour colour, bool letters) {
            Numbers n;
            if (letters) {
                n.v[0][0] = 1;
                p.Use(FILM_WORD, mode, {0, 0, p.Picture(3), 0}, n);
            } else {
                p.Use(FILM_SNOW, mode, {0, p.Dust(), 0, 0}, n);
            }
            Vertex v[4]{};
            const Point at[4] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
            for (int c = 0; c < 4; c++) {
                pose.Place(p, {(at[c].x - 480) * s.wide + 480 + s.shift, at[c].y}, 0, v[c].place);
                v[c].first = v[c].second = colour.Stored();
                if (letters) {
                    v[c].uv[0] = (at[c].x - w.x) / (w.step * 1024), v[c].uv[1] = ((c >= 2 ? top + kSlice : top) - w.y) / (w.step * 512), v[c].uv[2] = 1e6f;
                    v[c].k[0] = px, v[c].k[1] = 0.55f + 0.7f * pull, v[c].k[3] = show;
                    v[c].first = Colour{0, 0, 0, 1}.Stored(), v[c].second = Colour{0, 0, 0, 0}.Stored();
                } else {
                    v[c].k[0] = 1;
                }
            }
            p.Quad(v);
        };
        const float dark = Clamp01(1 - pull * 5);
        if (dark > 0) quad(0, 960, Painter::Mode::Over, Colour{0.0016f, 0.0016f, 0.0017f, dark * show}, false);
        quad(4, 956, Painter::Mode::Over, {}, true);
        const Colour gold{0.55f, 0.25f, 0.004f, show};
        quad(0, 26, Painter::Mode::Over, gold, false), quad(934, 960, Painter::Mode::Over, gold, false);
    }
}

void Words(Painter& p, float t, const Pose& pose) {
    if (t < kLock) return;
    const float px = pose.Pixels(p) / 1.1f;
    const bool burst = t >= kGlare;
    constexpr float kSlice = 11;
    struct Word { const Place& place; int channel; float top, bottom, x0, x1, at; bool gold; };
    const Word words[] = {{kPowered, 3, 1030, 1129, 90, 870, kPoweredAt, false}, {kWarrior, 1, 1162, 1371, -430, 820, kWordAt, true},
                          {kSpy, 2, 1162, 1371, 790, 1330, kWordAt, false}};
    for (int pass = 0; pass < 2; pass++)
        for (const Word& w : words) {
            const float from = w.at - 0.24f;
            if (t < from) continue;
            const float flash = 0.7f * After(t, w.at, 0.16f) + 1.6f * Burn(t), x = Clamp01((t - kSweep) / 0.80f), sweep = x > 0 && x < 1 ? 3000 * x - 900 : 1e6f;
            const bool still = !burst && t >= w.at;
            const int slices = still ? 1 : int((w.bottom - w.top) / kSlice);
            const float high = (w.bottom - w.top) / float(slices);
            for (int i = 0; i < slices; i++) {
                const int key = i + int(w.top);
                const float r = still ? 0 : Chance(key, 5), go = t >= w.at ? 0 : 1 - Clamp01((t - from - 0.05f * r) / (w.at - from - 0.05f * r)), pull = go * go;
                const Slice s = Pulled(pull, r, Chance(key, 91) > 0.5f, 400, 900, 7, 0.85f);
                const float show = 1 - Ease(0.35f, 1, go);
                const int band = key / 40;
                const float jump = burst && Chance(band, p.Tick()) > 0.62f ? 120 * (Chance(band, p.Tick() + 9) - 0.5f) : 0;
                const float top = w.top + high * float(i), mid = top + high / 2;
                const float y0 = mid - high / 2 * s.thin, y1 = mid + high / 2 * s.thin;
                Numbers n;
                n.v[0][w.channel] = 1;
                if (!pass) {                                               // the shadow under all of them first
                    if (pull > 0.2f) continue;
                    p.Use(FILM_INK, Painter::Mode::Over, {p.Picture(3), p.Dust(), 0, 0}, n);
                } else {
                    n.v[1][0] = sweep;
                    p.Use(FILM_WORD, Painter::Mode::Over, {0, 0, p.Picture(3), 0}, n);
                }
                Vertex v[4]{};
                const float drop = pass ? 0 : 1.f;
                const Point at[4] = {{w.x0, y0}, {w.x1, y0}, {w.x1, y1}, {w.x0, y1}};
                for (int c = 0; c < 4; c++) {
                    const float ty = c >= 2 ? top + high : top;
                    pose.Place(p, {(at[c].x - 480) * s.wide + 480 + s.shift + jump + 14 * drop, at[c].y + 18 * drop}, 0, v[c].place);
                    v[c].uv[0] = (at[c].x - w.place.x) / (w.place.step * 1024), v[c].uv[1] = (ty - w.place.y) / (w.place.step * 512);
                    if (pass) {
                        v[c].uv[2] = at[c].x * 0.86f + ty * 0.5f;
                        const float side = (at[c].x - 480) / 900;
                        v[c].k[0] = px / s.wide, v[c].k[1] = 0.99f - 0.20f * side * side - (w.gold ? 0.16f : 0.10f) * (ty - w.top) / (w.bottom - w.top);
                        v[c].k[2] = flash, v[c].k[3] = show;
                        v[c].first = (w.gold ? Colour{0, 0, 0, 1} : Colour{0.86f, 0.88f, 0.90f, 0}).Stored();
                        v[c].second = (w.gold ? Colour{1, 0.8f, 0.35f, 1} : Colour{1, 1, 1, 1}).Faded(pull < 0.02f ? 0.92f : 0).Stored();
                    } else {
                        v[c].k[0] = 1.0f, v[c].k[1] = -1;
                        v[c].first = Colour{0, 0, 0, 0.62f * (1 - pull * 5)}.Stored(), v[c].second = 0;
                    }
                }
                p.Quad(v);
            }
        }
}

void Wall(Painter& p, float t, const Pose& pose) {
    const Outline o(t);
    const float in = Clamp01((t - (kHit - 0.10f)) / 0.10f), who = Ease(kTear + 0.3f, kLock + 0.1f, t);
    const float idle = Ease(kWordAt + 0.4f, kWordAt + 1.0f, t);
    const float zoom = 1 + 0.10f * pose.near;
    Numbers n;
    Set(n, 0, 1 - who, who, 0, 0);
    const Point spot{0.10f + 0.34f * std::sin((t - kHit) * 0.62f) * (1 - who), -0.12f + 0.10f * std::sin((t - kHit) * 0.9f)};
    Set(n, 1, spot.x, spot.y, 2.2f, 1 + 0.35f * idle * (0.6f + 0.4f * std::sin(t * 4.6f)) + 0.8f * After(t, kTick, 0.2f));
    Set(n, 2, t * 0.028f, Chance(p.Tick(), 71), t * 0.17f + 0.35f * Ease(kWordAt + 0.6f, kWordAt + 1.6f, t), Chance(p.Tick(), 72));
    const Point m = pose.OnScreen(o.middle), h{o.half.x * pose.scale / kView * (1 + 0.42f * pose.near), o.half.y * pose.scale / kView * (1 + 0.42f * pose.near)};
    Set(n, 3, 0.72f * in, 33, o.corner * pose.scale / kView, Ease(5.9f, 6.2f, t));
    Set(n, 4, m.x + 0.016f, m.y + 0.024f, h.x, h.y);
    const bool small = p.Set().small;
    p.Use(small ? FILM_BACK : FILM_WALL, Painter::Mode::Opaque, {p.Picture(0), p.Dust(), 0, 0}, n);
    Vertex v[4]{};
    for (int i = 0; i < 4; i++) {
        const Point q{i == 1 || i == 2 ? p.Wide() : -p.Wide(), i >= 2 ? 0.5f : -0.5f}, c = p.ToClip(q);
        v[i].place[0] = c.x, v[i].place[1] = c.y, v[i].place[3] = 1;
        v[i].uv[0] = q.x / zoom, v[i].uv[1] = q.y / zoom;
        const float slide = who < 0.5f ? 0.34f - 0.05f * (t - 6.2f) : -0.42f + 0.010f * t, size = who < 0.5f ? 800 : 760;
        v[i].uv[2] = (kFace.x + (q.x / zoom + slide) * size + 32) / 1024, v[i].uv[3] = (kFace.y + (q.y / zoom + 0.05f) * size + 17) / 1024;
    }
    if (small) {
        const gpu::Handle soft = p.Soft(v);
        p.Use(FILM_BEHIND, Painter::Mode::Opaque, {soft, p.Dust(), 0, 0}, n);
        for (int i = 0; i < 4; i++) v[i].uv[2] = i == 1 || i == 2 ? 1.f : 0.f, v[i].uv[3] = i >= 2 ? 1.f : 0.f;
    }
    p.Quad(v);
    // the hit's light comes from behind the plate
    const float halo = After(t, kHit, 0.30f), lock = 0.55f * After(t, kLock, 0.20f);
    if (halo > 0.01f && !(p.Set().small && t >= kBreak)) {                      // its last hundredth goes with the cut there
        p.Light({0, 0}, {0.62f, 0.72f}, Colour{1.0f, 0.50f, 0.10f}.Times(0.34f * halo), 1, 0);
        p.Light({0, 0}, {1.3f, 1.1f}, Colour{0.10f, 0.30f, 0.42f}.Times(0.20f * halo), 1, 0);
    }
    if (lock > 0.01f) p.Light({0, -0.11f}, {0.6f, 0.6f}, Colour{1.0f, 0.62f, 0.18f}.Times(0.18f * lock), 1, 0);
}

}  // namespace

void DrawPlate(Painter& p, Screen& screen) {
    const float t = p.Time();
    const Pose pose(t);
    if (t >= kHeads) return DrawHeads(p, screen);
    if (t < kGlare || !p.Set().small) Wall(p, t, pose);     // (then the daylight covers it)
    if (t >= kNoise) DrawBehind(p, screen);
    const bool burst = t >= kGlare;
    const Break tear{p.Tame(0.6f) * 0.8f * After(t, kBreak, 0.09f) + 0.6f * After(t, kTear, 0.07f) + (burst ? 0.55f : 0) + 0.35f * After(t, kTick, 0.05f) +
                         1.1f * After(t, kHit + 0.08f, 0.10f), t < kBreak || t > kLock ? p.Tick() : t < kTear ? 7 : 8};
    // a torn strip of the signal comes along with every break
    if (tear.strong > 0.05f)
        for (int i = 0; i < 3; i++) {
            const float y = Chance(p.Tick(), 20 + i) - 0.5f, h = 0.02f + 0.07f * Chance(p.Tick(), 30 + i);
            p.Snow(y, y + h, kNone, Colour{0.06f, 0.20f, 0.36f, Clamp01(tear.strong)}, Noise::Fine, 0.3f, 2);
        }
    if (t < kHit) {
        // it comes in fast: a shutter of a hundredth of a second
        // It grows smaller: the last and smallest first, so each spot gets as much of the plate as pictures that cover it.
        const int count = p.Set().shutter;
        for (int i = 0; i < count; i++) {
            const float at = t - 0.012f * float(i) / float(count);
            if (at > kHit - 0.10f) Face(p, at, Pose(at), {0, 0}, 1 / float(i + 1));
        }
    } else {
        Face(p, t, pose, tear, 1);
    }
    DrawEcho(p, screen);
    NameLeaves(p, t, pose);
    Words(p, t, pose);
    screen.corners = 0.45f, screen.split = 0.0015f * Clamp01(tear.strong) + 0.0028f * After(t, kHit, 0.10f), screen.grain = 0.012f;
    if (t >= kBreak && t < kTear + 0.22f) {
        const float strong = p.Tame(0.7f) * Clamp01(After(t, kBreak, 0.09f) + 0.6f * After(t, kTear, 0.06f));
        screen.tear = {.zigzag = 0.042f * strong, .cell = 0.23f, .bands = (t < kTear ? 0.035f : 0) * strong, .count = 8, .fine = 0.006f * strong, .seed = t < kTear ? 1 : 4};
        screen.dotted = 0.35f * strong, screen.lined = 0.45f * strong, screen.split += 0.007f * strong;
        if (t < kTear && strong > 0.45f) screen.swap = 0.10f * strong, screen.swapSeed = 2;
    }
    if (burst) {                                                               // what the tube cannot hold runs over
        const float burn = Burn(t);
        for (const float r : {0.30f, 0.52f}) p.Light({0, -0.10f}, {r * 1.1f, r}, Colour{1.0f, 0.66f, 0.12f}.Times(0.34f * burn), 1, 0.4f);
        p.Light({0, 0.31f}, {0.85f, 0.16f}, Colour{1.0f, 0.74f, 0.30f}.Times(0.30f * burn), 1, 0.4f);
        screen.dotted = 0.5f, screen.lined = 0.5f, screen.split += 0.006f, screen.most = 0.60f;
        screen.tear = {.zigzag = 0.012f, .cell = 0.12f, .comb = 0.004f, .seed = p.Tick()};
    } else if (t >= kNoise) {
        screen.lined = 0.35f, screen.dotted = 0.2f;
    }
}

}  // namespace fsw::intro
