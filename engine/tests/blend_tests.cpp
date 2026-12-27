// The pictures between two steps (render/gpu_blend.h): what is found again from frame to frame, and what is made of it.
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <thread>
#include <utility>

#include "platform/frame_pacer.h"
#include "render/gpu_blend.h"

using namespace fsw;
using namespace fsw::gpu;

static int failures = 0;
#define CHECK(x) \
    do { \
        if (!(x)) std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x), ++failures; \
    } while (0)

static bool Near(float a, float b, float e = 1e-4f) { return std::fabs(a - b) <= e; }

// Three rows of (front, up, right, place): turned by `angle` about the vertical, `size` times as big
static std::array<float, 12> Matrix(float angle, float x, float y, float z, float size = 1) {
    const float c = std::cos(angle) * size, s = std::sin(angle) * size;
    return {c, 0, s, x, 0, size, 0, y, -s, 0, c, z};
}

template <typename Data>
static void Add(Frame& f, uint64_t key, Moving::Kind kind, const Data& data, float limit = 1e9f) {
    Moving m;
    m.key = key, m.kind = kind, m.limit = limit;
    m.at = uint32_t(f.uniforms.size()), m.bytes = sizeof data;
    f.uniforms.resize(m.at + sizeof data);
    std::memcpy(f.uniforms.data() + m.at, &data, sizeof data);
    f.moving.push_back(m);
}

static std::vector<float> Apply(const Frame& a, const Frame& b, float t, size_t* count = nullptr) {
    Blend blend;
    blend.Prepare(&a, b, {});
    if (count) *count = blend.Count();
    Bytes uniforms = b.uniforms, vertices;
    blend.Apply(t, uniforms.data(), vertices.data());
    std::vector<float> out(uniforms.size() / 4);
    std::memcpy(out.data(), uniforms.data(), uniforms.size());
    return out;
}

static void Matrices() {
    // A quarter turn: half of it is half the angle at full length, not the shorter way through the middle
    const auto a = Matrix(0, 0, 0, 0), b = Matrix(1.5707963f, 2, 4, 6), half = Matrix(0.78539816f, 1, 2, 3);
    std::array<float, 12> out;
    Blend::Rigid(a.data(), b.data(), 0.5f, out.data());
    for (size_t i = 0; i < 12; ++i) CHECK(Near(out[i], half[i]));
    // Growing while it turns
    const auto big = Matrix(1.0f, 0, 0, 0, 3), between = Matrix(0.25f, 0, 0, 0, 1.5f);
    Blend::Rigid(a.data(), big.data(), 0.25f, out.data());
    for (size_t i = 0; i < 12; ++i) CHECK(Near(out[i], between[i]));
    // Equal steps give equal turns
    float last = 0;
    for (int k = 1; k <= 8; ++k) {
        Blend::Rigid(a.data(), b.data(), float(k) / 8, out.data());
        const float angle = std::atan2(out[2], out[0]);
        CHECK(Near(angle - last, 1.5707963f / 8, 1e-4f));
        last = angle;
    }
    // A flat one (no third axis) goes the straight way
    std::array<float, 12> flat = a, flat2 = b;
    for (int r = 0; r < 3; ++r) flat[size_t(r) * 4 + 2] = flat2[size_t(r) * 4 + 2] = 0;
    Blend::Rigid(flat.data(), flat2.data(), 0.5f, out.data());
    CHECK(Near(out[0], 0.5f) && Near(out[3], 1));
}

// projection * view of an eye that is turned about the vertical
static std::array<float, 20> Camera(float angle, float x, float y, float z, float zoom) {
    const float c = std::cos(angle), s = std::sin(angle);
    const float ahead[3] = {c, 0, s}, up[3] = {0, 1, 0}, right[3] = {-s, 0, c}, eye[3] = {x, y, z};
    const auto dot = [&](const float* v) { return v[0] * eye[0] + v[1] * eye[1] + v[2] * eye[2]; };
    std::array<float, 20> m{};
    for (size_t i = 0; i < 3; ++i)
        m[i] = right[i] * zoom, m[4 + i] = up[i] * zoom * 1.5f, m[8 + i] = ahead[i] * 1.001f, m[12 + i] = ahead[i];
    m[3] = -dot(right) * zoom, m[7] = -dot(up) * zoom * 1.5f, m[11] = -dot(ahead) * 1.001f - 0.1f, m[15] = -dot(ahead);
    m[16] = x, m[17] = y, m[18] = z;
    return m;
}

static void Views() {
    std::array<float, 20> out;
    const auto a = Camera(0.2f, 100, 5, -300, 1), b = Camera(0.6f, 104, 6, -298, 2), half = Camera(0.4f, 102, 5.5f, -299, 1.5f);
    Blend::View(a.data(), b.data(), 0.5f, out.data());
    for (size_t i = 0; i < 20; ++i) CHECK(Near(out[i], half[i], 2e-3f));
    // The screen's own view has the game's eye beside it, and stays the same to the last bit
    std::array<float, 20> screen{0.75f, 0, 0.000830078f, -239.734f, 0, -1.33333f, -0.00147569f, 319.528f, 0, 0, 321, 0, 0, 0, 1, 320};
    std::array<float, 20> screen2 = screen;
    screen[16] = -0.745671f, screen2[16] = -0.766876f;
    Blend::View(screen.data(), screen2.data(), 0.37f, out.data());
    CHECK(!std::memcmp(out.data(), screen.data(), 16 * sizeof(float)));
}

