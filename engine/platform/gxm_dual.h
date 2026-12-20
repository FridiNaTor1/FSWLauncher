#pragma once

#include "render/display_list.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <span>

namespace fsw::gxm {

// The perspective column of SetPerspective (0x3c8c58) sends
// view Z straight to clip W. The prelit shader can reuse it for fog.
inline bool clipFogDepth = true;
inline bool PerspectiveDepth(const render::MeshUniforms& u) {
    return u.proj[0][3] == 0 && u.proj[1][3] == 0 && u.proj[2][3] == 1 && u.proj[3][3] == 0;
}

inline bool compactPalette = true;

// dual.vp takes UVs directly and only evaluates the first directional
// light. LightManager::Upload clears the other lanes when dirCount <= 1.
// The batch may mix additive and modulated vertex colour.
inline bool SimpleDual(const render::DisplayList::MeshBinding& u, bool palette = false) {
    using namespace render;
    if (u.mode[0] != kMeshDual || (u.mode[2] & ~kMeshAdditive) != (kMeshFog | (palette ? kMeshSkinned : 0)) ||
        u.lights[0] > 1 || u.lights[1] != 0) return false;
    // RenderItem marks the default pair in lights.w. Other producers
    // may also supply identity matrices, including 3D HUD draws.
    if (u.lights[3] == 1) return true;
    const auto identity = [](const float m[][4]) {
        return m[0][0] == 1 && m[0][1] == 0 && m[1][0] == 0 && m[1][1] == 1 &&
               m[2][0] == 0 && m[2][1] == 0;
    };
    return identity(u.source->texMatrix) && identity(u.source->texMatrix2);
}

// The only inputs of dual.vp before the view transform, apart from the
// immutable normals and vertex colours. Match every slot, even when the
// visible slice of a resident batch changes between frames.
struct DualLight {
    std::array<float, 3> ambient, axis, colour;
    std::array<float, 4> material;
    bool directional, additive, shareSecond;

    explicit DualLight(const render::DisplayList::MeshBinding& b)
        : directional(b.lights[0] != 0), additive(b.mode[2] & render::kMeshAdditive) {
        const auto& u = *b.source;
        for (int i = 0; i < 3; ++i) {
            ambient[i] = u.ambient[i];
            axis[i] = directional ? u.dirAxis[i][0] : 0;
            colour[i] = directional ? u.dirColour[0][i] : 0;
        }
        std::copy_n(u.material, 4, material.begin());
        shareSecond = canShareSecondLayer();
    }

    bool operator==(const DualLight&) const = default;

    // Compare directly to the uniform source. Building a key per visible
    // slot on Cortex-A9 copies all thirteen floats to the stack first.
    bool matches(const render::DisplayList::MeshBinding& b) const {
        if (directional != (b.lights[0] != 0) || additive != bool(b.mode[2] & render::kMeshAdditive))
            return false;
        const auto& u = *b.source;
        // Fixed-size memcmp still calls out to the C library on ARM.
        // A signed-zero difference can only send a draw to dual.vp.
        const auto bits = [](float v) { return std::bit_cast<uint32_t>(v); };
        const auto sameRGB = [&](const auto& cached, const float* current) {
            return bits(cached[0]) == bits(current[0]) && bits(cached[1]) == bits(current[1]) &&
                   bits(cached[2]) == bits(current[2]);
        };
        if (!sameRGB(material, u.material) || bits(material[3]) != bits(u.material[3]) ||
            !sameRGB(ambient, u.ambient)) return false;
        if (directional && (!sameRGB(colour, u.dirColour[0]) ||
                            bits(axis[0]) != bits(u.dirAxis[0][0]) ||
                            bits(axis[1]) != bits(u.dirAxis[1][0]) ||
                            bits(axis[2]) != bits(u.dirAxis[2][0]))) return false;
        return b.mode[1] == 0 || (b.mode[1] == 1 && shareSecond);
    }

