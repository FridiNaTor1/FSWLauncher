#pragma once
// PS2 SPU ADPCM ("VAG") audio as Bolt3d stores it: AudioStream / AudioSample members of the BOLT archives
// (BOLT/MMIVIDEF.BLT, BOLT/FSWAUDIO.BLT) and the SShd/SSbd audio of PSS movies.
//
// Ported from SLES_531.14: MMI::ReadCurMemberVAGheader 0x3e8520 (the header forms), MMI::InitAudioStream 0x3e87b0,
// MMI::CreateAudioStreamInfoForBOLTMember 0x3e8860 (what the IPU movies use for their sound: CVideoObject::Update
// 0x1ecbe8 calls it with rate 24000 and flags 4 once the movie shows frame 1, then plays it with
// MMI::PlaySampleWithFlagsVolumeRatePriChain at 24000 Hz, effects volume, priority 100).
// The SPU's ADPCM decoding (16-byte blocks of 28 samples: shift/filter byte, flag byte, 14 bytes of 4-bit samples,
// prediction filters 0..4) is written from the SPU's documented behaviour.
//
// Header forms (big endian fields after a 4-character magic, 0x30 bytes read):
//   "VAGp" mono, data at +0x40 (after the header and the first, silent 16-byte block), size = data size - 16
//   "VAGs" stereo halves (status 4), data at +0x40, size = (data size - 16) * 2
//   "VAGm" (status 2), data at +0x800
//   "VAGi" interleaved stereo (status 6): +0x08 (little endian) = the interleave block per channel, which must be
//          a non-zero multiple of 16 below 1 MB and a quarter of MMI::BOLTStreamBufferSize (0x8000, so 0x2000);
//          data at +0x800, size = data size per channel * 2. Blocks alternate left, right.
// +0x0c data size (per channel), +0x10 sample rate (the low 16 bits are kept), +0x20 a name.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "bolt/bolt.h"

namespace MMI {

// One SPU voice's ADPCM decoder state.
struct SpuAdpcm {
    int s1 = 0, s2 = 0;  // the previous two output samples
    // Decodes one 16-byte block into 28 samples; returns the block's flag byte (bit 0 loop end, bit 1 loop repeat,
    // bit 2 loop start).
    uint8_t DecodeBlock(const uint8_t block[16], int16_t out[28]);
};

enum : uint16_t {
    kAudioStream = 0x2,   // played from the archive while it plays (stream), not loaded into SPU memory
    kAudioStereo = 0x4,   // two channels (with kAudioStream: interleaved blocks)
};

// The 0x1c-byte info block ReadCurMemberVAGheader / CreateAudioStreamInfoForBOLTMember build (MMI::AUDIOSAMPLE).
struct AudioSampleInfo {
    uint16_t flags = 0;        // +0x00: kAudioStream / kAudioStereo
    uint16_t rate = 0;         // +0x02: sample rate (Hz)
    uint32_t dataOffset = 0;   // +0x04: archive offset of the first ADPCM block
    uint32_t size = 0;         // +0x08: ADPCM bytes (both channels)
    uint32_t interleave = 0;   // +0x0c: bytes per channel block (stereo streams), else 0
    std::string magic;         // "VAGp", "VAGi", ...
    std::string name;          // the header's name field
};

// MMI::ReadCurMemberVAGheader for a member whose bytes start at archive offset `memberOffset` (`head` = its first
// 0x30 bytes). `streamBufferSize` = MMI::BOLTStreamBufferSize (0x8000). False for a header the game rejects.
bool ParseVagHeader(const uint8_t head[0x30], uint32_t memberOffset, uint32_t streamBufferSize, AudioSampleInfo* out);

// MMI::InitAudioStream / the loader of AudioSample members, for a member of `lib`: reads its header.
bool ReadMemberVagInfo(BOLTLib* lib, uint32_t id, AudioSampleInfo* out);

// MMI::CreateAudioStreamInfoForBOLTMember(lib, id, info, rate, flags): the stream info the movie code builds without
// reading the header: data from +0x800, size = member size - 0x800, interleave = BOLTStreamBufferSize / 4, rate
// as given; flags & 4 = stereo, the size then corrected for the last, partial block pair.
bool CreateAudioStreamInfoForBOLTMember(BOLTLib* lib, uint32_t id, int rate, int flags, AudioSampleInfo* out,
                                        uint32_t streamBufferSize = 0x8000);

// Decodes a stream / sample described by `info` from `lib`'s file to signed 16-bit PCM (interleaved when stereo).
// Mono samples stop after the block with the loop-end flag (the voice's key-off point) or at `size`; streams play
// their whole size. False on a read error.
bool DecodeAudioSample(BOLTLib* lib, const AudioSampleInfo& info, std::vector<int16_t>* pcm, int* channels);

// Incremental decoder for playing a stream: Read() returns up to `frames` frames (interleaved for stereo), 0 at the
// end.
class AudioStreamDecoder {
public:
    bool Open(BOLTLib* lib, const AudioSampleInfo& info);
    int Channels() const { return (m_info.flags & kAudioStereo) ? 2 : 1; }
    int Rate() const { return m_info.rate; }
    size_t Read(int16_t* out, size_t frames);
    bool AtEnd() const { return m_done; }

private:
    bool Refill();
    BOLTLib* m_lib = nullptr;
    AudioSampleInfo m_info;
    SpuAdpcm m_ch[2];
    uint64_t m_consumed = 0;   // ADPCM bytes per channel decoded so far
    uint64_t m_perChannel = 0;
    std::vector<uint8_t> m_raw;
    std::vector<int16_t> m_pcm;  // decoded, not yet returned (interleaved)
    size_t m_pcmPos = 0;
    bool m_done = true;
};

// Decodes `size` bytes of mono ADPCM blocks (stopping at a loop-end flag when `stopAtEnd`).
void DecodeAdpcmMono(const uint8_t* data, size_t size, bool stopAtEnd, std::vector<int16_t>* pcm);

}  // namespace MMI