static void Partners() {
    size_t count = 0;
    const std::array<float, 4> zero{0, 0, 0, 0}, one{1, 1, 1, 1};
    {   // By key, wherever it stands; what is new has none
        Frame a, b;
        Add(a, 7, Moving::Values, zero), Add(a, 8, Moving::Rigid, Matrix(0, 0, 0, 0));
        Add(b, 9, Moving::Values, one), Add(b, 8, Moving::Rigid, Matrix(0, 1, 0, 0)), Add(b, 7, Moving::Values, one);
        const auto out = Apply(a, b, 0.25f, &count);
        CHECK(count == 2 && out[0] == 1 && Near(out[4 + 3], 0.25f) && Near(out[16], 0.25f));
        const auto end = Apply(a, b, 1);
        CHECK(!std::memcmp(end.data(), b.uniforms.data(), b.uniforms.size()));
        b.cut = true;
        Apply(a, b, 0.25f, &count);
        CHECK(count == 0);
    }
    {   // Put somewhere else
        Frame a, b;
        Add(a, 1, Moving::Rigid, Matrix(0, 0, 0, 0), 4), Add(a, 2, Moving::Rigid, Matrix(0, 0, 0, 0), 4);
        Add(b, 1, Moving::Rigid, Matrix(0, 3, 0, 0), 4), Add(b, 2, Moving::Rigid, Matrix(0, 5, 0, 0), 4);
        const auto out = Apply(a, b, 0.5f, &count);
        CHECK(count == 1 && Near(out[3], 1.5f) && out[12 + 3] == 5);
    }
    {   // Out of a standstill into a leap: put there. In the middle of a motion the same way is one.
        Frame a, b, c, d;
        float x = 0;
        for (Frame* f : {&a, &b, &c, &d}) Add(*f, 1, Moving::Rigid, Matrix(0, x, 0, 0), 4), f->moving[0].leap = 1, x += x ? x : 0.9f;
        Blend blend;  // 0, 0.9, 1.8, 3.6
        blend.Prepare(&a, b, {});
        CHECK(blend.Count() == 1);
        blend.Prepare(&b, c, {});
        CHECK(blend.Count() == 1);
        blend.Prepare(&c, d, {});
        CHECK(blend.Count() == 1);
        blend.Prepare(&a, a, {});
        CHECK(blend.Count() == 0);
        blend.Prepare(&a, c, {});
        CHECK(blend.Count() == 0);
    }
    {   // Three that look the same: one stands still, two move and keep their order
        Frame a, b;
        Add(a, 1, Moving::Rigid, Matrix(0, 10, 0, 0)), Add(a, 1, Moving::Rigid, Matrix(0, 20, 0, 0)), Add(a, 1, Moving::Rigid, Matrix(0, 30, 0, 0));
        Add(b, 1, Moving::Rigid, Matrix(0, 20, 0, 0)), Add(b, 1, Moving::Rigid, Matrix(0, 11, 0, 0)), Add(b, 1, Moving::Rigid, Matrix(0, 31, 0, 0));
        const auto out = Apply(a, b, 0.5f, &count);
        CHECK(count == 2 && out[3] == 20 && Near(out[12 + 3], 10.5f) && Near(out[24 + 3], 30.5f));
        // One has gone, and nobody knows which
        a.moving.pop_back();
        Apply(a, b, 0.5f, &count);
        CHECK(count == 0);
    }
    {   // Drawn twice with the same data in two places: both move
        Frame a, b;
        Add(a, 1, Moving::Rigid, Matrix(0, 0, 0, 0));
        Add(b, 1, Moving::Rigid, Matrix(0, 1, 0, 0)), Add(b, 1, Moving::Rigid, Matrix(0, 1, 0, 0));
        const auto out = Apply(a, b, 0.5f, &count);
        CHECK(count == 2 && Near(out[3], 0.5f) && Near(out[12 + 3], 0.5f));
    }
    {   // Values: a scroll goes round at 1; two that changed at once can't be told apart
        Frame a, b;
        const std::array<float, 8> x{0.98f, 0, 0, 0, 0.98f, 0.5f}, y{0.02f, 0, 0, 0, 0.02f, 0.6f};
        Add(a, 1, Moving::Values, x), Add(b, 1, Moving::Values, y);
        b.moving[0].group = 1, b.moving[0].inputs = 1;
        const auto out = Apply(a, b, 0.5f);
        CHECK(Near(out[0], 0.5f) && Near(out[4], 0.0f) && Near(out[5], 0.55f));
        Add(a, 1, Moving::Values, zero), Add(b, 1, Moving::Values, one);
        Apply(a, b, 0.5f, &count);
        CHECK(count == 0);
    }
}

struct Vertex { float x, y, z; uint8_t colour[4]; float u, v; };

