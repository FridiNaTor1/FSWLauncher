// Ten Hammers' file readers: synthetic files and damaged ones; --data: every file of the install FSW_TEST_TH_INSTALL.
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <random>
#include <set>

#include <zlib.h>

#include "import/canonical.h"
#include "import/cinematic.h"
#include "import/content_number.h"
#include "import/corrections.h"
#include "import/ps2disc.h"
#include "import/simulation.h"
#include "import/sound.h"
#include "import/level.h"
#include "import/leveldata.h"
#include "import/text.h"
#include "import/menu.h"
#include "import/menu_pages.h"
#include "media/bink.h"
#include "import/uifont.h"
#include "import/wld.h"
#include "import/world.h"
#include "interface/crc.h"
#include "installed.h"
#include "test_pak.h"

namespace fs = std::filesystem;
using namespace fswth::import;
using namespace fsw::import::xbox;

using namespace fswth::test;

void MeshRules();                      // mesh_tests.cpp
void MeshData(const std::string& name, const WldPak& pak);
void LevelRules();                     // level_tests.cpp
void LevelData(const std::string& name, const WldPak& pak);
void AnimationRules();                 // animation_tests.cpp
void AnimationData(const std::string& name, const WldPak& pak);
void LevelDataRules();                 // leveldata_tests.cpp
void LevelDataData(const std::string& name, const WldPak& pak);
void SceneRules();                     // scene_tests.cpp
void SoundData(const std::string& name, const WldPak& pak, const fs::path& root);
void ScenePlaceData(const std::string& name, const WldPak& pak, const fs::path& root);
void DiscData(const fs::path& root, const WldPak& shell);
void PreparedRules();                  // prepared_tests.cpp
void PreparedSounds();
void PreparedTrees();
void PreparedData(const std::string& name, const Buffer& file, Bytes shared, const WldPak* ps2 = nullptr);

