#pragma once
#include "install.h"
#include "platform/vita_pack.h"
#include <string>
#include <vector>
namespace fsw::render { struct TextureImage; }
namespace fsw { struct VideoEntry; }
namespace fsw::pc { class Pak; }
#include <span>

namespace fsw::vita {
install::Result vpk(const std::filesystem::path& output, const std::filesystem::path& local, const std::string& url,
                    std::string expected, const install::ProgressFn& report = {});
install::Result prepare(const std::filesystem::path& source, const std::filesystem::path& output,
                        const install::ProgressFn& report = {});

// The owner's edits and mods (notes/ASSETS.md section 3): `install`'s asset overrides (assets/overrides.fswi and its
// override-*.fswp) re-written into `root`/assets with stored chunks only (the Vita runtime has no zlib). True with
// nothing written when the install has no overrides; false with `error` on a read or write failure.
bool overrides(const std::filesystem::path& install, const std::filesystem::path& root, std::string* error = nullptr,
               std::vector<std::string>* movies = nullptr);
// The install's language packages (engine/assets/languages.h, notes/ASSETS.md section 9): every logical file under
// Languages/ (language.ini, tables kept from another release) re-written into `root`/assets/index.fswi + lang-*.fswp
// with stored chunks; the Vita mounts them over its plain files. The languages' own movies (Languages/<F>/Movies/...)
// are written as plain files under `root` instead, listed in `movies` for the movie conversion (the Vita plays them as
// the desktop does, by the language's language.ini). Plain installs get release descriptors and the project's Russian package.
bool languages(const std::filesystem::path& install, const std::filesystem::path& root, std::string* error = nullptr,
               std::vector<std::string>* movies = nullptr);
// Project the baked RGB of a PC lightmap onto its level's sun colour.
bool sunMask(render::TextureImage& image, const float* sun);
bool writeHandheldScene(const pc::Pak& pak, std::ostream& geometry, std::ostream& textures,
                        const std::function<bool()>& progress = {});
bool writeTexture(std::ostream& output, unsigned index, const render::TextureImage& image);
// A PC / Xbox level pak on the Vita (vita_pc.cpp): which textures its cache vita/pc/<pak stem>.gxm holds and how,
// within `budget` bytes of texture memory per pak (planPcTextures drops top levels of the largest block textures
// only when the pak is over it).
struct PcTexturePlan {
    enum Kind { None, Blocks, Linear, SunMask };
    struct Entry {
        Kind kind = None;
        uint32_t packed = 0, dropped = 0;
        bool topOnly = false;
        uint64_t bytes = 0;
    };
    std::vector<Entry> entries;  // by texture index
    uint64_t total = 0, full = 0;  // bytes in the cache; without dropped levels
    unsigned droppedLevels = 0;
};
// The texture budget of one level pak (notes/VITA.md "PC and Xbox levels").
inline constexpr uint64_t kPcTextureBudget = 48ull << 20;
PcTexturePlan planPcTextures(const pc::Pak& pak, uint64_t budget = kPcTextureBudget);
bool writePcTextures(const pc::Pak& pak, const PcTexturePlan& plan, std::ostream& out,
                     const std::function<bool()>& progress = {});
// The pak without the texels the cache holds (texture records of cached textures get offset ~0, vertex buffers and
// volumes move down); empty when something else in the texture block lies in those texels.
std::vector<uint8_t> stripPcPak(std::span<const uint8_t> file, const pc::Pak& pak, const PcTexturePlan& plan);
// Every level pak's GXM cache in the prepared folder `root` (vita/textures for disc paks, vita/pc + the stripped pak
// for PC / Xbox ones).
bool textures(const std::filesystem::path& root, const std::function<bool(std::string)>& progress);
bool panels(const std::filesystem::path& root, const std::filesystem::path& archive,
            const std::function<bool()>& progress);
bool movie(const std::filesystem::path& path, bool pss, const std::function<bool()>& progress);
bool pcMovies(const std::filesystem::path& root, const std::vector<std::string>& names,
              const std::function<bool(const std::string&)>& progress);
// The video table's in-game movies with an IPU stream of their own (not the panel reel), and their AVC conversion
// into `root`/vita/video (platform/vita_formats.h ipuMoviePath) from the archive `archive` (MMIVIDEF.BLT).
std::vector<const VideoEntry*> ipuMovieEntries();
// Fixed quantiser of the in-game movies' pictures (visually the same as the IPU frames at their 512 x 384 / 640 x 480).
inline constexpr int kIpuMovieQp = 21;
bool ipuMovies(const std::filesystem::path& root, const std::filesystem::path& archive,
               const std::function<bool(const std::string&)>& progress);
}
