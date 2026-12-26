// The levels the launcher makes ready (fswth/prepared): written, read again, damaged, and within the Vita's memory.
#include <cmath>
#include <cstring>
#include <iostream>
#include <map>
#include <set>
#include <sstream>

#include "import/content_number.h"
#include "import/collision.h"
#include "import/level.h"
#include "import/triangle_tree.h"
#include "import/xbox/vertex.h"
#include "import/gpu_texture.h"
#include "platform/texture_blocks.h"
#include "prepared/level.h"
#include "prepared/sounds.h"
#include "prepared/writer.h"
#include "test_pak.h"

using namespace fswth::test;
namespace prepared = fswth::prepared;
using prepared::Target;

namespace {
bool Load(const Buffer& file, Bytes shared, WldPak& pak) {
    std::string error;
    MainTex textures;
    const bool good = pak.load(file, &error) && (!pak.needsMainTex() || (textures.load(shared, &error) && pak.loadTextures(textures, &error)));
    if (!good) std::cerr << error << "\n";
    return good;
}

// One level of a picture as rows of R, G, B, A
std::vector<uint8_t> Rows(const GpuTexture& t, int level) {
    fsw::gpu::TextureInfo one = t.info;
    size_t at = 0;
    for (int l = 0; l < level; ++l) at += LevelSize(t.info, l);
    one.width = std::max(1, one.width >> level), one.height = std::max(1, one.height >> level), one.levels = 1;
    if (TexelBytes(t.format) || one.format == fsw::gpu::Format::RGBA8 || one.format == fsw::gpu::Format::BGRA8) {
        std::vector<uint8_t> out(t.pixels.begin() + ptrdiff_t(at), t.pixels.begin() + ptrdiff_t(at) + ptrdiff_t(one.width) * one.height * 4);
        if (one.format == fsw::gpu::Format::BGRA8) for (size_t i = 0; i < out.size(); i += 4) std::swap(out[i], out[i + 2]);
        return out;
    }
    return ExpandBlocks(one, t.pixels.data() + at);
}

uint32_t SurfaceName(const WldPak& pak, int surface) { return U32(pak.record(SURFACE, uint32_t(surface)), 0xc); }

// Every picture of a Vita set is the copy's, but for its size; `least`: the PS2's level, which has no larger one.
void SamePictures(const std::string& name, const WldPak& pak, const prepared::Level& ready, const WldPak* least) {
    std::map<uint32_t, std::pair<int, int>> sizes;
    GpuTexture a, b;
    for (uint32_t i = 0; least && i < least->count(SURFACE); ++i) {
        if (!ReadTexture(*least, i, a)) continue;
        auto& size = sizes[SurfaceName(*least, int(i))];
        if (a.info.width * a.info.height > size.first * size.second) size = {a.info.width, a.info.height};
    }
    std::vector<MaterialDesc> materials;
    std::string error;
    CHECK(ReadMaterials(pak, materials, &error));
    std::set<int> lightmaps;
    for (const auto& m : materials)
        if ((m.flags & 3) == 3 && m.textureCount > 1) lightmaps.insert(m.textures[size_t(m.textureCount) - 1]);
    for (uint32_t i = 0; i < pak.count(SURFACE); ++i) {
        if (!ReadTexture(pak, i, a) || !ready.texture(i, b)) continue;
        const auto bad = [&](const std::string& what) {
            std::cerr << name << ": surface " << i << " (" << std::hex << SurfaceName(pak, int(i)) << std::dec << ", " << a.info.width << " x " << a.info.height
                      << ", the set's " << b.info.width << " x " << b.info.height << "): " << what << "\n", ++failures;
        };
        if (const auto size = sizes.find(SurfaceName(pak, int(i))); size != sizes.end() && !lightmaps.contains(int(i)) &&
            (b.info.width < std::min(a.info.width, size->second.first) || b.info.height < std::min(a.info.height, size->second.second)))
            bad("less than the PS2's " + std::to_string(size->second.first) + " x " + std::to_string(size->second.second));
        int level = 0;
        while (level + 1 < a.info.levels && a.info.width >> level > b.info.width) ++level;
        std::vector<uint8_t> x = Rows(a, level), y = Rows(b, 0);
        int w = a.info.width >> level, h = std::max(1, a.info.height >> level);
        for (; w > b.info.width; w /= 2, h /= 2) x = fsw::textures::halve(x, unsigned(w), unsigned(h));
        if (x.size() != y.size()) { bad("another shape"); continue; }
        // (of a lightmap only the colour is used, and it is packed again)
        const bool lightmap = lightmaps.contains(int(i));
        double sum[4]{};
        for (size_t k = 0; k < x.size(); ++k) sum[k % 4] += (double(x[k]) - y[k]) * (double(x[k]) - y[k]);
        for (int k = 0; k < (lightmap ? 3 : 4); ++k)
            if (const double off = std::sqrt(sum[k] / double(x.size() / 4)); off > (lightmap ? 6 : 0.01)) { bad("another picture, by " + std::to_string(off)); break; }
    }
}

// Texels that are directions: as long as 1, and most of them outward
bool IsNormalMap(const GpuTexture& t) {
    const std::vector<uint8_t> rows = Rows(t, 0);
    size_t unit = 0;
    double up = 0;
    for (size_t i = 0; i + 3 < rows.size(); i += 4) {
        double length = 0;
        for (size_t k = 0; k < 3; ++k) length += (rows[i + k] / 127.5 - 1) * (rows[i + k] / 127.5 - 1);
        unit += std::fabs(length - 1) < 0.25, up += rows[i + 2] / 127.5 - 1;
    }
    const double n = double(rows.size() / 4);
    return n >= 64 && double(unit) > 0.95 * n && up > 0.7 * n;
}

// No material shows the makers' stand-in for a missing picture, and none a normal map as its colour.
void OwnPictures(const std::string& name, const WldPak& pak) {
    std::vector<MaterialDesc> materials;
    std::string error;
    CHECK(ReadMaterials(pak, materials, &error));
    std::map<int, bool> normals;
    GpuTexture t;
    for (size_t i = 0; i < materials.size(); ++i) {
        const auto& m = materials[i];
        for (int k = 0; k < m.textureCount; ++k) {
            const int surface = m.textures[size_t(k)];
            if (surface < 0) continue;
            if (SurfaceName(pak, surface) == CalcLowerCRC(WldPak::kStandIn)) std::cerr << name << ": material " << i << " shows the stand-in picture in stage " << k << "\n", ++failures;
            if (m.isWater() || (k && !(k == 1 && m.attribFlags & 0x20))) continue;
            const auto [known, fresh] = normals.try_emplace(surface);
            if (fresh) known->second = ReadTexture(pak, uint32_t(surface), t) && IsNormalMap(t);
            if (known->second) std::cerr << name << ": material " << i << " shows a normal map in stage " << k << "\n", ++failures;
        }
    }
}

// A corner of a triangle as the shader gets it
struct Corner {
    float position[3], normal[3], uv[8][2];
    uint8_t colour[2][4];
    bool has[4], uvs[8];
};
Corner Read(const prepared::Level& level, const GpuDraw& draw, uint32_t index) {
    using fsw::gpu::Attribute;
    Corner c{};
    const uint32_t v = draw.indices ? level.meshes.indices[draw.first + index] : index;
    for (int slot = 0; slot < 2; ++slot) {
        if (draw.stream[slot] < 0) continue;
        const GpuStream& s = level.meshes.streams[size_t(draw.stream[slot])];
        const uint8_t* at = &level.meshes.vertices[s.at + size_t(v) * s.stride];
        float sets[8][2]{};
        ForEachAttribute(s.format, s.uvMap, [&](int input, Attribute kind, int bytes) {
            int16_t shorts[4];
            float floats[4]{};
            const auto direction = [&](float* to) {
                if (kind == Attribute::Float3) std::memcpy(to, at, 12);
                else for (int k = 0; k < 3; ++k) to[k] = float(at[k]) / 127.5f - 1.0f;
            };
            if (input == 0) {
                c.has[0] = true;
                if (kind == Attribute::Snorm16x4) {
                    std::memcpy(shorts, at, 8);
                    for (int k = 0; k < 3; ++k) c.position[k] = fsw::import::xbox::PackedPosition(shorts[k], fsw::import::xbox::PositionScale(draw.codec >> 16 & 15));
                } else std::memcpy(c.position, at, 12);
            }
            if (input == 1) c.has[1] = true, direction(c.normal);
            if (input == 2 || input == 3) c.has[input] = true, std::memcpy(c.colour[input - 2], at, 4);
            if (input >= 16 && input < 24) {
                if (kind == Attribute::Snorm16x2) {
                    std::memcpy(shorts, at, 4);
                    sets[input - 16][0] = shorts[0], sets[input - 16][1] = shorts[1];
                } else std::memcpy(floats, at, 8), sets[input - 16][0] = floats[0], sets[input - 16][1] = floats[1];
            }
            at += bytes;
        });
        // the stages: those of the shared stream first, then the lightmap's
        const uint32_t stages = s.format >> kFvfUvShift & 15;
        const bool behind = slot == 0 && draw.stream[1] >= 0;
        const uint32_t before = behind ? level.meshes.streams[size_t(draw.stream[1])].format >> kFvfUvShift & 15 : 0;
        for (uint32_t i = 0; i < stages && i + before < 8; ++i) {
            const uint32_t stage = i + before, set = s.uvMap >> 4 * i & 15;
            c.uvs[stage] = true;
            for (int k = 0; k < 2; ++k) {
                float f = sets[set & 7][k];
                if (s.format & kFvfPackedUv) {
                    const auto codec = fsw::import::xbox::PackedUvCodec(draw.codec >> 2 * stage & 3);
                    f = f * codec.scale + codec.bias;
                }
                c.uv[stage][k] = f;
            }
        }
    }
    return c;
}

// Every mesh of a Vita set is the copy's, within the steps of what is packed.
void SameMeshes(const std::string& name, const WldPak& pak, const prepared::Level& a, const prepared::Level& b) {
    // (a flat normal map needs no place in its picture)
    std::vector<int> flat(a.meshes.draws.size(), -1);
    std::vector<MaterialDesc> materials;
    std::string error;
    CHECK(ReadMaterials(pak, materials, &error));
    for (TObjType type : {ZERO_MESH, ZERO_SKIN_MESH, ZERO_PALETTE_MESH})
        for (uint32_t i = 0; i < pak.count(type); ++i) {
            fswth::import::Mesh mesh;
            if (!ReadMesh(pak, type, i, mesh, &error)) return ++failures, void();
            for (const auto& p : mesh.primitives)
                if (p.material >= 0 && !materials[size_t(p.material)].isWater()) flat[size_t(p.descriptor)] = materials[size_t(p.material)].normalMap();
        }
    std::map<std::string, unsigned> wrong;
    std::map<std::string, uint32_t> firstOf;
    for (uint32_t d = 0; d < a.meshes.draws.size(); ++d) {
        const GpuDraw &x = a.meshes.draws[d], &y = b.meshes.draws[d];
        const uint32_t n = x.indices ? x.indices : x.vertices, m = y.indices ? y.indices : y.vertices;
        const auto bad = [&](const std::string& what) { if (!wrong[what]++) firstOf[what] = d; };
        if (n != m) { bad("count"); continue; }
        if (x.stream[0] < 0) continue;
        bool skip = false;
        for (int s : x.stream) skip = skip || (s >= 0 && a.meshes.streams[size_t(s)].format & kFvfShadow);
        if (skip) continue;
        std::set<std::string> found;
        for (uint32_t i = 0; i < n; ++i) {
            const Corner p = Read(a, x, i), q = Read(b, y, i);
            for (int k = 0; k < 4; ++k) if (p.has[k] != q.has[k]) found.insert("attribute " + std::to_string(k));
            if (y.place < 0) for (int k = 0; k < 3; ++k) {
                if (std::fabs(p.position[k] - q.position[k]) > 0.02f) found.insert("position");
                if (std::fabs(p.normal[k] - q.normal[k]) > 0.02f) found.insert("normal");
            }
            if (std::memcmp(p.colour, q.colour, 8)) found.insert("colour");
            for (int s = 0; s < 8; ++s) {
                if (s == flat[d]) continue;
                if (p.uvs[s] != q.uvs[s]) found.insert("stage " + std::to_string(s));
                for (int k = 0; k < 2; ++k) {
                    const float f = p.uv[s][k] - q.uv[s][k];
                    if (std::fabs(f - std::round(f)) > 0.002f) found.insert("uv " + std::to_string(s));
                }
            }
        }
        for (const auto& f : found) bad(f);
    }
    for (const auto& [what, count] : wrong) std::cerr << name << ": " << count << " meshes with another " << what << ", the first " << firstOf[what] << "\n", ++failures;
}
// The sides of a shadow volume hang on its own triangles: with another face there the shadow leaks out in lines.
void ShadowFaces(const std::string& name, const WldPak& pak) {
    using Point = std::array<float, 3>;
    using Face = std::array<Point, 3>;  // from its smallest corner, the way round kept
    const auto face = [](Face f) { return std::rotate(f.begin(), std::ranges::min_element(f), f.end()), f; };
    Geometry g;
    unsigned corners = 0, wrong = 0;
    for (uint32_t d = 0; d < pak.count(ZERO_RENDER_DESCRIPTOR); ++d) {
        if (!ReadGeometry(pak, d, false, g) || g.face.empty()) continue;
        std::set<Face> own;
        for (size_t t = 0; t + 2 < g.triangles.size(); t += 3) {
            const Face f{g.position[g.triangles[t]], g.position[g.triangles[t + 1]], g.position[g.triangles[t + 2]]};
            if (f[0] != f[1] && f[1] != f[2] && f[2] != f[0]) own.insert(face(f));
        }
        for (size_t v = 0; v < g.size(); ++v) ++corners, wrong += !own.contains(face({g.position[v], g.face[v][0].position, g.face[v][1].position}));
    }
    if (wrong) std::cerr << name << ": " << wrong << " of " << corners << " corners of shadow volumes with a face that is not there\n", ++failures;
}
}  // namespace