namespace {
void PakRules() {
    const TestPak t;
    const Buffer sharedFile = SharedTextures(t.texels);
    MainTex shared;
    std::string error;
    CHECK(shared.load(sharedFile, &error) && shared.entries().size() == 1);
    for (bool zipped : {false, true}) {
        const Buffer f = t.file(zipped);
        WldPak pak;
        CHECK(pak.load(f, &error));
        CHECK(pak.count(TEXTURE) == 2 && pak.shell());
        CHECK(pak.names().size() == 1 && pak.names()[0] == "a_name");
        CHECK(pak.isPointer(0x60 + 0x5c) && !pak.isPointer(0x60));
        CHECK(pak.findSurface(CalcLowerCRC("A_Name")) == 0 && pak.surfaceTexture(0) == 1 && pak.findSurface(5) == -1);
        fsw::render::TextureImage image;
        CHECK(pak.decodeTexture(0, image) && image.width == 4 && image.height == 2);
        // Morton order: x bit 0, y bit 0, x bit 1; stored B G R A
        CHECK(image.levels[0][1] == (6u | 5u << 8 | 4u << 16 | 4u << 24));
        CHECK(image.levels[0][4] == (10u | 9u << 8 | 8u << 16 | 6u << 24));
        CHECK(image.levels[0][2] == (18u | 17u << 8 | 16u << 16 | 10u << 24));
        CHECK(!pak.decodeTexture(1, image));  // not filled in yet
        CHECK(pak.loadTextures(shared, &error) && pak.decodeTexture(1, image));
        CHECK((image.levels[0][0] & 0xffffff) == (253u | 254u << 8 | 255u << 16));
        UIText ui;
        CHECK(ReadUIText(pak, "German", ui, &error) && ui.lines.size() == 2);  // falls back to English
        CHECK(ui.find("UI.One") && ToUtf8(*ui.find("ui.one")) == "a\xc3\xa9" && ToUtf8(*ui.find("ui.two")) == "c");
        CHECK(!ui.find("ui.three"));
    }
    // damaged files: never read out of bounds, never accepted with a broken header
    Buffer f = t.file(true);
    WldPak pak;
    for (size_t n : {size_t(0), size_t(4), size_t(0x7ff), size_t(0x800), size_t(0x810), f.size() - 1})
        CHECK(!pak.load(Bytes(f).first(n), &error) && !error.empty());
    f[0x100] ^= 1;
    CHECK(!pak.load(f) && pak.sys().empty());
    std::mt19937 random(7);
    for (int round = 0; round < 4000; ++round) {
        TestPak bad = t;
        for (int k = 0; k < 1 + round % 3; ++k) {
            if (random() % 2) {
                auto it = bad.header.begin();
                std::advance(it, random() % bad.header.size());
                it->second = random() % 3 ? random() % 0x500 : random();
            } else {
                bad.sys[random() % bad.sys.size()] = uint8_t(random());
            }
        }
        const Buffer file = bad.file(round & 1);
        if (!pak.load(file)) continue;
        (void)pak.loadTextures(shared);
        fsw::render::TextureImage image;
        for (uint32_t i = 0; i < pak.count(TEXTURE); ++i) pak.decodeTexture(i, image);
        for (uint32_t i = 0; i < pak.count(SURFACE); ++i) pak.surfaceTexture(i);
        UIText ui;
        VOText vo;
        MovieText movies;
        ReadUIText(pak, "English", ui);
        ReadVOText(pak, "English", vo);
        ReadMovieText(pak, "English", movies);
    }
    // a texture main.tex lacks or has damaged
    CHECK(pak.load(t.file(false)));
    MainTex none;
    CHECK(!pak.loadTextures(none, &error) && error.find("main.tex") != std::string::npos);
    Buffer broken = sharedFile;
    broken[70] ^= 0x10;
    MainTex damaged;
    CHECK(damaged.load(broken) && !pak.loadTextures(damaged, &error));
    broken = sharedFile;
    broken[17] ^= 1;
    CHECK(!damaged.load(broken) && damaged.entries().empty());
}

// A picture's neighbours are alike: with the texels in a wrong order they are less so.
bool InOrder(const fsw::render::TextureImage& image) {
    const auto w = unsigned(image.width), h = unsigned(image.height);
    const auto& texels = image.levels[0];
    std::vector<uint32_t> to(texels.size()), from(texels.size());
    for (unsigned y = 0; y < h; ++y)
        for (unsigned x = 0; x < w; ++x) {
            const uint32_t other = SwizzleIndex(x, y, 0, w, h, 1);
            to[other] = texels[y * w + x], from[y * w + x] = texels[other];
        }
    const auto rough = [&](const std::vector<uint32_t>& t) {
        uint64_t sum = 0;
        for (unsigned y = 1; y < h; ++y)
            for (unsigned x = 1; x < w; ++x)
                for (unsigned c = 0; c < 32; c += 8)
                    for (const uint32_t beside : {t[y * w + x - 1], t[(y - 1) * w + x]})
                        sum += uint64_t(std::abs(int(t[y * w + x] >> c & 255) - int(beside >> c & 255)));
        return sum;
    };
    const uint64_t is = rough(texels);
    return is <= rough(to) && is <= rough(from);
}

void VolumeRules() {
    Buffer data(4 * 2 * 2);
    for (size_t i = 0; i < data.size(); ++i) data[i] = uint8_t(i);
    Volume v;
    CHECK(DecodeVolume(data, 0x10039 | 2 << 20 | 1 << 24 | 1 << 28, v, true) && v.width == 4 && v.depth == 2);
    CHECK(v.texels[1] == 1 && v.texels[4] == 2 && v.texels[8] == 4 && v.texels[2] == 8);
    CHECK(!DecodeVolume(Bytes(data).first(15), 0x10039 | 2 << 20 | 1 << 24 | 1 << 28, v, true));
    CHECK(DecodeVolume(data, 0x10039 | 2 << 20 | 1 << 24 | 1 << 28, v, false) && v.texels == data);  // as the PC has them
}

Buffer TestFont() {
    Buffer f;
    const uint32_t head[] = {3, 5, 4, 1, 3, 8, 8};
    for (int i = 0; i < 7; ++i) Put(f, 4 * i, head[i]);
    auto add = [&](uint16_t code, unsigned row, unsigned x, unsigned plane, unsigned width) {
        f.push_back(uint8_t(code)), f.push_back(uint8_t(code >> 8));
        const unsigned place = row | x << 6;
        f.push_back(uint8_t(place)), f.push_back(uint8_t(place >> 8)), f.push_back(uint8_t(plane | width << 2));
    };
    add(0, 0, 0, 0, 2), add('A', 0, 3, 1, 4), add(0x416, 1, 2, 3, 5);
    while (f.size() & 3) f.push_back(0);
    for (int i = 0; i < 64; ++i) f.push_back(uint8_t(i * 4 + 1));
    return f;
}
void FontRules() {
    const Buffer f = TestFont();
    UIFont font;
    CHECK(font.read(f) && font.chars.size() == 3 && font.height == 5);
    CHECK(font.find('A').width == 4 && font.find('B').code == 0 && font.find(0x416).plane == 3);
    const auto low = font.cell(font.find(0x416));
    CHECK(low.x == 2 && low.y == 4 && low.height == 3 && low.top == 1);
    const auto image = font.planes();
    CHECK(image.height == 32 && image.levels[0].size() == 256);
    CHECK(image.levels[0][0] >> 24 == 43 && image.levels[0][64] >> 24 == 0);
    // stored in Morton order: texel (1, 0) is byte 1, (0, 1) byte 2, (3, 0) byte 5
    CHECK(font.bitmap[1] == 5 && font.bitmap[8] == 9 && font.bitmap[3] == 21);
    for (size_t n = 0; n < f.size(); ++n) CHECK(!font.read(Bytes(f).first(n)));
    // The PC's: 16 bits for a texel, row by row, four for every plane
    Buffer pc(f.begin(), f.end() - 64);
    for (int i = 0; i < 64; ++i) {
        const unsigned v = i == 1 ? 0x0777 | 0x5000 : i == 2 ? 0x0fca : 0x0777;
        pc.push_back(uint8_t(v)), pc.push_back(uint8_t(v >> 8));
    }
    CHECK(font.read(pc) && font.chars.size() == 3 && font.bitmap[0] == 0 && font.bitmap[1] == 0x40 && font.bitmap[2] == 0x39);
    std::mt19937 random(3);
    for (int round = 0; round < 4000; ++round) {
        Buffer bad = f;
        bad[random() % 44] = uint8_t(random());
        if (font.read(bad)) (void)font.planes();
    }
}

// One menu with an image and a button that has a text.
Buffer TestMenu(bool pc = false) {
    Buffer f;
    auto u8 = [&](unsigned v) { f.push_back(uint8_t(v)); };
    auto u32 = [&](uint32_t v) { Put(f, f.size(), v); };
    auto text = [&](std::string_view s) { u32(uint32_t(s.size() + 1)); f.insert(f.end(), s.begin(), s.end()); u8(0); };
    auto common = [&](unsigned type, uint32_t name, uint32_t children) {
        for (int i = 0; i < 16; ++i) u32(i % 5 ? 0 : 0x3f800000);
        u8(type), u32(1), u32(name), u32(0x44200000), u32(0x43f00000), u32(0xffffffff);
        for (int i = 0; i < 3; ++i) u32(MenuControl::kNone);
        u32(0x260), u8(0), u32(children), u8(1), u8(1), u32(0), u32(0), u32(0);
    };
    u32(0), u32(13), u32(1);
    u32(77), common(3, 0x1234, 2);
    u8(2), text("SHL_BACKGROUND"), u8(1), u8(0), u32(3), common(2, 2, 0);
    u8(7), u32(0x99), common(7, 3, 1);
    u8(1), text("Font12"), u32(5), u32(1), u32(0), u8(2), u32(420);
    if (pc) u32(9);
    common(1, 4, 0);
    return f;
}
void MenuRules() {
    const Buffer f = TestMenu();
    MenuFile menu;
    CHECK(menu.read(f) && menu.menus.size() == 1 && menu.find(0x1234) && !menu.find(1));
    const auto& page = menu.menus.at(0);
    CHECK(page.backMenu == 77 && page.width == 640 && page.children.size() == 2 && page.flags == 0x260);
    CHECK(page.children[0].texture == "SHL_BACKGROUND" && page.children[0].fullScreen && page.children[0].tileType == 3);
    CHECK(page.children[1].nextMenu == 0x99 && page.children[1].children.at(0).font == "Font12");
    CHECK(page.children[1].children[0].maxPixelsOnALine == 420 && page.children[1].children[0].textFlags == 2);
    for (size_t n = 0; n < f.size(); ++n) CHECK(!menu.read(Bytes(f).first(n)) && menu.menus.empty());
    std::mt19937 random(5);
    for (int round = 0; round < 20000; ++round) {
        Buffer bad = f;
        for (int k = 0; k < 3; ++k) bad[random() % bad.size()] = uint8_t(random());
        (void)menu.read(bad);
    }

    // The PC's has one number more in a text; written it is the Xbox's
    CHECK(menu.read(f) && !menu.pc && menu.write() == f);
    CHECK(menu.read(TestMenu(true)) && menu.pc && menu.write() == f);

    // The pages all copies get: once made they stay the same
    for (const bool mission : {false, true}) {
        MenuFile pages;
        StandardPages(pages, mission);
        const Buffer once = pages.write();
        CHECK(menu.read(once) && menu.menus.size() == pages.menus.size() && menu.write() == once);
        CHECK(menu.find(CalcLowerCRC("AudioOptionsUI")) && !menu.find(CalcLowerCRC("MainMenuUI")) == mission);
        StandardPages(menu, mission);
        CHECK(menu.write() == once);
    }
}

// The pages of the PC and the PS2 get the program's numbers and what it needs besides
bool Read(const fs::path& file, Buffer& out) {
    std::ifstream in(file, std::ios::binary);
    out.assign(std::istreambuf_iterator<char>(in), {});
    return !out.empty();
}
std::vector<fs::path> Files(const fs::path& dir, const char* extension) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(dir, ec))
        if (e.path().extension() == extension) out.push_back(e.path());
    std::sort(out.begin(), out.end());
    return out;
}

