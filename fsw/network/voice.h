#pragma once
#include "network/socket.h"

#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

namespace fsw::coop {
// The microphone / loudspeaker side, installed by the runtime
// (engine/platform/voice_io.h). Empty members: no voice on this platform.
struct VoiceDevice {
    bool (*open)() = nullptr;
    void (*close)() = nullptr;
    size_t (*read)(float* out, size_t max) = nullptr;
    void (*play)(const float* mono, size_t n) = nullptr;
    bool (*pushToTalk)() = nullptr;
    bool (*request)() = nullptr;  // the microphone permission, asked when the player turns voice on
};
inline VoiceDevice voiceDevice;

// CNetVoiceManager 0x21bb68..: the co-op partner's voice. PAL captures a
// USB headset through GameSpy Voice in open-mic mode and sends the frames
// in its own socket, only in a running game. The port encodes 20 ms Opus
// frames (48 kHz mono) and sends them on the session's socket in packets
// whose size never matches a handshake (0x1ec) or a command packet (1304).
// Packet: "FSWV", u16 sequence, u8 flags (1: speaking), u8 frame count,
// then per frame u16 length and the Opus bytes. A packet without frames
// every second says the voice is on (the partner's headset icon).
class Voice {
public:
    using Time = warriorspy::Clock::time_point;
    enum class Mode { Off, OpenMic, PushToTalk };
    Voice();
    ~Voice();
    Voice(const Voice&) = delete;
    Voice& operator=(const Voice&) = delete;
    static bool available();  // built with Opus

    // Capture, gate (voice activity or the push-to-talk key), encode, send.
    void update(warriorspy::Socket& socket, Time now, Mode mode);
    // False: not a voice packet. A muted partner's frames are dropped.
    bool receive(std::string_view packet, Time now, bool muted);
    bool peerTalking(Time now) const;  // PeerIsTalking: frames within 300 ms
    bool peerHasVoice(Time now) const;  // any voice packet within 3 s
    bool talking() const { return speaking; }
    void stop();

    // Test hooks: the samples to send instead of the device, and the
    // decoded samples instead of the loudspeaker.
    std::vector<float> testInput;
    std::vector<float>* testOutput = nullptr;
    uint32_t framesSent = 0, framesReceived = 0, framesConcealed = 0;

private:
    struct Codec;
    std::unique_ptr<Codec> codec;
    std::vector<float> pending;  // captured samples not yet in a frame
    std::vector<std::string> frames;
    bool listening = false, open = false, speaking = false;
    uint16_t sequence = 0, expected = 0;
    bool started = false;
    Time hangover{}, lastHello{}, peerFrames{}, peerAny{}, feed{}, retryOpen{};
};
}
