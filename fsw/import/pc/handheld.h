#pragma once
// The second graphics stream in a Vita pack. The level pak is still the
// authority for all objects, skeletons, light trees, animation and audio.
// Stream order is materials, omitted bodies, Xbox draw boxes, then the primitives in
// buildScene. One geometry can have many different baked colour streams.
#include "scene/mesh_data.h"
#include "scene/shadow_volume.h"
#include <bit>
#include <cmath>
#include <istream>

namespace fsw::pc {
class Pak;
namespace handheld {
inline bool enabled = false;  // set once at Vita startup, before the first load
inline bool preparedShadows = true;
inline bool gpuExtrusion = false;  // only with the GXM program loaded
inline bool bodyMaterials = true;
inline bool xboxOcclusion = true;
inline constexpr char folder[] = "vita/ps2look";

inline constexpr unsigned maxDrawBoxes = 120;
struct DrawBox {
    float x, z, top, halfX, halfZ;
};
static_assert(sizeof(DrawBox) == 20);

struct Header {
    uint32_t magic = 0x374d5346, materials = 0, descriptors = 0, meshes = 0;
};
enum Material : uint8_t { Standard, Environment, Lightmap, EnvironmentLightmap };

// The two-bit UV selectors in the source descriptor choose a scale and
// bias (0x104647c0). The Xbox position selector chooses a power of two.
// Code zero stores full floats for sets without an exact short encoding.
struct Coordinates {
    float scale = 0, bias = 0;
    bool positionPair = false;
    static Coordinates uv(unsigned code) {
        switch (code) {
        case 1: return {1, 0};
        case 2: return {32.f / 65535, 16.f / 65535};
        case 3: return {1.f / 65535, 32768.f / 65535};
        default: return {};
        }
    }
    static Coordinates position(unsigned code) {
        if (!code || code > 16) return {};
        const float unit = std::ldexp(1.f, int(code) - 6) / 65535.f;
        return {2 * unit, unit, true};
    }
    size_t bytes() const { return scale ? sizeof(int16_t) : sizeof(float); }
    float decode(int16_t value) const {
        // Xbox position expansion rounds once, after the integer addition.
        return positionPair ? (2 * value + 1) * bias : value * scale + bias;
    }

    bool encode(float value, int16_t& result) const {
        if (!scale || !std::isfinite(value)) return false;
        const float candidate = (value - bias) / scale;
        if (candidate < -32769 || candidate > 32768) return false;
        const long rounded = std::lround(candidate);
        if (rounded < INT16_MIN || rounded > INT16_MAX) return false;
        result = int16_t(rounded);
        return std::bit_cast<uint32_t>(decode(result)) == std::bit_cast<uint32_t>(value);
    }
};

struct DrawHeader {
    uint32_t geometry = 0, vertices = 0, indices = 0;
    // New geometry gets the next sequential id. References have no vertex
    // or index payload. An empty record uses the source decoder.
    // Shadow uses geometry for the face count. Each point is float xyz
    // followed by Skin. Faces are triples of u16 point indices. Each
    // triangle corner is one u16 selecting a slot in that face array.
    enum : uint32_t { Skin = 1, SecondUv = 2, MapUv = 4, OneColour = 8, Shadow = 16,
                      HeadShadow = 1u << 16, Extrema = 1u << 17 };
    // Extrema follows the indices of a new rigid geometry.
    // Bits 5..10 hold three two-bit UV codes, 11..15 the position code.
    enum Shift : unsigned { Uv0 = 5, Uv1 = 7, UvMap = 9, Position = 11 };
    uint32_t flags = 0;
    Coordinates uv(Shift shift) const { return Coordinates::uv((flags >> shift) & 3); }
    unsigned positionCode() const { return (flags >> Position) & 31; }
    Coordinates position() const { return Coordinates::position(positionCode()); }
};

// Uncompressed base layout. Each coded set substitutes signed shorts
// for its floats. Additional UVs and skin data follow where present.
struct Vertex {
    float pos[3], uv[2];
    uint8_t normal[3], hasNormal;
};
struct Skin {
    uint8_t bones[3], count, weights[2];
};
static_assert(sizeof(Header) == 16 && sizeof(DrawHeader) == 16 && sizeof(Vertex) == 24 && sizeof(Skin) == 6);

struct Reader {
    explicit Reader(std::istream& input) : file(input) {}
    bool begin(const Pak& pak);
    bool boxTable();
    bool bodyTable(uint32_t meshes);
    bool next(bool palette, size_t bones, std::shared_ptr<const scene::MeshGeometry>& geometry,
              std::shared_ptr<const scene::MeshColours>& colours,
              std::shared_ptr<const scene::ShadowVolumeGeometry>* shadow = nullptr);
    std::istream& file;
    bool extrude = false;
    std::vector<uint8_t> materials;
    std::vector<DrawBox> boxes;
    std::vector<uint32_t> omitted;  // original index count, or zero for a stored mesh
    std::vector<std::shared_ptr<const scene::MeshGeometry>> known;
    std::vector<uint8_t> bytes;
};
}  // namespace handheld
}  // namespace fsw::pc