// The loose movies and the two logo movies shell.pak carries: size, length and sound, and the first second decoded.
void Movies(const fs::path& root) {
    if (!fsw::media::Bink::available()) return void(std::cout << "movies skipped: built without the Bink decoder\n");
    auto check = [](const std::string& name, const fs::path& path, Bytes inside) {
        fsw::media::Bink movie;
        const bool open = movie.open(path, inside);
        int frames = 0;
        size_t samples = 0;
        while (open && frames < 30 && movie.next()) ++frames, samples += movie.pcm.size() / 2;
        if (!open || movie.width < 64 || movie.height < 64 || movie.fps < 10 || frames < std::min(30, movie.frames) || !samples)
            std::cerr << name << ": " << movie.width << "x" << movie.height << ", " << frames << " of " << movie.frames << " frames, "
                      << samples << " samples\n", ++failures;
        else
            std::cout << name << ": " << movie.width << "x" << movie.height << ", " << movie.frames << " frames at " << movie.fps << "\n";
    };
    const auto movies = Files(root / "video", ".bik");
    for (const auto& path : movies) check(path.filename().string(), path, {});
    Buffer file;
    WldPak shell;
    CHECK(Read(root / "chapters" / "shell.pak", file) && shell.load(file));
    // The PC has two more films of companies, its own logos not in the pak, and neither attract films nor the drills 20 to 25.
    const bool pc = shell.findFile("pc_controls.ini");
    CHECK(movies.size() == (pc ? 33 : 37));
    if (pc) return;
    for (const char* name : {"Pandemic.bik", "THQ.bik"}) {
        const auto* inside = shell.findFile(name);
        CHECK(inside);
        if (inside) check(name, name, inside->data);
    }
}

