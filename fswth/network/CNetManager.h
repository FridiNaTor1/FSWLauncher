#pragma once
#include <string>
#include <utility>
#include <vector>

#include "fsw/network/way.h"
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/network/CNetCommandSet.h"
#include "fswth/network/CNetGame.h"
#include "fswth/network/CNetLag.h"
#include "fswth/network/CNetPlayer.h"
#include "fswth/network/CNetQueue.h"
#include "fswth/network/CNetRetransmitSocket.h"
#include "fswth/network/CNetSocket.h"
#include "fswth/network/CNetSyncHash.h"
#include "fswth/network/CNetTimeout.h"
#include "fswth/network/CNetTimer.h"
#include "fswth/network/CNetVoiceManager.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/xbox_types.h"

namespace fswth {

enum MULTIPLAYER_GAME_STATE : int {
    MULTIPLAYER_GAME_STATE_NONE, MULTIPLAYER_GAME_STATE_GAME_SEARCH, MULTIPLAYER_GAME_STATE_REQUEST_JOIN,
    MULTIPLAYER_GAME_STATE_IN_LOBBY, MULTIPLAYER_GAME_STATE_NET_TIME_SYNC, MULTIPLAYER_GAME_STATE_CONNECTING,
    MULTIPLAYER_GAME_STATE_IN_GAME,
};
enum TConnectionQualityType : int {
    eConnectionQuality_Any, eConnectionQuality_Poor, eConnectionQuality_Fair, eConnectionQuality_Good,
    eConnectionQuality_Great,
};

struct XNQOSINFO {
    unsigned char bFlags;
    unsigned char bReserved;
    unsigned short cProbesXmit;
    unsigned short cProbesRecv;
    unsigned short cbData;
    unsigned char *pbData;
    unsigned short wRttMinInMsecs;
    unsigned short wRttMedInMsecs;
    uint32_t dwUpBitsPerSec;
    uint32_t dwDnBitsPerSec;
};

class COptiMatchResult {
public:
    uint64_t LevelCRC;
    unsigned short GameName[33];
    uint64_t GameType;
    uint64_t Settings;
    XNKID SessionID;
    XNKEY KeyExchangeKey;
    XNADDR HostAddress;
    uint32_t PublicOpen;
    uint32_t PrivateOpen;
    uint32_t PublicFilled;
    uint32_t PrivateFilled;
    XNQOSINFO *pQosInfo;
};

class CQuickMatchResult {
public:
    uint64_t LevelCRC;
    uint64_t Settings;
    unsigned short GameName[33];
    uint64_t GameType;
    XNKID SessionID;
    XNKEY KeyExchangeKey;
    XNADDR HostAddress;
    uint32_t PublicOpen;
    uint32_t PrivateOpen;
    uint32_t PublicFilled;
    uint32_t PrivateFilled;
    XNQOSINFO *pQosInfo;
};

class CNetGameSearchResult {
public:
    CNetGameSearchResult(const CNetGameSearchResult &) = default;
    CNetGameSearchResult();
    ~CNetGameSearchResult();
    const wchar *GetGameName() const;
    bool IsLocked() const;
    uint32_t GetNumPlayers() const;
    uint32_t GetMaxPlayers() const;
    CRC GetLevel() const;
    TConnectionQualityType GetQuality() const;
    CQuickMatchResult *GetQuickMatchResult() const;
    COptiMatchResult *GetOptiMatchResult() const;
    void SetGameName(const wchar *);
    void SetLocked(const bool);
    void SetNumPlayers(const uint32_t);
    void SetMaxPlayers(const uint32_t);
    void SetLevel(const CRC);
    void SetQuality(const TConnectionQualityType);
    void SetQuickMatchResult(CQuickMatchResult *);
    void SetOptiMatchResult(COptiMatchResult *);
    CNetGameSearchResult &operator=(const CNetGameSearchResult &) = default;

