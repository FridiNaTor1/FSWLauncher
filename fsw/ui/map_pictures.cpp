#include "ui/map_pictures.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <thread>

#include "render/compact_texture.h"
#include "platform/vita_formats.h"
#include "render/frame_layout.h"
#include "render/draw2d.h"
#ifndef FSW_MAP_PACK_TOOL  // tools/vita/map_pack.cpp
#include "ui/ui_kbm.h"
#endif

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#endif
#include "stb_image.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace fsw::maps {
namespace {

// The pack: header, photos (JPEG tiles), pictures (a photo, where it lies on the original's texel grid, its colours),
// looks. Little-endian, layout and making of: notes/MAPS.md.
struct Reader {
    std::span<const uint8_t> data;
    size_t at = 0;
    bool good = true;
    template <class T>
    T get() {
        T v{};
        if (at > data.size() || data.size() - at < sizeof v) return good = false, v;
        std::memcpy(&v, data.data() + at, sizeof v);
        at += sizeof v;
        return v;
    }
    void bytes(void* out, size_t n) {
        if (at > data.size() || data.size() - at < n) return void(good = false);
        std::memcpy(out, data.data() + at, n);
        at += n;
    }
};
struct Photo {
    int width = 0, height = 0, tile = 0;
    std::vector<std::span<const uint8_t>> tiles;  // empty: outside every picture
};
struct Entry {
    char name[25] = {};
    int photo = 0, veil = -1;  // veil: a photo with the haze's or smoke's own colour, the next one with what shines through
    float toPhoto[6] = {};     // original texel -> photo pixel (centres at integers)
    float frame[4] = {};       // x, y, width, height in original texels
    float width = 512;         // the original's
    float detail = 1;          // the fine contrast that stays
    bool graded = false;
    int16_t colour[3][256], keep[256], curve[256];  // by lightness: 1/64, 1/4096 of the photo's own colour, 1/64
};
struct Look {
    int picture = 0, slot = 0;
    uint8_t rgb[192];
};
struct Pack {
    std::vector<Photo> photos;
    std::vector<Entry> pictures;
    std::vector<Look> looks;
};
Pack gPack;

// A picture of the Vita's pack (notes/MAPS.md): where its blocks are in the file.
struct Ready {
    char name[25] = {};
    float extent = 1;
    uint32_t width = 0, height = 0, levels = 0, offset = 0, size = 0;
};
std::vector<Ready> gReady;
std::string gReadyPath;

size_t BlocksOf(const Ready& r) {
    vita::Texture t;
    t.width = r.width, t.height = r.height, t.levels = r.levels, t.format = vita::Texture::Ubc1, t.bits = 4;
    return t.bytes();
}

// DXT1's two colours of every block, lighter or darker by a factor.
void LightBlocks(std::vector<uint8_t>& blocks, float light) {
    const int by = int(std::lround(light * 256));
    const auto lit = [by](unsigned v) {
        const auto part = [by](unsigned c, unsigned most) { return std::min(most, unsigned((int(c) * by + 128) >> 8)); };
        return part(v >> 11, 31) << 11 | part(v >> 5 & 63, 63) << 5 | part(v & 31, 31);
    };
    for (size_t i = 0; i + 8 <= blocks.size(); i += 8) {
        uint8_t* b = blocks.data() + i;
        unsigned p = lit(b[0] | b[1] << 8), q = lit(b[2] | b[3] << 8);
        uint32_t bits;
        std::memcpy(&bits, b + 4, 4);
        // (four colours only with the greater one first)
        if (p < q) std::swap(p, q), bits ^= 0x55555555u;
        if (p == q) bits = 0;
        b[0] = uint8_t(p), b[1] = uint8_t(p >> 8), b[2] = uint8_t(q), b[3] = uint8_t(q >> 8);
        std::memcpy(b + 4, &bits, 4);
    }
}

Picture Read(const Ready& r, float light) {
    Picture out;
    std::ifstream in(gReadyPath, std::ios::binary);
    out.blocks.bytes.resize(r.size);
    if (!in.seekg(std::streamoff(r.offset)) || !in.read(reinterpret_cast<char*>(out.blocks.bytes.data()), std::streamsize(r.size))) return {};
    if (std::abs(light - 1) > .01f) LightBlocks(out.blocks.bytes, light);
    out.blocks.format = vita::Texture::Ubc1, out.blocks.bits = 4, out.blocks.minAlpha = 129;  // opaque
    out.image.width = int(r.width), out.image.height = int(r.height);
    out.image.levels.resize(r.levels);
    out.extent = r.extent;
    return out;
}

bool Parse(std::span<const uint8_t> data, Pack& out) {
    Reader r{data};
    char magic[4];
    r.bytes(magic, 4);
    if (!r.good || std::memcmp(magic, "FSWM", 4) || r.get<uint32_t>() != 1) return false;
    const uint32_t photos = r.get<uint32_t>(), pictures = r.get<uint32_t>(), looks = r.get<uint32_t>();
    if (!r.good || photos > 256 || pictures > 256 || looks > 1024) return false;
    for (uint32_t i = 0; i < photos; ++i) {
        Photo p;
        p.width = int(r.get<uint32_t>()), p.height = int(r.get<uint32_t>()), p.tile = int(r.get<uint32_t>());
        const uint32_t count = r.get<uint32_t>();
        if (!r.good || p.width < 1 || p.height < 1 || p.width > 16384 || p.height > 16384 || p.tile < 64 ||
            count != uint32_t((p.width + p.tile - 1) / p.tile) * uint32_t((p.height + p.tile - 1) / p.tile))
            return false;
        for (uint32_t t = 0; t < count; ++t) {
            const uint32_t offset = r.get<uint32_t>(), size = r.get<uint32_t>();
            if (!r.good || offset > data.size() || size > data.size() - offset) return false;
            p.tiles.push_back(data.subspan(offset, size));
        }
        out.photos.push_back(std::move(p));
    }
    for (uint32_t i = 0; i < pictures; ++i) {
        Entry e;
        r.bytes(e.name, 24);
        e.photo = int(r.get<uint32_t>()), e.veil = r.get<int32_t>();
        for (float& v : e.toPhoto) v = r.get<float>();
        for (float& v : e.frame) v = r.get<float>();
        e.width = r.get<float>(), e.detail = r.get<float>(), e.graded = r.get<uint32_t>() != 0;
        r.bytes(e.colour, sizeof e.colour);
        r.bytes(e.keep, sizeof e.keep);
        r.bytes(e.curve, sizeof e.curve);
        const auto within = [](float v, float limit) { return std::abs(v) <= limit; };  // (false for what is no number)
        if (!r.good || e.photo < 0 || e.photo >= int(photos) || e.veil >= int(photos) - 1 || !(e.frame[3] >= 64) || !(e.width >= 64) ||
            !(e.frame[2] >= e.width) || !std::all_of(e.toPhoto, e.toPhoto + 6, [&](float v) { return within(v, 1e4f); }) ||
            !std::all_of(e.frame, e.frame + 4, [&](float v) { return within(v, 1e4f); }) || !within(e.detail, 100))
            return false;
        out.pictures.push_back(e);
    }
    for (uint32_t i = 0; i < looks; ++i) {
        Look l;
        l.picture = r.get<uint16_t>(), l.slot = r.get<uint16_t>();
        r.bytes(l.rgb, sizeof l.rgb);
        if (!r.good || l.picture >= int(pictures)) return false;
        out.looks.push_back(l);
    }
    return true;
}

// Rows or tiles on a few threads.
template <class F>
void Parallel(int count, F&& work) {
    const int threads = std::clamp(int(std::thread::hardware_concurrency()) / 2, 1, 6);
    std::atomic<int> next{0};
    auto run = [&] {
        for (int i; (i = next.fetch_add(1)) < count;) work(i);
    };
    std::vector<std::thread> pool;
    for (int i = 1; i < std::min(threads, count); ++i) pool.emplace_back(run);
    run();
    for (auto& t : pool) t.join();
}

struct Rgb {
    int x = 0, y = 0, width = 0, height = 0;  // the part of the photo, in its pixels / `step`
    int step = 1;
    std::vector<uint8_t> pixels;
    const uint8_t* at(int px, int py) const {
        px = std::clamp(px - x, 0, width - 1), py = std::clamp(py - y, 0, height - 1);
        return pixels.data() + (size_t(py) * size_t(width) + size_t(px)) * 3;
    }
};

// The part [x0, x1) x [y0, y1) of a photo, `step` pixels averaged into one.
bool Load(const Photo& photo, int x0, int y0, int x1, int y1, int step, Rgb& out) {
    x0 = std::clamp(x0, 0, photo.width - 1) / step, y0 = std::clamp(y0, 0, photo.height - 1) / step;
    x1 = std::min(std::max(x1 / step + 1, x0 + 1), (photo.width + step - 1) / step);
    y1 = std::min(std::max(y1 / step + 1, y0 + 1), (photo.height + step - 1) / step);
    out = {x0, y0, x1 - x0, y1 - y0, step, {}};
    const size_t n = size_t(out.width) * size_t(out.height) * 3;
    out.pixels.assign(n, 0);
    // a tile's edge may fall inside an averaged pixel: sums first
    std::vector<uint16_t> sums, counts;
    if (step > 1) sums.assign(n, 0), counts.assign(n / 3, 0);
    const int columns = (photo.width + photo.tile - 1) / photo.tile;
    std::vector<int> wanted;
    for (int ty = y0 * step / photo.tile; ty * photo.tile < std::min(y1 * step, photo.height); ++ty)
        for (int tx = x0 * step / photo.tile; tx * photo.tile < std::min(x1 * step, photo.width); ++tx)
            wanted.push_back(ty * columns + tx);
    std::atomic<bool> good{true};
    std::vector<std::unique_ptr<uint8_t, decltype(&stbi_image_free)>> decoded;
    for (size_t i = 0; i < wanted.size(); ++i) decoded.emplace_back(nullptr, &stbi_image_free);
    // a few tiles at a time, so that the decoded copies stay few
    constexpr int kBatch = 8;
    for (int first = 0; first < int(wanted.size()); first += kBatch) {
        const int count = std::min(kBatch, int(wanted.size()) - first);
        Parallel(count, [&](int i) {
            const auto bytes = photo.tiles[size_t(wanted[size_t(first + i)])];
            if (bytes.empty()) return;
            int w = 0, h = 0, c = 0;
            auto& tile = decoded[size_t(first + i)];
            tile.reset(stbi_load_from_memory(bytes.data(), int(bytes.size()), &w, &h, &c, 3));
            const int tx = wanted[size_t(first + i)] % columns * photo.tile, ty = wanted[size_t(first + i)] / columns * photo.tile;
            if (!tile || w != std::min(photo.tile, photo.width - tx) || h != std::min(photo.tile, photo.height - ty)) good = false;
        });
        if (!good) return false;
        for (int i = 0; i < count; ++i) {
            auto& tile = decoded[size_t(first + i)];
            if (!tile) continue;
            const int tx = wanted[size_t(first + i)] % columns * photo.tile, ty = wanted[size_t(first + i)] / columns * photo.tile;
            const int w = std::min(photo.tile, photo.width - tx), h = std::min(photo.tile, photo.height - ty);
            const int l = std::max(tx, x0 * step), r = std::min(tx + w, x1 * step);
            const int t = std::max(ty, y0 * step), b = std::min(ty + h, y1 * step);
            for (int y = t; y < b; ++y) {
                const uint8_t* src = tile.get() + (size_t(y - ty) * size_t(w) + size_t(l - tx)) * 3;
                if (step == 1) {
                    std::memcpy(out.pixels.data() + (size_t(y - y0) * size_t(out.width) + size_t(l - x0)) * 3, src, size_t(r - l) * 3);
                    continue;
                }
                const size_t row = size_t(y / step - y0) * size_t(out.width);
                for (int x = l; x < r; ++x, src += 3) {
                    const size_t p = row + size_t(x / step - x0);
                    sums[p * 3] += src[0], sums[p * 3 + 1] += src[1], sums[p * 3 + 2] += src[2];
                    ++counts[p];
                }
            }
            tile.reset();
        }
    }
    for (size_t p = 0; p < counts.size(); ++p)
        if (counts[p])
            for (size_t c = 0; c < 3; ++c) out.pixels[p * 3 + c] = uint8_t((sums[p * 3 + c] + counts[p] / 2) / counts[p]);
    return true;
}

// Catmull-Rom
void Cubic(const Rgb& s, float x, float y, float* out) {
    const float fx = std::floor(x), fy = std::floor(y), tx = x - fx, ty = y - fy;
    auto weights = [](float t, float* w) {
        w[0] = t * (-.5f + t * (1 - .5f * t)), w[1] = 1 + t * t * (-2.5f + 1.5f * t);
        w[2] = t * (.5f + t * (2 - 1.5f * t)), w[3] = t * t * (-.5f + .5f * t);
    };
    float wx[4], wy[4];
    weights(tx, wx), weights(ty, wy);
    out[0] = out[1] = out[2] = 0;
    const int ix = int(fx) - 1, iy = int(fy) - 1;
    const bool inside = ix >= s.x && iy >= s.y && ix + 4 <= s.x + s.width && iy + 4 <= s.y + s.height;
    for (int j = 0; j < 4; ++j) {
        const uint8_t* row = inside ? s.at(ix, iy + j) : nullptr;
        for (int i = 0; i < 4; ++i) {
            const uint8_t* p = inside ? row + 3 * i : s.at(ix + i, iy + j);
            const float w = wx[i] * wy[j];
            out[0] += w * float(p[0]), out[1] += w * float(p[1]), out[2] += w * float(p[2]);
        }
    }
}
void Linear(const Rgb& s, float x, float y, float* out) {
    const float fx = std::floor(x), fy = std::floor(y), tx = x - fx, ty = y - fy;
    const uint8_t *a = s.at(int(fx), int(fy)), *b = s.at(int(fx) + 1, int(fy)), *c = s.at(int(fx), int(fy) + 1),
                  *d = s.at(int(fx) + 1, int(fy) + 1);
    for (int k = 0; k < 3; ++k)
        out[k] = (float(a[k]) * (1 - tx) + float(b[k]) * tx) * (1 - ty) + (float(c[k]) * (1 - tx) + float(d[k]) * tx) * ty;
}

float Table(const int16_t* t, float at) {
    at = std::clamp(at, 0.f, 254.999f);
    const int i = int(at);
    return float(t[i]) + (float(t[i + 1]) - float(t[i])) * (at - float(i));
}
uint32_t Pack8(const float* c) {
    auto v = [](float f) { return uint32_t(std::clamp(f, 0.f, 255.f) + .5f); };
    return v(c[0]) | v(c[1]) << 8 | v(c[2]) << 16 | 0x80000000u;
}

// The fine contrast brought to the original's, then the last curve of the lightness.
void Finish(std::vector<uint32_t>& pixels, int w, int h, float scale, const Entry& e) {
    const int cell = std::max(1, int(std::lround(3.46f * scale)));
    const int gw = (w + cell - 1) / cell, gh = (h + cell - 1) / cell;
    std::vector<float> low;
    const bool soften = std::abs(e.detail - 1) > .01f;
    if (soften) {
        low.assign(size_t(gw) * size_t(gh) * 3, 0);
        Parallel(gh, [&](int gy) {
            for (int gx = 0; gx < gw; ++gx) {
                float s[3] = {0, 0, 0};
                int n = 0;
                for (int y = gy * cell; y < std::min(h, (gy + 1) * cell); ++y)
                    for (int x = gx * cell; x < std::min(w, (gx + 1) * cell); ++x, ++n) {
                        const uint32_t p = pixels[size_t(y) * size_t(w) + size_t(x)];
                        s[0] += float(p & 255), s[1] += float(p >> 8 & 255), s[2] += float(p >> 16 & 255);
                    }
                for (int k = 0; k < 3; ++k) low[(size_t(gy) * size_t(gw) + size_t(gx)) * 3 + size_t(k)] = s[k] / float(std::max(n, 1));
            }
        });
        auto src = low;
        auto at = [&](int x, int y, int k) {
            return src[(size_t(std::clamp(y, 0, gh - 1)) * size_t(gw) + size_t(std::clamp(x, 0, gw - 1))) * 3 + size_t(k)];
        };
        for (int y = 0; y < gh; ++y)
            for (int x = 0; x < gw; ++x)
                for (int k = 0; k < 3; ++k) {
                    float v = 0;
                    for (int j = -1; j <= 1; ++j)
                        for (int i = -1; i <= 1; ++i) v += at(x + i, y + j, k) * float((2 - std::abs(i)) * (2 - std::abs(j)));
                    low[(size_t(y) * size_t(gw) + size_t(x)) * 3 + size_t(k)] = v / 16;
                }
    }
    Parallel((h + 15) / 16, [&](int band) {
        for (int y = band * 16; y < std::min(h, band * 16 + 16); ++y) {
            const float gy = std::clamp((float(y) + .5f) / float(cell) - .5f, 0.f, float(gh - 1));
            const int y0 = int(gy), y1 = std::min(y0 + 1, gh - 1);
            for (int x = 0; x < w; ++x) {
                uint32_t& p = pixels[size_t(y) * size_t(w) + size_t(x)];
                float c[3] = {float(p & 255), float(p >> 8 & 255), float(p >> 16 & 255)};
                if (soften) {
                    const float gx = std::clamp((float(x) + .5f) / float(cell) - .5f, 0.f, float(gw - 1));
                    const int x0 = int(gx), x1 = std::min(x0 + 1, gw - 1);
                    const float tx = gx - float(x0), ty = gy - float(y0);
                    auto at = [&](int i, int j, int k) { return low[(size_t(j) * size_t(gw) + size_t(i)) * 3 + size_t(k)]; };
                    for (int k = 0; k < 3; ++k) {
                        const float l = (at(x0, y0, k) * (1 - tx) + at(x1, y0, k) * tx) * (1 - ty) +
                                        (at(x0, y1, k) * (1 - tx) + at(x1, y1, k) * tx) * ty;
                        c[k] = std::clamp(l + e.detail * (c[k] - l), 0.f, 255.f);
                    }
                }
                const float m = (c[0] + c[1] + c[2]) / 3, f = Table(e.curve, m) / 64 / std::max(m, 1.f);
                for (float& v : c) v *= f;
                p = Pack8(c);
            }
        }
    });
}

// Halves down to 1/8: the next picture of the zoom begins at a quarter of its size.
void Mips(render::TextureImage& image) {
    int w = image.width, h = image.height;
    for (int level = 0; level < 3 && w > 1 && h > 1; ++level) {
        const auto& s = image.levels.back();
        const int nw = w / 2, nh = h / 2;
        std::vector<uint32_t> d(size_t(nw) * size_t(nh));
        Parallel((nh + 31) / 32, [&](int band) {
            for (int y = band * 32; y < std::min(nh, band * 32 + 32); ++y)
                for (int x = 0; x < nw; ++x) {
                    const size_t a = size_t(2 * y) * size_t(w) + size_t(2 * x), b = a + size_t(w);
                    // two channels at a time
                    const uint32_t m = 0x00ff00ffu;
                    const uint32_t rb = (s[a] & m) + (s[a + 1] & m) + (s[b] & m) + (s[b + 1] & m) + 0x00020002u;
                    const uint32_t g = (s[a] >> 8 & 255) + (s[a + 1] >> 8 & 255) + (s[b] >> 8 & 255) + (s[b + 1] >> 8 & 255) + 2;
                    d[size_t(y) * size_t(nw) + size_t(x)] = (rb >> 2 & m) | (g >> 2) << 8 | 0x80000000u;
                }
        });
        image.levels.push_back(std::move(d));
        w = nw, h = nh;
    }
}

void LookOf(int width, int height, const uint32_t* rgba, float* out) {
    for (int gy = 0; gy < 8; ++gy)
        for (int gx = 0; gx < 8; ++gx) {
            const int x0 = gx * width / 8, x1 = (gx + 1) * width / 8, y0 = gy * height / 8, y1 = (gy + 1) * height / 8;
            uint64_t s[3] = {0, 0, 0};
            for (int y = y0; y < y1; ++y)
                for (int x = x0; x < x1; ++x) {
                    const uint32_t p = rgba[size_t(y) * size_t(width) + size_t(x)];
                    s[0] += p & 255, s[1] += p >> 8 & 255, s[2] += p >> 16 & 255;
                }
            for (int k = 0; k < 3; ++k) out[(gy * 8 + gx) * 3 + k] = float(double(s[k]) / double((x1 - x0) * (y1 - y0)));
        }
}
}  // namespace