static void AddVertices(Frame& f, std::vector<Vertex> v, std::vector<uint64_t> ids, uint8_t group, float limit) {
    Moving m;
    m.key = 5, m.kind = Moving::Vertices, m.inputs = 0x7, m.group = group, m.layout = 1, m.stride = sizeof(Vertex);
    m.limit = limit, m.at = uint32_t(f.vertices.size()), m.bytes = uint32_t(v.size() * sizeof(Vertex));
    f.vertices.resize(m.at + m.bytes);
    std::memcpy(f.vertices.data() + m.at, v.data(), m.bytes);
    if (!ids.empty()) m.ids = uint32_t(f.ids.size()), f.ids.insert(f.ids.end(), ids.begin(), ids.end());
    f.moving.push_back(m);
}

static void Points() {
    std::vector<VertexLayout> layouts(2);
    layouts[1].Add(0, 0, Attribute::Float3, 0), layouts[1].Add(2, 0, Attribute::Unorm8x4, 12), layouts[1].Add(6, 0, Attribute::Float2, 16);
    const auto point = [](float x, uint8_t alpha, float u) { return Vertex{x, 0, 0, {255, 255, 255, alpha}, u, 0}; };
    // The first of three particles has died, one is new; two vertices each
    Frame a, b;
    AddVertices(a, {point(0, 9, 0), point(1, 9, 0), point(10, 100, 0), point(11, 100, 0), point(20, 200, 0), point(21, 200, 0)}, {71, 72, 73}, 2, 4);
    AddVertices(b, {point(12, 50, 1), point(13, 50, 1), point(26, 0, 1), point(27, 0, 1), point(40, 40, 1), point(41, 40, 1)}, {72, 73, 74}, 2, 4);
    Blend blend;
    blend.Prepare(&a, b, layouts);
    Bytes bytes = b.vertices;
    blend.Apply(0.5f, nullptr, bytes.data());
    std::array<Vertex, 6> out;
    std::memcpy(out.data(), bytes.data(), bytes.size());
    CHECK(Near(out[0].x, 11) && Near(out[1].x, 12) && out[0].colour[3] == 75 && out[0].u == 1);  // (the picture in it goes in steps)
    CHECK(out[2].x == 26 && out[2].colour[3] == 0);  // 73 was put there
    CHECK(out[4].x == 40 && out[5].x == 41);         // 74 is new
}

// A light that draws a line, 4 elements a step, newest first: at every moment its end is as far as the time, as bright as ever, and
// what it drew stays, only paler and with the camera
static void Growing() {
    std::vector<VertexLayout> layouts(2);
    layouts[1].Add(0, 0, Attribute::Float3, 0), layouts[1].Add(2, 0, Attribute::Unorm8x4, 12), layouts[1].Add(6, 0, Attribute::Float2, 16);
    const auto step = [](Frame& f, int newest, float camera) {
        std::vector<Vertex> v;
        std::vector<uint64_t> ids;
        float alpha = 255;
        for (int i = newest; i > newest - 12; --i, alpha *= 0.9f) {
            const uint8_t a = uint8_t(alpha);
            for (int k = 0; k < 2; ++k) v.push_back({float(i - 1 + k) + camera, 0, 0, {255, 255, 255, a}, 0, 0});
            ids.push_back(uint64_t(i));
        }
        AddVertices(f, v, ids, 2, 4);
        f.moving.back().grows = true;
    };
    Frame a, b;
    step(a, 100, 0), step(b, 104, 1);
    Blend blend;
    blend.Prepare(&a, b, layouts);
    for (int n = 1; n <= 8; ++n) {
        const float t = float(n) / 8;
        Bytes bytes = b.vertices;
        blend.Apply(t, nullptr, bytes.data());
        std::array<Vertex, 24> out;
        std::memcpy(out.data(), bytes.data(), bytes.size());
        float end = 0;
        int brightest = 0;
        for (size_t i = 0; i < out.size(); ++i) {
            CHECK(Near(out[i].x, float(104 - int(i / 2) - 1 + int(i % 2)) + t, 1e-3f));
            if (out[i].colour[3]) end = std::max(end, out[i].x - t), brightest = std::max(brightest, int(out[i].colour[3]));
        }
        CHECK(end == float(100 + n / 2) && brightest > 225);
    }
    // Nothing left of the line before: all of it is new, and there
    Frame c;
    step(c, 200, 0);
    blend.Prepare(&b, c, layouts);
    CHECK(!blend.Count());
}

// The recorder keeps the last two frames; without the pictures between nothing is written down
static void Recorder() {
    Device device;
    Bytes bytes(64);
    const auto frame = [&](float x) {
        device.Begin();
        const std::array<float, 12> m = Matrix(0, x, 0, 0);
        const uint32_t at = device.Uniform(m.data(), sizeof m);
        device.Follow({.key = 1, .kind = Moving::Rigid, .at = at, .bytes = sizeof m});
        device.End(0);
        bytes = device.Shown().uniforms;
    };
    const auto place = [&](float t) {
        Bytes copy = bytes;
        std::vector<uint8_t> vertices(16);
        device.SetFraction(t);
        device.BlendInto(copy.data(), vertices.data());
        float x;
        std::memcpy(&x, copy.data() + 12, 4);
        return x;
    };
    frame(0), frame(1);
    CHECK(device.Shown().moving.empty() && place(0.5f) == 1);
    device.SetFollowing(true);
    frame(2);
    CHECK(place(0.5f) == 2);  // the one before was not written down
    frame(4);
    CHECK(Near(place(0.25f), 2.5f) && Near(place(0.75f), 3.5f) && place(1) == 4);
    frame(5);
    CHECK(Near(place(0.5f), 4.5f));
}

