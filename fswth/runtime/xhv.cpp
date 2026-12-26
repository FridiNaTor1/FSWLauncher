#include "fswth/runtime/xhv.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <map>

#include "fswth/network/CXHVVoiceManager.h"
#include "network/voice.h"
#include "platform/voice_io.h"

namespace fswth {

static constexpr HRESULT kOk = 0, kFail = static_cast<HRESULT>(0x80004005);

using fsw::coop::VoiceListener;
using fsw::coop::VoiceMode;
using Clock = std::chrono::steady_clock;

static voice_chat::Mode g_Mode = voice_chat::Mode::Off;
static std::string g_TalkKey = "V";
static std::vector<float> g_TestVoice;
static std::map<uint32_t, std::vector<float>> g_Heard;

struct Talker {
    uint32_t address = 0;  // 0: a free place
    uint32_t priority = XHV_PLAYBACK_PRIORITY_NEVER;
    std::unique_ptr<VoiceListener> voice;
};

struct XHVEngine::State {
    ITitleXHV *pTitle = nullptr;
    bool local = false, chat = false, headset = false;
    fsw::coop::VoiceTalker talker;
    std::array<Talker, fsw::audio::voice::kSpeakers - 1> remote;

    Talker *Find(uint32_t address) {
        const auto at = std::find_if(remote.begin(), remote.end(), [&](const Talker &t) { return t.address == address; });
        return at == remote.end() ? nullptr : &*at;
    }
};

// The game makes the talkers' names from their network address.
static uint32_t AddressOf(const _XUID &xuid) {
    return static_cast<uint32_t>(xuid.qwUserID >> 32);
}

XHVEngine::XHVEngine() : _pState(std::make_unique<State>()) {}
XHVEngine::~XHVEngine() = default;

void XHVEngine::SetCallbackInterface(ITitleXHV *pTitle) {
    _pState->pTitle = pTitle;
}

HRESULT XHVEngine::RegisterLocalTalker(uint32_t) {
    _pState->local = true;
    return kOk;
}

HRESULT XHVEngine::UnregisterLocalTalker(uint32_t) {
    _pState->local = false;
    _pState->talker.stop();
    return kOk;
}

HRESULT XHVEngine::GetLocalTalkerStatus(uint32_t, _XHV_LOCAL_TALKER_STATUS *pStatus) const {
    pStatus->communicatorStatus = voice_chat::GetMode() != voice_chat::Mode::Off
            ? XHV_VOICE_COMMUNICATOR_STATUS_INSERTED : XHV_VOICE_COMMUNICATOR_STATUS_REMOVED;
    pStatus->bTalking = _pState->talker.talking();
    return kOk;
}

HRESULT XHVEngine::RegisterRemoteTalker(const _XUID &xuid) {
    if (!AddressOf(xuid))
        return kFail;
    if (_pState->Find(AddressOf(xuid)))
        return kOk;
    Talker *const pFree = _pState->Find(0);
    if (!pFree)
        return kFail;
    pFree->address = AddressOf(xuid);
    pFree->priority = XHV_PLAYBACK_PRIORITY_NEVER;
    pFree->voice = std::make_unique<VoiceListener>(static_cast<int>(pFree - _pState->remote.data()) + 1);
    if (!g_TestVoice.empty())
        pFree->voice->testOutput = &g_Heard[pFree->address];
    return kOk;
}

HRESULT XHVEngine::UnregisterRemoteTalker(const _XUID &xuid) {
    Talker *const pTalker = AddressOf(xuid) ? _pState->Find(AddressOf(xuid)) : nullptr;
    if (!pTalker)
        return kFail;
    *pTalker = Talker();
    return kOk;
}

HRESULT XHVEngine::SetPlaybackPriority(const _XUID &xuid, uint32_t dwPort, uint32_t dwPriority) {
    Talker *const pTalker = AddressOf(xuid) ? _pState->Find(AddressOf(xuid)) : nullptr;
    if (!pTalker)
        return kFail;
    // The console had a voice for every headset and one for the speakers (port 4). Here all come out of one device: the
    // better of the two counts, and the caller always gives both.
    pTalker->priority = dwPort == 4 ? std::min(pTalker->priority, dwPriority) : dwPriority;
    return kOk;
}

HRESULT XHVEngine::SetProcessingMode(uint32_t, bool bVoiceChat) {
    _pState->chat = bVoiceChat;
    if (!bVoiceChat)
        _pState->talker.stop();
    return kOk;
}

HRESULT XHVEngine::SubmitIncomingVoicePacket(const _XUID &xuid, const void *pvData, uint32_t dwSize) {
    Talker *const pTalker = AddressOf(xuid) ? _pState->Find(AddressOf(xuid)) : nullptr;
    if (!pTalker)
        return kFail;
    const bool bPlayed = voice_chat::GetMode() != voice_chat::Mode::Off && pTalker->priority != XHV_PLAYBACK_PRIORITY_NEVER;
    return pTalker->voice->hear({static_cast<const char *>(pvData), dwSize}, Clock::now(), bPlayed) ? kOk : kFail;
}

bool XHVEngine::IsTalking(const _XUID &xuid) const {
    const Talker *const pTalker = AddressOf(xuid) ? _pState->Find(AddressOf(xuid)) : nullptr;
    return pTalker && pTalker->voice->peerTalking(Clock::now());
}

void XHVEngine::DoWork() {
    const bool bHeadset = voice_chat::GetMode() != voice_chat::Mode::Off;
    if (_pState->pTitle && bHeadset != _pState->headset) {
        _pState->headset = bHeadset;
        _pState->pTitle->CommunicatorStatusUpdate(0,
                bHeadset ? XHV_VOICE_COMMUNICATOR_STATUS_INSERTED : XHV_VOICE_COMMUNICATOR_STATUS_REMOVED);
    }
    if (!_pState->local || !_pState->chat || !_pState->pTitle)
        return;
    if (_pState->talker.testInput.empty())
        _pState->talker.testInput = g_TestVoice;
    const VoiceMode mode = !bHeadset ? VoiceMode::Off
            : g_Mode == voice_chat::Mode::PushToTalk ? VoiceMode::PushToTalk : VoiceMode::OpenMic;
    for (std::string &packet : _pState->talker.pack(Clock::now(), mode))
        _pState->pTitle->LocalChatDataReady(0, static_cast<uint32_t>(packet.size()), packet.data());
}

namespace voice_chat {

bool IsAvailable() {
    return fsw::coop::Voice::available();
}

Mode GetMode() {
    return IsAvailable() ? g_Mode : Mode::Off;
}

void SetMode(Mode mode) {
    // (Android asks for the microphone at this moment, not at the start)
    if (mode != Mode::Off && g_Mode == Mode::Off && fsw::coop::voiceDevice.request)
        fsw::coop::voiceDevice.request();
    g_Mode = mode;
}

const std::string &GetTalkKey() {
    return g_TalkKey;
}

void SetTalkKey(const std::string &key) {
    g_TalkKey = key;
}

void UseDevices(bool (*keyHeld)()) {
    namespace io = fsw::audio::voice;
    fsw::coop::voiceDevice = {io::openCapture, io::closeCapture, io::readCapture, io::play, keyHeld, io::requestAccess,
                              io::playFrom};
}

void SetTestVoice(std::vector<float> samples) {
    g_TestVoice = std::move(samples);
}

const std::map<uint32_t, std::vector<float>> &GetHeard() {
    return g_Heard;
}

void ClearHeard() {
    for (auto &[address, samples] : g_Heard)
        samples.clear();
}

}  // namespace voice_chat

}  // namespace fswth
