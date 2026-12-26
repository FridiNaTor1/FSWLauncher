#include "prepared/records.h"

#include "render/compact_texture.h"
#include "render/mesh_indices.h"

#include <algorithm>
#include <cstring>
#include <type_traits>

namespace fsw::prepared {
namespace {
void put(Buffer& out, const void* data, size_t size) {
    if (!size) return;
    const auto* first = static_cast<const uint8_t*>(data);
    out.insert(out.end(), first, first + size);
}
void word(Buffer& out, uint32_t x) { put(out, &x, 4); }

bool take(Bytes& bytes, void* data, size_t size) {
    if (size > bytes.size()) return false;
    if (size) std::memcpy(data, bytes.data(), size);
    bytes = bytes.subspan(size);
    return true;
}
size_t pixels(uint32_t w, uint32_t h, unsigned mip) {
    return size_t(std::max(1u, w >> mip)) * std::max(1u, h >> mip);
}
constexpr unsigned maxPoints = 1 << 18, maxIndices = 1 << 21;
constexpr size_t rigidStride = offsetof(render::MeshVertex, bones);
static_assert(rigidStride == 52 && sizeof(render::MeshVertex) == 64);
static_assert(sizeof(scene::ShadowVertex) == 24 && sizeof(scene::ShadowFace) == 12 &&
              sizeof(scene::ShadowTriangle) == 24);

bool validShadow(const scene::ShadowVolumeGeometry& g) {
    for (const auto& v : g.vertices) {
        if (v.count < 1 || v.count > 3) return false;
        for (unsigned i = 0; i < v.count; ++i) if (v.bones[i] >= g.boneCount) return false;
    }
    for (auto f : g.faces)
        if (std::max({f.p, f.q, f.r}) >= g.vertices.size()) return false;
    for (const auto& tri : g.triangles)
        for (int i = 0; i < 3; ++i)
            if (tri.v[i] >= g.vertices.size() || tri.face[i] >= g.faces.size()) return false;
    return true;
}
}  // namespace

bool encodeImage(const render::TextureImage& image, Buffer& out) {
    out.clear();
    if (image.width < 1 || image.height < 1 || image.width > 8192 || image.height > 8192 ||
        image.levels.empty() || image.levels.size() > 14 || image.dynamic ||
        !(std::max(image.width, image.height) >> (image.levels.size() - 1))) return false;
    for (size_t i = 0; i < image.levels.size(); ++i)
        if (image.levels[i].size() != pixels(image.width, image.height, i)) return false;
    render::CompactTexture packed;
    packed.encode(image);
    word(out, image.width);
    word(out, image.height);
    word(out, uint32_t(image.levels.size()));
    word(out, packed.stride);
    word(out, uint32_t(packed.palette.size()));
    put(out, packed.palette.data(), 4 * packed.palette.size());
    if (packed.stride == 4) {
        for (const auto& mip : image.levels) put(out, mip.data(), 4 * mip.size());
    } else put(out, packed.bytes.data(), packed.bytes.size());
    return true;
}

namespace {
// The bank reader streams even a 2048² image directly into the importer's
// mip arrays. The inline level records use the same validation.
template<class Read>
bool imageBody(size_t size, Read read, render::TextureImage& image) {
    uint32_t h[5];
    if (size < sizeof h || size > (64u << 20) || !read(h, sizeof h)) return false;
    const auto [width, height, levels, stride, colours] = h;
    if (!width || width > 8192 || !height || height > 8192 || !levels || levels > 14 ||
        !(std::max(width, height) >> (levels - 1)) ||
        (stride != 4 && stride != 2 && stride != 1) ||
        (stride == 1 ? !colours || colours > 256 : colours != 0)) return false;
    render::CompactTexture compact;
    compact.stride = stride;
    size_t payload = 0;
    for (unsigned i = 0; i < levels; ++i) {
        const size_t n = (pixels(width, height, i) * stride + 3) & ~size_t(3);
        payload += n;
        if (stride != 4) compact.lengths.push_back(n);
    }
    if (size != sizeof h + colours * 4 + payload) return false;
    render::TextureImage result;
    result.width = int(width);
    result.height = int(height);
    // For compact chains the empty vectors give the number of mips.
    result.levels.resize(levels);
    if (stride == 4) {
        for (unsigned i = 0; i < levels; ++i) {
            auto& mip = result.levels[i];
            mip.resize(pixels(width, height, i));
            if (!read(mip.data(), mip.size() * 4)) return false;
        }
    } else {
        compact.palette.resize(colours);
        if (colours && !read(compact.palette.data(), colours * 4)) return false;
        compact.bytes.resize(payload);
        if (!read(compact.bytes.data(), payload)) return false;
        if (stride == 1 && colours < 256) {
            size_t at = 0;
            for (unsigned i = 0; i < levels; ++i) {
                const size_t end = at + pixels(width, height, i);
                // Reduce the mip to one range check without branching
                // on every texel. Alignment bytes are outside the mip.
                uint8_t largest = 0;
                for (size_t j = at; j < end; ++j) largest = std::max(largest, compact.bytes[j]);
                if (largest >= colours) return false;
                at += compact.lengths[i];
            }
        }
    }
    // A stride of four also records a completed choice. Do not scan
    // millions of texels again in prepareUploads and on first use.
    result.compact = std::make_shared<render::CompactTexture>(std::move(compact));
    image = std::move(result);
    return true;
}
}  // namespace

bool decodeImage(Bytes bytes, render::TextureImage& image) {
    auto read = [&](void* data, size_t size) { return take(bytes, data, size); };
    return imageBody(bytes.size(), read, image);
}

bool readImage(Record& record, render::TextureImage& image) {
    auto read = [&](void* data, size_t size) { return record.read(data, size); };
    return imageBody(record.remaining(), read, image);
}

bool encodeMesh(const scene::MeshGeometry& g, const scene::MeshColours& c, Buffer& out) {
    out.clear();
    if (g.dynamic || g.vertices.size() > maxPoints || g.indices.size() > maxIndices ||
        g.runs.size() > maxIndices || g.vertices.size() != c.rgba.size()) return false;
    std::vector<uint32_t> indices = g.indices, rgba = c.rgba;
    auto vertices = g.vertices;
    if (!render::CompactMeshVertices(vertices, rgba, indices)) return false;
    const auto count = uint32_t(vertices.size());
    std::vector<uint32_t> order, remap(count, UINT32_MAX);
    auto add = [&](uint32_t v) {
        if (remap[v] == UINT32_MAX) {
            remap[v] = uint32_t(order.size());
            order.push_back(v);
        }
        return remap[v];
    };
    for (auto& v : indices) v = add(v);
    for (uint32_t i = 0; i < count; ++i) add(i);
    word(out, count);
    word(out, uint32_t(indices.size()));
    word(out, uint32_t(g.runs.size()));
    word(out, g.skinned ? 64 : 52);
    uint32_t first = 0;
    for (const auto& r : g.runs) {
        if (r.first != first || r.count > indices.size() - first || r.count % 3) return false;
        word(out, r.count | (uint32_t(r.culled) << 31));
        first += r.count;
    }
    if (first != indices.size()) return false;
    for (auto i : order) {
        if (!g.skinned && (vertices[i].flags & 0x300)) return false;
        put(out, &vertices[i], g.skinned ? sizeof(render::MeshVertex) : rigidStride);
    }
    for (auto i : order) word(out, rgba[i]);
    for (auto v : indices) put(out, &v, count <= 65536 ? 2 : 4);
    return true;
}

bool decodeMesh(Bytes bytes, scene::MeshGeometry& g, scene::MeshColours& c) {
    uint32_t h[4];
    if (!take(bytes, h, sizeof h)) return false;
    const auto [count, indices, runs, stride] = h;
    const unsigned width = count <= 65536 ? 2 : 4;
    if ((stride != rigidStride && stride != sizeof(render::MeshVertex)) ||
        count > maxPoints || indices > maxIndices || runs > maxIndices ||
        bytes.size() != runs * 4 + count * (stride + 4) + indices * width) return false;
    std::vector<scene::IndexRun> ranges;
    ranges.reserve(runs);
    uint32_t first = 0;
    for (uint32_t i = 0; i < runs; ++i) {
        uint32_t packed;
        if (!take(bytes, &packed, 4)) return false;
        const auto length = packed & 0x7fffffff;
        if (length % 3 || length > indices - first) return false;
        ranges.push_back({first, length, bool(packed >> 31)});
        first += length;
    }
    if (first != indices) return false;
    std::vector<render::MeshVertex> vertices(count);
    if (stride == sizeof(render::MeshVertex)) {
        if (!take(bytes, vertices.data(), count * stride)) return false;
    } else {
        for (auto& v : vertices)
            if (!take(bytes, &v, rigidStride) || (v.flags & 0x300)) return false;
    }
    std::vector<uint32_t> rgba(count), list(indices);
    if (!take(bytes, rgba.data(), count * 4)) return false;
    for (auto& v : list) if (!take(bytes, &v, width) || v >= count) return false;
    g.vertices = std::move(vertices);
    g.indices = std::move(list);
    g.runs = std::move(ranges);
    g.skinned = stride == sizeof(render::MeshVertex);
    c.rgba = std::move(rgba);
    return true;
}

bool encodeShadow(const scene::ShadowVolumeGeometry& g, Buffer& out) {
    out.clear();
    if (g.vertices.size() > maxPoints || g.faces.size() > maxPoints || g.triangles.size() > maxIndices / 3 ||
        g.boneCount < 0 || g.boneCount > 256 || !validShadow(g)) return false;
    word(out, uint32_t(g.vertices.size()));
    word(out, uint32_t(g.faces.size()));
    word(out, uint32_t(g.triangles.size()));
    word(out, g.boneCount);
    put(out, g.vertices.data(), g.vertices.size() * sizeof(scene::ShadowVertex));
    put(out, g.faces.data(), g.faces.size() * sizeof(scene::ShadowFace));
    put(out, g.triangles.data(), g.triangles.size() * sizeof(scene::ShadowTriangle));
    return true;
}

bool decodeShadow(Bytes bytes, scene::ShadowVolumeGeometry& g) {
    uint32_t h[4];
    if (!take(bytes, h, sizeof h)) return false;
    const auto [points, faces, triangles, bones] = h;
    if (points > maxPoints || faces > maxPoints || triangles > maxIndices / 3 || bones > 256 ||
        bytes.size() != points * 24 + faces * 12 + triangles * 24) return false;
    scene::ShadowVolumeGeometry result;
    result.boneCount = int(bones);
    result.vertices.resize(points);
    result.faces.resize(faces);
    result.triangles.resize(triangles);
    if (!take(bytes, result.vertices.data(), points * 24) || !take(bytes, result.faces.data(), faces * 12) ||
        !take(bytes, result.triangles.data(), triangles * 24) || !validShadow(result)) return false;
    g = std::move(result);
    return true;
}
}  // namespace fsw::prepared
