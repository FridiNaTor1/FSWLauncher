#include "intro/film.h"

#include <algorithm>
#include <cstring>
#include <tuple>

#include "intro/data/film_places.h"
#include "intro/film_kinds.h"
#include "intro/film_times.h"
#include "intro/painter.h"
#include "platform/vita_formats.h"

#ifdef __vita__
#include "film_programs.h"                    // gxm/film.fswp (tools/intro/vita.py)
#else
static const uint32_t s_Vertex[] = {
#include "film.vert.inc"
};
static const uint32_t s_Fragment[] = {
#include "film.frag.inc"
};
#endif

namespace fsw::intro {
using namespace gpu;

namespace {
struct Source { int picture, channel; float x, y, step, width, height; };
Source SourceOf(Drawing d) {
    const auto words = [](int channel, const Place& p) { return Source{3, channel, p.x, p.y, p.step, 1024, 512}; };
    switch (d) {
    case Drawing::Mask: return {0, 0, -32, -17, 1, 1024, 1024};
    case Drawing::Soldier: return {0, 1, -32, -17, 1, 1024, 1024};
    case Drawing::Silhouette: return {0, 2, -32, -17, 1, 1024, 1024};
    case Drawing::Rotor: return {0, 3, 0, 0, 1, 1024, 1024};
    case Drawing::Pandemic: return words(0, kPandemic);
    case Drawing::Warrior: return words(1, kWarrior);
    case Drawing::Spy: return words(2, kSpy);
    case Drawing::Powered: return words(3, kPowered);
    case Drawing::Helmet: return {2, 0, 0, 0, 1, 512, 512};
    case Drawing::Helicopter: return {2, 1, 0, 0, 1, 512, 512};
    case Drawing::Skyline: return {2, 2, 0, 0, 1, 512, 512};
    case Drawing::Map: return {2, 3, 0, 0, 1, 512, 512};
    default: return {1, int(d) - int(Drawing::Runner0), 0, 0, 1, 512, 512};
    }
}
constexpr float kSteps = 16 * 255 / 127.f;    // units from a texture's 0 to 1 (textures.py: RANGE)

uint32_t Key(bool wrap) {
    Sampler s;
    s.u = s.v = s.w = wrap ? Address::Wrap : Address::Clamp;
    s.mip = Filter::None;
    return s.Key();
}
}  // namespace

uint32_t Colour::Stored() const {
    const auto byte = [](float light) { return uint32_t(std::sqrt(Clamp01(light * 0.5f)) * 255 + 0.5f); };
    return byte(r) | byte(g) << 8 | byte(b) << 16 | uint32_t(Clamp01(a) * 255 + 0.5f) << 24;
}

float Tear::At(float y, int row, float lineY) const {
    if (lineY < from || lineY > to) return 0;
    float d = lean * y;
    if (zigzag != 0) {
        const auto corner = [&](int i) { return (i & 1 ? 1.f : -1.f) * (0.15f + 0.85f * Chance(i, seed)); };
        // two sizes of teeth: big ones, and small ones on their flanks
        for (const auto& [size, share] : {std::pair{cell, 1.f}, std::pair{cell * 0.23f, 0.22f}}) {
            const float v = y / size + 100;
            const int i = int(v);
            d += zigzag * share * Mix(corner(i), corner(i + 1), v - float(i));
        }
    }
    if (wave != 0) d += wave * std::sin(y * 11 + float(seed)) * std::sin(y * 4.3f - float(seed) * 0.7f);
    if (bands != 0) {
        const int band = int((lineY + 1 + 0.1f * Chance(seed, 3)) * float(count) + 1.3f * std::sin(lineY * 9 + float(seed)));
        if (Chance(band, seed + 17) > 0.45f) d += bands * (Chance(band, seed + 29) - 0.5f) * 2;
    }
    if (comb != 0) d += row & 1 ? comb : -comb;
    if (fine != 0) d += fine * (Chance(row, seed + 5) - 0.5f);
    return d;
}

Pixels MakeNoise() {
    constexpr int n = 512;
    std::vector<uint8_t> out(size_t(n) * n * 4);
    const auto field = [](int cx, int cy, int seed) {      // values on a grid of cx x cy cells, smooth between them
        return [=](int x, int y) {
            const float fx = float(x) * float(cx) / n, fy = float(y) * float(cy) / n;
            const int ix = int(fx), iy = int(fy);
            float u = fx - float(ix), v = fy - float(iy);
            u = u * u * (3 - 2 * u), v = v * v * (3 - 2 * v);
            const auto at = [&](int i, int j) { return Chance((i % cx) + (j % cy) * cx, seed); };
            return Mix(Mix(at(ix, iy), at(ix + 1, iy), u), Mix(at(ix, iy + 1), at(ix + 1, iy + 1), u), v);
        };
    };
    const auto spots = field(118, 146, 1), spots2 = field(231, 210, 2), cloud = field(5, 7, 3), cloud2 = field(13, 17, 4), cloud3 = field(41, 37, 5);
    const auto byte = [](float v) { return uint8_t(Clamp01(v) * 255 + 0.5f); };
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            uint8_t* p = &out[size_t(y * n + x) * 4];
            const int shift = int(Chance(y, 11) * 9);
            const float dash = Mix(Chance(y * n + x, 6), Chance(y * n + ((x + shift) / 3) % 171, 7), 0.45f);
            p[0] = byte(std::pow(dash, 2.2f));
            p[1] = byte(spots(x, y) * 0.72f + spots2(x, y) * 0.28f);
            p[2] = byte(cloud(x, y) * 0.55f + cloud2(x, y) * 0.3f + cloud3(x, y) * 0.15f);
            p[3] = byte(Chance(y * n + x, 8));
        }
    return {n, n, std::move(out)};
}

