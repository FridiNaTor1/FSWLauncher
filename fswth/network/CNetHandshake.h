#pragma once
#include "fswth/fwd.h"

namespace fswth {

struct CNetHandshakeDropPlayer {
    uint32_t GetUniqueID() const;
    void SetUniqueID(const uint32_t);

    uint32_t _UniqueID;
    uint32_t _LastTurn;  // not in the original: the last turn whose commands of this machine count, the same for all
    uint32_t _Epoch;     // not in the original: the mission that turn belongs to (CNetManager::_epoch), 0 in the lobby
};

struct CNetHandshakeStatus {
    uint32_t GetUniqueID() const;
    void SetUniqueID(const uint32_t);
    void SetVoicePuckIn(bool);
    bool IsVoicePuckIn() const;
    void SetVoiceThroughSpeakers(bool);
    bool IsVoiceThroughSpeakers() const;

    uint32_t _UniqueID;
    bool _bVoicePuckIn;
    bool _bVoiceThroughSpeakers;
};

struct CNetHandshakeConnected {
    uint32_t _UniqueID;
    uint32_t _RemoteUniqueID;
};

struct CNetHandshakeRedeploy {
    uint32_t _nextLevelCRC;
    bool _isSavepoint;
};

struct CNetHandshakePing {
    uint32_t GetPlayerUniqueID() const;
    void SetPlayerUniqueID(const uint32_t);
    void SetTime(const uint32_t);
    CNetTimeStamp GetTimeStamp() const;

    uint32_t _UniqueID;
    uint32_t _time;
};

// Hold a CNetPlayer and a CNetGame, which cannot stand in a union themselves
struct alignas(8) CNetPlayerHelper {
    char _bytes[112];
};

struct CNetHandshakeHelloNewClient {
    CNetPlayer &GetPlayer() const;
    void SetPlayer(const CNetPlayer &);
    uint32_t GetTimeMs() const;

    CNetPlayerHelper _PlayerHelper;
    uint32_t _TimeMs;
};

struct CNetHandshakeFileTransferData {
    uint32_t _chunkNum;
    unsigned short _sizeBytes;
    unsigned char _pData[246];
    uint32_t _crc;
};

struct CNetHandshakeFileTransferDoneRecving {
    uint32_t _dataCRC;
};

struct CNetHandshakeDeclineTrade {
    uint32_t GetPlayerUniqueID() const;
    void SetPlayerUniqueID(const uint32_t);

    uint32_t _UniqueID;
};

struct CNetHandshakeKick {
};

struct CNetHandshakeStartGame {
};

struct CNetHandshakeRequestJoin {
    CNetPlayer &GetPeerPlayer();
    uint32_t GetVersion() const;

    uint8_t _NumPlayers;  // not in the original: up to four at the machine that asks
    CNetPlayerHelper _peerPlayer[4];
    uint32_t _Version;
    bool _bVoicePuckIn : 1;
    bool _bFromInvite : 1;
};

struct CNetHandshakeAcceptTrade {
    uint32_t GetPlayerUniqueID() const;
    void SetPlayerUniqueID(const uint32_t);

    uint32_t _UniqueID;
};

struct CNetHandshakeFileTransferReadyToSend {
    uint32_t GetPlayerUniqueID() const;
    void SetPlayerUniqueID(const uint32_t);
    uint32_t GetBufferSize() const;
    void SetBufferSize(const uint32_t);

    uint32_t _UniqueID;
    uint32_t _BufferSize;
};

struct CNetHandshakeFileTransferReadyToRecv {
    uint32_t GetPlayerUniqueID() const;
    void SetPlayerUniqueID(const uint32_t);
    uint32_t GetBufferSize() const;
    void SetBufferSize(const uint32_t);

    uint32_t _UniqueID;
    uint32_t _BufferSize;
};

struct CNetHandshakeCancelTrade {
    uint32_t GetPlayerUniqueID() const;
    void SetPlayerUniqueID(const uint32_t);

    uint32_t _UniqueID;
};

struct CNetHandshakeLeftGame {
    uint32_t GetPlayerUniqueID() const;
    void SetPlayerUniqueID(const uint32_t);

