#include "platform/gxm_resources.h"
#include "platform/gxm_pool.h"
#include "platform/gxm_texture.h"
#include "platform/gxm_stream.h"
#include "platform/gxm_rigid.h"
#include "platform/gxm_alpha.h"
#include "platform/gxm_dual.h"
#include <psp2/kernel/sysmem.h>
#include <algorithm>
#include <cstring>
#include <deque>
#include <vector>
#include <list>
#include <map>

namespace fsw::gxm {
namespace {

template<class T> struct Entry {
    Range range;
    T value;
};

}  // namespace

struct Resources::State {
    SceGxmContext* context;
    Pool pool;
    std::vector<Entry<Texture>> textures;
    std::vector<Entry<Mesh>> meshes;
    struct LitStream {
        Range range;
        std::vector<DualLight> slots;
    };
    struct Lighting : LitStream {
        uint64_t colours = 0;
        std::vector<render::RigidMeshPart> sources;
        std::vector<LitStream> instances;
    };
    std::vector<Lighting> lighting;
    // Pending entries hold handles only. The store can retire and reuse a
    // handle before the next frame. Check the generation before reading
    // the corresponding cache's borrowed spans.
    std::deque<std::pair<render::MeshBufferId, uint64_t>> pending;
    uint64_t nextVersion = 0;
    static constexpr unsigned lightingBudget = 2u << 20;
    static constexpr unsigned perFrameBudget = 16u << 10;
    static constexpr unsigned maxLightSets = 16;
    unsigned litBytes = 0;

    struct PreparedLighting {
        std::vector<DualLight> slots;
        std::vector<uint8_t> bytes;
        std::vector<render::RigidMeshPart> sources;
    };

    // Visit new rigid sources while both CPU streams are still available.
    // Never read back video memory or overwrite the unlit colour stream.
    PreparedLighting precompute(const render::DisplayList& list, const render::MeshDrawRef& ref,
                                const render::MeshBuffer& geometry, const render::MeshBuffer& colours) const {
        using namespace render;
        const auto& parts = geometry.parts;
        const auto bytes = colours.vertices.size();
        if (!bytes || bytes % 4 || colours.stride != 4 || bytes > lightingBudget - litBytes ||
            ref.layer || !ref.objects || ref.uniform + uint64_t(ref.objects) > list.uniformCount()) return {};
        if (parts.empty()) {
            if (ref.objects != 1 || geometry.stride != sizeof(MeshVertex) ||
                geometry.vertices.size() != bytes / 4 * sizeof(MeshVertex)) return {};
        } else if (parts.size() != ref.objects) return {};
        std::vector<DualLight> keys;
        keys.reserve(ref.objects);
        size_t count = 0;
        for (unsigned j = 0; j < ref.objects; ++j) {
            const auto b = list.meshBinding(ref.uniform + j);
            if (b.lights[2] || b.mode[1] || !SimpleDual(b)) return {};
            keys.emplace_back(b);
            if (!parts.empty()) count += parts[j].vertices.size();
        }
        if (!parts.empty() && count * 4 != bytes) return {};
        // Packed pins the original arrays until MeshStore::destroy.
        // Only defer complete batches with the same colour stream and
        // no extra vertex flags (the same checks as the immediate path).
        if (!parts.empty() && bytes <= perFrameBudget) {
            size_t start = 0;
            for (const auto& part : parts) {
                if (part.colours.size() != part.vertices.size() ||
                    std::memcmp(part.colours.data(), colours.vertices.data() + start, part.colours.size_bytes()))
                    return {};
                start += part.colours.size_bytes();
            }
            return {std::move(keys), {}, parts};
        }
        std::vector<uint8_t> data(bytes);
        size_t offset = 0;
        auto append = [&](const DualLight& light, const MeshVertex& vertex) {
            if (vertex.flags >> 8 || !light.shade(vertex.normal, colours.vertices.data() + offset,
                                                  data.data() + offset)) return false;
            offset += 4;
            return true;
        };
        if (parts.empty()) {
            for (size_t i = 0; i < geometry.vertices.size(); i += sizeof(MeshVertex)) {
                MeshVertex v;
                std::memcpy(&v, geometry.vertices.data() + i, sizeof v);
                if (!append(keys.front(), v)) return {};
            }
        } else {
            for (size_t i = 0; i < parts.size(); ++i)
                for (const auto& v : parts[i].vertices)
                    if (!append(keys[i], v)) return {};
        }
        return {std::move(keys), std::move(data), {}};
    }