Pixels Smaller(const Pixels& p) {
    Pixels out{p.width / 2, p.height / 2, {}};
    out.rgba.resize(size_t(out.width) * size_t(out.height) * 4);
    const size_t row = size_t(p.width) * 4;
    uint8_t* to = out.rgba.data();
    for (int y = 0; y < out.height; y++) {
        const uint8_t* from = &p.rgba[size_t(y) * 2 * row];
        for (int x = 0; x < out.width; x++, from += 8, to += 4)
            for (int c = 0; c < 4; c++) to[c] = uint8_t((from[c] + from[c + 4] + from[row + size_t(c)] + from[row + size_t(c) + 4] + 2) / 4);
    }
    return out;
}

// --- the film -------------------------------------------------------------------------------------------------------

bool Film::Load(const std::array<Pixels, kPictures>& pictures, const Quality& quality) {
    quality_ = quality;
    for (const Pixels& p : pictures)
        if (p.width <= 0 || p.rgba.size() != size_t(p.width) * size_t(p.height) * 4) return false;
    TextureInfo info;
    for (size_t i = 0; i < pictures.size(); i++) {
        info.width = pictures[i].width, info.height = pictures[i].height;
        if (pictures[i].swizzled) {
            vita::Texture head;
            head.width = uint32_t(info.width), head.height = uint32_t(info.height), head.levels = head.swizzled = head.minAlpha = 1, head.bits = 32;
            pictures_[i] = device_.CreateNative(info, head, pictures[i].rgba.data());
        } else {
            pictures_[i] = device_.CreateTexture(info, pictures[i].rgba.data(), "film");
        }
    }
    VertexLayout layout;
    layout.stride[0] = sizeof(Painter::Vertex);
    layout.Add(0, 0, Attribute::Float4, offsetof(Painter::Vertex, place));
    layout.Add(1, 0, Attribute::Float4, offsetof(Painter::Vertex, uv));
    layout.Add(2, 0, Attribute::Float4, offsetof(Painter::Vertex, k));
    layout.Add(3, 0, Attribute::Unorm8x4, offsetof(Painter::Vertex, first));
    layout.Add(4, 0, Attribute::Unorm8x4, offsetof(Painter::Vertex, second));
    layout_ = device_.Layout(layout);
    return true;
}

#ifdef __vita__
static std::pair<const uint32_t*, size_t> Compiled(int number) {
    const auto word = [](size_t at) { uint32_t v; std::memcpy(&v, film_programs + at, 4); return v; };
    for (size_t i = 0; i < word(8); i++)
        if (const size_t at = 16 + 16 * i; word(at) == uint32_t(number))
            return {reinterpret_cast<const uint32_t*>(film_programs + word(at + 8)), word(at + 12)};
    return {};
}
std::span<const uint8_t> CompiledPrograms() { return film_programs; }
#endif

