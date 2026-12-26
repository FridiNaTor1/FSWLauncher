#pragma once
// Source-space operations and the compact mesh stream. The caller
// selects a look and encodes the target's texture layout separately.
#include <cstdint>
#include <functional>
#include <iosfwd>
#include <map>
#include <span>
#include <vector>

namespace fsw::pc { class Pak; }
namespace fsw::render { struct TextureImage; }
namespace fsw::scene { struct Primitive; struct ShadowVolumeGeometry; class Scene; }

namespace fsw::vita {
// Project the baked RGB of a PC lightmap onto its level's sun colour.
bool sunMask(render::TextureImage& image, const float* sun);
// Compact the source edition's oriented shadow faces and map its lower
// shadow slot onto the near skeleton when all bindings are identical.
// Return a flag for each rigid shadow slot whose source changed.
std::vector<bool> selectShadowLods(scene::Scene& scene);
void writeDrawBoxes(std::ostream& out, std::span<const uint8_t> bytes);
bool writeHandheldShadow(const scene::ShadowVolumeGeometry& source, std::ostream& out);
// One dictionary per output stream. Feed decoded PC or Xbox
// primitives in order. No LOD substitution or texture conversion.
// Only the PS2 look rescales mode-2 secondary colours.
class MeshStreams {
    std::map<std::vector<uint8_t>, uint32_t> known;
public:
    bool write(std::ostream& out, const scene::Primitive& prim, bool halfSecondary = false,
               bool headShadow = false);
};

// The caller supplies a fresh scene. Substituting shadow models
// changes the corresponding primitives in that scene.
bool writeHandheldGeometry(const pc::Pak& pak, scene::Scene& scene, std::ostream& geometry,
                           const std::function<bool()>& progress = {});
}  // namespace fsw::vita