    // Give both required streams priority over the optional lit copy.
    void cacheLighting(const render::MeshDrawRef& ref, PreparedLighting&& input) {
        if (input.slots.empty()) return;
        size_t bytes = input.bytes.size();
        for (const auto& part : input.sources) bytes += part.colours.size_bytes();
        if (lighting.size() <= ref.geometry) lighting.resize(ref.geometry + 1);
        auto& entry = lighting[ref.geometry];
        if (!pool.allocate(bytes, entry.range)) return;
        litBytes += entry.range.size;
        entry.colours = meshes[ref.colours].value.version;
        entry.slots = std::move(input.slots);
        entry.sources = std::move(input.sources);
        auto& mesh = meshes[ref.geometry].value;
        if (!entry.sources.empty()) {
            pending.emplace_back(ref.geometry, mesh.version);
        } else {
            std::memcpy(entry.range.data(), input.bytes.data(), bytes);
            mesh.hasLighting = true;
        }
    }

    // Run after submission, outside the producer's wait for the world.
    // The original vertex program stays active until the stream is ready.
    void warmBatches() {
        unsigned left = perFrameBudget;
        std::vector<uint8_t> data;
        while (!pending.empty()) {
            const auto [id, version] = pending.front();
            auto& mesh = meshes[id];
            if (!mesh.range.page || mesh.value.version != version) {
                pending.pop_front();
                continue;
            }
            auto& entry = lighting[id];
            if (entry.range.size > left) break;
            left -= entry.range.size;
            pending.pop_front();
            size_t bytes = 0;
            for (const auto& part : entry.sources) bytes += part.colours.size_bytes();
            data.resize(bytes);
            if (ShadeDualBatch(entry.sources, entry.slots, data)) {
                std::memcpy(entry.range.data(), data.data(), bytes);
                mesh.value.hasLighting = true;
            } else {
                litBytes -= entry.range.size;
                pool.release(entry.range);
                entry = {};
            }
        }
    }

    // Ranges the GPU may still read, with the last frame that could.
    std::vector<std::pair<Range, unsigned>> retired;
    unsigned frame = 0;

    void retire(Range& r) {
        if (!r.page) return;
        retired.emplace_back(r, frame);
        r = {};
    }

    // What the stores have let go since the last call.
    void retireDestroyed(render::TextureStore& textureStore, render::MeshStore& meshStore) {
        for (auto id : textureStore.takeDestroyed()) if (id < textures.size()) retire(textures[id].range);
        for (auto id : meshStore.takeDestroyed()) {
            if (id < meshes.size()) retire(meshes[id].range);
            if (id < lighting.size()) {
                auto& cache = lighting[id];
                litBytes -= cache.range.size;
                retire(cache.range);
                for (auto& instance : cache.instances) {
                    litBytes -= instance.range.size;
                    retire(instance.range);
                }
                cache = {};
            }
        }
    }

    void collect(unsigned completed) {
        size_t kept = 0;
        for (auto& [range, last] : retired) {
            if (int(completed - last) >= 0) pool.release(range);
            else retired[kept++] = {range, last};
        }
        retired.resize(kept);
    }

