#include "platform/vita_panels.h"
#include "platform/vita_pcm.h"
#include "media/ipustream.h"
#include "platform/gxm_texture.h"
#include "settings.h"
#include "languages.h"
#include <random>
#include "vita.h"
#include "platform/texture_blocks.h"
#include "prepared/gxm_cache.h"
#include "prepare_gxm.h"
#include "prepare.h"
#include "bolt/mmifile.h"
#include "vita_encoder.h"
#include "media/bink.h"
#include "media/mpeg2video.h"
#include "video/video_table.h"
#include "platform/vita_pack.h"
#include "assets/vfs.h"
#include "assets/writer.h"
#include <cstdio>
#include <cstring>
#include "game/finger_skin.h"
#include "import/pc/handheld.h"
#include "scene/mesh_bounds.h"
#include "import/pc/scene.h"
#include "interface/crc.h"
#include "import/pc/mesh.h"
#include "import/pc/pak.h"
#include "import/ps2/particle_pak.h"
#include "import/ps2/scene_pak.h"
#include "main/pakview.h"
#include <zlib.h>

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr,"failure on line %d\n",__LINE__); return 1; } } while (false)
// Compare the prepared payload to the runtime upload, then recover
// every byte of the CPU image including short rows and the final mip.
static int nativeTextures() {
    using namespace fsw;
    using namespace fsw::vita;
    for (unsigned bits : {4, 8, 16, 32}) {
        for (bool tall : {false, true}) {
            render::TextureImage image;
            image.width = tall ? 16 : 64;
            image.height = tall ? 64 : 16;
            unsigned w = image.width, h = image.height;
            unsigned expectedAlpha = 255;
            for (;;) {
                auto& mip = image.levels.emplace_back();
                for (unsigned i = 0; i < w * h; ++i) {
                    const unsigned x = (i * 71 + image.levels.size()) % (bits == 4 ? 13 : bits == 8 ? 127 : 1024);
                    uint32_t c = bits == 16 ? 0x80000000 | ((x & 31) << 3) | ((x >> 5) << 11) :
                                              ((x == 0 ? 9u : 251u) << 24) | x;
                    expectedAlpha = std::min(expectedAlpha, c >> 24);
                    mip.push_back(c);
                }
                if (w == 1 && h == 1) break;
                w = std::max(1u, w / 2);
                h = std::max(1u, h / 2);
            }
            gxm::LinearTexture original;
            CHECK(original.pack(image) && original.bits == bits);
            std::stringstream cache;
            CHECK(writeTexture(cache, 2, image));
            CHECK(writeTexture(cache, 3, image));
            Texture t;
            std::vector<uint8_t> bytes;
            CHECK(readTexture(cache, t, bytes, 0, true) && t.index == 2 && t.swizzled);
            CHECK(t.minAlpha == expectedAlpha + 1 && t.bits == bits);
            auto expected = original.bytes;
            expected.resize(original.offset + gxm::SwizzledBytes(t.width, t.height, t.levels, bits));
            gxm::Swizzle(original.bytes.data() + original.offset, expected.data() + original.offset,
                         t.width, t.height, t.levels, bits);
            CHECK(bytes == expected && bytes.size() == t.bytes());
            render::PreparedTexture atlas;
            atlas.bits = bits;
            atlas.offset = original.offset;
            atlas.swizzled = true;
            atlas.minAlpha = t.minAlpha;
            atlas.bytes = bytes;
            std::vector<uint8_t> coverage, linear;
            CHECK(gxm::TextureCoverage(atlas, t.width, t.height, coverage));
            CHECK(gxm::TextureCoverage(original, t.width, t.height, linear) && coverage == linear);
            CHECK(coverage.size() == image.levels.front().size());
            for (size_t i = 0; i < coverage.size(); ++i)
                CHECK(coverage[i] == (image.levels.front()[i] >> 24));
            atlas.bytes.resize(atlas.offset);
            CHECK(!gxm::TextureCoverage(atlas, t.width, t.height, coverage));
            for (const auto& field : {&Texture::minAlpha, &Texture::swizzled, &Texture::width, &Texture::format}) {
                auto bad = t;
                bad.*field = field == &Texture::minAlpha ? 0 : 3;
                CHECK(!bad.bytes());
            }
            CHECK(readTexture(cache, t, bytes) && t.index == 3 && !t.swizzled && bytes == original.bytes);
            CHECK(cache.peek() == EOF);
        }
    }
    // Odd dimensions keep linear rows and GXM's existing padded mip path.
    render::TextureImage logo;
    logo.width = 11;
    logo.height = 5;
    logo.levels = {std::vector<uint32_t>(55, 0x80112233), std::vector<uint32_t>(10, 0x0e020101)};
    gxm::LinearTexture expected;
    CHECK(expected.pack(logo));
    std::stringstream cache;
    Texture t;
    std::vector<uint8_t> bytes;
    CHECK(writeTexture(cache, 1, logo) && readTexture(cache, t, bytes, 0, true));
    CHECK(!t.swizzled && t.minAlpha == 15 && expected.bytes == bytes);
    return 0;
}

// Exercise the whole input domain of 0x104647c0 and every signed
// position range. Arbitrary PC floats keep their original bits.
static int handheldCoordinates() {
    using namespace fsw;
    using namespace pc::handheld;
    for (unsigned mode = 1; mode <= 19; ++mode) {
        const bool uv = mode <= 3;
        const auto c = uv ? Coordinates::uv(mode) : Coordinates::position(mode - 3);
        for (int x = INT16_MIN; x <= INT16_MAX; ++x) {
            constexpr float scale[] = {1, 32.f / 65535, 1.f / 65535};
            constexpr float bias[] = {0, 16.f / 65535, 32768.f / 65535};
            const float f = uv ? x * scale[mode - 1] + bias[mode - 1] :
                (2 * x + 1) * (std::ldexp(1.f, int(mode) - 9) / 65535.f);
            int16_t packed;
            CHECK(c.encode(f, packed) && packed == x && c.decode(packed) == f);
        }
    }
    int16_t packed;
    CHECK(!Coordinates::uv(1).encode(-0.f, packed));
    CHECK(!Coordinates::uv(2).encode(0.25f, packed));
    CHECK(!Coordinates::uv(3).encode(2.f, packed));
    CHECK(!Coordinates::position(2).encode(1.e30f, packed));
    CHECK(!Coordinates{}.encode(0.f, packed));

    std::ostringstream file;
    auto put = [&](const auto& v) { file.write(reinterpret_cast<const char*>(&v), sizeof v); };
    const unsigned flags = DrawHeader::SecondUv | DrawHeader::MapUv | DrawHeader::OneColour |
        (16u << DrawHeader::Position) | (2u << DrawHeader::Uv0) | (3u << DrawHeader::Uv1);
    put(DrawHeader{0, 3, 3, flags});
    for (int i = 0; i < 3; ++i) {
        put(int16_t(i)); put(int16_t(-32768)); put(int16_t(32767));
        put(int16_t(-1)); put(int16_t(0));
        put(uint32_t(0));
        put(int16_t(-32768)); put(int16_t(32767));
        put(0.125f); put(0.75f);
    }
    for (uint16_t i = 0; i < 3; ++i) put(i);
    put(0x80808080u);
    std::shared_ptr<const scene::MeshGeometry> g;
    std::shared_ptr<const scene::MeshColours> colours;
    auto read = [&](const std::string& data) {
        std::istringstream in(data);
        return Reader(in).next(false, 0, g, colours) && g && in.peek() == EOF;
    };
    const auto valid = file.str();
    CHECK(read(valid));
    const auto& v = g->vertices[2];
    CHECK(v.pos[0] == 5 * (1024.f / 65535) && v.pos[1] == -1024 && v.pos[2] == 1024);
    CHECK(v.uv[0] == -16.f / 65535 && v.uv[1] == 16.f / 65535 && v.uv[2] == 0 && v.uv[3] == 1);
    CHECK(v.uvLightmap[0] == .125f && v.uvLightmap[1] == .75f);
    for (size_t n = 0; n < valid.size(); ++n) CHECK(!read(valid.substr(0, n)));
    for (auto f : {flags | (1u << DrawHeader::Position), flags & ~unsigned(DrawHeader::SecondUv),
                   flags | unsigned(DrawHeader::Shadow)}) {
        auto bad = valid;
        std::memcpy(bad.data() + offsetof(DrawHeader, flags), &f, sizeof f);
        CHECK(!read(bad));
    }
    return 0;
}

// Each face of the original PC volume occurs in three rotations. An
// opposite winding is a distinct face even when the skin inputs coincide.
static int preparedBounds() {
    using namespace fsw;
    using namespace pc::handheld;
    auto g = std::make_shared<scene::MeshGeometry>();
    auto c = std::make_shared<scene::MeshColours>();
    g->vertices.resize(19);
    c->rgba.assign(19, 0xff808080);
    // The first vertex is unused. The rest occur in reverse order.
    g->vertices[0].pos[0] = 1e6f;
    for (unsigned i = 1; i <= 18; ++i) {
        auto& v = g->vertices[i];
        v.pos[0] = float(i) * .2f;
        v.pos[1] = i == 4 ? -42.f : i == 12 ? 15.f : .25f;
        v.pos[2] = i == 2 ? 90.f : i == 17 ? -17.f : .5f;
        g->indices.push_back(19 - i);
    }
    scene::Primitive p;
    p.geometry = g;
    p.colours = c;
    std::stringstream stream;
    vita::MeshStreams meshes;
    CHECK(meshes.write(stream, p) && meshes.write(stream, p));
    Reader reader(stream);
    std::shared_ptr<const scene::MeshGeometry> first, second;
    std::shared_ptr<const scene::MeshColours> colours;
    CHECK(reader.next(false, 0, first, colours));
    const auto end = size_t(stream.tellg());
    CHECK(first->bounds.ready && first->vertices.size() == 18);
    CHECK(game::fingerKey(*first) == game::fingerKey(*g));  // (a skin is known again, whatever its vertices' numbers)
    const auto encoded = first->bounds;
    CHECK(encoded.centre.x < 3 && encoded.half.y == 28.5f && encoded.half.z == 53.5f);
    first->bounds = {};
    first->measureBounds();
    CHECK(!std::memcmp(&first->bounds.centre, &encoded.centre, sizeof encoded.centre));
    CHECK(!std::memcmp(&first->bounds.half, &encoded.half, sizeof encoded.half));
    CHECK(reader.next(false, 0, second, colours) && first == second);
    CHECK(size_t(stream.tellg()) == end + sizeof(DrawHeader) + 4);
    auto broken = stream.str();
    const size_t start = end - 4 - sizeof(scene::MeshExtrema);
    for (unsigned i = 0; i < 6; ++i) {
        auto bad = broken;
        bad[start + 2 * i] = char(18);
        std::istringstream in(bad);
        CHECK(!Reader(in).next(false, 0, first, colours));
    }
    std::istringstream truncated(broken.substr(0, end - 5));
    CHECK(!Reader(truncated).next(false, 0, first, colours));
    scene::MeshExtrema e;
    g->vertices[0].pos[0] = INFINITY;
    CHECK(!e.select(g->vertices));
    g->vertices[0].pos[0] = 1e6f;
    CHECK(!e.select({}) && e.select(g->vertices));
    std::swap(e.low[0], e.high[0]);
    CHECK(!e.apply(*g));
    std::swap(e.low[0], e.high[0]);
    g->dynamic = true;
    CHECK(!e.apply(*g));
    g->dynamic = false;
    g->skinned = true;
    CHECK(!e.apply(*g));
    return 0;
}

