#include "fswth/runtime/sound_output.h"

#include <algorithm>
#include <cstdio>
#include <mutex>
#include <vector>

#include "engine/audio/mixer.h"
#include "fswth/runtime/frame.h"
#include "fswth/runtime/xact.h"
#include "platform/audio.h"

namespace fswth::sound_output {

static std::mutex g_Lock;  // of g_Engine; taken before the engine's own
static IXACTEngine *g_Engine;
static bool g_Device;
static std::FILE *g_Wav, *g_Log;
static uint32_t g_WavFrames;
static uint64_t g_LastMs;
static unsigned g_Clock = 1;
static std::vector<int16_t> g_Samples, g_MovieSamples;

static fsw::audio::Mixer &Movie() {
    static fsw::audio::Mixer mixer;
    return mixer;
}

// The engine's sounds and the movie's; g_Lock is taken
static void Render(size_t frames) {
    g_Samples.assign(2 * frames, 0);
    if (g_Engine)
        g_Engine->Render(g_Samples.data(), frames);
    if (!Movie().PcmQueued())
        return;
    g_MovieSamples.resize(2 * frames);
    Movie().Render(g_MovieSamples.data(), frames);
    for (size_t i = 0; i < g_Samples.size(); i++)
        g_Samples[i] = static_cast<int16_t>(std::clamp(g_Samples[i] + g_MovieSamples[i], -32768, 32767));
}

static void WriteWavHeader() {
    const uint32_t size = g_WavFrames * 4, format[] = {16, 0x20001, 48000, 48000 * 4, 0x100004};
    const uint32_t riff = size + 36;
    std::fseek(g_Wav, 0, SEEK_SET);
    std::fwrite("RIFF", 1, 4, g_Wav);
    std::fwrite(&riff, 4, 1, g_Wav);
    std::fwrite("WAVEfmt ", 1, 8, g_Wav);
    std::fwrite(format, 4, 5, g_Wav);
    std::fwrite("data", 1, 4, g_Wav);
    std::fwrite(&size, 4, 1, g_Wav);
    std::fseek(g_Wav, 0, SEEK_END);
}

static void Mix(float *out, int frames, void *) {
    const std::lock_guard guard(g_Lock);
    Render(static_cast<size_t>(frames));
    for (size_t i = 0; i < g_Samples.size(); i++)
        out[i] = static_cast<float>(g_Samples[i]) / 32768.0f;
}

void Init(const Options &options) {
    if (!options.wav.empty() && (g_Wav = std::fopen(options.wav.string().c_str(), "wb")))
        WriteWavHeader();
    if (!options.log.empty())
        g_Log = std::fopen(options.log.string().c_str(), "wb");
    Movie();
    g_Clock = options.clock;
    g_LastMs = frame::ShownMs();
    if (options.device)
        g_Device = fsw::audio::open(Mix, nullptr);
}

void Shutdown() {
    Attach(nullptr);
    if (g_Device)
        fsw::audio::close();
    g_Device = false;
    if (g_Wav) {
        WriteWavHeader();
        std::fclose(g_Wav);
    }
    if (g_Log)
        std::fclose(g_Log);
    g_Wav = g_Log = nullptr;
}

void Attach(IXACTEngine *engine) {
    {
        const std::lock_guard guard(g_Lock);
        g_Engine = engine;
    }
    if (!engine)
        return;
    if (g_Device)
        engine->ReadInBackground();
    if (g_Log)
        engine->pfnLog = [engine](const char *what, const IXACTSoundCue *cue, uint32_t sound) {
            std::fprintf(g_Log, "%u %s %s::%s %u\n", engine->NowMs(), what, cue->pBank->strName.c_str(),
                    cue->pBank->CueName(cue->dwCueIndex), sound);
        };
    g_LastMs = frame::ShownMs();
}

void Frame() {
    const uint64_t now = frame::ShownMs();
    const size_t frames = static_cast<size_t>(std::min<uint64_t>(now - g_LastMs, 1000)) * 48 * g_Clock;
    g_LastMs = now;
    if (g_Device || (!g_Engine && !g_Wav) || !frames)
        return;
    const std::lock_guard guard(g_Lock);
    Render(frames);
    if (g_Wav) {
        std::fwrite(g_Samples.data(), 4, frames, g_Wav);
        g_WavFrames += static_cast<uint32_t>(frames);
    }
}

void QueueMovie(const std::int16_t *stereo, std::size_t frames) {
    if (g_Device || g_Wav)
        Movie().QueuePcm(stereo, frames);
}

std::size_t ClearMovie() {
    const std::size_t left = Movie().PcmQueued();
    Movie().ClearPcm();
    return left;
}

void SetMovieVolume(float volume) {
    Movie().SetPcmGain(volume, volume);
}

}  // namespace fswth::sound_output