void SetPack(std::span<const uint8_t> pack) {
    gPack = {}, gReady.clear();
    if (!pack.empty() && !Parse(pack, gPack)) gPack = {};
}
bool SetFile(const std::string& path) {
    SetPack({});
    std::ifstream in(path, std::ios::binary);
    std::vector<uint8_t> head(20);
    if (!in.read(reinterpret_cast<char*>(head.data()), 20)) return false;
    Reader r{head};
    char magic[4];
    r.bytes(magic, 4);
    const uint32_t version = r.get<uint32_t>(), pictures = r.get<uint32_t>(), looks = r.get<uint32_t>(), size = r.get<uint32_t>();
    if (std::memcmp(magic, "FSWM", 4) || version != 2 || !pictures || pictures > 256 || looks > 1024) return false;
    constexpr size_t kPicture = 24 + 6 * 4, kLook = 4 + sizeof(Look::rgb);
    head.resize(pictures * kPicture + looks * kLook);
    if (!in.read(reinterpret_cast<char*>(head.data()), std::streamsize(head.size()))) return false;
    r = {head};
    std::vector<Ready> found(pictures);
    for (Ready& e : found) {
        r.bytes(e.name, 24);
        e.extent = r.get<float>();
        for (uint32_t* v : {&e.width, &e.height, &e.levels, &e.offset, &e.size}) *v = r.get<uint32_t>();
        if (!(e.extent >= 1 && e.extent <= 4) || !e.size || e.size != BlocksOf(e) || e.offset > size || e.size > size - e.offset) return false;
    }
    std::vector<Look> known(looks);
    for (Look& l : known) {
        l.picture = r.get<uint16_t>(), l.slot = r.get<uint16_t>();
        r.bytes(l.rgb, sizeof l.rgb);
        if (l.picture >= int(pictures)) return false;
    }
    if (!r.good) return false;
    gReady = std::move(found), gPack.looks = std::move(known), gReadyPath = path;
    return true;
}
bool HavePack() { return Count() > 0; }
bool Threads() { return gReady.empty(); }
int Count() { return int(gReady.empty() ? gPack.pictures.size() : gReady.size()); }
const char* Name(int picture) {
    if (picture < 0 || picture >= Count()) return "";
    return gReady.empty() ? gPack.pictures[size_t(picture)].name : gReady[size_t(picture)].name;
}