    uint32_t _UniqueID;
    uint32_t _bDiffers;  // left because the states no longer agree: nobody goes on alone then
};

struct CNetHandshakeSkipCinematic {
};

struct CNetHandshakeFinishedLoading {
};

struct CNetHandshakeAck {
};

struct CNetHandshakeSavepoint {
    bool _requiresReboot;
};

struct alignas(8) CNetGameHelper {
    char _bytes[1128];
};

struct CNetHandshakeNewClient {
    const CNetPlayer &GetPlayer() const;
    void SetPlayer(const CNetPlayer &);
    uint32_t GetTimeMs() const;

    uint8_t _NumPlayers;  // not in the original: up to four at the new machine
    CNetPlayerHelper _PlayerHelper[4];
    uint32_t _TimeMs;
};

struct CNetHandshakeDenyJoin {
    enum REASON : uint8_t { FULL, LOCKED, OTHER_VERSION, BANNED, OTHER_CONTENT, NO_ANSWER, RUNNING, OUTDATED };  // OUTDATED: the server's, never sent
    REASON _reason;  // not in the original
};

struct CNetHandshakeFileTransferDoneSending {
    uint32_t _dataCRC;
};

struct CNetHandshakeAcceptJoin {
    void SetGame(const CNetGame &game);
    const CNetGame &GetGame() const;

    CNetGameHelper _GameHelper;
};

struct CNetHandshakeChatMessage {
    uint32_t GetUniqueID() const;
    void SetUniqueID(const uint32_t);
    void SetMessage(const char *pszMessage);
    const char *GetMessage() const;

    uint32_t _UniqueID;
    uint32_t _SizeBytes;
    char _szMessage[256];
    static const uint32_t MAX_CHAT_MESSAGE_SIZE;
};

struct CNetHandshakeFindGame {
    bool GenerateNonce(uint32_t &nonce);
    uint32_t GetNonce() const;
    void SetNonce(const uint32_t);
    uint32_t GetVersion() const;

    uint32_t _Nonce;
    uint32_t _Version;
};

struct CNetHandshakeGameFound {
    void SetNonce(const uint32_t);
    uint32_t GetNonce() const;
    void SetGame(const CNetGame &game);
    const CNetGame &GetGame() const;

    uint32_t _Nonce;
    uint32_t _Version;  // not in the original
    CNetGameHelper _GameHelper;
};

struct CNetHandshakeLobby {
    uint32_t GetPlayerUniqueID() const;
    void SetPlayerUniqueID(const uint32_t);
    unsigned char GetSlotID(const uint32_t) const;
    void SetSlotID(const uint32_t, const unsigned char);
    unsigned char GetSlotPriority(const uint32_t) const;
    void SetSlotPriority(const uint32_t, const unsigned char);
    void SetSpectatorFlag(bool);
    bool IsSpectatorFlag() const;
    void SetReady(const bool);
    bool IsReady() const;
    void SetCancelReady(const bool);
    bool IsCancelReady() const;
    void SetAllowCancelReady(const bool);
    bool IsAllowCancelReady() const;
    void SetBeginGame(const bool);
    bool IsBeginGame() const;
    void SetSeed(const uint32_t);
    uint32_t GetSeed() const;
    void SetHostData(const unsigned char *, uint32_t);
    const unsigned char *GetHostData() const;
    void SendSlotData();
    void ProcessSlotData();

    uint32_t _UniqueID;
    unsigned char _SlotID[4];
    unsigned char _SlotPriority[4];
    uint32_t _Seed;
    unsigned char _HostData[256];
    uint32_t _PlayerUniqueID[8];
    unsigned char _PlayerSlotID[8][4];
    unsigned char _PlayerSlotPriority[8][4];
    uint32_t _PlayerSeqNum[8];  // not in the original: the last word of each player that these slots answer
    // Not in the original, where a session kept its level: the mission all this is about, which the host may change
    // between two (CNetManager::Redeploy)
    uint32_t _nextLevelCRC;
    uint32_t _Content;
    bool _bReady : 1;
    bool _bCancelReady : 1;
    bool _bAllowCancelReady : 1;
    bool _bBeginGame : 1;
    bool _bIsSpectator : 1;
    bool _bSavepoint : 1;
};

struct CNetHandshakeOfferTrade {
    uint32_t GetPlayerUniqueID() const;
    void SetPlayerUniqueID(const uint32_t);
    uint32_t GetTradeSize() const;
    void SetTradeSize(const uint32_t);
    const char *const GetBufferName() const;
    void SetBufferName(const char *pszBufferName);

