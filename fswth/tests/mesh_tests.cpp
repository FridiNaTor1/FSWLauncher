// Meshes and render descriptors: a made-up mesh, damaged ones, and the checks every mesh of the real paks must pass.
#include <algorithm>
#include <cmath>
#include <random>
#include <string>

#include "import/gpu_mesh.h"
#include "import/gpu_texture.h"
#include "import/mesh.h"
#include "test_pak.h"

using namespace fswth::test;

namespace {
void Put16(Buffer& b, size_t at, unsigned v) {
    b[at] = uint8_t(v), b[at + 1] = uint8_t(v >> 8);
}

// One mesh with one primitive: four vertices as a strip; stream 1 position, normal, grey, two UV sets of which the map
// uses 0, 1, 0 as stages; stream 0 a lightmap UV per vertex.
TestPak MeshPak() {
    TestPak t;
    t.sys.resize(0x800);
    t.table(VERTEX_BUFFER, 0x30, 0x400, 2);
    t.table(INDEX_BUFFER, 0xc, 0x460, 1);
    t.table(ZERO_MESH, 0x40, 0x480, 1);
    t.table(ZERO_RENDER_DESCRIPTOR, 0x2c, 0x4c0, 1);
    t.table(RENDER_COOKIE, 0x4c, 0x500, 1);
    t.table(MATERIAL, 0x11c, 0x560, 1);
    auto put = [&](size_t at, std::initializer_list<uint32_t> v) { for (uint32_t x : v) Put(t.sys, at, x), at += 4; };
    const uint32_t shared = kFvfPackedPosition | kFvfPackedNormal | kFvfPackedDiffuse | kFvfPackedUv | kFvfNormal | kFvfDiffuse | 2 << kFvfUvShift;
    constexpr uint32_t stride = 6 + 3 + 1 + 8, base = 0x60;
    put(0x400 + 0x14, {stride * 4 + 8, stride * 4 + 8, 0, base});
    put(0x430 + 0x14, {16, 16, 0, 0x40});
    put(0x460, {0x680, 4, 0});
    put(0x480 + 0x10, {0x6a0, 1u | 1u << 16, 0x6a4, 1u | 1u << 16});
    put(0x6a0, {0x560, 0x4c0});
    put(0x4c0 + 0x10, {shared, 4, 4 | 9 << 17, 4, 5u << 16 | 0x48, 0, 0x500});  // codec: range 1; stages 0..3 = 0, 2, 0, 1
    put(0x500 + 4, {6, 1, 0, 2, 0x460, 0x430, 4, 0, 0x400, 99, 8});
    put(0x500 + 0x30, {kFvfNoPosition | kFvfPackedUv | kFvfLightmapUv | 1 << kFvfUvShift, shared, 0x430, 0x400, 0, 0});
    put(0x500 + 0x48, {0xfffff010});
    for (int i = 0; i < 4; ++i) Put16(t.sys, 0x680 + 2 * i, i);
    t.phys.resize(0x200);
    for (int i = 0; i < 4; ++i) {
        uint8_t* v = &t.phys[base + 8 + i * stride];
        const int16_t position[] = {int16_t(i & 1 ? 32767 : -32768), int16_t(i & 2 ? 32767 : -32768), 0};
        const int16_t uv[] = {int16_t(i), 0, 32767, -32768};
        std::memcpy(v, position, 6);
        v[6] = 255, v[7] = 0, v[8] = 128;
        v[9] = uint8_t(10 + i);
        std::memcpy(v + 10, uv, 8);
        const int16_t light[] = {int16_t(-32768 + i), 32767};
        std::memcpy(&t.phys[0x40 + 4 * i], light, 4);
    }
    return t;
}
// The same mesh as the PC version has it: nothing packed, a UV set for every stage, a zero in front of the lightmap's, the
// indices in the physical block, past the end of the system block.
TestPak PcMeshPak() {
    TestPak t = MeshPak();
    t.table(ZERO_SKIN_MESH_PC, 0x58, 0x700, 1);
    constexpr uint32_t stride = 12 + 12 + 4 + 3 * 8, own = 12, base = 0x200, extra = 0x300, indices = 0xa00;
    Put(t.sys, 0x400 + 0x28, base - 8);  // the cookie's offset into the buffer is 8
    Put(t.sys, 0x430 + 0x28, extra);
    Put(t.sys, 0x460, indices);
    t.phys.resize(0xb00);
    for (int i = 0; i < 4; ++i) {
        const float shared[] = {i & 1 ? 1.f : -1.f, i & 2 ? 1.f : -1.f, 0, 1, -1, 0};
        const float uv[] = {float(i), 0, 1, i == 3 ? NAN : 0.f, float(i), 0}, light[] = {0, -16, 16};
        std::memcpy(&t.phys[base + i * stride], shared, sizeof shared);
        Put(t.phys, base + i * stride + 24, 0xff102030u + uint32_t(i));
        std::memcpy(&t.phys[base + i * stride + 28], uv, sizeof uv);
        std::memcpy(&t.phys[extra + i * own], light, sizeof light);
        Put16(t.phys, indices + 2 * i, unsigned(i));
    }
    return t;
}
bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }
}  // namespace