int Find(int slot, int width, int height, const uint32_t* rgba) {
    if (gPack.looks.empty() || !rgba || width < 8 || height < 8) return -1;
    float look[192];
    LookOf(width, height, rgba, look);
    int found = -1;
    float best = 6;  // a mean of 6 of 255 a colour: the releases' copies of one picture differ by less than 3
    for (const Look& l : gPack.looks) {
        if (l.slot != slot) continue;
        float d = 0;
        for (int i = 0; i < 192; ++i) d += std::abs(look[i] - float(l.rgb[i]));
        if (d / 192 < best) best = d / 192, found = l.picture;
    }
    return found;
}
// The picture's texels: a prepared install's textures (fsw/prepared) come with their palette and without them.
static const uint32_t* Texels(const render::TextureImage& original, std::vector<uint32_t>& own) {
    if (original.width < 1 || original.height < 1) return nullptr;
    const size_t size = size_t(original.width) * size_t(original.height);
    if (!original.levels.empty() && original.levels[0].size() >= size) return original.levels[0].data();
    if (original.compact) own = render::ExpandCompact(*original.compact, original.width, original.height, 1);
    return own.size() >= size ? own.data() : nullptr;
}
int Find(int slot, const render::TextureImage& original) {
    std::vector<uint32_t> own;
    return Find(slot, original.width, original.height, Texels(original, own));
}

