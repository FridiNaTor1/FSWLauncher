#include "fswth/network/CNetVoiceManager.h"

#include <iterator>

#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetState.h"
#include "fswth/network/CNetVoicePacket.h"
#include "fswth/network/wire.h"

// Every machine has one voice, its first player's, however many play there.
namespace fswth {

static constexpr uint32_t kSendTime = 20;  // ms

static const CVoiceMaskPreset g_VoiceMasks[2] = {};  // the masks changed the console's codec, there is none here

static _XUID VoiceOf(const CNetPlayer &player) {
    return CXHVVoiceManager::XuidFromAddressAndPort(wire::FirstAt(player._inAddr.S_un.S_addr), 0);
}

// Someone at another machine; two players there are one voice.
static const CNetPlayer *GetRemotePlayer(uint32_t index) {
    CNetGame &game = CNetManager::Get()._game;
    const CNetPlayer *const pPlayer = game.GetNumPlayers() > 1 ? game.GetPlayerByIndex(index) : nullptr;
    return pPlayer && !pPlayer->_bLocal ? pPlayer : nullptr;
}

CNetVoiceManager::CNetVoiceManager()
    : _isSetup(false), _isLocalPlayerMuted(false), _isCommunicatorInserted(false), _wasCommunicatorInserted(false),
      _isRemoteCommunicatorInserted(false), _isVoiceThroughSpeakers(false) {
    Reset();
}

CNetVoiceManager::~CNetVoiceManager() {
    Reset();
}

// initXHV: not at the first call in the original, before the sound was there. The engine here waits for nothing.
bool CNetVoiceManager::Setup(bool initXHV) {
    if (_isSetup)
        return true;
    if (!_socket.Setup(CNetSocket::SOCKET_TYPE_VDP, 1003))
        return false;
    _xhvHandler.Init();
    if (_xhv.Initialize({8, 1}, &_xhvHandler) < 0)
        return false;
    _isSetup = true;
    StartVoice();
    return true;
}

void CNetVoiceManager::StartVoice() {
    if (_xhv._isInit)
        _xhv.SetProcessingMode(0, true);
}

void CNetVoiceManager::Reset() {
    _timer.Start(kSendTime);
    _socket.Close();
    _xhvHandler.Kill();
    _xhv.Shutdown();
    _isSetup = _isLocalPlayerMuted = _isCommunicatorInserted = _wasCommunicatorInserted = _isRemoteCommunicatorInserted = false;
}

void CNetVoiceManager::Store(CNetGameState &netGameState) const {
    netGameState._isLocalPlayerMuted = _isLocalPlayerMuted;
    netGameState._isRemotePlayerMuted = const_cast<CNetVoiceManager *>(this)->IsRemotePlayerMuted(1);
}

void CNetVoiceManager::Restore(const CNetGameState &netGameState) {
    _isLocalPlayerMuted = netGameState._isLocalPlayerMuted;
    SetRemotePlayerMuted(1, netGameState._isRemotePlayerMuted);
}

void CNetVoiceManager::Update() {
    if (!_isSetup)
        return;
    _xhv.DoWork();
    if (!CNetManager::Get()._game.GetLocalPlayer(0))
        return;
    DoSends();
    DoRecvs();
}

bool CNetVoiceManager::DoSends() {
    if (!_isSetup)
        return false;
    if (_timer.IsFinished() && _xhvHandler.HasData())
        SendVoice();
    return true;
}

bool CNetVoiceManager::DoRecvs() {
    if (!_isSetup)
        return false;
    // (the original read 8 packets at most; the host, who passes the others' on, gets more after a level has loaded)
    CNetVoicePacket packet;
    for (int i = 0; i < 64 && _socket.RecvVoice(packet); i++)
        packet.Process(_xhv);
    return true;
}

bool CNetVoiceManager::SendVoice() {
    if (!_isSetup)
        return false;
    if (IsLocalPlayerMuted())
        return true;
    bool bSent = true;
    if (const CNetPlayer *pLocal = CNetManager::Get()._game.GetLocalPlayer(0))
        bSent = _socket.SendVoiceToAllPlayers(_xhvHandler.GetVoicePacket(), *pLocal);
    _xhvHandler.ResetVoicePacket();
    _timer.Restart();
    return bSent;
}

void CNetVoiceManager::AddPlayer(const CNetPlayer &player) {
    if (!_isSetup || player._bLocal)
        return;
    if (_xhv.RegisterRemoteTalker(VoiceOf(player)) >= 0)
        _xhv.SetRemoteTalkerPriority(VoiceOf(player), 0, XHV_PLAYBACK_PRIORITY_MAX);
}

void CNetVoiceManager::RemovePlayer(const CNetPlayer &player) {
    if (!_isSetup || player._bLocal)
        return;
    // Somebody else may still be playing at that machine.
    for (uint32_t i = 0; const CNetPlayer *pOther = CNetManager::Get()._game.GetPlayerByIndex(i); i++)
        if (pOther->_UserID._UniqueID != player._UserID._UniqueID && VoiceOf(*pOther).qwUserID == VoiceOf(player).qwUserID)
            return;
    _xhv.UnregisterRemoteTalker(VoiceOf(player));
}

bool CNetVoiceManager::IsVoicePuckIn() {
    if (!_isSetup || !_xhv._pXHVEngine)
        return false;
    _XHV_LOCAL_TALKER_STATUS status;
    return _xhv.GetLocalTalkerStatus(0, &status) >= 0 && status.communicatorStatus == XHV_VOICE_COMMUNICATOR_STATUS_INSERTED;
}

void CNetVoiceManager::SetVoicePuckIn(const bool in) {
    // The first time: into the headset
    if (!_isCommunicatorInserted && in && !_wasCommunicatorInserted) {
        CNetState::Get()._bVoiceThroughSpeakers = false;
        UpdateWhereVoiceIsHeard();
    }
    _wasCommunicatorInserted |= _isCommunicatorInserted;
    _isCommunicatorInserted = in;
    UpdateWhereVoiceIsHeard();
}

void CNetVoiceManager::UpdateWhereVoiceIsHeard() {
    if (_isSetup)
        _xhv.SetVoiceThroughSpeakers(!_isCommunicatorInserted || CNetState::Get()._bVoiceThroughSpeakers);
}

bool CNetVoiceManager::IsRemoteVoicePuckIn() {
    return _isRemoteCommunicatorInserted;
}

void CNetVoiceManager::SetRemoteVoicePuckIn(const bool in) {
    _isRemoteCommunicatorInserted = in;
}

// STAND-IN: the console's codec could change a voice (deep, robot); nothing in the game asks for it
bool CNetVoiceManager::SetVoiceMask(const uint32_t index) {
    return _isSetup && index < std::size(g_VoiceMasks);
}

bool CNetVoiceManager::IsPeerTalking(const uint32_t index) {
    const CNetPlayer *const pPlayer = _xhv._isInit ? GetRemotePlayer(index) : nullptr;
    return pPlayer && _xhv.IsTalking(VoiceOf(*pPlayer));
}

bool CNetVoiceManager::IsLocalPlayerMuted() {
    if (!_xhv._isInit)
        return false;
    const CNetPlayer *const pLocal = CNetManager::Get()._game.GetLocalPlayer(0);
    return _isLocalPlayerMuted || (pLocal && pLocal->IsVoiceBanned());
}

void CNetVoiceManager::SetLocalPlayerMuted(const bool bMuted) {
    if (_xhv._isInit)
        _isLocalPlayerMuted = bMuted;
}

bool CNetVoiceManager::IsRemotePlayerMuted(const uint32_t index) {
    const CNetPlayer *const pPlayer = _xhv._isInit ? GetRemotePlayer(index) : nullptr;
    return pPlayer && (_xhv.IsMuted(VoiceOf(*pPlayer), 0) || pPlayer->IsVoiceBanned());
}

void CNetVoiceManager::SetRemotePlayerMuted(const uint32_t index, const bool bMuted) {
    if (const CNetPlayer *const pPlayer = _xhv._isInit ? GetRemotePlayer(index) : nullptr)
        _xhv.SetMute(VoiceOf(*pPlayer), 0, bMuted);
}

CXHVVoiceManager &CNetVoiceManager::GetXHVVoiceManager() {
    return _xhv;  // inlined
}

void CNetGameState::Clear() {
    *this = CNetGameState();  // inlined
}

}  // namespace fswth