static int handheldShadows() {
    using namespace fsw;
    using namespace pc::handheld;
    scene::ShadowVolumeGeometry source;
    source.vertices = {{{0, 0, 0}, 3, {0, 1, 2}, {1, 0}},
                       {{1, 0, 0}, 3, {0, 1, 2}, {0, 128 / 255.f}},
                       {{0, 1, 0}, 3, {1, 2, 0}, {23 / 255.f, 91 / 255.f}}};
    source.vertices.push_back(source.vertices.front());
    source.boneCount = 3;
    source.faces = {{0, 1, 2}, {1, 2, 3}, {2, 0, 1}, {3, 2, 1}};
    source.triangles = {{{0, 1, 2}, {0, 1, 2}}, {{0, 3, 2}, {0, 3, 2}}};
    std::ostringstream out;
    CHECK(vita::writeHandheldShadow(source, out));
    const std::string bytes = out.str();
    auto invalid = source;
    invalid.triangles[0].face[1] = 4;
    CHECK(!vita::writeHandheldShadow(invalid, out));
    invalid = source;
    invalid.faces[1].r = 4;
    CHECK(!vita::writeHandheldShadow(invalid, out));
    std::shared_ptr<const scene::ShadowVolumeGeometry> volume;
    auto read = [&](std::string data, size_t bones = 3, bool palette = false, bool extrude = false) {
        std::istringstream in(data);
        std::shared_ptr<const scene::MeshGeometry> g;
        std::shared_ptr<const scene::MeshColours> c;
        Reader reader(in);
        reader.extrude = extrude;
        return reader.next(palette, bones, g, c, &volume) && !g && !c && volume &&
               in.peek() == EOF && reader.known.empty();
    };
    CHECK(read(bytes));
    CHECK(volume->vertices.size() == 3 && volume->faces.size() == 2 && volume->triangles.size() == 2);
    CHECK(volume->boneCount == 3 && volume->vertices[0].count == 1);
    const auto& v = volume->vertices[1];
    CHECK(v.count == 2 && v.bones[0] == 1 && v.bones[1] == 2 && v.weights[0] == 128 / 255.f);
    CHECK(volume->vertices[2].count == 3 && volume->vertices[2].weights[1] == 91 / 255.f);
    for (int i = 0; i < 3; ++i)
        CHECK(volume->triangles[0].face[i] == 0 && volume->triangles[0].v[i] == unsigned(i));
    CHECK(volume->triangles[1].v[1] == 0 && volume->triangles[1].face[1] == 1);
    scene::Mat4 bones[3];
    std::vector<scene::Vec3> corners;
    CHECK(scene::BuildShadowVolume(*volume, bones, 3, {0, 0, 1}, &corners));
    CHECK(corners.size() == 6 && corners[0].z == -50 && corners[4].z == 0);
    CHECK(volume->stream.indices.empty());
    CHECK(read(bytes, 3, false, true));
    const auto& stream = volume->stream;
    CHECK(stream.corners.size() == 6 && stream.indices.size() == 6);
    for (size_t i = 0; i < stream.indices.size(); ++i) {
        const auto& t = volume->triangles[i / 3];
        const auto& f = volume->faces[t.face[i % 3]];
        const auto& v = stream.corners.at(stream.indices[i]);
        CHECK(v[0] == 9 + t.v[i % 3] && v[1] == 9 + f.p && v[2] == 9 + f.q && v[3] == 9 + f.r);
    }
    CHECK(!read(bytes, 2) && !read(bytes, 3, true));
    for (size_t i = 0; i < bytes.size(); ++i) CHECK(!read(bytes.substr(0, i)));
    const size_t points = sizeof(DrawHeader), faces = points + 3 * (12 + sizeof(Skin));
    for (size_t i : {size_t(0), size_t(8), points + 12, points + 15, points + 16, faces, bytes.size() - 1}) {
        auto bad = bytes;
        bad[i] = char(128);
        CHECK(!read(bad));
    }

    scene::Scene sc;
    sc.nodes.resize(3);
    sc.meshes.resize(2);
    sc.nodes[0].child = 1;
    sc.nodes[1].sibling = 2;
    for (int i = 0; i < 2; ++i) {
        auto& n = sc.nodes[i + 1];
        n.parent = 0;
        n.nameCrc = CalcLowerCRC(i ? "lod2_shadow" : "lod1_shadow");
        n.mesh = i;
        n.bones = {0, 1, 2};
        auto& m = sc.meshes[i];
        m.skin = true;
        m.bind.resize(3);
        m.prims.emplace_back().shadow = std::make_shared<scene::ShadowVolumeGeometry>(source);
        source.triangles.resize(1);
    }
    auto& near = sc.meshes[0].prims[0].shadow;
    sc.nodes[2].bones = {2, 0, 3};
    vita::selectShadowLods(sc);
    CHECK(near->triangles.size() == 2);
    sc.nodes[2].bones = {2, 0, 1};
    sc.meshes[1].bind.edit()[0].m[3][0] = 1;
    vita::selectShadowLods(sc);
    CHECK(near->triangles.size() == 2);
    sc.meshes[1].bind.edit()[0].m[3][0] = 0;
    vita::selectShadowLods(sc);
    CHECK(near->triangles.size() == 1 && near->vertices[0].bones[0] == 2);
    CHECK(sc.meshes[1].prims[0].shadow->vertices[0].bones[0] == 0);
    return 0;
}

static int drawBoxes() {
    using namespace fsw;
    using namespace pc::handheld;
    using scene::Vec3;
    // A clockwise loop in XZ, with walls wound outwards.
    std::vector<Vec3> walls;
    auto wall = [&](Vec3 a, Vec3 b) {
        const Vec3 up{0, 8, 0};
        walls.insert(walls.end(), {a, a + up, b, b, a + up, b + up});
    };
    auto room = [&](float x) {
        wall({x, 0, 10}, {x, 0, 0});
        wall({x, 0, 0}, {x + 12, 0, 0});
        wall({x + 12, 0, 0}, {x + 12, 0, 10});
        wall({x + 12, 0, 10}, {x, 0, 10});
    };
    auto soup = [&] {
        const uint32_t count = uint32_t(walls.size() / 3);
        std::vector<uint8_t> b(8 + walls.size() * sizeof(Vec3));
        std::memcpy(b.data(), "OCC1", 4);
        std::memcpy(b.data() + 4, &count, sizeof count);
        std::memcpy(b.data() + 8, walls.data(), b.size() - 8);
        return b;
    };
    auto encode = [](std::vector<uint8_t> bytes) {
        std::ostringstream out;
        vita::writeDrawBoxes(out, bytes);
        return out.str();
    };
    room(-16);
    room(4);
    const auto input = soup();
    const auto stream = encode(input);
    std::istringstream in(stream);
    Reader reader(in);
    CHECK(reader.boxTable() && reader.boxes.size() == 2);
    for (const auto& b : reader.boxes) {
        CHECK(b.top > 7 && b.top < 8 && b.halfX >= 5 && b.halfZ >= 4);
        CHECK(b.z - b.halfZ >= 0 && b.z + b.halfZ <= 10);
        CHECK(std::abs(b.x) - b.halfX >= 4 && std::abs(b.x) + b.halfX <= 16);
    }
    CHECK(reader.boxes[0].x < 0 && reader.boxes[1].x > 0);
    CHECK(stream == encode(input));
    for (size_t n = 0; n < stream.size(); ++n) {
        std::istringstream shortInput(stream.substr(0, n));
        CHECK(!Reader(shortInput).boxTable());
    }
    for (size_t offset : {0, 4, 8, 12, 16, 20}) {
        auto bad = stream;
        std::memset(bad.data() + offset, 255, 4);
        std::istringstream corrupt(bad);
        CHECK(!Reader(corrupt).boxTable());
    }
    auto empty = std::string(4, '\0');
    for (size_t offset : {0, 4, 8}) {
        auto invalid = input;
        std::memset(invalid.data() + offset, 255, 4);
        CHECK(encode(invalid) == empty);
    }
    auto cut = input;
    cut.pop_back();
    CHECK(encode(cut) == empty);
    // A missing wall or a floating storey cannot close an interior.
    walls.resize(18);
    CHECK(encode(soup()) == empty);
    walls.clear();
    room(-6);
    for (auto& p : walls) p.y += 1;
    CHECK(encode(soup()) == empty);
    return 0;
}

static int bodySlots() {
    using namespace fsw;
    std::ostringstream table;
    auto put = [&](uint32_t n) { table.write(reinterpret_cast<const char*>(&n), sizeof n); };
    put(2); put(0); put(6); put(2); put(12);
    const auto data = table.str();
    auto valid = [](std::string raw) {
        std::istringstream file(raw);
        pc::handheld::Reader reader(file);
        return reader.bodyTable(3) && reader.omitted == std::vector<uint32_t>({6, 0, 12});
    };
    CHECK(valid(data));
    for (size_t n = 0; n < data.size(); ++n) CHECK(!valid(data.substr(0, n)));
    for (auto [i, value] : {std::pair{0, 4}, {1, 3}, {2, 0}, {3, 0}, {4, 11}}) {
        auto bad = data;
        bad[4*i] = char(value);
        std::istringstream file(bad);
        CHECK(!pc::handheld::Reader(file).bodyTable(3));
    }
    scene::Scene sc;
    sc.meshes.resize(3);
    sc.nodes.resize(4);
    sc.nodes[0].child = 1;
    const char* names[] = {"us01_body_lod1", "us01_body_lod2", "us01_body_lod3"};
    for (int i = 0; i < 3; ++i) {
        auto& n = sc.nodes[i+1];
        n.nameCrc = CalcLowerCRC(names[i]);
        n.parent = 0;
        n.mesh = i;
        n.bones = {0};
        if (i < 2) n.sibling = i+2;
        auto& m = sc.meshes[i];
        m.skin = true;
        for (int material : {4, 5, 5}) {
            auto& p = m.prims.emplace_back();
            p.material = material;
            auto g = std::make_shared<scene::MeshGeometry>();
            g->indices.resize(i ? 3 : 6);
            p.geometry = g;
        }
    }
    const auto slots = pc::bodySlots(sc, {}, false);
    CHECK(slots.size() == 1 && slots[0].nearNode == 1 && slots[0].middleNode == 2 && slots[0].indices == 18);
    auto& b = sc.meshes[1].prims;
    std::swap(b[0], b[1]);
    CHECK(pc::bodySlots(sc, {}, false).empty());
    CHECK(pc::bodySlots(sc, {}, true).size() == 1);
    b[2].material = 4;
    CHECK(pc::bodySlots(sc, {}, true).empty());
    b[2].material = 5;
    std::vector<uint32_t> omitted{18, 0, 0};
    for (auto& p : sc.meshes[0].prims) p.geometry.reset();
    CHECK(pc::bodySlots(sc, omitted, true).empty());
    std::swap(b[0], b[1]);
    CHECK(pc::bodySlots(sc, omitted, false).size() == 1);
    omitted[0] = 9;
    CHECK(pc::bodySlots(sc, omitted, false).empty());
    omitted[0] = 18;
    sc.nodes[1].local.m[3][0] = 1;
    CHECK(pc::bodySlots(sc, omitted, false).empty());
    return 0;
}

