#pragma once
// XACT wave banks (.xwb, "WBND" version 3) and sound banks (.xsb, "SDBK" version 11) of the PC and Xbox versions.
//
// Wave bank: "WBND", 3, 40, 40, then four regions {offset, size}: the bank record (at 40), the entries, their names,
// the wave data. Bank record: u16 1 = a streamed bank, u16 flags (1 names, 2 compact), entry count, name[16], entry
// size, name size, alignment, compact format. An entry is {flags, format, offset, size, loop start, loop size}; a
// compact one a dword {offset in alignment units : 21, bytes the wave stops before the next one : 11}.
// Format: bits 0..1 codec (0 PCM, 1 Xbox IMA ADPCM), 2..4 channels, 5..30 rate, 31 sixteen bits.
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "audio/sound_data.h"
#include "audio/xact_program.h"
#include "import/xbox/bytes.h"

namespace fsw::import::xbox {
inline constexpr uint32_t kWaveBank = 0x444e4257, kSoundBank = 0x4b424453;  // "WBND", "SDBK"
inline constexpr size_t kWaveBankHeader = 80;

inline int WaveChannels(uint32_t format) { return (format >> 2) & 7; }
inline int WaveRate(uint32_t format) { return (format >> 5) & 0x3ffffff; }
// Sample frames in `size` bytes; 0 for a format or a size the games do not use.
size_t WaveFrames(size_t size, uint32_t format);
bool DecodeWave(Bytes data, uint32_t format, audio::SoundData& out);

struct WaveBank {
    struct Entry {
        uint32_t flags = 0, format = 0;
        uint32_t offset = 0, size = 0;  // in the wave data
        uint32_t loopStart = 0, loopSize = 0;
    };
    std::string name;
    uint32_t flags = 0;
    uint32_t dataOffset = 0, dataSize = 0;  // the wave data in the file
    std::vector<Entry> entries;
};
// How many bytes of the file ReadWaveBank wants, from its first kWaveBankHeader bytes; 0: not a wave bank.
size_t WaveBankDirectorySize(Bytes header);
// `file`: at least WaveBankDirectorySize bytes; `length`: the file's size.
bool ReadWaveBank(Bytes file, uint64_t length, WaveBank& out);

struct SoundBank {
    struct Play { uint32_t wave; uint8_t track; unsigned repeats; };
    struct Sound {  // beside Cue::program.sounds, same index
        uint16_t index = 0;  // in the bank; the games key subtitles and lips on it
        int16_t attenuation = 0;
        uint8_t layer = 0, category = 0, flags = 0, priority = 0;
        bool hasDistance = false;
        float distance[4] = {};  // minimum, maximum, ?, factor
        std::vector<Play> plays;
    };
    struct Cue {
        uint32_t crc = 0;
        uint16_t flags = 0;
        xact::Cue program;
        std::vector<Sound> sounds;
    };
    struct Rpc {  // a variable that moves parameters of a sound
        struct Mapping {
            uint16_t track, parameter;
            struct { uint16_t x; int16_t y; } curve[4];
            uint8_t deviations[3];
        };
        std::string variable;
        uint16_t sound = 0;
        uint8_t flags = 0;
        std::vector<Mapping> mappings;
    };
    std::string name;
    std::vector<std::string> waveBanks;
    std::vector<Cue> cues;           // rows in file order; two rows can have the same name
    std::vector<Rpc> rpcs;
    // Events the players only take as time marks: type (XACT: 2 stop, 6 crossfade, 7 low pass, 8 pitch LFO, 9 multi LFO,
    // 10 amplitude envelope, 11 pitch and filter envelope, 13 loop end, 14 marker, 15 null, 17 listener, 18 pan) -> how many
    std::map<int, int> markers;
};
struct SoundBankOptions {
    // The CRC of each cue; empty: of "<bank>::<cue>" with the names in the file.
    Bytes cueCrcs;
    // Xbox: an event's type is the low five bits of its first byte.
    bool packedTypes = false;
    // The player's index of a wave (bank: index in waveBanks); 0: there is none.
    std::function<uint32_t(unsigned bank, unsigned wave)> wave;
};
// The bank's name and the wave banks it plays from (ReadSoundBank's first step, so `wave` can look them up).
bool ReadSoundBankNames(Bytes file, SoundBank& out);
bool ReadSoundBank(Bytes file, const SoundBankOptions& options, SoundBank& out);
}  // namespace fsw::import::xbox
