#pragma once
// A level made ready by the launcher (FSWL, engine/prepared/container.h): the pak's system block with its clips
// unpacked, read in place, the textures and the meshes as the GPU takes them. Nothing is converted at load, and nothing
// the simulation reads is another than in the pak. notes/PACK_FORMAT.md has the layout.
#include <cstdint>
#include <filesystem>
#include <iosfwd>
#include <memory>
#include <string>
#include <vector>

#include "import/content_number.h"
#include "import/gpu_mesh.h"
#include "import/gpu_texture.h"
#include "import/wld.h"
#include "platform/vita_formats.h"
#include "prepared/container.h"

namespace fswth::prepared {
inline constexpr uint32_t kRevision = 11;
enum class Target : uint32_t { Desktop, Vita };
// The keys of Section::Head: the pak's tables, and what the simulation reads as numbers (content_number.h)
enum HeadPart : uint32_t { kTables, kContent };
// The keys of Section::Geometry
enum GeometryPart : uint32_t { kStreams, kDraws, kVertices, kIndices, kPlaces };

// The texture of a SURFACE. Those of one TEXTURE have the same place.
struct Texture {
    static constexpr uint32_t kAlign = 64;
    enum Store : uint32_t { None, Pixels, Vita };
    uint32_t store = None;
    uint32_t width = 0, height = 0;  // as the game knows it
    uint32_t format = 0;             // _D3DFORMAT of the pak
    uint32_t at = 0, size = 0;       // in the block of texels
    uint32_t gpuWidth = 0, gpuHeight = 0, levels = 0, gpuFormat = 0;  // Pixels: fsw::gpu::TextureInfo
    float mean[2]{};                 // length and alpha as a normal map, for the materials that light by it; 0: is none
    // Vita: what sceGxmTextureInitSwizzled needs. Its lowest alpha counts in 255ths for the blocks too.
    fsw::vita::Texture vita;
};
static_assert(sizeof(Texture) == 112);

// What a level takes, in bytes
struct Sizes {
    uint32_t block = 0;                             // stays: records, texts, sounds, clips
    uint32_t load = 0;                              // only until the level stands
    uint32_t texels = 0, vertices = 0, indices = 0;  // the GPU's
    uint32_t video() const { return texels + vertices + indices; }
    uint32_t all() const { return block + video(); }
};

struct Level {
    Target target = Target::Desktop;
    std::unique_ptr<import::WldPak> pak;  // compact
    std::vector<Texture> textures;        // by SURFACE
    std::vector<uint8_t> texels;
    import::GpuMeshes meshes;

    Sizes sizes() const;
    // False: the surface has no texture.
    bool texture(uint32_t surface, import::GpuTexture& out) const;
};

// Which file a prepared level was made from: the pak's size and first bytes, the size of the shared textures and what
// the makers of both are.
fsw::prepared::Source identify(import::Bytes start, uint64_t size, uint64_t mainTex);
constexpr size_t kStart = 2048;  // so much of `start` counts
// prepared/<name of the pak>.fswl
std::filesystem::path fileName(std::string_view pak);

std::vector<uint8_t> packContent(const import::ContentNumber& content);  // the record of kContent
// `source` null: the original is not there to compare with (the Vita set has none).
bool readLevel(std::istream& in, const fsw::prepared::Source* source, Level& out, std::string* error = nullptr);
bool readSizes(std::istream& in, Sizes& out);
// The numbers of the pak and of its scenes, without the level; false when it has none.
bool readContent(std::istream& in, const fsw::prepared::Source* source, import::ContentNumber& out);
}  // namespace fswth::prepared
