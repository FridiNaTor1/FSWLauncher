#include "writer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <ostream>
#include <set>

#include "import/cinematic.h"
#include "import/collision.h"
#include "import/content_number.h"
#include "import/level.h"
#include "import/mesh.h"
#include "import/triangle_tree.h"
#include "interface/crc.h"
#include "platform/texture_blocks.h"
#include "platform/vita_texture.h"

namespace fswth::prepared {
using namespace import;
using fsw::gpu::Format;
using fsw::import::xbox::U32;
using fsw::prepared::Section;
namespace {
// (a picture with several uses has the first of them)
enum Role { Figure, Base, Detail, Gloss, Normal, Lightmap, Screen, Roles };
constexpr const char* kRoleNames[Roles] = {"figure", "base", "detail", "gloss", "normal", "lightmap", "screen"};

// What the surfaces are to the materials of the level; those of none are the menus', the displays' and the particles'.
std::vector<Role> SurfaceRoles(const WldPak& pak, const std::vector<MaterialDesc>& materials) {
    std::vector<Role> roles(pak.count(SURFACE), Screen);
    const auto set = [&](int surface, Role role) {
        if (surface >= 0) roles[size_t(surface)] = std::min(roles[size_t(surface)], role);
    };
    for (const auto& m : materials) {
        const bool skin = m.attribFlags & 0x2000000;
        // (the waves of water are drawn as they are, not by their mean)
        const int normal = m.isWater() ? -1 : m.normalMap(), last = (m.flags & 3) == 3 && m.textureCount > 1 ? m.textureCount - 1 : -1;
        for (int k = 0; k < m.textureCount; ++k)
            set(m.textures[size_t(k)], k == last ? Lightmap : k == normal ? Normal : skin ? Figure : !k ? Base : k == 1 && m.attribFlags & 0x20 ? Detail : Gloss);
    }
    // The weapons lie in every hand; the makers named their pictures alike
    std::set<uint32_t> weapons;
    for (const std::string_view name : pak.names())
        if (name.starts_with("gb_wpn_")) weapons.insert(CalcLowerCRC(std::string(name).c_str()));
    for (uint32_t i = 0; i < roles.size(); ++i)
        if (roles[i] < Normal && weapons.contains(U32(pak.record(SURFACE, i), 0xc))) roles[i] = Figure;
    return roles;
}

// How a picture lies in the level: the metres one repeat of it covers (0: no mesh has it), and how often it is there
struct Span {
    float metres = 0, repeats = 0;
};
// By TEXTURE
std::vector<Span> Spans(const WldPak& pak, const std::vector<MaterialDesc>& materials) {
    std::vector<double> ground(pak.count(TEXTURE)), picture(ground.size());
    Geometry g;
    for (TObjType type : {ZERO_MESH, ZERO_SKIN_MESH, ZERO_PALETTE_MESH})
        for (uint32_t i = 0; i < pak.count(type); ++i) {
            Mesh mesh;
            if (!ReadMesh(pak, type, i, mesh)) continue;
            for (const auto& p : mesh.primitives) {
                if (p.material < 0 || !ReadGeometry(pak, uint32_t(p.descriptor), type == ZERO_PALETTE_MESH, g) || g.stageUv.empty() || !g.face.empty()) continue;
                const MaterialDesc& m = materials[size_t(p.material)];
                for (size_t k = 0; k < std::min(size_t(m.textureCount), g.stageUv.size()); ++k) {
                    const int texture = m.textures[k] < 0 ? -1 : pak.surfaceTexture(uint32_t(m.textures[k]));
                    if (texture < 0) continue;
                    const auto& uv = g.uv[g.stageUv[k]];
                    for (size_t t = 0; t + 2 < g.triangles.size(); t += 3) {
                        const uint32_t a = g.triangles[t], b = g.triangles[t + 1], c = g.triangles[t + 2];
                        Float3 p1, p2;
                        for (size_t x = 0; x < 3; ++x) p1[x] = g.position[b][x] - g.position[a][x], p2[x] = g.position[c][x] - g.position[a][x];
                        const double n[3] = {double(p1[1]) * p2[2] - double(p1[2]) * p2[1], double(p1[2]) * p2[0] - double(p1[0]) * p2[2], double(p1[0]) * p2[1] - double(p1[1]) * p2[0]};
                        ground[size_t(texture)] += std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                        picture[size_t(texture)] += std::fabs((double(uv[b][0]) - uv[a][0]) * (double(uv[c][1]) - uv[a][1]) - (double(uv[b][1]) - uv[a][1]) * (double(uv[c][0]) - uv[a][0]));
                    }
                }
            }
        }
    std::vector<Span> spans(ground.size());
    for (size_t i = 0; i < spans.size(); ++i) if (picture[i] > 0) spans[i] = {float(std::sqrt(ground[i] / picture[i])), float(picture[i] / 2)};
    return spans;
}

// The largest side a picture keeps on the Vita. The PS2 has 64 to 256 on most surfaces, for a screen of 640 x 448: 256 is
// enough where that is at least 40 texels a metre. The figures and their weapons, which the player always sees, and what
// covers much with one picture (backdrops, mountains, terrain) keep 512, as they have on the PS2 (notes/th/VITA_SET.md).
// The PC's pictures are the Xbox's with twice the texels a side, or four times. So that a set from it takes no more memory,
// its figures and weapons lose one size, and its walls keep 512 from farther on; not what hangs there once (paintings).
constexpr unsigned kLightmap = 1024;
constexpr float kTexelsPerMetre = 40, kPcTexelsPerMetre = 25;
unsigned Limit(Role role, Span span, unsigned side, bool pc) {
    if (role == Lightmap) return kLightmap;
    if (role == Figure && pc) return std::clamp(side / 2, 256u, 512u);
    return role == Screen || role == Figure || span.metres * (pc && span.repeats >= 2 ? kPcTexelsPerMetre : kTexelsPerMetre) > 256 ? 512 : 256;
}

// The light of a level's ground and walls: one large picture without smaller levels, of which only the colour is used.
void ReduceLightmap(GpuTexture& t) {
    std::vector<uint8_t> rows = ExpandBlocks(t.info, t.pixels.data()), out;
    unsigned width = unsigned(t.info.width), height = unsigned(t.info.height);
    const auto half = [&] { rows = fsw::textures::halve(rows, width, height), width /= 2, height /= 2; };
    while (std::max(width, height) > kLightmap) half();
    t.info.width = int(width), t.info.height = int(height), t.info.format = Format::BC1;
    // (few levels: farther down the parts of the picture run into each other)
    for (t.info.levels = 0; t.info.levels < 3 && std::min(width, height) >= 4; ++t.info.levels) {
        const auto blocks = fsw::textures::encodeDxt1(rows, width, height);
        out.insert(out.end(), blocks.begin(), blocks.end());
        half();
    }
    t.pixels = std::move(out);
}

unsigned LowestAlpha(const fsw::gpu::TextureInfo& info, const std::vector<uint8_t>& pixels) {
    const std::vector<uint8_t> plain = info.format == Format::BGRA8 ? pixels : ExpandBlocks(info, pixels.data());
    unsigned low = 255;
    for (size_t i = 3; i < plain.size(); i += 4) low = std::min<unsigned>(low, plain[i]);
    return low;
}

bool VitaTexture(GpuTexture& t, Role role, unsigned limit, Texture& out, std::vector<uint8_t>& bytes, std::string* error) {
    const auto fail = [&](const char* what) {
        if (error) *error = what;
        return false;
    };
    if (role == Lightmap && t.info.format != Format::BGRA8 && std::min(t.info.width, t.info.height) >= 16) ReduceLightmap(t);
    size_t skip = 0;
    unsigned dropped = 0;
    while (t.info.levels > 1 && unsigned(std::max(t.info.width, t.info.height)) > limit) {
        skip += LevelSize(t.info, 0);
        t.info.width = std::max(1, t.info.width / 2), t.info.height = std::max(1, t.info.height / 2);
        --t.info.levels, ++dropped;
    }
    t.pixels.erase(t.pixels.begin(), t.pixels.begin() + ptrdiff_t(skip));
    fsw::vita::Texture& v = out.vita;
    if (t.info.format == Format::BGRA8) {
        fsw::render::TextureImage image;
        image.width = t.info.width, image.height = t.info.height;
        const uint8_t* in = t.pixels.data();
        for (int l = 0; l < t.info.levels; ++l) {
            auto& level = image.levels.emplace_back(LevelSize(t.info, l) / 4);
            for (uint32_t& c : level) c = uint32_t(in[2] | in[1] << 8 | in[0] << 16) | uint32_t(in[3]) << 24, in += 4;
        }
        if (!packImage(image, v, bytes)) return fail("a picture of an impossible size");
    } else {
        if (t.info.format == Format::BC2) return fail("a picture in DXT3");
        const unsigned low = LowestAlpha(t.info, t.pixels);
        if (t.info.format == Format::BC3 && low == 255) {
            std::vector<uint8_t> opaque(t.pixels.size() / 2);
            if (!fsw::textures::encodeOpaqueDxt1(t.pixels, opaque)) return fail("a picture without blocks");
            t.pixels = std::move(opaque), t.info.format = Format::BC1;
        }
        v.width = unsigned(t.info.width), v.height = unsigned(t.info.height), v.levels = unsigned(t.info.levels);
        v.format = t.info.format == Format::BC1 ? fsw::vita::Texture::Ubc1 : fsw::vita::Texture::Ubc3;
        v.bits = t.info.format == Format::BC1 ? 4 : 8;
        v.minAlpha = low + 1;
        if (!orderBlocks(v, t.pixels, bytes, true)) return fail("blocks of an impossible size");
    }
    v.dropped = dropped;
    out.store = Texture::Vita;
    return true;
}

// The mean of a normal map: what its smallest level would light by
void FlatNormal(const GpuTexture& t, Texture& out) {
    fsw::gpu::TextureInfo first = t.info;
    first.levels = 1;
    const std::vector<uint8_t> plain = first.format == Format::BGRA8 ? t.pixels : ExpandBlocks(first, t.pixels.data());
    const size_t blue = first.format == Format::BGRA8 ? 0 : 2, texels = size_t(first.width) * size_t(first.height);
    uint64_t length = 0, alpha = 0;
    for (size_t i = 0; i < texels; ++i) length += plain[i * 4 + blue], alpha += plain[i * 4 + 3];
    out.mean[0] = std::max(float(length) / float(texels) / 127.5f - 1.0f, 1.0f / 255);
    out.mean[1] = float(alpha) / float(texels) / 255.0f;
}

constexpr Matrix kIdentity{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
Matrix Combine(const Matrix& a, const Matrix& b) {
    Matrix to{};
    for (int i = 0; i < 4; ++i)
        for (int k = 0; k < 4; ++k)
            for (int j = 0; j < 4; ++j) to.m[i][k] += a.m[i][j] * b.m[j][k];
    return to;
}

template <class T>
fsw::prepared::Bytes View(const std::vector<T>& v) { return {reinterpret_cast<const uint8_t*>(v.data()), v.size() * sizeof(T)}; }
}  // namespace

bool writeLevel(std::ostream& stream, WldPak& pak, fsw::prepared::Source source, const Options& how, Report* report, std::string* error) {
    Report local;
    Report& r = report ? *report : local;
    r = {};
    const auto fail = [&](const std::string& what) {
        if (error) *error = what;
        return false;
    };
    const bool vita = how.target == Target::Vita;
    ContentNumber content;
    if (!pak.shell() && !AddLevelContent(pak, how.level, content, error)) return false;
    for (const Bytes file : how.scenes) {
        CinematicFile scenes;
        if (!pak.shell() && !file.empty() && (!scenes.read(file, error) || !AddCinematicContent(scenes, content, error))) return false;
    }
    std::vector<uint8_t> trees;
    if (!pak.shell()) {
        LevelCollision collision;
        LevelTrees built;
        if (!collision.read(pak, error)) return false;
        for (size_t i = 0; i < built.size(); ++i) {
            const auto& mesh = collision.world[i];
            if (!mesh.triangles.empty()) built[i].build(&mesh.vertices[0].x, &mesh.triangles[0].a, mesh.triangles.size());
        }
        trees = PackTrees(built);
    }
    std::vector<MaterialDesc> materials;
    if (!ReadMaterials(pak, materials, error)) return false;
    std::vector<Role> roles = SurfaceRoles(pak, materials);

    std::map<int, Role> uses;  // of a TEXTURE
    for (uint32_t i = 0; i < roles.size(); ++i)
        if (const int t = pak.surfaceTexture(i); t >= 0) {
            const auto [at, added] = uses.emplace(t, roles[i]);
            if (!added) at->second = std::min(at->second, roles[i]);
        }

    std::set<int> flat;  // TEXTUREs of which the mean as a normal map stays; a few are the picture of other materials too
    GpuMeshOptions options;
    if (vita) {
        // Normal maps by their mean: neither tangents nor UVs of theirs
        std::vector<int> stage(materials.size(), -1);
        for (uint32_t i = 0; i < materials.size(); ++i) {
            if (materials[i].isWater() || (stage[i] = materials[i].normalMap()) < 0) continue;
            ++r.normalMaps;
            if (const int s = materials[i].textures[size_t(stage[i])]; s >= 0) flat.insert(pak.surfaceTexture(uint32_t(s)));
        }
        options.pack = true, options.vectors = false;
        options.flat.assign(pak.count(ZERO_RENDER_DESCRIPTOR), -2);
        options.keep.resize(pak.count(ZERO_RENDER_DESCRIPTOR));
        std::vector<std::vector<int>> primitives;
        std::vector<std::vector<int>> painted;  // the material of each
        size_t rigid = 0;
        for (TObjType type : {ZERO_MESH, ZERO_SKIN_MESH, ZERO_PALETTE_MESH})
            for (uint32_t i = 0; i < pak.count(type); ++i) {
                Mesh mesh;
                if (!ReadMesh(pak, type, i, mesh, error)) return false;
                auto& list = primitives.emplace_back();
                auto& ownPaint = painted.emplace_back();
                rigid += type == ZERO_MESH;
                for (const auto& p : mesh.primitives) {
                    list.push_back(p.descriptor), ownPaint.push_back(p.material);
                    const auto now = int8_t(p.material < 0 ? -1 : stage[size_t(p.material)]);
                    int8_t& was = options.flat[size_t(p.descriptor)];
                    if (was != -2 && was != now) return fail("a mesh with and without a normal map");
                    was = now;
                }
            }
        // Panes that break and quads that grow fur are read by the CPU: as exact as they were
        ObjectTree tree;
        if (!tree.read(pak, error)) return false;
        const auto keep = [&](int object) {
            const int mesh = tree.objects[size_t(object)].mesh;
            if (mesh >= 0) for (int d : primitives[size_t(mesh)]) options.keep[size_t(d)] = true;
        };
        for (size_t i = 0; i < tree.objects.size(); ++i) {
            if (tree.objects[i].type == CVOXEL_OBJECT) keep(int(i));
            if (tree.objects[i].type != CWINDOWS) continue;
            for (int child = tree.objects[i].child; child >= 0; child = tree.objects[size_t(child)].sibling) keep(child);
        }
        // What the level has standing around, a mesh of its own each, is written where it stands. That is what belongs to the
        // named mesh with the tiles; the game puts the others where it wants. The sky goes with the camera.
        std::vector<int> users(primitives.size()), draws(options.keep.size());
        for (const auto& list : primitives) for (int d : list) ++draws[size_t(d)];
        for (const auto& o : tree.objects) if (o.mesh >= 0) ++users[size_t(o.mesh)];
        std::vector<std::pair<int, Matrix>> standing;  // with its place
        for (const auto& named : tree.meshes) {
            std::vector<std::pair<int, Matrix>> found;
            bool tiles = false;
            const auto row = [&](int o, const Matrix& parent) {
                for (; o >= 0; o = tree.objects[size_t(o)].sibling) found.push_back({o, Combine(tree.objects[size_t(o)].local, parent)});
            };
            row(named.object, kIdentity);
            for (size_t i = 0; i < found.size(); ++i) {
                const Object& o = tree.objects[size_t(found[i].first)];
                tiles = tiles || o.flags & Object::kLevelTile;
                row(o.child, Matrix(found[i].second));
            }
            if (tiles) standing.insert(standing.end(), found.begin(), found.end());
        }
        // Materials that differ in their names alone draw together
        std::vector<int32_t> paint(materials.size());
        for (size_t i = 0; i < materials.size(); ++i) {
            MaterialDesc plain = materials[i];
            plain.nameCrc = 0;
            for (size_t k = 0; k <= i; ++k) {
                MaterialDesc other = materials[k];
                other.nameCrc = 0;
                if (other == plain) { paint[i] = int32_t(k); break; }
            }
        }
        options.still.resize(options.keep.size());
        for (const auto& [index, place] : standing) {
            const Object& o = tree.objects[size_t(index)];
            if (o.mesh < 0 || size_t(o.mesh) >= rigid || users[size_t(o.mesh)] != 1 || o.flags & Object::kSkyDome) continue;
            GpuStill still;
            still.object = uint32_t(index);
            for (size_t row = 0; row < 3; ++row)
                for (size_t k = 0; k < 4; ++k) still.rest[row][k] = place.m[k][row];
            const auto& list = primitives[size_t(o.mesh)];
            for (size_t p = 0; p < list.size(); ++p) {
                if (options.keep[size_t(list[p])] || draws[size_t(list[p])] != 1) continue;
                const int material = painted[size_t(o.mesh)][p];
                still.material = material < 0 ? -1 : paint[size_t(material)];
                options.still[size_t(list[p])] = still;
            }
        }
    }

    Level level;
    if (!BuildMeshes(pak, level.meshes, options, error)) return false;
    for (const auto& s : level.meshes.streams) r.unpacked += !(s.format & (kFvfPackedPosition | kFvfPosition4 | kFvfNoPosition));

    level.textures.resize(pak.count(SURFACE));
    r.textures.resize(Roles);
    for (int i = 0; i < Roles; ++i) r.textures[size_t(i)].role = kRoleNames[i];
    const std::vector<Span> spans = vita ? Spans(pak, materials) : std::vector<Span>();
    std::map<int, uint32_t> first;  // TEXTURE: the surface that brought it
    GpuTexture texture;
    for (uint32_t i = 0; i < level.textures.size(); ++i) {
        const int index = pak.surfaceTexture(i);
        if (const auto known = first.find(index); index >= 0 && known != first.end()) {
            level.textures[i] = level.textures[known->second];
            continue;
        }
        if (!ReadTexture(pak, i, texture)) continue;
        first[index] = i;
        Texture& t = level.textures[i];
        if (flat.contains(index)) FlatNormal(texture, t);
        t.width = uint32_t(texture.width), t.height = uint32_t(texture.height), t.format = uint32_t(texture.format);
        std::vector<uint8_t> bytes;
        std::string what;
        if (vita && uses[index] == Normal) continue;
        if (vita) {
            const unsigned limit = Limit(uses[index], spans[size_t(index)], unsigned(std::max(texture.info.width, texture.info.height)), pak.pc());
            if (!VitaTexture(texture, uses[index], limit, t, bytes, &what)) return fail("surface " + std::to_string(i) + ": " + what);
        } else {
            t.store = Texture::Pixels;
            t.gpuWidth = uint32_t(texture.info.width), t.gpuHeight = uint32_t(texture.info.height);
            t.levels = uint32_t(texture.info.levels), t.gpuFormat = uint32_t(texture.info.format);
            bytes = std::move(texture.pixels);
        }
        t.at = uint32_t(level.texels.size()), t.size = uint32_t(bytes.size());
        level.texels.insert(level.texels.end(), bytes.begin(), bytes.end());
        level.texels.resize((level.texels.size() + Texture::kAlign - 1) & ~size_t(Texture::kAlign - 1));
        TextureUse& use = r.textures[size_t(uses[index])];
        ++use.count, use.bytes += bytes.size(), use.texels += uint64_t(vita ? t.vita.width : t.gpuWidth) * (vita ? t.vita.height : t.gpuHeight);
    }

    std::vector<uint8_t> head;
    const uint32_t versions[3] = {kRevision, kCanonicalVersion, uint32_t(how.target)};
    std::vector<uint8_t> pakHead;
    if (!pak.compact(error, trees)) return false;
    if (!pak.save(pakHead)) return fail("the pak's tables");
    head.resize(sizeof versions);
    std::memcpy(head.data(), versions, sizeof versions);
    head.insert(head.end(), pakHead.begin(), pakHead.end());

    fsw::prepared::Writer writer(stream, source);
    const auto add = [&](Section section, uint32_t key, fsw::prepared::Bytes bytes) { return bytes.empty() || writer.append(section, key, bytes); };
    bool good = add(Section::Head, kTables, head) && add(Section::Head, kContent, packContent(content)) && add(Section::Block, 0, pak.sys()) && add(Section::File, 0, pak.tail()) &&
                add(Section::Texture, 0, View(level.textures));
    constexpr size_t kPart = 32u << 20;
    for (size_t at = 0, part = 1; good && at < level.texels.size(); at += kPart, ++part)
        good = add(Section::Texture, uint32_t(part), fsw::prepared::Bytes(level.texels).subspan(at, std::min(kPart, level.texels.size() - at)));
    good = good && add(Section::Geometry, kStreams, View(level.meshes.streams)) && add(Section::Geometry, kDraws, View(level.meshes.draws)) &&
           add(Section::Geometry, kVertices, level.meshes.vertices) && add(Section::Geometry, kIndices, View(level.meshes.indices)) &&
           add(Section::Geometry, kPlaces, View(level.meshes.places)) && writer.finish();
    if (!good) return fail("the file cannot be written");
    r.sizes = level.sizes();
    r.sizes.block = uint32_t(pak.sys().size()), r.sizes.load = uint32_t(pak.tail().size());
    return true;
}
}  // namespace fswth::prepared