// 30 steps a second: when the pictures of a step are due
static void Slots() {
    for (int rate : {60, 75, 90, 120, 144, 165, 240}) {
        PresentationSlots slots;
        int pictures = 0;
        double last = 0;
        for (int step = 0; step < 30; ++step) {
            slots.begin(rate, 30);
            while (const double f = slots.take(0)) {
                const double at = step + f;
                CHECK(std::fabs(at - last - 30.0 / rate) < 1e-9);  // even, over the steps' borders too
                last = at, ++pictures;
            }
        }
        CHECK(pictures == rate);
    }
    // The step took three quarters of its time: what is past is left out, not made up for
    PresentationSlots slots;
    slots.begin(120, 30);
    CHECK(slots.take(0.8) == 1 && slots.take(0.9) == 0);
    slots.begin(120, 30);
    CHECK(slots.take(1.5) == 1 && slots.take(1.6) == 0);
}

// A later camera: the world turned under the shown one's, and the marks of places with it
static void LateCameras() {
    // Ahead is x; right is z, up is y, a focal length of 2 and 1.5
    const std::array<float, 20> view = {0, 0, 2, -6, 0, 1.5f, 0, -3, 1, 0, 0, -1, 1, 0, 0, -1, 1, 2, 3, 0};
    Frame f;
    Add(f, 1, Moving::View, view);
    f.moving.back().main = true;
    const std::array<float, 20> mirror = view, screen = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 2, 3, 0};
    Add(f, 2, Moving::View, mirror);
    Add(f, 3, Moving::View, screen);
    f.moving.back().main = true;
    const float place[3] = {11, 3, 4};
    const auto project = [&place](const float* m, int r) { return m[r * 4] * place[0] + m[r * 4 + 1] * place[1] + m[r * 4 + 2] * place[2] + m[r * 4 + 3]; };
    // One vertex on the place, and a text there (320 x 240 to the middle)
    const float x = 320 + 320 * project(view.data(), 0) / project(view.data(), 3), y = 240 - 240 * project(view.data(), 1) / project(view.data(), 3);
    const float vertex[4] = {x, y, 1, 1};
    f.vertices.resize(sizeof vertex);
    std::memcpy(f.vertices.data(), vertex, sizeof vertex);
    Anchor a;
    a.stride = 16, a.count = 1, a.half[0] = 320, a.half[1] = 240;
    std::copy_n(place, 3, a.place);
    f.anchors.push_back(a);
    const std::array<float, 12> text = {1, 0, 0, x, 0, 1, 0, y, 0, 0, 1, 0};
    a.at = uint32_t(f.uniforms.size()) + 12, a.count = 0, a.matrix = true;
    f.anchors.push_back(a);
    Add(f, 4, Moving::Rigid, text);

    Bytes uniforms = f.uniforms, vertices = f.vertices;
    const auto moved = Matrix(0.1f, 0.3f, -0.2f, 0.4f);
    Blend::Late(f, moved.data(), uniforms.data(), vertices.data());
    float out[20], old[20];
    std::memcpy(out, uniforms.data(), sizeof out);
    // A point has the clip place the moved one had
    const float p[3] = {moved[0] * place[0] + moved[2] * place[2] + moved[3], place[1] + moved[7], moved[8] * place[0] + moved[10] * place[2] + moved[11]};
    for (int r = 0; r < 4; ++r)
        CHECK(Near(project(out, r), view[size_t(r) * 4] * p[0] + view[size_t(r) * 4 + 1] * p[1] + view[size_t(r) * 4 + 2] * p[2] + view[size_t(r) * 4 + 3], 1e-3f));
    // The eye is the point with nothing ahead of it
    CHECK(Near(out[12] * out[16] + out[13] * out[17] + out[14] * out[18] + out[15], 0, 1e-3f));
    for (int k : {1, 2}) {
        std::memcpy(out, uniforms.data() + k * 80, sizeof out), std::memcpy(old, f.uniforms.data() + k * 80, sizeof old);
        CHECK(!std::memcmp(out, old, sizeof out));  // the mirror's and the screen's stay
    }
    std::memcpy(out, uniforms.data(), sizeof out);
    const float nx = 320 + 320 * project(out, 0) / project(out, 3), ny = 240 - 240 * project(out, 1) / project(out, 3);
    float at[2], written[12];
    std::memcpy(at, vertices.data(), sizeof at), std::memcpy(written, uniforms.data() + 240, sizeof written);
    CHECK(Near(at[0], nx, 0.01f) && Near(at[1], ny, 0.01f) && std::fabs(nx - x) > 5);
    CHECK(Near(written[3], nx, 0.01f) && Near(written[7], ny, 0.01f) && written[0] == 1);
}

