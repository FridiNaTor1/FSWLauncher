#pragma once
// The PS2 importer for sound: SPU ADPCM ("VAG") data of the BOLT archives (BOLT/FSWAUDIO.BLT, BOLT/MMIVIDEF.BLT)
// into the engine's neutral sound structures (engine/audio/sound_data.h). The runtime mixer never sees ADPCM, SPU
// blocks or archive offsets; a PC / Xbox importer would produce the same SoundData / StreamSource from its formats.
//
// Loaded sounds (AudioSample members, MMI::InitAudioSample 0x3e8998): the original copies the ADPCM blocks into SPU
// memory and the SPU decodes them while the voice plays, following the blocks' flag bytes (bit 0 loop end, bit 1
// repeat, bit 2 loop start). Each voice decodes blocks on demand (SpuAdpcm, engine/media/vag.h) up to the first block
// with the end flag; the loop start is the last block with the start flag at or before it, and the loop part is
// decoded a second time with the decoder state the first pass ended with (the SPU decodes on across the jump).
// FSW's 274 AudioSample members are all mono VAGp at 12000 Hz with the start flag on the first block and end +
// repeat on the last (checked by sound_tests --data).
// Layout (InitAudioSample): mono `size` bytes at the data offset; stereo halves (VAGs) left `size / 2` bytes at the
// data offset, right `size / 2` bytes 16 bytes after the left half's end.
//
// Streams (AudioStream members and CreateAudioStreamInfoForBOLTMember infos, played by MMI::ProcessVoices): mono
// data from the data offset for `size` bytes; interleaved stereo (VAGi) blocks of `interleave` bytes alternating
// left / right, `size / 2` bytes per channel. The driver ends an interleaved stream inside its last block at the
// "MIB end offset" the EE sends (SOUND_SetMIBEndOffset = (size / 2) % interleave, or a whole block), i.e. after
// exactly `size / 2` bytes per channel (MultiStream SetStreamParent 0xe34c, SetMIBEndOffset 0x152b0,
// SOUND_FindEndOfData 0x1a98). Stream data plays block after block regardless of the blocks' flag bytes (the
// driver writes its own buffer flags).
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>

#include "audio/sound_data.h"
#include "media/vag.h"

namespace fsw::import::ps2 {

// One channel of SPU ADPCM blocks as the SPU plays them (see above). Without an end flag in `size` bytes the
// channel ends after its last block without repeating (never the case in FSW's data).
void DecodeVagChannel(const uint8_t* data, size_t size, audio::SoundChannel* out);

// An AudioSample member's sound (`info` from MMI::ReadMemberVagInfo) from `read` (archive offsets).
using ByteReader = std::function<bool(uint64_t offset, void* dst, size_t size)>;
bool ImportVagSample(const ByteReader& read, const MMI::AudioSampleInfo& info, audio::SoundData* out);
// A mounted sound override replaces the sound (at the original's rate and channel count, its end / loop behaviour
// kept with the loop start scaled to the new length).
bool ImportVagSample(MMI::BOLTLib* lib, const MMI::AudioSampleInfo& info, audio::SoundData* out);

// A stream decoded while it plays.
class VagStreamSource : public audio::StreamSource {
public:
    VagStreamSource(ByteReader read, const MMI::AudioSampleInfo& info);
    int Channels() const override { return m_channels; }
    size_t Read(int16_t* out, size_t frames) override;
    bool Rewind() override;
    bool Failed() const { return m_failed; }

private:
    bool Refill();
    ByteReader m_read;
    MMI::AudioSampleInfo m_info;
    int m_channels = 1;
    uint64_t m_perChannel = 0, m_consumed = 0;
    MMI::SpuAdpcm m_dec[2];
    std::vector<uint8_t> m_raw;
    std::vector<int16_t> m_pcm;
    size_t m_pcmPos = 0;
    bool m_failed = false;
};

// The asset override key of a sample / stream (notes/ASSETS.md section 3): SHA-256 over "FSWVAG1\0", the rate,
// the stereo flag, the size, the interleave and the ADPCM bytes the info covers (a stereo sample's right half
// included). The stream flag is not part of it (InitAudioSample clears it). Cached per archive and offset.
bool SoundKey(MMI::BOLTLib* lib, const MMI::AudioSampleInfo& info, uint8_t key[32]);

// A stream of `lib` (it opens the archive file once more, so the stream does not share the archive's file
// position). Null when the info is not a stream this importer can play or the file does not open.
std::unique_ptr<audio::StreamSource> OpenVagStream(MMI::BOLTLib* lib, const MMI::AudioSampleInfo& info);

// The decoded size (frames per channel) of `bytes` of SPU ADPCM: 28 samples per 16-byte block.
inline size_t AdpcmFrames(size_t bytes) { return bytes / 16 * 28; }

}  // namespace fsw::import::ps2
