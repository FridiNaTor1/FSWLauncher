#pragma once
// The PlayStation 2's sounds as the banks of the other versions. The disc has one list of cues for the menus and one per
// chapter (engine/import/ps2/mma.h, in FSW.BLT: "FSW2ASHL.mma", "FSW2ACH1.mma"..) and their sounds in an archive of the
// same name (BOLT/FSW2ACH1.BLT). The cues have the names and the loudness of the Xbox's; what a list says:
//   Variant::unused           the priority, 0: the highest
//   Variant::value / 4096     the roll-off over the distance
//   Sample::priority          how often it is chosen among the sounds of its track
// Two sound banks come out, the spoken lines ("speech") and the rest, and two wave banks: what plays out of the memory
// and what is read from the archive while it plays.
#include <cstdint>
#include <string>
#include <vector>

#include "bolt/bolt.h"
#include "import/xbox/bytes.h"

namespace fswth::import {
using fsw::import::xbox::Bytes;
struct Ps2Wave {
    uint32_t rate = 0, offset = 0, size = 0;  // of all channels, in `memory` or in the archive
    uint32_t interleave = 0;                  // bytes of a channel at a time; 0: one channel
};
struct Ps2Sounds {
    static constexpr const char *MEMORY = "ps2-mem", *STREAM = "ps2-stream";  // the wave banks' names
    std::vector<uint8_t> speech, sounds;  // XACT sound banks
    std::vector<Ps2Wave> memoryWaves, streamWaves;
    std::vector<uint8_t> memory;
};
extern uint32_t g_TestSpeechRate;  // only for the tests: that of all spoken lines, so that they have other lengths, as in another language
bool ReadPs2Sounds(Bytes list, MMI::BOLTLib* archive, Ps2Sounds& out, std::string* error = nullptr);
}  // namespace fswth::import
