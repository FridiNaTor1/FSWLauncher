#include "platform/voice_io.h"
#include "platform/audio.h"
#include "platform/log.h"

#include <SDL.h>

#include <algorithm>
#include <cstring>
#include <deque>
#include <mutex>

namespace fsw::audio::voice {
namespace {
std::mutex lock;
std::deque<float> captured, queued[kSpeakers];
SDL_AudioDeviceID device = 0;
constexpr size_t kCaptureCap = kSampleRate;       // 1 s
constexpr size_t kPlaybackCap = kSampleRate / 2;  // 0.5 s: older speech is dropped
bool refused = false;  // Android: RECORD_AUDIO denied; no new prompt until requestAccess

void SDLCALL onCapture(void*, Uint8* stream, int bytes) {
    const auto* in = reinterpret_cast<const float*>(stream);
    const size_t n = size_t(bytes) / sizeof(float);
    std::lock_guard guard(lock);
    captured.insert(captured.end(), in, in + n);
    if (captured.size() > kCaptureCap) captured.erase(captured.begin(), captured.end() - kCaptureCap);
}
}  // namespace

bool requestAccess() {
#ifdef __ANDROID__
    refused = !SDL_AndroidRequestPermission("android.permission.RECORD_AUDIO");
    log::print("voice: microphone permission %s", refused ? "refused" : "granted");
#endif
    return !refused;
}

bool openCapture() {
    if (device) return true;
    // (SDL's Android capture asks for RECORD_AUDIO itself: after a refusal, wait for the player's next request)
    if (refused) return false;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) return false;
    SDL_AudioSpec want{}, have{};
    want.freq = kSampleRate;
    want.format = AUDIO_F32SYS;
    want.channels = 1;
    want.samples = 480;
    want.callback = onCapture;
    device = SDL_OpenAudioDevice(nullptr, 1, &want, &have, 0);
    if (!device) {
        log::print("voice: no recording device (%s)", SDL_GetError());
#ifdef __ANDROID__
        if (std::strstr(SDL_GetError(), "RECORD_AUDIO")) refused = true;
#endif
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return false;
    }
    SDL_PauseAudioDevice(device, 0);
    log::print("voice: recording from %s, %d Hz", SDL_GetCurrentAudioDriver(), have.freq);
    return true;
}

void closeCapture() {
    if (device) {
        SDL_CloseAudioDevice(device);
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        device = 0;
    }
    std::lock_guard guard(lock);
    captured.clear();
    for (auto& queue : queued) queue.clear();  // Voice Off also discards speech buffered without a microphone.
}

size_t readCapture(float* out, size_t max) {
    std::lock_guard guard(lock);
    const size_t n = std::min(max, captured.size());
    std::copy_n(captured.begin(), n, out);
    captured.erase(captured.begin(), captured.begin() + std::ptrdiff_t(n));
    return n;
}

void play(const float* mono, size_t n) { playFrom(0, mono, n); }

void playFrom(int speaker, const float* mono, size_t n) {
    if (speaker < 0 || speaker >= kSpeakers) return;
    std::lock_guard guard(lock);
    auto& queue = queued[speaker];
    queue.insert(queue.end(), mono, mono + n);
    if (queue.size() > kPlaybackCap) queue.erase(queue.begin(), queue.end() - kPlaybackCap);
}

void mix(float* stereo, int frames) {
    std::lock_guard guard(lock);
    for (auto& queue : queued) {
        const size_t n = std::min(size_t(frames), queue.size());
        for (size_t i = 0; i < n; ++i) {
            stereo[2 * i] = std::clamp(stereo[2 * i] + queue[i], -1.f, 1.f);
            stereo[2 * i + 1] = std::clamp(stereo[2 * i + 1] + queue[i], -1.f, 1.f);
        }
        queue.erase(queue.begin(), queue.begin() + std::ptrdiff_t(n));
    }
}

bool keyHeld(const char* keyName) {
    const SDL_Scancode code = SDL_GetScancodeFromName(keyName);
    if (code == SDL_SCANCODE_UNKNOWN) return false;
    int count = 0;
    const Uint8* keys = SDL_GetKeyboardState(&count);
    return keys && int(code) < count && keys[code];
}
}  // namespace fsw::audio::voice