    bool upload(render::TextureStore& store, unsigned id) {
        if (!id || id == render::kSceneColour) return true;
        auto* image = store.get(id);
        if (!image) return false;
        if (textures.size() <= id) textures.resize(id + 1);
        auto& e = textures[id];
        if (e.range.page && e.value.version == image->version) return true;
        if (!image->planes.empty()) return uploadPlanes(store, id, *image, e);
        if (image->dynamic && !image->prepared && !image->compact && image->levels.size() == 1)
            return uploadDynamic(store, id, *image, e);
        LinearTexture packed;
        if (!image->prepared && !packed.pack(*image)) return false;
        const render::PreparedTexture& data = image->prepared ? *image->prepared : packed;
        // A dynamic texture's earlier version can still be queued: write
        // each version into fresh memory.
        retire(e.range);
        const unsigned w = image->width, h = image->height;
        const size_t levels = image->levels.size();
        e.value.maxAlpha = MaxTextureAlpha(data);
        if (data.format) {
            // UBC1 / UBC3 blocks the launcher stored in the swizzled order (vita_formats.h)
            if (!pool.allocate(data.bytes.size(), e.range)) return false;
            std::memcpy(e.range.data(), data.bytes.data(), data.bytes.size());
            const auto format = data.format == 1 ? SCE_GXM_TEXTURE_FORMAT_UBC1_ABGR : SCE_GXM_TEXTURE_FORMAT_UBC3_ABGR;
            if (sceGxmTextureInitSwizzled(&e.value.handle, e.range.data(), format, w, h, levels) < 0) {
                pool.release(e.range);
                return false;
            }
            e.value.bits = data.bits;
            e.value.minAlpha = data.minAlpha ? data.minAlpha - 1 : 0;
            e.value.fullAlpha = true;
            e.value.version = image->version;
            store.uploaded(id);
            return true;
        }
        const bool swizzle = swizzleTextures && !image->dynamic && w && h && !(w & (w - 1)) && !(h & (h - 1));
        std::vector<uint8_t> padded;
        if (levels > 1 && (!std::has_single_bit(w) || !std::has_single_bit(h)) &&
            !PadLinearMips(data, w, h, levels, padded)) return false;
        const auto& linear = padded.empty() ? data.bytes : padded;
        const size_t bytes = swizzle ? data.offset + SwizzledBytes(w, h, levels, data.bits) : linear.size();
        if (!pool.allocate(bytes, e.range)) return false;
        auto* dst = e.range.data();
        if (data.swizzled) {
            if (!swizzle || data.bytes.size() != bytes) {
                pool.release(e.range);
                return false;
            }
            std::memcpy(dst, data.bytes.data(), bytes);
        } else if (swizzle) {
            // Build in cached memory: CDRAM reads are slow.
            std::vector<uint8_t> swizzled(bytes);
            std::memcpy(swizzled.data(), data.bytes.data(), data.offset);
            Swizzle(data.bytes.data() + data.offset, swizzled.data() + data.offset, w, h, levels, data.bits);
            std::memcpy(dst, swizzled.data(), bytes);
        } else {
            std::memcpy(dst, linear.data(), bytes);
        }
        const auto format = data.bits == 4 ? SCE_GXM_TEXTURE_FORMAT_P4_ABGR :
                            data.bits == 8 ? SCE_GXM_TEXTURE_FORMAT_P8_ABGR :
                            data.bits == 16 ? SCE_GXM_TEXTURE_FORMAT_U1U5U5U5_ABGR :
                                             SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR;
        auto& tex = e.value.handle;
        if ((swizzle ? sceGxmTextureInitSwizzled(&tex, dst + data.offset, format, w, h, levels)
                     : sceGxmTextureInitLinear(&tex, dst + data.offset, format, w, h, levels)) < 0 ||
            (data.offset && sceGxmTextureSetPalette(&tex, dst) < 0)) {
            pool.release(e.range);
            return false;
        }
        e.value.bits = data.bits;
        e.value.fullAlpha = false;
        e.value.minAlpha = data.minAlpha ? data.minAlpha - 1 : MinAlpha(data, w, h, levels);
        e.value.version = image->version;
        store.uploaded(id);
        return true;
    }

