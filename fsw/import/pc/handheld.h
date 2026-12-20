#pragma once
// The second graphics stream in a Vita pack. The level pak is still the
// authority for all objects, skeletons, light trees, animation and audio.
// Stream order is the material table, then the mesh/primitive iteration in
// buildScene. One geometry can have many different baked colour streams.
#include "scene/mesh_data.h"
#include <istream>

namespace fsw::pc {
class Pak;
namespace handheld {
inline bool enabled = false;  // set once at Vita startup, before the first load
inline constexpr char folder[] = "vita/ps2look";

struct Header {
    uint32_t magic = 0x314d5346, materials = 0, descriptors = 0, meshes = 0;
};
enum Material : uint8_t { Standard, Environment, Lightmap, EnvironmentLightmap };

struct DrawHeader {
    uint32_t geometry = 0, vertices = 0, indices = 0;
    // New geometry gets the next sequential id. References have no vertex
    // or index payload. Zero vertices and indices denote a native shadow
    // or line descriptor, which always goes through the original decoder.
    enum : uint32_t { Skin = 1, SecondUv = 2, MapUv = 4, OneColour = 8 };
    uint32_t flags = 0;
};

// Position is needed at full precision for world and flight bounds.
// Normals and weights are the exporter's original byte inputs. Only
// streams used by this draw follow (additional UVs, bone data).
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
    bool next(bool palette, size_t bones, std::shared_ptr<const scene::MeshGeometry>& geometry,
              std::shared_ptr<const scene::MeshColours>& colours);
    std::istream& file;
    std::vector<uint8_t> materials;
    std::vector<std::shared_ptr<const scene::MeshGeometry>> known;
    std::vector<uint8_t> bytes;
};
}  // namespace handheld
}  // namespace fsw::pc
