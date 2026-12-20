#pragma once
// Co-op voice chat's microphone and loudspeaker on the Vita (vita_voice.cpp); the same calls as voice_io.h, with the
// playback added to the game's 16-bit output block. No push-to-talk key on the handheld: open mic only.
#include <cstddef>
#include <cstdint>

namespace fsw::vita::voice {
bool openCapture();
void closeCapture();
size_t readCapture(float* out, size_t max);  // 48 kHz mono samples captured since the last read
void play(const float* mono, size_t n);
void mix(int16_t* stereo, int frames);
}  // namespace fsw::vita::voice