// Who reads which file of a pak. A file nobody knows is an error, a text table is named with the manager that parses it.
void Coverage(const std::string& name, const WldPak& pak, std::map<std::string, std::map<std::string, int>>& readers) {
    static const std::map<std::string, std::vector<const char*>> kKnown{
        {"text.h", {"English.ui", "English.vo", "English.mov", "French.ui", "French.vo", "French.mov", "German.ui", "German.vo", "German.mov",
                    "Italian.ui", "Italian.vo", "Italian.mov"}},
        {"text.h, only the PC's", {"Japanese.ui", "Japanese.vo", "Japanese.mov", "Polish.ui", "Polish.vo", "Polish.mov", "Russian.ui", "Russian.vo",
                                   "Russian.mov", "Czech.ui", "Czech.vo", "Czech.mov"}},
        {"nobody, only the PC's", {"pc_controls.ini", "pc_radials.ini"}},
        {"uifont.h", {"japanese.fnt", "japanesew.fnt", "console.fnt", "consolew.fnt", "bookantiguabold12.fnt", "bookantiguabold12w.fnt", "bookantiguabold14.fnt",
                      "bookantiguabold14w.fnt", "myriadwebbold12.fnt", "myriadwebbold12w.fnt", "myriadwebbold14.fnt", "myriadwebbold14w.fnt"}},
        {"menu.h", {"menu.ui"}},
        {"menuanim.h", {"Shell.mbk"}},
        {"media/bink.h", {"Pandemic.bik", "THQ.bik"}},
        {"sound.h", {"ingame-mem.xwb", "shell-mem.xwb", "ui-mem.xwb"}},
        {"leveldata.h", {"level.cell", "level.occ", "level.smp", "level.ltr"}},
        {"collision.h", {"level.mopp", "havok_temp"}},
        {"text, read by its manager", {"Sides.csv", "VOAI.csv", "feats.csv", "ai.ini", "camera.ini", "console.ini", "health.ini", "rules.ini", "score.ini",
                  "tanks.ini", "ui.ini", "xbox_controls.ini", "xbox_radials.ini", "battledrills.dat", "bonus.dat", "credits.dat", "level.sky"}},
    };
    std::map<uint32_t, std::pair<std::string, std::string>> known;
    for (const auto& [reader, files] : kKnown)
        for (const char* f : files) known[CalcLowerCRC(f)] = {reader, f};
    known[0x8d96dccf] = {"nobody, only the PC's", "a second battledrills.dat"};
    std::string world = fs::path(name).stem().string();
    known[CalcLowerCRC(world.c_str())] = {"world.h", "the world"};
    for (const auto* files : {&pak.tempFiles(), &pak.memFiles()})
        for (const auto& f : *files) {
            const auto it = known.find(f.crc);
            VehicleStream stream;
            std::string error;
            if (it != known.end()) ++readers[it->second.first][it->second.second];
            else if (stream.read(f.data, &error)) ++readers["leveldata.h"]["*.stream, version " + std::to_string(stream.version)];
            else ++failures, std::cerr << name << ": nobody reads the file " << std::hex << f.crc << std::dec << " of " << f.data.size() << " bytes (" << error << ")\n";
        }
    // the tables the readers do not take, with what they hold
    for (int t = 0; t < OBJ_TYPE_COUNT; ++t) {
        const TObjType type = TObjType(t);
        switch (type) {
        case LIGHT_DESCRIPTOR: case WAVE_BANK: case CVOXEL_OBJECT: case RAW_DATA: case ZERO_SKIN_MESH_PC: case CWINDOWS:
            readers["tables without a reader"][TypeName(type)] += int(pak.count(type));
            break;
        default: break;
        }
    }
}

