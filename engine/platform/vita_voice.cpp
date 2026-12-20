// Co-op voice chat's microphone and loudspeaker side on the Vita (the desktop / Android side is voice_io.cpp, SDL).
// The handheld's microphone (or a headset's) through sceAudioIn: a 16 kHz mono port read by its own thread (the
// input blocks for one grain), raised to the voice layer's 48 kHz by linear interpolation. The partner's voice is
// added to the game's 48 kHz stereo block on the output thread (vita_main.cpp).
#include "platform/vita_voice.h"

#include <psp2/audioin.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <deque>
#include <mutex>
#include <thread>

namespace fsw::vita::voice {
namespace {
constexpr int kInRate = 16000, kGrain = 256, kRatio = 48000 / kInRate;
constexpr size_t kCaptureCap = 48000;       // 1 s
constexpr size_t kPlaybackCap = 48000 / 2;  // 0.5 s: older speech is dropped
std::mutex lock;
std::deque<float> captured, queued;
std::thread reader;
std::atomic<bool> running{false};
int port = -1;

void read() {
    int16_t grain[kGrain];
    float last = 0;
    while (running) {
        if (sceAudioInInput(port, grain) < 0) break;
        float up[kGrain * kRatio];
        for (int i = 0; i < kGrain; ++i) {
            const float x = float(grain[i]) / 32768.f;
            for (int k = 1; k <= kRatio; ++k) up[i * kRatio + k - 1] = last + (x - last) * float(k) / kRatio;
            last = x;
        }
        std::lock_guard guard(lock);
        captured.insert(captured.end(), up, up + std::size(up));
        if (captured.size() > kCaptureCap) captured.erase(captured.begin(), captured.end() - kCaptureCap);
    }
}
}  // namespace

bool openCapture() {
    if (running) return true;
    port = sceAudioInOpenPort(SCE_AUDIO_IN_PORT_TYPE_VOICE, kGrain, kInRate, SCE_AUDIO_IN_PARAM_FORMAT_S16_MONO);
    if (port < 0) port = sceAudioInOpenPort(SCE_AUDIO_IN_PORT_TYPE_RAW, kGrain, kInRate, SCE_AUDIO_IN_PARAM_FORMAT_S16_MONO);
    if (port < 0) {
        std::fprintf(stderr, "voice: no microphone (0x%08x)\n", unsigned(port));
        return false;
    }
    running = true;
    try {
        reader = std::thread(read);
    } catch (const std::system_error&) {
        running = false;
        sceAudioInReleasePort(port);
        port = -1;
        return false;
    }
    std::fprintf(stderr, "voice: microphone port %d, %d Hz\n", port, kInRate);
    return true;
}

void closeCapture() {
    if (running) {
        running = false;
        reader.join();  // (sceAudioInInput returns after at most one 16 ms grain)
        sceAudioInReleasePort(port);
        port = -1;
    }
    std::lock_guard guard(lock);
    captured.clear();
    queued.clear();  // Voice Off also discards speech buffered without a microphone.
}

size_t readCapture(float* out, size_t max) {
    std::lock_guard guard(lock);
    const size_t n = std::min(max, captured.size());
    std::copy_n(captured.begin(), n, out);
    captured.erase(captured.begin(), captured.begin() + std::ptrdiff_t(n));
    return n;
}

void play(const float* mono, size_t n) {
    std::lock_guard guard(lock);
    queued.insert(queued.end(), mono, mono + n);
    if (queued.size() > kPlaybackCap) queued.erase(queued.begin(), queued.end() - kPlaybackCap);
}

void mix(int16_t* stereo, int frames) {
    std::lock_guard guard(lock);
    const size_t n = std::min(size_t(frames), queued.size());
    for (size_t i = 0; i < n; ++i) {
        const int add = int(queued[i] * 32767.f);
        stereo[2 * i] = int16_t(std::clamp(stereo[2 * i] + add, -32768, 32767));
        stereo[2 * i + 1] = int16_t(std::clamp(stereo[2 * i + 1] + add, -32768, 32767));
    }
    queued.erase(queued.begin(), queued.begin() + std::ptrdiff_t(n));
}
}  // namespace fsw::vita::voice
