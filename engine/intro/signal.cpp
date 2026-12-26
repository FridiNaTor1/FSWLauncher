// The bad signal: some forty pictures in five and a half seconds, each cut on a hit of the sound or between two of them. What
// is wild about it is where things are, not how bright: forms are deep blue, lines and torn edges white, and only the five
// loudest hits get a light picture (tools/intro/flashes.py counts: never three flashes a second).
#include <algorithm>
#include <iterator>

#include "intro/film_times.h"
#include "intro/painter.h"

namespace fsw::intro {
namespace {

constexpr Colour kWhite{0.86f, 0.94f, 1.10f}, kIce{0.42f, 0.86f, 1.05f}, kBlue{0.011f, 0.020f, 0.74f}, kDeep{0.004f, 0.010f, 0.13f};
constexpr Colour kNight{0.0012f, 0.003f, 0.016f}, kSea{0.002f, 0.060f, 0.115f}, kPale{0.040f, 0.056f, 0.30f}, kPink{0.95f, 0.16f, 0.55f};
constexpr Colour kOrange{0.95f, 0.33f, 0.04f}, kTeal{0.004f, 0.17f, 0.21f}, kBlack{0, 0, 0}, kGrey{0.07f, 0.08f, 0.11f};
constexpr Colour kGold{0.975f, 0.485f, 0.006f};
constexpr Point kEye{596, 366}, kFace{480, 495}, kFilter{700, 765}, kSmallEye{322, 338};

struct Shot {
    Painter& p;
    Screen& s;
    float u;        // seconds since the cut
    float x;        // 0 .. 1 to the next one
    int seed;       // another one thirty times a second
    int cut;
    float Jolt(float fall = 0.05f) const { return std::exp(-u / fall); }
    float Rand(int n) const { return Chance(seed, n); }            // 0 .. 1
    float Way(int n) const { return Chance(seed, n) * 2 - 1; }     // -1 .. 1
};

// The mask as the signal shows it: a form, and its edge drawn sharply
void Mask(const Shot& c, const View& v, Colour form, Colour line, const Tear& tear = {}, float width = 2.4f, float noise = 0.5f) {
    c.p.Draw(Drawing::Mask, v, form, line, width * 1.6f, tear, noise);
}
// Doubles that lag behind in one colour each: edges alone
void Ghosts(const Shot& c, Drawing d, View v, float apart, const Tear& tear = {}, float width = 2) {
    const Colour colours[3] = {{0.05f, 0.12f, 1.1f}, {0.95f, 0.20f, 0.24f}, {0.55f, 0.66f, 0.80f}};
    for (int i = 0; i < 3; i++) {
        View g = v;
        g.place.x += apart * (i == 0 ? -1.f : i == 1 ? 1.f : 0.45f) * (0.6f + 0.8f * c.Rand(60 + i));
        g.place.y += apart * 0.35f * c.Way(63 + i);
        g.size *= 1 - 0.05f * float(i + 1);
        c.p.Draw(d, g, kNone, colours[i].Faded(0.85f), width * 1.5f, tear, 0, true);
    }
}
// Torn dashes where two half pictures meet
void Seam(const Shot& c, float y, Colour colour, float high = 0.012f) {
    c.p.Snow(y - high, y + high * 0.4f, kNone, colour, Noise::Worms, 0.50f, 14, 0.35f, 2.2f);
    c.p.Bar(y, y + c.p.Pixel() * 2.5f, colour.Faded(0.7f));
}
void Night(const Shot& c, Colour high = kBlue, float share = 1) {
    c.p.Bar(-0.5f, 0.5f, kNight);
    c.p.Snow(-0.5f, 0.5f, kNone, high.Faded(0.8f * share), Noise::Clouds, 0.38f, 2.2f);
    c.p.Snow(-0.5f, 0.5f, kNone, high.Times(1.5f).Faded(0.55f * share), Noise::Fine, 0.25f, 1.6f, 1, 1, {}, 0);
}
void Worms(const Shot& c, float top, float bottom, Colour colour, float share) {           // share: 0.5 half of the place
    c.p.Snow(top, bottom, kNone, colour, Noise::Worms, 0.5f + (0.5f - share) * 0.45f, 12);
}
void Combs(const Shot& c, float top, float bottom, Colour colour, int every = 3) {
    const float h = 1 / 270.f;
    for (float y = top; y < bottom; y += h * float(every)) c.p.Bar(y, y + h, colour);
}
void MapGrid(const Shot& c, float cell, Point shift, Colour colour) {
    const float w = 1.6f * c.p.Pixel() * std::max(1.f, 1 / (c.p.Pixel() * 1080));
    for (float x = -c.p.Wide() - cell + Part(shift.x / cell) * cell; x < c.p.Wide(); x += cell) c.p.Box(x, -0.5f, x + w, 0.5f, colour);
    for (float y = -0.5f - cell + Part(shift.y / cell) * cell; y < 0.5f; y += cell) c.p.Box(-c.p.Wide(), y, c.p.Wide(), y + w, colour);
}
void Runner(const Shot& c, float x, float y, float size, Colour form, Colour line, const Tear& tear = {}, int step = -1, bool mirror = false) {
    const int k = step >= 0 ? step : c.p.Tick() / 2;
    c.p.Draw(Drawing(int(Drawing::Runner0) + (k & 3)), {{256, 256}, size * 1.35f, 0, {x, y}, mirror}, form, line, 3.4f, tear, 0.4f);
}
void Rotor(const Shot& c, Point at, float size, float turns, Colour colour) {
    const int step = c.p.Set().small ? 2 : 1;                                                   // each covers most of the picture
    for (int i = 0; i < 5; i += step)                                                           // what the eye keeps of it
        c.p.Draw(Drawing::Rotor, {{512, 512}, size, turns * 6.2832f - 0.13f * float(i), at}, colour.Times((1 - 0.19f * float(i)) * (step > 1 ? 1.25f : 1.f)).Faded(0.8f), kNone, 2, {}, 0, true);
}
// The plate flat on the tube
void Plate(const Shot& c, const View& v, Colour light, const Tear& tear, float noise = 0.25f) {
    c.p.Slab(v, 0, 0, 960, 1441, light, tear);
    c.p.Draw(Drawing::Mask, v, kNight, kNone, 0, tear);
    c.p.Slab(v, 26, 989, 934, 1414, kNight, tear);
    c.p.Draw(Drawing::Pandemic, v, light, kNone, 0, tear, noise);
}

// --- the shots ------------------------------------------------------------------------------------------------------

using Scene = void (*)(Shot&);

void Wake(Shot& c) {                          // 0.18: a line, then an eye far too near, on big dots
    c.s.open = Mix(0.004f, 1.02f, OutCubic((c.u - 0.05f) / 0.09f));
    c.s.light = 1 + 2.5f * std::exp(-c.u / 0.05f);
    c.p.Bar(-0.5f, 0.5f, kDeep.Times(1.6f));
    if (c.u < 0.10f) c.p.Bar(-0.5f, 0.5f, kWhite.Times(0.35f));
    const float hold = std::floor(c.u * 15) / 15;                                               // it sticks, and goes on
    const View v{{kEye.x + 260 * hold, kEye.y + 30 - 90 * hold}, 300, 0.25f};
    Mask(c, v, kBlue.Times(1.1f), kIce, {.fine = 0.008f, .seed = c.seed}, 6);
    c.p.Snow(-0.5f, 0.5f, kNone, kWhite.Faded(0.22f), Noise::Fine, 0.45f, 2);
    c.s.coarse = 1, c.s.dots = 92, c.s.dotted = 0.8f, c.s.lined = 0.6f, c.s.split = 0.006f;
}
void Sleeve(Shot& c) {                        // still, only the light in it moves
    c.p.Bar(-0.5f, 0.5f, kDeep.Times(2.2f));
    c.p.Snow(-0.5f, 0.5f, kNone, kBlue.Times(1.5f), Noise::Clouds, 0.36f, 3, 0.5f, 0.5f);
    Mask(c, {{420, 640}, 210, -0.4f}, kNone, kIce, {}, 5);
    c.p.Light({-0.6f, 0.05f}, {0.42f, 0.9f}, kBlue.Times(1.6f), 0.9f, 0.2f);
    c.s.coarse = 1, c.s.dots = 64, c.s.dotted = 0.9f, c.s.lined = 0.7f;
}
void Dark(Shot& c) {
    c.p.Bar(-0.5f, 0.5f, kNight);
    Combs(c, 0.12f, 0.16f, kBlue.Times(0.8f), 2);
    c.p.Snow(-0.5f, 0.5f, kNone, kBlue.Faded(0.5f), Noise::Grain, 0.93f, 14);
    c.s.lined = 0.5f, c.s.dotted = 0.4f;
}
void Rise(Shot& c) {                          // 0.72: the mask comes up from below, twice, and falls back
    Night(c, kDeep.Times(2.5f));
    Worms(c, -0.5f, 0.5f, kWhite.Faded(0.8f), 0.13f);
    const float y = 0.62f - 5.4f * c.u;
    Mask(c, {kFace, 1900, 0, {0.10f, y}}, kPale, kWhite);
    Mask(c, {kFace, 1900, 0, {0.10f, y + 0.30f}}, kNone, kIce, {.zigzag = 0.02f, .cell = 0.05f, .seed = c.seed}, 1.6f);
    Seam(c, y + 0.27f, kPink);
    c.s.split = 0.004f, c.s.dotted = 0.35f, c.s.lined = 0.5f;
}
void Giant(Shot& c) {                         // 0.82: a helmet fills the picture, the mask stands before it
    c.p.Bar(-0.5f, 0.5f, kNight);
    c.p.Snow(-0.5f, 0.5f, kNone, kBlue, Noise::Clouds, 0.35f, 3);
    const Tear loose{.zigzag = 0.02f + 0.05f * c.Jolt(), .cell = 0.10f, .fine = 0.01f, .seed = c.seed};
    c.p.Draw(Drawing::Helmet, {{256, 250}, 330, 0, {0.16f + 0.5f * c.u, -0.02f}}, kBlue.Faded(0.9f), kIce, 3, loose, 0.8f);
    Mask(c, {kFace, 1650, 0, {0.02f, 0.06f}}, kPale, kWhite, {}, 2.4f, 0.7f);
    const float y = -0.12f + 1.1f * c.u;
    c.p.Bar(y, 0.5f, kSea.Faded(0.35f));
    Seam(c, y, kPink, 0.02f);
    c.s.dotted = 0.4f, c.s.lined = 0.45f, c.s.split = 0.004f + 0.008f * c.Jolt();
}
void Chevrons(Shot& c) {                      // the mask's edge is pulled out to a zigzag beside it
    Night(c);
    const View v{kFace, 1500, 0, {0.05f, 0.02f}};
    const Tear z{.zigzag = 0.17f, .cell = 0.17f, .fine = 0.012f, .seed = c.seed / 2};
    View g = v;
    g.place.x = -0.14f;
    c.p.Draw(Drawing::Mask, g, kSea.Times(1.2f), kIce, 2.2f, z, 0.8f);
    Mask(c, v, kPale, kWhite, {}, 2.4f, 0.7f);
    Worms(c, 0.30f, 0.5f, kWhite, 0.2f);
    c.s.dotted = 0.4f, c.s.lined = 0.4f, c.s.split = 0.005f;
}
void Dash(Shot& c) {                          // a man runs through
    c.p.Bar(-0.5f, 0.5f, kSea.Times(0.35f));
    c.p.Snow(-0.5f, 0.5f, kNone, kSea, Noise::Clouds, 0.4f, 4);
    MapGrid(c, 0.17f, {-c.u * 3, 0}, kIce.Faded(0.18f));
    const float x = -0.55f + c.x * 0.75f;
    for (int i = 3; i > 0; i--) Runner(c, x - 0.17f * float(i), 0.04f, 520, kNone, kBlue.Times(1.8f).Faded(0.9f), {.zigzag = 0.03f * float(i), .cell = 0.07f, .seed = i}, c.p.Tick() / 2 - i);
    Runner(c, x, 0.04f, 520, kPale, kWhite, {.bands = 0.05f, .count = 11, .seed = c.seed});
    Seam(c, 0.33f, kWhite);
    c.s.dotted = 0.35f, c.s.lined = 0.5f, c.s.split = 0.005f;
}
void Falling(Shot& c) {                       // 1.16: pictures run down and won't stop
    Night(c, kBlue, 0.8f);
    Mask(c, {kFace, 1500, 0, {0.14f, 0}}, kBlue.Times(1.15f), kWhite, {.zigzag = 0.03f, .cell = 0.2f, .seed = c.cut}, 2.6f, 0.2f);
    Ghosts(c, Drawing::Mask, {kFace, 1500, 0, {0.14f, 0}}, 0.05f);
    c.p.Bar(0.46f, 0.5f, kPale);
    Combs(c, 0.36f, 0.46f, kIce.Times(0.6f), 3);
    c.s.roll = 5.5f * c.u + 0.02f * c.Way(1);
    c.s.dotted = 0.4f, c.s.lined = 0.5f, c.s.split = 0.004f;
}
void Mirror(Shot& c) {                        // as in a kaleidoscope, lines only
    c.p.Bar(-0.5f, 0.5f, kNight);
    const Tear z{.zigzag = 0.035f, .cell = 0.09f, .seed = c.cut + c.seed / 3};
    for (const bool m : {false, true}) {
        const View v{{kEye.x - 60 - 260 * c.u, kEye.y + 120}, 420, 0, {m ? 0.62f : -0.40f, 0}, m};
        c.p.Draw(Drawing::Mask, v, kBlue.Times(1.2f), kWhite, 5, z, 0.3f);
    }
    c.p.Snow(-0.5f, 0.5f, kNone, kTeal.Faded(0.3f), Noise::Clouds, 0.5f, 5);
    c.s.split = 0.006f, c.s.dotted = 0.5f, c.s.lined = 0.4f;
}
void Pass(Shot& c) {                          // 1.58: a helicopter, the mask torn in front of it
    c.p.Bar(-0.5f, 0.5f, kSea.Times(0.55f));
    c.p.Snow(-0.5f, 0.5f, kNone, kSea.Times(1.4f), Noise::Clouds, 0.36f, 4, 0.6f, 1.6f);
    c.p.Draw(Drawing::Helicopter, {{256, 250}, 440, -0.10f, {0.62f - 3.2f * c.u, -0.06f}, true}, kNight, kIce, 2.2f, {.bands = 0.02f, .count = 14, .seed = c.seed});
    const Tear z{.zigzag = 0.10f, .cell = 0.12f, .bands = 0.10f, .fine = 0.02f, .seed = c.seed};
    Mask(c, {kFace, 1700, 0, {-0.20f, 0.10f}}, kPale, kWhite, z);
    Combs(c, 0.28f, 0.5f, kBlue.Times(1.3f), 2);
    c.s.dotted = 0.4f, c.s.lined = 0.5f, c.s.split = 0.007f;
}
void Town(Shot& c) {                          // 1.76: all at once still
    c.p.Bar(-0.5f, 0.5f, kSea.Times(0.45f));
    c.p.Light({0.42f, 0.16f}, {0.9f, 0.42f}, kTeal.Times(0.85f), 0.9f, 0.2f);
    c.p.Snow(-0.5f, 0.2f, kNone, kTeal.Faded(0.28f), Noise::Clouds, 0.45f, 3, 0.7f, 2.4f);
    const Colour dark = kNight.Times(0.8f);
    if (c.p.Wide() <= 1) {
        for (const float x : {-0.78f, 0.24f, 1.26f}) c.p.Draw(Drawing::Skyline, {{256, 420}, 500, 0, {x, 0.24f}}, dark, kNone);
    } else {
        // A wide picture has room for more of the town than was drawn. Its mosque stands there once; to both sides go on houses
        // and palms, no piece as large or the same way round as the one before
        c.p.Draw(Drawing::Skyline, {{256, 420}, 500, 0, {0.24f, 0.24f}}, dark, kNone);
        struct Piece { float from, to, size; bool mirror; };
        constexpr Piece pieces[] = {{326, 512, 640, true}, {0, 142, 430, false}, {326, 512, 470, false}, {0, 142, 590, true},
                                    {326, 460, 560, true}, {28, 142, 480, true}, {372, 512, 420, false}};
        for (const float way : {-1.f, 1.f}) {
            float at = 0.24f + way * 0.51f;
            for (int i = way < 0 ? 0 : 3; at * way < c.p.Wide() + 0.3f; i++) {
                const Piece& q = pieces[i % int(std::size(pieces))];
                const float wide = (q.to - q.from) / q.size;
                c.p.Draw(Drawing::Skyline, {{0.5f * (q.from + q.to), 420}, q.size, 0, {at + way * 0.5f * wide, 0.24f}, q.mirror, q.from, q.to}, dark, kNone);
                at += way * (wide - 0.004f);
            }
        }
    }
    c.p.Bar(0.255f, 0.5f, kNight.Times(0.8f));
    c.p.Snow(-0.5f, 0.5f, kNone, kIce.Faded(0.16f), Noise::Fine, 0.5f, 3);
    if (c.u > 0.12f) Seam(c, -0.3f + 4 * (c.u - 0.12f), kWhite);
    c.s.dotted = 0.5f, c.s.lined = 0.6f, c.s.dots = 150;
    if (c.u > 0.10f) c.s.tear = {.bands = 0.09f, .count = 6, .seed = c.seed};
}
void TownTorn(Shot& c) {
    Town(c);
    Mask(c, {kFace, 1250, 0, {0.18f, 0.05f}}, kNone, kWhite, {.zigzag = 0.12f, .cell = 0.14f, .seed = c.seed}, 2.6f);
    c.s.tear = {.zigzag = 0.03f, .cell = 0.25f, .bands = 0.12f, .count = 8, .seed = c.seed};
    c.s.swap = 0.25f, c.s.swapSeed = c.seed;
}
void Loud(Shot& c) {                          // 2.04: white on black, the lines all over the place
    c.p.Bar(-0.5f, 0.5f, kBlack);
    c.p.Snow(-0.5f, 0.5f, kNone, kBlue, Noise::Worms, 0.60f, 9, 0.6f, 1);
    const float calm = Ease(0.03f, 0.16f, c.u);
    const Tear z{.zigzag = Mix(0.40f, 0.16f, calm), .cell = 0.19f, .comb = 0.004f, .fine = 0.03f, .seed = c.cut};
    const View v{{480, 520}, 1080, 0, {0.02f, 0}};
    Ghosts(c, Drawing::Mask, v, 0.10f, z, 3);
    Mask(c, v, kWhite.Times(0.8f), kNone, z, 0, 0.12f);
    c.s.split = 0.012f, c.s.dotted = 0.3f, c.s.lined = 0.4f;
}
void Embers(Shot& c) {                        // 2.24: next to nothing
    c.p.Bar(-0.5f, 0.5f, kNight.Times(0.7f));
    c.p.Snow(-0.5f, 0.5f, kNone, kSea.Faded(0.8f), Noise::Clouds, 0.5f, 3, 0.4f, 1.2f);
    c.p.Draw(Drawing::Mask, {{480, 520}, 1080}, kNone, kBlue.Times(0.8f), 1.6f, {.zigzag = 0.08f, .cell = 0.2f, .seed = 4});
    c.s.dotted = 0.5f, c.s.lined = 0.6f;
}
void Ripples(Shot& c) {                       // big rings of zigzag, seen from the side
    c.p.Bar(-0.5f, 0.5f, kNight);
    const Tear z{.zigzag = 0.26f, .cell = 0.24f, .fine = 0.02f, .seed = c.cut + c.seed / 2};
    for (int i = 0; i < 4; i++)
        c.p.Draw(Drawing::Silhouette, {kFace, 1500 - 260 * float(i), 0, {0.45f, -0.05f}}, kNone, i & 1 ? kIce.Times(0.7f) : kWhite, 2.5f, z);
    c.p.Snow(-0.5f, 0.0f, kNone, kGrey.Times(1.6f), Noise::Worms, 0.5f, 10, 0.4f, 1.6f);
    c.s.dotted = 0.4f, c.s.lined = 0.4f, c.s.split = 0.008f;
}
void Burnt(Shot& c) {                         // 2.42: the lower half burns out, a seam rides through
    Night(c, kBlue);
    const float y = 0.10f + 0.25f * c.u;
    c.p.Bar(y, 0.5f, kWhite.Times(0.62f));
    const View v{{500, 470}, 1000, 0, {-0.05f, 0}};
    const Tear z{.bands = 0.10f * c.Jolt(0.08f), .count = 13, .fine = 0.012f, .seed = c.seed};
    c.p.Draw(Drawing::Mask, v, kPale.Times(1.2f), kWhite, 3, z, 0.4f);
    Combs(c, y, 0.5f, kBlue.Times(0.9f).Faded(0.8f), 3);
    Seam(c, y, kPink, 0.03f);
    c.s.swap = 0.16f * c.Jolt(0.06f), c.s.swapSeed = c.seed;
    c.s.dotted = 0.35f, c.s.lined = 0.35f, c.s.split = 0.007f;
}
void Lost(Shot& c) {                          // 2.57: only snow, something small in it
    c.p.Bar(-0.5f, 0.5f, kDeep);
    Worms(c, -0.5f, 0.5f, kBlue.Times(1.9f), 0.5f);
    Worms(c, -0.5f, 0.5f, kWhite, 0.07f);
    Mask(c, {kFace, 2600, 0, {0.20f - 0.6f * c.u, -0.04f}}, kNight, kWhite, {.zigzag = 0.015f, .cell = 0.04f, .seed = c.seed}, 2);
    c.p.Bar(-0.31f, -0.26f, kNight);
    c.s.tear = {.lean = 0.35f * c.Way(4), .from = -0.5f, .to = 0.5f};
    c.s.dotted = 0.3f, c.s.lined = 0.3f, c.s.split = 0.004f;
}
void Charge(Shot& c) {                        // 2.73: the runner near, all his steps at once
    c.p.Bar(-0.5f, 0.5f, kNight);
    c.p.Draw(Drawing::Map, {{120 + 700 * c.u, 200}, 330}, kNone, kBlue.Times(1.5f), 1.8f, {.zigzag = 0.02f, .cell = 0.1f, .seed = c.seed});
    for (int i = 4; i > 0; i--)
        Runner(c, 0.18f - 0.24f * float(i) + 1.5f * c.u, 0.10f, 330, kDeep.Faded(0.5f), i & 1 ? kIce.Times(0.5f) : kBlue.Times(1.7f), {.fine = 0.02f, .seed = i + c.seed}, c.p.Tick() / 2 - i);
    Runner(c, 0.18f + 1.5f * c.u, 0.10f, 330, kBlue.Times(1.2f), kWhite, {.zigzag = 0.02f, .cell = 0.09f, .bands = 0.05f, .seed = c.seed});
    c.s.split = 0.007f, c.s.dotted = 0.35f, c.s.lined = 0.45f;
}
void Swapped(Shot& c) {                       // 2.91: pale, and cut into slices that lie in the wrong order
    c.p.Bar(-0.5f, 0.5f, kSea);
    c.p.Snow(-0.5f, 0.5f, kNone, kTeal, Noise::Clouds, 0.36f, 3);
    const View v{{490, 500}, 980};
    Mask(c, v, kPale, kWhite, {.comb = 0.003f}, 3, 0.5f);
    Ghosts(c, Drawing::Mask, v, 0.06f, {}, 3);
    const int turn = c.cut + (c.u > 0.085f);
    c.s.swap = 0.42f, c.s.swapCount = 6, c.s.swapSeed = turn;
    c.s.tear = {.bands = 0.26f, .count = 6, .fine = 0.012f, .seed = turn};
    c.s.split = 0.010f, c.s.dotted = 0.3f, c.s.lined = 0.35f;
}
void Quiet(Shot& c) {                         // 3.08: small, far, slow
    c.p.Bar(-0.5f, 0.5f, kNight);
    c.p.Snow(-0.5f, 0.5f, kNone, kBlue.Faded(0.7f), Noise::Clouds, 0.42f, 2.5f);
    c.p.Snow(-0.5f, 0.5f, kNone, kIce, Noise::Grain, 0.985f, 40, 0.5f, 0.5f);
    Mask(c, {kFace, 2700, 0, {-0.16f, 0.03f}}, kPale, kWhite, {}, 2, 0.1f);
    c.s.roll = 0.10f * c.u, c.s.dotted = 0.4f, c.s.lined = 0.5f;
}
void Near(Shot& c) {                          // 3.26: the eye, sharp and still
    c.p.Bar(-0.5f, 0.5f, kNight);
    c.p.Snow(-0.5f, 0.5f, kNone, kBlue.Faded(0.8f), Noise::Clouds, 0.4f, 3);
    Mask(c, {{kEye.x - 60 * c.u, kEye.y}, 430, 0, {0.10f, 0}}, kBlue.Times(1.1f), kWhite, {.bands = 0.12f * c.Jolt(0.02f), .seed = c.seed}, 5, 0.25f);
    c.p.Draw(Drawing::Soldier, {{430, 340}, 1500, 0, {0.10f, 0}}, kIce.Times(0.25f).Faded(0.8f), kNone);       // who is in it already
    c.s.dotted = 0.45f, c.s.lined = 0.4f;
}
void Blades(Shot& c) {                        // rotor blades sweep over it
    Near(c);
    Rotor(c, {0.30f, -0.18f}, 760, c.u * 4.1f, kBlue.Times(1.1f));
    c.s.tear = {.zigzag = 0.05f, .cell = 0.12f, .seed = c.seed};
    c.s.split = 0.008f;
}
void Column(Shot& c) {                        // 3.53: a whole row of them runs up
    Night(c, kBlue, 0.7f);
    const int each = std::max(2, int(std::ceil((c.p.Wide() + 0.2f) / 0.44f)));
    for (int i = -each; i <= each; i++) {
        const float x = float(i) * 0.44f, y = 0.16f * float(i & 1);
        Mask(c, {kFace, 2150, 0, {x, y - 0.27f}}, kBlue.Times(1.3f), kWhite, {.zigzag = 0.02f, .cell = 0.08f, .seed = c.seed + i}, 2.2f, 0.2f);
        Mask(c, {kFace, 2150, 0, {x, y + 0.27f}}, kNone, i & 1 ? kPink : kIce, {}, 2.2f);
    }
    c.s.roll = -7.0f * c.u, c.s.stretch = 1 + 0.35f * c.Way(2);
    c.s.dotted = 0.35f, c.s.lined = 0.4f, c.s.split = 0.005f;
}
void False(Shot& c) {                         // 3.69: the filter in the wrong colours
    c.p.Bar(-0.5f, 0.5f, kNight);
    c.p.Snow(-0.5f, 0.5f, kNone, kOrange.Times(0.22f), Noise::Clouds, 0.52f, 14, 0.6f, 1.6f);
    c.p.Snow(-0.5f, 0.5f, kNone, kTeal.Times(0.55f), Noise::Clouds, 0.60f, 14, 0.8f, 1.2f);
    const Tear z{.zigzag = 0.07f, .cell = 0.15f, .fine = 0.012f, .seed = c.seed / 2};
    c.p.Draw(Drawing::Mask, {{kFilter.x - 40, kFilter.y - 30}, 430, 0.1f}, kSea.Times(1.3f), kOrange, 5, z, 0.7f);
    c.p.Draw(Drawing::Mask, {{kFilter.x - 20, kFilter.y - 26}, 430, 0.1f}, kNone, kIce, 2.5f, z, 0, true);
    c.s.dotted = 0.5f, c.s.lined = 0.4f, c.s.split = 0.006f, c.s.dots = 135;
}
void Screech(Shot& c) {                       // 3.82: pulled apart as far as it goes, red and blue beside it
    c.p.Bar(-0.5f, 0.5f, kNight);
    Worms(c, -0.5f, 0.5f, kBlue.Times(1.4f), 0.3f);
    const Tear z{.zigzag = 0.42f, .cell = 0.19f, .fine = 0.02f, .seed = c.seed / 2};
    const View v{{500, 520}, 1020, 0, {0, 0}};
    c.p.Draw(Drawing::Mask, {v.at, v.size * 0.97f, 0, {-0.06f, 0}}, {0.55f, 0.06f, 0.10f, 0.35f}, {0.95f, 0.20f, 0.24f}, 2.6f, z, 0.5f, true);
    c.p.Draw(Drawing::Mask, v, kPale.Times(1.1f), kWhite, 3, z, 0.4f);
    c.s.tear = {.fine = 0.02f, .seed = c.seed};
    c.s.split = 0.013f, c.s.dotted = 0.3f, c.s.lined = 0.4f;
}
void Knot(Shot& c) {                          // the same squeezed flat
    Screech(c);
    c.s.stretch = 2.3f, c.s.roll = 0.3f * c.Way(6);
    Seam(c, 0.0f, kWhite);
}
void White(Shot& c) {                         // 4.08: the big one, dark on light
    c.p.Bar(-0.5f, 0.5f, kWhite.Times(0.58f));
    c.p.Snow(-0.5f, 0.5f, kNone, kIce.Times(0.5f), Noise::Clouds, 0.45f, 6);
    const Tear z{.zigzag = 0.13f * c.Jolt(0.035f) + 0.012f, .cell = 0.13f, .fine = 0.02f, .seed = c.cut};
    c.p.Draw(Drawing::Mask, {{560, 400}, 640, 0, {0.05f, 0}}, kDeep.Times(0.8f), kNone, 0, z, 0.2f);
    c.p.Draw(Drawing::Mask, {{560, 400}, 620, 0, {0.01f, 0.01f}}, kNone, kPink, 3, z);
    c.p.Bar(0.36f, 0.40f, kNight);
    Seam(c, 0.40f, kWhite, 0.02f);
    c.s.split = 0.008f, c.s.dotted = 0.25f, c.s.lined = 0.3f;
}
void Storm(Shot& c) {                         // 4.24: snow, leaning, a helmet in it
    c.p.Bar(-0.5f, 0.5f, kDeep.Times(0.8f));
    Worms(c, -0.5f, 0.5f, kBlue.Times(1.7f), 0.45f);
    c.p.Draw(Drawing::Helmet, {{256, 256}, 600, 0, {-0.10f, 0}}, kNight, kWhite, 2.6f, {.zigzag = 0.05f, .cell = 0.11f, .fine = 0.02f, .seed = c.seed}, 0);
    Worms(c, -0.5f, 0.5f, kWhite, 0.08f);
    c.s.tear = {.lean = 0.5f + 0.2f * c.Way(3)};
    c.s.dotted = 0.3f, c.s.lined = 0.3f, c.s.split = 0.005f;
}
void Chart(Shot& c) {                         // the map, a place marked on it
    c.p.Bar(-0.5f, 0.5f, kNight.Times(1.5f));
    c.p.Draw(Drawing::Map, {{260 + 900 * c.u, 180 - 300 * c.u}, 240, 0.1f}, kNone, kTeal.Times(2.2f), 2.2f);
    MapGrid(c, 0.19f, {-3.4f * c.u, 1.2f * c.u}, kIce.Faded(0.35f));
    const Point m{0.22f, -0.05f};
    const float r = 0.13f + 0.5f * c.Jolt(0.03f), w = 0.004f;
    for (const float sx : {-1.f, 1.f})
        for (const float sy : {-1.f, 1.f}) {
            const float x = m.x + sx * r, y = m.y + sy * r;
            c.p.Box(std::min(x, x - sx * 0.05f), y - w / 2, std::max(x, x - sx * 0.05f), y + w / 2, kOrange);
            c.p.Box(x - w / 2, std::min(y, y - sy * 0.05f), x + w / 2, std::max(y, y - sy * 0.05f), kOrange);
        }
    Mask(c, {kFace, 5200, 0, m}, kOrange, kNone, {}, 0, 0);
    c.s.dotted = 0.45f, c.s.lined = 0.5f, c.s.tear = {.bands = 0.03f, .count = 12, .seed = c.seed}, c.s.split = 0.004f;
}
void PlateLost(Shot& c) {                     // 4.44: the plate for the first time, and it won't hold
    Night(c, kBlue, 0.8f);
    const Tear z{.zigzag = 0.06f, .cell = 0.22f, .bands = 0.05f, .fine = 0.008f, .seed = c.seed / 2};
    View v{{480, 720}, 1900, 0, {0.10f, 0}};
    Plate(c, v, kPale.Times(1.25f), z);
    v.place = {-0.12f, 0.08f}, v.size = 1750;
    c.p.Draw(Drawing::Pandemic, v, kNone, kWhite, 2.4f, z);
    c.p.Draw(Drawing::Mask, v, kNone, kWhite, 2.4f, z);
    c.s.roll = -3.4f * c.u, c.s.dotted = 0.35f, c.s.lined = 0.45f, c.s.split = 0.006f;
}
void Side(Shot& c) {                          // 4.61: filter and runner, one on top of the other
    c.p.Bar(-0.5f, 0.5f, kSea.Times(0.6f));
    Mask(c, {{kFilter.x + 160 * c.u, kFilter.y}, 470, -0.12f, {0.25f, 0}}, kSea.Times(1.2f), kIce, {.bands = 0.09f, .count = 8, .seed = c.seed}, 4);
    Runner(c, -0.75f + 5.0f * c.u, 0.02f, 430, kNight, kWhite, {.zigzag = 0.04f, .cell = 0.13f, .seed = c.seed});
    Combs(c, -0.5f, -0.36f, kBlue.Times(1.4f), 2);
    Seam(c, -0.36f, kWhite);
    c.s.dotted = 0.4f, c.s.lined = 0.45f, c.s.split = 0.007f, c.s.stretch = 0.8f;
}
void Torn(Shot& c) {                          // 4.84: light again, every band somewhere else
    c.p.Bar(-0.5f, 0.5f, kSea.Times(0.8f));
    const View v{{500, 500}, 900, 0, {-0.42f, 0}};
    const Tear z{.bands = 0.30f * (0.35f + 0.65f * c.Jolt(0.1f)), .count = 16, .comb = 0.005f, .fine = 0.02f, .seed = c.cut};
    Mask(c, v, kIce.Times(0.5f), kWhite, z, 2, 0.3f);
    Ghosts(c, Drawing::Mask, v, 0.13f, z, 3);
    Combs(c, -0.31f, -0.12f, kNight, 2);
    Combs(c, 0.18f, 0.27f, kNight, 2);
    c.s.split = 0.014f, c.s.dotted = 0.3f, c.s.lined = 0.35f;
}
void Dots(Shot& c) {                          // 5.00: so near that only dots are left
    c.p.Bar(-0.5f, 0.5f, kDeep.Times(1.4f));
    Mask(c, {{kSmallEye.x + 40 * c.u, kSmallEye.y + 10}, 190, 0.3f}, kBlue.Times(1.3f), kIce, {}, 9, 0.3f);
    c.p.Light({0.5f, -0.1f}, {0.5f, 0.8f}, kTeal, 0.4f, 0.1f);
    c.s.coarse = 1, c.s.dots = 58, c.s.dotted = 0.95f, c.s.lined = 0.8f;
}
void TownFlyer(Shot& c) {                     // the town once more, the helicopter over it
    Town(c);
    c.p.Draw(Drawing::Helicopter, {{256, 250}, 1250, -0.12f, {-0.55f + 4.5f * c.u, -0.18f}}, kNight.Times(0.6f), kNone);
    c.s.tear = {.fine = 0.006f, .seed = c.seed}, c.s.swap = 0;
}
void Hush(Shot& c) {                          // 5.20
    c.p.Bar(-0.5f, 0.5f, kNight.Times(0.6f));
    c.p.Draw(Drawing::Mask, {kFace, 1900}, kNone, kBlue.Times(1.5f), 1.6f, {.fine = 0.003f, .seed = c.seed});
    c.p.Snow(-0.5f, 0.5f, kNone, kIce, Noise::Grain, 0.99f, 40, 0.4f, 0.4f);
    const float y = -0.42f + 1.9f * c.u;
    c.p.Bar(y, y + 0.05f, kBlue.Faded(0.5f));
    c.s.dotted = 0.4f, c.s.lined = 0.55f;
}
void Homing(Shot& c) {                        // 5.46: the plate; it finds its place and its colour
    // It locks in two jerks and stands still between them; only the colour comes evenly
    const float even = Ease(0.10f, 0.24f, c.u), calm = c.u < 0.08f ? 0 : c.u < 0.16f ? 0.65f : 1;
    Night(c, kBlue, 1 - 0.6f * calm);
    const View v{{480, 720.5f}, Mix(1650, 2049, calm), 0, {0.05f * (1 - calm) * c.Way(1), 0}};
    const Colour light{Mix(0.05f, 0.60f, even), Mix(0.085f, 0.30f, even), Mix(0.34f, 0.012f, even)};
    const float w = 1 - calm;
    const Tear z{.zigzag = 0.20f * w, .cell = 0.21f, .seed = c.cut};
    for (int i = 2; i > 0; i--) {
        View g = v;
        g.place.x += 0.16f * w * (i == 1 ? -1.f : 1.f) + 0.004f, g.size *= 1 - 0.08f * float(i) * w;
        c.p.Draw(Drawing::Mask, g, kNone, i == 1 ? kBlue.Times(2) : kPink.Times(0.6f), 3.0f, z);
        c.p.Draw(Drawing::Pandemic, g, kNone, i == 1 ? kBlue.Times(2) : kPink.Times(0.6f), 3.0f, z);
    }
    Plate(c, v, light, z, 0.2f * w);
    if (c.u < 0.14f) Seam(c, 0.45f - 2.2f * c.u, kWhite);
    c.s.dotted = 0.4f, c.s.lined = 0.45f, c.s.split = 0.002f + 0.010f * w;
}

// `most`: so much light a place may have on the whole. All but the loud ones stay under the change that counts as a flash.
constexpr struct { float from; Scene draw; float most = 0.060f; } kShots[] = {
    {0.18f, Wake, 0.10f}, {0.44f, Sleeve}, {0.60f, Dark}, {0.72f, Rise}, {0.82f, Giant}, {0.94f, Chevrons}, {1.03f, Dash}, {1.16f, Falling},
    {1.38f, Mirror}, {1.58f, Pass}, {1.76f, Town}, {1.93f, TownTorn}, {2.04f, Loud, 0.60f}, {2.24f, Embers}, {2.33f, Ripples}, {2.42f, Burnt, 0.45f},
    {2.57f, Lost}, {2.73f, Charge}, {2.91f, Swapped}, {3.08f, Quiet}, {3.26f, Near}, {3.41f, Blades}, {3.53f, Column}, {3.69f, False},
    {3.82f, Screech}, {3.98f, Knot}, {4.08f, White, 0.60f}, {4.24f, Storm, 0.045f}, {4.35f, Chart, 0.045f}, {4.44f, PlateLost, 0.045f}, {4.61f, Side, 0.040f}, {4.75f, Chevrons, 0.035f},
    {4.84f, Torn, 0.30f}, {5.00f, Dots, 0.045f}, {5.11f, TownFlyer, 0.045f}, {5.20f, Hush, 0.045f}, {5.38f, Ripples, 0.045f}, {5.46f, Homing, 0.40f}, {kFall, nullptr}};

// The picture falls into a line, and the line's ends run round the plate's frame
void Fall(Painter& p, float t) {
    const float u = t - kFall;
    const Colour warm{1.0f, 0.70f}, cold{0.70f, 0.88f, 1.0f}, hot{1.0f, 0.9f};
    constexpr float hx = 480 / 2049.f, hy = 720.5f / 2049.f;
    const float open = std::exp(-u / 0.022f), wide = Mix(1.1f * std::max(1.f, p.Wide()), hx, OutCubic(u / 0.16f));
    const float fade = 1 - Ease(0.16f, 0.30f, u);
    if (fade > 0) p.LightLine({-wide, 0}, {wide, 0}, 0.007f + 0.09f * open, cold.Times(1.7f * fade), cold.Times(1.7f * fade), 0.5f, 1);
    if (u < 0.12f) return;
    const float go = Clamp01((u - 0.12f) / 0.32f), run = 1200.5f * go * go * (1.6f - 0.6f * go), even = Ease(0.40f, 0.46f, u);
    const auto at = [&](float s) { return s < 720.5f ? Point{hx, s / 2049} : Point{hx - (s - 720.5f) / 2049, hy}; };
    constexpr int kParts = 24;
    for (int i = 0; i < kParts; i++) {
        const float a = 1200.5f * float(i) / kParts, b = std::min(1200.5f * float(i + 1) / kParts, run);
        if (a >= run) break;
        const auto light = [&](float s) { return warm.Times(1.9f * Mix(0.35f + 0.65f * std::exp(-(run - s) / 260), 1, even)); };
        Point c = at(a), d = at(b);
        if (a < 720.5f && b > 720.5f) d = {hx, hy};
        for (const float sx : {-1.f, 1.f})
            for (const float sy : {-1.f, 1.f}) p.LightLine({c.x * sx, c.y * sy}, {d.x * sx, d.y * sy}, 0.010f, light(a), light(b), 0.35f, 1);
    }
    const Point h = at(std::min(run, 1200.5f));
    const float heads = 1 - Ease(0.43f, 0.47f, u);
    for (const float sx : {-1.f, 1.f})
        for (const float sy : {-1.f, 1.f}) p.Light({h.x * sx, h.y * sy}, {0.05f}, hot.Times(1.6f * heads), 0.25f, 1.6f);
}

}  // namespace

void DrawSignal(Painter& p, Screen& screen) {
    const float t = p.Time();
    if (t >= kFall) return Fall(p, t);
    int i = 0;
    while (t >= kShots[i + 1].from) i++;
    Shot shot{p, screen, t - kShots[i].from, (t - kShots[i].from) / (kShots[i + 1].from - kShots[i].from), p.Tick(), i};
    kShots[i].draw(shot);
    screen.most = kShots[i].most * p.Tame(0.80f);
    const Scene still[] = {Wake, Sleeve, Dark, Quiet, Hush, Dots, Embers, White, Loud, Burnt, Torn};
    if (std::find(std::begin(still), std::end(still), kShots[i].draw) != std::end(still)) return;
    // Every cut comes in badly: the picture is thrown up or down, leans, and finds its hold within three pictures
    const float bad = std::max(0.f, 1 - shot.u / 0.10f);
    if (bad <= 0) return;
    screen.roll += (Chance(i, 7) > 0.5f ? 1.f : -1.f) * (0.10f + 0.28f * Chance(i, 8)) * bad * bad;
    screen.tear.lean += (Chance(i, 9) - 0.5f) * 1.6f * bad * bad;
    if (screen.tear.zigzag == 0) screen.tear.zigzag = 0.10f * bad * bad, screen.tear.cell = 0.16f, screen.tear.seed += i;
    screen.split += 0.010f * bad;
}

// What comes back for a moment when the plate breaks: over the plate, which stays
void DrawEcho(Painter& p, Screen& screen) {
    const float t = p.Time(), u = t - kBreak;
    if (u < 0 || u >= 0.40f) return;
    Shot c{p, screen, u, u / 0.4f, p.Tick(), 40};
    const float strong = 0.75f * p.Tame(0.8f) * (u < 0.18f ? std::exp(-u / 0.09f) : 0.8f * std::exp(-(u - 0.18f) / 0.07f));
    if (p.Set().small && u > 0.18f && strong < 0.08f) return;                   // hardly to be seen any more
    const Tear z{.zigzag = 0.24f, .cell = 0.18f, .fine = 0.02f, .seed = c.seed};
    p.Draw(Drawing::Mask, {{500, 520}, 900, 0, {-0.48f, 0}}, kBlue.Faded(0.7f * strong), kWhite.Faded(strong), 3, z, 0.5f);
    if (u > 0.18f) Runner(c, 0.62f - 1.2f * (u - 0.18f), 0.05f, 480, kSea.Faded(strong), kIce.Faded(strong), {.zigzag = 0.05f, .cell = 0.1f, .seed = c.seed}, -1, true);
    else p.Draw(Drawing::Helmet, {{256, 256}, 520, 0, {0.60f, 0}}, kNone, kIce.Faded(strong), 2.6f, z);
    p.Snow(-0.5f, 0.5f, kNone, kPale.Faded(0.8f * strong), Noise::Worms, 0.74f, 12, 0.4f, 1.6f);
    const float y = -0.3f + 0.7f * Chance(c.seed, 8);
    Seam(c, y, kWhite.Faded(strong), 0.015f);
}

// The end as the sound has it: the bad signal is back, at first only behind the badge. It grows lighter from picture to picture
// and never goes dark between them, so all of it is one flash.
void DrawBehind(Painter& p, Screen& screen) {
    const float t = p.Time(), u = t - kNoise;
    Shot c{p, screen, u, u / (kGlare - kNoise), p.Tick(), 41};
    constexpr Colour fog{0.050f, 0.056f, 0.100f}, pale{0.105f, 0.115f, 0.190f}, dim{0.016f, 0.021f, 0.040f};
    const View large{{440, 400}, 1050, 0, {0.05f, -0.28f}};
    if (t >= kGlare) {                                                         // daylight, and what lies on the ground in it
        constexpr Colour night{0.030f, 0.060f, 0.30f};
        const Colour day{0.42f, 0.52f, 0.80f, 0.16f};
        if (p.Set().small) {                                                   // the same without a layer over the other
            const auto layers = [&](int count) {
                const float a = 1 - std::pow(1 - day.a, float(count));
                const auto over = [a](float low, float high) { const float v = Mix(std::sqrt(low), std::sqrt(high), a); return v * v; };
                return Colour{over(night.r, day.r), over(night.g, day.g), over(night.b, day.b)};
            };
            for (int i = 0; i < 12; i++) p.Bar(i ? 0.002f + 0.018f * float(i) : -0.5f, 0.02f + 0.018f * float(i), layers(12 - i));
            p.Bar(0.218f, 0.5f, night);
        } else {
            p.Bar(-0.5f, 0.5f, night);
            for (int i = 0; i < 12; i++) p.Bar(-0.5f, 0.02f + 0.018f * float(i), day);
        }
        p.Draw(Drawing::Soldier, {{430, 340}, 1300, 0.9f, {-0.42f, 0.36f}}, Colour{0.24f, 0.30f, 0.66f}, kIce.Times(0.5f), 2.5f, {.fine = 0.01f, .seed = c.seed});
        Combs(c, -0.5f, 0.5f, Colour{0.01f, 0.02f, 0.10f, 0.25f});
        return;
    }
    switch (int(u * 30)) {
    case 0: case 1: {                                                          // a picture runs through, its foot is a light bar
        const float y = 0.02f - 2.4f * u;
        p.Bar(-0.5f, 0.5f, fog.Faded(0.85f));
        p.Draw(Drawing::Soldier, {large.at, large.size, 0, {0.05f, y - 0.36f}}, pale, kNone, 2, {.bands = 0.03f, .count = 9, .seed = c.seed});
        p.Bar(y - 0.02f, y + 0.05f, dim.Faded(0.9f));
        p.Bar(y + 0.05f, 0.5f, pale.Faded(0.75f));
        Seam(c, y + 0.05f, kIce.Times(0.5f));
        break;
    }
    case 2:
        p.Bar(-0.5f, 0.5f, dim.Faded(0.6f));
        p.Snow(-0.5f, 0.5f, kNone, pale.Times(1.5f), Noise::Fine, 0.42f, 3);
        p.Snow(-0.5f, 0.5f, kNone, fog, Noise::Clouds, 0.4f, 2);
        break;
    default:                                                                   // someone behind the snow
        p.Bar(-0.5f, 0.5f, fog.Faded(0.8f));
        p.Draw(Drawing::Soldier, {{430, 340}, 780, -0.35f, {-0.40f, -0.12f}}, pale, kNone, 2, {.zigzag = 0.05f, .cell = 0.2f, .seed = c.seed});
        p.Draw(Drawing::Helmet, {{256, 256}, 620, 0.2f, {0.56f, 0.10f}}, pale.Times(0.8f), kNone, 2, {.bands = 0.04f, .count = 7, .seed = c.seed});
        p.Snow(-0.5f, 0.5f, kNone, pale, Noise::Fine, u < 0.13f ? 0.45f : 0.6f, 3);
    }
}

void DrawHeads(Painter& p, Screen& screen) {
    const float t = p.Time(), u = t - kHeads;
    const int k = std::min(int(u * 20), 2);                                    // three pictures
    Shot c{p, screen, u, u / (kSilence - kHeads), p.Tick(), 44 + k};
    constexpr Colour light{0.78f, 0.86f, 1.15f}, milk{0.26f, 0.30f, 0.52f};
    p.Bar(-0.5f, 0.5f, Colour{0.002f, 0.012f, 0.05f});
    if (k < 2) {                                                               // wavy lines all around him
        const float top = k ? -0.22f : -0.5f, bottom = k ? 0.5f : 0.12f;
        p.Bar(top, bottom, Colour{0.03f, 0.04f, 0.16f});
        Worms(c, top, bottom, Colour{0.24f, 0.26f, 0.34f}, 0.5f);
    }
    const View v[] = {{{470, 270}, 640, 0, {0.10f, 0.05f}}, {{470, 270}, 520, 0, {0.02f, -0.07f}}, {{470, 270}, 580, 0, {0.06f, 0.00f}}};
    const Tear z{.zigzag = 0.02f, .cell = 0.12f, .bands = 0.05f, .count = 8, .fine = 0.006f, .seed = c.seed};
    if (k != 1) {                                                              // his double, half a picture higher
        View g = v[k];
        g.place.y -= 0.42f, g.place.x -= 0.16f;
        p.Draw(Drawing::Soldier, g, milk, kNone, 2, z);
    }
    p.Draw(Drawing::Soldier, v[k], light, kWhite, 3, z, 0.2f);
    const float y = (k == 0 ? 0.20f : k == 1 ? 0.04f : -0.14f);
    p.Bar(y, y + 0.07f, Colour{0.10f, 0.85f, 1.05f, 0.17f});                   // the colours have lost their lines
    p.Bar(y + 0.09f, y + 0.15f, Colour{1.0f, 0.30f, 0.62f, 0.15f});
    Combs(c, -0.5f, 0.5f, Colour{0.01f, 0.02f, 0.12f, 0.35f});
    screen.most = 0.60f, screen.dotted = 0.45f, screen.lined = 0.45f, screen.split = 0.008f, screen.corners = 0.35f;
    screen.tear = {.wave = 0.006f, .comb = 0.003f, .seed = c.seed};
}

}  // namespace fsw::intro