// Differences between units, their file, and a file that is damaged
void CorrectionRules() {
    // A clip's unit: the time and the tracks' keys; here one track, all of it falling and rising
    const auto clip = [](uint16_t rotations, uint16_t positions, int16_t by) {
        std::vector<uint8_t> out(24);
        const auto put = [&](auto v) { out.insert(out.end(), reinterpret_cast<const uint8_t*>(&v), reinterpret_cast<const uint8_t*>(&v) + sizeof v); };
        const uint32_t track = 8 + (rotations * 8u + positions * 6u + 3) / 4 * 4;
        put(20 + track), put(1u), put(0u), put(20u), put(20 + track), put(rotations), put(positions), put(7u);
        for (int k = 0; k < rotations * 4 + positions * 3; ++k) put(int16_t(k * k * by));
        out.resize((out.size() + 3) / 4 * 4);
        return out;
    };
    std::vector<uint8_t> far(4000), near;
    for (size_t i = 0; i < far.size(); ++i) far[i] = uint8_t(i * i >> 3);
    near = far, near[100] ^= 1, near.insert(near.begin() + 2000, {1, 2, 3, 4}), near.erase(near.begin() + 40, near.begin() + 48);
    const std::vector<SimUnit> own = {{SimPart::World, 0, 0, far}, {SimPart::Clips, 5, 6, clip(4, 2, 3)}, {SimPart::Props, 9, 0, {1, 2, 3, 4}}, {SimPart::Props, 10, 0, {5}}};
    const std::vector<SimUnit> common = {{SimPart::World, 0, 0, near}, {SimPart::Clips, 5, 6, clip(9, 3, 2)}, {SimPart::Props, 9, 0, {1, 2, 3, 4}}, {SimPart::Props, 11, 0, {6, 7}}};
    Corrections made, read;
    // The same prop is another one in the next level; there it hangs elsewhere, and the third level leaves it as it is.
    const std::vector<SimUnit> next = {{SimPart::Props, 9, 0, {1, 2, 3, 9}}, {SimPart::Props, 11, 0, {6, 8}}};
    CHECK(made.add(77, own, common) && made.add(79, {own[2]}, next) && made.add(80, {own[2]}, {own[2]}) && !made.add(78, {own[2], own[2]}, common));
    made.finish();
    const auto file = made.save();
    CHECK(read.load(file) && !read.empty() && file.size() < 1600);
    std::vector<uint8_t> out;
    CHECK(read.change(77, own[0], out) && out == near);
    CHECK(read.change(77, own[1], out) && out == common[1].data);
    CHECK(!read.change(77, own[2], out) && !read.change(77, common[0], out));
    CHECK(read.change(79, own[2], out) && out == next[0].data && !read.change(80, own[2], out) && read.change(80, own[0], out) && out == near);
    std::vector<SimKey> names;
    CHECK(read.names(77, own, names) && names.size() == 4 && names[3] == KeyOf(common[3]) && !read.names(78, own, names));
    CHECK(read.added(77, names[3]) && *read.added(77, names[3]) == common[3].data && !read.added(77, names[0]));
    CHECK(read.added(79, names[3]) && *read.added(79, names[3]) == next[1].data);
    for (size_t n = 0; n < file.size(); n += 7) CHECK(!read.load(std::span(file).first(n)));
    for (size_t n = 0; n < file.size(); ++n) {  // wrong bytes: refused, or units of any kind, but no crash
        auto wrong = file;
        wrong[n] ^= 0x55;
        if (read.load(wrong))
            for (const SimUnit& u : own) read.change(77, u, out);
    }
    CHECK(read.load(file));
    CHECK(!BuiltInCorrections().empty());
}

// Objects that only this copy has are not found under a name that the others have for another one (the game looks for the
// place of a hand or a muzzle by its name, below first).
void OwnObjects(const WldPak& pak) {
    ObjectTree tree;
    std::string error;
    if (pak.shell()) return;
    CHECK(tree.read(pak, &error));
    for (const auto& mesh : tree.meshes) {
        std::set<uint32_t> common, own;
        const auto walk = [&](int object, bool mine, const auto& self) -> void {
            for (; object >= 0; object = tree.objects[size_t(object)].sibling) {
                const Object& o = tree.objects[size_t(object)];
                const bool m = mine || o.flags & Object::kOwn;
                (m ? own : common).insert(o.nameCrc);
                self(o.child, m, self);
            }
        };
        walk(mesh.object, false, walk);
        for (const uint32_t name : own) CHECK(!common.contains(name));
    }
}

// Whatever a copy lacks: nobody runs into something that can't be seen.
void Unseen(const WldPak& pak) {
    std::vector<uint32_t> names;
    std::string error;
    const std::string_view level = LevelName(pak);
    if (level.empty()) return;
    CHECK(UnseenThings(pak, level, names, &error));
    for (const uint32_t name : names) {
        std::cerr << level << ": " << std::hex << name << std::dec << " is solid and has no picture\n";
        ++failures;
    }
}

