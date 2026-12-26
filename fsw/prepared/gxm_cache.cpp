#include "prepared/gxm_cache.h"

namespace fsw::prepared {
bool GxmCache::open(const std::filesystem::path& path, GxmFormat format, Source source,
                    const PakView& pak, bool converted) {
    // The default Vita stream buffer issues a memory card call per KiB.
    if (file.is_open()) return false;
    buffer.resize(64 * 1024);
    file.rdbuf()->pubsetbuf(buffer.data(), std::streamsize(buffer.size()));
    file.open(path, std::ios::binary);
    if (!file) return false;
    return format == GxmFormat::Separate || checked.emplace().open(file, source, pak, converted);
}

bool GxmCache::more() {
    return checked ? checked->remaining() != 0 : file.peek() != EOF;
}

bool GxmCache::next(vita::Texture& info, Buffer& bytes, unsigned limit, bool swizzled,
                    bool particles, ImageRef* ref) {
    if (checked) return checked->next(info, bytes, limit, swizzled, particles, ref);
    if (ref) *ref = {uint64_t(file.tellg()), {}};
    return vita::readTexture(file, info, bytes, limit, swizzled, particles);
}

ScenePakResult GxmCache::buildScene(scene::Scene& scene, bool withTextures,
                                    std::vector<game::LevelOccluder>* boxes) {
    if (!checked) return {};
    return checked->buildScene(scene, withTextures, boxes);
}

bool GxmCache::reread(std::istream& input, GxmFormat format, ImageRef ref, uint32_t index,
                      vita::Texture& info, Buffer& bytes, unsigned limit, bool particles) {
    if (format == GxmFormat::Level) return GxmLevel::reread(input, ref, index, info, bytes, limit, particles);
    return input.seekg(std::streamoff(ref.offset)) &&
           vita::readTexture(input, info, bytes, limit, false, particles) && info.index == index;
}
}  // namespace fsw::prepared
