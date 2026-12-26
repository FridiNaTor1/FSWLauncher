#pragma once
#include "install.h"
#include "vita_scene.h"
#include "platform/vita_pack.h"
#include <string>
#include <vector>
namespace fsw { struct VideoEntry; }
namespace fsw::effects { struct ParticleLibrary; }
#include <span>

namespace fsw::vita {
// The two games are applications of their own, each with its package and its data folder (ux0:data/<folder>).
struct Application {
    const char *id, *package, *folder;  // title id, the package's name in the output folder, data/<folder>
};
inline constexpr Application kFsw{"FSWPORT01", "FSW.vpk", "FSW"}, kTh{"FSWPORT02", "FSWTH.vpk", "FSWTH"};
// A game's package into the output folder, downloaded or from a local file; another game's is refused.
install::Result vpk(const Application& game, const std::filesystem::path& output, const std::filesystem::path& local,
                    const std::string& url, std::string expected, const install::ProgressFn& report = {});
// An install of either game: <output>/data/FSW or, by prepareTh, <output>/data/FSWTH
install::Result prepare(const std::filesystem::path& source, const std::filesystem::path& output,
                        const install::ProgressFn& report = {});
// Ten Hammers (vita_th.cpp): <output>/data/FSWTH
install::Result prepareTh(const std::filesystem::path& source, const std::filesystem::path& output,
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
bool writeHandheldScene(const pc::Pak& pak, std::ostream& geometry, std::ostream& textures,
                        const std::function<bool()>& progress = {});
bool writeTexture(std::ostream& output, unsigned index, const render::TextureImage& image);
// A PC / Xbox level pak on the Vita (vita_pc.cpp): which textures its stream vita/pc/<pak stem>.fswl holds and how,
// within `budget` bytes of texture memory per pak (planPcTextures drops top levels of the largest block textures
// only when the pak is over it).
struct PcTexturePlan {
    enum Kind { None, Blocks, Linear, SunMask };
    struct Entry {
        Kind kind = None;
        uint32_t packed = 0, dropped = 0;
        bool topOnly = false, particleMip = false;
        uint64_t bytes = 0;
    };
    std::vector<Entry> entries;  // by texture index
    uint64_t total = 0, full = 0;  // bytes in the cache; without dropped levels
    unsigned droppedLevels = 0;
};
// The texture budget of one level pak (notes/VITA.md "PC and Xbox levels").
inline constexpr uint64_t kPcTextureBudget = 48ull << 20;
PcTexturePlan planPcTextures(const pc::Pak& pak, uint64_t budget = kPcTextureBudget);
// After selecting the scene's materials, mark the authored mip
// for short-lived bursts. The full chain remains on the card.
void planParticleMips(const pc::Pak& pak, const effects::ParticleLibrary& lib, PcTexturePlan& plan);
bool writePcTextures(const pc::Pak& pak, const PcTexturePlan& plan, std::ostream& out,
                     const std::function<bool()>& progress = {});
// True only for a complete duplicate effect graph unreachable
// from the first descriptor of any name in the PC level.
bool hasRepeatedParticleGraph(const pc::Pak& pak);
// The pak without the texels the cache holds (texture records of cached textures get offset ~0, vertex buffers and
// volumes move down). Expose just the first of two identical particle graphs.
// Empty when something else in the texture block lies in those texels.
std::vector<uint8_t> stripPcPak(std::span<const uint8_t> file, const pc::Pak& pak, const PcTexturePlan& plan);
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
