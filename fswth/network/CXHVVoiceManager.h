#pragma once
#include "fswth/fwd.h"
#include "fswth/runtime/xbox_types.h"
#include "fswth/runtime/xhv.h"

namespace fswth {

// 10 bytes on the console, five of them in a packet over the network; here what the codec made, one at a time (xhv.h)
struct CXVoicePacket {
    unsigned short _size;
    char _data[kVoicePacketBytes];
};

struct CXVoicePacketHelper {
    void Reset();
    bool IsFull() const;
    unsigned short GetSize() const;
    void AddPacket(const CXVoicePacket &);

    unsigned char _numPackets;
    CXVoicePacket _voicePackets[1];
};

struct ITitleXHV {
    virtual HRESULT LocalChatDataReady(uint32_t, uint32_t, void *);
    virtual HRESULT CommunicatorStatusUpdate(uint32_t, _XHV_VOICE_COMMUNICATOR_STATUS);
    virtual HRESULT SpeechRecognized(uint32_t dwLocalPort, _XHV_SR_ITEM *pSRArray, uint32_t dwSRItemsCount);
    virtual HRESULT MicrophoneRawDataReady(uint32_t dwLocalPort, uint32_t dwSize, void *pData, int *pVoiceDetected);
    virtual HRESULT VoiceMailDataReady(uint32_t, uint32_t, uint32_t);
    virtual HRESULT VoiceMailStopped(uint32_t);
};

struct CPlayerVoiceInfo {
    _XUID _xuid;
    uint32_t _priority[1];
    bool _isMuted[1];
    bool _isRemoteMuted[1];
};

class CXHVVoiceManager {
public:
    CXHVVoiceManager();
    ~CXHVVoiceManager();
    CXHVVoiceManager(const CXHVVoiceManager &) = delete;
    CXHVVoiceManager &operator=(const CXHVVoiceManager &) = delete;
    HRESULT Initialize(const _XHV_RUNTIME_PARAMS &params, ITitleXHV *pTitleXHV);
    HRESULT Shutdown();
    HRESULT DoWork();
    HRESULT GetLocalTalkerStatus(uint32_t port, _XHV_LOCAL_TALKER_STATUS *pLocalTalkerStatus);
    HRESULT SetProcessingMode(uint32_t port, bool bVoiceChat);
    HRESULT SubmitIncomingVoicePacket(const _XUID &xuid, const void *pvData, uint32_t dwSize);
    HRESULT RegisterRemoteTalker(const _XUID &xuid);
    HRESULT UnregisterRemoteTalker(const _XUID &xuid);
    HRESULT ClearRemoteTalkers();
    HRESULT ClearLocalTalkers();
    HRESULT SetRemoteTalkerPriority(const _XUID &xuid, uint32_t port, uint32_t priority);
    HRESULT SetMute(const _XUID &xuid, uint32_t port, bool bMuted);
    HRESULT SetRemoteMute(const _XUID &xuid, uint32_t port, bool bRemoteMuted);
    HRESULT SetVoiceThroughSpeakers(bool bVoiceThroughSpeakers);
    bool IsMuted(const _XUID &xuid, uint32_t port) const;
    bool IsRemoteMuted(const _XUID &xuid, uint32_t port) const;
    bool IsTalking(const _XUID &xuid) const;
    static _XUID XuidFromAddressAndPort(uint32_t addr, unsigned short wPort);

    CPlayerVoiceInfo *FindPlayerVoiceInfo(const _XUID &xuid) const;
    HRESULT RecalculatePriorities(const CPlayerVoiceInfo &info);

    XHVEngine *_pXHVEngine;
    bool _isInit;
    uint32_t _numLocalTalkers;
    uint32_t _maxRemoteTalkers;
    uint32_t _numRemoteTalkers;
    CPlayerVoiceInfo *_pPlayerVoiceInfo;
    bool _isVoiceThroughSpeakersEnabled;
    int _bRecordingNow;
    int _bPlayingNow;
    uint32_t _dwVoiceMailPort;
    uint32_t _dwVoiceMailDuration;
    uint32_t _dwVoiceMailBufferSize;
    unsigned char *_pVoiceMailBuffer;
    int _bOutputToSpeakers;
    void *_ProcessingMode;
};

class CXVoiceHandler : public ITitleXHV {
public:
    virtual HRESULT CommunicatorStatusUpdate(uint32_t dwPort, _XHV_VOICE_COMMUNICATOR_STATUS status) override;
    virtual HRESULT LocalChatDataReady(uint32_t dwPort, uint32_t dwSize, void *pData) override;
    virtual HRESULT VoiceMailStopped(uint32_t dwLocalPort) override;
    virtual HRESULT VoiceMailDataReady(uint32_t dwLocalPort, uint32_t dwDuration, uint32_t dwSize) override;
    CXVoiceHandler(const CXVoiceHandler &) = default;
    CXVoiceHandler();
    ~CXVoiceHandler();
    bool Init();
    void Kill();
    bool HasData();
    CNetVoicePacket GetVoicePacket();
    void ResetVoicePacket();
    CXVoiceHandler &operator=(const CXVoiceHandler &) = default;

    bool _isInit;
    CXVoicePacketHelper _outgoing;
};

extern CPlayerVoiceInfo s_PlayerVoiceInfo[8];

}  // namespace fswth