    wchar _wszGameName[32];
    bool _bLocked;
    bool _bAllowSpectators;
    uint32_t _NumPlayers;
    uint32_t _MaxPlayers;
    CRC _crcLevel;
    in_addr _inAddr;
    TConnectionQualityType _Quality;
    fsw::warriorspy::Quality::Kind _sure = fsw::warriorspy::Quality::Kind::Sure;  // not in the original: how much is known of it
    CQuickMatchResult *_pQuickMatchResult;
    COptiMatchResult *_pOptiMatchResult;
    CNetTimer _silent;  // not in the original: since the host's last answer on the local network
    uint32_t _roundTrip = 0;  // not in the original: the shortest of its answers there, ms
};

class CNetGameSearch {
public:
    CNetGameSearch(const CNetGameSearch &) = default;
    CNetGameSearch();
    ~CNetGameSearch();
    void Remove(const uint32_t index);
    void AddLAN(const CNetGame &rGame, uint32_t roundTrip);
    void AddMatch(CQuickMatchResult *pResult);
    void AddMatch(COptiMatchResult *pResult);
    const CNetGameSearchResult &Get(const uint32_t index) const;
    void SetGame(const uint32_t index);
    void Reset();
    uint32_t GetCount() const;
    CNetGameSearch &operator=(const CNetGameSearch &) = default;

    uint32_t _GameSelected;
    uint32_t _Count;
    CNetGameSearchResult _Result[16];
};

class CNetManager {
public:
    struct FrameLockStats {
        uint32_t _tnow;
        uint32_t _tlast;
        uint32_t _behind;
    };