// What the mouse holds: a cursor under a point of the picture on sloping ground, and an aim before the eye
static void Holding() {
    const std::array<float, 20> view = {0, 0, 2, -6, 0, 1.5f, 0, -3, 1, 0, 0, -1, 1, 0, 0, -1, 1, 2, 3, 0};
    Frame f;
    Add(f, 1, Moving::View, view);
    f.moving.back().main = true;
    const std::array<float, 12> thing = {1, 0, 0, 5, 0, 1, 0, 0, 0, 0, 1, 3};
    for (const Held::Kind kind : {Held::Cursor, Held::Aim}) {
        f.held.push_back({kind, uint32_t(f.uniforms.size())});
        Add(f, 2, Moving::Rigid, thing);
    }
    Hand hand;
    hand.cursor = hand.follows = hand.aim = true;
    hand.pointer[0] = 0.25f, hand.pointer[1] = -0.5f;
    const float normal[3] = {-0.28f, 0.96f, 0}, place[3] = {5, 0, 3};
    std::copy_n(normal, 3, hand.normal), std::copy_n(place, 3, hand.place);
    hand.beside[0] = -0.5f, hand.reach = 100;
    for (int i = 0; i < 12; ++i) hand.rows[i] = float(i);
    Bytes uniforms = f.uniforms;
    float at[3], cursor[12], aim[12];
    CHECK(Blend::Hold(f, hand, uniforms.data(), at));
    std::memcpy(cursor, uniforms.data() + f.held[0].at, sizeof cursor), std::memcpy(aim, uniforms.data() + f.held[1].at, sizeof aim);
    const float p[3] = {cursor[3] + 0.5f, cursor[7], cursor[11]};
    const auto row = [&](int r) { const float* v = view.data() + r * 4; return v[0] * p[0] + v[1] * p[1] + v[2] * p[2] + v[3]; };
    CHECK(Near(row(0) / row(3), 0.25f, 1e-4f) && Near(row(1) / row(3), -0.5f, 1e-4f) && row(3) > 0);
    CHECK(Near((p[0] - 5) * normal[0] + p[1] * normal[1], 0, 1e-4f) && cursor[0] == 1 && Near(at[0], cursor[3], 1e-6f));
    CHECK(aim[2] == 2 && aim[3] == 3 + view[16] && aim[7] == 7 + view[17] && aim[11] == 11 + view[18]);
    // No farther than its reach, and where it does not follow just there
    hand.reach = 0.25f;
    CHECK(Blend::Hold(f, hand, uniforms.data(), at) && Near(std::hypot(at[0] - 5, at[1], at[2] - 3), 0.25f, 1e-4f));
    hand.follows = false;
    CHECK(Blend::Hold(f, hand, uniforms.data(), at) && at[0] == 5 && at[2] == 3);
    f.held.clear();
    CHECK(!Blend::Hold(f, hand, uniforms.data(), at));
}

// Draws that lie next to each other and are set up alike become one
static void Joined() {
    Device device;
    device.Begin();
    Draw d;
    d.program = 1, d.indices = 2, d.first = 30, d.count = 6;
    const auto drawn = [&] { device.End(0); const uint32_t n = device.LastStats().draws; device.Begin(); return n; };
    const auto next = [&](uint32_t first, uint32_t count) { d.first = first, d.count = count, device.Add(d); };
    next(30, 6), next(36, 9), next(45, 3);
    CHECK(drawn() == 1);
    next(30, 6), next(39, 3), next(36, 3);  // a gap, and backwards
    CHECK(drawn() == 3);
    next(30, 6), d.texture[1] = 5, next(36, 6), d.uniform[2] = 256, next(42, 6);
    CHECK(drawn() == 3);
    next(30, 6), device.SetTarget(1, 2), next(36, 6);
    CHECK(drawn() == 2);
    next(30, 5), next(35, 6);  // not whole triangles
    CHECK(drawn() == 2);
    device.SetFollowing(true);
    next(30, 6), next(36, 6);
    CHECK(drawn() == 2);
}

// Half a primitive at a draw's end is left out and named, alone and behind a draw that this one goes on from
static void WholePrimitives() {
    const std::pair<Topology, std::array<uint32_t, 9>> kinds[] = {
        {Topology::Points, {0, 1, 2, 3, 4, 5, 6, 7, 8}},    {Topology::Lines, {0, 0, 2, 2, 4, 4, 6, 6, 8}},
        {Topology::LineStrip, {0, 0, 2, 3, 4, 5, 6, 7, 8}}, {Topology::Triangles, {0, 0, 0, 3, 3, 3, 6, 6, 6}},
        {Topology::Strip, {0, 0, 0, 3, 4, 5, 6, 7, 8}},     {Topology::Fan, {0, 0, 0, 3, 4, 5, 6, 7, 8}},
        {Topology::Quads, {0, 0, 0, 0, 4, 4, 4, 4, 8}},
    };
    Device device;
    size_t halves = 0;
    for (const auto& [kind, whole] : kinds) {
        Draw d;
        d.program = 1, d.indices = 2, d.state.topology = kind;
        for (uint32_t n = 0; n < 9; ++n) {
            CHECK(Whole(kind, n) == whole[n]);
            halves += whole[n] != n;
            for (const bool kept : {false, true})
                for (const uint32_t before : {0, 12}) {
                    device.Begin();
                    const KeptDraw k{.setup = device.Keep(static_cast<const Setup&>(d)), .source = device.Keep(static_cast<const Source&>(d))};
                    const auto next = [&](uint32_t first, uint32_t count) {
                        if (kept) {
                            KeptDraw one = k;
                            one.first = first, one.count = count;
                            device.Add(one, kind == Topology::Triangles);
                        } else {
                            d.first = first, d.count = count;
                            device.Add(d);
                        }
                    };
                    if (before) next(24, before);
                    if (n || !kept) next(24 + before, n);
                    device.End(0);
                    uint32_t corners = 0;
                    for (const Draw& x : device.Shown().draws) corners += x.count;
                    for (const KeptDraw& x : device.Shown().kept) corners += x.count;
                    CHECK(corners == before + whole[n]);
                    CHECK(device.LastStats().draws == (before != 0) + (whole[n] && !(before && kind == Topology::Triangles)));
                    CHECK(device.HalfPrimitives() == halves);  // each kind once
                }
        }
    }
    CHECK(halves == 21);
}

