#pragma once
#include "network/socket.h"

#include <cstdint>
#include <memory>
#include <string>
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
    // Several people at once (Ten Hammers): each one's own queue, all of them heard together
    void (*playFrom)(int speaker, const float* mono, size_t n) = nullptr;
};
inline VoiceDevice voiceDevice;

enum class VoiceMode { Off, OpenMic, PushToTalk };
using VoiceTime = warriorspy::Clock::time_point;
struct VoiceEncoder;
struct VoiceDecoder;

// The player's own voice: capture, gate (voice activity or the push-to-talk key), encode.
class VoiceTalker {
public:
    VoiceTalker();
    ~VoiceTalker();
    VoiceTalker(const VoiceTalker&) = delete;
    VoiceTalker& operator=(const VoiceTalker&) = delete;
    // The packets to send now, usually none or one.
    std::vector<std::string> pack(VoiceTime now, VoiceMode mode);
    bool talking() const { return speaking; }
    bool hasMicrophone() const { return open || !testInput.empty(); }
    void stop();

    // Test hook: the samples to send instead of the device's
    std::vector<float> testInput;
    uint32_t framesSent = 0;

private:
    std::unique_ptr<VoiceEncoder> encoder;
    std::vector<float> pending;  // captured samples not yet in a frame
    std::vector<std::string> frames;
    bool open = false, speaking = false;
    uint16_t sequence = 0;
    VoiceTime hangover{}, lastHello{}, feed{}, retryOpen{};
};

// One other player's voice: decode, play.
class VoiceListener {
public:
    explicit VoiceListener(int speaker = 0);
    ~VoiceListener();
    VoiceListener(const VoiceListener&) = delete;
    VoiceListener& operator=(const VoiceListener&) = delete;
    // False: not a voice packet. Not played: only noticed.
    bool hear(std::string_view packet, VoiceTime now, bool played);
    bool peerTalking(VoiceTime now) const;   // PeerIsTalking: frames within 300 ms
    bool peerHasVoice(VoiceTime now) const;  // any voice packet within 3 s
    void restart();

    // Test hook: the decoded samples instead of the loudspeaker
    std::vector<float>* testOutput = nullptr;
    uint32_t framesReceived = 0, framesConcealed = 0;

private:
    int speaker;  // VoiceDevice::playFrom; 0: VoiceDevice::play
    std::unique_ptr<VoiceDecoder> decoder;
    uint16_t expected = 0;
    bool started = false;
    VoiceTime peerFrames{}, peerAny{};
};

// CNetVoiceManager 0x21bb68..: the co-op partner's voice. PAL captures a
// USB headset through GameSpy Voice in open-mic mode and sends the frames
// in its own socket, only in a running game. The port encodes 20 ms Opus
// frames (48 kHz mono) and sends them on the session's socket in packets
// of at most 480 bytes, less than a handshake (0x1ec) or a command packet
// (1304). After a stall only the newest 200 ms are sent.
// Packet: "FSWV", u16 sequence, u8 flags (1: speaking), u8 frame count,
// then per frame u16 length and the Opus bytes. A packet without frames
// every second says the voice is on (the partner's headset icon).
class Voice : public VoiceTalker, public VoiceListener {
public:
    using Time = VoiceTime;
    using Mode = VoiceMode;
    ~Voice() { stop(); }
    static bool available();  // built with Opus

    void update(warriorspy::Socket& socket, Time now, Mode mode);
    // False: not a voice packet. A muted partner's frames are dropped.
    bool receive(std::string_view packet, Time now, bool muted);
    void stop();

private:
    bool listening = false;
};
}
