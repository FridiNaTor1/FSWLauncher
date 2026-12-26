#include "import/mesh.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "import/xbox/vertex.h"

namespace fswth::import {
using namespace fsw::import::xbox;
namespace {
bool Fail(std::string* error, const char* what) {
    if (error) *error = what;
    return false;
}

// Reads one vertex' attributes one after the other. The caller has checked the vertex' size.
struct Cursor {
    const uint8_t* p;
    uint8_t u8() { return *p++; }
    int16_t s16() { return p += 2, int16_t(p[-2] | p[-1] << 8); }
    float f32() { return p += 4, F32(Bytes(p - 4, 4), 0); }
};

struct Layout {
    uint32_t format, sets;
    size_t position, normal, diffuse, light, uv, basis, skin, shadow, page;
    unsigned vectors;
    size_t stride() const {
        return position + skin + normal + diffuse + light + page + sets * uv + vectors * basis + shadow;
    }
    // XBRenderCookie::CalcSize 0x5336c0 with the number of UV sets the stream really has.
    // The PC's vertices have the same attributes in the same order, all of them unpacked: floats, D3DCOLORs, the weights
    // of a shadow volume as D3DCOLORs, bones in four bytes, a dword (always 0) in front of the UV sets of a lightmap, and one UV set for every
    // texture stage, also where stages use the same one.
    Layout(uint32_t f, uint32_t uvSets, bool pc) : format(f), sets(uvSets) {
        skin = !(f & kFvfSkin) ? 0 : pc ? 12 : 5;
        shadow = !(f & kFvfShadow) ? 0 : pc ? 24 : 15;
        page = pc && (f & kFvfLightmapUv) ? 4 : 0;
        vectors = (f >> kFvfBasisShift) & 3;
        if (pc) {
            position = f & kFvfPosition4 ? 16 : (f & kFvfNoPosition) && !(f & kFvfSkin) ? 0 : 12;
            normal = f & kFvfNormal ? 12 : 0;
            diffuse = f & kFvfDiffuse ? 4 : 0;
            light = f & kFvfLight ? 4 : 0;
            uv = 8;
            basis = 12;
            return;
        }
        const bool packed = f & kFvfPackedPosition;
        position = f & kFvfPosition4 ? 16 : (f & kFvfNoPosition) && !(f & kFvfSkin) ? 0 : packed ? 6 : 12;
        normal = !(f & kFvfNormal) ? 0 : f & kFvfPackedNormal ? 3 : 12;
        diffuse = !(f & kFvfDiffuse) ? 0 : !(f & kFvfPackedDiffuse) ? 4 : f & kFvfSkin ? 3 : 1;
        light = !(f & kFvfLight) ? 0 : f & kFvfPackedLight ? 3 : 4;
        uv = f & kFvfPackedUv ? 4 : 8;
        basis = !packed ? 12 : f & kFvfShadow ? 6 : 3;
    }
};

uint32_t Colour(Cursor& c, size_t bytes) {
    if (bytes == 1) {  // read as (grey, 0, 0, 1); the programs use v2.xxxw
        const uint32_t g = c.u8();
        return g * 0x10101u | 0xff000000u;
    }
    if (bytes == 3) {  // r g b
        const uint32_t r = c.u8(), g = c.u8(), b = c.u8();
        return r | g << 8 | b << 16 | 0xff000000u;
    }
    const uint32_t b = c.u8(), g = c.u8(), r = c.u8(), a = c.u8();  // D3DCOLOR
    return r | g << 8 | b << 16 | a << 24;
}
Float3 Position(Cursor& c, bool packed, float scale) {
    Float3 v;
    for (float& f : v) f = packed ? PackedPosition(c.s16(), scale) : c.f32();
    return v;
}
Float3 Direction(Cursor& c, bool packed) {
    Float3 v;
    for (float& f : v) f = packed ? PackedNormal(c.u8()) : c.f32();
    return v;
}
bool Finite(const Float3& v) { return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]); }

struct Reader {
    Geometry& out;
    float scale;
    std::array<unsigned, 8> uvCodec;  // per stored set
    bool pc;
    std::array<int, 8> uvPlace;       // where the shared stream's sets go; -1: a repeated one