// Things that stay where they are, in one stream with those of their material: a quarter turn and a move by (10, 20, 30)
void StillRules() {
    TestPak t = MeshPak();
    t.table(ZERO_RENDER_DESCRIPTOR, 0x2c, 0x700, 3);  // three times the same descriptor
    t.sys.resize(0x800);
    for (int i = 0; i < 3; ++i) std::memcpy(&t.sys[0x700 + size_t(i) * 0x2c], &t.sys[0x4c0], 0x2c);
    WldPak pak;
    std::string error;
    CHECK(pak.load(t.file(false), &error));
    GpuStill still;
    still.object = 7;
    const float turned[3][4] = {{0, 0, 1, 10}, {0, 1, 0, 20}, {-1, 0, 0, 30}};
    std::memcpy(still.rest, turned, sizeof turned);
    for (const bool pack : {false, true}) {
        GpuMeshOptions options;
        options.pack = pack;
        options.still.resize(3);
        GpuMeshes plain, merged;
        CHECK(BuildMeshes(pak, plain, options, &error) && plain.places.empty() && plain.draws[0].place == -1);
        options.still[0] = still, options.still[2] = still;
        options.still[0].material = options.still[2].material = 4;
        options.still[2].object = 3, options.still[2].rest[0][3] = 11;
        CHECK(BuildMeshes(pak, merged, options, &error) && merged.draws.size() == 3 && merged.places.size() == 2);
        if (merged.draws.size() != 3 || merged.places.size() != 2) return void(std::cerr << error << "\n");
        const GpuDraw &a = merged.draws[0], &b = merged.draws[2];
        CHECK(merged.draws[1].place == -1 && merged.draws[1].indices == plain.draws[1].indices);
        CHECK(a.stream[0] == b.stream[0] && a.stream[1] == -1 && a.indices == 6 && b.indices == 6 && a.codec == b.codec);
        CHECK(std::max(a.first, b.first) == std::min(a.first, b.first) + 6);
        CHECK(merged.places[size_t(a.place)].rest[0][3] == 10 && merged.places[size_t(b.place)].rest[0][3] == 11);
        const GpuStream& s = merged.streams[size_t(a.stream[0])];
        CHECK(s.count == 8 && !(s.format & kFvfPackedPosition) && s.stride == VertexStride(s.format, s.uvMap));
        Geometry g;
        CHECK(ReadGeometry(pak, 0, false, g, &error));
        for (size_t i = 0; i < 6; ++i) {
            float p[3];
            std::memcpy(p, &merged.vertices[s.at + size_t(s.stride) * merged.indices[a.first + i]], sizeof p);
            const auto& v = g.position[g.triangles[i]];
            CHECK(Near(p[0], v[2] + 10) && Near(p[1], v[1] + 20) && Near(p[2], 30 - v[0]));
        }
        options.still[2].material = 5;  // another material: a stream of its own
        CHECK(BuildMeshes(pak, merged, options, &error) && merged.draws[0].stream[0] != merged.draws[2].stream[0]);
        options.still[2].rest[1][1] = 2;  // stretched: stays as it was
        CHECK(BuildMeshes(pak, merged, options, &error) && merged.draws[2].place == -1);
    }
}

