#pragma once
// The audio output device and the mixer entry point. The device pulls 48 kHz stereo float frames from the mixer
// callback on SDL's audio thread; the runtime passes the native mixer's output (engine/audio/mixer.h, driven by
// engine/mmi/audio.h). `--headless` runs open no device (the runtime then renders the mixer once per VBlank).
#include <cstdint>

namespace fsw::audio {
// frames: stereo frames to produce into `out` (2 * frames floats, interleaved L R). Called on the audio thread.
using MixerCallback = void (*)(float* out, int frames, void* user);
inline constexpr int kSampleRate = 48000;
bool open(MixerCallback mixer, void* user);  // false: no device (the game runs without sound)
void close();
bool isOpen();
const char* deviceDriver();
}  // namespace fsw::audio