    // Layer one wraps instead of saturating. Modulation by a light at
    // most one bounds each input to the material multiply by 255.
    // dual.vp clamps directional light, but ambient alone is unclamped.
    bool canShareSecondLayer() const {
        if (additive) return false;
        for (float v : material) if (!(v >= 0 && 255.f * v < 256.f)) return false;
        if (!directional)
            for (float v : ambient) if (!(v >= 0 && v <= 1)) return false;
        return true;
    }

    bool shade(const float* normal, const uint8_t* src, uint8_t* dst) const {
        const float d = directional ? std::max(axis[0] * normal[0] + axis[1] * normal[1] +
                                               axis[2] * normal[2], 0.f) : 0;
        for (unsigned i = 0; i < 4; ++i) {
            float v = src[i];
            if (i < 3) {
                float light = ambient[i];
                if (directional) light = std::min(light + colour[i] * d, 1.f);
                v = additive ? v + light * 128 : v * light;
            }
            v *= material[i];
            if (!(v >= 0)) return false;
            dst[i] = uint8_t(std::min(v, 255.f));
        }
        return true;
    }
};

// meshKey has already checked SimpleDual for all the submitted slots.
inline bool MatchesDualLights(std::span<const DualLight> slots,
                              std::span<const render::DisplayList::MeshBinding> rows) {
    if (rows.empty()) return false;
    const unsigned base = rows.front().lights[2];
    if (base > slots.size() || rows.size() > slots.size() - base) return false;
    for (size_t j = 0; j < rows.size(); ++j)
        if (!slots[base + j].matches(rows[j])) return false;
    return true;
}

// A second instance of a complete resident batch can have a different
// model-space sun direction. Keep transient fades out of the cache.
inline bool SameDualMaterial(const DualLight& first, const DualLight& next) {
    return first.material == next.material && first.ambient == next.ambient &&
           first.directional == next.directional && first.additive == next.additive &&
           first.colour == next.colour;
}

// Write one complete colour stream in the original transform order.
inline bool ShadeDualBatch(std::span<const render::RigidMeshPart> parts,
                           std::span<const DualLight> keys, std::span<uint8_t> output) {
    if (parts.size() != keys.size() || parts.empty()) return false;
    for (size_t i = 0; i < parts.size(); ++i) {
        const auto& part = parts[i];
        if (part.colours.size() != part.vertices.size() || part.colours.size_bytes() > output.size()) return false;
        for (size_t j = 0; j < part.vertices.size(); ++j) {
            const auto* src = reinterpret_cast<const uint8_t*>(&part.colours[j]);
            if (part.vertices[j].flags >> 8 ||
                !keys[i].shade(part.vertices[j].normal, src, output.data() + j * 4)) return false;
        }
        output = output.subspan(part.colours.size_bytes());
    }
    return output.empty();
}

// The fog byte is floor(clamp(viewZ * scale + offset, 0, 255)).
// Bound the nearest vertex of this slot by the support of the entire
// batch along view Z. Round towards the camera with room for both
// dot products and the multiply-add. Require a nonpositive result,
// leaving the whole interval (0, 1) to the regular vertex program.
inline bool FullyFogged(const render::MeshUniforms& u, const std::array<float, 4>& extent) {
    const float z = u.modelView[3][2], scale = u.frame[2], offset = u.frame[3];
    if (!(scale < 0 && z * scale + offset <= 0)) return false;
    const float radius = std::abs(u.modelView[0][2]) * extent[0] +
                         std::abs(u.modelView[1][2]) * extent[1] +
                         std::abs(u.modelView[2][2]) * extent[2];
    const float margin = (std::abs(z) + radius) * (16 * std::numeric_limits<float>::epsilon());
    const float upper = (z - radius - margin) * scale + offset;
    return std::isfinite(upper) && upper <= 0;
}

}  // namespace fsw::gxm