static int rigidShadows() {
    using namespace fsw;
    using namespace pc::handheld;
    scene::Scene sc;
    sc.nodes.resize(4);
    sc.meshes.resize(2);
    sc.nodes[0].child = 1;
    sc.nodes[1].sibling = 2;
    for (int i = 0; i < 2; ++i) {
        auto& node = sc.nodes[i + 1];
        node.parent = 0;
        node.mesh = i;
        node.nameCrc = CalcLowerCRC(i ? "lod2_head_shadow" : "lod1_head_shadow");
        auto& m = sc.meshes[i];
        m.flags = 1;
        auto& p = m.prims.emplace_back();
        p.kind = scene::PrimitiveKind::Static;
        p.material = 7;
        auto g = std::make_shared<scene::MeshGeometry>();
        g->indices.resize(i ? 3 : 6);
        p.geometry = g;
        p.colours = std::make_shared<scene::MeshColours>();
    }
    auto& a = sc.meshes[0].prims[0];
    auto& b = sc.meshes[1].prims[0];
    sc.meshes[0].flags = 0;
    CHECK(!vita::selectShadowLods(sc)[0]);
    sc.meshes[0].flags = 1;
    sc.nodes[3].mesh = 0;
    CHECK(!vita::selectShadowLods(sc)[0]);
    sc.nodes[3] = sc.nodes[2];
    sc.nodes[2].sibling = 3;
    CHECK(!vita::selectShadowLods(sc)[0]);
    sc.nodes[2].sibling = -1;
    sc.nodes[2].local.m[3][0] = 1;
    CHECK(!vita::selectShadowLods(sc)[0]);
    sc.nodes[2].local.m[3][0] = 0;
    b.material = 5;
    CHECK(!vita::selectShadowLods(sc)[0]);
    b.material = 7;
    sc.meshes[1].skin = true;
    CHECK(!vita::selectShadowLods(sc)[0] && a.geometry != b.geometry);
    sc.meshes[1].skin = false;
    const auto changed = vita::selectShadowLods(sc);
    CHECK(changed[0] && !changed[1] && a.geometry == b.geometry && a.colours == b.colours);

    // The dictionary can also be used without a scene or material table.
    // A second use can change colour space without duplicating geometry.
    {
        vita::MeshStreams meshes;
        scene::Primitive p;
        auto g = std::make_shared<scene::MeshGeometry>();
        g->vertices.resize(3);
        g->vertices[1].pos[0] = 1;
        g->vertices[2].pos[1] = 1;
        g->indices = {0, 1, 2};
        p.geometry = g;
        std::stringstream bytes;
        CHECK(!meshes.write(bytes, p));
        auto c = std::make_shared<scene::MeshColours>();
        c->rgba.assign(3, 0xff01feffu);
        p.colours = c;
        CHECK(meshes.write(bytes, p));
        CHECK(meshes.write(bytes, p, true));
        Reader reader(bytes);
        std::shared_ptr<const scene::MeshGeometry> first, second;
        std::shared_ptr<const scene::MeshColours> native, scaled;
        CHECK(reader.next(false, 0, first, native));
        CHECK(reader.next(false, 0, second, scaled));
        CHECK(first == second && first->indices == g->indices && native->rgba == c->rgba);
        CHECK(scaled->rgba == std::vector<uint32_t>(3, 0xff017f80u));
        CHECK(bytes.peek() == EOF);
    }

    // A new geometry can appear first in the replaced slot. Turning
    // it off must leave the second slot and its colour stream readable.
    std::stringstream file;
    auto put = [&](const auto& v) { file.write(reinterpret_cast<const char*>(&v), sizeof v); };
    const auto flags = DrawHeader::OneColour | DrawHeader::HeadShadow;
    put(DrawHeader{0, 3, 3, flags});
    for (int i = 0; i < 3; ++i) put(Vertex{{float(i), 0, 0}, {}, {}, 0});
    for (uint16_t i = 0; i < 3; ++i) put(i);
    put(0x803366aau);
    put(DrawHeader{0, 3, 0, DrawHeader::OneColour});
    put(0x80123456u);
    std::shared_ptr<const scene::MeshGeometry> g;
    std::shared_ptr<const scene::MeshColours> colours;
    Reader reader(file);
    preparedShadows = false;
    const bool ok = reader.next(false, 0, g, colours);
    preparedShadows = true;
    CHECK(ok && !g && !colours && reader.known.size() == 1);
    CHECK(reader.next(false, 0, g, colours) && g == reader.known[0] && colours->rgba[2] == 0x80123456u);
    for (auto bad : {flags | DrawHeader::Skin, flags | (1u << 18)}) {
        auto raw = file.str();
        std::memcpy(raw.data() + offsetof(DrawHeader, flags), &bad, sizeof bad);
        std::istringstream in(raw);
        CHECK(!Reader(in).next(false, 1, g, colours));
    }
    return 0;
}

// PC and Xbox bake the colour of the sun into the map. The handheld
// path uses a scalar, in the native 0..128 range, at PS2 resolution.
static int handheldCache() {
    using namespace fsw;
    using namespace pc::handheld;
    render::TextureImage image;
    image.width = 1024;
    image.height = 1;
    image.levels.assign(2, std::vector<uint32_t>(1024));
    auto& src = image.levels.front();
    src[0] = 0x80ff00ff;
    src[1] = 0x000000ff;
    src[2] = 0x80ffffff;
    src[3] = 0x8000ff00;
    src[4] = src[5] = 0x80ffff00;
    const float sun[] = {1, 0, 0};
    CHECK(vita::sunMask(image, sun));
    CHECK(image.width == 512 && image.height == 1 && image.levels.size() == 1);
    CHECK(image.levels[0].size() == 512 && image.levels[0][0] == 0x80ffffff);
    CHECK(image.levels[0][1] == 0x40ffffff && image.levels[0][2] == 0xffffff);
    const float dark[] = {0, 0, 0};
    CHECK(vita::sunMask(image, dark) && image.levels[0][0] == 0xffffff);
    image.width = 513;
    image.levels[0].resize(513);
    CHECK(!vita::sunMask(image, sun));

    // Single-influence geometry with a per-instance colour. The
    // reference keeps the geometry alive and supplies a new colour.
    std::stringstream file;
    auto put = [&](const auto& v) { file.write(reinterpret_cast<const char*>(&v), sizeof v); };
    const unsigned flags = DrawHeader::Skin | DrawHeader::OneColour | DrawHeader::MapUv;
    put(DrawHeader{0, 3, 3, flags});
    for (unsigned i = 0; i < 3; ++i) {
        put(Vertex{{float(i), 0, 0}, {1, 0}, {255, 0, 128}, 1});
        put(0.25f);
        put(0.5f);
        put(Skin{{2, 0, 0}, 1, {255, 0}});
    }
    for (uint16_t i = 0; i < 3; ++i) put(i);
    put(0x80504080u);
    const auto one = file.str();
    put(DrawHeader{0, 3, 0, flags});
    put(0x80402010u);
    Reader reader(file);
    std::shared_ptr<const scene::MeshGeometry> a, b;
    std::shared_ptr<const scene::MeshColours> ca, cb;
    CHECK(reader.next(true, 3, a, ca) && a && ca && a->requiredBones == 3);
    CHECK(a->vertices.size() == 3 && a->vertices[2].pos[0] == 2 && a->vertices[1].normal[1] == -1);
    CHECK(a->vertices[1].uvLightmap[0] == 0.25f && a->vertices[0].bones[0] == 2);
    CHECK(reader.next(true, 3, b, cb) && a == b && ca != cb);
    CHECK(ca->rgba[2] == 0x80504080u && cb->rgba[2] == 0x80402010u && reader.known.size() == 1);
    CHECK(!reader.next(true, 3, b, cb));
    auto rejects = [&](std::string bytes, unsigned bones = 3) {
        std::istringstream input(bytes);
        return !Reader(input).next(true, bones, b, cb);
    };
    CHECK(rejects(one, 2));
    for (size_t n = 0; n < one.size(); ++n) CHECK(rejects(one.substr(0, n)));
    auto bad = one;
    bad[0] = 1;  // forward reference
    CHECK(rejects(bad));
    bad = one;
    bad[bad.size() - 6] = 3;  // last index outside the draw
    CHECK(rejects(bad));
    return 0;
}

// PC / Xbox level caches (vita_pc.cpp): block order, the CPU decode of a record, and with FSW_TEST_PC_INSTALL a real
// pak's cache and stripped pak against the desktop decode.
static int particleImages() {
    using namespace fsw;
    using namespace fsw::vita;
    using pc::Pak;
    // A three-level 64x64 surface. Two particles share its texture.
    for (unsigned types : {30u, 31u}) {
        constexpr unsigned main = 0x800, tex = main + 0x100;
        constexpr unsigned top = 2048, middle = 512, tail = 128;
        std::vector<uint8_t> file(tex + top + middle + tail);
        auto put = [&](unsigned off, uint32_t value) { std::memcpy(file.data() + off, &value, 4); };
        auto table = [&](unsigned i, unsigned offset, unsigned stride) {
            put(12 + i * 4, stride);
            put(12 + (types + i) * 4, Pak::Base + offset);
            put(12 + (2 * types + i) * 4, 1);
        };
        put(0, 3);
        put(4, types == 30 ? 0x1d4 : 0x1e0);
        table(Pak::Texture, 0, 20);
        table(Pak::Surface - unsigned(types == 30), 0x20, 0x60);
        put(12 + 12 * types, top + middle + tail);
        put(16 + 12 * types, tex - main);
        put(main + 12, 0x06630c29);
        put(main + 0x20 + 0x5c, Pak::Base);
        std::mt19937 random(27);
        for (size_t i = tex; i < file.size(); ++i) file[i] = uint8_t(random());
        Pak pak;
        CHECK(pak.load(file));
        effects::ParticleLibrary lib;
        lib.descs.resize(2);
        lib.states.resize(2);
        lib.states[0].lifetime = 0.25f;
        lib.states[1].lifetime = 0.5f;
        lib.states[0].next = 1;
        for (auto& d : lib.descs) {
            d.geometryType = effects::ParticleGeometry::Texture;
            d.surface = 0;
            d.firstState = 0;
            d.nParticles = 2;
            d.birthRate = 0.25f;
        }
        auto select = [&] {
            auto plan = planPcTextures(pak);
            planParticleMips(pak, lib, plan);
            return plan;
        };
        auto plan = select();
        CHECK(plan.entries[0].particleMip);
        lib.descs[1].birthRate = 0.75f;
        CHECK(!select().entries[0].particleMip);
        std::swap(lib.descs[0], lib.descs[1]);
        CHECK(!select().entries[0].particleMip);
        lib.descs[0].birthRate = 0.25f;
        lib.states[1].lifetime = 2;
        CHECK(!select().entries[0].particleMip);
        lib.states[1].lifetime = 0.5f;
        lib.states[1].next = 0;
        CHECK(!select().entries[0].particleMip);
        lib.states[1].next = 2;
        CHECK(!select().entries[0].particleMip);
        lib.states[1].next = -1;
        auto original = planPcTextures(pak);
        CHECK(!original.entries[0].particleMip);
        std::stringstream stream;
        CHECK(writePcTextures(pak, plan, stream));
        CHECK(writePcTextures(pak, original, stream));
        Texture info;
        std::vector<uint8_t> bytes;
        render::TextureImage source, image;
        CHECK(pak.decodeTexture(0, source) && source.levels.size() == 3);
        auto decode = [&] {
            return pc::decodePrepared({info.format, info.bits, 0, info.width, info.height,
                                       info.levels, bytes}, image);
        };
        CHECK(readTexture(stream, info, bytes, 0, true, true));
        CHECK(!info.particleMip && info.dropped == 1 && info.levels == 1 && info.width == 32 && info.height == 32);
        CHECK(info.packed == 0x05510c29 && bytes.size() == middle && decode());
        CHECK(image.levels.size() == 1 && image.levels[0] == source.levels[1]);
        // The level container checks the unused tail as well as the
        // retained blocks. The two readers return the same payload.
        const auto first = stream.str().substr(0, sizeof info + top + middle + tail);
        prepared::Bytes chain(reinterpret_cast<const uint8_t*>(first.data()), first.size());
        const auto key = prepared::identify(chain);
        std::stringstream container;
        CHECK(prepared::writeGxm(container, key, chain));
        prepared::GxmLevel level;
        CHECK(level.open(container, key, 1, false));
        Texture wrapped;
        std::vector<uint8_t> payload;
        CHECK(level.texture(0, wrapped, payload, 0, true, true) && level.complete());
        CHECK(!std::memcmp(&wrapped, &info, sizeof info) && payload == bytes);
        CHECK(level.texture(0, wrapped, payload) && wrapped.levels == 3 && wrapped.particleMip);
        auto corrupt = container.str();
        const auto offset = corrupt.find(first);
        CHECK(offset != std::string::npos);
        corrupt[offset + first.size() - 1] ^= 1;
        std::istringstream input(corrupt);
        CHECK(level.open(input, key, 1, false));
        CHECK(!level.texture(0, wrapped, payload, 0, true, true));
        CHECK(readTexture(stream, info, bytes, 0, false, true) && !info.particleMip);
        CHECK(decode() && source.levels == image.levels && stream.peek() == EOF);
        stream.clear();
        stream.seekg(0);
        CHECK(readTexture(stream, info, bytes) && info.particleMip && decode() && image.levels == source.levels);
        stream.seekg(0);
        CHECK(readTexture(stream, info, bytes, 16, false, true) && info.dropped == 2 && info.width == 16);
        CHECK(decode() && image.levels.size() == 1 && image.levels[0] == source.levels[2]);
        std::istringstream broken(stream.str().substr(0, sizeof info + top + middle + tail - 1));
        CHECK(!readTexture(broken, info, bytes, 0, false, true));
        info.particleMip = 2;
        CHECK(!info.bytes());
    }
    return 0;
}