void PreparedRules() {
    const TestPak t;
    const Buffer file = t.file(true);
    const auto source = prepared::identify(file, file.size(), 7);
    // Another pak, another main.tex: another level
    Buffer other = file;
    other[100] ^= 1;
    CHECK(prepared::identify(other, file.size(), 7) != source && prepared::identify(file, file.size(), 8) != source);
    CHECK(prepared::fileName("chapters/OT_OldTown.pak") == prepared::fileName("D:\\chapters\\ot_oldtown.PAK"));
    for (Target target : {Target::Desktop, Target::Vita}) {
        WldPak pak;
        CHECK(Load(file, SharedTextures(t.texels), pak));
        std::string error;
        std::ostringstream out;
        CHECK(prepared::writeLevel(out, pak, source, {target, "test"}, nullptr, &error));
        const std::string bytes = out.str();
        const auto read = [&](std::string_view data, const fsw::prepared::Source* from, prepared::Level& level) {
            std::istringstream in{std::string(data)};
            return prepared::readLevel(in, from, level);
        };
        prepared::Level level;
        const auto wrong = prepared::identify(other, file.size(), 7);
        CHECK(!read(bytes, &wrong, level));
        CHECK(read(bytes, nullptr, level) && read(bytes, &source, level) && level.target == target);
        CHECK(level.pak && level.pak->names().size() == 1 && level.pak->names()[0] == "a_name" && level.textures.size() == 1);
        // The texels are those of the pak, in whatever order the GPU has them
        GpuTexture ready, made;
        WldPak again;
        CHECK(Load(file, SharedTextures(t.texels), again) && ReadTexture(again, 0, made) && level.texture(0, ready));
        CHECK(!level.texture(1, ready) && level.texture(0, ready) && ready.width == made.width && ready.height == made.height);
        CHECK(ready.pixels.size() == made.pixels.size());
        const bool turned = ready.info.format != made.info.format;  // red and blue
        for (size_t i = 0; i < std::min(ready.pixels.size(), made.pixels.size()); ++i)
            CHECK(std::abs(ready.pixels[turned && i % 4 != 3 ? i / 4 * 4 + 2 - i % 4 : i] - made.pixels[i]) <= 1);
        prepared::Sizes sizes;
        std::istringstream in(bytes);
        CHECK(prepared::readSizes(in, sizes) && sizes.all() == level.sizes().all() && sizes.load == level.sizes().load);
        Damage({bytes.begin(), bytes.end()}, [&](Bytes bad) {
            prepared::Level l;
            return read({reinterpret_cast<const char*>(bad.data()), bad.size()}, &source, l);
        }, 5000);
    }
}