    // A movie picture or video object (one 32-bit level, new every frame): the rows straight into fresh GPU
    // memory and MinAlpha's lowest alpha from the cached source, instead of LinearTexture's zero-filled copy, a
    // second copy and a scan of it. Same texture bytes (padding columns zero as packed).
    bool uploadDynamic(render::TextureStore& store, unsigned id, const render::TextureImage& image, Entry<Texture>& e) {
        const unsigned w = image.width, h = image.height;
        if (image.width <= 0 || image.width > 4096 || image.height <= 0 || image.height > 4096 ||
            image.levels[0].size() != size_t(w) * h) return false;
        retire(e.range);
        const unsigned stride = (w + 7) & ~7u;
        if (!pool.allocate(size_t(stride) * h * 4, e.range)) return false;
        const unsigned lowest = CopyDynamic(reinterpret_cast<uint32_t*>(e.range.data()), image.levels[0].data(), w, h);
        auto& tex = e.value.handle;
        if (sceGxmTextureInitLinear(&tex, e.range.data(), SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, w, h, 1) < 0) {
            pool.release(e.range);
            return false;
        }
        e.value.bits = 32;
        e.value.fullAlpha = false;
        e.value.minAlpha = lowest;
        e.value.maxAlpha = 255;
        e.value.version = image.version;
        store.uploaded(id);
        return true;
    }

    // A film's Y, Cb and Cr planes: the texture unit converts them to colours (BT.601 with video range, the
    // coefficients of the IPU, which every context starts with for CSC0). The CPU's conversion of a 640x480 picture
    // took both other cores 19-25 ms and four times the bytes went through two more copies.
    bool uploadPlanes(render::TextureStore& store, unsigned id, const render::TextureImage& image, Entry<Texture>& e) {
        retire(e.range);
        if (!pool.allocate(image.planes.size(), e.range)) return false;
        std::memcpy(e.range.data(), image.planes.data(), image.planes.size());
        // No mip chain at all (0, not 1): only then the chroma planes follow
        // the luma directly; a mip count puts them at power-of-two offsets.
        if (sceGxmTextureInitLinear(&e.value.handle, e.range.data(), SCE_GXM_TEXTURE_FORMAT_YUV420P3_CSC0,
                                    image.width, image.height, 0) < 0) {
            pool.release(e.range);
            return false;
        }
        e.value.bits = 12;
        e.value.fullAlpha = true;  // (sampled as 1: the GS's 128, opaque)
        e.value.minAlpha = e.value.maxAlpha = 128;
        e.value.version = image.version;
        store.uploaded(id);
        return true;
    }