// A compact pak, written and read again, says the same as the pak itself.
void CompactData(const std::string& name, const WldPak& pak, Bytes file) {
    WldPak packed, again;
    std::string error;
    std::vector<uint8_t> head;
    if (!packed.load(file, &error) || !packed.compact(&error) || !packed.save(head) ||
        !again.restore(head, {packed.sys().begin(), packed.sys().end()}, {packed.tail().begin(), packed.tail().end()}, &error)) {
        std::cerr << name << ": compact: " << error << "\n", ++failures;
        return;
    }
    const auto same = [&](const std::string& what, bool good) {
        if (!good) std::cerr << name << ": compact: other " << what << "\n", ++failures;
    };
    if (!pak.shell()) {
        const std::string level = fs::path(name).stem().string();
        ContentNumber a, b;
        const bool good = AddLevelContent(pak, level, a, &error) && AddLevelContent(again, level, b, &error) && a.parts.size() == b.parts.size();
        same("content", good);
        for (size_t i = 0; good && i < a.parts.size(); ++i) same(a.parts[i].what, a.parts[i].number == b.parts[i].number);
        fsw::scene::LightTree lights[2];
        same("light tree", ReadLightTree(pak, lights[0], &error) == ReadLightTree(again, lights[1], &error) && std::ranges::equal(lights[0].segments, lights[1].segments, {}, &fsw::scene::LightTree::Segment::mesh, &fsw::scene::LightTree::Segment::mesh));
    }
    for (int i = 0; i < OBJ_TYPE_COUNT; ++i) {
        const TObjType type = TObjType(i);
        if (type == TEXTURE || type == VERTEX_BUFFER || type == INDEX_BUFFER || type == RENDER_COOKIE) continue;
        same(TypeName(type), pak.count(type) == again.count(type) && pak.stride(type) == again.stride(type));
    }
    same("names", pak.names() == again.names());
    same("Havok data", pak.havokData().size() == again.havokData().size());  // (its pointers moved; "content" reads it)
    const std::pair<const std::vector<WldPak::File>&, const std::vector<WldPak::File>&> lists[] = {{pak.tempFiles(), again.tempFiles()}, {pak.memFiles(), again.memFiles()}};
    for (const auto& [a, b] : lists) {
        auto all = a;  // but the collision's trees, which the game does not use
        for (const char* trees : {"level.mopp", "havok_temp"})
            if (const auto* file = pak.findFile(trees)) std::erase_if(all, [&](const auto& f) { return f.crc == file->crc; });
        same("files", std::ranges::equal(all, b, [](const auto& x, const auto& y) { return x.crc == y.crc && std::ranges::equal(x.data, y.data); }));
    }
    std::vector<MaterialDesc> materials[2];
    same("materials", ReadMaterials(pak, materials[0], &error) == ReadMaterials(again, materials[1], &error) && materials[0].size() == materials[1].size());
    for (size_t i = 0; i < std::min(materials[0].size(), materials[1].size()); ++i)
        if (materials[0][i].nameCrc != materials[1][i].nameCrc || materials[0][i].textures != materials[1][i].textures) return same("materials", false);
    for (const char* language : {"English", "French", "German", "Italian"}) {
        UIText ui[2];
        VOText vo[2];
        MovieText movies[2];
        same("texts", ReadUIText(pak, language, ui[0]) == ReadUIText(again, language, ui[1]) && ui[0].lines == ui[1].lines);
        same("voice texts", ReadVOText(pak, language, vo[0]) == ReadVOText(again, language, vo[1]) && vo[0].lines.size() == vo[1].lines.size());
        same("film texts", ReadMovieText(pak, language, movies[0]) == ReadMovieText(again, language, movies[1]) && movies[0].sets.size() == movies[1].sets.size());
    }
    std::vector<PakSoundBank> banks[2];
    same("sound banks", ReadPakSoundBanks(pak, banks[0], &error) == ReadPakSoundBanks(again, banks[1], &error) &&
        std::ranges::equal(banks[0], banks[1], [](const auto& a, const auto& b) { return a.nameCrc == b.nameCrc && std::ranges::equal(a.data, b.data); }));
    size_t clips = 0;
    for (uint32_t i = 0; i < pak.count(ANIMATION_SET); ++i) {
        AnimationSetFile files[2];
        fsw::scene::AnimationSet sets[2];
        if (!files[0].read(pak, i, &error) || !files[1].read(again, i, &error) || !UnpackSet(files[0], sets[0], &error) ||
            !UnpackSet(files[1], sets[1], &error) || sets[0].anims.size() != sets[1].anims.size()) return same("animation sets", false);
        for (size_t k = 0; k < sets[0].anims.size(); ++k, ++clips) {
            const auto &a = sets[0].anims[k], &b = sets[1].anims[k];
            const auto &x = files[0].clips[k], &y = files[1].clips[k];
            const auto keys = [](const auto& t, const auto& u) { return t.rot == u.rot && t.pos == u.pos && t.scale == u.scale; };
            const auto events = [](const auto& e, const auto& f) { return !std::memcmp(&e, &f, sizeof e); };
            same("clips", std::ranges::equal(a.tracks, b.tracks, keys) && std::ranges::equal(a.events, b.events, events) && a.duration == b.duration &&
                x.primary == y.primary && x.rootTravelLength == y.rootTravelLength && !y.compressed && !y.interleaved && !y.shift &&
                reinterpret_cast<uintptr_t>(y.packed.data()) % 4 == reinterpret_cast<uintptr_t>(again.sys().data()) % 4);
        }
    }
    std::cout << name << ": compact: " << pak.sys().size() << " + " << pak.phys().size() << " bytes, now " << again.sys().size()
              << " with " << clips << " clips, and " << again.tail().size() << " for the load\n";
}

