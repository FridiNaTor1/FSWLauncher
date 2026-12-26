// The wide satellite pictures (ui/map_pictures.h): the pack reads, damaged packs don't, every picture builds at several
// shapes with the original's part in its middle. `--data`: in FSW_TEST_INSTALL and FSW_TEST_PC_INSTALL every level's zoom finds its
// own pictures (77 without either). `--build DIR LINES EXTENT [NAME]` writes the pictures as raw RGBA (NAME.WxH.rgba) and
// tells the time each takes.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "bolt/mmifile.h"
#include "import/pc/pak.h"
#include "main/pakview.h"
#include "render/compact_texture.h"
#include "ui/map_pictures.h"
#include "ui/map_zoom.h"

static int g_failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++g_failures; } } while (0)

using namespace fsw;

static std::vector<uint8_t> ReadPack() {
    std::ifstream in(FSW_MAP_PACK, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

static void Pictures(const std::vector<uint8_t>& pack) {
    maps::SetPack({});
    CHECK(!maps::HavePack() && maps::Build(0, 1, 480).image.levels.empty());
    for (size_t cut : {size_t(3), size_t(19), size_t(200), size_t(20000), pack.size() / 2, pack.size() - 1}) {
        maps::SetPack({pack.data(), cut});
        CHECK(!maps::HavePack());
    }
    auto broken = pack;  // a photo index past the end
    maps::SetPack(broken);
    CHECK(maps::HavePack());
    broken[0] ^= 1;
    maps::SetPack(broken);
    CHECK(!maps::HavePack());
    // Other bytes in the lists and in the photos: refused, or built from what is there, or no picture. Never more than that.
    uint32_t random = 1;
    const auto next = [&](size_t n) { return size_t((random = random * 1664525 + 1013904223) >> 8) % n; };
    broken[0] ^= 1;
    int refused = 0, built = 0;
    for (int round = 0; round < 24; ++round) {
        auto other = broken;
        for (int i = 0; i < 4; ++i) other[next(round % 2 ? 120000 : other.size())] = uint8_t(next(256));
        maps::SetPack(other);
        if (!maps::HavePack()) { ++refused; continue; }
        for (int i = int(next(6)); i < maps::Count(); i += 6) built += !maps::Build(i, 2, 60).image.levels.empty();
    }
    std::printf("damaged packs: %d refused, %d pictures of the others built\n", refused, built);
    CHECK(built > 0);
    maps::SetPack(pack);
    CHECK(maps::Count() == 47);
    CHECK(maps::Build(-1, 1, 480).image.levels.empty() && maps::Build(maps::Count(), 1, 480).image.levels.empty());
    for (int i = 0; i < maps::Count(); ++i) {
        const auto narrow = maps::Build(i, 1, 240), wide = maps::Build(i, 2, 240), widest = maps::Build(i, 9, 240);
        CHECK(narrow.extent == 1 && std::abs(wide.extent - 2) < .01f && std::abs(widest.extent - 8.f / 3) < .01f);
        const auto &n = narrow.image, &w = wide.image;
        CHECK(n.levels.size() == 4 && n.levels[0].size() == size_t(n.width) * size_t(n.height));
        CHECK(n.height == w.height && std::abs(w.width - 2 * n.width) <= 2 && !(w.width - n.width & 1));
        // the middle of the wide one is the narrow one
        double difference = 0;
        const int skip = (w.width - n.width) / 2;
        for (int y = 0; y < n.height; ++y)
            for (int x = 0; x < n.width; ++x) {
                const uint32_t a = n.levels[0][size_t(y) * size_t(n.width) + size_t(x)];
                const uint32_t b = w.levels[0][size_t(y) * size_t(w.width) + size_t(x + skip)];
                difference += std::abs(int(a >> 8 & 255) - int(b >> 8 & 255));
                if (a >> 24 != 128) { CHECK(!"opaque"); return; }
            }
        CHECK(difference / double(n.width * n.height) < .5);
    }
    // A prepared install's textures have a palette or 16-bit colours instead of texels: found all the same.
    int found = 0;
    for (int i = 0; i < maps::Count(); ++i) {
        render::TextureImage plain = maps::Build(i, 1, 240).image;
        for (auto& level : plain.levels)
            for (uint32_t& c : level) c = (c & 0xf8f8f8) | 0x80000000;
        auto compact = std::make_shared<render::CompactTexture>();
        compact->encode(plain);
        CHECK(compact->stride < 4);
        render::TextureImage prepared;
        prepared.width = plain.width, prepared.height = plain.height;
        prepared.levels.resize(plain.levels.size());
        prepared.compact = compact;
        for (int slot = 0; slot <= maps::kScreenSlot; ++slot) {
            const int picture = maps::Find(slot, plain);
            found += picture >= 0;
            CHECK(maps::Find(slot, prepared) == picture);
            CHECK(maps::Light(picture, prepared) == maps::Light(picture, plain));
        }
        compact->bytes.resize(compact->bytes.size() / 9);
        prepared.compact = compact;
        CHECK(maps::Find(maps::kScreenSlot, prepared) < 0 && maps::Light(0, prepared) == 1);
    }
    std::printf("prepared: %d found\n", found);
    CHECK(found > 0);
    // an install's own picture: as wide as the screen and it allow
    CHECK(maps::FromFile({}, 2, false).image.levels.empty());
}

static int Data() {
    int installs = 0;
    for (const char* variable : {"FSW_TEST_INSTALL", "FSW_TEST_PC_INSTALL"}) {
        const char* install = std::getenv(variable);
        if (!install || !*install) continue;
        ++installs;
        MMI::SetBOLTPath(install);
        int found = 0, levels = 0;
        for (const std::string& name : ListFSWPaks()) {
            PakView pak;
            MapZoomData map;
            if (!pak.Load(ReadFSWFile(name.c_str())) || !DecodeMapZoom(pak.MapZoomBlock(), map)) continue;
            ++levels;
            std::string line = name + ":";
            for (int slot = 0; slot < 4; ++slot) {
                const int picture = maps::Find(slot, map.images[size_t(slot)]);
                CHECK(picture >= 0);
                found += picture >= 0;
                const std::string got = maps::Name(picture);
                CHECK(got.ends_with("-" + std::to_string(slot)) || got.starts_with("zoom-0"));
                line += " " + got;
                if (slot != 3 || got.empty()) continue;
                std::string level;
                for (char c : name.substr(0, name.find('.'))) level += char(std::tolower(uint8_t(c)));
                if (level.starts_with("chap")) level = "chapter" + level.substr(level.find_first_of("123456"));
                if (level.starts_with("train")) level = "training1";
                if (level == "dl3") level = "chapter3_1";  // Epilogue 3 has Chapter 5's pictures
                CHECK(got == level + "-3");
            }
            CHECK(maps::Find(4, map.images[4]) < 0 && maps::Find(3, map.images[4]) < 0);  // the mission's own maps stay
            std::puts(line.c_str());
        }
        std::printf("%s: %d levels, %d of %d pictures\n", variable, levels, found, levels * 4);
        CHECK(levels > 10);
    }
    return installs ? 0 : 77;
}

// The Vita's pack (tools/vita/map_pack.cpp): the same pictures and looks, read ready made, light and dark; damaged heads are
// refused. With a folder the pictures are written there as raw RGBA.
static void VitaPack(const std::vector<uint8_t>& pack, const std::string& file, const char* folder) {
    maps::SetPack(pack);
    const int count = maps::Count();
    CHECK(maps::SetFile(file) && maps::Count() == count && !maps::Threads());
    const auto decoded = [](const maps::Picture& p) {
        render::TextureImage out;
        const auto& i = p.image;
        CHECK(pc::decodePrepared({p.blocks.format, p.blocks.bits, p.blocks.offset, unsigned(i.width), unsigned(i.height), unsigned(i.levels.size()), p.blocks.bytes}, out));
        return out;
    };
    // the mean colour of a field of 32 x 32 over the picture
    const auto field = [](const render::TextureImage& p, int x, int y, int c) {
        const int x0 = x * p.width / 32, x1 = (x + 1) * p.width / 32, y0 = y * p.height / 32, y1 = (y + 1) * p.height / 32;
        double sum = 0;
        for (int j = y0; j < y1; ++j)
            for (int i = x0; i < x1; ++i) sum += p.levels[0][size_t(j) * size_t(p.width) + size_t(i)] >> (8 * c) & 255;
        return sum / ((x1 - x0) * (y1 - y0));
    };
    double worst = 0;
    for (int i = 0; i < count; ++i) {
        maps::SetPack(pack);
        const std::string name = maps::Name(i);
        const auto made = maps::Build(i, 1.334f, 544);
        CHECK(maps::SetFile(file) && maps::Name(i) == name);
        const auto read = maps::Build(i, 1, 1), dark = maps::Build(i, 1, 1, .7f);
        CHECK(std::abs(read.extent - made.extent) < .01f && read.image.width == 1024 && read.image.levels.size() == 4);
        const auto picture = decoded(read), darker = decoded(dark);
        if (picture.levels.empty() || darker.levels.empty()) return;
        double difference = 0, shade = 0;
        for (int f = 0; f < 32 * 32; ++f)
            for (int c = 0; c < 3; ++c) {
                const double is = field(picture, f % 32, f / 32, c);
                difference += std::abs(is - field(made.image, f % 32, f / 32, c)) / (32 * 32 * 3);
                shade += std::abs(is * .7 - field(darker, f % 32, f / 32, c)) / (32 * 32 * 3);
            }
        worst = std::max(worst, difference);
        CHECK(difference < 1.5 && shade < 2.5);
        if (folder)
            std::ofstream(std::string(folder) + "/" + name + ".1024x1024.rgba", std::ios::binary).write(reinterpret_cast<const char*>(picture.levels[0].data()), 1024 * 1024 * 4);
    }
    std::printf("the Vita's pictures: %d, at most %.2f of 255 beside the others\n", count, worst);
    const std::string broken = file + ".broken";
    std::vector<char> head(20000);
    std::ifstream(file, std::ios::binary).read(head.data(), std::streamsize(head.size()));
    const auto refused = [&](std::vector<char> bytes) {
        std::ofstream(broken, std::ios::binary).write(bytes.data(), std::streamsize(bytes.size()));
        CHECK(!maps::SetFile(broken) && !maps::HavePack());
    };
    refused({}), refused({head.begin(), head.begin() + 19}), refused({head.begin(), head.begin() + 300});
    for (size_t at : {size_t(4), size_t(8), size_t(20 + 24), size_t(20 + 28), size_t(20 + 36), size_t(20 + 40), size_t(20 + 44)}) {
        auto bytes = head;
        bytes[at + 3] = 0x7f;  // the version, the count, a picture's extent, width, levels, place and size
        refused(bytes);
    }
    // the head alone: no picture can be read
    std::ofstream(broken, std::ios::binary).write(head.data(), std::streamsize(head.size()));
    CHECK(maps::SetFile(broken) && maps::Build(3, 1, 544).image.levels.empty());
    std::remove(broken.c_str());
}

int main(int argc, char** argv) {
    const auto pack = ReadPack();
    maps::SetPack(pack);
    CHECK(maps::HavePack());
    if (argc > 1 && !std::strcmp(argv[1], "--data")) {
        const int code = Data();
        return g_failures ? 1 : code;
    }
    if (argc > 2 && !std::strcmp(argv[1], "--vita")) {
        VitaPack(pack, argv[2], argc > 3 ? argv[3] : nullptr);
        return g_failures != 0;
    }
    if (argc > 4 && !std::strcmp(argv[1], "--build")) {
        for (int i = 0; i < maps::Count(); ++i) {
            if (argc > 5 && std::string(maps::Name(i)).find(argv[5]) == std::string::npos) continue;
            const auto start = std::chrono::steady_clock::now();
            const auto p = maps::Build(i, float(std::atof(argv[4])), std::atoi(argv[3]));
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            size_t bytes = 0;
            for (const auto& l : p.image.levels) bytes += l.size() * 4;
            std::printf("%-24s %5d x %-5d %6.0f ms %6.1f MB\n", maps::Name(i), p.image.width, p.image.height, ms, double(bytes) / 1e6);
            std::ofstream(std::string(argv[2]) + "/" + maps::Name(i) + "." + std::to_string(p.image.width) + "x" + std::to_string(p.image.height) + ".rgba",
                          std::ios::binary).write(reinterpret_cast<const char*>(p.image.levels[0].data()), std::streamsize(p.image.levels[0].size() * 4));
        }
        return 0;
    }
    Pictures(pack);
    std::printf("map_pictures_tests: %d failures\n", g_failures);
    return g_failures != 0;
}