static int particleTables() {
    using namespace fsw;
    using namespace fsw::vita;
    using pc::Pak;
    // A two-emitter effect with two states. The second graph repeats
    // the first at different addresses and with another atlas rectangle.
    constexpr unsigned main = 0x800, types = 31, state = 4 * 188;
    std::vector<uint8_t> file(main + state + 4 * 116);
    auto put = [&](unsigned off, uint32_t value) { std::memcpy(file.data() + off, &value, 4); };
    auto count = [](unsigned i) { return 12 + (2 * types + i) * 4; };
    auto table = [&](unsigned i, unsigned offset, unsigned stride) {
        put(12 + i * 4, stride);
        put(12 + (types + i) * 4, Pak::Base + offset);
        put(count(i), 4);
    };
    put(0, 3);
    put(4, 0x1e0);
    put(16 + 12 * types, uint32_t(file.size() - main));
    table(Pak::ParticleDescriptor, 0, 188);
    table(Pak::ParticleState, state, 116);
    for (unsigned i : {0, 2}) {
        const auto d = main + i * 188, s = main + state + i * 116;
        put(d, 42);
        put(d + 0xa0, i);
        put(d + 0xb0, Pak::Base + (i + 1) * 188);
        put(d + 0xb4, Pak::Base + (i + 1) * 188);
        put(d + 0xb8, Pak::Base + state + i * 116);
        put(d + 188, 43);
        put(s + 0x70, Pak::Base + state + (i + 1) * 116);
        put(s + 116, 3);
    }
    Pak pak;
    CHECK(pak.load(file) && hasRepeatedParticleGraph(pak));
    auto expected = file;
    for (auto type : {Pak::ParticleDescriptor, Pak::ParticleState}) expected[count(type)] = 2;
    auto stripped = stripPcPak(file, pak, planPcTextures(pak));
    CHECK(stripped == expected);
    PakView view;
    CHECK(view.Load(std::move(stripped)));
    effects::ParticleLibrary lib;
    std::string error;
    CHECK(LoadParticleLibrary(view, &lib, &error));
    CHECK(lib.descs.size() == 2 && lib.states.size() == 2 && lib.descs[0].name == 42 && lib.descs[1].name == 43);
    CHECK(lib.descs[0].chained == 1 && lib.descs[0].nested == 1 && lib.descs[0].firstState == 0);
    CHECK(lib.states[0].next == 1 && lib.states[1].next == -1 && lib.states[1].movement == 3);
    auto preserves = [&](unsigned offset, uint32_t value) {
        const auto saved = file;
        put(offset, value);
        Pak changed;
        const bool ok = changed.load(file) && !hasRepeatedParticleGraph(changed) &&
                        stripPcPak(file, changed, planPcTextures(changed)) == file;
        file = saved;
        return ok;
    };
    CHECK(preserves(count(Pak::ParticleState), 3));
    CHECK(preserves(count(Pak::ParticleDescriptor), 3));
    CHECK(preserves(12 + 4 * Pak::ParticleDescriptor, 172));
    CHECK(preserves(main + 2 * 188 + 0x98, 1));
    CHECK(preserves(main + state + 3 * 116, 2));
    CHECK(preserves(main + 0xb0, Pak::Base + 2 * 188));
    CHECK(preserves(main + 0xb4, Pak::Base + 187));
    CHECK(preserves(main + 0xb8, 0));
    CHECK(preserves(main + state + 0x70, Pak::Base + state + 3 * 116));
    CHECK(preserves(main + 2 * 188 + 0xb0, Pak::Base));
    CHECK(preserves(main + state + 2 * 116 + 0x70, Pak::Base + state + 4 * 116));
    return 0;
}

static int stageShell(const std::vector<uint8_t>& file, const std::vector<uint8_t>& stripped, bool shared) {
    namespace fs = std::filesystem;
    using fsw::vita::stageGxm;
    const auto root = fs::temp_directory_path() / ("fsw-gxm-" + std::to_string(std::random_device{}()));
    CHECK(fs::create_directory(root));
    struct Cleanup {
        fs::path path;
        ~Cleanup() { std::error_code ec; fs::remove_all(path, ec); }
    } cleanup{root};
    const auto before = MMI::GetBOLTPath();
    const std::string name = "Chapters/Shell.pak";
    const auto chapter = root / name;
    const auto images = root / "vita/pc/Shell.fswl";
    const auto partial = root / (name + ".partial");
    fs::create_directory(root / "Chapters");
    CHECK(std::ofstream(chapter, std::ios::binary).write(reinterpret_cast<const char*>(file.data()), file.size()));
    // Reuse the same shell for the Vulkan writer. Cancelling before
    // publication preserves a complete inventory. Once a level has
    // changed, the shared image bank may still be from the prior run.
    namespace install = fsw::install;
    std::ofstream(root / install::kMarkerName) << "shell";
    CHECK(install::prepare(root).status == install::Status::Ok);
    CHECK(install::preparedCurrent(root));
    CHECK(install::prepare(root, [](const auto&) { return false; }).status == install::Status::Cancelled);
    CHECK(install::preparedCurrent(root));
    // The writer has closed the temporary level but the launcher
    // has not published it yet. Stop during its checked readback.
    const auto tmp = root / "prepared/direct-shell.pak.fswl.part";
    CHECK(install::prepare(root, [&](const auto&) {
        return std::ifstream(tmp, std::ios::binary).peek() != 'F';
    }).status == install::Status::Cancelled);
    CHECK(install::preparedCurrent(root) && !fs::exists(tmp));
    CHECK(install::prepare(root, [](const auto& p) {
        return p.phase != install::Progress::Phase::Verifying;
    }).status == install::Status::Cancelled);
    CHECK(!install::preparedCurrent(root));
    CHECK(install::prepare(root).status == install::Status::Ok && install::preparedCurrent(root));
    // Stop inside a large shared image, once the bar has advanced
    // but before all its chunks have passed the checksum.
    const auto bank = root / "prepared/images.fswl";
    CHECK(fs::exists(bank) == shared);
    if (shared) {
        CHECK(fs::file_size(bank) > 256 * 1024);
        CHECK(install::prepare(root, [](const auto& p) {
            return p.phase != install::Progress::Phase::Verifying || !p.bytesDone || p.bytesDone == p.bytesTotal;
        }).status == install::Status::Cancelled);
        CHECK(!install::preparedCurrent(root) && !fs::exists(root / "prepared/images.fswl.part"));
        CHECK(fs::exists(bank) && install::prepare(root).status == install::Status::Ok && install::preparedCurrent(root));
    }
    CHECK(install::removePrepared(root, nullptr));
    const std::map<std::string, std::string> initial{{name, "original"}, {"Chapters/sound.bin", "keep"}};
    auto hashes = initial;
    auto matches = [&](const auto& data) {
        std::ifstream in(chapter, std::ios::binary);
        std::vector<uint8_t> bytes(fs::file_size(chapter));
        return in.read(reinterpret_cast<char*>(bytes.data()), bytes.size()) && bytes == data;
    };
    // Cancel after opening the outputs. The source and its copied hash
    // must survive until the graphics and compacted chapter agree.
    bool cancelled = false;
    CHECK(!stageGxm(root, hashes, [&](const auto& path) {
        cancelled = path == name && fs::exists(partial);
        return !cancelled;
    }));
    CHECK(cancelled && hashes == initial && matches(file) && MMI::GetBOLTPath() == before);
    CHECK(fs::remove(partial) && fs::remove(images));
    // Simulate damage between closing the outputs and checking them.
    // Neither a stale pak nor a damaged stream may replace the input.
    for (const auto& damage : {partial, images}) {
        bool changed = false;
        CHECK(!stageGxm(root, hashes, [&](const auto&) {
            // The writer replaces its blank header only at finish.
            if (!changed && std::ifstream(images, std::ios::binary).peek() == 'F') {
                std::ofstream out(damage, std::ios::binary | std::ios::app);
                changed = bool(out.put('x'));
            }
            return true;
        }));
        CHECK(changed && hashes == initial && matches(file) && MMI::GetBOLTPath() == before);
        CHECK(fs::remove(partial) && fs::remove(images));
    }
    CHECK(stageGxm(root, hashes, {}));
    CHECK(MMI::GetBOLTPath() == before && matches(stripped) && !fs::exists(partial));
    CHECK(hashes.size() == 1 && hashes.at("Chapters/sound.bin") == "keep");
    CHECK(!fs::exists(root / fsw::pc::handheld::folder / "Shell.fswl"));
    std::ifstream input(images, std::ios::binary);
    fsw::prepared::Reader reader;
    CHECK(reader.open(input, fsw::prepared::identify(stripped)) && reader.verify());

    // Keep a valid standalone file beside the checked one. The selection
    // must come from the inventory even if one of the two is damaged.
    using namespace fsw::prepared;
    fsw::PakView view;
    fsw::pc::Pak original;
    CHECK(view.Load(stripped) && original.load(file));
    const auto separate = fs::path(images).replace_extension(extension(GxmFormat::Separate));
    {
        std::ofstream out(separate, std::ios::binary);
        CHECK(fsw::vita::writePcTextures(original, fsw::vita::planPcTextures(original), out));
    }
    const auto source = identify(stripped);
    for (auto format : {GxmFormat::Separate, GxmFormat::Level}) {
        const auto path = fs::path(images).replace_extension(extension(format));
        ImageRef first{};
        fsw::vita::Texture info;
        Buffer reduced, full;
        {
            GxmCache cache;
            CHECK(cache.open(path, format, source, view, false) && cache.more());
            CHECK(cache.next(info, reduced, 256, false, false, &first) && info.index == 0 && info.width == 256);
            CHECK(cache.more() && cache.next(info, full, 0, true, true) && info.index == 1);
            CHECK(!cache.more() && cache.complete());
        }
        std::ifstream cpu(path, std::ios::binary);
        CHECK(GxmCache::reread(cpu, format, first, 0, info, full, 0, false) && info.width == 512);
        CHECK(full.size() >= reduced.size() && std::equal(reduced.begin(), reduced.end(), full.end() - reduced.size()));
        CHECK(!GxmCache::reread(cpu, format, first, 1, info, full, 0, false));
    }
    GxmCache stale;
    CHECK(!stale.open(images, GxmFormat::Level, identify(file), view, false));
    // Flip a byte in the discarded top mip. The cached reference
    // and the next fresh upload must both reject it.
    ImageRef saved{};
    fsw::vita::Texture texture;
    Buffer pixels;
    {
        GxmCache cache;
        CHECK(cache.open(images, GxmFormat::Level, source, view, false));
        CHECK(cache.next(texture, pixels, 256, false, false, &saved));
    }
    {
        std::fstream edit(images, std::ios::in | std::ios::out | std::ios::binary);
        const auto at = std::streamoff(saved.offset + sizeof texture);
        const auto byte = edit.seekg(at).get();
        CHECK(byte != EOF && edit.seekp(at).put(char(byte ^ 1)));
    }
    std::ifstream changed(images, std::ios::binary);
    CHECK(!GxmCache::reread(changed, GxmFormat::Level, saved, 0, texture, pixels, 256, false));
    GxmCache damaged;
    CHECK(damaged.open(images, GxmFormat::Level, source, view, false));
    CHECK(!damaged.next(texture, pixels, 256, false, false) && !damaged.complete());
    GxmCache missing;
    CHECK(!missing.open(root / "missing.fswl", GxmFormat::Level, source, view, false));
    return 0;
}