Handle Film::Program(int kind) {
    Handle& program = programs_[size_t(kind)];
    if (program) return program;
    ProgramInfo p;
    p.name = "film " + std::to_string(kind);
#ifdef __vita__
    std::tie(p.vertex, p.vertexBytes) = Compiled(0);
    std::tie(p.fragment, p.fragmentBytes) = Compiled(1 + kind);
#else
    p.vertex = s_Vertex, p.vertexBytes = sizeof s_Vertex;
    p.fragment = s_Fragment, p.fragmentBytes = sizeof s_Fragment;
    p.constants = {kind};
#endif
    p.inputs.assign(5, Missing::Zero);
    return program = device_.CreateProgram(std::move(p));
}

void Film::Size(int width, int height, int outerWidth, int outerHeight) {
    if (width == width_ && height == height_ && outerWidth == outer_ && outerHeight == outerHeight_) return;
    for (Handle* h : {&stage_, &screen_, &back_, &near_[0], &near_[1], &far_[0], &far_[1]}) {
        if (*h) device_.DestroyTexture(*h);
        *h = 0;
    }
    width_ = width, height_ = height, outer_ = outerWidth, outerHeight_ = outerHeight;
    if (!width) return;
    const auto target = [&](int w, int h) {
        TextureInfo info;
        info.width = std::max(w, 1), info.height = std::max(h, 1);
        info.target = true;
        return device_.CreateTexture(info, nullptr, "film target");
    };
    stage_ = target(width, height), screen_ = target(outerWidth, outerHeight);
    if (quality_.small) back_ = target(width / 4, height / 4);
    if (quality_.glow)
        for (int i = 0; i < 2; i++) near_[i] = target(width / 4, height / 4), far_[i] = target(width / 16, height / 16);
}

void Film::Release() {
    Size(0, 0, 0, 0);
    for (Handle& h : pictures_) if (h) device_.DestroyTexture(h), h = 0;
}

void Film::Record(float time, int width, int height, const Rect& part) {
    part_ = part;
    const bool all = !part.w || !part.h;
    Size(all ? width : part.w, all ? height : part.h, width, height);
    // The bad signal has sixty pictures a second and no more: a faster display would show what lies between them, and flash more
    if (time < kFall || (time >= kBreak && time < kBreak + 0.6f) || time >= kNoise) time = std::floor(time * 60 + 0.02f) / 60;
    Painter p(*this, time, width_, height_);
    if (!warm_) p.Warm();
    warm_ = true;
    Screen screen;
    if (time < kStart || time >= kSilence) screen.light = 0;
    else if (time < 6.16f) DrawSignal(p, screen);
    else DrawPlate(p, screen);
    p.Finish(screen);
}

// --- the painter ----------------------------------------------------------------------------------------------------

Painter::Painter(Film& film, float time, int width, int height)
    : film_(film), device_(film.device_), time_(time), wide_(0.5f * float(width) / float(height)), width_(width), height_(height),
      tick_(int(time * 30 + 0.02f)) {
    device_.Begin();
    Target(film_.stage_);
}

void Painter::Target(Handle to) {
    Flush();
    Open();
    next_ = to;
}

void Painter::Open() {
    if (!next_) return;
    const Handle to = std::exchange(next_, 0);
    device_.SetTarget(to, 0);
    device_.SetViewport({});
    device_.Clear(1, 0xff000000, 1, 0);
    if (to == film_.screen_ && film_.part_.w && film_.part_.h) device_.SetViewport(film_.part_);
}

void Painter::Use(int kind, Mode mode, const std::array<Handle, 4>& textures, const Numbers& numbers, bool wrap) {
    if (kind == kind_ && mode == mode_ && textures == textures_ && wrap == wrap_ && !std::memcmp(&numbers, &numbers_, sizeof numbers)) return;
    Flush();
    kind_ = kind, mode_ = mode, textures_ = textures, numbers_ = numbers, wrap_ = wrap;
}