void MeshRules() {
    StillRules();
    const TestPak t = MeshPak();
    WldPak pak;
    std::string error;
    CHECK(pak.load(t.file(false), &error));
    Mesh mesh;
    CHECK(ReadMesh(pak, ZERO_MESH, 0, mesh, &error) && mesh.primitives.size() == 1 && mesh.primitives[0].material == 0);
    Geometry g;
    const bool read = ReadGeometry(pak, 0, false, g, &error);
    CHECK(read);
    if (!read) return void(std::cerr << error << "\n");
    CHECK(g.size() == 4 && g.lightIndex == 9 && g.lightmap && g.uv.size() == 3);
    CHECK((g.stageUv == std::vector<uint8_t>{0, 1, 0, 2}));
    CHECK(Near(g.position[1][0], 1) && Near(g.position[1][1], -1) && Near(g.normal[0][0], 1) && Near(g.normal[0][1], -1));
    CHECK(g.diffuse[2] == 0xff0c0c0cu && g.light.empty() && g.skin.empty() && g.object.empty());
    CHECK(Near(g.uv[0][3][0], 3) && Near(g.uv[1][0][0], 1) && Near(g.uv[1][0][1], 0));
    CHECK(Near(g.uv[2][0][1], 16) && Near(g.uv[2][0][0], -16));
    CHECK((g.triangles == std::vector<uint32_t>{0, 1, 2, 2, 1, 3}));
    CHECK(!ReadGeometry(pak, 0, true, g, &error) && !ReadGeometry(pak, 1, false, g, &error));
    WldPak pcPak;
    const TestPak pc = PcMeshPak();
    CHECK(pcPak.load(pc.file(false), &error) && pcPak.pc() && !pak.pc());
    {   // The PC has its texels in rows, the Xbox in its own order
        fsw::render::TextureImage image;
        CHECK(pcPak.decodeTexture(0, image) && image.width == 4);
        for (uint32_t i = 0; i < 8 && i < image.levels[0].size(); ++i)
            CHECK((image.levels[0][i] & 0xffffff) == ((4 * i + 2) | (4 * i + 1) << 8 | 4 * i << 16));
        TestPak first = pc;
        Put(first.sys, 0x60 + 0x5c, 0x20);
        WldPak named;
        GpuTexture texture;
        CHECK(named.load(first.file(false), &error) && ReadTexture(named, 0, texture) && texture.pixels.size() == 32);
        for (size_t i = 0; i < texture.pixels.size(); ++i) CHECK(texture.pixels[i] == i);
    }
    Geometry h;
    CHECK(ReadGeometry(pcPak, 0, false, h, &error));
    CHECK(h.size() == 4 && h.uv.size() == 3 && h.lightmap);
    CHECK((h.stageUv == std::vector<uint8_t>{0, 1, 0, 2}) && (h.triangles == std::vector<uint32_t>{0, 1, 2, 2, 1, 3}));
    CHECK(!(h.format & (kFvfPackedPosition | kFvfPackedNormal | kFvfPackedDiffuse | kFvfPackedUv)) && !(h.instanceFormat & kFvfPackedUv));
    if (h.size() == 4 && h.uv.size() == 3) {
        CHECK(Near(h.position[1][0], 1) && Near(h.normal[0][1], -1) && h.diffuse[2] == 0xff322010u);
        CHECK(Near(h.uv[0][3][0], 3) && Near(h.uv[1][0][0], 1) && Near(h.uv[2][0][1], 16) && Near(h.uv[2][0][0], -16));
        CHECK(h.uv[1][3][0] == 0 && h.uv[1][3][1] == 0);  // no number: 0
    }
    TestPak scales = t;
    Put(scales.sys, 0x4c0 + 0x20, 5u << 16 | 0x58);  // two scales for the set stages 0 and 2 share
    CHECK(pak.load(scales.file(false), &error) && !ReadGeometry(pak, 0, false, g, &error));

    std::mt19937 random(11);
    for (int round = 0; round < 20000; ++round) {
        TestPak bad = t;
        for (int k = 0; k < 1 + round % 3; ++k) {
            const size_t at = 0x400 + random() % 0x2b0;
            if (random() % 2) bad.sys[at] = uint8_t(random());
            else Put(bad.sys, at & ~size_t(3), random() % 2 ? random() : random() % 0x900);
        }
        if (!pak.load(bad.file(false))) continue;
        (void)ReadMesh(pak, ZERO_MESH, 0, mesh);
        (void)ReadGeometry(pak, 0, round & 1, g);
    }
}