static int pcCache() {
    using namespace fsw::vita;
    std::mt19937 random(7);
    {
        // 32 x 8 DXT5, 2 levels: swizzled and back
        std::vector<uint8_t> linear(Texture::blockBytes(Texture::Ubc3, 32, 8, 0) + Texture::blockBytes(Texture::Ubc3, 32, 8, 1));
        for (auto& b : linear) b = uint8_t(random());
        std::vector<uint8_t> swizzled(linear.size()), back(linear.size());
        size_t at = 0;
        for (unsigned l = 0; l < 2; ++l) {
            SwizzleBlocks(linear.data() + at, swizzled.data() + at, 32 >> l, 8 >> l, 16, true);
            SwizzleBlocks(swizzled.data() + at, back.data() + at, 32 >> l, 8 >> l, 16, false);
            at += Texture::blockBytes(Texture::Ubc3, 32, 8, l);
        }
        CHECK(back == linear && swizzled != linear);
        // block (1, 0) of the 8 x 2 grid: Morton x in the odd bits -> swizzled block 2; block (0, 1) -> 1;
        // block (2, 0) -> 4 (the wider side's extra bit above the 2 x 2 square)
        CHECK(std::memcmp(swizzled.data() + 2 * 16, linear.data() + 1 * 16, 16) == 0);
        CHECK(std::memcmp(swizzled.data() + 1 * 16, linear.data() + 8 * 16, 16) == 0);
        CHECK(std::memcmp(swizzled.data() + 4 * 16, linear.data() + 2 * 16, 16) == 0);
        fsw::render::TextureImage a, b;
        const uint32_t packed = 0x29 | 15u << 8 | 2u << 16 | 5u << 20 | 3u << 24;
        CHECK(fsw::pc::decodeImage(linear, packed, a, false));
        CHECK(fsw::pc::decodePrepared({Texture::Ubc3, 8, 0, 32, 8, 2, swizzled}, b));
        CHECK(a.levels == b.levels && b.width == 32 && b.height == 8);
    }
    {
        uint8_t src[16]{}, dst[8]{};
        CHECK(!fsw::textures::encodeOpaqueDxt1({}, {}));
        CHECK(!fsw::textures::encodeOpaqueDxt1(std::span(src).first(15), dst));
        CHECK(!fsw::textures::encodeOpaqueDxt1(src, std::span(dst).first(7)));
    }
    // Exercise the memory limit and the remapped interleaved rotation keys even without a PC install.
    for (unsigned types : {30u, 31u}) {
        using fsw::pc::Pak;
        // Keep the narrow strip and also exercise a multi-chunk image in the shared bank.
        const unsigned logHeight = types == 30 ? 3 : 8;
        const unsigned top = 512 * (1u << logHeight) / 2, second = top / 4, keys = top + second;
        constexpr unsigned main = 0x800, tex = main + 0x100;
        std::vector<uint8_t> file(tex + keys + 32);
        auto put = [&](unsigned off, uint32_t value) { std::memcpy(&file[off], &value, 4); };
        put(0, 3);
        put(4, types == 30 ? 0x1d4 : 0x1e0);
        auto table = [&](unsigned i, unsigned offset, unsigned stride, unsigned count) {
            put(12 + i * 4, stride);
            put(12 + (types + i) * 4, Pak::Base + offset);
            put(12 + (2 * types + i) * 4, count);
        };
        table(Pak::Texture, 0, 20, 2);
        table(Pak::Animation - unsigned(types == 30), 0x30, 0x18, 1);
        put(12 + 12 * types, keys + 32);
        put(16 + 12 * types, tex - main);
        put(main + 12, (logHeight << 24) | 0x00920c29);  // DXT1, 512 wide, two mips
        put(main + 20 + 4, keys);
        put(main + 20 + 12, 0x02310f29);  // DXT5, 8 x 4, also holds animation keys
        put(main + 0x30, Pak::Base + 0x50);
        put(main + 0x34, 1);
        put(main + 0x54, Pak::Base + 0x80);
        put(main + 0x58, 1);
        put(main + 0x80, keys);
        put(main + 0x84, 4);
        put(main + 0x90, 0xbf800000);  // scale -1
        for (size_t i = tex; i < file.size(); ++i) file[i] = uint8_t(random());
        Pak pak;
        CHECK(pak.load(file));
        const auto plan = planPcTextures(pak, second + 32);
        CHECK(plan.full == keys + 32 && plan.total == second + 32 && plan.droppedLevels == 1);
        std::stringstream cache;
        CHECK(writePcTextures(pak, plan, cache));
        Texture info;
        std::vector<uint8_t> bytes;
        CHECK(readTexture(cache, info, bytes) && info.dropped == 1 && info.width == 256 && info.height == (1u << (logHeight - 1)));
        fsw::render::TextureImage cached, desktop;
        CHECK(fsw::pc::decodePrepared({info.format, info.bits, 0, info.width, info.height, info.levels, bytes}, cached));
        CHECK(pak.decodeTexture(0, desktop) && cached.levels.size() == 1 && cached.levels[0] == desktop.levels[1]);
        // A runtime cap selects the exact same lower level, skips the stored
        // padding once and leaves the next (single-level) texture intact.
        std::stringstream full;
        CHECK(writePcTextures(pak, planPcTextures(pak), full));
        Texture capped;
        std::vector<uint8_t> reduced;
        CHECK(readTexture(full, capped, reduced, 256) && reduced == bytes);
        CHECK(capped.packed == info.packed && capped.dropped == 1 && capped.width == 256 && capped.height == info.height);
        CHECK(readTexture(full, capped, reduced, 256) && capped.index == 1 && !capped.dropped);
        CHECK(full.peek() == EOF);
        full.clear();
        full.seekg(0);
        CHECK(readTexture(full, capped, reduced, 512) && capped.width == 512 && capped.levels == 2 && !capped.dropped);
        const auto stripped = stripPcPak(file, pak, plan);
        CHECK(!stageShell(file, stripped, logHeight == 8));
        {
            // This texture-only pak has no converted scene. A cancellation
            // between the two writes must leave an unusable level header.
            namespace prep = fsw::prepared;
            std::ostringstream out;
            std::stringstream images, extra;
            CHECK(!writeGxmDisc({}, images) && !writeGxmDisc(file, images));
            CHECK(!writeGxmChapter(pak, out, images, &extra));
            Pak split;
            CHECK(split.load(std::span(file).first(tex), std::span(file).subspan(tex)));
            CHECK(!writeGxmChapter(split, out, images, nullptr));
            CHECK(out.view().empty() && images.view().empty());
            auto bad = file;
            const uint32_t missing = UINT32_MAX;
            std::memcpy(&bad[main + 4], &missing, sizeof missing);
            Pak incomplete;
            CHECK(incomplete.load(bad) && !writeGxmChapter(incomplete, out, images, nullptr));
            CHECK(out.view().empty() && images.view().empty());
            unsigned calls = 0;
            CHECK(!writeGxmChapter(pak, out, images, nullptr, [&] { return ++calls < 3; }));
            CHECK(calls == 3 && images.view().size() > sizeof(Texture));
            const auto key = prep::identify(stripped);
            prep::GxmLevel level;
            CHECK(!level.open(images, key, 2, false));
            std::ostringstream compact;
            CHECK(writeGxmChapter(pak, compact, extra, nullptr));
            CHECK(std::ranges::equal(stripped, prep::Bytes(
                reinterpret_cast<const uint8_t*>(compact.view().data()), compact.view().size())));
            CHECK(!level.open(extra, prep::identify(file), 2, false));
            CHECK(level.open(extra, key, 2, false));
            CHECK(level.texture(0, capped, reduced, 256) && reduced == bytes);
            CHECK(level.texture(1, capped, reduced) && level.complete());
            compact.setstate(std::ios::badbit);
            CHECK(!writeGxmChapter(pak, compact, images, nullptr));
        }
        Pak small;
        // The Vita keeps memory files in the level's original main block.
        // The importer can still drop textures, then retire its view.
        fsw::PakView view;
        const auto head = std::span(stripped).first(tex);
        CHECK(!view.LoadPcMain(head, stripped.size() - tex - 1));
        CHECK(view.LoadPcMain(head, stripped.size() - tex));
        CHECK(view.Main() == stripped.data() + main && !view.TextureBlock() && view.Pc()->textures().empty());
        CHECK(view.LoadPcBorrowedHead(head, {stripped.begin() + tex, stripped.end()}));
        CHECK(view.Main() == stripped.data() + main && view.MapZoomBlock().data() == stripped.data() + 0x800);
        view.ReleaseTextureBlock();
        CHECK(!view.TextureBlock() && view.Pc()->file().data() == stripped.data());
        view.KeepSurfaceNames();
        CHECK(!view.Main() && !view.Pc() && view.MapZoomBlock().empty());
        CHECK(small.load(stripped) && small.textures().size() == 32);
        CHECK(std::memcmp(small.textures().data(), file.data() + tex + keys, 32) == 0);
        CHECK(std::memcmp(small.main().data() + 0x80, "\0\0\0\0", 4) == 0);
        CHECK(!small.decodeTexture(0, cached) && small.decodeTexture(1, cached));
        CHECK(pak.decodeTexture(1, desktop) && cached.levels == desktop.levels);
        // Four colour indices in each row. Test descending, reversed
        // and identical endpoints. Either mip can prevent a conversion.
        put(main + 20 + 12, 0x02220f29);  // DXT5, 4 x 4 and 2 x 2
        for (uint32_t colours : {0xf80007e0u, 0x07e0f800u, 0xfffefffeu}) {
            for (unsigned transparent : {0u, 1u, 2u}) {
                for (unsigned level = 0; level < 2; ++level) {
                    const auto offset = tex + keys + level * 16;
                    put(offset, transparent == level ? 254u : 255u);
                    put(offset + 4, 0);
                    put(offset + 8, colours);
                    put(offset + 12, 0xe4e4e4e4u);
                }
                Pak test;
                CHECK(test.load(file));
                std::stringstream encoded;
                CHECK(writePcTextures(test, planPcTextures(test), encoded));
                CHECK(readTexture(encoded, info, bytes) && info.index == 0);
                CHECK(readTexture(encoded, info, bytes) && info.index == 1 && info.levels == 2);
                CHECK(encoded.peek() == EOF);
                const bool opaque = transparent == 2;
                CHECK(info.format == (opaque ? Texture::Ubc1 : Texture::Ubc3));
                CHECK(((info.packed >> 8) & 255) == (opaque ? 12u : 15u));
                CHECK(bytes.size() == (opaque ? 16u : 32u));
                CHECK(test.decodeTexture(1, desktop));
                CHECK(fsw::pc::decodePrepared({info.format, info.bits, 0, info.width, info.height,
                                               info.levels, bytes}, cached));
                CHECK(cached.levels == desktop.levels);
            }
        }
    }
    const char* root = std::getenv("FSW_TEST_PC_INSTALL");
    if (!root || !*root) return 0;
    namespace fs = std::filesystem;
    for (const char* name : {"Shell.pak", "Training1.PAK"}) {
        const auto path = fs::path(root) / "Chapters" / name;
        if (!fs::is_regular_file(path)) continue;
        std::vector<uint8_t> file(fs::file_size(path));
        std::ifstream(path, std::ios::binary).read(reinterpret_cast<char*>(file.data()), std::streamsize(file.size()));
        fsw::pc::Pak pak;
        CHECK(pak.load(file));
        const auto plan = planPcTextures(pak);
        CHECK(plan.total <= kPcTextureBudget || !plan.droppedLevels);
        std::stringstream cache;
        CHECK(writePcTextures(pak, plan, cache));
        unsigned blocks = 0, records = 0;
        while (cache.peek() != EOF) {
            Texture info;
            std::vector<uint8_t> bytes;
            CHECK(readTexture(cache, info, bytes));
            CHECK(info.index < plan.entries.size() && plan.entries[info.index].kind != PcTexturePlan::None);
            fsw::render::TextureImage cached, desktop;
            CHECK(fsw::pc::decodePrepared({info.format, info.bits, unsigned(info.paletteBytes()), info.width,
                                           info.height, info.levels, bytes}, cached));
            CHECK(pak.decodeTexture(info.index, desktop));
            // the desktop's levels from the first one the cache keeps
            CHECK(desktop.levels.size() == cached.levels.size() + info.dropped);
            for (size_t l = 0; l < cached.levels.size(); ++l) CHECK(cached.levels[l] == desktop.levels[l + info.dropped]);
            blocks += info.format != Texture::Linear;
            ++records;
        }
        CHECK(blocks > 0 && records > blocks);
        const auto stripped = stripPcPak(file, pak, plan);
        CHECK(!stripped.empty() && stripped.size() < file.size());
        fsw::pc::Pak small;
        CHECK(small.load(stripped));
        CHECK(small.count(fsw::pc::Pak::Descriptor) == pak.count(fsw::pc::Pak::Descriptor));
        for (auto type : {fsw::pc::Pak::ParticleState, fsw::pc::Pak::ParticleDescriptor})
            CHECK(small.count(type) == pak.count(type) / (hasRepeatedParticleGraph(pak) ? 2u : 1u));
        size_t meshBytes[6]{}, compacted = 0;
        for (uint32_t d = 0; d < pak.count(fsw::pc::Pak::Descriptor); ++d) {
            fsw::pc::Draw a, b;
            const bool ok = fsw::pc::decodeDraw(pak, d, a);
            CHECK(ok == fsw::pc::decodeDraw(small, d, b));
            if (!ok) continue;
            // the Vita's compacted copy draws the same triangles and lines with the same vertices
            fsw::pc::Draw c;
            CHECK(fsw::pc::decodeDraw(pak, d, c));
            fsw::pc::compactDraw(c);
            CHECK(c.geometry.indices.size() == a.geometry.indices.size() && c.lines.size() == a.lines.size());
            CHECK(c.geometry.vertices.size() <= a.geometry.vertices.size() && c.colours.rgba.size() == c.geometry.vertices.size());
            for (size_t k = 0; k < a.geometry.indices.size() + a.lines.size(); ++k) {
                const bool tri = k < a.geometry.indices.size();
                const uint32_t va = tri ? a.geometry.indices[k] : a.lines[k - a.geometry.indices.size()];
                const uint32_t vc = tri ? c.geometry.indices[k] : c.lines[k - a.geometry.indices.size()];
                CHECK(std::memcmp(&a.geometry.vertices[va], &c.geometry.vertices[vc], 64) == 0 &&
                      a.colours.rgba[va] == c.colours.rgba[vc]);
            }
            compacted += c.geometry.vertices.size();
            meshBytes[0] += a.geometry.vertices.size() * 64;
            meshBytes[1] += a.geometry.indices.size() * 4;
            meshBytes[2] += a.colours.rgba.size() * 4;
            meshBytes[3] += a.secondary.size() * 4;
            meshBytes[4] += a.adjacent.size() * 128;
            meshBytes[5] += a.lines.size() * 4;
            CHECK(a.geometry.indices == b.geometry.indices && a.lines == b.lines && a.colours.rgba == b.colours.rgba);
            CHECK(a.geometry.vertices.size() == b.geometry.vertices.size() &&
                  std::memcmp(a.geometry.vertices.data(), b.geometry.vertices.data(),
                              a.geometry.vertices.size() * sizeof a.geometry.vertices[0]) == 0);
        }
        std::printf("%s: compacted vertices %.1f MiB\n", name, compacted * 64 / 1048576.0);
        std::printf("%s: decoded draws: vertices %.1f MiB, indices %.1f, colours %.1f, secondary %.1f, adjacent %.1f, lines %.1f\n",
                    name, meshBytes[0] / 1048576.0, meshBytes[1] / 1048576.0, meshBytes[2] / 1048576.0,
                    meshBytes[3] / 1048576.0, meshBytes[4] / 1048576.0, meshBytes[5] / 1048576.0);
        for (uint32_t t = 0; t < pak.count(fsw::pc::Pak::Texture); ++t) {
            int w0, h0, w1, h1;
            CHECK(pak.textureSize(t, &w0, &h0) == small.textureSize(t, &w1, &h1) && w0 == w1 && h0 == h1);
            fsw::pc::Pak::Volume v0, v1;
            const bool volume = pak.readVolume(t, v0);
            CHECK(volume == small.readVolume(t, v1));
            if (volume) CHECK(v0.texels.size() == v1.texels.size() &&
                              std::equal(v0.texels.begin(), v0.texels.end(), v1.texels.begin()));
        }
        // the animation keys some DXT5 blocks carry (CAnimation::PostPostLoad) read the same from the stripped pak
        // (the stripped pak read as the Vita reads it: the texture block apart, fsw/main/level.cpp LoadLevel)
        fsw::PakView before, after, whole;
        std::vector<fsw::scene::AnimationSet> a, b;
        const uint64_t split = fsw::pc::Pak::headSize(stripped);
        CHECK(split > 0x800 && split <= stripped.size());
        CHECK(before.Load(file) && whole.Load(stripped) &&
              after.LoadPcBorrowedHead(std::span(stripped).first(size_t(split)),
                                       {stripped.begin() + std::ptrdiff_t(split), stripped.end()}));
        CHECK(after.MainSize() == whole.MainSize() && std::equal(after.Main(), after.Main() + after.MainSize(), whole.Main()));
        CHECK(after.TextureBlockSize() == whole.TextureBlockSize() &&
              std::equal(after.TextureBlock(), after.TextureBlock() + after.TextureBlockSize(), whole.TextureBlock()));
        CHECK(fsw::LoadAnimationSets(before, &a, nullptr) && fsw::LoadAnimationSets(after, &b, nullptr));
        CHECK(a.size() == b.size());
        size_t tracks = 0;
        for (size_t i = 0; i < a.size(); ++i) {
            CHECK(a[i].anims.size() == b[i].anims.size());
            for (size_t j = 0; j < a[i].anims.size(); ++j) {
                CHECK(a[i].anims[j].tracks.size() == b[i].anims[j].tracks.size());
                for (size_t k = 0; k < a[i].anims[j].tracks.size(); ++k, ++tracks)
                    CHECK(a[i].anims[j].tracks[k].rot == b[i].anims[j].tracks[k].rot &&
                          a[i].anims[j].tracks[k].pos == b[i].anims[j].tracks[k].pos);
            }
        }
        after.ReleaseTextureBlock();
        CHECK(!after.TextureBlock() && !after.TextureBlockSize() && after.Pc()->textures().empty() &&
              after.MainSize() == whole.MainSize());
        std::printf("%s: %zu animation tracks identical\n", name, tracks);
        std::printf("%s: %u records (%u UBC), %.1f MiB cache, pak %.1f -> %.1f MiB\n", name, records, blocks,
                    plan.total / 1048576.0, file.size() / 1048576.0, stripped.size() / 1048576.0);
    }
    return 0;
}