void Painter::Warm() {
    using Way = std::pair<int, Mode>;
    const auto fits = [&](int kind) {
        const bool own = kind >= FILM_BACK, both = kind != FILM_WALL && kind != FILM_PLATE && kind != FILM_TUBE;
        return film_.quality_.small ? own || both : !own;
    };
    for (const auto& [kind, mode] : {Way{FILM_INK, Mode::Over}, {FILM_INK, Mode::Add}, {FILM_SNOW, Mode::Over}, {FILM_SNOW, Mode::Add}, {FILM_LIGHT, Mode::Add},
                                     {FILM_SMALLER, Mode::Opaque}, {FILM_WALL, Mode::Opaque}, {FILM_SIDE, Mode::Over}, {FILM_PLATE, Mode::Over},
                                     {FILM_WORD, Mode::Over}, {FILM_TUBE, Mode::Opaque}, {FILM_BACK, Mode::Opaque}, {FILM_BEHIND, Mode::Opaque},
                                     {FILM_VEIL, Mode::Opaque}, {FILM_TUBE_SMALL, Mode::Opaque}, {FILM_TUBE_CALM, Mode::Opaque},
                                     {FILM_FACE, Mode::Over}, {FILM_PANEL, Mode::Over}, {FILM_INSIDE, Mode::Over}, {FILM_INSIDE, Mode::Opaque},
                                     {FILM_INSIDE_SWEEP, Mode::Opaque}, {FILM_INSIDE_LINE, Mode::Opaque}, {FILM_TUBE_COARSE, Mode::Opaque}, {FILM_FORM, Mode::Over}, {FILM_FORM, Mode::Add}}) {
        if (!fits(kind)) continue;
        Use(kind, mode, {Dust(), Dust(), Dust(), Dust()}, {});
        Quad({});  // nowhere
    }
}

void Painter::Quad(const Vertex (&corners)[4]) { batch_.insert(batch_.end(), corners, corners + 4); }

Handle Painter::Soft(const Vertex (&corners)[4]) {
    next_ = film_.back_;
    Quad(corners);
    Target(film_.stage_);
    return film_.back_;
}

void Painter::Flush() {
    if (batch_.empty()) return;
    Open();
    gpu::Draw d;
    d.program = film_.Program(kind_);
    d.state.blend = mode_ != Mode::Opaque;
    d.state.source = Factor::One;
    d.state.destination = mode_ == Mode::Add ? Factor::One : Factor::InvSrcAlpha;
    d.state.depthTest = d.state.depthWrite = 0;
    d.state.cull = Cull::None;
    d.state.topology = Topology::Quads;
    for (size_t i = 0; i < 4; i++) d.texture[i] = textures_[i], d.sampler[i] = Key(false);
    // the noise goes on for ever; the picture itself does sideways, on the tube
    if (kind_ == FILM_INK || kind_ == FILM_SNOW || kind_ == FILM_WALL || kind_ == FILM_BACK || kind_ == FILM_BEHIND) d.sampler[1] = Key(true);
    if (kind_ == FILM_PLATE || kind_ == FILM_TUBE || kind_ >= FILM_TUBE_SMALL) d.sampler[3] = Key(true);
    if (wrap_) d.sampler[0] = Key(true);
    d.sampler[4] = Key(false);
    d.layout = film_.layout_;
    d.vertices[0] = kStream;
    uint32_t at = 0;
    std::memcpy(device_.Vertices(batch_.size() * sizeof(Vertex), 4, at), batch_.data(), batch_.size() * sizeof(Vertex));
    d.vertexOffset[0] = at;
    d.count = uint32_t(batch_.size());
    d.uniform.fill(device_.Uniform(&numbers_, sizeof numbers_));
    device_.Add(d);
    batch_.clear();
}

void Painter::Snow(float top, float bottom, Colour low, Colour high, Noise noise, float from, float steep, float across, float down, Point spot,
                   float reach) {
    Numbers n;
    n.v[0][int(noise)] = 1;
    Use(FILM_SNOW, Mode::Over, {0, Dust(), 0, 0}, n);
    const float scale = noise == Noise::Fine ? 0.62f : noise == Noise::Worms ? 0.52f : noise == Noise::Grain ? 0.7f : 0.35f;
    const float ox = noise == Noise::Clouds ? time_ * 0.03f : Chance(tick_, 91), oy = noise == Noise::Clouds ? 0.3f : Chance(tick_, 92);
    Vertex v[4];
    for (int i = 0; i < 4; i++) {
        const Point q{i == 1 || i == 2 ? wide_ : -wide_, i >= 2 ? bottom : top}, c = ToClip(q);
        const float s = reach > 0 ? 1 / reach : 0;
        v[i] = {{c.x, c.y, 0, 1}, {q.x * scale * across + ox, q.y * scale * down + oy, (q.x - spot.x) * s, (q.y - spot.y) * s}, {from, steep, reach > 0 ? 1.f : 0.f, 0},
                low.Stored(), high.Stored()};
    }
    Quad(v);
}

