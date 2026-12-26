#include "fswth/network/CXHVVoiceManager.h"

#include <algorithm>
#include <cstring>

#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetVoicePacket.h"

// Voice mail (a spoken message with an invitation) needs the messages of Xbox Live, which are not there; its functions of
// the voice manager are left out.
namespace fswth {

CPlayerVoiceInfo s_PlayerVoiceInfo[8];

static constexpr HRESULT kOk = 0, kFalse = 1, kFail = static_cast<HRESULT>(0x80004005);

CXHVVoiceManager::CXHVVoiceManager()
    : _pXHVEngine(nullptr), _isInit(false), _numLocalTalkers(0), _maxRemoteTalkers(0), _numRemoteTalkers(0),
      _pPlayerVoiceInfo(nullptr), _isVoiceThroughSpeakersEnabled(false), _bRecordingNow(0), _bPlayingNow(0),
      _dwVoiceMailPort(0xffffffff), _dwVoiceMailDuration(0), _dwVoiceMailBufferSize(0), _pVoiceMailBuffer(nullptr),
      _bOutputToSpeakers(0), _ProcessingMode(nullptr) {}

CXHVVoiceManager::~CXHVVoiceManager() {
    Shutdown();
}

HRESULT CXHVVoiceManager::Initialize(const _XHV_RUNTIME_PARAMS &params, ITitleXHV *pTitleXHV) {
    if (_isInit)
        return kOk;
    _pXHVEngine = new XHVEngine;
    _pXHVEngine->SetCallbackInterface(pTitleXHV);
    _numLocalTalkers = params.dwMaxLocalTalkers;
    _maxRemoteTalkers = params.dwMaxRemoteTalkers;
    _pXHVEngine->RegisterLocalTalker(0);
    _pXHVEngine->SetProcessingMode(0, false);
    _pPlayerVoiceInfo = s_PlayerVoiceInfo;
    std::fill(std::begin(s_PlayerVoiceInfo), std::end(s_PlayerVoiceInfo), CPlayerVoiceInfo());
    _numRemoteTalkers = 0;
    _XHV_LOCAL_TALKER_STATUS status;
    _pXHVEngine->GetLocalTalkerStatus(0, &status);
    SetVoiceThroughSpeakers(status.communicatorStatus != XHV_VOICE_COMMUNICATOR_STATUS_INSERTED);
    _isInit = true;
    return kOk;
}

HRESULT CXHVVoiceManager::Shutdown() {
    delete _pXHVEngine;
    _pXHVEngine = nullptr;
    _pPlayerVoiceInfo = nullptr;
    _numLocalTalkers = _maxRemoteTalkers = _numRemoteTalkers = 0;
    _isInit = false;
    return kOk;
}

HRESULT CXHVVoiceManager::DoWork() {
    if (_pXHVEngine)
        _pXHVEngine->DoWork();
    return kOk;
}

HRESULT CXHVVoiceManager::GetLocalTalkerStatus(uint32_t port, _XHV_LOCAL_TALKER_STATUS *pLocalTalkerStatus) {
    return _pXHVEngine ? _pXHVEngine->GetLocalTalkerStatus(port, pLocalTalkerStatus) : kOk;
}

HRESULT CXHVVoiceManager::SetProcessingMode(uint32_t port, bool bVoiceChat) {
    return _pXHVEngine ? _pXHVEngine->SetProcessingMode(port, bVoiceChat) : kOk;
}

HRESULT CXHVVoiceManager::SubmitIncomingVoicePacket(const _XUID &xuid, const void *pvData, uint32_t dwSize) {
    return _pXHVEngine ? _pXHVEngine->SubmitIncomingVoicePacket(xuid, pvData, dwSize) : kOk;
}

CPlayerVoiceInfo *CXHVVoiceManager::FindPlayerVoiceInfo(const _XUID &xuid) const {
    for (uint32_t i = 0; _pXHVEngine && i < _numRemoteTalkers; i++)
        if (_pPlayerVoiceInfo[i]._xuid.qwUserID == xuid.qwUserID
                && !((_pPlayerVoiceInfo[i]._xuid.dwUserFlags ^ xuid.dwUserFlags) & 3))
            return &_pPlayerVoiceInfo[i];
    return nullptr;
}

HRESULT CXHVVoiceManager::RegisterRemoteTalker(const _XUID &xuid) {
    if (!_pXHVEngine || FindPlayerVoiceInfo(xuid))
        return kOk;
    if (_numRemoteTalkers >= std::min<uint32_t>(_maxRemoteTalkers, std::size(s_PlayerVoiceInfo)))
        return kFail;
    if (const HRESULT result = _pXHVEngine->RegisterRemoteTalker(xuid); result < 0)
        return result;
    CPlayerVoiceInfo &info = _pPlayerVoiceInfo[_numRemoteTalkers++];
    info = CPlayerVoiceInfo();
    info._xuid = xuid;
    info._priority[0] = XHV_PLAYBACK_PRIORITY_NEVER;
    return kOk;
}

HRESULT CXHVVoiceManager::UnregisterRemoteTalker(const _XUID &xuid) {
    if (!_pXHVEngine)
        return kOk;
    CPlayerVoiceInfo *const pInfo = FindPlayerVoiceInfo(xuid);
    if (!pInfo)
        return kFail;
    *pInfo = _pPlayerVoiceInfo[--_numRemoteTalkers];
    return _pXHVEngine->UnregisterRemoteTalker(xuid);
}

HRESULT CXHVVoiceManager::ClearRemoteTalkers() {
    for (uint32_t i = 0; _pXHVEngine && i < _numRemoteTalkers; i++)
        _pXHVEngine->UnregisterRemoteTalker(_pPlayerVoiceInfo[i]._xuid);
    _numRemoteTalkers = 0;
    return kOk;
}

HRESULT CXHVVoiceManager::ClearLocalTalkers() {
    if (_pXHVEngine)
        _pXHVEngine->UnregisterLocalTalker(0);
    return kOk;
}

// In the headset or through the television's speakers (port 4)
HRESULT CXHVVoiceManager::RecalculatePriorities(const CPlayerVoiceInfo &info) {
    if (!_pXHVEngine)
        return kOk;
    const bool bSpeakers = _isVoiceThroughSpeakersEnabled;
    _pXHVEngine->SetPlaybackPriority(info._xuid, 0, bSpeakers ? XHV_PLAYBACK_PRIORITY_NEVER : XHV_PLAYBACK_PRIORITY_MAX);
    _pXHVEngine->SetPlaybackPriority(info._xuid, 4, bSpeakers ? XHV_PLAYBACK_PRIORITY_MAX : XHV_PLAYBACK_PRIORITY_NEVER);
    return kOk;
}

HRESULT CXHVVoiceManager::SetRemoteTalkerPriority(const _XUID &xuid, uint32_t port, uint32_t priority) {
    if (!_pXHVEngine)
        return kOk;
    CPlayerVoiceInfo *const pInfo = FindPlayerVoiceInfo(xuid);
    if (!pInfo)
        return kFail;
    pInfo->_priority[port] = priority;
    return RecalculatePriorities(*pInfo);
}

HRESULT CXHVVoiceManager::SetMute(const _XUID &xuid, uint32_t port, bool bMuted) {
    if (!_pXHVEngine)
        return kOk;
    CPlayerVoiceInfo *const pInfo = FindPlayerVoiceInfo(xuid);
    if (!pInfo)
        return kFail;
    pInfo->_isMuted[port] = bMuted;
    return RecalculatePriorities(*pInfo);
}

HRESULT CXHVVoiceManager::SetRemoteMute(const _XUID &xuid, uint32_t port, bool bRemoteMuted) {
    if (!_pXHVEngine)
        return kOk;
    CPlayerVoiceInfo *const pInfo = FindPlayerVoiceInfo(xuid);
    if (!pInfo)
        return kFail;
    pInfo->_isRemoteMuted[port] = bRemoteMuted;
    return RecalculatePriorities(*pInfo);
}

HRESULT CXHVVoiceManager::SetVoiceThroughSpeakers(bool bVoiceThroughSpeakers) {
    if (!_pXHVEngine)
        return kOk;
    _isVoiceThroughSpeakersEnabled = bVoiceThroughSpeakers;
    for (uint32_t i = 0; i < _numRemoteTalkers; i++)
        RecalculatePriorities(_pPlayerVoiceInfo[i]);
    return kOk;
}

bool CXHVVoiceManager::IsMuted(const _XUID &xuid, uint32_t port) const {
    const CPlayerVoiceInfo *const pInfo = FindPlayerVoiceInfo(xuid);
    return pInfo && pInfo->_isMuted[port];
}

bool CXHVVoiceManager::IsRemoteMuted(const _XUID &xuid, uint32_t port) const {
    const CPlayerVoiceInfo *const pInfo = FindPlayerVoiceInfo(xuid);
    return pInfo && pInfo->_isRemoteMuted[port];
}

bool CXHVVoiceManager::IsTalking(const _XUID &xuid) const {
    return _pXHVEngine && _pXHVEngine->IsTalking(xuid) && FindPlayerVoiceInfo(xuid);
}

_XUID CXHVVoiceManager::XuidFromAddressAndPort(uint32_t addr, unsigned short wPort) {
    return {{static_cast<uint64_t>(addr) << 32 | wPort}, 0};
}

HRESULT CXVoiceHandler::CommunicatorStatusUpdate(uint32_t, _XHV_VOICE_COMMUNICATOR_STATUS status) {
    CNetManager::Get().SetVoicePuckIn(status == XHV_VOICE_COMMUNICATOR_STATUS_INSERTED);
    return kOk;
}

// The original also said nothing to anybody while the second player of the list was muted, a leftover of games for two:
// CNetSocket::SendVoiceToAllPlayers leaves out just those who are.
HRESULT CXVoiceHandler::LocalChatDataReady(uint32_t, uint32_t dwSize, void *pData) {
    if (!_isInit || dwSize > kVoicePacketBytes)
        return kOk;
    CNetVoiceManager &voice = CNetManager::Get()._voice;
    if (voice.IsLocalPlayerMuted())
        return kFalse;
    CXVoicePacket packet;
    packet._size = static_cast<unsigned short>(dwSize);
    std::memcpy(packet._data, pData, dwSize);
    _outgoing.AddPacket(packet);
    if (_outgoing.IsFull())
        voice.SendVoice();
    return kOk;
}

HRESULT CXVoiceHandler::VoiceMailStopped(uint32_t) {
    return kOk;
}

HRESULT CXVoiceHandler::VoiceMailDataReady(uint32_t, uint32_t, uint32_t) {
    return kOk;
}

CXVoiceHandler::CXVoiceHandler() : _isInit(false), _outgoing() {}

CXVoiceHandler::~CXVoiceHandler() {
    _isInit = false;
}

bool CXVoiceHandler::Init() {
    ResetVoicePacket();
    return _isInit = true;  // inlined
}

void CXVoiceHandler::Kill() {
    _isInit = false;  // inlined
}

bool CXVoiceHandler::HasData() {
    return _outgoing._numPackets != 0;  // inlined
}

void CXVoiceHandler::ResetVoicePacket() {
    _outgoing.Reset();  // inlined
}

CNetVoicePacket CXVoiceHandler::GetVoicePacket() {
    return CNetVoicePacket(_outgoing);
}

void CXVoicePacketHelper::Reset() {
    _numPackets = 0;  // inlined
}

bool CXVoicePacketHelper::IsFull() const {
    return _numPackets >= std::size(_voicePackets);  // inlined
}

unsigned short CXVoicePacketHelper::GetSize() const {
    return _numPackets ? _voicePackets[0]._size : 0;  // inlined
}

void CXVoicePacketHelper::AddPacket(const CXVoicePacket &packet) {
    if (IsFull())  // inlined
        Reset();
    _voicePackets[_numPackets++] = packet;
}

HRESULT ITitleXHV::LocalChatDataReady(uint32_t, uint32_t, void *) {
    return kOk;  // inlined
}

HRESULT ITitleXHV::CommunicatorStatusUpdate(uint32_t, _XHV_VOICE_COMMUNICATOR_STATUS) {
    return kOk;  // inlined
}

HRESULT ITitleXHV::SpeechRecognized(uint32_t, _XHV_SR_ITEM *, uint32_t) {
    return kOk;
}

HRESULT ITitleXHV::MicrophoneRawDataReady(uint32_t, uint32_t, void *, int *) {
    return kOk;
}

HRESULT ITitleXHV::VoiceMailDataReady(uint32_t, uint32_t, uint32_t) {
    return kOk;  // inlined
}

HRESULT ITitleXHV::VoiceMailStopped(uint32_t) {
    return kOk;  // inlined
}

}  // namespace fswth
