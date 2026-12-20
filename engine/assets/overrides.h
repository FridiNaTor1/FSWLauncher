#pragma once
// Asset overrides (notes/ASSETS.md section 3): what an importer asks before it decodes one of the original's assets.
// The key is the SHA-256 of the original encoded asset, so one edit reaches every level that has the same asset.
// Payloads are the importers' own output formats, any size. Nothing is hashed unless an override of that kind is
// mounted (fsw::assets::HasAssets).
#include <cstdint>
#include <memory>
#include <vector>

#include "assets/format.h"

namespace fsw::assets {

// A texture's replacement as native RGBA levels (R | G << 8 | B << 16 | A << 24, alpha 128 = opaque, as the
// importers' decoded textures): `levels` levels (at least 1) halved from the override's own size, box filtered.
struct TextureLevels {
    int width = 0, height = 0;
    std::vector<std::vector<uint32_t>> levels;
};
bool FindTextureOverride(const uint8_t key[32], int levels, TextureLevels* out);

// A sound's replacement: signed 16-bit PCM, interleaved when stereo.
struct SoundPcm {
    int rate = 0, channels = 0;
    std::vector<int16_t> pcm;
};
bool FindSoundOverride(const uint8_t key[32], SoundPcm* out);

// The override's PCM as `channels` (1 or 2) interleaved channels at `rate` Hz (linear interpolation; mono <-> stereo
// by averaging / doubling), for importers whose voices keep the original's rate and channel count.
std::vector<int16_t> ConvertPcm(const SoundPcm& in, int rate, int channels);

// A replaced memory file of a level pak (kMemFileOverride): the bytes stay valid for the process (shared).
std::shared_ptr<const std::vector<uint8_t>> FindMemFileOverride(const uint8_t key[32]);

// The key of a memory file: SHA-256 over "FSWMEM1\0", the name's CRC (CalcLowerCRC, little endian) and the bytes.
void MemFileKey(uint32_t crc, const uint8_t* data, size_t size, uint8_t key[32]);
// Points `data` / `size` at a mounted override of that memory file (true), else leaves them.
bool ReplaceMemFile(uint32_t crc, const uint8_t** data, size_t* size);

// Payload writers (rebuild).
std::vector<uint8_t> TexturePayload(int width, int height, const uint8_t* rgba8);  // PNG-style alpha (255 = opaque)
std::vector<uint8_t> SoundPayload(int rate, int channels, const std::vector<int16_t>& pcm);

// SHA-256 of a byte range (the key helpers of the importers).
void Sha256Of(const void* data, size_t size, uint8_t out[32]);

}  // namespace fsw::assets