void Painter::Box(float x0, float y0, float x1, float y1, Colour colour, bool add) {
    Numbers n;
    Use(FILM_SNOW, add ? Mode::Add : Mode::Over, {0, Dust(), 0, 0}, n);
    const Point a = ToClip({x0, y0}), b = ToClip({x1, y1});
    const uint32_t c = colour.Stored();
    Quad({{{a.x, a.y, 0, 1}, {}, {1, 0, 0, 0}, c, c}, {{b.x, a.y, 0, 1}, {}, {1, 0, 0, 0}, c, c}, {{b.x, b.y, 0, 1}, {}, {1, 0, 0, 0}, c, c},
          {{a.x, b.y, 0, 1}, {}, {1, 0, 0, 0}, c, c}});
}
void Painter::Bar(float top, float bottom, Colour colour) { Box(-wide_, top, wide_, bottom, colour); }

void Painter::Draw(Drawing drawing, const View& view, Colour form, Colour line, float width, const Tear& tear, float noise, bool add, float grow) {
    const Source s = SourceOf(drawing);
    Numbers n;
    n.v[0][s.channel] = 1;
    const int kind = film_.quality_.small && noise == 0 && line.a <= 0 ? FILM_FORM : FILM_INK;
    Use(kind, add ? Mode::Add : Mode::Over, {Picture(s.picture), Dust(), 0, 0}, n, drawing == Drawing::Map);
    // steps a pixel: a unit is 1 / kSteps of a texture's range, and size / height units are a pixel
    const float steps = kSteps / (view.size * Pixel());
    const float hd = float(height_) / 1080;
    const float half = line.a > 0 ? std::max(width * hd * 0.5f, 0.5f) : -1;
    const float cs = std::cos(view.turn), sn = std::sin(view.turn), flip = view.mirror ? -1.f : 1.f;
    // its corners in the picture
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    for (int i = 0; i < 4; i++) {
        const float ux = ((i & 1 ? std::min(s.x + s.width * s.step, view.to) : std::max(s.x, view.from)) - view.at.x) / view.size, uy = (s.y + (i & 2 ? s.height * s.step : 0) - view.at.y) / view.size;
        const float qx = (ux * cs - uy * sn) * flip + view.place.x, qy = ux * sn + uy * cs + view.place.y;
        x0 = std::min(x0, qx), x1 = std::max(x1, qx), y0 = std::min(y0, qy), y1 = std::max(y1, qy);
    }
    if (drawing == Drawing::Map) x0 = y0 = -9, x1 = y1 = 9;
    const uint32_t a = form.Stored(), b = line.Stored();
    const int rows = film_.quality_.rows;
    const float h = 1.f / float(rows), grain[2] = {Chance(tick_, 93), Chance(tick_, 94)};
    for (int row = 0; row < rows; row++) {
        const float top = -0.5f + float(row) * h, bottom = top + h, mid = top + 0.5f * h;
        if (bottom < y0 || top > y1) continue;
        const float d[2] = {tear.At(top + 1e-5f, row, mid), tear.At(bottom - 1e-5f, row, mid)};
        const float l = std::max(-wide_, x0 + std::min(d[0], d[1])), r = std::min(wide_, x1 + std::max(d[0], d[1]));
        if (l >= r) continue;
        Vertex v[4];
        for (int i = 0; i < 4; i++) {
            const Point q{i == 1 || i == 2 ? r : l, i >= 2 ? bottom : top}, c = ToClip(q);
            const float qx = (q.x - view.place.x - d[i >= 2]) * flip * view.size, qy = (q.y - view.place.y) * view.size;
            const float ux = view.at.x + qx * cs + qy * sn, uy = view.at.y - qx * sn + qy * cs;
            v[i] = {{c.x, c.y, 0, 1},
                    {(ux - s.x) / (s.width * s.step), (uy - s.y) / (s.height * s.step), q.x * 0.62f + grain[0], q.y * 0.62f + grain[1]},
                    {steps, half, grow * hd, noise}, a, b};
        }
        Quad(v);
    }
}

