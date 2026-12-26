// The Vita's pack of the satellite pictures, made from the other platforms' one while its package is built (cmake/vita.cmake):
// map_pack FSW/DATA/MAPS/maps.pack OUT. Every picture is built at twice the size of the Vita's screen, brought to 1024 x
// 1024 texels (the GPU's texture sizes) and stored as DXT1 blocks in the GPU's order, with its smaller levels: 0.7 MB
// that go from the card to the GPU as they are. Layout: notes/MAPS.md.
#define FSW_MAP_PACK_TOOL
#include "ui/map_pictures.cpp"

#include <cstdio>
#include <iterator>

#include "platform/texture_blocks.h"

using namespace fsw;

namespace {
constexpr int kSide = 1024, kLevels = 4;
// 960 x 544 shows 1.3235 widths of an original, 1280 x 720 (the PS TV) 1.3333
constexpr float kExtent = 1.334f;

// One axis to `to` texels: the cubic Catmull-Rom kernel, as wide as a new texel.
std::vector<float> Scale(const std::vector<float>& in, int across, int from, int to, bool rows) {
    std::vector<float> out(size_t(across) * size_t(to) * 3);
    const float ratio = float(from) / float(to), wide = std::max(1.f, ratio);
    maps::Parallel(to, [&](int i) {
        const float middle = (float(i) + .5f) * ratio - .5f;
        const int first = int(std::floor(middle - 2 * wide)) + 1, last = int(std::floor(middle + 2 * wide));
        std::vector<float> weight(size_t(last - first + 1));
        float sum = 0;
        for (int k = first; k <= last; ++k) {
            const float d = std::abs(float(k) - middle) / wide;
            const float w = d < 1 ? 1 + d * d * (1.5f * d - 2.5f) : d < 2 ? 2 + d * (-4 + d * (2.5f - .5f * d)) : 0;
            weight[size_t(k - first)] = w, sum += w;
        }
        for (int n = 0; n < across; ++n)
            for (int c = 0; c < 3; ++c) {
                float v = 0;
                for (int k = first; k <= last; ++k) {
                    const int at = std::clamp(k, 0, from - 1);
                    const size_t p = rows ? size_t(at) * size_t(across) + size_t(n) : size_t(n) * size_t(from) + size_t(at);
                    v += weight[size_t(k - first)] * in[p * 3 + size_t(c)];
                }
                const size_t p = rows ? size_t(i) * size_t(across) + size_t(n) : size_t(n) * size_t(to) + size_t(i);
                out[p * 3 + size_t(c)] = v / sum;
            }
    });
    return out;
}

std::vector<uint8_t> Blocks(const render::TextureImage& image) {
    const int w = image.width, h = image.height;
    std::vector<float> texels(size_t(w) * size_t(h) * 3);
    for (size_t i = 0; i < size_t(w) * size_t(h); ++i)
        for (int c = 0; c < 3; ++c) texels[i * 3 + size_t(c)] = float(image.levels[0][i] >> (8 * c) & 255);
    texels = Scale(Scale(texels, h, w, kSide, false), kSide, h, kSide, true);
    std::vector<uint8_t> level(size_t(kSide) * kSide * 4, 255), out;
    for (size_t i = 0; i < size_t(kSide) * kSide; ++i)
        for (size_t c = 0; c < 3; ++c) level[i * 4 + c] = uint8_t(std::clamp(texels[i * 3 + c], 0.f, 255.f) + .5f);
    for (int l = 0; l < kLevels; ++l) {
        const unsigned side = unsigned(kSide >> l), strip = 32;
        std::vector<uint8_t> blocks(size_t(side) * side / 2);
        maps::Parallel(int(side / strip), [&](int i) {
            const auto part = textures::encodeDxt1(std::span(level).subspan(size_t(i) * strip * side * 4, size_t(strip) * side * 4), side, strip);
            std::copy(part.begin(), part.end(), blocks.begin() + std::ptrdiff_t(size_t(i) * part.size()));
        });
        out.resize(out.size() + blocks.size());
        vita::SwizzleBlocks(blocks.data(), out.data() + out.size() - blocks.size(), side, side, 8, true);
        level = textures::halve(level, side, side);
    }
    return out;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) return std::fprintf(stderr, "map_pack IN OUT\n"), 2;
    std::ifstream in(argv[1], std::ios::binary);
    const std::vector<uint8_t> source{std::istreambuf_iterator<char>(in), {}};
    maps::SetPack(source);
    if (!maps::HavePack()) return std::fprintf(stderr, "%s: no pack of pictures\n", argv[1]), 1;
    const uint32_t count = uint32_t(maps::Count()), looks = uint32_t(maps::gPack.looks.size());
    std::vector<uint8_t> head, data;
    const auto put = [&head](const auto& v) {
        const auto* p = reinterpret_cast<const uint8_t*>(&v);
        head.insert(head.end(), p, p + sizeof v);
    };
    const uint32_t start = (20 + count * 48 + looks * 196 + 63) & ~63u;
    std::vector<maps::Ready> ready;
    for (uint32_t i = 0; i < count; ++i) {
        const auto picture = maps::Build(int(i), kExtent, 1088);
        if (picture.image.levels.empty()) return std::fprintf(stderr, "%s: can't be built\n", maps::Name(int(i))), 1;
        const auto blocks = Blocks(picture.image);
        maps::Ready r;
        std::memcpy(r.name, maps::Name(int(i)), 24);
        r.extent = picture.extent, r.width = r.height = kSide, r.levels = kLevels;
        r.offset = start + uint32_t(data.size()), r.size = uint32_t(blocks.size());
        if (r.size != maps::BlocksOf(r)) return std::fprintf(stderr, "a wrong size\n"), 1;
        data.insert(data.end(), blocks.begin(), blocks.end());
        data.resize((data.size() + 63) & ~size_t(63));
        ready.push_back(r);
    }
    head.insert(head.end(), {'F', 'S', 'W', 'M'});
    for (uint32_t v : {2u, count, looks, start + uint32_t(data.size())}) put(v);
    for (const auto& r : ready) {
        head.insert(head.end(), r.name, r.name + 24);
        put(r.extent), put(r.width), put(r.height), put(r.levels), put(r.offset), put(r.size);
    }
    for (const auto& l : maps::gPack.looks) put(uint16_t(l.picture)), put(uint16_t(l.slot)), put(l.rgb);
    head.resize(start);
    std::ofstream out(argv[2], std::ios::binary);
    out.write(reinterpret_cast<const char*>(head.data()), std::streamsize(head.size()));
    out.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
    out.close();
    return out ? 0 : 1;
}
