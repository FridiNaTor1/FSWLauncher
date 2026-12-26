#pragma once

#include "prepared/gxm_import.h"

#include <filesystem>
#include <fstream>
#include <optional>

namespace fsw::prepared {
// Select once from the verified inventory. A stale file beside the
// selected export must never change the reader used for that level.
enum class GxmFormat { Separate, Level };
inline GxmFormat gxmFormat = GxmFormat::Separate;
inline const char* extension(GxmFormat format) {
    return format == GxmFormat::Level ? ".fswl" : ".gxm";
}

// Keep the file open between the texture pass and the converted scene.
// The file buffer has to outlive both the stream and its borrowed reader.
class GxmCache {
public:
    bool open(const std::filesystem::path& path, GxmFormat format, Source source,
              const PakView& pak, bool converted);
    bool more();
    bool next(vita::Texture& info, Buffer& bytes, unsigned limit, bool swizzled,
              bool particles, ImageRef* ref = nullptr);
    bool complete() const { return checked ? checked->complete() : file.eof() && !file.bad(); }
    ScenePakResult buildScene(scene::Scene& scene, bool withTextures, std::vector<game::LevelOccluder>* boxes);
    static bool reread(std::istream& input, GxmFormat format, ImageRef ref, uint32_t index,
                       vita::Texture& info, Buffer& bytes, unsigned limit, bool particles);

private:
    std::vector<char> buffer;
    std::ifstream file;
    std::optional<GxmImport> checked;
};
}  // namespace fsw::prepared