void Painter::Slab(const View& view, float x0, float y0, float x1, float y1, Colour colour, const Tear& tear) {
    Numbers n;
    Use(FILM_SNOW, Mode::Over, {0, Dust(), 0, 0}, n);
    const uint32_t c = colour.Stored();
    const int rows = film_.quality_.rows;
    const float h = 1.f / float(rows), flip = view.mirror ? -1.f : 1.f;
    const float a = (x0 - view.at.x) / view.size * flip + view.place.x, b = (x1 - view.at.x) / view.size * flip + view.place.x;
    const float t0 = (y0 - view.at.y) / view.size + view.place.y, t1 = (y1 - view.at.y) / view.size + view.place.y;
    for (int row = 0; row < rows; row++) {
        const float line = -0.5f + float(row) * h, top = std::max(line, t0), bottom = std::min(line + h, t1);
        if (top >= bottom) continue;
        const float d0 = tear.At(line + 1e-5f, row, line + 0.5f * h), d1 = tear.At(line + h - 1e-5f, row, line + 0.5f * h);
        const Point p[4] = {ToClip({a + d0, top}), ToClip({b + d0, top}), ToClip({b + d1, bottom}), ToClip({a + d1, bottom})};
        Vertex v[4];
        for (int i = 0; i < 4; i++) v[i] = {{p[i].x, p[i].y, 0, 1}, {}, {1, 0, 0, 0}, c, c};
        Quad(v);
    }
}

void Painter::Light(Point at, Point size, Colour colour, float soft, float sharp) {
    Use(FILM_LIGHT, Mode::Add, {}, {});
    Vertex v[4];
    for (int i = 0; i < 4; i++) {
        const float x = i == 1 || i == 2 ? 1.f : -1.f, y = i >= 2 ? 1.f : -1.f;
        const Point c = ToClip({at.x + x * size.x, at.y + y * size.y});
        v[i] = {{c.x, c.y, 0, 1}, {x, y, 0, 0}, {soft, sharp, 0, 0}, colour.Stored(), 0};
    }
    Quad(v);
}

void Painter::LightLine(Point a, Point b, float half, Colour from, Colour to, float soft, float sharp) {
    Use(FILM_LIGHT, Mode::Add, {}, {});
    const float dx = b.x - a.x, dy = b.y - a.y, len = std::max(std::sqrt(dx * dx + dy * dy), 1e-6f);
    const Point n{-dy / len * half, dx / len * half};
    const Point p[4] = {{a.x - n.x, a.y - n.y}, {b.x - n.x, b.y - n.y}, {b.x + n.x, b.y + n.y}, {a.x + n.x, a.y + n.y}};
    Vertex v[4];
    for (int i = 0; i < 4; i++) {
        const Point c = ToClip(p[i]);
        v[i] = {{c.x, c.y, 0, 1}, {0, i >= 2 ? 1.f : -1.f, 0, 0}, {soft, sharp, 0, 0}, (i == 1 || i == 2 ? to : from).Stored(), 0};
    }
    Quad(v);
}

void Painter::Whole(float x0, float y0, float x1, float y1) {
    Quad({{{-1, 1, 0, 1}, {x0, y0, 0, 0}, {}, 0, 0}, {{1, 1, 0, 1}, {x1, y0, 0, 0}, {}, 0, 0}, {{1, -1, 0, 1}, {x1, y1, 0, 0}, {}, 0, 0},
          {{-1, -1, 0, 1}, {x0, y1, 0, 0}, {}, 0, 0}});
}

