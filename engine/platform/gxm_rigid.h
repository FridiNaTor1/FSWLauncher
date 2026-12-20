#pragma once
#include "render/display_list.h"
#include "render/mesh_batch.h"
#include <algorithm>
#include <array>
#include <cstring>
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif

namespace fsw::gxm {

// A PC palette mesh has just one bone per vertex (ZeroPaletteMesh::
// SkinPrim, 0x104025c0). Keep the index and both UV pairs verbatim.
// The zero bytes above flags supply the general shader's lightmap input.
struct PaletteStream {
    static constexpr unsigned flags = offsetof(render::MeshVertex, uvLightmap);
    static constexpr unsigned bones = flags + 4;
    static constexpr unsigned stride = bones + 4;

    static bool accepts(const uint8_t* src, unsigned count) {
        for (; count; --count, src += sizeof(render::MeshVertex)) {
            uint64_t uv;
            uint32_t selector;
            std::memcpy(&uv, src + flags, sizeof uv);
            std::memcpy(&selector, src + offsetof(render::MeshVertex, flags), sizeof selector);
            if (uv || (selector & 0xffff0300u) != 0x100u) return false;
        }
        return true;
    }

    static void write(uint8_t* dst, const uint8_t* src, unsigned count) {
        for (; count; --count, src += sizeof(render::MeshVertex), dst += stride) {
            std::memcpy(dst, src, flags);
            std::memcpy(dst + flags, src + offsetof(render::MeshVertex, flags), 8);
        }
    }
};

// Rigid streams end at flags, with an optional lightmap pair. Write each
// vertex once, including the transform selector. Never read back CDRAM.
class RigidStream {
public:
    static constexpr unsigned stride = offsetof(render::MeshVertex, bones);

    static constexpr unsigned compactStride = stride - sizeof(render::MeshVertex::uvLightmap);

    // Two zero bytes following the transform selector supply a constant
    // (0,0) lightmap input, including in the general shader fallback.
    static bool compact(const uint8_t* src, size_t count) {
        for (; count; --count, src += sizeof(render::MeshVertex)) {
            uint64_t bits;
            std::memcpy(&bits, src + offsetof(render::MeshVertex, uvLightmap), sizeof bits);
            if (bits) return false;
        }
        return true;
    }

    explicit RigidStream(uint8_t* dst, unsigned bytes = stride) : out(dst), step(bytes) {}

    void append(const uint8_t* src, unsigned count, uint32_t slot) {
        static_assert(stride == 3 * 16 + 4);
        constexpr unsigned size = sizeof(render::MeshVertex);
        for (unsigned i = 0; i < count; ++i, src += size, out += step) {
            // Unsigned float magnitudes sort by their bits. Preserve
            // non-finite inputs so they cannot pass the fog bound.
#ifdef __ARM_NEON
            if (count - i > 4) __builtin_prefetch(src + 4 * size);
            const auto position = vld1q_u8(src);
            const auto magnitude = vandq_u32(vreinterpretq_u32_u8(position), vdupq_n_u32(0x7fffffff));
            extent = vmaxq_u32(extent, magnitude);
            vst1q_u8(out, position);
            vst1q_u8(out + 16, vld1q_u8(src + 16));
            if (step == compactStride) vst1_u8(out + 32, vld1_u8(src + 32));
            else vst1q_u8(out + 32, vld1q_u8(src + 32));
#else
            std::memcpy(out, src, step - 4);
            for (unsigned n = 0; n < 4; ++n) {
                uint32_t bits;
                std::memcpy(&bits, src + n * 4, 4);
                extent[n] = std::max(extent[n], bits & 0x7fffffffu);
            }
#endif
            uint32_t flags;
            std::memcpy(&flags, src + 48, 4);
            flags |= slot << render::meshTransformShift;
            if (step == compactStride) flags &= 0xffff;
            std::memcpy(out + step - 4, &flags, 4);
        }
    }

    void writeExtent(std::array<float, 4>& dst) const {
#ifdef __ARM_NEON
        vst1q_f32(dst.data(), vreinterpretq_f32_u32(extent));
#else
        std::memcpy(dst.data(), extent, sizeof extent);
#endif
    }

    // MeshStore validated each index and the combined short-index limit.
    void batch(std::span<const render::RigidMeshPart> parts, uint16_t* indices) {
        unsigned base = 0, slot = 0;
        for (const auto& part : parts) {
            append(reinterpret_cast<const uint8_t*>(part.vertices.data()), part.vertices.size(), slot++);
            for (auto i : part.indices) *indices++ = uint16_t(base + i);
            base += part.vertices.size();
        }
    }

private:
    uint8_t* out;
    unsigned step;
#ifdef __ARM_NEON
    uint32x4_t extent = vdupq_n_u32(0);
#else
    uint32_t extent[4]{};
#endif
};

}  // namespace fsw::gxm
