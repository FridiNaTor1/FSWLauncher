#pragma once
// The part of the console's voice library (XHV) the game uses: the headset, one voice per other player, and the packets
// between them. The codec, the microphone and the loudspeaker are the first game's (fsw/network/voice.h): Opus at 48 kHz
// instead of the console's 8 kHz codec, so a packet holds what the codec made and has no fixed size.
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "fswth/fwd.h"
#include "fswth/runtime/xbox_types.h"

namespace fswth {

enum _XHV_VOICE_COMMUNICATOR_STATUS : int {
    XHV_VOICE_COMMUNICATOR_STATUS_INSERTED,
    XHV_VOICE_COMMUNICATOR_STATUS_REMOVED,
};

struct _XHV_LOCAL_TALKER_STATUS {
    _XHV_VOICE_COMMUNICATOR_STATUS communicatorStatus;
    int bTalking;
};

struct _XHV_RUNTIME_PARAMS {
    uint32_t dwMaxRemoteTalkers;
    uint32_t dwMaxLocalTalkers;
};

inline constexpr uint32_t XHV_PLAYBACK_PRIORITY_MAX = 0, XHV_PLAYBACK_PRIORITY_NEVER = 0xffffffff;
inline constexpr size_t kVoicePacketBytes = 480;

struct XHVEngine {
    XHVEngine();
    ~XHVEngine();

    void SetCallbackInterface(ITitleXHV *pTitle);
    HRESULT RegisterLocalTalker(uint32_t dwPort);
    HRESULT UnregisterLocalTalker(uint32_t dwPort);
    HRESULT GetLocalTalkerStatus(uint32_t dwPort, _XHV_LOCAL_TALKER_STATUS *pStatus) const;
    HRESULT RegisterRemoteTalker(const _XUID &xuid);
    HRESULT UnregisterRemoteTalker(const _XUID &xuid);
    HRESULT SetPlaybackPriority(const _XUID &xuid, uint32_t dwPort, uint32_t dwPriority);
    // On: the microphone is open and packets are made (__xhv_voicechat_mode); off: __xhv_inactive_mode
    HRESULT SetProcessingMode(uint32_t dwPort, bool bVoiceChat);
    HRESULT SubmitIncomingVoicePacket(const _XUID &xuid, const void *pvData, uint32_t dwSize);
    bool IsTalking(const _XUID &xuid) const;
    // What was said since the last call goes to ITitleXHV::LocalChatDataReady; tells it too when the headset comes or goes
    void DoWork();

private:
    struct State;
    std::unique_ptr<State> _pState;
};

namespace voice_chat {

// The headset of a computer: the player turns it on (fswth.ini [multiplayer] voice, the page AUDIO OPTIONS).
enum class Mode { Off, OpenMicrophone, PushToTalk };
bool IsAvailable();  // built with the codec
Mode GetMode();
void SetMode(Mode mode);
const std::string &GetTalkKey();  // the system's name of a key, "V"
void SetTalkKey(const std::string &key);

// Installs the system's microphone and loudspeaker; without it (tests) only the hooks below speak and hear
void UseDevices(bool (*keyHeld)());

// Tests: these samples (48 kHz, repeated) instead of a microphone; what each remote talker said, by its address
void SetTestVoice(std::vector<float> samples);
const std::map<uint32_t, std::vector<float>> &GetHeard();
void ClearHeard();

}  // namespace voice_chat

}  // namespace fswth
