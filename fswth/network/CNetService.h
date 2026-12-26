#pragma once
#include "fswth/fwd.h"

namespace fswth {

class CNetService {
public:
    static CNetService &Get();
    virtual void Update() = 0;
    virtual bool HostGame() = 0;
    virtual bool JoinGame(const CNetGameSearchResult &) = 0;
    virtual bool IsMatchCreated() = 0;
    virtual bool CreateMatch(CRC, uint32_t, uint32_t, uint32_t, bool) = 0;
    virtual bool QuickMatch(CRC, uint32_t, uint32_t, uint32_t) = 0;
    virtual bool QuickMatchUpdate() = 0;
    virtual void QuickMatchCancel() = 0;
    virtual CQuickMatchQueryResults &GetQuickMatchResult() = 0;
    virtual bool OptiMatch(CRC, uint32_t, uint32_t, uint32_t) = 0;
    virtual bool OptiMatchUpdate() = 0;
    virtual void OptiMatchCancel() = 0;
    virtual bool CloseMatch() = 0;
    virtual COptiMatchQueryResults &GetOptiMatchResult() = 0;
    virtual bool EndMatch(const bool) = 0;
    virtual bool DownloadStats() = 0;
    virtual bool DownloadStatsUpdate() = 0;
    virtual bool UploadStats() = 0;
    virtual bool UploadStatsUpdate() = 0;
    virtual bool IsLoggedIn() const = 0;
    virtual bool IsLoginFailed() const = 0;
    virtual bool Login() = 0;
    virtual bool SignOut() = 0;
    virtual void Kill() = 0;
    virtual CNetUserID GetFriendUserID(const uint32_t) const = 0;
    virtual uint32_t GetFriendIndex(const CNetUserID &) const = 0;
    virtual uint32_t GetFriendsCount() const = 0;
    virtual bool IsFriendOnline(const uint32_t) const = 0;
    virtual bool IsAlreadyFriend(const CNetUserID &) const = 0;
    virtual bool AddFriend(const CNetUserID &) = 0;
    virtual bool RemoveFriend(const uint32_t) = 0;
    virtual bool AcceptRequest(const uint32_t) = 0;
    virtual bool RejectRequest(const uint32_t, const bool) = 0;
    virtual bool WithdrawRequest(const uint32_t) = 0;
    virtual bool WithdrawRequest(const CNetUserID &) = 0;
    virtual bool SendGameInvite(const uint32_t) = 0;
    CNetService(const CNetService &) = default;
    CNetService();
    virtual ~CNetService();
    CNetService &operator=(const CNetService &) = default;
};

}  // namespace fswth