// The PS2's sounds: what was written is read again, of this list and archive only
void PreparedSounds() {
    fswth::import::Ps2Sounds sounds, again;
    sounds.speech = {1, 2, 3}, sounds.sounds = {4, 5}, sounds.memory.assign(64, 7);
    sounds.memoryWaves = {{24000, 16, 48, 0}};
    sounds.streamWaves = {{48000, 0x800, 0x100, 0x80}, {12000, 0x900, 16, 0}};
    const Buffer list(40, 9), other(40, 8);
    const auto source = prepared::identifySounds(list, 0x910), wrong = prepared::identifySounds(list, 0x920);
    CHECK(source != wrong && source != prepared::identifySounds(other, 0x910));
    std::ostringstream out;
    CHECK(prepared::writeSounds(out, source, sounds));
    const std::string bytes = out.str();
    const auto read = [&](std::string_view data, const fsw::prepared::Source* from, uint64_t archive) {
        std::istringstream in{std::string(data)};
        return prepared::readSounds(in, from, archive, again);
    };
    CHECK(!read(bytes, &wrong, 0x910) && !read(bytes, &source, 0x90f) && again.speech.empty());
    CHECK(read(bytes, nullptr, 0x910) && read(bytes, &source, 0x910));
    CHECK(again.speech == sounds.speech && again.sounds == sounds.sounds && again.memory == sounds.memory);
    CHECK(again.memoryWaves.size() == 1 && again.streamWaves.size() == 2 && again.streamWaves[1].offset == 0x900 && again.streamWaves[0].interleave == 0x80);
    Damage({bytes.begin(), bytes.end()}, [&](Bytes bad) { return read({reinterpret_cast<const char*>(bad.data()), bad.size()}, &source, 0x910); }, 5000);
}

