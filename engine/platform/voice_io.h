#pragma once
// Co-op voice chat's microphone and loudspeaker side (SDL). The game core
// (fsw/network/voice.h) encodes and sends; this file only moves 48 kHz mono
// float samples. Playback is mixed into the output device's callback.
#include <cstddef>

namespace fsw::audio::voice {
inline constexpr int kSpeakers = 9;  // 0: play
// Asks for the microphone where the system needs a permission (Android's RECORD_AUDIO): called when the player turns
// voice on, never before. False: refused (openCapture then fails until the next request).
bool requestAccess();
bool openCapture();  // the default recording device; false: none
void closeCapture();
size_t readCapture(float* out, size_t max);  // samples captured since the last read
void play(const float* mono, size_t n);      // queued for the output callback
void playFrom(int speaker, const float* mono, size_t n);  // several people: a queue for each, 1 .. kSpeakers - 1
void mix(float* stereo, int frames);         // the output callback adds the queues
bool keyHeld(const char* keyName);           // SDL key name, e.g. "V"
}  // namespace fsw::audio::voice
