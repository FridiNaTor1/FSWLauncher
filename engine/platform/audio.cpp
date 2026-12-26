#include "platform/audio.h"
#include "platform/xr_warning.h"

#include <SDL.h>

#include <cstring>

#include "platform/log.h"
#include "platform/voice_io.h"

namespace fsw::audio {
namespace {
SDL_AudioDeviceID sDevice = 0;
MixerCallback sMixer = nullptr;
void* sUser = nullptr;

void SDLCALL callback(void*, Uint8* stream, int bytes) {
    const int frames = bytes / int(2 * sizeof(float));
    float* out = reinterpret_cast<float*>(stream);
    if (sMixer) sMixer(out, frames, sUser);
    else std::memset(stream, 0, size_t(bytes));
    xr::warningTone.mix(out, frames);
    voice::mix(out, frames);  // the co-op partner's voice
}
}  // namespace

bool open(MixerCallback mixer, void* user) {
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        log::print("audio: no audio subsystem (%s)", SDL_GetError());
        return false;
    }
    sMixer = mixer;
    sUser = user;
    SDL_AudioSpec want{}, have{};
    want.freq = kSampleRate;
    want.format = AUDIO_F32SYS;
    want.channels = 2;
    want.samples = 512;
    want.callback = callback;
    sDevice = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (!sDevice) {
        log::print("audio: no output device (%s): running without sound", SDL_GetError());
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return false;
    }
    SDL_PauseAudioDevice(sDevice, 0);
    log::print("audio: %s, %d Hz, %d channels, %d frames per callback", SDL_GetCurrentAudioDriver(), have.freq,
               have.channels, have.samples);
    return true;
}

void close() {
    if (sDevice) {
        SDL_CloseAudioDevice(sDevice);
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
    sDevice = 0;
}

bool isOpen() { return sDevice != 0; }
const char* deviceDriver() { return sDevice ? SDL_GetCurrentAudioDriver() : "none"; }
}  // namespace fsw::audio