void MeshData(const std::string& name, const WldPak& pak) {
    std::vector<uint8_t> used(pak.count(ZERO_RENDER_DESCRIPTOR));
    size_t vertices = 0, triangles = 0, meshes = 0, oddNormals = 0, normals = 0, unlike = 0, compared = 0;
    std::string error;
    auto fail = [&](const std::string& what) {
        if (++failures < 40) std::cerr << name << ": " << what << "\n";
    };
    for (TObjType type : {ZERO_MESH, ZERO_SKIN_MESH, ZERO_PALETTE_MESH})
        for (uint32_t i = 0; i < pak.count(type); ++i) {
            Mesh mesh;
            const std::string which = std::string(TypeName(type)) + " " + std::to_string(i);
            if (!ReadMesh(pak, type, i, mesh, &error)) { fail(which + ": " + error); continue; }
            ++meshes;
            Float3 low{1e9f, 1e9f, 1e9f}, high{-1e9f, -1e9f, -1e9f};
            for (const auto& p : mesh.primitives) {
                used[size_t(p.descriptor)] = 1;
                Geometry g;
                if (!ReadGeometry(pak, uint32_t(p.descriptor), mesh.kind == Mesh::Palette, g, &error)) {
                    fail(which + " descriptor " + std::to_string(p.descriptor) + ": " + error);
                    continue;
                }
                for (uint32_t corner : g.triangles)
                    for (size_t k = 0; k < 3; ++k)
                        low[k] = std::min(low[k], g.position[corner][k]), high[k] = std::max(high[k], g.position[corner][k]);
                vertices += g.size(), triangles += g.triangles.size() / 3;
                for (const auto& n : g.normal) {
                    const float l = n[0] * n[0] + n[1] * n[1] + n[2] * n[2];
                    ++normals, oddNormals += l < .9f || l > 1.1f;
                }
                if (g.lightmap)  // a lightmap does not repeat: any other scale than its own leaves the picture
                    for (const auto& uv : g.uv[g.stageUv.back()])
                        if (std::min(uv[0], uv[1]) < -.01f || std::max(uv[0], uv[1]) > 1.01f) {
                            fail(which + ": lightmap coordinates outside the lightmap");
                            break;
                        }
                size_t bone = 0;
                for (const auto& s : g.skin) bone = std::max({bone, size_t(s.bone[0]), size_t(s.bone[1]), size_t(s.bone[2])});
                for (auto o : g.object) bone = std::max(bone, size_t(o));
                if ((!g.skin.empty() || !g.object.empty()) && bone >= mesh.bones.size())
                    fail(which + ": bone " + std::to_string(bone) + " of " + std::to_string(mesh.bones.size()));
            }
            // the exporter's own bounds: they only fit when every triangle is there and in its place
            if (type == ZERO_MESH && low[0] <= high[0]) {
                ++compared;
                for (size_t k = 0; k < 3; ++k) {
                    const float half = (high[k] - low[k]) / 2, tolerance = .05f + .02f * half;
                    if (std::fabs(half - mesh.extents[k]) > tolerance || std::fabs((high[k] + low[k]) / 2 - mesh.extentOffset[k]) > tolerance) {
                        ++unlike;
                        break;
                    }
                }
            }
            for (uint32_t b : mesh.bones)
                if (pak.indexOf(ZERO_OBJECT, b) < 0 && pak.indexOf(CGAME_OBJECT, b) < 0 && pak.indexOf(CLOD_OBJECT, b) < 0 &&
                    pak.indexOf(CWINDOWS, b) < 0 && pak.indexOf(CVOXEL_OBJECT, b) < 0) fail(which + ": a bone that is no object");
        }
    std::cout << name << ": " << meshes << " meshes, " << vertices << " vertices, " << triangles << " triangles, " << oddNormals << " of "
              << normals << " normals not of length 1, " << std::count(used.begin(), used.end(), 0) << " descriptors in no mesh, "
              << unlike << " of " << compared << " static meshes unlike their stored bounds\n";
    if (unlike > 1) fail("static meshes unlike their stored bounds");  // four levels have one such mesh
    if (oddNormals * 50 > normals) fail("too many normals are not of length 1");
}
