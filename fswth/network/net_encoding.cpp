#include "fswth/network/net_encoding.h"

#include <cstring>

#include "fswth/network/CNetGame.h"
#include "fswth/network/CNetHandshake.h"

namespace fswth::net_encoding {

// Both have the same functions: they take the value and give the one that counts from now on.
class Writer {
public:
    static constexpr bool kReading = false;
    std::string bytes;

    template <typename T>
    T Number(T value) {
        const auto wide = static_cast<uint64_t>(value);
        for (size_t i = 0; i < sizeof(T); i++)
            bytes += static_cast<char>(wide >> (8 * i));
        return value;
    }
    void Block(void *pData, size_t size) { bytes.append(static_cast<const char *>(pData), size); }
    bool Good() const { return true; }
    void Refuse() {}
};

class Reader {
public:
    static constexpr bool kReading = true;
    explicit Reader(std::string_view in) : _in(in) {}

    template <typename T>
    T Number(T) {
        uint64_t wide = 0;
        if (_in.size() < sizeof(T)) {
            Refuse();
            return T();
        }
        for (size_t i = 0; i < sizeof(T); i++)
            wide |= static_cast<uint64_t>(static_cast<uint8_t>(_in[i])) << (8 * i);
        _in.remove_prefix(sizeof(T));
        return static_cast<T>(wide);
    }
    void Block(void *pData, size_t size) {
        if (_in.size() < size) {
            Refuse();
            std::memset(pData, 0, size);
            return;
        }
        std::memcpy(pData, _in.data(), size);
        _in.remove_prefix(size);
    }
    bool Good() const { return _bGood; }
    void Refuse() {
        _bGood = false;
        _in = {};
    }

private:
    std::string_view _in;
    bool _bGood = true;
};

template <typename S, typename T>
static void Value(S &s, T &value) {
    value = s.Number(value);
}

template <typename S>
static bool Flag(S &s, bool value) {
    return s.Number(static_cast<uint8_t>(value)) & 1;
}

template <typename S, size_t N>
static void Text(S &s, char (&text)[N]) {
    s.Block(text, N);
    if (S::kReading)
        text[N - 1] = '\0';
}

template <typename S>
static void Player(S &s, CNetPlayer &player) {
    Value(s, player._UserID._UniqueID);
    player._UserID._xuid.qwUserID = s.Number(static_cast<uint64_t>(player._UserID._xuid.qwUserID));
    player._UserID._xuid.dwUserFlags = s.Number(static_cast<uint32_t>(player._UserID._xuid.dwUserFlags));
    Value(s, player._inAddr.S_un.S_addr);
    s.Block(player._SlotID, sizeof player._SlotID);
    s.Block(player._SlorPriorities, sizeof player._SlorPriorities);
    Text(s, player._szPlayerName);
    Value(s, player._Index);
    Value(s, player._Rank);
    player._bSynced = Flag(s, player._bSynced);
    player._bPlaying = Flag(s, player._bPlaying);
    player._bHost = Flag(s, player._bHost);
    player._bLocal = Flag(s, player._bLocal);
    player._bEmpty = Flag(s, player._bEmpty);
    player._bReady = Flag(s, player._bReady);
    player._bCaptureObject = Flag(s, player._bCaptureObject);
    player._bSpectator = Flag(s, player._bSpectator);
    player._bVoicePuckIn = Flag(s, player._bVoicePuckIn);
    player._bVoiceThroughSpeakers = Flag(s, player._bVoiceThroughSpeakers);
    player._bConnected = Flag(s, player._bConnected);
    player._bGore = Flag(s, player._bGore);
}

template <typename S>
static void Name(S &s, CNetGame &game) {
    for (wchar &c : game._wszGameName)
        c = static_cast<wchar>(s.Number(static_cast<uint16_t>(c)));
    if (S::kReading)
        game._wszGameName[31] = 0;
}

template <typename S>
static void Game(S &s, CNetGameHelper &helper) {
    CNetGame &game = *reinterpret_cast<CNetGame *>(helper._bytes);
    uint32_t players = 0;
    for (int i = 0; i < 8; i++) {
        CNetPlayer &player = game._Player[i];
        const bool bThere = Flag(s, !player._bEmpty);
        if (S::kReading)
            player.Clear();
        if (!bThere)
            continue;
        Player(s, player);
        if (S::kReading && (player._bEmpty || player._Index != static_cast<uint32_t>(i)))
            s.Refuse();
        players++;
    }
    Name(s, game);
    Value(s, game._GameUniqueID);
    Value(s, game._crcLevel.crc);
    Value(s, game._Content);
    game._HostIndex = s.Number(static_cast<uint8_t>(game._HostIndex)) & 7;
    game._MaxPlayers = s.Number(static_cast<uint8_t>(game._MaxPlayers)) & 15;
    game._Difficulty = s.Number(static_cast<uint8_t>(game._Difficulty)) & 3;
    game._bLocked = Flag(s, game._bLocked);
    game._bManualSlotSelection = Flag(s, game._bManualSlotSelection);
    game._bAllowSpectators = Flag(s, game._bAllowSpectators);
    game._bAutoRecycleGames = Flag(s, game._bAutoRecycleGames);
    game._bGoreOption = Flag(s, game._bGoreOption);
    game._bSavepoint = Flag(s, game._bSavepoint);
    if (S::kReading) {
        game._Version = CNetHandshake::kVersion;  // of another one nobody reads this
        game._NumPlayers = players;
        if (game._Player[game._HostIndex]._bEmpty || game._MaxPlayers > 8)
            s.Refuse();
    }
}

// What the list of games shows; stays the same in every version
template <typename S>
static void Listed(S &s, CNetHandshakeGameFound &found) {
    CNetGame &game = *reinterpret_cast<CNetGame *>(found._GameHelper._bytes);
    Name(s, game);
    Value(s, game._crcLevel.crc);
    game._NumPlayers = s.Number(static_cast<uint8_t>(game._NumPlayers)) & 15;
    game._MaxPlayers = s.Number(static_cast<uint8_t>(game._MaxPlayers)) & 15;
    if (S::kReading)
        game._Version = found._Version;
}

// The players of one machine, one to four
template <typename S>
static void Machine(S &s, uint8_t &count, CNetPlayerHelper (&helpers)[4]) {
    Value(s, count);
    if (count < 1 || count > 4) {
        s.Refuse();
        count = 1;
    }
    for (int i = 0; i < count; i++)
        Player(s, *reinterpret_cast<CNetPlayer *>(helpers[i]._bytes));
}

template <typename S>
static void Lobby(S &s, CNetHandshakeLobby &lobby) {
    Value(s, lobby._UniqueID);
    s.Block(lobby._SlotID, sizeof lobby._SlotID);
    s.Block(lobby._SlotPriority, sizeof lobby._SlotPriority);
    Value(s, lobby._Seed);
    s.Block(lobby._HostData, sizeof lobby._HostData);
    for (uint32_t &id : lobby._PlayerUniqueID)
        Value(s, id);
    s.Block(lobby._PlayerSlotID, sizeof lobby._PlayerSlotID);
    s.Block(lobby._PlayerSlotPriority, sizeof lobby._PlayerSlotPriority);
    for (uint32_t &seqNum : lobby._PlayerSeqNum)
        Value(s, seqNum);
    lobby._bReady = Flag(s, lobby._bReady);
    lobby._bCancelReady = Flag(s, lobby._bCancelReady);
    lobby._bAllowCancelReady = Flag(s, lobby._bAllowCancelReady);
    lobby._bBeginGame = Flag(s, lobby._bBeginGame);
    lobby._bIsSpectator = Flag(s, lobby._bIsSpectator);
    Value(s, lobby._nextLevelCRC);
    Value(s, lobby._Content);
    lobby._bSavepoint = Flag(s, lobby._bSavepoint);
}

template <typename S>
static void Handshake(S &s, CNetHandshake &h) {
    Value(s, h._type);
    Value(s, h._seqNum);
    switch (h._type) {
    case 2:
        Value(s, h._findGame._Nonce);
        Value(s, h._findGame._Version);
        break;
    case 3:
        Value(s, h._gameFound._Nonce);
        Value(s, h._gameFound._Version);
        // Another version: enough to show it in the list
        Listed(s, h._gameFound);
        if (h._gameFound._Version == CNetHandshake::kVersion)
            Game(s, h._gameFound._GameHelper);
        break;
    case 4:
        // First of all: another version may send something else after it.
        Value(s, h._requestJoin._Version);
        if (h._requestJoin._Version != CNetHandshake::kVersion)
            break;
        Machine(s, h._requestJoin._NumPlayers, h._requestJoin._peerPlayer);
        h._requestJoin._bVoicePuckIn = Flag(s, h._requestJoin._bVoicePuckIn);
        h._requestJoin._bFromInvite = Flag(s, h._requestJoin._bFromInvite);
        break;
    case 5:
        Game(s, h._acceptJoin._GameHelper);
        break;
    case 6:
        Value(s, h._denyJoin._reason);
        break;
    case 7:
        Value(s, h._redeploy._nextLevelCRC);
        h._redeploy._isSavepoint = Flag(s, h._redeploy._isSavepoint);
        break;
    case 9:
        Value(s, h._leftGame._UniqueID);
        Value(s, h._leftGame._bDiffers);
        break;
    case 11:
        Value(s, h._ping._UniqueID);
        Value(s, h._ping._time);
        break;
    case 14:
        h._savepoint._requiresReboot = Flag(s, h._savepoint._requiresReboot);
        break;
    case 15:
        Value(s, h._status._UniqueID);
        h._status._bVoicePuckIn = Flag(s, h._status._bVoicePuckIn);
        h._status._bVoiceThroughSpeakers = Flag(s, h._status._bVoiceThroughSpeakers);
        break;
    case 16:
        Machine(s, h._newClient._NumPlayers, h._newClient._PlayerHelper);
        Value(s, h._newClient._TimeMs);
        break;
    case 17:
        Player(s, *reinterpret_cast<CNetPlayer *>(h._helloNewClient._PlayerHelper._bytes));
        Value(s, h._helloNewClient._TimeMs);
        break;
    case 18:
        Value(s, h._connected._UniqueID);
        Value(s, h._connected._RemoteUniqueID);
        break;
    case 19:
        Lobby(s, h._lobby);
        break;
    case 20:
        Value(s, h._offerTrade._UniqueID);
        Value(s, h._offerTrade._TradeSize);
        Text(s, h._offerTrade._szBufferName);
        break;
    case 21:
    case 22:
    case 23:
        Value(s, h._cancelTrade._UniqueID);
        break;
    case 24:
    case 25:
        Value(s, h._readyToSend._UniqueID);
        Value(s, h._readyToSend._BufferSize);
        break;
    case 26:
        Value(s, h._data._chunkNum);
        Value(s, h._data._sizeBytes);
        s.Block(h._data._pData, sizeof h._data._pData);
        Value(s, h._data._crc);
        if (h._data._sizeBytes > sizeof h._data._pData)
            s.Refuse();
        break;
    case 27:
    case 28:
        Value(s, h._doneSending._dataCRC);
        break;
    case 29:
        Value(s, h._chatMessage._UniqueID);
        Value(s, h._chatMessage._SizeBytes);
        Text(s, h._chatMessage._szMessage);
        break;
    case 30:
        Value(s, h._dropPlayer._UniqueID);
        Value(s, h._dropPlayer._LastTurn);
        Value(s, h._dropPlayer._Epoch);
        break;
    default:
        if (h._type < 1 || h._type > 30)
            s.Refuse();
        break;
    }
}

std::string Encode(const CNetHandshake &handshake) {
    Writer writer;
    CNetHandshake copy = handshake;
    Handshake(writer, copy);
    return std::move(writer.bytes);
}

bool Decode(std::string_view bytes, CNetHandshake &handshake) {
    Reader reader(bytes);
    CNetHandshake read = CNetHandshake::Blank();
    Handshake(reader, read);
    if (!reader.Good())
        return false;
    handshake = read;
    return true;
}

}  // namespace fswth::net_encoding