// The number two machines compare: what is only seen, heard or read does not change it, what the simulation reads does.
void ContentData(const std::string& name, WldPak& pak, const fs::path& root) {
    const std::string level = fs::path(name).stem().string();
    std::string error;
    const auto number = [&] {
        ContentNumber n;
        CHECK(AddLevelContent(pak, level, n, &error));
        return n;
    };
    const auto start = std::chrono::steady_clock::now();
    ContentNumber all = number();
    const uint32_t before = all.total();
    for (const auto& path : {root / "cinematics" / (level + ".cin"), root / "cinematics" / "common.cin"}) {
        Buffer file;
        CinematicFile scenes;
        if (!Read(path, file)) continue;
        CHECK(scenes.read(file, &error) && AddCinematicContent(scenes, all, &error));
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    std::cout << name << ": content" << std::hex;
    for (const auto& part : all.parts) std::cout << " " << part.what << " " << part.number;
    std::cout << std::dec << ", " << int(ms) << " ms\n";
    // The views are of the pak's own memory.
    const auto changed = [&](Bytes data, size_t at) {
        if (at >= data.size()) return false;
        uint8_t& byte = const_cast<uint8_t&>(data[at]);
        byte ^= 1;
        ContentNumber n;
        const bool result = !AddLevelContent(pak, level, n, &error) || n.total() != before;
        byte ^= 1;
        return result;
    };
    const auto file = [&](const char* what) {
        const auto* f = pak.findFile(what);
        CHECK(f);
        return f ? f->data : Bytes{};
    };
    for (const char* seen : {"English.ui", "French.vo", "Italian.mov", "camera.ini", "ui.ini", "level.sky", "level.smp", "ingame-mem.xwb"})
        CHECK(!changed(file(seen), 40));
    uint32_t packed;
    for (uint32_t i = 0; i < pak.count(TEXTURE); i += 50) {
        Bytes data;
        if (!pak.textureInfo(i, &packed, &data) || data.empty()) continue;
        // Clips lie in between some of them, eight bytes of every sixteen.
        const size_t middle = data.size() / 32 * 16;
        CHECK(!changed(data, middle) || !changed(data, middle + 8));
    }
    World world;
    CHECK(world.read(file(level.c_str()), &error));
    bool soldier = false;
    for (const auto& chunk : world.chunks) {
        if (chunk.tag == WorldTag("LGHT")) CHECK(!changed(chunk.data, 0));
        if (chunk.tag != WorldTag("SLDR") || soldier) continue;
        soldier = true;
        CHECK(changed(chunk.data, 50));
    }
    CHECK(soldier);
    CHECK(changed(file("level.cell"), 60));
    CHECK(!changed(file("level.mopp"), 100));  // the game makes its trees itself
    for (const char* read : {"ai.ini", "score.ini"}) {
        const Bytes data = file(read);
        bool digit = false, comment = false;  // the first of each
        for (size_t i = 0, line = 0; i + 1 < data.size(); ++i) {
            if (data[i] == '\n') line = i + 1;
            const bool isComment = std::find(data.begin() + ptrdiff_t(line), data.begin() + ptrdiff_t(i), ';') != data.begin() + ptrdiff_t(i);
            if (!isComment && !digit && data[i] >= '0' && data[i] <= '9') {
                digit = true;
                CHECK(changed(data, i));
            }
            if (isComment && !comment && data[i] >= 'a' && data[i] <= 'y') {
                comment = true;
                CHECK(!changed(data, i));
            }
        }
        CHECK(digit);
    }
    CHECK(changed(pak.record(ANIMATION_SET, 0), 0));
    CHECK(number().total() == before);
}

// The levels of any installed copy, the PS2's too; with a PS2 copy beside another one what looks alike in both
void Levels(const fs::path& root, const fs::path& ps2Root = {}) {
    const Buffer shared = ReadInstalled(root, "main.tex");  // (the PS2 has none)
    for (const fs::path& path : fswth::test::InstalledLevels(root, true)) {
        const std::string name = path.filename().string();
        const Buffer file = fswth::test::ReadInstalledFile(path);
        WldPak pak;
        std::string error;
        if (!pak.load(file, &error)) {
            std::cerr << name << ": " << error << "\n", ++failures;
            continue;
        }
        WldPak ps2;
        const bool compare = !ps2Root.empty() && pak.count(MATERIAL);
        if (compare && !ps2.load(ReadInstalled(ps2Root, "chapters/" + name), &error)) std::cerr << name << ": the PS2's: " << error << "\n", ++failures;
        CompactData(name, pak, file), PreparedData(name, file, shared, compare ? &ps2 : nullptr);
        Unseen(pak), OwnObjects(pak);
        if (!pak.shell()) ScenePlaceData(name, pak, root);
    }
}

int Data(const fs::path& root) {
    if (Ps2Disc().open(root)) {  // other tables; what every copy has is compared by its numbers (tools/th-dump, content)
        Levels(root);
        return failures != 0;
    }
    Buffer texFile;
    MainTex shared;
    std::string error;
    CHECK(Read(root / "main.tex", texFile) && shared.load(texFile, &error));
    std::set<uint32_t> used;
    std::set<std::string> missing;
    std::map<std::string, std::map<std::string, int>> readers;
    const auto paks = Files(root / "chapters", ".pak");
    CHECK(paks.size() == 21);
    for (const auto& path : paks) {
        const auto name = path.filename().string();
        Buffer file;
        WldPak pak;
        if (!Read(path, file) || !pak.load(file, &error)) {
            std::cerr << name << ": " << error << "\n";
            ++failures;
            continue;
        }
        for (uint32_t i = 0; i < pak.count(TEXTURE); ++i) {
            const Bytes t = pak.record(TEXTURE, i);
            if (U32(t, 0) & 1) used.insert(U32(pak.phys(), U32(t, 4) + 4));
        }
        if (!pak.loadTextures(shared, &error)) std::cerr << name << ": " << error << "\n", ++failures;
        unsigned images = 0, volumes = 0;
        for (uint32_t i = 0; i < pak.count(TEXTURE); ++i) {
            fsw::render::TextureImage image;
            Volume volume;
            uint32_t packed = 0;
            Bytes texels;
            if (pak.decodeTexture(i, image)) {
                ++images;
                pak.textureInfo(i, &packed, &texels);
                if (FormatWord(packed).format() == kFormatA8R8G8B8 && !InOrder(image))
                    std::cerr << name << ": texture " << i << " has its texels in another order\n", ++failures;
            }
            else if (pak.decodeVolume(i, volume)) ++volumes;
            else std::cerr << name << ": texture " << i << " not decoded\n", ++failures;
        }
        for (uint32_t i = 0; i < pak.count(SURFACE); ++i) CHECK(pak.surfaceTexture(i) >= 0);
        const std::set<std::string_view> names(pak.names().begin(), pak.names().end());
        std::set<uint32_t> crcs;
        for (auto n : names) crcs.insert(CalcLowerCRC(static_cast<const void*>(n.data()), n.size()));
        size_t uiLines = 0, voLines = 0, subtitles = 0, fonts = 0;
        for (const char* language : kTextLanguages) {
            UIText ui;
            VOText vo;
            MovieText movies;
            CHECK(ReadUIText(pak, language, ui, &error) && ReadVOText(pak, language, vo, &error) && ReadMovieText(pak, language, movies, &error));
            uiLines = ui.lines.size(), voLines = vo.lines.size(), subtitles = movies.sets.size();
            for (const auto& [key, text] : ui.lines) CHECK(crcs.contains(key));
            for (const auto& line : vo.lines) CHECK(crcs.contains(line.key));
        }
        for (uint32_t i = 0; i < pak.count(FONT); ++i) {
            // FONT: the names' CRCs; CUIFont::CreateFont opens "<name>.fnt"
            for (const char* base : {"console", "bookantiguabold12", "bookantiguabold14", "myriadwebbold12", "myriadwebbold14", "japanese"}) {
                if (U32(pak.record(FONT, i), 0) != CalcLowerCRC(base)) continue;
                for (const char* wide : {"", "w"}) {
                    const auto* f = pak.findFile(std::string(base) + wide + ".fnt");
                    UIFont font;
                    if (f && font.read(f->data, &error)) ++fonts;
                    else std::cerr << name << ": font " << base << wide << ": " << error << "\n", ++failures;
                }
            }
        }
        CHECK(fonts == 2 * pak.count(FONT));
        MeshData(name, pak);
        LevelData(name, pak);
        AnimationData(name, pak);
        LevelDataData(name, pak);
        SoundData(name, pak, root);
        if (!pak.shell()) ContentData(name, pak, root);
        Coverage(name, pak, readers);
        if (pak.shell()) DiscData(root, pak);
        MenuFile menu;
        size_t controls = 0;
        const auto* menuFile = pak.findFile("menu.ui");
        if (!menuFile || !menu.read(menuFile->data, &error)) std::cerr << name << ": menu.ui: " << error << "\n", ++failures;
        const auto walk = [&](auto& self, const MenuControl& c) -> void {
            ++controls;
            if (c.type == MenuControl::Image && pak.findSurface(CalcLowerCRC(c.texture.c_str())) < 0) missing.insert(name + ": " + c.texture);
            for (const auto& child : c.children) self(self, child);
        };
        for (const auto& m : menu.menus) walk(walk, m);
        std::cout << name << ": " << images << " textures, " << volumes << " volumes, " << uiLines << " UI texts, " << voLines
                  << " voice lines, " << subtitles << " movies, " << fonts << " fonts, " << menu.menus.size() << " menus with "
                  << controls << " controls\n";
        CompactData(name, pak, file);
        Unseen(pak), OwnObjects(pak);
        if (!pak.shell()) ScenePlaceData(name, pak, root);
        PreparedData(name, file, texFile);
    }
    for (const auto& m : missing) std::cout << "menu texture not in the pak: " << m << "\n";
    CHECK(used.size() == shared.entries().size());
    for (const auto& [reader, files] : readers) {
        std::cout << reader << ":";
        for (const auto& [file, n] : files) std::cout << " " << file << " x" << n << ",";
        std::cout << "\n";
    }
    Movies(root);
    return failures != 0;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc > 2 && !std::strcmp(argv[1], "--compact")) {  // --compact INSTALL [the PS2's]
        Levels(argv[2], argc > 3 ? argv[3] : "");
        return failures != 0;
    }
    if (argc > 1 && !std::strcmp(argv[1], "--copies")) {  // the levels of the other copies there are
        const char* roots = std::getenv("FSW_TEST_TH_COPIES");
        if (!roots || !*roots) {
            std::cout << "SKIPPED: FSW_TEST_TH_COPIES is not set\n";
            return 77;
        }
        std::istringstream list(roots);
        for (std::string root; std::getline(list, root, ':');) Levels(root);
        return failures != 0;
    }
    if (argc > 1 && !std::strcmp(argv[1], "--data")) {
        const char* root = std::getenv("FSW_TEST_TH_INSTALL");
        if (!root || !*root) {
            std::cout << "SKIPPED: FSW_TEST_TH_INSTALL is not set\n";
            return 77;
        }
        return Data(root);
    }
    PakRules();
    CorrectionRules();
    VolumeRules();
    FontRules();
    MenuRules();
    MeshRules();
    LevelRules();
    AnimationRules();
    LevelDataRules();
    SceneRules();
    PreparedRules();
    PreparedSounds();
    PreparedTrees();
    if (!failures) std::cout << "th_import_tests: all passed\n";
    return failures != 0;
}