    static CNetManager &Get();
    bool Init();
    void Cleanup();
    void Reset();
    void AfterLoading();
    bool BeforePicture();  // not in the original: these two around a mission's pictures. True: it is the first one
    void AfterPicture();
    uint32_t GetVersion() const;
    bool GetLinkStatus() const;
    void UpdateHandshake();
    void Update();
    CNetGame &GetGame();
    bool IsGamePaused() const;
    bool IsInLobby() const;
    bool IsRequestJoin() const;
    bool IsInGame() const;
    bool FrameLock_Begin();
    void FrameLock_End();
    bool CreateMatch(const CRC, const bool);
    bool CreateMatchUpdate();
    void CreateMatchCancel();
    bool IsMatchCreated() const;
    bool QuickMatch(const CRC, const bool);
    bool QuickMatchUpdate();
    void QuickMatchCancel();
    bool OptiMatch(const CRC, const bool);
    bool OptiMatchUpdate();
    void OptiMatchCancel();
    const CNetGameSearch &GetGameSearch() const;
    void JoinGame(const CNetGameSearchResult &GameResult);
    void LeaveGame();
    bool JoinInternetGame(CNetGame &game);
    bool BeginInternetGame();
    bool EndInternetGame();
    bool KickPeer(const CNetUserID &rUserID);
    bool DropPlayer();
    void CancelDropPlayer();
    bool Redeploy(CRC nextLevelCRC, bool isSavepoint);
    void SetMission(CRC level, bool bSavepoint, uint32_t content);
    bool ReceiveSave();
    static int s_nPatience;                  // so many ms without a word, and a machine is given up; only the tests change it
    static void (*s_pFirstPicture)();        // for tests: a machine that takes longer for the first picture of a level
    bool _bFirstPicture = false;
    static void (*s_OnSave)(std::string &);  // the tests: what a guest makes of the host's save
    bool IsGameStarted();
    bool IsGameSearchFailed();
    void ClearTimeout();
    void Send(CNetCommandSet &set);
    bool IsGameSynced() const;
    void SetSynced(bool);
    void UpdateGameSync();
    bool SendSkipCinematic();
    bool IsSkipping() const;
    bool IsHost() const;
    bool IsLANGame() const;
    uint32_t GetHostTime() const;
    void SetHostTime(uint32_t);
    const CNetLag &GetLag() const;
    CNetVoiceManager &GetVoiceManager();
    bool IsAllowCancelReady() const;
    bool IsBeginGame() const;
    bool IsLobbyChanged() const;
    void SetLobbyChanged(const bool);
    bool IsProcessLobby() const;
    void SetProcessLobby(const bool);
    void ClearLobbyFlags();
    void SetPriorityChanged(const bool);
    bool GetPriorityChanged() const;
    void SetVoicePuckIn(bool in);
    bool WasIKicked();
    void ClearKickedStatus();
    void CancelRestore();
    void ContinueFromSavepointHandling(bool saved);
    void RebootForSaves();
    void UpdateLANGameSearch();
    void UpdateInLobby();
    void UpdateLinkStatus();
    void RemoveRemotePlayer(const uint32_t index);
    void Ban(const CNetUserID &rUserID);
    bool IsBanned(const CNetUserID &rUserID) const;
    void ClearBan(const CNetUserID &rUserID);
    CNetManager(const CNetManager &) = delete;
    CNetManager &operator=(const CNetManager &) = delete;
    CNetManager();
    ~CNetManager();
    void UpdateSinglePlayer();
    void UpdateKeepAlive();
    void AcceptClient(const CNetHandshake &handshake, sockaddr_in &clientAddr);
    void UpdateStartNewGame();
    void ProcessHandshakeRequestJoin(const CNetHandshake &rHandshake, sockaddr_in &clientAddr);
    bool SendRequestJoin();
    void ClearTurns();
    void AddSet(const CNetCommandSet &set);
    void SendToMachines(const CNetHandshake &rHandshake, const CNetPlayer *pExcept);
    void UpdateRequestJoin();
    void UpdateTimeSync();
    void UpdateMultiPlayer();
    void ExecuteCommands();
    uint32_t GetNumRemotePlayers() const;
    void UpdateDropPlayer();
    void UpdateGameStateUpload();
    void UpdateGameStateDownload();
    void UpdateGameState();
    bool WaitForHandshake(CNetTimeout::REASON Reason, unsigned char type);
    bool TimeSync_HostWaitClient(sockaddr_in &peerAddr);
    bool TimeSync_HostStartGame(sockaddr_in &peerAddr);
    bool TimeSync_ClientFinishLoading(sockaddr_in &peerAddr);
    bool TimeSync_ClientWaitStartGame(sockaddr_in &peerAddr);
    bool ProcessMessages(const CNetHandshake &handshake, sockaddr_in &clientAddr);
    void ProcessReplayPackets();
    void ProcessNetworkPackets();
    bool ProcessInGameMessages(const CNetHandshake &handshake);
    void ProcessAllMessages();
    void SendCommands();
    void SendHeartbeat();
    bool SendFindGame();
    bool SendHandshakeToAllPlayers(const CNetHandshake &rHandshake);
    bool SendNewClient();
    void ProcessHandshakeNewClient(const CNetHandshake &rHandshake);
    bool SendConnected(const CNetPlayer *pPlayerA, const CNetPlayer *pPlayerB);
    void ProcessHandshakeConnected(const CNetHandshake &rHandshake);
    bool SendLobby(const bool bReady, const bool bCancelReady, const bool bAllowCancelReady, const bool bBeginGame,
            CNetPlayer *pToPlayer);
    void ProcessHandshakeLobby(const CNetHandshake &rHandshake);
    bool SendLeftGame();
    bool TakeLeft(uint32_t uniqueID);  // whether he said that he goes; asked once
    void ProcessHandshakeLeftGame(const CNetHandshake &rHandshake);
    bool SendChatMessage(const char *pszMessage);
    void ProcessHandshakeChatMessage(const CNetHandshake &rHandshake);
    bool SendDropPlayer(const uint32_t UniqueID);
    void ProcessHandshakeDropPlayer(const CNetHandshake &rHandshake);
    void SendKeepAlive();
    void ProcessHandshakePing(const CNetHandshake &rHandshake);
    bool SendStatus();
    void ProcessHandshakeStatus(const CNetHandshake &rHandshake);
    void ProcessHandshakeKick(const CNetHandshake &rHandshake);
    void DoResends();
    void HandleRestoreFailure(bool bRestoreRequiredLogon);
    void SetRestoreCancelledEnabled(bool enable);
    bool TransferSavepointData(const uint32_t index);
    void Sleep(uint32_t sleep);