float Light(int picture, const render::TextureImage& original) {
    std::vector<uint32_t> texels;
    const uint32_t* rgba = original.width < 8 || original.height < 8 ? nullptr : Texels(original, texels);
    if (!rgba) return 1;
    float look[192], own = 0, made = 0;
    LookOf(original.width, original.height, rgba, look);
    for (const Look& l : gPack.looks) {
        if (l.picture != picture) continue;
        for (int i = 0; i < 192; ++i) own += look[i], made += float(l.rgb[i]);
        break;
    }
    return made > 0 ? std::clamp(own / made, .5f, 1.5f) : 1;
}

Picture Build(int picture, float extent, int lines, float light) {
    Picture out;
    if (picture < 0 || picture >= Count() || lines < 1) return out;
    if (!gReady.empty()) return Read(gReady[size_t(picture)], light);
    const Entry& e = gPack.pictures[size_t(picture)];
    const float* a = e.toPhoto;
    extent = std::clamp(extent, 1.f, e.frame[2] / e.width);
    // one pixel a screen pixel (the frame's rows are the map's 384 at rest, a menu picture's whole height, 1.07 of the
    // screen both), at most twice as fine as the photo
    const float rows = e.width == 512 ? 384.f : e.frame[3];
    const float photoScale = std::hypot(a[0], a[3]);
    const float scale = std::min(float(lines) * render::kOrthoScaleY / rows, 2 * photoScale);
    // whole pixels more on each side: the middle is the same at every width
    const int middle = std::max(8, int(std::lround(e.width * scale))), h = std::max(8, int(std::lround(e.frame[3] * scale)));
    const int w = middle + 2 * int((extent - 1) * float(middle) / 2 + .01f);
    extent = float(w) / float(middle);
    const float sx = e.width / float(middle), sy = e.frame[3] / float(h);
    const float left = e.frame[0] + (e.frame[2] - e.width * extent) / 2, top = e.frame[1];
    const int step = std::clamp(int(photoScale / scale + .15f), 1, 16);
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (int i = 0; i < 4; ++i) {
        const float u = left + (i & 1 ? e.width * extent : 0), v = top + (i & 2 ? e.frame[3] : 0);
        const float px = a[0] * u + a[1] * v + a[2], py = a[3] * u + a[4] * v + a[5];
        x0 = std::min(x0, px), x1 = std::max(x1, px), y0 = std::min(y0, py), y1 = std::max(y1, py);
    }
    const float margin = float(3 * step);
    Rgb src, veil, through;
    if (!Load(gPack.photos[size_t(e.photo)], int(x0 - margin), int(y0 - margin), int(x1 + margin) + 1, int(y1 + margin) + 1, step, src)) return out;
    if (e.veil >= 0) {
        const Photo &c = gPack.photos[size_t(e.veil)], &t = gPack.photos[size_t(e.veil) + 1];
        if (!Load(c, 0, 0, c.width, c.height, 1, veil) || !Load(t, 0, 0, t.width, t.height, 1, through)) return out;
    }
    std::vector<uint32_t> pixels(size_t(w) * size_t(h));
    Parallel((h + 15) / 16, [&](int band) {
        for (int y = band * 16; y < std::min(h, band * 16 + 16); ++y) {
            const float v = top + (float(y) + .5f) * sy - .5f;
            for (int x = 0; x < w; ++x) {
                const float u = left + (float(x) + .5f) * sx - .5f;
                const float px = a[0] * u + a[1] * v + a[2], py = a[3] * u + a[4] * v + a[5];
                float c[3];
                Cubic(src, (px + .5f) / float(step) - .5f, (py + .5f) / float(step) - .5f, c);
                if (e.graded) {
                    const float m = std::clamp((c[0] + c[1] + c[2]) / 3, 0.f, 255.f), g = Table(e.keep, m) / 4096;
                    for (int k = 0; k < 3; ++k) c[k] = std::clamp(Table(e.colour[k], m) / 64 + g * (c[k] - m), 0.f, 255.f);
                }
                if (e.veil >= 0) {
                    float t[3], o[3];
                    const float fx = (u + .5f - e.frame[0]) / e.frame[2] * float(veil.width) - .5f;
                    const float fy = (v + .5f - e.frame[1]) / e.frame[3] * float(veil.height) - .5f;
                    Linear(veil, fx, fy, o), Linear(through, fx, fy, t);
                    for (int k = 0; k < 3; ++k) c[k] = c[k] * t[1] / 200 + o[k];
                }
                pixels[size_t(y) * size_t(w) + size_t(x)] = Pack8(c);
            }
        }
    });
    if (e.graded) Finish(pixels, w, h, float(h) / e.frame[3], e);
    if (std::abs(light - 1) > .01f)
        Parallel((h + 63) / 64, [&](int band) {
            for (size_t i = size_t(band) * 64 * size_t(w); i < size_t(std::min(h, band * 64 + 64)) * size_t(w); ++i) {
                const uint32_t p = pixels[i];
                const float c[3] = {float(p & 255) * light, float(p >> 8 & 255) * light, float(p >> 16 & 255) * light};
                pixels[i] = Pack8(c);
            }
        });
    out.image.width = w, out.image.height = h;
    out.image.levels.push_back(std::move(pixels));
    Mips(out.image);
    out.extent = extent;
    return out;
}

