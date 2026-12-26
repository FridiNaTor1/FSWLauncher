#pragma once
#include "fswth/fwd.h"
#include "fswth/network/CNetSocket.h"
#include "fswth/network/CNetTimer.h"
#include "fswth/network/CXHVVoiceManager.h"
#include "fswth/runtime/xbox_types.h"

namespace fswth {

struct CVoiceMaskPreset {
    wchar *_pStrLabel;
    _XHV_VOICE_MASK _voiceMask;
};

struct CNetGameState {
    void Clear();

    uint32_t _primaryGamepadIndex : 2;
    bool _isHost : 1;
    bool _isLANGame : 1;
    bool _isLocalPlayerMuted : 1;
    bool _isRemotePlayerMuted : 1;
    bool _isVoiceThroughSpeakers : 1;
    XNKID _xnOldSessionID;
};

class CNetVoiceManager {
public:
    CNetVoiceManager();
    ~CNetVoiceManager();
    bool Setup(bool initXHV);
    void Reset();
    void Store(CNetGameState &netGameState) const;
    void Restore(const CNetGameState &netGameState);
    void Update();
    void StartVoice();
    void AddPlayer(const CNetPlayer &player);
    void RemovePlayer(const CNetPlayer &player);
    bool SendVoice();
    bool IsVoicePuckIn();
    void SetVoicePuckIn(const bool in);
    bool IsRemoteVoicePuckIn();
    void SetRemoteVoicePuckIn(const bool in);
    bool SetVoiceMask(const uint32_t index);
    bool IsPeerTalking(const uint32_t index);
    bool IsLocalPlayerMuted();
    void SetLocalPlayerMuted(const bool bMuted);
    bool IsRemotePlayerMuted(const uint32_t index);
    void SetRemotePlayerMuted(const uint32_t index, const bool bMuted);
    CXHVVoiceManager &GetXHVVoiceManager();
    void UpdateWhereVoiceIsHeard();
    bool DoSends();
    bool DoRecvs();

    bool _isSetup;
    bool _isLocalPlayerMuted;
    bool _isCommunicatorInserted;
    bool _wasCommunicatorInserted;
    bool _isRemoteCommunicatorInserted;
    bool _isVoiceThroughSpeakers;
    CNetTimer _timer;
    CNetSocket _socket;
    CXHVVoiceManager _xhv;
    CXVoiceHandler _xhvHandler;
};

}  // namespace fswth
