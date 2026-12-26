#pragma once
#include "fswth/fwd.h"
#include "fswth/runtime/xbox_types.h"

namespace fswth {

class CLiveFriends {
public:
    bool IsInit() const;
    uint32_t GetCount() const;
    const _XONLINE_FRIEND &operator[](const uint32_t index) const;
    CNetUserID GetFriendUserID(const uint32_t index) const;
    uint32_t GetFriendIndex(const CNetUserID &UserID) const;
    uint32_t GetFriendIndex(const _XUID &xuid) const;
    const _XONLINE_FRIEND *GetFriend(const _XUID &xuid) const;
    bool Init(const int32_t controllerID);
    void Kill();
    bool Update();
    bool Release();
    bool IsFriendOnline(const uint32_t index) const;
    bool IsFriendPlaying(const uint32_t index, wchar *poutTitleName, const uint32_t TitleNameBufferSize) const;
    bool PlayingTogether(const uint32_t index) const;
    bool IsRequestSentToFriend(const uint32_t index) const;
    bool IsRequestSentToFriend(const CNetUserID &userID) const;
    bool IsRequestReceivedFromFriend(const uint32_t index) const;
    bool IsInviteAccepted(const uint32_t index) const;
    bool IsInviteRejected(const uint32_t index) const;
    bool IsInviteReceivedFromFriend(const uint32_t index) const;
    bool IsInviteSentToFriend(const uint32_t index) const;
    bool IsCrossGameInvite(const uint32_t index) const;
    bool IsFriendVoiceEnabled(const uint32_t index) const;
    bool IsAlreadyFriend(const CNetUserID &UserID) const;
    bool AddFriend(const CNetUserID &UserID);
    bool Reply(const _XONLINE_FRIEND &Friend, XONLINE_REQUEST_ANSWER_TYPE reply);
    bool RemoveFriend(const _XONLINE_FRIEND &Friend);
    bool AcceptRequest(const _XONLINE_FRIEND &Friend);
    bool RejectRequest(const _XONLINE_FRIEND &Friend, bool block);
    bool WithdrawRequest(const _XONLINE_FRIEND &Friend);
    bool JoinFriendsGame(const _XONLINE_FRIEND &Friend, bool reboot);
    bool GameInvite(const XNKID &sessionID, const _XONLINE_FRIEND &Friend);
    bool AnswerGameInvite(const _XONLINE_FRIEND &Friend, XONLINE_GAMEINVITE_ANSWER_TYPE answer);
    bool RevokeGameInvite(const XNKID &sessionID, const _XONLINE_FRIEND &Friend);
    bool RevokeAllInvites(const XNKID &sessionID);
    CLiveFriends(const CLiveFriends &) = default;
    CLiveFriends();
    ~CLiveFriends();
    CLiveFriends &operator=(const CLiveFriends &) = default;

    _XONLINE_FRIEND _friendsArray[100];
    XONLINETASK_HANDLE__ *_hEnumerate;
    uint32_t _count;
    int32_t _controllerID;
    bool _isInit;
    uint32_t _seen;  // the revision of the service's list this one was made from
};

}  // namespace fswth