    bool _bImAClientAndImGonnaRetreat;
    CNetUserID _Banned[16];
    uint32_t _CurrentBanned;
    bool _wasIKicked;
    bool _isInit;
    bool _bLAN;
    bool _bOptiMatchLAN;
    bool _isHost;
    bool _isPaused;
    bool _isSavepoint;
    int32_t _SyncDataIndex;
    bool _bSaveReady;
    CBitStream *_pStream;
    MULTIPLAYER_GAME_STATE _state;
    CNetQueue _in;
    // The players at this machine each send their own commands: one command set, one queue and one history per player.
    struct SentQueue : CNetQueue {
        SentQueue() : CNetQueue(16) {}
    };
    local_players::PerPlayer<SentQueue> _out;
    local_players::PerPlayer<SentQueue> _history;
    CNetQueue _duplicates;
    CNetSyncHistory _syncHistory;
    CNetSocket _socket;
    CNetGame _game;
    CNetLag _lag;
    CNetTimer _resendTimer;
    CNetTimer _dropPlayerTimer;
    CNetTimeout _timeout;
    bool _isConfirmingDropPlayer;
    uint32_t _lastNetTurn;
    uint32_t _lastTurnSent;
    uint32_t _turnBefore;  // the one before the mission's first turn
    uint32_t _hostTime;
    bool _synced;
    uint32_t _leftPlayer = 0;  // who said last that he goes
    mutable bool _skipCinematic;
    uint32_t _findGameNonce;
    uint32_t _replyGameNonce;
    CNetSocket _broadcast;
    CNetRetransmitSocket _handshake;
    bool _bLinkStatus;
    CNetTimer _linkTestTimer;
    CNetTimer _keepAliveDropTimer[8];
    CNetTimer _keepAliveResendTimer;
    CNetManager::FrameLockStats _frameStats;
    CNetVoiceManager _voice;
    bool _bJoinFirstGame;
    CNetGameSearch _GameSearch;
    local_players::PerPlayer<CNetCommandSet> _CommandSet;
    bool _bAllowCancelReady;
    bool _bBeginGame;
    bool _bLobbyChanged;
    bool _bPriorityChanged;
    bool _bProcessLobby;
    CNetPlayer *_pJoiningPlayer;
    CNetTimer _ConnectionsTimer[8];
    uint32_t _RemovePlayer[8];
    uint32_t _NumRemovePlayers;

    // Not in the original. The host decides who is out of the game and after which turn; the machines play the same
    // turns until the command with it (PlayerDisconnected) takes the player out of _game.
    struct DroppedPlayer {
        uint32_t epoch = 0, lastTurn = 0;
        CNetTimer repeat;  // the host repeats what it had received of him until then
    };
    bool IsExpected(const CNetPlayer &player, uint32_t turn) const;
    bool GoOnWithoutHost();
    void PlayerIsOut(uint32_t UniqueID);
    bool IsPending() const { return _epoch || _nextEpoch; }
    uint32_t _epoch;      // the mission the turns belong to, 0 in the menus; the same number on every machine
    uint32_t _saveEpoch;  // the mission whose save this guest has asked for
    uint32_t _nextEpoch;  // set when the host starts the game, until the mission is loaded
    uint32_t _lastEpoch;
    DroppedPlayer _dropped[8];
    SentQueue _received[8];         // the host's: the last turns of every player
    uint32_t _lastReceived[8];      // the last turn before a gap
    std::vector<uint32_t> _outOfGame;
    bool _bWaitForWay = false;      // the service is still opening the way to the chosen host
    uint32_t _joinAddress;          // the host chosen from the list, 0: the first game with that name
    CNetTimer _searchTimer;
    struct Asked {
        uint32_t nonce;
        CNetTimer since;
    };
    std::vector<Asked> _asked;  // the last searches on the local network, the oldest first
    std::vector<std::pair<CNetHandshake, sockaddr_in>> _early;  // arrived before the answer to the join request
    std::vector<CNetHandshake> _begin;                          // the start, until all its players are known
    uint32_t _lobbySeqNum[8];
    bool _bSaveUnusable = false;    // this guest can't go on from the host's save
    bool _bWaitForSpeech = false;   // the mission is loaded, the host's lengths of the spoken lines are not here yet
    bool CanPlay(const CNetGame &game);
    CNetHandshakeDenyJoin::REASON _denied;
};

void *OnlineAlloc(unsigned int size);
void OnlineFree(void *pMemory);
unsigned int strlcpy(char *dest, const char *src, unsigned int size);
unsigned int strlcat(char *dest, const char *src, unsigned int count);

}  // namespace fswth