// Draws that come again in every picture: a number stands for what they set up. They come out as the same draws
static void Kept() {
    Device device;
    device.Begin();
    Setup plain, own;
    plain.program = 1, plain.texture = {7, 8}, plain.sampler[1] = 3, plain.alphaReference = 9;
    own.program = 2, own.own = 1, own.texture[0] = 7;
    Source from, other;
    from.vertices[0] = 3, from.indices = 2, from.layout = 4, other.vertices[0] = 5;
    const uint16_t first = device.Keep(plain), second = device.Keep(own), source = device.Keep(from), without = device.Keep(other);
    CHECK(first && second && first != second && source && without && source != without);
    CHECK(device.Keep(plain) == first && device.Keep(own) == second && device.Keep(from) == source);
    const float values[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    const uint32_t all = device.KeepUniform(values, 32), half = device.KeepUniform(values + 4, 16);
    CHECK(all & half & kLasting && all != half && device.KeepUniform(values, 32) == all && device.KeepUniform(values + 4, 16) == half);
    CHECK(!std::memcmp(device.Kept().constants.data() + (half & ~kLasting), values + 4, 16));
    KeptDraw d;
    d.uniform = {256, 0, half, 512};
    const auto next = [&](uint16_t setup, uint32_t at, uint32_t count, Handle texture, bool joins = true) {
        d.setup = setup, d.source = source, d.first = at, d.count = count, d.texture = texture, device.Add(d, joins);
    };
    next(first, 30, 6, 0), next(first, 36, 9, 0);                                         // one
    next(first, 48, 3, 0);                                                                // after a gap
    next(second, 51, 3, 9), next(second, 54, 3, 10), next(second, 57, 3, 10);             // set up otherwise, another texture
    next(second, 60, 3, 10, false);                                                       // not a list
    d.uniform[3] = 768, next(second, 63, 3, 10), d.uniform[3] = 512;                      // somewhere else
    device.SetTarget(1, 2);
    next(second, 66, 3, 10);
    device.End(0);
    const Frame& frame = device.Shown();
    CHECK(frame.draws.empty() && frame.kept.size() == 7 && device.LastStats().draws == 7 && device.LastStats().triangles == 12);
    CHECK(frame.commands.size() == 3 && frame.commands[0].kind == Command::DrawKept && frame.commands[0].count == 6 &&
          frame.commands[2].kind == Command::DrawKept && frame.commands[2].index == 6 && frame.commands[2].count == 1);
    Unfold whole(device.Kept(), 4096);
    Draw expected;
    static_cast<Setup&>(expected) = plain, static_cast<Source&>(expected) = from;
    expected.first = 30, expected.count = 15, expected.uniform = {256, 0, 4096 + (half & ~kLasting), 512};
    CHECK(whole(frame.kept[0]) == expected);
    static_cast<Setup&>(expected) = own, expected.first = 54, expected.count = 6, expected.texture[1] = 10;
    CHECK(whole(frame.kept[3]) == expected);
    expected.first = 51, expected.count = 3, expected.texture[1] = 9;
    CHECK(whole(frame.kept[2]) == expected);
    // The frames on their way have their numbers still; then all begins anew
    const uint32_t generation = device.Kept().generation;
    device.Begin();
    device.ForgetKept();
    int frames = 0;
    for (; !device.CanKeep() && frames < 20; ++frames) {
        CHECK(!device.Keep(own) && device.Kept().setups.size() == 3 && device.Kept().generation == generation);
        device.End(0), device.Begin();
    }
    CHECK(frames == 5 && device.Kept().generation != generation && device.Kept().constants.empty() && device.Keep(own) == 1);
}

// Two threads record one frame, turn by turn: the same frame comes of it as when one thread records all of it in that order. What each
// of them keeps, makes and streams meanwhile must not get mixed up
namespace {
struct Recording {
    struct Step {
        enum Kind { Whole, Kept, Clear, Copy } kind;
        int target;              // drawn to, with the covered part of it or without
        uint32_t seed, count;
        bool stream, constants;  // corners and indices in the frame's stream; other constants than the last ones
    };
    using Piece = std::vector<Step>;

    // What sets up its draws, as a game's renderer does it: a target is set when it is another one, or nobody knows which one is
    struct Hand {
        Device& device;
        int target = -1;
        uint32_t constants[2] = {}, corners = 0;
        bool fresh = true;
        void Aim(int to) {
            if (target == to) return;
            target = to;
            device.SetTarget(Handle(1 + to / 2), 9);
            if (to % 2) device.SetViewport({}, {0, 8, 64, 48});
        }
        void Do(const Step& step) {
            const float values[8] = {float(step.seed), 1, 2, 3, float(step.count), 5, 6, 7};
            if (step.kind == Step::Copy) return device.Copy(Handle(2 + step.seed % 3), 6);
            Aim(step.target);
            if (step.kind == Step::Clear) return device.Clear(1, step.seed, 1, 0);
            if (step.constants || fresh) constants[0] = device.Uniform(values, 16 + step.seed % 5 * 4), constants[1] = device.Uniform(values + 2, 20);
            fresh = false;
            Draw d;
            d.program = 1 + step.seed % 7, d.alphaReference = uint8_t(step.seed), d.first = step.seed * 3, d.count = step.count * 3;
            d.uniform = {constants[0], constants[1], constants[0], constants[1]};
            VertexLayout layout;
            layout.Add(0, 0, Attribute::Float3, 0), layout.stride[0] = uint8_t(12 + step.seed % 3 * 8);
            d.layout = device.Layout(layout);
            const uint8_t data[4] = {uint8_t(step.seed), uint8_t(step.seed >> 8), 3, 4};
            d.vertices[0] = device.CreateBuffer(data, 4, false), d.indices = d.vertices[0];
            if (step.kind == Step::Kept) {
                KeptDraw kept;
                Setup setup = d;
                setup.own = step.seed % 2 ? 1 : -1;
                kept.texture = device.CreateTexture({}, data);
                d.vertexOffset[0] = step.seed % 4;
                d.vertices[0] = 3, d.indices = 4;  // (one that lasts)
                kept.setup = device.Keep(setup), kept.source = device.Keep(static_cast<const Source&>(d));
                kept.first = d.first, kept.count = d.count, kept.uniform = d.uniform;
                kept.uniform[2] = device.KeepUniform(values, 32);
                CHECK(kept.setup && kept.source && kept.uniform[2] && device.HasOwnTexture(kept.setup) == (setup.own >= 0));
                float again[8];
                device.GetKept(kept.uniform[2], again, sizeof again);
                CHECK(!std::memcmp(again, values, sizeof again));
                return device.Add(kept, step.seed % 3 != 0);
            }
            if (step.stream) {
                const uint32_t bytes = layout.stride[0] * 4;
                std::memset(device.Vertices(bytes, layout.stride[0], d.vertexOffset[0]), int(step.seed), bytes);
                uint32_t at;
                const uint16_t three[3] = {uint16_t(step.seed), 1, 2};
                std::memcpy(device.Vertices(sizeof three, 2, at), three, sizeof three);
                d.vertices[0] = d.indices = kStream, d.first = at / 2, d.count = 3;
            }
            device.Add(d);
        }
    };

    static uint64_t Mix(uint64_t h, const void* data, size_t bytes) {
        for (size_t i = 0; i < bytes; ++i) h = (h ^ static_cast<const uint8_t*>(data)[i]) * 0x100000001b3;
        return h;
    }
    // What is to be seen of a frame, triangle by triangle: the contents, not the places they have
    static std::vector<uint64_t> Read(Device& device) {
        const Frame& f = device.Shown();
        Unfold unfold(device.Kept(), 0);
        std::vector<uint64_t> out;
        const auto add = [&](const Draw& d, const std::array<uint32_t, kUniformBlocks>& places) {
            uint64_t h = Mix(1, static_cast<const Setup*>(&d), offsetof(Setup, texture));
            if (d.own >= 0) h = Mix(h, device.Textures()[d.texture[size_t(d.own)]].pixels.data(), 4);
            for (uint32_t at : places) {
                CHECK(at & kLasting || at % 256 == 0);
                h = Mix(h, (at & kLasting ? device.Kept().constants : f.uniforms).data() + (at & ~kLasting), 16);
            }
            const VertexLayout& layout = device.Layouts()[d.layout];
            h = Mix(h, &layout.stride, sizeof layout.stride);
            if (d.vertices[0] == kStream) h = Mix(h, f.vertices.data() + d.vertexOffset[0], size_t(layout.stride[0]) * 4);
            else if (d.vertices[0] > 4) h = Mix(h, device.Buffers()[d.vertices[0]].data.data(), 4);
            else h = Mix(h, &d.vertexOffset[0], 4);
            if (d.indices == kStream) return out.push_back(Mix(h, f.vertices.data() + d.first * 2, d.count * 2));
            for (uint32_t i = 0; i < d.count; i += 3) {
                const uint32_t first = d.first + i;
                out.push_back(Mix(h, &first, 4));
            }
        };
        // (a target that is set already may be set again)
        Command target{Command::SetTarget}, view{Command::Viewport}, now = target, nowView = view;
        const auto aim = [&] {
            if (now.colour == target.colour && now.depth == target.depth && nowView.source == view.source) return;
            now = target, nowView = view;
            const uint32_t set[4] = {target.colour, target.depth, uint32_t(view.source.y), uint32_t(view.source.h)};
            out.push_back(Mix(3, set, sizeof set));
        };
        for (const Command& c : f.commands) {
            CHECK(c.kind != Command::Turn);
            if (c.kind == Command::SetTarget) { target = c, view = Command{Command::Viewport}; continue; }
            if (c.kind == Command::Viewport) { view = c; continue; }
            if (c.kind != Command::Copy) aim();
            if (c.kind == Command::DrawIndexed) add(f.draws[c.index], f.draws[c.index].uniform);
            else if (c.kind == Command::DrawKept) for (uint32_t i = 0; i < c.count; ++i) add(unfold(f.kept[c.index + i]), f.kept[c.index + i].uniform);
            else {
                uint64_t h = 2;
                for (const uint32_t v : {uint32_t(c.kind), uint32_t(c.mask), uint32_t(c.colour), uint32_t(c.depth), c.clearColour}) h = Mix(h, &v, 4);
                out.push_back(h);
            }
        }
        return out;
    }
};
}  // namespace

static void Two() {
    std::mt19937 random(5);
    uint64_t draws = 0;
    Device one, two;
    for (int round = 0; round < 300; ++round) {
        using Step = Recording::Step;
        std::vector<Recording::Piece> pieces[2];  // of the first and the second, by the turn
        const int turns = int(random() % 6);
        for (auto& part : pieces)
            for (int turn = 0; turn <= turns; ++turn) {
                Recording::Piece& piece = part.emplace_back();
                int target = int(random() % 4);
                for (uint32_t n = random() % 3 ? random() % 12 : 0; n--;) {
                    if (random() % 8 == 0) target = int(random() % 4);
                    const uint32_t kind = random() % 10;
                    piece.push_back({kind < 4 ? Step::Kept : kind < 8 ? Step::Whole : kind == 8 ? Step::Clear : Step::Copy, target,
                                     uint32_t(random() % 40), uint32_t(1 + random() % 3), random() % 3 == 0, random() % 4 == 0});
                }
            }
        if (round % 20 == 0) one = Device{}, two = Device{};
        one.Begin(), two.Begin();
        if (round % 11 == 5) {  // begun and given up
            two.Split();
            two.Clear(1, 0, 1, 0);
            two.Join();
            two.Begin();
        }
        for (int i = 0; round % 20 == 0 && i < 4; ++i) one.CreateBuffer("last", 4, false), two.CreateBuffer("last", 4, false);
        Recording::Hand all{one}, first{two}, second{two};
        const bool split = round % 7 != 0;  // (a frame of one thread now and then)
        for (int pictures = 1 + (round % 5 == 2); pictures--;) {  // (and one with two pictures, of which only the last is shown)
            // Something comes before
            first.target = -1;
            const Step clear{Step::Clear, 2, 1, 1, false, false}, draw{Step::Whole, 2, 2, 1, true, true};
            for (const Step& step : {clear, draw}) all.Do(step), first.Do(step);
            for (int turn = 0; turn <= turns; ++turn)
                for (const auto* part : {&pieces[1], &pieces[0]}) {
                    // (each of the two has constants of its own; here they are made anew for each piece)
                    all.fresh = first.fresh = true;
                    for (const Step& step : (*part)[size_t(turn)]) {
                        all.Do(step);
                        if (!split) first.Do(step);
                    }
                }
            if (split) {
                two.Split();
                const auto record = [&](Recording::Hand& hand, const std::vector<Recording::Piece>& part) {
                    for (int turn = 0; turn <= turns; ++turn) {
                        if (turn) two.NextTurn();
                        hand.target = -1, hand.fresh = true;
                        for (const Step& step : part[size_t(turn)]) hand.Do(step);
                    }
                };
                const auto other = [&] {
                    const Device::Second me;
                    CHECK(Device::Second::IsThis());
                    record(second, pieces[1]);
                };
                if (round % 4 == 0) other();
                std::thread beside;
                if (round % 4) beside = std::thread(other);
                CHECK(!Device::Second::IsThis());
                record(first, pieces[0]);
                if (beside.joinable()) beside.join();
                two.Join();
            }
        }
        const Step after{Step::Whole, 3, 7, 2, true, true};
        all.fresh = first.fresh = true, first.target = -1;
        all.Do(after), first.Do(after);
        const bool later = round % 3 == 0;
        two.SetJoinsLater(later);
        one.End(0), two.End(0);
        CHECK(two.Shown().apart == (split && later));
        if (later) std::thread([&] { two.ShownToJoin().Join(); }).join();
        CHECK(Recording::Read(one) == Recording::Read(two));
        draws += two.LastStats().draws;
    }
    CHECK(draws > 5000);
}

int main() {
    LateCameras();
    Holding();
    Matrices();
    Views();
    Partners();
    Points();
    Growing();
    Recorder();
    Slots();
    Joined();
    WholePrimitives();
    Kept();
    Two();
    std::printf("%d failures\n", failures);
    return failures != 0;
}
