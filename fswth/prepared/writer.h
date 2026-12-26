#pragma once
// Makes a prepared level out of a pak of any copy of the game (the launcher, and the tests).
#include <array>
#include <iosfwd>
#include <string>

#include "level.h"

namespace fswth::prepared {
// A row of what the textures of a level take, for the budget and to compare copies
struct TextureUse {
    const char* role;
    unsigned count = 0;
    uint64_t texels = 0, bytes = 0;
};
struct Report {
    Sizes sizes;
    std::vector<TextureUse> textures;
    unsigned normalMaps = 0;   // so many materials have only the mean of theirs
    unsigned unpacked = 0;     // streams that keep floats
};

// What a level of the Vita set may take (notes/PACK_FORMAT.md).
inline constexpr uint32_t kVitaVideo = 45u << 20, kVitaBlock = 60u << 20;

struct Options {
    Target target = Target::Desktop;
    std::string level;                       // the name of the pak without its ending
    std::array<import::Bytes, 2> scenes{};   // the files of the level's scenes and of the common ones, empty: none
};
// `pak` with its shared textures; it is used up. False with `error`: not written.
bool writeLevel(std::ostream& out, import::WldPak& pak, fsw::prepared::Source source, const Options& options, Report* report = nullptr,
                std::string* error = nullptr);
}  // namespace fswth::prepared
