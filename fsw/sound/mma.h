#pragma once
// The sound banks: Bolt/<bank>.mma in FSW.BLT ("MMA1"), read whole by CSoundEngine::LoadMMASoundBanks 0x164510 and
// searched by CSoundEngine::mmiaPlay2 0x1627d0. Little-endian 32-bit words:
//   +0x00 "MMA1", +0x04 cue count, +0x08 data offset, +0x0c count x {cue CRC, record offset}, sorted by CRC.
//   A cue's record starts at word (record offset + data offset) >> 2:
//     w0 the cue CRC, w1 V = number of variants (mmiaGetSuitableCue picks one when V > 1),
//     per variant 6 words from w2: attenuation (signed; volume = 1 - |atten| * 0.0002, +600 when the flags have 2),
//       a word the player does not read, two 3D distances (CBOLTSoundSource +0x264 / +0x268), a value / 4096
//       (+0x26c), the cue flags (CBOLTSoundSource +0xec: 1 track from a parameter, 2 interactive, 4 3D, 8 effects,
//       0x10 music, 0x20 speech, 0x40 interface, 0x80..0x2000 effect sub-levels);
//     V == 1: w8 = N samples; V > 1: V sample counts after the variants (the chosen variant's samples follow those
//       of the variants before it, in each of the three lists);
//     then N member words (low 24 bits a FSWAUDIO.BLT member id, the high byte a priority the player does not read),
//     N words: byte 0 loop count (0xff endless), byte 1 track, high 16 bits a sound index,
//     N words: byte 0 sound flags (1 stream, 2 loop, 4 stereo, 8 / 0x10 / 0x20 stream rate 12000 / 24000 / 48000),
//       bits 8.. the length in 1/4096 s.
// Two records are not usable as stored: effects.mma 0xb80ccdc4 is 12 bytes with a count of 100000 (the game never
// plays it: mmiaGoodToPlay refuses that CRC) and speech.mma's last record overlaps the next by 24 bytes. The reader
// checks every index against the bank's size.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace mma {

struct Sample {
    uint32_t member = 0;    // BOLT id in FSWAUDIO.BLT
    uint8_t priority = 0;   // high byte of the member word
    uint8_t loops = 0;      // 0xff endless
    uint8_t track = 0;
    uint16_t soundIndex = 0;
    uint8_t flags = 0;      // kStream / kLoop / kStereo / rate bits
    float length = 0;       // seconds (stored / 4096)
};
enum : uint8_t { kStream = 1, kLoop = 2, kStereo = 4, kRate12k = 8, kRate24k = 0x10, kRate48k = 0x20 };
// The stream rate of a sample's flags as mmiaUpdateBOLTSoundSource 0x1600c0 picks it (12000 unless 0x10 / 0x20;
// 8 checked first).
int StreamRate(uint8_t flags);

struct Variant {
    int32_t atten = 0;
    int32_t unused = 0;
    int32_t dist0 = 0, dist1 = 0;
    int32_t value = 0;      // / 4096
    uint32_t flags = 0;
    std::vector<Sample> samples;
};

struct Cue {
    uint32_t crc = 0;
    std::vector<Variant> variants;
};

class Bank {
public:
    bool Parse(const uint8_t* data, size_t size, std::string* error = nullptr);
    uint32_t Count() const { return m_count; }
    uint32_t CueCRC(uint32_t i) const { return Word(3 + 2 * i); }
    // The record of `crc` with mmiaPlay2's own search (a halving step from the middle, at most 8 steps of 1): its
    // first word index, or -1.
    long Find(uint32_t crc) const;
    // Reads cue `i` (directory order) / the record at word `at`; false when it runs past the bank.
    bool ReadCue(uint32_t i, Cue* out) const;
    bool ReadRecord(long at, Cue* out) const;
    // Word access with bounds (0 past the end), for the player.
    uint32_t Word(size_t i) const { return i < m_words.size() ? m_words[i] : 0; }
    size_t Words() const { return m_words.size(); }
    long RecordOf(uint32_t i) const;

private:
    std::vector<uint32_t> m_words;
    uint32_t m_count = 0, m_dataOffset = 0;
};

}  // namespace mma
