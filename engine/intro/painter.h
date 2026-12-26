#pragma once
// What the start-up film is put together with: rectangles and drawings in the picture's own measure (heights, 0 in the middle,
// y down), pulled sideways line by line, and the last pass that shows the picture on its tube.
#include <cmath>
#include <functional>

#include "intro/film.h"

namespace fsw::intro {

inline float Clamp01(float v) { return v < 0 ? 0.f : v > 1 ? 1.f : v; }
inline float Mix(float a, float b, float x) { return a + (b - a) * x; }
inline float Ease(float a, float b, float x) { x = Clamp01((x - a) / (b - a)); return x * x * (3 - 2 * x); }
inline float OutCubic(float x) { x = 1 - Clamp01(x); return 1 - x * x * x; }
inline float Part(float v) { return v - std::floor(v); }
// 0 .. 1, the same on every machine
inline float Chance(int a, int b) {
    uint32_t h = uint32_t(a) * 0x9E3779B1u ^ uint32_t(b) * 0x85EBCA77u;
    h ^= h >> 15, h *= 0x2C1B3C6Du, h ^= h >> 12, h *= 0x297A2D39u, h ^= h >> 15;
    return float(h >> 8) * (1.f / 16777216.f);
}

struct Point { float x = 0, y = 0; };

// Light (1: white) as the pictures keep it
struct Colour {
    float r = 0, g = 0, b = 0, a = 1;
    Colour Times(float k) const { return {r * k, g * k, b * k, a}; }
    Colour Faded(float k) const { return {r, g, b, a * k}; }
    uint32_t Stored() const;
};
constexpr Colour kNone{0, 0, 0, 0};

// How lines are pulled sideways, in heights
struct Tear {
    float zigzag = 0, cell = 0.08f;       // sharp corners, one about every `cell`
    float wave = 0;
    float bands = 0; int count = 9;       // whole bands jump, so many over the height
    float comb = 0;                       // every second line the other way
    float fine = 0;                       // every line on its own
    float lean = 0;                       // the line's hold is lost: the picture leans
    int seed = 0;
    float from = -1, to = 1;              // only here
    float At(float y, int row, float lineY) const;
};

enum class Drawing { Mask, Soldier, Silhouette, Rotor, Runner0, Runner1, Runner2, Runner3, Helmet, Helicopter, Skyline, Map, Pandemic, Warrior, Spy, Powered };
enum class Noise { Fine, Worms, Clouds, Grain };

// Where a drawing lies: its point `at` (its own units) is at `place`; `size` of its units are one height
struct View {
    Point at{};
    float size = 1000;
    float turn = 0;
    Point place{};
    bool mirror = false;
    float from = -1e6f, to = 1e6f;        // only this much of the drawing's width
};

struct Screen {                           // the last pass
    Tear tear;
    float roll = 0;                       // the picture runs down, in heights
    float stretch = 1;                    // of its height
    float swap = 0; int swapCount = 7;    // bands come from another height
    int swapSeed = 0;
    float light = 1, split = 0;           // split: how far the colours lie apart, in heights
    float dots = 180, dotted = 0, lined = 0, coarse = 0;
    float most = 100;                     // light around any place, on the whole
    float corners = 0.55f;
    float grain = 0.022f;
    float open = 1;                       // the part of the height that has a picture
};

class Painter {
public:
    Painter(Film& film, float time, int width, int height);
    void Finish(const Screen& screen);
    void Warm();                              // every way of drawing once, so that none has to be made while the film runs

    float Time() const { return time_; }
    int Tick() const { return tick_; }        // thirty a second: what jumps, jumps with it
    float Wide() const { return wide_; }      // half the picture's width in heights
    // 1 from 16:9 and 1080 lines on. Less in a narrower picture, where the forms fill more of it, and in a small one, where the
    // tube's dark lines get lost: what tears them has to be tamer there
    float Tame(float least) const {
        return Mix(least, 1, Clamp01((wide_ - 0.667f) / 0.2f)) * Mix(0.4f + 0.6f * least, 1, Clamp01((float(height_) - 540) / 500));
    }
    float Pixel() const { return 1.f / float(height_); }
    const Quality& Set() const { return film_.quality_; }

    // A band of snow; `spot`: only around this place, so far
    void Snow(float top, float bottom, Colour low, Colour high, Noise noise, float from, float steep, float across = 1, float down = 1,
              Point spot = {}, float reach = 0);
    void Bar(float top, float bottom, Colour colour);
    void Box(float x0, float y0, float x1, float y1, Colour colour, bool add = false);
    // `line`: along its edge, `width` pixels of a picture with 1080 lines
    void Draw(Drawing drawing, const View& view, Colour form, Colour line = kNone, float width = 2, const Tear& tear = {}, float noise = 0,
              bool add = false, float grow = 0);
    void Slab(const View& view, float x0, float y0, float x1, float y1, Colour colour, const Tear& tear = {});
    void Light(Point at, Point size, Colour colour, float soft, float sharp);
    void LightLine(Point a, Point b, float half, Colour from, Colour to, float soft, float sharp);

    struct Vertex { float place[4], uv[4], k[4]; uint32_t first, second; };
    struct Numbers { float v[10][4]{}; };
    enum class Mode { Over, Add, Opaque };
    // For everything that comes next until it is another one
    void Use(int kind, Mode mode, const std::array<gpu::Handle, 4>& textures, const Numbers& numbers, bool wrap = false);
    void Quad(const Vertex (&corners)[4]);
    // Into the small picture of what is soft, before anything else is drawn
    gpu::Handle Soft(const Vertex (&corners)[4]);
    gpu::Handle Picture(int n) const { return film_.pictures_[size_t(n)]; }
    gpu::Handle Dust() const { return film_.pictures_[kPictures - 1]; }
    Point ToClip(Point q) const { return {q.x / wide_, -2 * q.y}; }

private:
    void Flush();
    void Open();
    void Target(gpu::Handle to);
    void Whole(float x0 = 0, float y0 = 0, float x1 = 1, float y1 = 1);
    Film& film_;
    gpu::Device& device_;
    float time_, wide_;
    int width_, height_, tick_;
    std::vector<Vertex> corners_;
    int kind_ = -1;
    gpu::Handle next_ = 0;                    // the target that the next piece opens
    Mode mode_ = Mode::Over;
    std::array<gpu::Handle, 4> textures_{};
    Numbers numbers_;
    bool wrap_ = false;
    std::vector<Vertex> batch_;
};

void DrawSignal(Painter& p, Screen& screen);           // signal.cpp: the first six seconds
void DrawEcho(Painter& p, Screen& screen);             // and what of it comes back when the plate breaks
void DrawBehind(Painter& p, Screen& screen);           // at the end it comes back behind the badge
void DrawHeads(Painter& p, Screen& screen);            // and in front of it, until the sound stops
void DrawPlate(Painter& p, Screen& screen);            // plate.cpp: the plate, the change, the badge

}  // namespace fsw::intro