void Painter::Finish(const Screen& s) {
    Flush();
    const bool glow = film_.quality_.glow && s.light > 0;
    if (glow) {
        const auto pass = [&](Handle from, Handle to, float reach) {     // reach: in texels of the picture that is read
            const TextureInfo& info = device_.Info(from);
            Target(to);
            Numbers n;
            const float x = reach / float(info.width), y = reach / float(info.height);
            n.v[0][0] = x, n.v[0][1] = y, n.v[0][2] = x, n.v[0][3] = -y;
            Use(FILM_SMALLER, Mode::Opaque, {from, 0, 0, 0}, n);
            Whole();
            Flush();
        };
        pass(film_.stage_, film_.near_[1], 1);
        pass(film_.near_[1], film_.near_[0], 1.5f);
        pass(film_.near_[0], film_.far_[1], 1);
        pass(film_.far_[1], film_.far_[0], 1.2f);
        pass(film_.far_[0], film_.far_[1], 2.1f);
    }
    const bool small = glow && film_.quality_.small;
    if (s.light > 0) {
        Numbers n;
        const float ratio = 2 * wide_, down = std::floor(s.dots * 0.5f), across = std::floor(down * ratio);
        const float a[4] = {s.dots, s.dotted, s.lined, s.coarse}, b[4] = {glow ? 0.34f : 0, glow ? 0.30f : 0, s.corners, ratio};
        const float c[4] = {s.grain, 1.9f, Chance(int(time_ * 60 + 0.1f), 95), Chance(int(time_ * 60 + 0.1f), 96)};
        const float d[4] = {across, down, 1 / across, 1 / down};
        for (int i = 0; i < 4; i++) n.v[0][i] = a[i], n.v[1][i] = b[i], n.v[2][i] = c[i], n.v[3][i] = d[i];
        n.v[4][0] = s.most;
        if (small) {
            Target(film_.near_[1]);
            Use(FILM_VEIL, Mode::Opaque, {0, film_.near_[0], film_.far_[1], 0}, n);
            Whole();
        }
        Target(film_.screen_);
        const int kind = !small ? FILM_TUBE : s.coarse > 0 ? FILM_TUBE_COARSE : s.dotted > 0.03f || s.lined > 0.03f || s.split * float(height_) > 0.25f ? FILM_TUBE_SMALL : FILM_TUBE_CALM;
        Use(kind, Mode::Opaque, {film_.stage_, small ? film_.near_[1] : film_.near_[0], film_.far_[1], Dust()}, n, true);
        const int rows = film_.quality_.rows;
        const float h = 1.f / float(rows);
        constexpr float kBlank = 0.055f;                                  // between two pictures that run past
        for (int row = 0; row < rows; row++) {
            const float top = -0.5f + float(row) * h, bottom = top + h, mid = top + 0.5f * h;
            if (std::fabs(mid) > 0.5f * s.open) continue;
            float y = mid * s.stretch - s.roll;
            if (s.swap != 0) {
                const int band = int((mid + 0.5f) * float(s.swapCount) + 0.8f * Chance(s.swapSeed, 1));
                if (Chance(band, s.swapSeed + 40) > 0.4f) y += s.swap * (Chance(band, s.swapSeed + 50) - 0.5f) * 2;
            }
            const float period = 1 + kBlank;
            y = Part((y + 0.5f) / period) * period - 0.5f;
            const float light = y > 0.5f ? 0.f : s.light;
            const float d0 = s.tear.At(top + 1e-5f, row, mid), d1 = s.tear.At(bottom - 1e-5f, row, mid);
            const float v0 = y + 0.5f - 0.5f * h * s.stretch, v1 = v0 + h * s.stretch;
            const float c0 = -2 * top, c1 = -2 * bottom, w = 1 / ratio, k = s.split * w;
            const float gl = c[2], gr = c[2] + ratio * c[1], g0 = c[3] + (top + 0.5f) * c[1], g1 = c[3] + (bottom + 0.5f) * c[1];  // the grain's place
            Quad({{{-1, c0, 0, 1}, {-d0 * w, v0, 0, top + 0.5f}, {light, k, gl, g0}, 0, 0}, {{1, c0, 0, 1}, {1 - d0 * w, v0, 1, top + 0.5f}, {light, k, gr, g0}, 0, 0},
                  {{1, c1, 0, 1}, {1 - d1 * w, v1, 1, bottom + 0.5f}, {light, k, gr, g1}, 0, 0}, {{-1, c1, 0, 1}, {-d1 * w, v1, 0, bottom + 0.5f}, {light, k, gl, g1}, 0, 0}});
        }
        Flush();
    } else {
        Target(film_.screen_);
    }
    Open();
    device_.End(film_.screen_);
}

}  // namespace fsw::intro