    uint32_t _UniqueID;
    uint32_t _TradeSize;
    char _szBufferName[256];
};

class CNetHandshake {
public:
    // Both sides must be the same (and have the same mission: game_content.h): it goes up with every change of the packets or of the simulation.
    static constexpr uint32_t kVersion = 4;
    static CNetHandshake Blank();  // to read a received one into

    CNetHandshake(const CNetHandshake &) = default;
    CNetHandshake(unsigned char type = {});
    unsigned char GetType() const;
    uint32_t GetMaxSize() const;
    uint32_t GetSize() const;
    uint32_t GetSeqNum() const;
    void SetSeqNum(uint32_t);
    CNetHandshakeAck &GetAck();
    CNetHandshakeFindGame &GetFindGame();
    CNetHandshakeGameFound &GetGameFound();
    CNetHandshakeRequestJoin &GetRequestJoin();
    CNetHandshakeAcceptJoin &GetAcceptJoin();
    CNetHandshakeDenyJoin &GetDenyJoin();
    CNetHandshakeRedeploy &GetRedeploy();
    CNetHandshakeKick &GetKick();
    CNetHandshakeLeftGame &GetLeftGame();
    CNetHandshakeFinishedLoading &GetFinishedLoading();
    CNetHandshakePing &GetPing();
    CNetHandshakeStartGame &GetStartGame();
    CNetHandshakeSkipCinematic &GetSkipCinematic();
    CNetHandshakeSavepoint &GetSavepoint();
    CNetHandshakeStatus &GetStatus();
    CNetHandshakeNewClient &GetNewClient();
    CNetHandshakeHelloNewClient &GetHelloNewClient();
    CNetHandshakeConnected &GetConnected();
    CNetHandshakeLobby &GetLobby();
    CNetHandshakeOfferTrade &GetOfferTrade();
    CNetHandshakeCancelTrade &GetCancelTrade();
    CNetHandshakeAcceptTrade &GetAcceptTrade();
    CNetHandshakeDeclineTrade &GetDeclineTrade();
    CNetHandshakeFileTransferReadyToSend &GetFileTransferReadyToSend();
    CNetHandshakeFileTransferReadyToRecv &GetFileTransferReadyToRecv();
    CNetHandshakeFileTransferData &GetFileTransferData();
    CNetHandshakeFileTransferDoneSending &GetFileTransferDoneSending();
    CNetHandshakeFileTransferDoneRecving &GetFileTransferDoneRecving();
    CNetHandshakeChatMessage &GetChatMessage();
    CNetHandshakeDropPlayer &GetDropPlayer();
    CNetHandshake &operator=(const CNetHandshake &) = default;

    unsigned char _type;
    uint32_t _seqNum;
    union {
        CNetHandshakeAck _ack;
        CNetHandshakeFindGame _findGame;
        CNetHandshakeGameFound _gameFound;
        CNetHandshakeRequestJoin _requestJoin;
        CNetHandshakeAcceptJoin _acceptJoin;
        CNetHandshakeDenyJoin _denyJoin;
        CNetHandshakeRedeploy _redeploy;
        CNetHandshakeKick _kick;
        CNetHandshakeLeftGame _leftGame;
        CNetHandshakeFinishedLoading _finishedLoading;
        CNetHandshakePing _ping;
        CNetHandshakeStartGame _startGame;
        CNetHandshakeSkipCinematic _skipCinematic;
        CNetHandshakeSavepoint _savepoint;
        CNetHandshakeStatus _status;
        CNetHandshakeNewClient _newClient;
        CNetHandshakeHelloNewClient _helloNewClient;
        CNetHandshakeConnected _connected;
        CNetHandshakeLobby _lobby;
        CNetHandshakeOfferTrade _offerTrade;
        CNetHandshakeCancelTrade _cancelTrade;
        CNetHandshakeAcceptTrade _acceptTrade;
        CNetHandshakeDeclineTrade _declineTrade;
        CNetHandshakeFileTransferReadyToSend _readyToSend;
        CNetHandshakeFileTransferReadyToRecv _readyToRecv;
        CNetHandshakeFileTransferData _data;
        CNetHandshakeFileTransferDoneSending _doneSending;
        CNetHandshakeFileTransferDoneRecving _doneRecving;
        CNetHandshakeChatMessage _chatMessage;
        CNetHandshakeDropPlayer _dropPlayer;
    };
};

}  // namespace fswth