    bool vertex(Cursor c, const Layout& l, size_t i, bool palette, size_t firstSet) {
        const uint32_t f = l.format;
        const bool packed = !pc && (f & kFvfPackedPosition);
        if (l.position) {
            out.position[i] = Position(c, packed, scale);
            if (f & kFvfPosition4) c.f32();
            if (!Finite(out.position[i])) return false;
        }
        if (f & kFvfShadow) {
            auto& face = out.face[i];
            for (auto& point : face) {
                point.position = Position(c, packed, scale);
                if (!Finite(point.position)) return false;
            }
            SkinInfluence* skin[] = {&out.skin[i], &face[0].skin, &face[1].skin};
            for (auto* s : skin) {
                if (pc) {
                    const uint32_t w = Colour(c, 4);
                    s->weight = {(w & 255) / 255.f, (w >> 8 & 255) / 255.f};
                } else {
                    for (float& w : s->weight) w = c.u8() / 255.f;
                }
            }
            for (auto* s : skin) {
                for (uint8_t& b : s->bone) b = c.u8();
                if (pc) c.u8();
            }
            return true;
        }
        if (f & kFvfSkin) {
            for (float& w : out.skin[i].weight) w = pc ? c.f32() : c.u8() / 255.f;
            for (uint8_t& b : out.skin[i].bone) b = c.u8();
            if (pc) c.u8();
        }
        if (l.normal) out.normal[i] = Direction(c, !pc && (f & kFvfPackedNormal));
        if (l.diffuse) {
            uint32_t v = Colour(c, l.diffuse);
            if (palette) out.object[i] = uint8_t(v >> 24), v |= 0xff000000u;
            out.diffuse[i] = v;
        }
        // three packed bytes have no alpha, and the PC leaves 0 in its place
        if (l.light) out.light[i] = Colour(c, l.light) | (f & kFvfPackedLight ? 0xff000000u : 0);
        c.p += l.page;
        for (size_t k = 0; k < l.sets; ++k) {
            const int s = f & kFvfNoPosition ? int(firstSet + k) : uvPlace[k];
            if (s < 0) {
                c.p += l.uv;
                continue;
            }
            auto& uv = out.uv[s][i];
            const auto [uvScale, bias] = PackedUvCodec(uvCodec[s]);
            for (float& v : uv) v = !pc && (f & kFvfPackedUv) ? float(c.s16()) * uvScale + bias : c.f32();
            // a rifle of the PC's has three corners whose second layer has no place
            if (pc && !(std::isfinite(uv[0]) && std::isfinite(uv[1]))) uv = {};
            if (!std::isfinite(uv[0]) || !std::isfinite(uv[1])) return false;
        }
        for (unsigned k = 0; k < l.vectors; ++k) (k ? out.binormal : out.tangent)[i] = Direction(c, packed);
        return true;
    }
};
}  // namespace