int main() {
    using namespace fsw::vita;
    auto hash = [](const std::string& name) { return fsw::sha256Hex(name.data(), name.size()); };
    auto check = [&](std::string data) {
        std::istringstream stream(data);
        return verify(stream, hash);
    };
    auto row = hash("file") + " file\n";
    auto data = manifest(row);
    CHECK(check(data));
    // The two games' folders never pass for each other.
    const auto checkTh = [&](std::string data, bool older = false) {
        std::istringstream stream(data);
        return verifyTh(stream, hash, older);
    };
    CHECK(!checkTh(data) && !checkTh(data, true));
    CHECK(checkTh(manifest(row, thVersion)) && !check(manifest(row, thVersion)));
    CHECK(!checkTh(manifest(row, "FSWTH-VITA-0")) && checkTh(manifest(row, "FSWTH-VITA-0"), true));
    CHECK(!checkTh(manifest(row, thVersion) + row) && !checkTh(manifest(hash("other") + " file\n", thVersion)));
    auto discPack = [&](std::string rows) {
        return manifest(rows).replace(0, sizeof(version) - 1, discVersion);
    };
    auto disc = hash("FSW.BLT") + " FSW.BLT\n";
    CHECK(check(discPack(disc)));
    auto previous = [&](std::string rows) {
        return manifest(rows).replace(0, sizeof(version) - 1, previousVersion);
    };
    CHECK(check(previous(disc)));
    const auto playback = [&](const std::string& data) {
        std::istringstream stream(data);
        return verify(stream, hash, PackUse::Playback);
    };
    // The inventory's revision picks the graphics reader.
    const auto usesStreams = [&](const std::string& data) -> int {
        std::istringstream stream(data);
        bool streams = false;
        CHECK(verify(stream, hash, PackUse::Playback, &streams));
        return streams;
    };
    CHECK(usesStreams(data) && !usesStreams(discPack(disc)));
    CHECK(!levelStreams(version) && !levelStreams(std::string(version) + "0 "));
    auto cache = hash("Chapters/Shell.pak") + " Chapters/Shell.pak\n";
    cache += hash("vita/ps2look/Training1.mesh") + " vita/ps2look/Training1.mesh\n";
    CHECK(!playback(discPack(cache)));
    CHECK(playback(discPack(disc)));
    for (const char* prefix : {previousVersion, shadowVersion, textureVersion, coordinateVersion,
                               headVersion, bodyVersion, interiorVersion, blockVersion, particleVersion,
                               separateVersion}) {
        const auto pack = manifest(cache).replace(0, sizeof(version) - 1, prefix);
        CHECK(!check(pack) && playback(pack) && !usesStreams(pack));
        CHECK(!playback(pack.substr(0, pack.size() - 1)));
        auto changed = pack;
        changed[std::strlen(prefix) - 1] = 'X';
        CHECK(!playback(changed));
    }
    CHECK(check(manifest(disc).replace(0, sizeof(version) - 1, separateVersion)));
    CHECK(!check(manifest(row).replace(0, sizeof(version) - 1, separateVersion)));
    CHECK(check(manifest(disc).replace(0, sizeof(version) - 1, particleVersion)));
    CHECK(!check(manifest(row).replace(0, sizeof(version) - 1, particleVersion)));
    CHECK(check(manifest(disc).replace(0, sizeof(version) - 1, blockVersion)));
    CHECK(!check(manifest(row).replace(0, sizeof(version) - 1, blockVersion)));
    CHECK(check(manifest(disc).replace(0, sizeof(version) - 1, interiorVersion)));
    CHECK(!check(manifest(row).replace(0, sizeof(version) - 1, interiorVersion)));
    CHECK(check(manifest(disc).replace(0, sizeof(version) - 1, bodyVersion)));
    CHECK(!check(manifest(row).replace(0, sizeof(version) - 1, bodyVersion)));
    CHECK(check(manifest(disc).replace(0, sizeof(version) - 1, headVersion)));
    CHECK(!check(manifest(row).replace(0, sizeof(version) - 1, headVersion)));
    CHECK(check(manifest(disc).replace(0, sizeof(version) - 1, coordinateVersion)));
    CHECK(!check(manifest(row).replace(0, sizeof(version) - 1, coordinateVersion)));
    CHECK(check(manifest(disc).replace(0, sizeof(version) - 1, textureVersion)));
    CHECK(!check(manifest(row).replace(0, sizeof(version) - 1, textureVersion)));
    CHECK(check(manifest(disc).replace(0, sizeof(version) - 1, shadowVersion)));
    CHECK(!check(manifest(row).replace(0, sizeof(version) - 1, shadowVersion)));
    CHECK(!check(previous(hash("Chapters/Shell.pak") + " Chapters/Shell.pak\n" + disc)));
    CHECK(!check(previous(disc + hash("vita/ps2look/Training1.mesh") + " vita/ps2look/Training1.mesh\n")));
    CHECK(!check(discPack(row)));
    CHECK(!check(discPack(hash("Chapters/Shell.pak") + " Chapters/Shell.pak\n" + disc)));
    CHECK(!check(discPack(disc + hash("vita/pc/Shell.gxm") + " vita/pc/Shell.gxm\n")));
    CHECK(!check(discPack(disc).replace(11, 2, "ZZ")));
    CHECK(!check(data.substr(0, data.size()-1)));
    data[0] = 'X';
    CHECK(!check(data));
    CHECK(!check(manifest(row+row)));
    CHECK(!check(manifest(hash("file")+" other\n")));
    CHECK(!check(manifest(hash("../file")+" ../file\n")));
    if (int failed = nativeTextures()) return failed;
    if (int failed = handheldCoordinates()) return failed;
    if (int failed = preparedBounds()) return failed;
    if (int failed = handheldShadows()) return failed;
    for (unsigned n = 0; n <= 8; ++n) {
        fsw::pc::Pak pak;
        fsw::pc::handheld::Header header{0x304d5346 + (n << 24)};
        std::string raw(reinterpret_cast<const char*>(&header), sizeof header);
        std::istringstream in(raw + std::string(n >= 5 ? 4 : 0, '\0'));
        fsw::pc::handheld::Reader reader(in);
        CHECK(reader.begin(pak) == (n >= 1 && n <= 7));
        if (n >= 1 && n <= 7) CHECK(in.peek() == EOF);
        raw[0] = '?';
        std::istringstream corrupt(raw);
        CHECK(!fsw::pc::handheld::Reader(corrupt).begin(pak));
    }
    if (int failed = drawBoxes()) return failed;
    if (int failed = bodySlots()) return failed;
    if (int failed = rigidShadows()) return failed;
    if (int failed = handheldCache()) return failed;
    if (int failed = particleImages()) return failed;
    if (int failed = particleTables()) return failed;
    if (int failed = pcCache()) return failed;
    // The bundled FFmpeg 7.1 demuxer reports EIO at the last XMV packet.
    // Opening the first attract loop must drain its complete stereo track.
    if (const char* xbox = std::getenv("FSW_TEST_XBOX_INSTALL"); xbox && *xbox && fsw::media::Bink::available()) {
        fsw::media::Bink input;
        CHECK(input.open(std::filesystem::path(xbox) / "Attract/Attract1.stream"));
        CHECK(input.next() && input.pcm.size() > 60 * 48000 * 2);
        CHECK(input.open(std::filesystem::path(xbox) / "Attract/Attract1.stream", {}, 30));
        CHECK(input.fps == 30 && input.frames == 1830);
        MMI::YuvFrame frame;
        for (int i = 0; i < input.frames; ++i) {
            CHECK(input.nextYuv(frame) && input.frame == i);
            CHECK(frame.width == 640 && frame.height == 480 && frame.y && frame.cb && frame.cr);
        }
        CHECK(!input.nextYuv(frame) && input.rewind() && input.nextYuv(frame) && input.frame == 0);
    }
    {
        std::istringstream index(std::string("\3\0\0\0\2\0\0\0", 8)), video("abcd");
        std::vector<uint8_t> unit;
        CHECK(readAccessUnit(index, video, unit) && unit.size() == 3 && unit[2] == 'c');
        CHECK(!readAccessUnit(index, video, unit));
        CHECK(!readAccessUnit(index, video, unit));
        std::istringstream invalid(std::string(4, char(0xff)));
        CHECK(!readAccessUnit(invalid, video, unit) && unit.size() == 2);
    }
    {
        // the in-game movies' AVC: where they go, which videos they are, and the IDR test the Vita seeks with
        CHECK(ipuMoviePath("FSWINTRO.STREAM") == "vita/video/FSWINTRO");
        std::vector<std::string> names;
        for (const auto* v : ipuMovieEntries()) names.push_back(v->name);
        CHECK((names == std::vector<std::string>{"FSWCONCEPT.STREAM", "TRAINING1.STREAM", "TRAINING2.STREAM",
                                                 "TRAINING3.STREAM", "TRAINING4.STREAM", "TRAINING5.STREAM",
                                                 "FSWINTRO.STREAM", "FSWOUTRO.STREAM"}));
        const uint8_t sps[] = {0, 0, 0, 1, 0x67, 0x42}, idr[] = {0, 0, 1, 0x65}, p[] = {0, 0, 0, 1, 0x41, 0};
        CHECK(firstNalType(sps, sizeof sps) == 7 && firstNalType(idr, sizeof idr) == 5 && firstNalType(p, sizeof p) == 1);
        CHECK(firstNalType(sps, 3) == -1);
    }
    {
        // Mixed start codes, SEI with an escaped start code, an SPS straddling the read buffer.
        const std::string idr("\0\0\0\1\x67\0\0\1\x68\0\0\1\x06\0\0\3\1\0\0\1\x65", 21);
        const std::string p("\0\0\0\1\x41", 5);
        const auto inter = p + std::string(65534 - idr.size() - p.size(), 'x');
        auto test = [&](const std::string& data, unsigned frames) {
            std::istringstream input(data);
            std::ostringstream output;
            Movie info;
            info.width = info.height = 32;
            info.rate = 30;
            info.scale = 1;
            info.frames = frames;
            return indexMovie(input, output, info) ? output.str() : std::string();
        };
        std::istringstream index(test(idr + inter + idr, 3));
        Movie header;
        uint32_t sizes[3];
        CHECK(index.read(reinterpret_cast<char*>(&header), sizeof header) && header.frames == 3);
        CHECK(index.read(reinterpret_cast<char*>(sizes), sizeof sizes));
        CHECK(sizes[0] == idr.size() && sizes[1] == inter.size() && sizes[2] == idr.size());
        CHECK(test(idr + p, 1).empty() && test(idr, 2).empty() && test(p, 1).empty());
        CHECK(test(idr + idr.substr(0, 9), 1).empty() && test(idr + p.substr(0, 4), 1).empty());
    }
    for (auto count : {16u, 256u, 257u}) {
        fsw::render::TextureImage src;
        src.width = 32;
        src.height = 16;
        src.levels = {std::vector<uint32_t>(512), std::vector<uint32_t>(128, 0x80800000)};
        for (unsigned i = 0; i < 512; ++i) src.levels[0][i] = 0x80800000 + i % count;
        std::stringstream stream;
        CHECK(writeTexture(stream, 17, src));
        Texture dst;
        std::vector<uint8_t> raw;
        CHECK(readTexture(stream, dst, raw));
        CHECK(dst.index == 17 && dst.levels == 2);
        CHECK(dst.bits == (count == 16 ? 4u : count == 256 ? 8u : 32u));
        fsw::gxm::LinearTexture expected;
        CHECK(expected.pack(src) && raw == expected.bytes && dst.paletteBytes() == expected.offset);
        std::istringstream truncated(stream.str().substr(0, 65));
        CHECK(!readTexture(truncated, dst, raw));
    }
    {
        // The smaller mip introduces the seventeenth colour. Both levels
        // must use P8 and address a single palette before either image.
        fsw::render::TextureImage image;
        image.width = 32;
        image.height = 8;
        image.levels = {std::vector<uint32_t>(256), std::vector<uint32_t>(64, 17)};
        for (unsigned i = 0; i < 256; ++i) image.levels[0][i] = 1 + i % 16;
        std::stringstream cache;
        CHECK(writeTexture(cache, 0, image));
        CHECK(writeTexture(cache, 1, image));
        for (unsigned i = 0; i < 2; ++i) {
            Texture record;
            fsw::render::PreparedTexture data;
            CHECK(readTexture(cache, record, data.bytes));
            CHECK(record.index == i && record.bits == 8 && record.paletteBytes() == 1024);
            CHECK(data.bytes.size() == 1024 + 256 + 64 && data.bytes[64] == 17);
            CHECK(data.bytes[1024 + 15] == 15 && data.bytes[1024 + 256] == 16);
        }
    }
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / ("fsw-vpk-" + std::to_string(std::random_device{}()));
    CHECK(fs::create_directory(root));
    struct Cleanup {
        fs::path root;
        ~Cleanup() { std::error_code ec; fs::remove_all(root, ec); }
    } cleanup{root};
    {
        const auto path = root / "sample.yuv";
        const uint8_t samples[] = {16,16,16,16,128,128,235,235,235,235,128,128};
        std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(samples), sizeof samples);
        PanelReel reel;
        CHECK(!reel.open(path, 1, 4, 2));
        CHECK(!PanelReel().open(path, 2, 2, 3));
        CHECK(reel.open(path, 2, 2, 2));
        uint8_t pixels[16];
        CHECK(!reel.decode(-1, pixels) && !reel.decode(2, pixels));
        for (int i : {0, 1, 0, 0, 1, 1}) {
            CHECK(reel.decode(i, pixels));
            CHECK(pixels[0] == (i ? 255 : 0) && pixels[15] == 128);
        }
    }
    {
        // Clock and loop of a prepared reel independent of any video archive.
        MMI::IPUSTREAM stream;
        auto decoder = [](int frame, uint8_t* dst) { *dst = uint8_t(frame); return true; };
        CHECK(!stream.OpenFrames(180, 780, 0, 30, decoder));
        CHECK(!stream.OpenFrames(180, 780, 3, 0, decoder));
        CHECK(stream.OpenFrames(180, 780, 3, 30, decoder));
        CHECK(stream.IsOpen() && stream.Width() == 180 && stream.Height() == 780);
        stream.SetLoop(true);
        for (int f : {0, 1, 1, 2, 2, 0}) {
            CHECK(stream.Play(1.f/60) == f && *stream.Pixels() == f);
        }
        CHECK(stream.Close() && !stream.IsOpen());
        CHECK(stream.OpenFrames(640, 480, 3, 30, decoder));
        stream.SetLoop(false);
        for (int f : {0, 1, 1, 2, 2, 2, 3}) CHECK(stream.Play(1.f/60) == f);
        CHECK(!stream.Failed() && !stream.Planar());
        // A film's planes instead of pixels; there is no archive to fall back to, so the last picture stays.
        int good = 1;
        auto planes = [&](int frame, uint8_t* dst) {
            if (frame > good) return false;
            std::memset(dst, 0x20 + frame, 640 * 480 * 3 / 2);
            return true;
        };
        CHECK(stream.OpenFrames(640, 480, 3, 30, planes, true) && stream.Planar());
        for (int f : {0, 1, 1}) CHECK(stream.Play(1.f/60) == f && stream.Pixels()[640 * 480 * 3 / 2 - 1] == 0x20 + f);
        stream.Play(1.f/60);
        CHECK(stream.Failed() && stream.Planar() && stream.Pixels()[0] == 0x21);
    }
    {
        const auto path = root / "sample.pcm";
        const int16_t pcm[] = {100, -50, 1234, -2345, 1000, 23};
        std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(pcm), sizeof pcm);
        MoviePcm source(path);
        int16_t out[8]{};
        CHECK(source.valid() && source.Channels() == 2 && source.Read(out, 2) == 2);
        CHECK(source.Read(out + 4, 2) == 1 && !std::memcmp(out, pcm, sizeof pcm));
        CHECK(source.Read(out, 1) == 0 && source.Rewind() && source.Read(out, 4) == 3);
        CHECK(!MoviePcm(root / "missing.pcm").valid());
    }
    const auto file = root / "test.vpk";
    if (auto* sample = std::getenv("FSW_TEST_VPK")) fs::copy_file(sample, file);
    else std::ofstream(file, std::ios::binary) << "PK\003\004eboot.bin sce_sys/param.sfo";
    const auto sha = fsw::install::hashFile(file);
    using fsw::install::Status;
    CHECK(vpk(kFsw, root, file, "", "bad").status == Status::BadData);
    CHECK(!fs::exists(root / "FSW.vpk"));
    CHECK(vpk(kFsw, root, file, "", sha, [](const auto&) { return false; }).status == Status::Cancelled);
    CHECK(!fs::exists(root / "FSW.vpk.partial"));
    CHECK(vpk(kFsw, root, file, "", sha).status == Status::Ok);
    CHECK(fsw::install::hashFile(root / "FSW.vpk") == sha);
    CHECK(vpk(kFsw, root, file, "", sha).status == Status::Busy);
    CHECK(vpk(kTh, root, file, "", sha).status == Status::Ok || std::getenv("FSW_TEST_VPK"));  // beside the first game's
    {
        // A package with its title id, stored and compressed: only the game that it belongs to takes it.
        const auto package = [&](const std::string& id, bool compressed) {
            std::string sfo = "PSF TITLE_ID " + id + std::string(300, ' '), data = sfo;
            if (compressed) {
                z_stream z{};
                deflateInit2(&z, 9, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY);
                data.resize(1024);
                z.next_in = reinterpret_cast<Bytef*>(sfo.data()), z.avail_in = uInt(sfo.size());
                z.next_out = reinterpret_cast<Bytef*>(data.data()), z.avail_out = uInt(data.size());
                deflate(&z, Z_FINISH);
                data.resize(z.total_out);
                deflateEnd(&z);
            }
            std::string head("PK\003\004", 4);
            const auto word = [&](size_t n) { head += char(n), head += char(n >> 8); };
            for (size_t n : {size_t(20), size_t(0), size_t(compressed ? 8 : 0), size_t(0), size_t(0), size_t(0), size_t(0), data.size(), size_t(0), sfo.size(),
                             size_t(0), size_t(17), size_t(0)}) word(n);
            const auto path = root / (id + (compressed ? "-z" : "") + ".vpk");
            std::ofstream(path, std::ios::binary) << head << "sce_sys/param.sfo" << data << "eboot.bin";
            return path;
        };
        fs::create_directories(root / "both");
        for (bool compressed : {false, true}) {
            const auto one = package("FSWPORT01", compressed), two = package("FSWPORT02", compressed);
            CHECK(vpk(kFsw, root / "both", two, "", "").status == Status::BadData);
            CHECK(vpk(kTh, root / "both", one, "", "").status == Status::BadData);
            CHECK(fs::is_empty(root / "both"));
            CHECK(vpk(kFsw, root / "both", one, "", "").status == Status::Ok && vpk(kTh, root / "both", two, "", "").status == Status::Ok);
            CHECK(fsw::install::hashFile(root / "both/FSW.vpk") == fsw::install::hashFile(one) && fsw::install::hashFile(root / "both/FSWTH.vpk") == fsw::install::hashFile(two));
            fs::remove(root / "both/FSW.vpk"), fs::remove(root / "both/FSWTH.vpk");
        }
    }
    fsw::launcher::LauncherSettings settings;
    settings.vitaUrl = "https://github.com/acme/project/releases/latest/download/other.vpk";
    settings.vitaSha256 = sha;
    CHECK(settings.vitaThUrl.ends_with("/FSWPORT02.vpk"));
    settings.vitaThUrl = "https://github.com/acme/project/releases/latest/download/second.vpk";
    CHECK(fsw::launcher::saveLauncherSettings(settings, root / "settings.ini"));
    auto loaded = fsw::launcher::loadLauncherSettings(root / "settings.ini");
    CHECK(loaded.vitaUrl == settings.vitaUrl && loaded.vitaSha256 == sha);
    CHECK(loaded.vitaThUrl == settings.vitaThUrl && loaded.vitaThSha256.empty());
    {
        // The owner's mods go to the Vita as stored chunks with the same files, bytes and asset entries.
        namespace a = fsw::assets;
        const auto install = root / "install", vitaRoot = root / "vita";
        CHECK(overrides(install, vitaRoot));  // no overrides: nothing to do
        CHECK(!fs::exists(vitaRoot / a::kFolder / a::kOverrideIndexName));
        std::vector<uint8_t> text(300000, 'x'), payload(70000);
        for (size_t i = 0; i < payload.size(); ++i) payload[i] = uint8_t(i * 7 / 5);
        std::vector<a::Source> sources{a::BytesSource(text, "LANGUAGE/TEXT_ENG.LNG", ""),
                                       a::BytesSource(payload, "#texture/0101", "")};
        sources[1].flags = a::kInternal;
        sources[1].assetKind = a::kTextureOverride;
        sources[1].assetKey[0] = 1, sources[1].assetKey[31] = 1;
        std::string error;
        CHECK(a::Write(install / a::kFolder, a::kOverrideIndexName, "override-", sources, {}, nullptr, &error));
        auto before = a::Library::Load(install / a::kFolder, a::kOverrideIndexName);
        CHECK(before && before->compressedChunks() > 0);
        CHECK(overrides(install, vitaRoot, &error));
        auto after = a::Library::Load(vitaRoot / a::kFolder, a::kOverrideIndexName, &error);
        CHECK(after && after->compressedChunks() == 0 && after->fileCount() == 2);
        for (uint32_t i = 0; i < 2; ++i) {
            const auto& info = after->info(i);
            const auto& want = info.path == "LANGUAGE/TEXT_ENG.LNG" ? text : payload;
            CHECK(info.size == want.size() && info.flags == (&want == &payload ? uint32_t(a::kInternal) : 0u));
            std::vector<uint8_t> got(want.size());
            CHECK(after->open(i)->read(0, got.data(), got.size()) && got == want);
        }
        auto entries = after->assetEntries();
        CHECK(entries.size() == 1 && entries[0].kind == a::kTextureOverride && entries[0].key[31] == 1);
        CHECK(after->info(entries[0].file).path == "#texture/0101");
    }
    {
        // The language packages go to the Vita as stored chunks (index.fswi + lang-*.fswp), their movies as plain files.
        namespace a = fsw::assets;
        const auto install = root / "lang-install", vitaRoot = root / "lang-vita";
        const auto plain = root / "plain-vita";
        std::string error;
        CHECK(languages(install, plain, &error));
        const auto base = a::Library::Load(plain / a::kFolder, a::kIndexName, &error);
        CHECK(base && base->compressedChunks() == 0 && base->find(fsw::install::kRussianTable) &&
              base->find(a::LanguageInfoPath("Russian")) && base->find(a::LanguageInfoPath("English")));
        CHECK(fs::exists(plain / a::kFolder / "lang-russian.fswp"));
        // A packed install made before the translation was available.
        std::vector<uint8_t> table(200000, 'f'), movie(100000, 'm'), level(50000, 'l');
        const std::string info = "[language]\nname = French\ncode = FRE\ntext = Languages/French/Text.lng\n";
        std::vector<a::Source> sources{a::BytesSource(table, "Languages/French/Text.lng", "lang-french"),
                                       a::BytesSource(movie, "Languages/French/Movies/ATTRACT1.PSS", "lang-french"),
                                       a::BytesSource({info.begin(), info.end()}, "Languages/French/language.ini", "lang-french"),
                                       a::BytesSource(level, "Chapters/Training1.PAK", "level-training1")};
        CHECK(a::Write(install / a::kFolder, a::kIndexName, "", sources, {}, nullptr, &error));
        std::vector<std::string> movies;
        CHECK(languages(install, vitaRoot, &error, &movies));
        // the movie: a plain file for the conversion
        CHECK(movies.size() == 1 && movies[0] == "Languages/French/Movies/ATTRACT1.PSS");
        CHECK(fs::file_size(vitaRoot / movies[0]) == movie.size());
        auto after = a::Library::Load(vitaRoot / a::kFolder, a::kIndexName, &error);
        CHECK(after && after->compressedChunks() == 0 && after->find(a::LanguageInfoPath("Russian")));
        CHECK(after && after->find("Languages/French/Text.lng") && after->find("Languages/French/language.ini") &&
              !after->find("Languages/French/Movies/ATTRACT1.PSS") && !after->find("Chapters/Training1.PAK"));
        CHECK(fs::exists(vitaRoot / a::kFolder / "lang-french.fswp"));
        CHECK(after && after->find(fsw::install::kRussianTable) && fs::exists(vitaRoot / a::kFolder / "lang-russian.fswp"));

        // --keep-plain upgrades can supply loose files alongside an older package.
        const auto loose = root / "loose-vita";
        fs::create_directories(install / "Languages/French/Movies");
        std::ofstream(install / "Languages/French/language.ini") << info;
        std::ofstream(install / "Languages/French/Text.lng") << "loose";
        std::ofstream(install / movies[0]) << "first";
        std::ofstream(install / "Languages/French/Movies/second.bik") << "second";
        movies.clear();
        CHECK(languages(install, loose, &error, &movies));
        CHECK(movies.size() == 2);
        CHECK(fs::file_size(loose / "Languages/French/Movies/ATTRACT1.PSS") == 5);
        CHECK(fs::file_size(loose / "Languages/French/Movies/second.bik") == 6);
        after = a::Library::Load(loose / a::kFolder, a::kIndexName, &error);
        CHECK(after && after->find("Languages/French/language.ini"));
        auto id = after->find("Languages/French/Text.lng");
        CHECK(id && after->info(*id).size == 5);
        // Mod movies take precedence over both copies and need one conversion.
        sources = {a::BytesSource(movie, "Languages/French/Movies/ATTRACT1.PSS", "")};
        CHECK(a::Write(install / a::kFolder, a::kOverrideIndexName, "override-", sources, {}, nullptr, &error));
        CHECK(overrides(install, loose, &error, &movies));
        CHECK(movies.size() == 2 && fs::file_size(loose / "Languages/French/Movies/ATTRACT1.PSS") == movie.size());
    }
}