    bool upload(render::MeshStore& store, unsigned id) {
        if (!id) return true;
        const auto* src = store.get(id);
        if (!src) return false;
        if (meshes.size() <= id) meshes.resize(id + 1);
        auto& e = meshes[id];
        if (e.range.page) return true;
        if (!src->parts.empty()) {
            const bool compact = std::all_of(src->parts.begin(), src->parts.end(), [](const auto& part) {
                return RigidStream::compact(reinterpret_cast<const uint8_t*>(part.vertices.data()), part.vertices.size());
            });
            const unsigned stride = compact ? RigidStream::compactStride : RigidStream::stride;
            unsigned bytes = 0;
            uint64_t indices = 0;
            for (const auto& part : src->parts) {
                bytes += part.vertices.size() * stride;
                indices += part.indices.size();
            }
            const uint64_t total = bytes + indices * sizeof(uint16_t);
            if (total > UINT32_MAX - 0x3ffffu || !pool.allocate(unsigned(total), e.range)) return false;
            auto* dst = e.range.data();
            RigidStream stream(dst, stride);
            stream.batch(src->parts, reinterpret_cast<uint16_t*>(dst + bytes));
            e.value = {dst, dst + bytes, stride, SCE_GXM_INDEX_FORMAT_U16};
            e.value.version = ++nextVersion;
            stream.writeExtent(e.value.extent);
            store.uploaded(id);
            return true;
        }
        if (!src->stride || src->vertices.empty() || src->vertices.size() % src->stride) return false;
        using render::MeshVertex;
        constexpr unsigned ahead = 4 * sizeof(MeshVertex);
        bool rigid = src->stride == sizeof(MeshVertex);
        for (size_t i = 0; rigid && i < src->vertices.size(); i += sizeof(MeshVertex)) {
            const auto* vertex = src->vertices.data() + i;
            if (src->vertices.size() - i > ahead) __builtin_prefetch(vertex + ahead + offsetof(MeshVertex, flags));
            uint32_t flags;
            std::memcpy(&flags, vertex + offsetof(MeshVertex, flags), sizeof flags);
            rigid = !(flags & 0x300);
        }
        const bool narrow = std::all_of(src->indices.begin(), src->indices.end(),
                                        [](uint32_t v) { return v < render::shortMeshLimit; });
        const unsigned count = src->vertices.size() / src->stride;
        const bool palette = !rigid && compactPalette && src->stride == sizeof(MeshVertex) &&
                             PaletteStream::accepts(src->vertices.data(), count);
        const unsigned stride = palette ? PaletteStream::stride : !rigid ? src->stride :
            RigidStream::compact(src->vertices.data(), count) ?
            RigidStream::compactStride : RigidStream::stride;
        const unsigned offset = (count * stride + 3) & ~3u;
        if (!pool.allocate(offset + src->indices.size() * (narrow ? 2 : 4), e.range)) return false;
        auto* dst = e.range.data();
        RigidStream stream(dst, stride);
        if (rigid) {
            stream.append(src->vertices.data(), count, 0);
        } else if (palette) {
            PaletteStream::write(dst, src->vertices.data(), count);
        } else std::memcpy(dst, src->vertices.data(), src->vertices.size());
        if (narrow) std::copy(src->indices.begin(), src->indices.end(), reinterpret_cast<uint16_t*>(dst + offset));
        else std::memcpy(dst + offset, src->indices.data(), src->indices.size() * 4);
        e.value = {dst, src->indices.empty() ? nullptr : dst + offset, stride,
                   narrow ? SCE_GXM_INDEX_FORMAT_U16 : SCE_GXM_INDEX_FORMAT_U32};
        e.value.version = ++nextVersion;
        stream.writeExtent(e.value.extent);
        if (stride == 4) {
            const auto [low, high] = VertexColourRange(src->vertices);
            e.value.minAlpha = low[3];
            e.value.maxAlpha = high[3];
            e.value.maxColour = std::max({high[0], high[1], high[2]});
        }
        store.uploaded(id);
        return true;
    }
};

Resources::Resources(SceGxmContext* context) : state(new State{}) { state->context = context; }

Resources::~Resources() {
    sceGxmFinish(state->context);
    for (auto& [range, last] : state->retired) state->pool.release(range);
    delete state;
}

bool Resources::prepare(const render::DisplayList& list, render::TextureStore& textures, render::MeshStore& meshes,
                        unsigned completed, unsigned frame) {
    auto& s = *state;
    // Frames up to `frame - 1` may still read anything released now.
    s.frame = frame - 1;
    s.collect(completed);
    textures.prepareUploads(true);
    s.retireDestroyed(textures, meshes);
    for (const auto& draw : list.draws()) {
        if (!s.upload(textures, draw.state.texture) || !s.upload(textures, draw.state.secondTexture))
            return false;
        if (draw.kind != render::DrawKind::Mesh) continue;
        const auto& ref = draw.mesh;
        if (mesh(ref.geometry)) {
            if (!s.upload(meshes, ref.colours)) return false;
            continue;
        }
        const auto* vertices = meshes.get(ref.geometry);
        const auto* colours = meshes.get(ref.colours);
        if (!vertices || !colours) return false;
        auto lit = s.precompute(list, ref, *vertices, *colours);
        if (!s.upload(meshes, ref.geometry) || !s.upload(meshes, ref.colours)) return false;
        s.cacheLighting(ref, std::move(lit));
    }
    // Between frames, an eager upload may replace a handle read by this frame.
    s.frame = frame;
    return true;
}

void Resources::releaseDestroyed(render::TextureStore& textures, render::MeshStore& meshes) {
    state->retireDestroyed(textures, meshes);
    for (auto& [range, last] : state->retired) state->pool.release(range);
    state->retired.clear();
}

bool Resources::upload(render::TextureStore& textures, render::TextureId id) {
    // An ID freed since the previous frame may already belong to a
    // new level. Retire the old allocation before replacing it, so the
    // next prepare cannot retire the freshly uploaded image instead.
    for (auto old : textures.takeDestroyed())
        if (old < state->textures.size()) state->retire(state->textures[old].range);
    return state->upload(textures, id);
}

const Texture* Resources::texture(unsigned id) const {
    auto& t = state->textures;
    return id < t.size() && t[id].range.page ? &t[id].value : nullptr;
}

const Mesh* Resources::mesh(unsigned id) const {
    auto& m = state->meshes;
    return id < m.size() && m[id].range.page ? &m[id].value : nullptr;
}

const void* Resources::lighting(const render::MeshDrawRef& ref, const render::DisplayList::MeshBinding* rows) const {
    if (ref.layer || ref.geometry >= state->lighting.size() || !ref.objects ||
        !state->meshes[ref.geometry].value.hasLighting) return nullptr;
    const auto& cache = state->lighting[ref.geometry];
    const auto* colours = mesh(ref.colours);
    if (!colours || cache.colours != colours->version) return nullptr;
    if (MatchesDualLights(cache.slots, {rows, ref.objects})) return cache.range.data();
    for (const auto& instance : cache.instances)
        if (MatchesDualLights(instance.slots, {rows, ref.objects})) return instance.range.data();
    return nullptr;
}

// Called after the selector worker joins. First fill up to 16 KiB of
// pending batches per frame. Once caught up, allow one more instance
// per frame with a maximum of 16 light sets per geometry.
void Resources::warmLighting(std::span<const render::MeshDrawRef> misses,
                             const render::DisplayList::MeshBinding* rows) {
    auto& s = *state;
    if (!s.pending.empty()) {
        s.warmBatches();
        return;
    }
    for (const auto& ref : misses) {
        if (ref.geometry >= s.lighting.size() || !ref.objects) continue;
        auto& cache = s.lighting[ref.geometry];
        if (cache.sources.size() != ref.objects || cache.instances.size() + 1 >= State::maxLightSets ||
            cache.range.size > State::lightingBudget - s.litBytes) continue;
        const auto* colours = mesh(ref.colours);
        if (!colours || cache.colours != colours->version) continue;
        State::LitStream stream;
        stream.slots.reserve(ref.objects);
        size_t bytes = 0;
        for (unsigned j = 0; j < ref.objects; ++j) {
            const auto& row = rows[ref.uniform + j];
            if (row.mode[1] || row.lights[2]) break;
            const DualLight key(row);
            if (!SameDualMaterial(cache.slots[j], key)) break;
            stream.slots.push_back(key);
            bytes += cache.sources[j].colours.size_bytes();
        }
        if (stream.slots.size() != ref.objects) continue;
        std::vector<uint8_t> data(bytes);
        if (!ShadeDualBatch(cache.sources, stream.slots, data) || !s.pool.allocate(bytes, stream.range)) return;
        std::memcpy(stream.range.data(), data.data(), bytes);
        s.litBytes += stream.range.size;
        cache.instances.push_back(std::move(stream));
        return;
    }
}

}  // namespace fsw::gxm
