#include "network/voice.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef FSW_WITH_OPUS
#include <opus.h>
#endif

namespace fsw::coop {
using namespace std::chrono_literals;

namespace {
constexpr int kRate = 48000;
constexpr size_t kFrame = 960;        // 20 ms
constexpr size_t kFramesPerPacket = 2;
constexpr float kThreshold = 0.01f;   // -40 dBFS RMS opens the open mic
constexpr auto kHangover = 400ms;     // ... and keeps it open after speech
constexpr char kMagic[4] = {'F', 'S', 'W', 'V'};

void put16(std::string& s, unsigned v) {
    s.push_back(char(v & 255));
    s.push_back(char(v >> 8));
}
unsigned get16(std::string_view s, size_t at) { return uint8_t(s[at]) | unsigned(uint8_t(s[at + 1])) << 8; }
}

struct Voice::Codec {
#ifdef FSW_WITH_OPUS
    OpusEncoder* encoder = nullptr;
    OpusDecoder* decoder = nullptr;
    Codec() {
        int error = 0;
        encoder = opus_encoder_create(kRate, 1, OPUS_APPLICATION_VOIP, &error);
        if (encoder) {
            opus_encoder_ctl(encoder, OPUS_SET_BITRATE(24000));
            opus_encoder_ctl(encoder, OPUS_SET_INBAND_FEC(1));
            opus_encoder_ctl(encoder, OPUS_SET_PACKET_LOSS_PERC(10));
        }
        decoder = opus_decoder_create(kRate, 1, &error);
    }
    ~Codec() {
        if (encoder) opus_encoder_destroy(encoder);
        if (decoder) opus_decoder_destroy(decoder);
    }
    std::string encode(const float* pcm) {
        unsigned char out[400];
        const int n = encoder ? opus_encode_float(encoder, pcm, int(kFrame), out, sizeof out) : -1;
        return n > 0 ? std::string(reinterpret_cast<char*>(out), size_t(n)) : std::string{};
    }
    // Empty data: packet loss concealment for one frame.
    int decode(std::string_view data, float* pcm) {
        if (!decoder) return -1;
        return opus_decode_float(decoder, data.empty() ? nullptr : reinterpret_cast<const unsigned char*>(data.data()),
                                 opus_int32(data.size()), pcm, int(kFrame), 0);
    }
#else
    std::string encode(const float*) { return {}; }
    int decode(std::string_view, float*) { return -1; }
#endif
};

Voice::Voice() : codec(std::make_unique<Codec>()) {}
Voice::~Voice() { stop(); }

bool Voice::available() {
#ifdef FSW_WITH_OPUS
    return true;
#else
    return false;
#endif
}

void Voice::stop() {
    if (listening && voiceDevice.close) voiceDevice.close();
    listening = open = speaking = started = false;
    peerFrames = hangover = feed = {};
    retryOpen = {};
    pending.clear();
    frames.clear();
}

void Voice::update(warriorspy::Socket& socket, Time now, Mode mode) {
    if (mode == Mode::Off || !available()) {
        stop();
        return;
    }
    listening = true;
    if (testInput.empty() && !open) {
        // No microphone (or no permission): try again every few seconds, not every frame.
        if (now < retryOpen) return;
        if (!voiceDevice.open || !voiceDevice.open()) {
            retryOpen = now + 5s;
            return;
        }
        open = true;
    }
    float buffer[kFrame * 4];
    if (!testInput.empty()) {
        // As a device would deliver: one frame per 20 ms.
        if (feed == Time{}) feed = now;
        for (; now - feed >= 20ms; feed += 20ms) {
            const size_t n = std::min(kFrame, testInput.size());
            pending.insert(pending.end(), testInput.begin(), testInput.begin() + std::ptrdiff_t(n));
            std::rotate(testInput.begin(), testInput.begin() + std::ptrdiff_t(n), testInput.end());
        }
    } else {
        for (size_t n; (n = voiceDevice.read(buffer, std::size(buffer))) != 0;)
            pending.insert(pending.end(), buffer, buffer + n);
    }
    const bool key = mode == Mode::PushToTalk && voiceDevice.pushToTalk && voiceDevice.pushToTalk();
    size_t used = 0;
    for (; pending.size() - used >= kFrame; used += kFrame) {
        const float* pcm = pending.data() + used;
        if (mode == Mode::OpenMic) {
            float sum = 0;
            for (size_t i = 0; i < kFrame; ++i) sum += pcm[i] * pcm[i];
            if (std::sqrt(sum / kFrame) >= kThreshold) hangover = now + kHangover;
            speaking = now < hangover;
        } else {
            speaking = key;
        }
        if (!speaking) continue;
        auto frame = codec->encode(pcm);
        if (!frame.empty()) frames.push_back(std::move(frame));
    }
    pending.erase(pending.begin(), pending.begin() + std::ptrdiff_t(used));
    const bool send = frames.size() >= kFramesPerPacket || (!frames.empty() && !speaking) ||
                      (frames.empty() && now - lastHello >= 1s);
    if (!send) return;
    std::string packet(kMagic, 4);
    put16(packet, sequence);
    packet.push_back(char(speaking ? 1 : 0));
    packet.push_back(char(frames.size()));
    for (const auto& f : frames) {
        put16(packet, unsigned(f.size()));
        packet += f;
    }
    // Never the size of a handshake or command packet.
    while (packet.size() == 0x1ec || packet.size() == 1304) packet.push_back(0);
    sequence = uint16_t(sequence + frames.size());
    framesSent += uint32_t(frames.size());
    frames.clear();
    lastHello = now;
    socket.write(packet);
}

bool Voice::receive(std::string_view packet, Time now, bool muted) {
    if (packet.size() < 8 || std::memcmp(packet.data(), kMagic, 4)) return false;
    peerAny = now;
    const unsigned count = uint8_t(packet[7]);
    // CNetVoiceManager::ThreadUpdate 0x21be08 drains without playing
    // when voice is disabled. Keep native headset presence for the lobby.
    if (!count || !listening || muted || !available()) return true;
    const uint16_t first = uint16_t(get16(packet, 4));
    float pcm[kFrame];
    auto out = [&](int n) {
        if (n <= 0) return;
        if (testOutput) testOutput->insert(testOutput->end(), pcm, pcm + n);
        else if (voiceDevice.play) voiceDevice.play(pcm, size_t(n));
    };
    // A short gap: conceal up to three lost frames. Older packets: dropped.
    const int16_t gap = int16_t(first - expected);
    if (started && gap < 0) return true;
    if (started && gap > 0 && gap <= 3)
        for (int i = 0; i < gap; ++i, ++framesConcealed) out(codec->decode({}, pcm));
    size_t at = 8;
    for (unsigned i = 0; i < count && at + 2 <= packet.size(); ++i) {
        const size_t n = get16(packet, at);
        at += 2;
        if (at + n > packet.size()) break;
        out(codec->decode(packet.substr(at, n), pcm));
        at += n;
        ++framesReceived;
    }
    started = true;
    expected = uint16_t(first + count);
    peerFrames = now;
    return true;
}

// The native Opus transport uses timed indicators instead of the PAL
// receive flag (0x21c2d8) and remote headset bit (0x21c2b0).
bool Voice::peerTalking(Time now) const { return peerFrames != Time{} && now - peerFrames < 300ms; }
bool Voice::peerHasVoice(Time now) const { return peerAny != Time{} && now - peerAny < 3s; }
}
