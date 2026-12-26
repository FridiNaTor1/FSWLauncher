#pragma once
// Plays what the XACT engine (xact.h) mixes: on the sound device's thread, or without a device a frame's worth of samples
// per frame, so that sounds still take their time.
#include <cstddef>
#include <cstdint>
#include <filesystem>

namespace fswth {
struct IXACTEngine;
}

namespace fswth::sound_output {

struct Options {
    bool device = true;            // false: silent
    std::filesystem::path wav;     // without a device: writes all samples to this file
    std::filesystem::path log;     // starts and stops of sounds, one per line with the time in ms
    unsigned clock = 1;            // without a device: how many times faster than the game sounds pass; 0: none ever ends
};
void Init(const Options &options);
void Shutdown();
// One engine at a time; nullptr before it goes away.
void Attach(IXACTEngine *engine);
// Once per frame, after the engine's DoWork
void Frame();

// The sound of a movie, on top of the engine's: 48 kHz stereo behind what is queued already. Nobody listening: dropped.
void QueueMovie(const std::int16_t *stereo, std::size_t frames);
// Drops what has not been heard; returns how much that was
std::size_t ClearMovie();
void SetMovieVolume(float volume);

}  // namespace fswth::sound_output
