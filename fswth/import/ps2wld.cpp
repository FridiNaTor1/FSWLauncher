// The PS2 releases' level paks (FSW.BLT) in the Xbox shape: the same version 12 "WLD" file with a longer header, blocks
// that are not packed, and records without the Xbox classes' two leading words. WldPak::load brings one into the form
// every reader knows: the system block stays as it is, the tables whose records differ are written once more behind it,
// and every pointer into an old table moves to the new one. Textures and meshes are PS2 packets and VIF codes; the first
// game's importer (engine/import/ps2) decodes them here, once.
//
// The header (0x240 bytes), where it differs from the Xbox's 0x22c: a CRC, the light at +0x1d0, the text tables from
// +0x21c, the fixups at +0x228 and the CRC of the first 0x23c bytes, itself taken as 0, at +0x230.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <set>

#include "import/level.h"
#include "import/mesh.h"
#include "import/ps2/mesh_records.h"
#include "import/ps2/shadow_records.h"
#include "import/ps2/texture.h"
#include "import/text.h"
#include "import/wld.h"
#include "import/xbox/texture.h"
#include "interface/crc.h"

namespace fswth::import {
using namespace fsw::import::xbox;
namespace ps2 = fsw::import::ps2;
namespace {
constexpr uint32_t kPdma = 0x414d4450, kStrm = 0x4d525453;  // "PDMA", "STRM"
// The record sizes of the PS2 build
constexpr uint32_t kSizes[OBJ_TYPE_COUNT] = {
    0, 0x20, 0x1c, 0, 0x40, 0x50, 0, 0, 0, 0x30, 0, 0xa4, 0xfc, 0x108, 0x90, 0xb0, 0xc0,
    0xb0, 0xc0, 0x60, 0x70, 0x98, 0x24, 0x80, 0xc0, 0x18, 0xc, 0, 4, 8, 8, 0xc, 0x2c};

struct Span { uint32_t from, to, size; };  // bytes of a record: where they lie, where they go
struct Shape { TObjType type; uint32_t size; std::vector<Span> spans; };
// What a record keeps, by table. The first word is the class's mark in both.
const std::vector<Shape>& Shapes() {
    static const std::vector<Span> object = {{4, 0xc, 4}, {0xc, 0x10, 12}, {0x20, 0x20, 0x5c}, {0x80, 0xc0, 4}, {0x88, 0xcc, 4}, {0x18, 0xc8, 4}, {0x84, 0x1c, 4}};
    const auto more = [](std::vector<Span> spans, std::initializer_list<Span> with) { return spans.insert(spans.end(), with), spans; };
    static const std::vector<Span> material = {{4, 0xc, 4}, {0x4c, 0x50, 0xac}};
    static const std::vector<Shape> shapes = {
        {TEXTURE, 0x14, {}},
        {ZERO_MESH, 0x40, {{0xc, 0x10, 16}, {0x20, 0x20, 0x20}}},
        {ZERO_SKIN_MESH, 0x50, {{0xc, 0x10, 16}, {0x20, 0x20, 0x30}}},
        {ZERO_RENDER_DESCRIPTOR, 0x2c, {}},
        {SURFACE, 0xc4, {{4, 0xc, 4}, {0x14, 0x18, 8}, {0x58, 0x5c, 8}}},
        {MATERIAL, 0x11c, material},
        {SCROLLING_MATERIAL, 0x128, more(material, {{0xfc, 0x11c, 12}})},
        {ZERO_OBJECT, 0xd0, object},
        {CGAME_OBJECT, 0xf0, more(object, {{0xa0, 0xe0, 12}})},
        {CLOD_OBJECT, 0x100, more(object, {{0xa0, 0xe0, 12}, {0xb0, 0xf0, 8}})},
        {CVOXEL_OBJECT, 0xf0, more(object, {{0xa0, 0xe0, 12}})},
        {CWINDOWS, 0x100, more(object, {{0xa0, 0xe0, 12}})},
        {PSE_STATE, 0x74, {{0, 0, 0x74}}},
        {PSE_DESCRIPTOR, 0xb4, {{0, 0, 0x78}, {0x80, 0x78, 0x3c}}},
    };
    return shapes;
}
uint32_t Align16(size_t v) { return uint32_t((v + 15) & ~size_t(15)); }
void Put(std::vector<uint8_t>& out, size_t at, uint32_t v) { std::memcpy(out.data() + at, &v, 4); }

// The PS2's colours reach 0x80, the Xbox's 0xff.
uint8_t Double(uint32_t v) { return uint8_t(std::min(v * 2, 255u)); }

// A texture's levels as swizzled A8R8G8B8, all of them behind `out`; the packed format word, 0 when it cannot be read.
uint32_t AddTexture(const MMI::PakTexture& record, Bytes data, std::vector<uint8_t>& out) {
    const auto made = MMI::CreatePS2Texture(record, data.data(), data.size());
    if (!made.error.empty()) return 0;
    const auto image = MMI::DecodeTexture(made.tex, false);
    if (!image.error.empty() || image.levels.empty()) return 0;
    for (const auto& level : image.levels) {
        const unsigned w = unsigned(level.width), h = unsigned(level.height);
        const size_t at = out.size();
        out.resize(at + size_t(w) * h * 4);
        for (unsigned y = 0; y < h; ++y)
            for (unsigned x = 0; x < w; ++x) {
                const uint32_t c = level.rgba[size_t(y) * w + x];
                uint8_t* texel = &out[at + size_t(SwizzleIndex(x, y, 0, w, h, 1)) * 4];
                texel[0] = uint8_t(c >> 16), texel[1] = uint8_t(c >> 8), texel[2] = uint8_t(c), texel[3] = Double(c >> 24);
            }
    }
    return 0x29 | kFormatA8R8G8B8 << 8 | uint32_t(image.levels.size()) << 16 | uint32_t(record.Log2Width()) << 20 |
           uint32_t(record.Log2Height()) << 24;
}

Float3 Sub(const Float3& a, const Float3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
float Dot(const Float3& a, const Float3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// The PS2 build has no basis vectors: they come out of the texture coordinates, as the exporter made them.
void MakeBasis(Geometry& g) {
    std::vector<Float3> along(g.size()), across(g.size());
    for (size_t t = 0; t + 2 < g.triangles.size(); t += 3) {
        const uint32_t v[3] = {g.triangles[t], g.triangles[t + 1], g.triangles[t + 2]};
        const Float3 p = Sub(g.position[v[1]], g.position[v[0]]), q = Sub(g.position[v[2]], g.position[v[0]]);
        const auto& uv = g.uv[0];
        const float a = uv[v[1]][0] - uv[v[0]][0], b = uv[v[1]][1] - uv[v[0]][1], c = uv[v[2]][0] - uv[v[0]][0], d = uv[v[2]][1] - uv[v[0]][1];
        const float area = a * d - b * c;
        if (!(std::fabs(area) > 1e-12f)) continue;
        for (uint32_t i : v)
            for (size_t k = 0; k < 3; ++k) along[i][k] += (p[k] * d - q[k] * b) / area, across[i][k] += (q[k] * a - p[k] * c) / area;
    }
    g.tangent.resize(g.size());
    g.binormal.resize(g.size());
    for (size_t i = 0; i < g.size(); ++i) {
        const Float3& n = g.normal[i];
        const auto plane = [&](Float3 v, const Float3& other) {
            const float away = Dot(v, n);
            for (size_t k = 0; k < 3; ++k) v[k] -= n[k] * away;
            float length = std::sqrt(Dot(v, v));
            if (!(length > 1e-12f)) v = other, length = 1;
            for (float& f : v) f /= length;
            return v;
        };
        const Float3 any = std::fabs(n[0]) < 0.9f ? Float3{1, 0, 0} : Float3{0, 1, 0};
        g.tangent[i] = plane(along[i], plane(any, any));
        const Float3& t = g.tangent[i];
        g.binormal[i] = plane(across[i], {n[1] * t[2] - n[2] * t[1], n[2] * t[0] - n[0] * t[2], n[0] * t[1] - n[1] * t[0]});
    }
}

SkinInfluence Influence(const uint8_t* bones, const float* weights, unsigned count) {
    SkinInfluence s;
    for (size_t i = 0; i < 3; ++i) s.bone[i] = i < count ? bones[i] : bones[0];
    s.weight = count > 2 ? std::array{weights[0], weights[1]} : count == 2 ? std::array{weights[0], 1 - weights[0]} : std::array{1.f, 0.f};
    return s;
}
}  // namespace

bool WldPak::loadPs2(Bytes file, std::string* error) {
    auto fail = [&](std::string what) {
        *this = {};
        if (error) *error = std::move(what);
        return false;
    };
    std::array<uint8_t, 0x23c> header;
    std::copy_n(file.begin(), header.size(), header.begin());
    std::fill_n(header.begin() + 0x230, 4, uint8_t(0));
    if (CalcCRC(header.data(), header.size()) != U32(file, 0x230)) return fail("the header is damaged");
    m_crc = U32(file, 0x230);
    m_ps2 = true;
    const uint32_t physSize = U32(file, 0x198), sysSize = U32(file, 0x1a4);
    const Bytes sys = fsw::import::xbox::Sub(file, kSector, sysSize), phys = fsw::import::xbox::Sub(file, uint64_t(kSector) + sysSize, physSize);
    if (sysSize < 4 || sys.size() != sysSize || phys.size() != physSize) return fail("the blocks are cut off");
    m_sys.assign(sys.begin(), sys.end());
    m_phys.assign(phys.begin(), phys.end());

    std::array<Table, OBJ_TYPE_COUNT> old;
    for (int i = 0; i < OBJ_TYPE_COUNT; ++i) {
        auto& t = old[size_t(i)] = {U32(file, 0xc + 4 * size_t(i)), U32(file, 0x90 + 4 * size_t(i)), U32(file, 0x114 + 4 * size_t(i))};
        if (!t.count) continue;
        if (t.size != kSizes[i]) return fail(std::string(TypeName(TObjType(i))) + " records of an unknown size " + std::to_string(t.size));
        if (!Fits(m_sys, t.offset, uint64_t(t.count) * t.size)) return fail(std::string(TypeName(TObjType(i))) + " table outside the system block");
    }
    m_tables = old;
    m_tables[VERTEX_BUFFER].count = 0;  // (what the descriptors made of them is below)
    size_t end = Align16(m_sys.size());
    for (const Shape& s : Shapes()) {
        Table& t = m_tables[s.type];
        if (!t.count) continue;
        t.size = s.size, t.offset = uint32_t(end);
        end = Align16(end + size_t(t.count) * t.size);
    }
    m_sys.resize(end);

    // The pointers, those into a table that moved with it
    m_pointer.assign(m_sys.size(), false);
    const uint32_t fixups = U32(file, 0x228), fixupAt = U32(file, 0x22c);
    if (!Fits(sys, fixupAt, uint64_t(fixups) * 4)) return fail("the fixup table lies outside the system block");
    for (uint32_t i = 0; i < fixups; ++i) {
        const uint32_t at = U32(sys, fixupAt + size_t(i) * 4);
        if (!Fits(sys, at, 4) || U32(sys, at) >= sys.size()) return fail("fixup " + std::to_string(i) + " is out of range");
        m_pointer[at] = true;
        const uint32_t to = U32(sys, at);
        for (const Shape& s : Shapes()) {
            const Table& t = old[s.type];
            if (to < t.offset || to - t.offset >= uint64_t(t.count) * t.size) continue;
            if ((to - t.offset) % t.size) return fail("a pointer into the middle of a record");
            Put(m_sys, at, m_tables[s.type].offset + (to - t.offset) / t.size * m_tables[s.type].size);
            break;
        }
    }
    for (const Shape& s : Shapes())
        for (uint32_t i = 0; i < old[s.type].count; ++i)
            for (const Span& span : s.spans)
                for (uint32_t k = 0; k < span.size; k += 4) {
                    const size_t from = old[s.type].offset + size_t(i) * old[s.type].size + span.from + k;
                    const size_t to = m_tables[s.type].offset + size_t(i) * s.size + span.to + k;
                    std::memcpy(&m_sys[to], &m_sys[from], 4);
                    m_pointer[to] = m_pointer[from];
                }
    // Nobody reads the disc's own tables after this
    m_unused.push_back({old[VERTEX_BUFFER].offset, old[VERTEX_BUFFER].count * old[VERTEX_BUFFER].size});
    for (const Shape& s : Shapes()) m_unused.push_back({old[s.type].offset, old[s.type].count * old[s.type].size});
    for (const auto& [at, size] : m_unused) std::fill_n(m_pointer.begin() + at, size, false);

    for (uint32_t i = 0; i < old[TEXTURE].count; ++i) {
        const size_t to = m_tables[TEXTURE].offset + size_t(i) * 0x14, at = m_phys.size();
        const uint32_t word = AddTexture(MMI::PakTexture::Read(sys.data() + old[TEXTURE].offset + size_t(i) * 0x20), phys, m_phys);
        if (!word) return fail("texture " + std::to_string(i) + " cannot be read");
        Put(m_sys, to + 4, uint32_t(at));
        Put(m_sys, to + 12, word);
    }
    if (!ps2Meshes(sys, phys, old[ZERO_RENDER_DESCRIPTOR].offset, old[VERTEX_BUFFER].offset, old[VERTEX_BUFFER].count, error)) {
        const std::string what = error ? *error : std::string();
        return fail(what);
    }

    // The game works out where an object stands from its parents: the others' paks have nothing beside the local matrix.
    static constexpr float kIdentity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    for (TObjType type : {ZERO_OBJECT, CGAME_OBJECT, CLOD_OBJECT, CVOXEL_OBJECT, CWINDOWS})
        for (uint32_t i = 0; i < count(type); ++i) std::memcpy(&m_sys[table(type) + i * stride(type) + 0x80], kIdentity, sizeof kIdentity);
    if (!names(U32(file, 0x1ac), U32(file, 0x1b0))) return fail("the name list runs out of the system block");
    m_havok = this->at(U32(file, 0x1c0), U32(file, 0x1bc));
    if (m_havok.size() != U32(file, 0x1bc)) return fail("the Havok data lies outside the system block");
    m_tempAt = U32(file, 0x1c4);
    if (!files(m_tempAt, m_temp) || !files(U32(file, 0x1c8), m_mem)) return fail("a packed file lies outside the system block");
    std::memcpy(&m_light, file.data() + 0x1d0, sizeof m_light);
    m_vo = U32(file, 0x21c), m_movie = U32(file, 0x220), m_ui = U32(file, 0x224);
    if (m_vo >= sys.size() || m_movie >= sys.size() || m_ui >= sys.size()) return fail("a text table lies outside the system block");
    if (m_vo) MarkVariations(std::span(m_sys).subspan(m_vo));
    ps2Materials();
    return true;
}

void WldPak::ps2Materials() {
    const auto texture = [&](uint32_t i) { return m_tables[TEXTURE].offset + size_t(i) * 0x14; };
    const auto size = [&](int i) { return i < 0 ? 0u : (U32(m_sys, texture(uint32_t(i)) + 12) >> 20 & 15) + (U32(m_sys, texture(uint32_t(i)) + 12) >> 24 & 15); };
    // Pictures the levels have several times have a small copy among them, some of it on the ground: the best one for all
    std::map<uint32_t, int> best;
    for (uint32_t i = 0; i < count(SURFACE); ++i) {
        int& to = best.try_emplace(U32(record(SURFACE, i), 0xc), -1).first->second;
        if (const int from = surfaceTexture(i); size(from) > size(to)) to = from;
    }
    for (uint32_t i = 0; i < count(SURFACE); ++i)
        if (const int to = best[U32(record(SURFACE, i), 0xc)]; to >= 0 && size(surfaceTexture(i)))
            Put(m_sys, m_tables[SURFACE].offset + size_t(i) * m_tables[SURFACE].size + 0x5c, uint32_t(texture(uint32_t(to))));
    std::vector<MaterialDesc> materials;
    if (!ReadMaterials(*this, materials)) return;
    const auto texels = [&](int surface) {  // B, G, R, A, all levels
        const int i = surface < 0 ? -1 : surfaceTexture(uint32_t(surface));
        if (i < 0) return std::span<uint8_t>();
        const uint32_t word = U32(m_sys, texture(uint32_t(i)) + 12), at = U32(m_sys, texture(uint32_t(i)) + 4);
        size_t n = 0;
        for (uint32_t level = 0; level < (word >> 16 & 15); ++level)
            n += (size_t(1) << (std::max(word >> 20 & 15, level) - level)) << (std::max(word >> 24 & 15, level) - level);
        return std::span(m_phys).subspan(at, n * 4);
    };
    for (MaterialDesc& m : materials) {
        if (!m.textureCount) continue;
        const uint32_t i = uint32_t(&m - materials.data());
        // The materials still name detail pictures, but the PS2's program draws none and its meshes have no place for them
        if (m.attribFlags & 0x20 && m.textureCount > 1 && !m.isWater()) dropPicture(i, m, 1, 0x20);
        // Nor does anything shine there, wall or figure, or have light around the face. The material stays what it is, as
        // what is drawn first goes by the order they were made in
        if (m.attribFlags & 0x40000002 && !m.isWater()) {
            m.attribFlags &= ~0x40000002u;
            std::memcpy(materialRecord(i) + 0x9c, &m.attribFlags, 4);
        }
    }
    // Water: the PS2 has the waves in the alpha of a black picture, as how far they lean to one side (128 for 1, turned
    // round). The program for water wants the direction they face
    std::set<int> waves;
    for (const MaterialDesc& m : materials) {
        const int stage = m.isWater() ? m.normalMap() : -1, surface = stage < 0 ? -1 : m.textures[size_t(stage)];
        if (surface < 0 || !waves.insert(surfaceTexture(uint32_t(surface))).second) continue;
        const auto t = texels(surface);
        bool black = !t.empty();
        uint64_t sum = 0;
        for (size_t n = 0; n < t.size(); n += 4) black = black && !t[n] && !t[n + 1] && !t[n + 2], sum += t[n + 3];
        if (!black) continue;
        const float mean = float(sum) / float(t.size() / 4);
        for (size_t n = 0; n < t.size(); n += 4) {
            const float side = std::clamp((mean - float(t[n + 3])) * 2 / 127.5f, -1.0f, 1.0f);
            t[n] = 128, t[n + 1] = uint8_t(std::lround(127.5f + 127.5f * std::sqrt(1 - side * side))), t[n + 2] = uint8_t(std::lround(127.5f + 127.5f * side));
        }
    }
    // The alpha of the sky's picture is its glow. Where it was lost on the way to the PS2 the picture is opaque and would glow all over
    if (const File* file = findFile("level.sky")) {
        const std::string_view text(reinterpret_cast<const char*>(file->data.data()), file->data.size());
        const std::string_view key = "Texture(\"";
        const size_t dome = text.find("DomeInfo()"), at = dome == text.npos ? dome : text.find(key, dome);
        if (at != text.npos) {
            const std::string_view name = text.substr(at + key.size(), 64);
            const auto t = texels(findSurface(CalcLowerCRC(std::string(name.substr(0, name.find_first_of(".\""))).c_str())));
            bool opaque = true;
            for (size_t n = 3; n < t.size(); n += 4) opaque = opaque && t[n] == 255;
            for (size_t n = 3; opaque && n < t.size(); n += 4) t[n] = 0;
        }
    }
    dropStandIns();
}

bool WldPak::ps2Meshes(Bytes sys, Bytes phys, uint32_t descriptors, uint32_t buffers, uint32_t bufferCount, std::string* error) {
    auto made = std::make_shared<std::vector<Geometry>>(m_tables[ZERO_RENDER_DESCRIPTOR].count);
    for (uint32_t i = 0; i < made->size(); ++i) {
        Geometry& g = (*made)[i];
        const auto fail = [&](const std::string& what) {
            if (error) *error = "mesh " + std::to_string(i) + ": " + what;
            return false;
        };
        const Bytes desc = sys.subspan(descriptors + size_t(i) * 0x30, 0x30);
        // Two streams: the instance's colours, then the mesh.
        const uint32_t streams = U32(desc, 0x14) >> 16;
        if (streams != 1 && streams != 2) return fail("an unknown number of streams");
        const auto buffer = [&](uint32_t pointer, Bytes& data, uint32_t& start) {
            if (pointer < buffers || (pointer - buffers) % 0x1c || (pointer - buffers) / 0x1c >= bufferCount) return false;
            start = U32(sys, pointer + 0xc);
            data = start < phys.size() ? phys.subspan(start) : Bytes{};
            return data.size() >= 0x20;
        };
        Bytes mesh, colours;
        const uint32_t meshAt = U32(desc, 0x20 + 4 * size_t(streams)), coloursAt = U32(desc, 0x24);
        uint32_t light = kNoData, chain = 0;
        g.format = U32(desc, streams == 2 ? 0x20 : 0xc);
        if (!meshAt) continue;  // (the hidden root of a level has a descriptor and no mesh)
        if (!buffer(meshAt, mesh, g.vertexData) || U32(mesh, 0) != kPdma) return fail("no vertices");
        chain = U32(sys, meshAt + 0x18);
        if (streams == 2 && coloursAt && (!buffer(coloursAt, colours, light) || U32(colours, 0) != kStrm)) return fail("no colours");

        const uint32_t type = U16(mesh, 0xc);
        std::string what;
        if (type == 2) {
            fsw::scene::ShadowVolumeGeometry volume;
            const size_t n = U16(mesh, 0x10);
            if (0x14 + n * 16 > mesh.size() ||
                !ps2::DecodeShadowVolumeRecord(mesh.data() + 0x14, mesh.size() - 0x14, mesh.data() + 0x14 + n * 16, mesh.size() - 0x14 - n * 16, &volume, &what))
                return fail(what.empty() ? "a shadow volume that is cut off" : what);
            g.format = kFvfShadow | 2u << kFvfBasisShift | (g.format & 0x4000000);
            const auto point = [&](uint32_t v) {
                const auto& from = volume.vertices[v];
                return Geometry::FacePoint{{from.pos[0], from.pos[1], from.pos[2]}, Influence(from.bones, from.weights, from.count)};
            };
            std::map<std::pair<uint32_t, uint32_t>, uint32_t> corners;
            for (const auto& t : volume.triangles)
                for (size_t k = 0; k < 3; ++k) {
                    const auto [it, fresh] = corners.try_emplace({t.v[k], t.face[k]}, uint32_t(g.size()));
                    g.triangles.push_back(it->second);
                    if (!fresh) continue;
                    const auto& f = volume.faces[t.face[k]];
                    const std::array around{f.p, f.q, f.r};
                    const auto self = point(t.v[k]);
                    // (a corner that several strips have is there several times)
                    size_t own = size_t(std::ranges::find(around, t.v[k]) - around.begin());
                    if (own == 3) own = size_t(std::ranges::find_if(around, [&](uint32_t v) { return point(v).position == self.position; }) - around.begin());
                    if (own == 3) return fail("a corner of a shadow volume that is not in its face");
                    g.position.push_back(self.position);
                    g.skin.push_back(self.skin);
                    g.face.push_back({point(around[(own + 1) % 3]), point(around[(own + 2) % 3])});
                }
            continue;
        }
        fsw::scene::MeshGeometry from;
        fsw::scene::MeshColours rgba;
        bool ok;
        if (type == 1) {
            const size_t n = U16(mesh, 0x10);
            ok = 0x14 + n * 16 <= mesh.size() && ps2::DecodeSkinnedRecord(mesh.data() + 0x14, mesh.size() - 0x14, mesh.data() + 0x14 + n * 16,
                                                                          mesh.size() - 0x14 - n * 16, &from, &rgba, &what, nullptr, true);
        } else {
            ok = type == 0 && ps2::DecodeStaticRecord(mesh.data(), mesh.size(), chain, colours.data(), colours.size(), &from, &rgba, &what);
        }
        if (!ok) return fail(what.empty() ? "an unknown kind of mesh" : what);
        const uint32_t sets = std::min((g.format >> kFvfUvShift) & 15, 1u), stages = (g.format >> kFvfUvShift) & 15;
        // plain floats and D3DCOLORs; the sets of the stages are all the one the PS2 has
        g.format = (g.format & (kFvfNormal | kFvfDiffuse | kFvfLight | 3u << kFvfBasisShift | 15u << kFvfUvShift)) | (from.skinned ? uint32_t(kFvfSkin) : 0);
        g.stageUv.assign(stages, 0);
        const size_t n = from.vertices.size();
        g.position.resize(n);
        g.uv.assign(sets, std::vector<Float2>(n));
        if (g.format & kFvfNormal) g.normal.resize(n);
        if (from.skinned) g.skin.resize(n);
        for (size_t v = 0; v < n; ++v) {
            const auto& in = from.vertices[v];
            std::memcpy(g.position[v].data(), in.pos, 12);
            if (!g.normal.empty()) std::memcpy(g.normal[v].data(), in.normal, 12);
            if (sets) g.uv[0][v] = {in.uv[0], in.uv[1]};
            if (from.skinned) g.skin[v] = Influence(in.bones, in.weights, in.flags >> 8 & 3);
        }
        g.triangles = std::move(from.indices);
        if (g.format & 3u << kFvfBasisShift) {
            if (sets && !g.normal.empty()) MakeBasis(g);
            else g.format &= ~(3u << kFvfBasisShift);
        }
        // The PS2 has one colour a vertex: the diffuse colour, or the baked light with the diffuse colour in it already.
        // The alpha is the diffuse colour's.
        std::vector<uint32_t> colour(n);
        for (size_t v = 0; v < n; ++v)
            for (unsigned shift = 0; shift < 32; shift += 8) colour[v] |= uint32_t(Double(rgba.rgba[v] >> shift & 255)) << shift;
        const bool own = streams == 2 && (U32(desc, 0x1c) & kFvfLight), lit = own || (g.format & kFvfLight);
        if (g.format & kFvfDiffuse) {
            g.diffuse = colour;
            for (uint32_t& c : g.diffuse)
                if (own) c = 0xffffffff;  // (shared by the instances)
                else if (lit) c |= 0xffffff;
        }
        if (lit) {
            for (uint32_t& c : colour) c |= 0xff000000;
            g.light = std::move(colour);
        }
        if (own) {
            g.instanceFormat = kFvfNoPosition | kFvfLight;
            g.instanceData = light;
            g.format &= ~uint32_t(kFvfLight);
        }
    }
    for (uint32_t i = 0; i < made->size(); ++i) {
        const Geometry& g = (*made)[i];
        const size_t at = m_tables[ZERO_RENDER_DESCRIPTOR].offset + size_t(i) * 0x2c;
        Put(m_sys, at + 0x10, g.format | (g.instanceFormat & kFvfLight));
        Put(m_sys, at + 0x14, 5);
        Put(m_sys, at + 0x18, uint32_t(g.size()) & 0x1ffff);
        Put(m_sys, at + 0x1c, uint32_t(g.triangles.size()));
    }
    m_geometry = std::move(made);
    return true;
}

const Geometry* WldPak::geometry(uint32_t descriptor) const {
    return m_geometry && descriptor < m_geometry->size() ? &(*m_geometry)[descriptor] : nullptr;
}
}  // namespace fswth::import
