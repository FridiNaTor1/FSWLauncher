#pragma once
#include "fswth/fwd.h"
#include "fswth/network/CNetPlayer.h"

namespace fswth {

struct CUIRecentPlayer {
    CUIRecentPlayer(const CNetPlayer *pPlayer);
    CUIRecentPlayer();
    bool operator==(const CUIRecentPlayer &) const;
    const CNetUserID GetUserID() const;
    const char *GetGamertag() const;
    bool ToggleMuted();
    bool IsMuted() const;

    CNetUserID _UserID;
    char _szGamertag[kNameSize];
    bool _bMuted;
};

class CUIRecentPlayerManager {
public:
    enum TFeedback : int {
        eGreatSession, eGoodAttitude, eBadName, eCursing, eScreaming, eCheating, eThreat,
    };

    static void Init();
    static void Cleanup();
    static CUIRecentPlayerManager &Get();
    void AddPlayer(const CUIRecentPlayer &player);
    CUIRecentPlayer &GetPlayer(char *gamerTag);
    CUIRecentPlayer &GetPlayer(const CNetUserID &UserID);
    CUIRecentPlayer &GetPlayer(int index);
    int GetCount();
    void SetCurrentIndex(int);
    int GetCurrentIndex();
    void SetCurrentFeedback(CUIRecentPlayerManager::TFeedback);
    CUIRecentPlayerManager::TFeedback GetCurrentFeedback();
    void RemoveAllPlayers();
    CUIRecentPlayerManager();
    bool FindPlayer(const CUIRecentPlayer &player);
    void RemovePlayer(const CUIRecentPlayer &player);

    CUIRecentPlayer _players[16];
    int _playerCount;
    int _currentIndex;
    CUIRecentPlayerManager::TFeedback _currentFeedback;
    static CUIRecentPlayerManager *_pRPManager;
};

}  // namespace fswth