bool ReadGeometry(const WldPak& pak, uint32_t descriptor, bool palette, Geometry& out, std::string* error) {
    if (const Geometry* ready = pak.geometry(descriptor)) {
        out = *ready;
        return true;
    }
    out = {};
    const Bytes desc = pak.record(ZERO_RENDER_DESCRIPTOR, descriptor);
    const Bytes cookie = desc.empty() ? Bytes{} : pak.at(U32(desc, 0x28), 0x4c);
    if (cookie.empty()) return Fail(error, "a render descriptor without a cookie");
    const uint32_t count = U32(desc, 0x18) & 0x1ffff, codec = U32(desc, 0x20), streams = U32(cookie, 0x10);
    out.lightIndex = (U32(desc, 0x18) >> 17) & 0x3fff;
    if (streams != 1 && streams != 2) return Fail(error, "a cookie with an unknown number of streams");
    const uint32_t uvMap = U32(cookie, 0x48);
    out.format = U32(cookie, 0x30 + 4 * (streams - 1));
    out.instanceFormat = streams == 2 ? U32(cookie, 0x30) : 0;
    if (streams == 2 && ((out.instanceFormat & ~(kFvfNoPosition | kFvfLight | kFvfPackedLight | kFvfPackedUv | kFvfLightmapUv | 0xf00u)) ||
                         !(out.instanceFormat & kFvfNoPosition)))
        return Fail(error, "an instance stream of an unknown format");
    const uint32_t known = kFvfPosition4 | kFvfSkin | kFvfNormal | kFvfDiffuse | kFvfLight | 0xc0 | 0xf00 | kFvfShadow | kFvfPackedPosition |
                           kFvfPackedNormal | kFvfPackedDiffuse | kFvfPackedLight | kFvfPackedUv | kFvfLightmapUv |
                           0x2000000 | 0x4000000;  // set on every skinned surface / shadow volume
    if (out.format & ~known) return Fail(error, "a vertex stream of an unknown format");

    // The UV map names the stored set of each stage; only sets a stage uses are stored, in the order of their numbers.
    std::array<int, 16> stored;
    stored.fill(-1);
    std::vector<uint8_t> stages;
    for (int k = 0; k < 8 && (uvMap >> (4 * k) & 15) != 15; ++k) stages.push_back(uint8_t(uvMap >> (4 * k) & 15));
    for (auto s : stages) stored[s] = 0;
    uint32_t sets = 0;
    for (int& s : stored)
        if (s == 0) s = int(sets++);
    const uint32_t extraSets = streams == 2 ? (out.instanceFormat >> kFvfUvShift) & 15 : 0;
    if (extraSets > 1 || sets + extraSets > 8) return Fail(error, "too many texture coordinate sets");
    for (auto s : stages) out.stageUv.push_back(uint8_t(stored[s]));
    if (extraSets) out.stageUv.push_back(uint8_t(sets));
    out.lightmap = (extraSets ? out.instanceFormat : out.format) & kFvfLightmapUv;

    // The codec has a scale per texture stage (XBVideo::CommitCodec 0x52c520: c60.., one for each of v6..), not per stored set.
    std::array<unsigned, 8> uvCodec{};
    for (size_t k = out.stageUv.size(); k--;) uvCodec[out.stageUv[k]] = codec >> (2 * k) & 3;
    for (size_t k = 0; k < out.stageUv.size(); ++k)
        if (uvCodec[out.stageUv[k]] != (codec >> (2 * k) & 3)) return Fail(error, "stages that read one set at different scales");

    std::array<int, 8> uvPlace{0, 1, 2, 3, 4, 5, 6, 7};
    if (pak.pc()) {
        std::array<bool, 16> seen{};
        for (size_t k = 0; k < stages.size(); ++k) uvPlace[k] = std::exchange(seen[stages[k]], true) ? -1 : stored[stages[k]];
    }
    const Layout shared(out.format, pak.pc() ? uint32_t(stages.size()) : sets, pak.pc()), instance(out.instanceFormat | kFvfNoPosition, extraSets, pak.pc());
    if (pak.pc()) {  // the format of what comes out: nothing of it is packed
        const uint32_t packed = kFvfPackedPosition | kFvfPackedNormal | kFvfPackedDiffuse | kFvfPackedLight | kFvfPackedUv;
        out.format &= ~packed;
        out.instanceFormat &= ~packed;
    }
    if ((shared.format & kFvfShadow) && ((shared.vectors != 2) || shared.normal || shared.diffuse || shared.light || shared.sets))
        return Fail(error, "a shadow volume with other attributes");
    if (palette && (shared.diffuse != 4 || (shared.format & kFvfSkin))) return Fail(error, "a palette mesh without object indices");
    if (shared.vectors > 2 || !shared.position) return Fail(error, "a vertex stream without positions");

    auto stream = [&](unsigned slot, const Layout& l, Bytes& data, uint32_t& start) {
        const Bytes vb = pak.at(U32(cookie, 0x38 + 4 * slot), 0x30);
        if (vb.empty()) return false;
        // the stream's offset lies in the buffer, the buffer (XBVertexBuffer: capacity, data) in the physical block
        const uint64_t offset = U32(cookie, 0x20 + 12 * slot), size = uint64_t(l.stride()) * count;
        // (the PC's capacity is still that of the packed vertices)
        if (!pak.pc() && (offset > U32(vb, 0x18) || size > U32(vb, 0x18) - offset)) return false;
        start = uint32_t(U32(vb, 0x20) + offset);
        data = Sub(pak.phys(), start, size);
        return data.size() == size;
    };
    Bytes vertices, extra;
    if (!stream(streams - 1, shared, vertices, out.vertexData)) return Fail(error, "vertices outside their buffer");
    if (streams == 2 && instance.stride() && !stream(0, instance, extra, out.instanceData)) return Fail(error, "instance data outside its buffer");

    out.position.resize(count);
    if ((shared.format & (kFvfSkin | kFvfShadow))) out.skin.resize(count);
    if (shared.format & kFvfShadow) out.face.resize(count);
    else if (shared.vectors) out.tangent.resize(count);
    if (shared.vectors > 1 && !(shared.format & kFvfShadow)) out.binormal.resize(count);
    if (shared.normal) out.normal.resize(count);
    if (shared.diffuse) out.diffuse.resize(count);
    if (shared.light || instance.light) out.light.resize(count);
    if (palette) out.object.resize(count);
    out.uv.assign(sets + extraSets, std::vector<Float2>(count));
    Reader reader{out, PositionScale(codec >> 16), uvCodec, pak.pc(), uvPlace};
    for (size_t i = 0; i < count; ++i) {
        if (!reader.vertex({vertices.data() + i * shared.stride()}, shared, i, palette, 0)) return Fail(error, "a vertex that is no number");
        if (!extra.empty() && !reader.vertex({extra.data() + i * instance.stride()}, instance, i, false, sets))
            return Fail(error, "instance data that is no number");
    }

    const uint32_t type = U32(cookie, 4), primitives = U32(cookie, 8), indexBuffer = U32(cookie, 0x14);
    if (type != 5 && type != 6) return Fail(error, "an unknown primitive type");
    // `primitives` is a third of the index count for strips too: only a list's end is taken from it.
    uint64_t indices = type == 5 ? uint64_t(primitives) * 3 : count;
    Bytes list;
    if (indexBuffer) {  // XBIndexBuffer {data, count, flags}: 16-bit indices in the system block
        const Bytes ib = pak.at(indexBuffer, 0xc);
        if (ib.empty() || (type == 5 && indices > U32(ib, 4))) return Fail(error, "an index buffer that is too short");
        if (type == 6) indices = U32(ib, 4);
        list = Sub(pak.pc() ? pak.phys() : pak.sys(), U32(ib, 0), size_t(indices) * 2);
        if (indices && list.empty()) return Fail(error, "indices outside their block");
    } else if (indices > count) {
        return Fail(error, "more corners than vertices");
    }
    out.triangles.reserve(size_t(type == 5 ? indices : indices * 3));
    uint32_t a = 0, b = 0;
    for (uint32_t i = 0; i < indices; ++i) {
        const uint32_t c = indexBuffer ? U16(list, size_t(i) * 2) : i;
        if (c >= count) return Fail(error, "an index past the last vertex");
        if (type == 5) {
            out.triangles.push_back(c);
        } else if (i >= 2 && a != b && a != c && b != c) {
            out.triangles.push_back(i & 1 ? b : a);
            out.triangles.push_back(i & 1 ? a : b);
            out.triangles.push_back(c);
        }
        a = b;
        b = c;
    }
    return true;
}