// The collision's trees: read as they were built, damaged ones not at all or whole
void PreparedTrees() {
    fswth::import::LevelTrees trees, again;
    std::vector<float> points;
    std::vector<uint16_t> triangles;
    for (uint16_t i = 0; i < 300; ++i) {
        const float x = float(i * 37 % 100), z = float(i * 53 % 90);
        for (float v : {x, 0.f, z, x + 1, 0.f, z, x, 1.f, z + 1}) points.push_back(v);
        for (int c : {0, 1, 2}) triangles.push_back(uint16_t(i * 3 + c));
        triangles.push_back(0x1000);
    }
    trees[0].build(points.data(), triangles.data(), 300);
    trees[2].build(points.data(), triangles.data(), 3);
    CHECK(trees[0].fits(300) && !trees[0].fits(299) && trees[1].fits(0) && !trees[1].fits(1) && trees[2].nodes.size() == 1);
    const Buffer data = PackTrees(trees);
    CHECK(ReadTrees(data, again));
    for (size_t i = 0; i < trees.size(); ++i)
        CHECK(again[i].order == trees[i].order && again[i].nodes.size() == trees[i].nodes.size() &&
            !std::memcmp(again[i].nodes.data(), trees[i].nodes.data(), trees[i].nodes.size() * sizeof trees[i].nodes[0]));
    CHECK(!ReadTrees({}, again) && again[0].nodes.empty());
    Buffer other = data;
    ++other[4];  // another builder
    CHECK(!ReadTrees(other, again));
    other = data;
    std::memset(&other[32 + 24], 0, 4);  // the first node its own child
    CHECK(!ReadTrees(other, again) && again[0].nodes.empty());
    Damage(data, [&](Bytes bad) { return ReadTrees(bad, again); }, 5000);
}

