#pragma once
// The sounds of one of the PS2's lists (import/ps2sound.h) made ready by the launcher: the two sound banks, the tables of
// the waves and those that play out of the memory. The rest is read from the list's archive while it plays, as before.
#include <iosfwd>
#include <string>
#include <string_view>

#include "import/ps2sound.h"
#include "prepared/container.h"

namespace fswth::prepared {
inline constexpr uint32_t kSoundRevision = 1;  // counts up with import::ReadPs2Sounds too
// `list`: the whole file; `archive`: the size of the one with the sounds
fsw::prepared::Source identifySounds(import::Bytes list, uint64_t archive);
bool writeSounds(std::ostream& out, fsw::prepared::Source source, const import::Ps2Sounds& sounds);
// `source` null: the list is not there to compare with (the Vita set). `archive`: every wave lies inside of it.
bool readSounds(std::istream& in, const fsw::prepared::Source* source, uint64_t archive, import::Ps2Sounds& out);
}  // namespace fswth::prepared
