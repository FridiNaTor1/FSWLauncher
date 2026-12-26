#pragma once
#include "fswth/fwd.h"
#include "fswth/network/CNetState.h"
#include "fswth/network/CNetTimer.h"
#include "fswth/runtime/xbox_types.h"

namespace fswth {

enum emessagetype : int {
    MESSAGETYPE_NONE, MESSAGETYPE_FRIENDREQUEST, MESSAGETYPE_GAMEINVITE, MESSAGETYPE_CUSTOM,
};

class CNetStateXbox : public CNetState {
public:
    typedef CNetState SuperClass;

    CNetStateXbox(const CNetStateXbox &) = default;
    CNetStateXbox();
    virtual ~CNetStateXbox();
    const CLiveAccounts *ChooseAccountGetData() const;
    const _XONLINE_USER *GetLoggedInUser() const;
    const CLiveFriends &GetFriends() const;
    bool HasReplyToInvite() const;
    bool HasPendingMessage() const;
    virtual bool IsSessionJoinable() const override;
    bool IsFriendPlaying(const uint32_t index, wchar *poutTitleName, const uint32_t TitleNameBufferSize) const;
    bool PlayingTogether(const uint32_t index) const;
    virtual bool IsRequestSentToFriend(const uint32_t index) const override;
    virtual bool IsRequestSentToFriend(const CNetUserID &userID) const override;
    bool IsRequestReceivedFromFriend(const uint32_t index) const;
    bool IsInviteAccepted(const uint32_t index) const;
    bool IsInviteRejected(const uint32_t index) const;
    bool IsInviteReceivedFromFriend(const uint32_t index) const;
    bool IsInviteSentToFriend(const uint32_t index) const;
    bool IsCrossGameInvite(const uint32_t index) const;
    bool IsAcceptedCrossGameInvite() const;
    bool IsFriendVoiceEnabled(const uint32_t index) const;
    bool IsCommunicatorInserted() const;
    bool IsVoiceAllowed() const;
    bool WithdrawGameInvite(const uint32_t index);
    bool AcceptGameInvite(const uint32_t index);
    bool IsFriendsGameJoinable(const uint32_t index);
    bool JoinFriendsGame(const uint32_t index);
    bool DeclineGameInvite(const uint32_t index);
    bool RemoveGameInvite(const uint32_t index);
    virtual bool IsMuted(const CNetUserID &UserID) override;
    virtual bool SetMute(const CNetUserID &UserID, bool bMute) override;
    bool SendFeedback(const CNetUserID &rUserID, XONLINE_FEEDBACK_TYPE feedback);
    void SetRecipient(const uint32_t index);
    void SetMessage(const emessagetype, const wchar *, uint32_t);
    virtual void Update(const enetstateevent, const uint32_t, const void *) override;
    bool IsAutoLogonAllowed() const;
    bool IsSilentLogon() const;
    bool IsSilentLogonError() const;
    bool IsSilentPasscodeRequired() const;
    bool IsDisplayLiveError() const;
    bool IsShowCrossGameInviteNotice() const;
    void NetworkErrorPreInit();
    virtual void ProcessStates(const bool bIntermezzo, const uint32_t Branch) override;
    void CreateAccountInit();
    void CreateAccountUpdate(const enetstateevent, const uint32_t, const void *);
    void DownloadableContentInit();
    void DownloadableContentUpdate(const enetstateevent, const uint32_t, const void *);
    void ChooseAccountInit();
    void ChooseAccountUpdate(const enetstateevent, const uint32_t, const void *);
    void PassCodeInit();
    void PassCodeUpdate(const enetstateevent, const uint32_t, const void *);
    void SilentLoginInit();
    void SilentLoginUpdate(const enetstateevent, const uint32_t, const void *);
    void RestoreLoginInit();
    void RestoreLoginUpdate(const enetstateevent, const uint32_t, const void *);
    void FriendsListInit();
    void FriendsListUpdate(const enetstateevent, const uint32_t, const void *);
    void FriendsListExitInit();
    void FriendsListExitUpdate(const enetstateevent, const uint32_t, const void *);
    void FriendsLeaveGameInit();
    void FriendsLeaveGameUpdate(const enetstateevent, const uint32_t, const void *);
    void MessageSendInit();
    void MessageSendUpdate(const enetstateevent, const uint32_t, const void *);
    void MessageReceiveInit();
    void MessageReceiveUpdate(const enetstateevent, const uint32_t, const void *);
    void MessageRecordInit();
    void MessageRecordUpdate(const enetstateevent, const uint32_t, const void *);
    void MessagePostRecordInit();
    void MessagePostRecordUpdate(const enetstateevent, const uint32_t, const void *);
    void MessageReplayInit();
    void MessageReplayUpdate(const enetstateevent, const uint32_t, const void *);
    void JoinGameFromInviteInit();
    void JoinGameFromInviteUpdate(const enetstateevent, const uint32_t, const void *);
    void NetworkErrorInit();
    void NetworkErrorUpdate(const enetstateevent, const uint32_t, const void *);
    void FactionSelectionInit();
    void FactionSelectionUpdate(const enetstateevent, const uint32_t, const void *);
    void CrossInviteMessageInit();
    void CrossInviteMessageUpdate(const enetstateevent, const uint32_t, const void *);
    CNetStateXbox &operator=(const CNetStateXbox &) = default;

    bool _bHasReplyToInvite : 1;
    bool _bHasPendingMessage : 1;
    bool _bTitleUpdate : 1;
    bool _bNetworkErrorProceed : 1;
    bool _bGamePaused : 1;
    bool _bShellActive : 1;
    bool _bJoinFriendsGame : 1;
    bool _bDisplayLiveError : 1;
    bool _bNetworkErrorInit : 1;
    bool _bShowCrossGameInviteNotice : 1;
    bool _bNotificationClear : 1;
    bool _bFriendsList : 1;
    CNetTimer _NotificationTimer;
    enetstatestatus _NetworkErrorPreInitStatus;
    uint32_t _NetworkErrorInterrupted;
    _XONLINE_FRIEND _Friend;
    _XONLINE_USER _User;
    uint32_t _dwLaunchReason;
};

void BootToDash(uint32_t dwReason);

}  // namespace fswth
