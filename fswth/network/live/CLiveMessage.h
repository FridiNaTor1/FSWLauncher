#pragma once
#include "fswth/fwd.h"
#include "fswth/runtime/xbox_types.h"

namespace fswth {

enum ereceivemessagestate : int {
    RECEIVEMESSAGESTATE_NONE, RECEIVEMESSAGESTATE_SUCCESS, RECEIVEMESSAGESTATE_FAILED, RECIEVEMESSAGESTATE_RESULTS,
    RECEIVEMESSAGESTATE_DETAILS, RECEIVEMESSAGESTATE_DOWNLOADVOICE,
};
enum ethreestate : int {
    THREESTATE_NONE, THREESTATE_SUCCESS, THREESTATE_FAILED, THREESTATE_NUM,
};

class CLiveMessage {
public:
    bool Init(const uint32_t ControllerID);
    uint32_t GetNumMessages() const;
    bool IsInviteReceivedFromFriend(const uint32_t friendindex) const;
    uint32_t GetMessageIndexFromFriendIndex(const uint32_t friendindex);
    uint32_t GetSummary(const uint32_t MessageIndex, unsigned short *poutwszSummary, const uint32_t MaxSummarySize);
    bool HasNewMessages() const;
    bool HasMessages() const;
    void SetMessage(const _XUID &xuid, const emessagetype, const unsigned short *, uint32_t);
    bool IsReceived() const;
    emessagetype GetMessageType() const;
    const unsigned short *GetMessage() const;
    const char *GetFrom() const;
    bool IsCrossGameInvite() const;
    void SendFriendRequest();
    void SendGameInvite();
    void SendMessage();
    void Send();
    void Receive(const uint32_t MessageIndex);
    void Delete(const uint32_t MessageID, const bool bBlockSender);
    void Cancel();
    void Clear();
    void Revoke();
    bool IsSent() const;
    bool IsSendFailed() const;
    bool IsReceiveFailed() const;
    float GetPercentDone() const;
    bool RecordVoiceMail();
    void ReplayVoiceMail();
    void StopVoiceMail();
    void Update();
    bool IsGameInvite() const;
    bool IsFriendRequest() const;
    bool IsVoiceMailAttached() const;
    CLiveMessage();
    ~CLiveMessage();
    void AttachMessage();
    void AttachVoiceMail();
    uint32_t GetNumVoiceProperties() const;
    bool ProcessSendMessage();
    bool ProcessReceiveMessage();
    bool ProcessRevokeMessage();

    _XONLINE_MSG_SUMMARY _MessageSummaries[125];
    uint32_t _NumMessages;
    uint32_t _ControllerID;
    XONLINE_MSG_HANDLE__ *_hMessage;
    XONLINETASK_HANDLE__ *_hSendTask;
    XONLINETASK_HANDLE__ *_hReceiveTask;
    XONLINETASK_HANDLE__ *_hDownloadTask;
    XONLINETASK_HANDLE__ *_hRevokeTask;
    ethreestate _SendMessageState;
    ereceivemessagestate _ReceiveMessageState;
    ethreestate _RevokeMessageState;
    _XUID _ToUser;
    _XONLINE_MSG_SUMMARY _MessageSummary;
    _XONLINE_MSG_SEND_RESULT _SendResult;
    emessagetype _MessageType;
    uint32_t _dwNumProperties;
    uint32_t _dwPercentDone;
    unsigned short _wszMessage[256];
    uint32_t _Language;
    uint32_t _dwVoiceBufferSize;
    unsigned char *_pVoiceBuffer;
    bool _bNewMessage : 1;
    bool _bInvalidate : 1;
};

}  // namespace fswth
