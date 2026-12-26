#include "fswth/network/CNetHandshake.h"

#include <algorithm>
#include <cstring>
#include <new>
#include <random>

#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/network/CNetGame.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetPlayer.h"
#include "fswth/network/CNetTimeStamp.h"
#include "fswth/network/net_encoding.h"
#include "fswth/network/wire.h"

namespace fswth {

const uint32_t CNetHandshakeChatMessage::MAX_CHAT_MESSAGE_SIZE = 256;

namespace {
template <class T, class Helper>
T &Held(Helper &helper) {
    static_assert(sizeof(T) <= sizeof helper._bytes && alignof(T) <= alignof(Helper));
    return *std::launder(reinterpret_cast<T *>(helper._bytes));
}
}  // namespace

CNetHandshake::CNetHandshake(unsigned char type) {
    std::memset(static_cast<void *>(this), 0, sizeof *this);
    _type = type;
    if (!type)
        return;
    // Another start on every machine, so that nobody takes a new one for one that was there already.
    static std::minstd_rand s_Random(std::random_device{}());
    static uint32_t s_SeqNum = static_cast<uint32_t>(s_Random()) << 8;
    // In single steps: the original's random ones of 16000 went half way round within a quarter of an hour, and what the
    // host said in the lobby after a long mission passed for older than what he had said before it.
    if (!++s_SeqNum)
        s_SeqNum = 1;
    _seqNum = s_SeqNum;
    switch (type) {
    case 2:
        _findGame._Version = kVersion;
        break;
    case 3:
        _gameFound._Version = kVersion;
        new (_gameFound._GameHelper._bytes) CNetGame;
        break;
    case 4:
        _requestJoin._Version = kVersion;
        for (CNetPlayerHelper &helper : _requestJoin._peerPlayer)
            new (helper._bytes) CNetPlayer;
        break;
    case 5:
        new (_acceptJoin._GameHelper._bytes) CNetGame;
        break;
    case 11:
        _ping._time = ZeroTime::GetVisTime()._lCurrentTime;
        break;
    case 16:
        for (CNetPlayerHelper &helper : _newClient._PlayerHelper)
            new (helper._bytes) CNetPlayer;
        _newClient._TimeMs = ZeroTime::GetSimTime()._lCurrentTime;
        break;
    case 17:
        new (_helloNewClient._PlayerHelper._bytes) CNetPlayer;
        _helloNewClient._TimeMs = ZeroTime::GetSimTime()._lCurrentTime;
        break;
    case 19:
        _lobby.SendSlotData();
        break;
    default:
        break;
    }
}

unsigned char CNetHandshake::GetType() const {
    return _type;
}

uint32_t CNetHandshake::GetSize() const {
    return static_cast<uint32_t>(net_encoding::Encode(*this).size());
}

bool CNetHandshakeFindGame::GenerateNonce(uint32_t &nonce) {
    static std::random_device s_Random;
    nonce = _Nonce = s_Random();
    return true;
}

void CNetHandshakeGameFound::SetGame(const CNetGame &game) {
    Held<CNetGame>(_GameHelper) = game;
    _Version = game._Version;
}

void CNetHandshakeAcceptJoin::SetGame(const CNetGame &game) {
    CNetGame &copy = Held<CNetGame>(_GameHelper);
    copy = game;
    for (CNetPlayer &player : copy._Player)
        player._bLocal = false;
}

// The host tells every player's squads.
void CNetHandshakeLobby::SendSlotData() {
    CNetGame &game = CNetManager::Get()._game;
    std::fill(std::begin(_PlayerUniqueID), std::end(_PlayerUniqueID), 0xffffffffu);
    std::memset(_PlayerSlotID, 0, sizeof _PlayerSlotID);
    std::memset(_PlayerSlotPriority, 0, sizeof _PlayerSlotPriority);
    std::memset(_PlayerSeqNum, 0, sizeof _PlayerSeqNum);
    const CNetPlayer *const pLocal = game.GetLocalPlayer(0);
    if (!pLocal || !pLocal->_bHost)
        return;
    for (uint32_t i = 0; i < 8; i++) {
        const CNetPlayer *const pPlayer = game.GetPlayerByIndex(i);
        if (!pPlayer)
            continue;
        _PlayerUniqueID[i] = pPlayer->_UserID._UniqueID;
        std::memcpy(_PlayerSlotID[i], pPlayer->_SlotID, 4);
        std::memcpy(_PlayerSlotPriority[i], pPlayer->_SlorPriorities, 4);
        _PlayerSeqNum[i] = CNetManager::Get()._lobbySeqNum[pPlayer->_Index & 7];
    }
}

void CNetHandshakeLobby::ProcessSlotData() {
    CNetGame &game = CNetManager::Get()._game;
    const CNetPlayer *const pLocal = game.GetLocalPlayer(0);
    if (!pLocal || pLocal->_bHost)
        return;
    for (int i = 0; i < 8; i++) {
        CNetPlayer *const pPlayer = _PlayerUniqueID[i] == 0xffffffff ? nullptr : game.GetPlayerByUniqueID(_PlayerUniqueID[i]);
        // What the host said before he knew this player's last choice must not take it back.
        if (!pPlayer || (pPlayer->_bLocal && !_bBeginGame && _PlayerSeqNum[i] != CNetManager::Get()._lobbySeqNum[pPlayer->_Index & 7]))
            continue;
        std::memcpy(pPlayer->_SlotID, _PlayerSlotID[i], 4);
        std::memcpy(pPlayer->_SlorPriorities, _PlayerSlotPriority[i], 4);
    }
}

uint32_t CNetHandshakeFindGame::GetNonce() const {
    return _Nonce;  // inlined
}

void CNetHandshakeFindGame::SetNonce(const uint32_t value) {
    _Nonce = value;  // inlined
}

uint32_t CNetHandshakeFindGame::GetVersion() const {
    return _Version;  // inlined
}

uint32_t CNetHandshake::GetMaxSize() const {
    return wire::kMaxPayload;
}

uint32_t CNetHandshake::GetSeqNum() const {
    return _seqNum;  // inlined
}

void CNetHandshake::SetSeqNum(uint32_t value) {
    _seqNum = value;  // inlined
}

CNetHandshakeAck &CNetHandshake::GetAck() {
    return _ack;  // inlined
}

CNetHandshakeFindGame &CNetHandshake::GetFindGame() {
    return _findGame;  // inlined
}

CNetHandshakeGameFound &CNetHandshake::GetGameFound() {
    return _gameFound;  // inlined
}

CNetHandshakeRequestJoin &CNetHandshake::GetRequestJoin() {
    return _requestJoin;  // inlined
}

CNetHandshakeAcceptJoin &CNetHandshake::GetAcceptJoin() {
    return _acceptJoin;  // inlined
}

CNetHandshakeDenyJoin &CNetHandshake::GetDenyJoin() {
    return _denyJoin;  // inlined
}

CNetHandshakeRedeploy &CNetHandshake::GetRedeploy() {
    return _redeploy;  // inlined
}

CNetHandshakeKick &CNetHandshake::GetKick() {
    return _kick;  // inlined
}

CNetHandshakeLeftGame &CNetHandshake::GetLeftGame() {
    return _leftGame;  // inlined
}

CNetHandshakeFinishedLoading &CNetHandshake::GetFinishedLoading() {
    return _finishedLoading;  // inlined
}

CNetHandshakePing &CNetHandshake::GetPing() {
    return _ping;  // inlined
}

CNetHandshakeStartGame &CNetHandshake::GetStartGame() {
    return _startGame;  // inlined
}

CNetHandshakeSkipCinematic &CNetHandshake::GetSkipCinematic() {
    return _skipCinematic;  // inlined
}

CNetHandshakeSavepoint &CNetHandshake::GetSavepoint() {
    return _savepoint;  // inlined
}

CNetHandshakeStatus &CNetHandshake::GetStatus() {
    return _status;  // inlined
}

CNetHandshakeNewClient &CNetHandshake::GetNewClient() {
    return _newClient;  // inlined
}

CNetHandshakeHelloNewClient &CNetHandshake::GetHelloNewClient() {
    return _helloNewClient;  // inlined
}

CNetHandshakeConnected &CNetHandshake::GetConnected() {
    return _connected;  // inlined
}

CNetHandshakeLobby &CNetHandshake::GetLobby() {
    return _lobby;  // inlined
}

CNetHandshakeOfferTrade &CNetHandshake::GetOfferTrade() {
    return _offerTrade;  // inlined
}

CNetHandshakeCancelTrade &CNetHandshake::GetCancelTrade() {
    return _cancelTrade;  // inlined
}

CNetHandshakeAcceptTrade &CNetHandshake::GetAcceptTrade() {
    return _acceptTrade;  // inlined
}

CNetHandshakeDeclineTrade &CNetHandshake::GetDeclineTrade() {
    return _declineTrade;  // inlined
}

CNetHandshakeFileTransferReadyToSend &CNetHandshake::GetFileTransferReadyToSend() {
    return _readyToSend;  // inlined
}

CNetHandshakeFileTransferReadyToRecv &CNetHandshake::GetFileTransferReadyToRecv() {
    return _readyToRecv;  // inlined
}

CNetHandshakeFileTransferData &CNetHandshake::GetFileTransferData() {
    return _data;  // inlined
}

CNetHandshakeFileTransferDoneSending &CNetHandshake::GetFileTransferDoneSending() {
    return _doneSending;  // inlined
}

CNetHandshakeFileTransferDoneRecving &CNetHandshake::GetFileTransferDoneRecving() {
    return _doneRecving;  // inlined
}

CNetHandshakeChatMessage &CNetHandshake::GetChatMessage() {
    return _chatMessage;  // inlined
}

CNetHandshakeDropPlayer &CNetHandshake::GetDropPlayer() {
    return _dropPlayer;  // inlined
}

const CNetGame &CNetHandshakeAcceptJoin::GetGame() const {
    return Held<const CNetGame>(_GameHelper);
}

void CNetHandshakeGameFound::SetNonce(const uint32_t value) {
    _Nonce = value;  // inlined
}

uint32_t CNetHandshakeGameFound::GetNonce() const {
    return _Nonce;  // inlined
}

const CNetGame &CNetHandshakeGameFound::GetGame() const {
    return Held<const CNetGame>(_GameHelper);
}

uint32_t CNetHandshakeLobby::GetPlayerUniqueID() const {
    return _UniqueID;  // inlined
}

void CNetHandshakeLobby::SetPlayerUniqueID(const uint32_t value) {
    _UniqueID = value;  // inlined
}

unsigned char CNetHandshakeLobby::GetSlotID(const uint32_t index) const {
    return _SlotID[index];  // inlined
}

void CNetHandshakeLobby::SetSlotID(const uint32_t index, const unsigned char value) {
    _SlotID[index] = value;  // inlined
}

unsigned char CNetHandshakeLobby::GetSlotPriority(const uint32_t index) const {
    return _SlotPriority[index];  // inlined
}

void CNetHandshakeLobby::SetSlotPriority(const uint32_t index, const unsigned char value) {
    _SlotPriority[index] = value;  // inlined
}

void CNetHandshakeLobby::SetSpectatorFlag(bool value) {
    _bIsSpectator = value;  // inlined
}

bool CNetHandshakeLobby::IsSpectatorFlag() const {
    return _bIsSpectator;  // inlined
}

void CNetHandshakeLobby::SetReady(const bool value) {
    _bReady = value;  // inlined
}

bool CNetHandshakeLobby::IsReady() const {
    return _bReady;  // inlined
}

void CNetHandshakeLobby::SetCancelReady(const bool value) {
    _bCancelReady = value;  // inlined
}

bool CNetHandshakeLobby::IsCancelReady() const {
    return _bCancelReady;  // inlined
}

void CNetHandshakeLobby::SetAllowCancelReady(const bool value) {
    _bAllowCancelReady = value;  // inlined
}

bool CNetHandshakeLobby::IsAllowCancelReady() const {
    return _bAllowCancelReady;  // inlined
}

void CNetHandshakeLobby::SetBeginGame(const bool value) {
    _bBeginGame = value;  // inlined
}

bool CNetHandshakeLobby::IsBeginGame() const {
    return _bBeginGame;  // inlined
}

void CNetHandshakeLobby::SetSeed(const uint32_t value) {
    _Seed = value;  // inlined
}

uint32_t CNetHandshakeLobby::GetSeed() const {
    return _Seed;  // inlined
}

void CNetHandshakeLobby::SetHostData(const unsigned char *pData, uint32_t size) {
    std::memset(_HostData, 0, sizeof _HostData);  // inlined
    if (pData)
        std::memcpy(_HostData, pData, std::min<size_t>(size, sizeof _HostData));
}

const unsigned char *CNetHandshakeLobby::GetHostData() const {
    return _HostData;
}

uint32_t CNetHandshakeChatMessage::GetUniqueID() const {
    return _UniqueID;  // inlined
}

void CNetHandshakeChatMessage::SetUniqueID(const uint32_t value) {
    _UniqueID = value;  // inlined
}

const char *CNetHandshakeChatMessage::GetMessage() const {
    return _szMessage;
}

uint32_t CNetHandshakeOfferTrade::GetPlayerUniqueID() const {
    return _UniqueID;  // inlined
}

void CNetHandshakeOfferTrade::SetPlayerUniqueID(const uint32_t value) {
    _UniqueID = value;  // inlined
}

uint32_t CNetHandshakeOfferTrade::GetTradeSize() const {
    return _TradeSize;  // inlined
}

void CNetHandshakeOfferTrade::SetTradeSize(const uint32_t value) {
    _TradeSize = value;  // inlined
}

const char *const CNetHandshakeOfferTrade::GetBufferName() const {
    return _szBufferName;
}

uint32_t CNetHandshakeAcceptTrade::GetPlayerUniqueID() const {
    return _UniqueID;  // inlined
}

void CNetHandshakeAcceptTrade::SetPlayerUniqueID(const uint32_t value) {
    _UniqueID = value;  // inlined
}

uint32_t CNetHandshakeCancelTrade::GetPlayerUniqueID() const {
    return _UniqueID;  // inlined
}

void CNetHandshakeCancelTrade::SetPlayerUniqueID(const uint32_t value) {
    _UniqueID = value;  // inlined
}

uint32_t CNetHandshakeDeclineTrade::GetPlayerUniqueID() const {
    return _UniqueID;  // inlined
}

void CNetHandshakeDeclineTrade::SetPlayerUniqueID(const uint32_t value) {
    _UniqueID = value;  // inlined
}

uint32_t CNetHandshakeDropPlayer::GetUniqueID() const {
    return _UniqueID;  // inlined
}

void CNetHandshakeDropPlayer::SetUniqueID(const uint32_t value) {
    _UniqueID = value;  // inlined
}

uint32_t CNetHandshakeFileTransferReadyToRecv::GetPlayerUniqueID() const {
    return _UniqueID;  // inlined
}

void CNetHandshakeFileTransferReadyToRecv::SetPlayerUniqueID(const uint32_t value) {
    _UniqueID = value;  // inlined
}

uint32_t CNetHandshakeFileTransferReadyToRecv::GetBufferSize() const {
    return _BufferSize;  // inlined
}

void CNetHandshakeFileTransferReadyToRecv::SetBufferSize(const uint32_t value) {
    _BufferSize = value;  // inlined
}

uint32_t CNetHandshakeFileTransferReadyToSend::GetPlayerUniqueID() const {
    return _UniqueID;  // inlined
}

void CNetHandshakeFileTransferReadyToSend::SetPlayerUniqueID(const uint32_t value) {
    _UniqueID = value;  // inlined
}

uint32_t CNetHandshakeFileTransferReadyToSend::GetBufferSize() const {
    return _BufferSize;  // inlined
}

void CNetHandshakeFileTransferReadyToSend::SetBufferSize(const uint32_t value) {
    _BufferSize = value;  // inlined
}

CNetPlayer &CNetHandshakeHelloNewClient::GetPlayer() const {
    return const_cast<CNetPlayer &>(Held<const CNetPlayer>(_PlayerHelper));  // inlined
}

void CNetHandshakeHelloNewClient::SetPlayer(const CNetPlayer &value) {
    Held<CNetPlayer>(_PlayerHelper) = value;  // inlined
}

uint32_t CNetHandshakeHelloNewClient::GetTimeMs() const {
    return _TimeMs;  // inlined
}

uint32_t CNetHandshakeLeftGame::GetPlayerUniqueID() const {
    return _UniqueID;  // inlined
}

void CNetHandshakeLeftGame::SetPlayerUniqueID(const uint32_t value) {
    _UniqueID = value;  // inlined
}

const CNetPlayer &CNetHandshakeNewClient::GetPlayer() const {
    return Held<const CNetPlayer>(_PlayerHelper[0]);  // inlined
}

void CNetHandshakeNewClient::SetPlayer(const CNetPlayer &value) {
    Held<CNetPlayer>(_PlayerHelper[0]) = value;  // inlined
    _NumPlayers = 1;
}

uint32_t CNetHandshakeNewClient::GetTimeMs() const {
    return _TimeMs;  // inlined
}

uint32_t CNetHandshakePing::GetPlayerUniqueID() const {
    return _UniqueID;  // inlined
}

void CNetHandshakePing::SetPlayerUniqueID(const uint32_t value) {
    _UniqueID = value;  // inlined
}

void CNetHandshakePing::SetTime(const uint32_t value) {
    _time = value;  // inlined
}

CNetTimeStamp CNetHandshakePing::GetTimeStamp() const {
    return CNetTimeStamp(_time);  // inlined
}

CNetPlayer &CNetHandshakeRequestJoin::GetPeerPlayer() {
    return Held<CNetPlayer>(_peerPlayer[0]);  // inlined
}

uint32_t CNetHandshakeRequestJoin::GetVersion() const {
    return _Version;  // inlined
}

uint32_t CNetHandshakeStatus::GetUniqueID() const {
    return _UniqueID;  // inlined
}

void CNetHandshakeStatus::SetUniqueID(const uint32_t value) {
    _UniqueID = value;  // inlined
}

void CNetHandshakeStatus::SetVoicePuckIn(bool value) {
    _bVoicePuckIn = value;  // inlined
}

bool CNetHandshakeStatus::IsVoicePuckIn() const {
    return _bVoicePuckIn;  // inlined
}

void CNetHandshakeStatus::SetVoiceThroughSpeakers(bool value) {
    _bVoiceThroughSpeakers = value;  // inlined
}

bool CNetHandshakeStatus::IsVoiceThroughSpeakers() const {
    return _bVoiceThroughSpeakers;  // inlined
}

void CNetHandshakeOfferTrade::SetBufferName(const char *pszBufferName) {
    std::strncpy(_szBufferName, pszBufferName, sizeof _szBufferName - 1);
    _szBufferName[sizeof _szBufferName - 1] = '\0';
}

void CNetHandshakeChatMessage::SetMessage(const char *pszMessage) {
    std::strncpy(_szMessage, pszMessage, sizeof _szMessage - 1);
    _szMessage[sizeof _szMessage - 1] = '\0';
    _SizeBytes = static_cast<uint32_t>(std::strlen(_szMessage));
}

template <typename T, typename H>
static T &Held(H &helper) {
    static_assert(sizeof(T) <= sizeof helper._bytes && alignof(T) <= alignof(H));
    return *reinterpret_cast<T *>(helper._bytes);
}

CNetHandshake CNetHandshake::Blank() {
    CNetHandshake handshake;
    std::memset(static_cast<void *>(&handshake), 0, sizeof handshake);
    return handshake;
}

}  // namespace fswth