Picture FromFile(std::span<const uint8_t> bytes, float extent, bool screen) {
    Picture out;
    int w = 0, h = 0, c = 0;
    if (bytes.empty() || !stbi_info_from_memory(bytes.data(), int(bytes.size()), &w, &h, &c) || w < 8 || h < 8 || w > 16384 || h > 16384)
        return out;
#ifdef __vita__
    if (int64_t(w) * h > 1400 * 1050) return out;  // its memory: the level is being loaded meanwhile
#endif
    std::unique_ptr<uint8_t, decltype(&stbi_image_free)> p(stbi_load_from_memory(bytes.data(), int(bytes.size()), &w, &h, &c, 4), stbi_image_free);
    if (!p) return out;
    const float own = float(w) / float(h) / (screen ? 4.f / 3 : 1.f);
    extent = own > 1 ? std::min(extent, own) : 1;
    const int nw = own > 1 ? std::clamp(int(std::lround(float(w) * extent / own)), 1, w) : w, skip = (w - nw) / 2;
    std::vector<uint32_t> pixels(size_t(nw) * size_t(h));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < nw; ++x) {
            const uint8_t* s = p.get() + (size_t(y) * size_t(w) + size_t(x + skip)) * 4;
            pixels[size_t(y) * size_t(nw) + size_t(x)] = uint32_t(s[0]) | uint32_t(s[1]) << 8 | uint32_t(s[2]) << 16 | 0x80000000u;
        }
    out.image.width = nw, out.image.height = h;
    out.image.levels.push_back(std::move(pixels));
    Mips(out.image);
    out.extent = extent;
    return out;
}

#ifndef FSW_MAP_PACK_TOOL
render::TextureId Create(Picture&& p) {
    auto& store = render::Textures();
    if (p.blocks.bytes.empty()) return store.create(p.image.width, p.image.height, std::move(p.image.levels));
#ifdef __vita__
    const auto id = store.createPrepared(p.image.width, p.image.height, unsigned(p.image.levels.size()), std::move(p.blocks));
    if (store.uploadNow(id)) return id;
    store.destroy(id);
#endif
    return 0;
}

float OutputExtent() {
    int w = 0, h = 0;
    ui::kbm::OutputSize(&w, &h);
    return w > 0 && h > 0 ? std::max(1.f, render::ComputeFrameLayout(w, h).hExtend) : 1.f;
}
int OutputLines() {
    int w = 0, h = 0;
    ui::kbm::OutputSize(&w, &h);
    if (w <= 0 || h <= 0) return 480;
    const int lines = int(std::lround(render::ComputeFrameLayout(w, h).rectH));
#ifdef __ANDROID__
    return std::clamp(lines, 240, 1440);  // phones and the Quest: memory
#else
    return std::clamp(lines, 240, 2160);
#endif
}
#endif

}  // namespace fsw::maps
