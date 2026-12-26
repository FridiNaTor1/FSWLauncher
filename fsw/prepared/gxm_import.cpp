#include "prepared/gxm_import.h"
#include "import/pc/handheld.h"

namespace fsw::prepared {
namespace {
// Only volume maps stay exclusively in the pak. Texels containing
// interleaved rotation keys still need a record for the GPU.
bool covers(const pc::Pak& pak, std::span<const Entry> images) {
    for (uint32_t i = 0; i < pak.count(pc::Pak::Texture); ++i) {
        if (!images.empty() && images.front().key == i) {
            images = images.subspan(1);
            continue;
        }
        pc::Pak::Volume volume;
        if (!pak.readVolume(i, volume)) return false;
    }
    return images.empty();
}
}  // namespace

bool GxmImport::open(std::istream& file, Source source, const PakView& pak, bool converted) {
    done = false;
    left = 0;
    chapter = nullptr;
    const auto* direct = pak.Pc();
    const auto count = uint32_t(pak.TextureCount());
    if (converted && (!direct || !direct->count(pc::Pak::Descriptor))) return false;
    if (!level.open(file, source, count, converted)) return false;
    const auto images = level.textures();
    if (direct ? !covers(*direct, images) : images.size() != count) return false;
    left = images.size();
    if (converted) chapter = direct;
    return true;
}

bool GxmImport::next(vita::Texture& info, Buffer& bytes, unsigned limit, bool keepSwizzled,
                     bool particleMips, ImageRef* ref) {
    if (ref) *ref = {};
    if (!left || !level.texture(level.textures().size() - left, info, bytes, limit,
                                keepSwizzled, particleMips, ref)) return false;
    --left;
    if (!left && !chapter) done = level.complete();
    return true;
}

ScenePakResult GxmImport::buildScene(scene::Scene& scene, bool withTextures,
                                     std::vector<game::LevelOccluder>* boxes) {
    ScenePakResult result;
    if (chapter && !left) {
        pc::handheld::Reader meshes(level.geometry);
        result = pc::buildScene(*chapter, scene, withTextures, false, &meshes, boxes);
        chapter = nullptr;
        // The mesh reader checks EOF. A failed checksum in an extra
        // chunk can also produce EOF at the exact end of a valid scene.
        if (result.ok && level.complete()) {
            done = true;
            return result;
        }
    }
    result.ok = false;
    result.error = "damaged handheld geometry: prepare the data again in the launcher";
    return result;
}
}  // namespace fsw::prepared