// A level of an install for both targets: the same to the simulation as its pak, and the Vita's not too large and with
// no picture smaller than the PS2's, if that copy's level is given.
void PreparedData(const std::string& name, const Buffer& file, Bytes shared, const WldPak* ps2) {
    const std::string level = name.substr(0, name.find('.'));
    std::string error;
    WldPak original;
    if (!Load(file, shared, original)) return ++failures, void();
    ContentNumber expected;
    CHECK(original.shell() || AddLevelContent(original, level, expected, &error));
    ShadowFaces(name, original);
    if (std::vector<MaterialDesc> materials; ps2 && ReadMaterials(*ps2, materials, &error))  // the PS2's things do not shine
        for (const auto& m : materials) {
            CHECK(m.isWater() || !(m.attribFlags & 0x40000002));
            if (!m.isWater() || m.normalMap() < 0) continue;  // and their water has waves, which face up more than aside
            GpuTexture waves;
            CHECK(ReadTexture(*ps2, uint32_t(m.textures[size_t(m.normalMap())]), waves));
            CHECK(waves.pixels.size() > 8 && std::any_of(waves.pixels.begin(), waves.pixels.end(), [&](uint8_t v) { return v > 200; }));
        }
    const auto source = prepared::identify(file, file.size(), shared.size());
    prepared::Level desktop;
    for (Target target : {Target::Desktop, Target::Vita}) {
        WldPak pak;
        prepared::Report report;
        std::stringstream stream;
        prepared::Level ready;
        if (!Load(file, shared, pak) || !prepared::writeLevel(stream, pak, source, {target, level}, &report, &error) || !prepared::readLevel(stream, nullptr, ready, &error)) {
            std::cerr << name << ": prepared: " << error << "\n", ++failures;
            continue;
        }
        if (!original.shell()) {
            ContentNumber found, kept;
            stream.clear();
            CHECK(prepared::readContent(stream, &source, kept) && kept.total() == expected.total());
            CHECK(AddLevelContent(*ready.pak, level, found, &error) && found.parts.size() == expected.parts.size());
            for (size_t i = 0; i < std::min(found.parts.size(), expected.parts.size()); ++i)
                if (found.parts[i].number != expected.parts[i].number) std::cerr << name << ": prepared: other " << found.parts[i].what << "\n", ++failures;
        }
        // What the game would build over the collision is there
        fswth::import::LevelCollision collision;
        fswth::import::LevelTrees trees;
        const auto* mopp = ready.pak->findFile("level.mopp");
        if (!original.shell()) {
            CHECK(collision.read(*ready.pak, &error) && mopp && ReadTrees(mopp->data, trees));
            for (size_t i = 0; i < trees.size(); ++i) {
                const auto& mesh = collision.world[i];
                fswth::import::TriangleTree built;
                if (!mesh.triangles.empty()) built.build(&mesh.vertices[0].x, &mesh.triangles[0].a, mesh.triangles.size());
                CHECK(trees[i].fits(mesh.triangles.size()) && trees[i].order == built.order && trees[i].nodes.size() == built.nodes.size());
            }
        } else CHECK(!mopp);
        const auto sizes = ready.sizes();
        std::cout << name << (target == Target::Vita ? ": the Vita's: " : ": prepared: ") << sizes.block << " bytes stay, "
                  << sizes.video() << " are the GPU's, " << sizes.load << " for the load\n";
        if (target != Target::Vita) {
            OwnPictures(name, *ready.pak);
            desktop = std::move(ready);
            continue;
        }
        SameMeshes(name, original, desktop, ready);
        if (sizes.video() > prepared::kVitaVideo || sizes.block + sizes.load > prepared::kVitaBlock)
            std::cerr << name << ": too large for the Vita\n", ++failures;
        SamePictures(name, original, ready, ps2);
        OwnPictures(name, *ready.pak);
        // Materials with normal maps light by a mean that is there
        std::vector<MaterialDesc> materials;
        CHECK(ReadMaterials(*ready.pak, materials, &error));
        for (const auto& m : materials)
            if (const int stage = m.isWater() ? -1 : m.normalMap(); stage >= 0 && m.textures[size_t(stage)] >= 0)
                if (const auto& t = ready.textures[size_t(m.textures[size_t(stage)])]; !(t.mean[0] > 0)) CHECK(!"a normal map without its mean");
    }
}