bool ReadMesh(const WldPak& pak, TObjType type, uint32_t index, Mesh& out, std::string* error) {
    out = {};
    const Bytes rec = pak.record(type, index);
    if (rec.size() < 0x40) return Fail(error, "no such mesh");
    out.kind = type == ZERO_SKIN_MESH ? Mesh::Skin : type == ZERO_PALETTE_MESH ? Mesh::Palette : Mesh::Static;
    // ZeroDynArray {pointer, u16 count, u16 capacity}
    const uint32_t count = U16(rec, 0x14);
    if (count != U16(rec, 0x1c)) return Fail(error, "a mesh with a different number of materials and primitives");
    const Bytes materials = pak.at(U32(rec, 0x10), size_t(count) * 4), primitives = pak.at(U32(rec, 0x18), size_t(count) * 4);
    if (count && (materials.empty() || primitives.empty())) return Fail(error, "a mesh with lists outside the system block");
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t m = U32(materials, i * 4);
        int material = pak.indexOf(MATERIAL, m);
        if (material < 0 && (material = pak.indexOf(SCROLLING_MATERIAL, m)) >= 0) material += int(pak.count(MATERIAL));
        const int descriptor = pak.indexOf(ZERO_RENDER_DESCRIPTOR, U32(primitives, i * 4));
        if (descriptor < 0 || (m && material < 0)) return Fail(error, "a mesh with an unknown material or primitive");
        out.primitives.push_back({material, descriptor});
    }
    for (int i = 0; i < 4; ++i) out.extents[i] = F32(rec, 0x20 + 4 * i);
    for (int i = 0; i < 3; ++i) out.extentOffset[i] = F32(rec, 0x30 + 4 * i);
    out.flags = U32(rec, 0x3c);
    if (out.kind == Mesh::Static) return true;
    const uint32_t bones = U16(rec, 0x44);
    const Bytes list = pak.at(U32(rec, 0x40), size_t(bones) * 4);
    if (bones && list.empty()) return Fail(error, "a skin with bones outside the system block");
    for (uint32_t i = 0; i < bones; ++i) out.bones.push_back(U32(list, i * 4));
    if (out.kind == Mesh::Skin && bones) {
        const Bytes poses = pak.at(U32(rec, 0x48), size_t(bones) * 64);
        if (poses.empty()) return Fail(error, "a skin without base poses");
        out.basePose.resize(bones);
        for (uint32_t i = 0; i < bones; ++i)
            for (int k = 0; k < 16; ++k) out.basePose[i][k] = F32(poses, i * 64 + 4 * k);
    }
    return true;
}
}  // namespace fswth::import
