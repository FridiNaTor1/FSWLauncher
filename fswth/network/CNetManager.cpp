#include "fswth/network/CNetManager.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <random>
#include <thread>

#include "engine/once.h"
#include "fswth/hud/hud_indicators/CHUDObjectiveBox.h"
#include "fswth/hud/hud_util/HUDTextTicker.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/coop_save.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/network/CLiveManager.h"
#include "fswth/network/CNetCommands.h"
#include "fswth/network/CNetError.h"
#include "fswth/network/CNetService.h"
#include "fswth/network/CNetState.h"
#include "fswth/network/CNetTimeout.h"
#include "fswth/network/game_content.h"
#include "fswth/network/local_session.h"
#include "fswth/network/net_encoding.h"
#include "fswth/network/player_view.h"
#include "fswth/network/live_service.h"
#include "fswth/network/wire.h"
#include "fswth/runtime/as_original.h"
#include "fswth/runtime/frame.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/strings.h"
#include "fswth/runtime/unported.h"
#include "fswth/sound/speech_lengths.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/ui/menusystem/CShellHandler.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

static bool g_bDesync;  // nothing reads it
static std::string s_OwnSpeech;  // speech_lengths::Own at the start of the mission

// The commands of a turn are for the second turn after it: so far a machine may be ahead of the last turn it has all
// commands of.
static constexpr uint32_t kTurnsAhead = 2;

// The next mission of the same session follows from the one before: every machine loads the same ones.
static uint32_t NextEpoch(uint32_t epoch) {
    epoch = epoch * 0x9e3779b1 + 0x7f4a7c15;
    return epoch ? epoch : 1;
}

void *OnlineAlloc(unsigned int size) {
    UNPORTED_RETURN("OnlineAlloc", void *);  // no caller in the original
}

void OnlineFree(void *pMemory) {
    UNPORTED("OnlineFree");  // no caller in the original
}

CNetGameSearch::CNetGameSearch() : _GameSelected(0xffffffff), _Count(0) {
}

CNetGameSearch::~CNetGameSearch() {
}

void CNetGameSearch::Remove(const uint32_t index) {
    if (!_Count)
        return;
    for (uint32_t i = index + 1; i < _Count; i++)
        _Result[i - 1] = _Result[i];
    _Count--;
}

// The word in the list of games for the way to a host; `place`: in the table of its limits (fsw/network/way.h)
static TConnectionQualityType QualityAt(int place) {
    static constexpr TConnectionQualityType WORDS[] = {
        eConnectionQuality_Great, eConnectionQuality_Good, eConnectionQuality_Fair, eConnectionQuality_Poor,
    };
    return WORDS[place];
}

// After several measurements, in ms; the usual one may be up to 120 for the best word.
static TConnectionQualityType QualityOf(uint32_t shortest, uint32_t usual) {
    using fsw::warriorspy::placeOf;
    return QualityAt(std::max(placeOf(static_cast<int>(shortest)), usual > 120 ? placeOf(static_cast<int>(usual)) : 0));
}

// The search repeats itself, so a game that is in the list already is only brought up to date.
void CNetGameSearch::AddLAN(const CNetGame &rGame, uint32_t roundTrip) {
    const CNetPlayer *const pHost = &rGame._Player[rGame._HostIndex & 7];
    uint32_t i = 0;
    while (i < _Count && _Result[i]._inAddr.S_un.S_addr != pHost->_inAddr.S_un.S_addr)
        i++;
    if (i == 16)
        return;
    CNetGameSearchResult &result = _Result[i];
    str::Copy(result._wszGameName, rGame._wszGameName, 32);
    result._NumPlayers = rGame._NumPlayers;
    result._bLocked = rGame._bLocked;
    result._bAllowSpectators = rGame._bAllowSpectators;
    result._crcLevel = rGame._crcLevel;
    result._MaxPlayers = rGame._MaxPlayers;
    result._inAddr = pHost->_inAddr;
    result._silent.Start(5000);
    // Both machines look for messages once a picture only: the shortest is nearest to the truth. The original had no word here.
    result._roundTrip = i == _Count ? roundTrip : std::min(result._roundTrip, roundTrip);
    result._Quality = QualityOf(result._roundTrip, result._roundTrip);
    result._sure = fsw::warriorspy::Quality::Kind::Sure;
    if (i == _Count)
        _Count++;
}

// A game of the list, again after every measurement of the way to it. One whose host did not answer leaves it.
void CNetGameSearch::AddMatch(COptiMatchResult *pResult) {
    if (_Count >= 16 || !pResult->pQosInfo)
        return;
    uint32_t i = 0;
    while (i < _Count && std::memcmp(&_Result[i]._pOptiMatchResult->SessionID, &pResult->SessionID, sizeof(XNKID)) != 0)
        i++;
    const XNQOSINFO &qos = *pResult->pQosInfo;
    const uint32_t shortest = qos.wRttMinInMsecs, usual = qos.wRttMedInMsecs;
    if (shortest == 0xffff && usual == 0xffff && !qos.dwUpBitsPerSec && !qos.dwDnBitsPerSec) {
        if (i != _Count)
            Remove(i);
        return;
    }
    if (i == _Count)
        _Count++;
    CNetGameSearchResult &result = _Result[i];
    str::Copy(result._wszGameName, reinterpret_cast<const wchar *>(pResult->GameName), 32);
    result._crcLevel = CRC(static_cast<uint32_t>(pResult->LevelCRC));
    result._NumPlayers = pResult->PublicFilled + pResult->PrivateFilled;
    result._MaxPlayers = pResult->PublicOpen + result._NumPlayers;
    result._pOptiMatchResult = pResult;
    result._pQuickMatchResult = nullptr;
    if (usual) {
        result._Quality = QualityOf(shortest, usual);
        result._sure = fsw::warriorspy::Quality::Kind::Sure;
        return;
    }
    // 0: nobody has measured the way to the host itself.
    uint32_t machine;
    std::memcpy(&machine, &pResult->SessionID, sizeof machine);
    const fsw::warriorspy::Quality quality = live_service::GetQuality(machine);
    result._sure = quality.kind;
    result._Quality = quality.kind == fsw::warriorspy::Quality::Kind::Unknown ? eConnectionQuality_Any : QualityAt(quality.place);
}

void CNetGameSearch::AddMatch(CQuickMatchResult *pResult) {
    if (_Count >= 16)
        return;
    CNetGameSearchResult &result = _Result[_Count++];
    str::Copy(result._wszGameName, reinterpret_cast<const wchar *>(pResult->GameName), 32);
    result._crcLevel = CRC(static_cast<uint32_t>(pResult->LevelCRC));
    result._NumPlayers = pResult->PublicFilled + pResult->PrivateFilled;
    result._pQuickMatchResult = pResult;
    result._pOptiMatchResult = nullptr;
}

const CNetGameSearchResult &CNetGameSearch::Get(const uint32_t index) const {
    return _Result[index & 15];
}

void CNetGameSearch::SetGame(const uint32_t index) {
    _GameSelected = index;
}

void CNetGameSearch::Reset() {
    for (CNetGameSearchResult &result : _Result) {
        result._pOptiMatchResult = nullptr;
        result._pQuickMatchResult = nullptr;
        result._Quality = eConnectionQuality_Fair;
    }
    _Count = 0;
}

uint32_t CNetGameSearch::GetCount() const {
    return _Count;
}

CNetManager &CNetManager::Get() {
    return fsw::Once([]() -> auto & {
        static CNetManager singleton;
        return singleton;
    });
}

unsigned int strlcpy(char *dest, const char *src, unsigned int size) {
    UNPORTED_RETURN("strlcpy", unsigned int);  // no caller in the original
}

unsigned int strlcat(char *dest, const char *src, unsigned int count) {
    UNPORTED_RETURN("strlcat", unsigned int);  // no caller in the original
}

bool CNetManager::Init() {
    if (_isInit)
        return true;
    static bool bOnce = false;
    if (!CNetSocket::IsLinkStatusOK() || !CNetSocket::InitNetworkStack() || !_voice.Setup(bOnce))
        return false;
    bOnce = true;
    if (!_broadcast.Setup(CNetSocket::SOCKET_TYPE_UDP_BROADCAST, 1002)
            || !_handshake.CNetSocket::Setup(CNetSocket::SOCKET_TYPE_UDP_DIRECT, 1001)
            || !_socket.Setup(CNetSocket::SOCKET_TYPE_UDP_DIRECT, 1000))
        return false;
    _isInit = true;
    return true;
}

// Before a level is loaded and after the last one. The original forgot the open handshakes with the rest; a start of the
// game that was lost on the way then never arrived.
void CNetManager::Cleanup() {
    if (_state != MULTIPLAYER_GAME_STATE_NONE && CNetState::Get()._bNetworking) {
        if (_epoch) {
            // The others may still need the last turns of this mission, and nobody answers here while loading.
            for (int i = 0; i < local_players::kMax; i++)
                for (CNetCommandSet *pSet = _history[i].GetFirst(); pSet; pSet = _history[i].GetNext())
                    if (static_cast<int32_t>(pSet->_Header.onTimeStamp._netTime - _lastTurnSent) > -4)
                        wire::Linger(wire::Channel::Commands, wire::Self(), wire::kEveryone,
                                CNetSocket::MakeDatagram(pSet, nullptr));
            _lastEpoch = _epoch;
            _epoch = 0;
        }
        _handshake.Linger();
        wire::SetLoading(true);
    } else {
        _handshake.Cleanup();
    }
    ClearTurns();
}

void CNetManager::Reset() {
    ClearTurns();
    _broadcast.Close();
    _handshake.Clear();
    _handshake.Close();
    _socket.Close();
    _game.Clear();
    _voice.Reset();
    _GameSearch.Reset();
    _wasIKicked = false;
    _isInit = false;
    _bLAN = false;
    _bBeginGame = false;
    _bAllowCancelReady = false;
    _bLobbyChanged = false;
    _isHost = false;
    _isPaused = false;
    _isSavepoint = false;
    _state = MULTIPLAYER_GAME_STATE_NONE;
    _isConfirmingDropPlayer = false;
    _hostTime = 0;
    _synced = true;
    _skipCinematic = false;
    _findGameNonce = 0;
    _asked.clear();
    _replyGameNonce = 0;
    _bLinkStatus = true;
    _bJoinFirstGame = false;
    _bWaitForWay = false;
    _pJoiningPlayer = nullptr;
    _CurrentBanned = 0;
    _SyncDataIndex = -1;
    for (CNetUserID &banned : _Banned)
        banned = {};
    for (CNetTimer &timer : _ConnectionsTimer)
        timer.Start(10000);
    _epoch = _nextEpoch = _lastEpoch = _saveEpoch = 0;
    for (DroppedPlayer &dropped : _dropped)
        dropped = {};
    std::fill(std::begin(_lobbySeqNum), std::end(_lobbySeqNum), 0);
    _NumRemovePlayers = 0;
    _outOfGame.clear();
    _early.clear();
    _begin.clear();
    _searchTimer.Start(1000);
}

// A mission is loaded (not: the menus).
void CNetManager::AfterLoading() {
    speech_lengths::Forget();
    if (CReplayManager::Get().GetPlaybackStream())
        speech_lengths::UseKept(CReplayManager::Get()._lines);
    else if (speech_lengths::g_AfterLoading)
        speech_lengths::g_AfterLoading();
    _bWaitForSpeech = false;
    for (CNetTimer &timer : _keepAliveDropTimer)
        timer.Restart();
    _keepAliveResendTimer.Restart();
    _linkTestTimer.Restart();
    _dropPlayerTimer.Restart();
    _resendTimer.Restart();
    if (_state == MULTIPLAYER_GAME_STATE_NONE || !CNetState::Get()._bNetworking)
        return;
    _epoch = _nextEpoch ? _nextEpoch : NextEpoch(_lastEpoch);
    _nextEpoch = 0;
    // The first turn (0, or a later one from a save) is a turn too: nobody starts before everybody has loaded.
    _turnBefore = CNetTimeStamp::GetTickCount()._netTime - 1;
    _syncHistory._LastTurn = _turnBefore;
    _lastTurnSent = _turnBefore;
    _bFirstPicture = true;
    wire::SetLoading(false);
    wire::StopLingering();
    // The lines' lengths of the host's are the session's (speech_lengths.h).
    s_OwnSpeech = speech_lengths::Own();
    const std::string &speech = s_OwnSpeech;
    if (!_isHost) {
        wire::Fetch(wire::Block::Speech, _epoch, speech);
        _bWaitForSpeech = true;
        return;
    }
    wire::Offer(wire::Block::Speech, _epoch, speech);
    speech_lengths::Use(speech);
    for (uint32_t i = 0; i < 8; i++)
        if (!_game._Player[i]._bEmpty && _dropped[i].epoch && _dropped[i].epoch != _epoch
                && wire::FirstAt(_game._Player[i]._inAddr.S_un.S_addr) == _game._Player[i]._inAddr.S_un.S_addr)
            SendDropPlayer(_game._Player[i]._UserID._UniqueID);
}

// The first picture of a level can take many seconds: the graphics chip gets its textures and programs with it. The machine
// can't answer then, so it says that it loads; else it was given up.
bool CNetManager::BeforePicture() {
    if (!_bFirstPicture)
        return false;
    _bFirstPicture = false;
    if (_epoch)
        wire::SetLoading(true);
    if (s_pFirstPicture)
        s_pFirstPicture();
    return true;
}

void CNetManager::AfterPicture() {
    if (!_epoch || !wire::IsLoading(wire::Self()))
        return;
    wire::SetLoading(false);
    for (CNetTimer &timer : _keepAliveDropTimer)
        timer.Restart();
}

uint32_t CNetManager::GetVersion() const {
    return CNetHandshake::kVersion;  // was 0xddeeaadd
}

bool CNetManager::GetLinkStatus() const {
    return _bLinkStatus;
}

void CNetManager::UpdateHandshake() {
    CNetService::Get().Update();
    _voice.Update();
    if (_state == MULTIPLAYER_GAME_STATE_NONE)
        return;
    _handshake.Update();
    switch (_state) {
    case MULTIPLAYER_GAME_STATE_GAME_SEARCH:
        UpdateLANGameSearch();
        break;
    case MULTIPLAYER_GAME_STATE_REQUEST_JOIN:
        UpdateRequestJoin();
        break;
    case MULTIPLAYER_GAME_STATE_IN_LOBBY:
        UpdateInLobby();
        break;
    case MULTIPLAYER_GAME_STATE_NET_TIME_SYNC:
        _broadcast.Close();
        break;
    default:
        break;
    }
}

void CNetManager::Update() {
    CNetService::Get().Update();
    _voice.Update();
    if (_isPaused)
        return;
    const CReplayManager &replay = CReplayManager::Get();
    const bool bPaused = replay._bWasPaused || replay._bLocked;
    if (_state == MULTIPLAYER_GAME_STATE_NONE) {
        if (!bPaused)
            UpdateSinglePlayer();
        return;
    }
    // Several players at one machine can stop the game, as one alone can.
    if (bPaused && !CNetState::Get()._bNetworking)
        return;
    UpdateGameSync();
    if (_state == MULTIPLAYER_GAME_STATE_NET_TIME_SYNC)
        UpdateTimeSync();
    else if (_state == MULTIPLAYER_GAME_STATE_IN_GAME)
        UpdateMultiPlayer();
}

void CNetManager::UpdateGameStateUpload() {
    UNPORTED("CNetManager::UpdateGameStateUpload");  // no caller in the original
}

void CNetManager::UpdateGameStateDownload() {
    UNPORTED("CNetManager::UpdateGameStateDownload");  // no caller in the original
}

// The host's saved mission went to the others here (Xbox: "savepoint"); the players at this machine take part in the
// turns from here on.
void CNetManager::UpdateGameState() {
    for (CNetPlayer &player : _game._Player)
        if (!player._bEmpty && player._bLocal)
            player._bSynced = true;
}

// The frames wait while a turn is due whose commands have not all arrived; they are for the second turn after the one they
// were given in. The original waited up to a turn (330 ms) too early, as it looked at the turn before this frame's step.
bool CNetManager::FrameLock_Begin() {
    if (!CNetState::Get()._bNetworking || !_game._NumPlayers) {
        if (CReplayManager::Get().GetPlaybackStream())
            ProcessReplayPackets();
        return false;
    }
    UpdateGameState();
    const CNetPlayer *const pLocal = _game.GetLocalPlayer(0);
    const uint32_t turn = (ZeroTime::GetSimTime()._lCurrentTime + frame::StepMs()) / 330, last = _syncHistory._LastTurn;
    _isPaused = !_synced || !pLocal || !pLocal->_bSynced
            || (_epoch && (last == _turnBefore || static_cast<int32_t>(turn - last) > static_cast<int32_t>(kTurnsAhead)));
    if (!_isPaused)
        _dropPlayerTimer.Restart();
    if (_dropPlayerTimer.GetProgress() > 0.8f)
        local_players::ForEach([] { HUDObjectiveBox->ShowSave(LocationGetString(CRC(static_cast<int>(0x476051ca)))); });
    if (_isPaused) {
        ProcessNetworkPackets();
        ProcessAllMessages();
        if (_state == MULTIPLAYER_GAME_STATE_IN_GAME) {
            UpdateGameSync();
            if (_epoch) {
                SendCommands();
                DoResends();
            }
            UpdateDropPlayer();
        }
    }
    _voice.Update();
    return _isPaused;
}

void CNetManager::Sleep(uint32_t sleep) {
    std::this_thread::sleep_for(std::chrono::milliseconds(sleep));
}

// Held the consoles at 30 frames a second by Sleep and let one that was behind catch up; display::EndStep does both.
void CNetManager::FrameLock_End() {
}

bool CNetManager::CreateMatch(const CRC crcLevel, const bool bLAN) {
    _bLAN = bLAN;
    return bLAN || CNetService::Get().CreateMatch(crcLevel, 0, 0, 0, true);
}

bool CNetManager::CreateMatchUpdate() {
    if ((_bLAN || CNetService::Get().IsMatchCreated()) && _state == MULTIPLAYER_GAME_STATE_NONE) {
        _isHost = true;
        coop_save::Enter(false);
        bool bCreated;
        if (!_bLAN)
            bCreated = CNetService::Get().HostGame();
        else if (CNetService::Get().IsLoggedIn())
            bCreated = _game.InitSession(CLiveManager::Get()._logon._loggedInUser.szGamertag,
                    CLiveManager::Get()._logon._loggedInUser.xuid);
        else
            bCreated = _game.InitSession(nullptr);
        if (!bCreated)
            return false;
        _game._Content = game_content::Of(_game._crcLevel);
        _game._bSavepoint = CNetState::Get()._bContinue;
        wire::SetHosting(true);
        wire::Announce(_bLAN);
        _state = MULTIPLAYER_GAME_STATE_IN_LOBBY;
    }
    return _bLAN || !CLiveManager::Get().IsMatchCreateFailed();
}

void CNetManager::CreateMatchCancel() {
    if (!_bLAN)
        CNetService::Get().CloseMatch();
    Reset();
    Init();
}

bool CNetManager::IsMatchCreated() const {
    return _bLAN || CNetService::Get().IsMatchCreated();
}

bool CNetManager::QuickMatch(const CRC crcLevel, const bool bLAN) {
    _denied = CNetHandshakeDenyJoin::NO_ANSWER;
    QuickMatchCancel();
    _bLAN = bLAN;
    _bJoinFirstGame = true;
    if (!_bLAN)
        return CNetService::Get().QuickMatch(crcLevel, 0, 0, 0);
    SendFindGame();
    return true;
}

bool CNetManager::QuickMatchUpdate() {
    if (_bLAN) {
        UpdateLANGameSearch();
        return true;
    }
    const bool bSearching = CNetService::Get().QuickMatchUpdate();
    _GameSearch.Reset();
    if (!bSearching) {
        CQuickMatchQueryResults &results = CLiveManager::Get()._quickmatchQuery.Results;
        for (uint32_t i = 0; i < results.m_dwSize; i++)
            _GameSearch.AddMatch(&results.v[i]);
    }
    return true;
}

void CNetManager::QuickMatchCancel() {
    if (!_bLAN)
        CNetService::Get().QuickMatchCancel();
    Reset();
    Init();
}

bool CNetManager::OptiMatch(const CRC crcLevel, const bool bLAN) {
    OptiMatchCancel();
    _bLAN = bLAN;
    if (!_bLAN)
        return CNetService::Get().OptiMatch(crcLevel, 0, 0, 0);
    SendFindGame();
    return true;
}

bool CNetManager::OptiMatchUpdate() {
    if (_bLAN) {
        UpdateLANGameSearch();
        return true;
    }
    CNetService::Get().OptiMatchUpdate();
    COptiMatchQueryResults &results = CLiveManager::Get()._optimatchQuery.Results;
    // The search repeats itself (CLiveManager::OptiMatchUpdate), so a game that is gone leaves the list too.
    _GameSearch.Reset();
    for (uint32_t i = 0; i < results.m_dwSize; i++)
        _GameSearch.AddMatch(&results.v[i]);
    return true;
}

void CNetManager::OptiMatchCancel() {
    if (!_bLAN)
        CNetService::Get().OptiMatchCancel();
    Reset();
    Init();
}

void CNetManager::JoinGame(const CNetGameSearchResult &GameResult) {
    _denied = CNetHandshakeDenyJoin::NO_ANSWER;
    if (!_bLAN)
        CNetService::Get().JoinGame(GameResult);
    else
        _joinAddress = GameResult._inAddr.S_un.S_addr;
}

void CNetManager::LeaveGame() {
    SendLeftGame();
    if (!_bLAN) {
        CNetService::Get().EndMatch(_isHost);
        if (_isHost)
            CNetService::Get().CloseMatch();
    }
    Reset();
    Init();
}

// Xbox Live gave the host's address with the game; here the way to him is still being opened, and UpdateRequestJoin asks
// him when it is there.
bool CNetManager::JoinInternetGame(CNetGame &game) {
    _denied = CNetHandshakeDenyJoin::NO_ANSWER;
    _bLAN = false;
    _isHost = false;
    _game = game;
    _bWaitForWay = true;
    _timeout.Clear();
    _state = MULTIPLAYER_GAME_STATE_REQUEST_JOIN;
    return true;
}

// In both nobody calls: the lobby's start is SendLobby, the end LeaveGame.
bool CNetManager::BeginInternetGame() {
    if (!_isHost || _state != MULTIPLAYER_GAME_STATE_IN_LOBBY || _game._NumPlayers < 2)
        return false;
    SendHandshakeToAllPlayers(CNetHandshake(12));
    _state = MULTIPLAYER_GAME_STATE_NET_TIME_SYNC;
    return true;
}

bool CNetManager::EndInternetGame() {
    LeaveGame();
    return true;
}

void CNetManager::Ban(const CNetUserID &rUserID) {
    _Banned[_CurrentBanned] = rUserID;
    _CurrentBanned = (_CurrentBanned + 1) & 0xf;
}

bool CNetManager::IsBanned(const CNetUserID &rUserID) const {
    // Without an account nobody has a number of their own.
    return _isHost && rUserID._xuid.qwUserID && std::any_of(std::begin(_Banned), std::end(_Banned),
            [&](const CNetUserID &banned) { return banned.AreUsersIdentical(rUserID); });
}

void CNetManager::ClearBan(const CNetUserID &rUserID) {
    for (CNetUserID &banned : _Banned)
        if (banned.AreUsersIdentical(rUserID))
            banned = {};
}

bool CNetManager::KickPeer(const CNetUserID &rUserID) {
    if (!_isHost || _game._NumPlayers < 1)
        return false;
    const CNetPlayer *const pPlayer = _game.GetPlayerByUniqueID(rUserID._UniqueID);
    if (!pPlayer || pPlayer->_bLocal)
        return false;
    Ban(rUserID);
    sockaddr_in address{};
    address.sin_addr.S_un.S_addr = wire::FirstAt(pPlayer->_inAddr.S_un.S_addr);
    if (!_handshake.SendTo(CNetHandshake(8), address))
        return false;
    SendDropPlayer(pPlayer->_UserID._UniqueID);
    return true;
}

bool CNetManager::DropPlayer() {
    if (!_isPaused)
        return false;
    Reset();
    Init();
    return true;
}

// The host's choice for everybody: the next mission, or the save of this one. The original told the others with a
// handshake of its own to load that level at once, from Update in the middle of a mission, and had nobody who called it;
// here they come back to the lobby after a mission as they always did, and what the host says there names the mission.
bool CNetManager::Redeploy(CRC nextLevelCRC, bool isSavepoint) {
    if (!_isHost)
        return false;
    SetMission(nextLevelCRC, isSavepoint, game_content::Of(nextLevelCRC));
    return SendLobby(false, false, false, false, nullptr);
}

int CNetManager::s_nPatience = 6000;
void (*CNetManager::s_pFirstPicture)();
void (*CNetManager::s_OnSave)(std::string &);

// The mission begins, maybe from the host's save, which everybody has to have. false: not all there yet
bool CNetManager::ReceiveSave() {
    _bSaveUnusable = false;
    if (!_game._bSavepoint) {
        coop_save::SetKept({});
        return true;
    }
    const CRC campaign = CCampaignManager::Get().GetCampaignFromLevel(_game._crcLevel);
    if (_isHost) {
        std::vector<unsigned char> data;
        coop_save::Read(campaign, data);
        wire::Offer(wire::Block::Save, _nextEpoch, {data.begin(), data.end()});
    } else {
        std::string data;
        if (_saveEpoch != _nextEpoch)
            wire::Fetch(wire::Block::Save, _saveEpoch = _nextEpoch);
        if (!wire::Fetched(wire::Block::Save, _nextEpoch, data))
            return false;
        std::printf("network: the host's save, %u bytes\n", static_cast<unsigned>(data.size()));
        if (s_OnSave)
            s_OnSave(data);
        coop_save::SetKept({data.begin(), data.end()});
    }
    if (!coop_save::Load(campaign)) {
        std::fprintf(stderr, "network: the save can't be read, the mission begins at its start\n");
        _bSaveUnusable = !_isHost;
    }
    return true;
}

// Another one than before: nobody has a squad in it yet, and nobody is ready for it.
void CNetManager::SetMission(CRC level, bool bSavepoint, uint32_t content) {
    if (level == _game._crcLevel && bSavepoint == _game._bSavepoint)
        return;
    _game._bSavepoint = bSavepoint;
    _game._Content = content;
    CNetState::Get().SetLevel(level);
    for (CNetPlayer &player : _game._Player) {
        player._bReady = false;
        std::fill(std::begin(player._SlotID), std::end(player._SlotID), 0xff);
        std::fill(std::begin(player._SlorPriorities), std::end(player._SlorPriorities), 0xff);
    }
    _bLobbyChanged = true;
    _bPriorityChanged = true;
    CUIGameSettings::Get()._bNewGame = true;
    if (!_isHost && !CanPlay(_game)) {
        SendLeftGame();
        CNetState::Get().NetworkReset();
        return;
    }
    CNetState &state = CNetState::Get();
    switch (state.GetState()) {
    case NETSTATE_FACTIONSELECTION:
    case NETSTATE_SLOTSELECTION:
    case NETSTATE_BRIEFING:
    case NETSTATE_SETTINGS:
    case NETSTATE_PLAYERS:
        state.SetState(NETSTATE_FACTIONSELECTION, 0);
        break;
    default:
        break;
    }
}

bool CNetManager::IsGameStarted() {
    return _state == MULTIPLAYER_GAME_STATE_NET_TIME_SYNC;
}

bool CNetManager::IsGameSearchFailed() {
    return _state == MULTIPLAYER_GAME_STATE_NONE;
}

void CNetManager::Send(CNetCommandSet &set) {
    _CommandSet->Merge(set);
}

uint32_t CNetManager::GetNumRemotePlayers() const {
    return static_cast<uint32_t>(std::count_if(std::begin(_game._Player), std::end(_game._Player),
            [](const CNetPlayer &player) { return !player._bEmpty && !player._bLocal; }));
}

// The state's hash against the other machines'; how far they are decides how long this one may go on.
void CNetManager::UpdateGameSync() {
    static uint32_t s_FramesDesynced = 0;
    if (!_synced) {
        if (++s_FramesDesynced > 25)
            g_bDesync = true;
        return;
    }
    if (!CNetState::Get()._bNetworking)
        CNetSyncHash::Update();
    const bool bSynced = _syncHistory.Update(GetNumRemotePlayers());
    const uint32_t lastTurn = _syncHistory._LastTurn;
    _lag.UpdateOGotTime(CNetTimeStamp(lastTurn));
    _lag.UpdateGotTime(CNetTimeStamp(CNetLag::_Lag + lastTurn));
    if (!bSynced)
        _synced = false;
}

bool CNetManager::IsSkipping() const {
    if (!_skipCinematic)
        return false;
    _skipCinematic = false;
    return true;
}

bool CNetManager::SendSkipCinematic() {
    if (CNetState::Get()._bNetworking)
        SendHandshakeToAllPlayers(CNetHandshake(13));
    _skipCinematic = true;
    return true;
}

bool CNetManager::SendStatus() {
    CNetPlayer *const pLocal = _game.GetLocalPlayer(0);
    if (!pLocal)
        return true;
    pLocal->_bVoicePuckIn = _voice.IsVoicePuckIn();
    CNetHandshake handshake(15);
    handshake._status._UniqueID = pLocal->_UserID._UniqueID;
    handshake._status._bVoicePuckIn = pLocal->_bVoicePuckIn;
    handshake._status._bVoiceThroughSpeakers = CNetState::Get()._bVoiceThroughSpeakers;
    SendHandshakeToAllPlayers(handshake);
    return true;
}

void CNetManager::ProcessHandshakeStatus(const CNetHandshake &rHandshake) {
    CNetPlayer *const pPlayer = _game.GetPlayerByUniqueID(rHandshake._status._UniqueID);
    if (!pPlayer)
        return;
    pPlayer->_bVoicePuckIn = rHandshake._status._bVoicePuckIn;
    pPlayer->_bVoiceThroughSpeakers = rHandshake._status._bVoiceThroughSpeakers;
}

// The host tells the others who came: all players of the new machine.
bool CNetManager::SendNewClient() {
    if (!_pJoiningPlayer)
        return true;
    CNetHandshake handshake(16);
    uint8_t count = 0;
    for (const CNetPlayer &player : _game._Player)
        if (!player._bEmpty && count < 4
                && wire::MachineOf(player._inAddr.S_un.S_addr) == wire::MachineOf(_pJoiningPlayer->_inAddr.S_un.S_addr))
            *reinterpret_cast<CNetPlayer *>(handshake._newClient._PlayerHelper[count++]._bytes) = player;
    handshake._newClient._NumPlayers = count;
    SendToMachines(handshake, _pJoiningPlayer);
    _pJoiningPlayer = nullptr;
    return true;
}

// The original then said hello to the new one, who told the host that this way works too (CNetHandshakeHelloNewClient,
// CNetHandshakeConnected). Here every way leads over the host (wire.h).
void CNetManager::ProcessHandshakeNewClient(const CNetHandshake &rHandshake) {
    const CNetHandshakeNewClient &client = rHandshake._newClient;
    for (int i = 0; i < client._NumPlayers; i++) {
        const CNetPlayer &player = *reinterpret_cast<const CNetPlayer *>(client._PlayerHelper[i]._bytes);
        if (player._bEmpty || player._Index >= 8 || !_game._Player[player._Index]._bEmpty)
            continue;
        CNetPlayer &added = _game._Player[player._Index];
        added = player;
        added._bLocal = false;
        _dropped[player._Index] = {};
        _lobbySeqNum[player._Index] = 0;
        _game._NumPlayers = (_game._NumPlayers + 1) & 0xf;
        _voice.AddPlayer(added);
    }
}

bool CNetManager::SendLobby(const bool bReady, const bool bCancelReady, const bool bAllowCancelReady,
        const bool bBeginGame, CNetPlayer *pToPlayer) {
    static std::minstd_rand s_Random(std::random_device{}());
    for (int i = 0; i < local_players::kMax; i++) {
        CNetPlayer *const pLocal = _game.GetLocalPlayer(i);
        if (!pLocal || (_isHost && i > 0))
            break;
        CNetHandshake handshake(19);
        CNetHandshakeLobby &lobby = handshake._lobby;
        pLocal->_bReady = bReady;
        lobby._UniqueID = pLocal->_UserID._UniqueID;
        lobby._bReady = bReady;
        lobby._bCancelReady = bCancelReady;
        std::copy(std::begin(pLocal->_SlotID), std::end(pLocal->_SlotID), lobby._SlotID);
        std::copy(std::begin(pLocal->_SlorPriorities), std::end(pLocal->_SlorPriorities), lobby._SlotPriority);
        lobby._bIsSpectator = pLocal->_bSpectator;
        lobby._nextLevelCRC = static_cast<uint32_t>(_game._crcLevel.crc);
        lobby._bSavepoint = _game._bSavepoint;
        lobby._Content = _game._Content;
        if (_isHost) {
            lobby._bAllowCancelReady = bAllowCancelReady;
            lobby._bBeginGame = bBeginGame;
            lobby._Seed = static_cast<uint32_t>(s_Random());
            if (!CCampaignManager::Get().IsVSMultiplayer())
                CSpawnManager::Get().SetupReplacementPacket();
            CUIGameSettings &settings = CUIGameSettings::Get();
            lobby.SetHostData(settings.GetShellVariables(), settings.GetShellVariablesSize());
            lobby.SendSlotData();
            _bBeginGame = bBeginGame;
            if (bBeginGame) {
                CRandomManager::Get().ResetSeeds(lobby._Seed);
                _nextEpoch = lobby._Seed;
                _game._bLocked = true;
            }
        }
        if (!_isHost)
            _lobbySeqNum[pLocal->_Index & 7] = handshake._seqNum;
        if (pToPlayer)
            _handshake.SendTo(handshake, *pToPlayer);
        else
            SendHandshakeToAllPlayers(handshake);
    }
    _bLobbyChanged = false;
    return true;
}

void CNetManager::ProcessHandshakeLobby(const CNetHandshake &rHandshake) {
    const CNetHandshakeLobby &lobby = rHandshake._lobby;
    CNetPlayer *const pPlayer = _game.GetPlayerByUniqueID(lobby._UniqueID);
    if (!_bProcessLobby || !pPlayer)
        return;
    // One that was sent again must not take a newer one back.
    uint32_t &lastSeqNum = _lobbySeqNum[pPlayer->_Index & 7];
    if (lastSeqNum && static_cast<int32_t>(rHandshake._seqNum - lastSeqNum) < 0 && !lobby._bBeginGame)
        return;
    lastSeqNum = rHandshake._seqNum;
    const CRC level(static_cast<int>(lobby._nextLevelCRC));
    const bool bOther = level != _game._crcLevel || lobby._bSavepoint != _game._bSavepoint;
    if (_isHost) {
        // He does not know yet which mission is next.
        if (bOther) {
            const CNetPlayer *const pLocal = _game.GetLocalPlayer(0);
            if (wire::FirstAt(pPlayer->_inAddr.S_un.S_addr) == pPlayer->_inAddr.S_un.S_addr)
                SendLobby(pLocal && pLocal->_bReady, false, true, false, pPlayer);
            return;
        }
        pPlayer->_bSpectator = lobby._bIsSpectator;
        for (int i = 0; i < 4; i++) {
            const unsigned char slot = lobby._SlotID[i];
            const bool bTaken = slot != 0xff && std::any_of(std::begin(_game._Player), std::end(_game._Player),
                    [&](const CNetPlayer &other) {
                        return !other._bEmpty && &other != pPlayer
                                && std::find(std::begin(other._SlotID), std::end(other._SlotID), slot) != std::end(other._SlotID);
                    });
            if (bTaken)
                continue;
            pPlayer->_SlotID[i] = slot;
            pPlayer->_SlorPriorities[i] = lobby._SlotPriority[i];
        }
        if (lobby._bReady) {
            pPlayer->_bReady = true;
        } else if (!_bBeginGame && lobby._bCancelReady) {
            pPlayer->_bReady = false;
            CNetPlayer *const pLocal = _game.GetLocalPlayer(0);
            if (wire::FirstAt(pPlayer->_inAddr.S_un.S_addr) == pPlayer->_inAddr.S_un.S_addr)
                SendLobby(pLocal && pLocal->_bReady, false, true, false, pPlayer);
        }
        _bLobbyChanged = true;
        _bPriorityChanged = true;
        return;
    }
    if (bOther && !pPlayer->_bHost)
        return;
    if (bOther) {
        SetMission(level, lobby._bSavepoint, lobby._Content);
        if (_state == MULTIPLAYER_GAME_STATE_NONE)
            return;
        _bAllowCancelReady = true;  // back from "ready" to the choice of the squads
    }
    if (lobby._bBeginGame) {
        // Everybody has to start with the same players.
        for (const uint32_t uniqueID : lobby._PlayerUniqueID)
            if (uniqueID != 0xffffffff && !_game.GetPlayerByUniqueID(uniqueID)) {
                _begin.assign(1, rHandshake);
                return;
            }
        for (uint32_t i = 0; i < 8; i++) {
            const CNetPlayer &player = _game._Player[i];
            if (!player._bEmpty && std::find(std::begin(lobby._PlayerUniqueID), std::end(lobby._PlayerUniqueID),
                    player._UserID._UniqueID) == std::end(lobby._PlayerUniqueID))
                RemoveRemotePlayer(i);
        }
    }
    pPlayer->_bSpectator = lobby._bIsSpectator;
    pPlayer->_bReady = lobby._bReady;
    if (lobby._bBeginGame) {
        CRandomManager::Get().ResetSeeds(lobby._Seed);
        _nextEpoch = lobby._Seed;
        _bBeginGame = true;
    } else if (lobby._bAllowCancelReady) {
        _bAllowCancelReady = true;
    }
    if (pPlayer->_bHost) {
        CUIGameSettings::Get().SetShellVariables(lobby._HostData);
        CNetHandshakeLobby(lobby).ProcessSlotData();
    }
}

bool CNetManager::SendHandshakeToAllPlayers(const CNetHandshake &rHandshake) {
    SendToMachines(rHandshake, nullptr);
    return true;
}

bool CNetManager::SendChatMessage(const char *pszMessage) {
    const CNetPlayer *const pLocal = _game.GetLocalPlayer();
    if (!pLocal)
        return false;
    CNetHandshake handshake(29);
    handshake._chatMessage._UniqueID = pLocal->_UserID._UniqueID;
    handshake._chatMessage.SetMessage(pszMessage);
    return SendHandshakeToAllPlayers(handshake);
}

// The original only looked for the player.
void CNetManager::ProcessHandshakeChatMessage(const CNetHandshake &rHandshake) {
}

// The host only: that player and the others at his machine are out. In a mission after the last turn that the host has of
// all of them; until then it repeats what somebody may be missing.
bool CNetManager::SendDropPlayer(const uint32_t UniqueID) {
    const CNetPlayer *const pPlayer = _game.GetPlayerByUniqueID(UniqueID);
    if (!_isHost || !pPlayer || pPlayer->_bLocal)
        return false;
    const uint32_t machine = wire::MachineOf(pPlayer->_inAddr.S_un.S_addr);
    wire::Drop(pPlayer->_inAddr.S_un.S_addr);
    if (_epoch)
        ProcessNetworkPackets();
    CNetHandshake handshake(30);
    handshake._dropPlayer._UniqueID = UniqueID;
    handshake._dropPlayer._Epoch = _epoch ? _epoch : _nextEpoch;
    handshake._dropPlayer._LastTurn = 0xffffffff;
    bool bFirst = true;
    for (const CNetPlayer &player : _game._Player) {
        if (player._bEmpty || wire::MachineOf(player._inAddr.S_un.S_addr) != machine)
            continue;
        const uint32_t last = _lastReceived[player._Index & 7];
        if (bFirst || static_cast<int32_t>(last - handshake._dropPlayer._LastTurn) < 0)
            handshake._dropPlayer._LastTurn = last;
        bFirst = false;
    }
    SendToMachines(handshake, pPlayer);
    ProcessHandshakeDropPlayer(handshake);
    return true;
}

void CNetManager::ProcessHandshakeDropPlayer(const CNetHandshake &rHandshake) {
    const CNetHandshakeDropPlayer &drop = rHandshake._dropPlayer;
    const CNetPlayer *const pPlayer = _game.GetPlayerByUniqueID(drop._UniqueID);
    if (!pPlayer)
        return;
    if (pPlayer->_bLocal) {
        CNetState::Get().NetworkReset();
        return;
    }
    // Back in the menus already, or still there
    if (!IsPending() && (!drop._Epoch || drop._Epoch == _lastEpoch)) {
        RemoveRemotePlayer(pPlayer->_Index);
        return;
    }
    const uint32_t machine = wire::MachineOf(pPlayer->_inAddr.S_un.S_addr);
    for (const CNetPlayer &player : _game._Player) {
        if (player._bEmpty || wire::MachineOf(player._inAddr.S_un.S_addr) != machine)
            continue;
        DroppedPlayer &dropped = _dropped[player._Index & 7];
        dropped.epoch = drop._Epoch;
        dropped.lastTurn = drop._LastTurn;
        dropped.repeat.Start(5000);
        _handshake.Expire(player._inAddr);
        if (_isHost && _NumRemovePlayers < 8 && std::find(_RemovePlayer, _RemovePlayer + _NumRemovePlayers,
                player._UserID._UniqueID) == _RemovePlayer + _NumRemovePlayers)
            _RemovePlayer[_NumRemovePlayers++] = player._UserID._UniqueID;
        for (CNetCommandSet *pSet = _in.GetFirst(); pSet;) {
            if (pSet->_UniqueID == player._UserID._UniqueID && !IsExpected(player, pSet->_Header.onTimeStamp._netTime)) {
                _in.RemoveCurrent();
                pSet = _in.GetCurrent();
            } else {
                pSet = _in.GetNext();
            }
        }
    }
}

// He has been asked by the host to go.
void CNetManager::ProcessHandshakeKick(const CNetHandshake &rHandshake) {
    LeaveGame();
    _wasIKicked = true;
}

bool CNetManager::SendConnected(const CNetPlayer *pPlayerA, const CNetPlayer *pPlayerB) {
    if (!pPlayerA || !pPlayerB)
        return true;
    CNetHandshake handshake(18);
    handshake._connected._UniqueID = pPlayerB->_UserID._UniqueID;
    handshake._connected._RemoteUniqueID = pPlayerA->_UserID._UniqueID;
    return _isHost ? _handshake.SendTo(handshake, *pPlayerA) : _handshake.SendToHost(handshake);
}

void CNetManager::ProcessHandshakeConnected(const CNetHandshake &rHandshake) {
    if (!_isHost && _state == MULTIPLAYER_GAME_STATE_CONNECTING)
        _state = MULTIPLAYER_GAME_STATE_IN_GAME;
}

bool CNetManager::SendFindGame() {
    if (!wire::Open())
        return false;
    CNetHandshake handshake(2);
    handshake._findGame.GenerateNonce(_findGameNonce);
    // Every search has its own number, for the time its answers take.
    if (_asked.size() == 8)
        _asked.erase(_asked.begin());
    _asked.push_back({_findGameNonce, CNetTimer(1000)});
    _searchTimer.Restart();
    return _broadcast.Broadcast(handshake);
}

// Nobody waits for the answer: three times, against a bad line. If all are lost the keep-alive finds out.
bool CNetManager::SendLeftGame() {
    const CNetPlayer *const pLocal = _game.GetLocalPlayer(0);
    if (!pLocal || !CNetState::Get()._bNetworking)
        return true;
    CNetHandshake handshake(9);
    handshake._leftGame._UniqueID = pLocal->_UserID._UniqueID;
    handshake._leftGame._bDiffers = !_synced;
    for (int i = 0; i < 3; i++)
        for (CNetPlayer &player : _game._Player)
            if (!player._bEmpty && !player._bLocal && (_isHost ? wire::FirstAt(player._inAddr.S_un.S_addr) == player._inAddr.S_un.S_addr : player._bHost))
                _handshake.CNetSocket::SendTo(handshake, player);
    return true;
}

void CNetManager::ProcessHandshakeLeftGame(const CNetHandshake &rHandshake) {
    const CNetPlayer *const pPlayer = _game.GetPlayerByUniqueID(rHandshake._leftGame._UniqueID);
    if (!pPlayer || pPlayer->_bLocal)
        return;
    _leftPlayer = pPlayer->_UserID._UniqueID;
    if (rHandshake._leftGame._bDiffers)
        _synced = false;
    else if (_isHost)
        SendDropPlayer(pPlayer->_UserID._UniqueID);
    else if (pPlayer->_bHost && !GoOnWithoutHost())
        RemoveRemotePlayer(pPlayer->_Index);
}

bool CNetManager::TakeLeft(uint32_t uniqueID) {
    return uniqueID && std::exchange(_leftPlayer, 0) == uniqueID;
}

// Not in the original, where a game ended with its host: in a mission of the campaign the only other machine goes on
// and is the host from now on.
bool CNetManager::GoOnWithoutHost() {
    const CNetPlayer *const pHost = _game.GetHostPlayer();
    CNetPlayer *const pLocal = _game.GetLocalPlayer(0);
    if (_isHost || !_epoch || !_synced || !pHost || !pLocal || AsOriginal() || CCampaignManager::Get().IsVSMultiplayer())
        return false;
    for (const CNetPlayer &player : _game._Player)
        if (!player._bEmpty && !player._bLocal
                && wire::MachineOf(player._inAddr.S_un.S_addr) != wire::MachineOf(pHost->_inAddr.S_un.S_addr))
            return false;
    CNetHandshake handshake(30);
    handshake._dropPlayer._UniqueID = pHost->_UserID._UniqueID;
    handshake._dropPlayer._Epoch = _epoch;
    handshake._dropPlayer._LastTurn = _syncHistory._LastTurn;
    wire::Drop(pHost->_inAddr.S_un.S_addr);
    _isHost = true;
    _game._Player[pHost->_Index]._bHost = false;
    pLocal->_bHost = true;
    _game._HostIndex = pLocal->_Index & 0xf;
    wire::SetHosting(true);
    coop_save::TakeOver();
    if (std::exchange(_bWaitForSpeech, false))  // he went before the first turn, and nobody else has his lengths of the spoken lines
        speech_lengths::Use(s_OwnSpeech);
    ProcessHandshakeDropPlayer(handshake);
    return true;
}

void CNetManager::SetVoicePuckIn(bool in) {
    _voice.SetVoicePuckIn(in);
    CLiveManager::Get().SetStateFlag(8, in);
    SendStatus();
}

void CNetManager::CancelRestore() {
    UNPORTED("CNetManager::CancelRestore");  // no caller in the original
}

CNetManager::CNetManager()
    : _bImAClientAndImGonnaRetreat(false), _in(32), _duplicates(64), _resendTimer(120),
      _dropPlayerTimer(2500), _linkTestTimer(4000), _keepAliveResendTimer(2000), _bPriorityChanged(false),
      _NumRemovePlayers(0), _joinAddress(0), _denied(CNetHandshakeDenyJoin::NO_ANSWER) {
    Reset();
}

CNetManager::~CNetManager() {
    Reset();
    CNetSocket::DestroyNetworkStack();
}

void CNetManager::UpdateSinglePlayer() {
    if (!_CommandSet->IsEmpty()) {
        _out->UniqueInsert(*_CommandSet, CNetQueue::POP_NONE);
        _CommandSet->Clear();
    }
    const uint32_t now = ZeroTime::GetSimTime().GetTimeMs();
    ProcessReplayPackets();
    CNetCommandSet *pSet = _out->GetFirst();
    if (pSet && CNetTimeStamp::IsNetworkTurn(now)) {
        pSet->SetCmdTime(CNetTimeStamp(now / 330 + 2));
        _in.UniqueInsert(*pSet, CNetQueue::POP_NONE);
        _out->RemoveFirst();
    }
    pSet = _in.GetFirst();
    if (pSet && pSet->GetCmdTime() == CNetTimeStamp(now / 330)) {
        CReplayManager::Get().StoreCommand(*pSet);
        CNetCommands::Get().ProcessCommands(*pSet);
        _in.RemoveFirst();
    }
}

void CNetManager::UpdateLinkStatus() {
    _linkTestTimer.Restart();
    if (!CNetState::Get()._bNetworking && !CNetService::Get().IsLoggedIn())
        return;
    _bLinkStatus = CNetSocket::IsLinkStatusOK();
    if (_bLinkStatus)
        return;
    CNetError::HandleError(static_cast<HRESULT>(NET_E_CABLE_LOST));
    if (CNetService::Get().IsLoggedIn())
        CNetService::Get().SignOut();
}

void CNetManager::UpdateKeepAlive() {
    if (_state == MULTIPLAYER_GAME_STATE_NONE)
        return;
    if (!_synced) {
        CNetSyncHash::LogParts();
        SendLeftGame();  // one of them sees the difference first; the others are to know why he is gone
        CNetState::Get()._bDiffered = true;
        CNetState::Get().NetworkReset();
        return;
    }
    if (_bSaveUnusable && _epoch) {
        // The host goes on from his save as after any other who leaves
        SendLeftGame();
        _bSaveUnusable = false;
        CNetState::Get()._bSaveUnusable = true;
        CNetState::Get().NetworkReset();
        return;
    }
    const bool bPing = _keepAliveResendTimer.IsFinished();
    if (bPing)
        _keepAliveResendTimer.Restart();
    // Nobody sends a ping to a machine that loads: until it is through it can't say that the others are gone. (The original
    // went on with the pings behind the loading bar; there no step of a load took as long as a slow machine's.)
    const bool bLoadingHere = wire::IsLoading(wire::Self());
    CNetPlayer *const pLocal = _game.GetLocalPlayer(0);
    if (!pLocal)
        return;
    CNetHandshake ping(11);
    ping._ping._UniqueID = pLocal->_UserID._UniqueID;
    if (!_isHost) {
        const CNetPlayer *const pHost = _game.GetHostPlayer();
        if (!pHost)
            return;
        const uint32_t address = pHost->_inAddr.S_un.S_addr;
        CNetTimer &timer = _keepAliveDropTimer[pHost->_Index & 7];
        if (bLoadingHere || wire::IsLoading(address))
            timer.Restart();
        if (timer.IsFinished() || wire::IsLost(address)) {
            CNetSyncHash::LogParts();
            if (!GoOnWithoutHost())
                CNetState::Get().NetworkReset();
            return;
        }
        if (bPing && !wire::IsLoading(address))
            _handshake.SendToHost(ping);
        return;
    }
    for (uint32_t i = 0; i < 8; i++) {
        const CNetPlayer &player = _game._Player[i];
        const uint32_t address = player._inAddr.S_un.S_addr;
        if (player._bEmpty || player._bLocal || _dropped[i].epoch || wire::FirstAt(address) != address)
            continue;
        const bool bLoading = wire::IsLoading(address);
        if (bLoading || bLoadingHere)
            _keepAliveDropTimer[i].Restart();
        if (!bLoading && bPing)
            _handshake.SendTo(ping, player);
        if (_keepAliveDropTimer[i].IsFinished() || wire::IsLost(address) || (!player._bConnected && _ConnectionsTimer[i].IsFinished())) {
            CNetSyncHash::LogParts();
            SendDropPlayer(player._UserID._UniqueID);
        }
    }
}

// The game a player wants to join: the same version of the network, and the mission's content the same as the host's
bool CNetManager::CanPlay(const CNetGame &game) {
    if (game._Version != CNetHandshake::kVersion)
        _denied = CNetHandshakeDenyJoin::OTHER_VERSION;
    else if (game._Content && game._Content != game_content::Of(game._crcLevel))
        _denied = CNetHandshakeDenyJoin::OTHER_CONTENT;
    else
        return true;
    _state = MULTIPLAYER_GAME_STATE_NONE;
    return false;
}

void CNetManager::UpdateLANGameSearch() {
    if (_isHost || !_findGameNonce)
        return;
    // The original asked once.
    if (_searchTimer.IsFinished())
        SendFindGame();
    for (uint32_t i = _GameSearch._Count; i-- > 0;)
        if (_GameSearch._Result[i]._silent.IsFinished())
            _GameSearch.Remove(i);
    CNetHandshake handshake(0);
    sockaddr_in address;
    while (_broadcast.RecvBroadcast(handshake, address)) {
        const CNetHandshakeGameFound &found = handshake._gameFound;
        const auto asked = std::ranges::find(_asked, found._Nonce, &Asked::nonce);
        if (handshake._type != 3 || asked == _asked.end())
            continue;
        CNetGame game = found.GetGame();
        if (game._Version != CNetHandshake::kVersion)
            game._Player[0]._inAddr.S_un.S_addr = address.sin_addr.S_un.S_addr;  // nothing more is known of its players
        if (!_bJoinFirstGame) {
            _GameSearch.AddLAN(game, static_cast<uint32_t>(asked->since.GetElapsed()));
            continue;
        }
        if (_joinAddress ? _joinAddress != address.sin_addr.S_un.S_addr
                         : str::Compare(game._wszGameName, CNetState::Get()._wszGameName) != 0)
            continue;
        if (!CanPlay(game))
            return;
        _game = game;
        for (CNetPlayer &player : _game._Player)
            player._bLocal = false;
        CNetState::Get().SetLevel(_game._crcLevel);
        if (const CNetPlayer *pHost = _game.GetHostPlayer())
            _keepAliveDropTimer[pHost->_Index & 7].Start(s_nPatience);
        _joinAddress = 0;
        if (_game.RegisterClient() && !SendRequestJoin())
            _state = MULTIPLAYER_GAME_STATE_NONE;
        return;
    }
}

void CNetManager::UpdateRequestJoin() {
    if (_isHost)
        return;
    if (_bWaitForWay) {
        const live_service::Result result = live_service::GetJoinResult();
        if (result == live_service::Result::Working)
            return;
        _bWaitForWay = false;
        _state = MULTIPLAYER_GAME_STATE_NONE;
        if (live_service::WasOutdated())
            _denied = CNetHandshakeDenyJoin::OUTDATED;
        if (result != live_service::Result::Done)
            return;
        // The service's list has no players: until the host answers with the game, all that is known is where they are.
        CNetPlayer &host = _game._Player[0];
        host._bEmpty = false;
        host.SetHost(true);
        host._inAddr.S_un.S_addr = live_service::GetJoinedMachine() << 8;
        wire::SetHost(host._inAddr.S_un.S_addr);
        SendRequestJoin();
        return;
    }
    if (_timeout.IsFinished()) {
        _state = MULTIPLAYER_GAME_STATE_NONE;
        _timeout.Clear();
        return;
    }
    CNetHandshake handshake(0);
    sockaddr_in address;
    while (_handshake.RecvFrom(handshake, address)) {
        if (handshake._type == 6) {
            _denied = handshake._denyJoin._reason;
            _state = MULTIPLAYER_GAME_STATE_NONE;
            _timeout.Clear();
            return;
        }
        if (handshake._type != 5) {
            _early.emplace_back(handshake, address);  // overtook the answer
            continue;
        }
        _timeout.Clear();
        _game = handshake._acceptJoin.GetGame();
        for (CNetPlayer &player : _game._Player)
            player._bLocal = !player._bEmpty && wire::MachineOf(player._inAddr.S_un.S_addr) == wire::MachineOf(wire::Self());
        const CNetPlayer *const pHost = _game.GetHostPlayer();
        if (!pHost || !_game.GetLocalPlayer(0)) {
            _state = MULTIPLAYER_GAME_STATE_NONE;
            return;
        }
        if (!CanPlay(_game)) {
            SendLeftGame();
            return;
        }
        CNetState::Get().SetLevel(_game._crcLevel);
        _keepAliveDropTimer[pHost->_Index & 7].Start(s_nPatience);
        wire::SetHost(pHost->_inAddr.S_un.S_addr);
        for (const CNetPlayer &player : _game._Player)
            if (!player._bEmpty && !player._bLocal)
                _voice.AddPlayer(player);
        SendStatus();
        _state = MULTIPLAYER_GAME_STATE_NET_TIME_SYNC;
        auto early = std::move(_early);
        _early.clear();
        for (auto &[message, from] : early)
            ProcessMessages(message, from);
        return;
    }
}

void CNetManager::UpdateInLobby() {
    if (_isHost)
        UpdateStartNewGame();
    if (_isHost || (_game._NumPlayers > 1 && _state != MULTIPLAYER_GAME_STATE_REQUEST_JOIN))
        ProcessAllMessages();
    if (g_pShellHandler._bShellRunning && _state != MULTIPLAYER_GAME_STATE_NONE) {
        // Back in the menus after a mission: ready again, and those are gone who left at its end.
        if (wire::IsLoading(wire::Self())) {
            wire::SetLoading(false);
            for (CNetTimer &timer : _keepAliveDropTimer)
                timer.Restart();
        }
        for (uint32_t i = 0; i < 8 && !IsPending(); i++)
            if (_dropped[i].epoch && _dropped[i].epoch == _lastEpoch)
                RemoveRemotePlayer(i);
    }
    UpdateKeepAlive();
}

// Waits for the answer with everything else going on; nobody needs it, the lobby and the missions wait by their states.
bool CNetManager::WaitForHandshake(CNetTimeout::REASON Reason, unsigned char type) {
    _timeout.Start(Reason);
    while (!_timeout.IsFinished() && !_handshake.IsComplete(type)) {
        ProcessAllMessages();
        CNetService::Get().Update();
        Sleep(1);
    }
    _timeout.Clear();
    return _handshake.IsComplete(type);
}

bool CNetManager::TimeSync_HostWaitClient(sockaddr_in &peerAddr) {
    return true;
}

bool CNetManager::TimeSync_HostStartGame(sockaddr_in &peerAddr) {
    return SendNewClient();
}

bool CNetManager::TimeSync_ClientFinishLoading(sockaddr_in &peerAddr) {
    _timeout.Start(CNetTimeout::CLIENT_SENDING_FINISHED_LOADING);
    const CNetPlayer *const pHost = _game.GetHostPlayer();
    if (!pHost)
        return false;
    peerAddr.sin_addr = pHost->_inAddr;
    _handshake.SendTo(CNetHandshake(10), peerAddr);
    return true;
}

bool CNetManager::TimeSync_ClientWaitStartGame(sockaddr_in &peerAddr) {
    return true;
}

void CNetManager::UpdateTimeSync() {
    sockaddr_in address{};
    if (_isHost) {
        if (TimeSync_HostStartGame(address))
            _state = MULTIPLAYER_GAME_STATE_IN_GAME;
    } else if (TimeSync_ClientFinishLoading(address) && TimeSync_ClientWaitStartGame(address)) {
        _state = _game._NumPlayers == 2 ? MULTIPLAYER_GAME_STATE_IN_GAME : MULTIPLAYER_GAME_STATE_CONNECTING;
    }
}

void CNetManager::UpdateMultiPlayer() {
    const bool bNetworking = CNetState::Get()._bNetworking;
    const bool bTurn = CNetState::Get().IsNetworkTurn();
    if (bTurn)
        local_players::ForEach(player_view::Send);
    for (int i = 0; i < local_players::Count(); i++) {
        if (_CommandSet[i].IsEmpty())
            continue;
        if (!bNetworking || _epoch)
            _out[i].UniqueInsert(_CommandSet[i], CNetQueue::POP_NONE);
        _CommandSet[i].Clear();
    }
    if (bNetworking) {
        ProcessNetworkPackets();
        UpdateKeepAlive();
        ProcessAllMessages();
        // The menus of two machines have no common time, and nothing there needs one.
        if (_state != MULTIPLAYER_GAME_STATE_IN_GAME || !_epoch)
            return;
    }
    if (!bTurn)
        return;
    if (_NumRemovePlayers) {
        CNetCommands::Get().SendPlayerDisconnected(_RemovePlayer, _NumRemovePlayers);
        _NumRemovePlayers = 0;
    }
    SendCommands();
    ExecuteCommands();
    if (bNetworking)
        DoResends();
}

// This turn's commands: player by player in the session's order, the same on every machine
void CNetManager::ExecuteCommands() {
    const CNetTimeStamp now = CNetTimeStamp::GetTickCount();
    while (const CNetCommandSet *pSet = _in.GetFirst()) {
        if (pSet->GetCmdTime() >= now)
            break;
        if (_epoch)
            std::fprintf(stderr, "network: commands of player %u for turn %u are too late in turn %u\n", pSet->_UniqueID,
                    pSet->GetCmdTime()._netTime, now._netTime);
        _in.RemoveFirst();
    }
    for (uint32_t i = 0; i < _game._NumPlayers; i++) {
        const CNetPlayer *pPlayer = _game.GetPlayerByIndex(i);
        CNetCommandSet *pSet = pPlayer ? _in.GetFirst() : nullptr;
        while (pSet) {
            if (pSet->GetFrom() != pPlayer->_UserID._UniqueID || !(pSet->GetCmdTime() == now)) {
                pSet = _in.GetNext();
                continue;
            }
            CReplayManager::Get().StoreCommand(*pSet);
            CNetCommands::Get().ProcessCommands(*pSet);
            _in.RemoveCurrent();
            pSet = _in.GetCurrent();
        }
    }
    for (const uint32_t uniqueID : _outOfGame)
        if (const CNetPlayer *pPlayer = _game.GetPlayerByUniqueID(uniqueID))
            RemoveRemotePlayer(pPlayer->_Index);
    _outOfGame.clear();
}

void CNetManager::ProcessReplayPackets() {
    CBitStream *pStream = CReplayManager::Get().GetPlaybackStream();
    player_view::Skip(false);
    while (pStream && pStream->PeekCommand() == SC_COMMAND) {
        CNetCommandSet set;
        set.Read(pStream);
        _in.MergeInsert(set);
    }
}

void CNetManager::ProcessNetworkPackets() {
    CNetCommandSet current, previous;
    while (_socket.RecvFromPeers(current, previous)) {
        AddSet(current);
        AddSet(previous);
    }
}

bool CNetManager::ProcessMessages(const CNetHandshake &handshake, sockaddr_in &clientAddr) {
    CNetPlayer *const pSender = _game.GetPlayerByInAddr(clientAddr.sin_addr);
    if (pSender)
        _keepAliveDropTimer[pSender->_Index & 7].Restart();
    if (_isHost && handshake._type == 4) {
        ProcessHandshakeRequestJoin(handshake, clientAddr);
        return true;
    }
    if (!pSender)
        return false;
    const bool bFromHost = pSender->_bHost;
    // Everybody speaks for the players at their own machine only.
    const auto isTheirs = [&](uint32_t uniqueID) {
        const CNetPlayer *const pPlayer = _game.GetPlayerByUniqueID(uniqueID);
        return pPlayer && wire::MachineOf(pPlayer->_inAddr.S_un.S_addr) == wire::MachineOf(pSender->_inAddr.S_un.S_addr);
    };
    switch (handshake._type) {
    case 7:
        return true;  // CNetManager::ProcessInGameMessages
    case 8:
        if (bFromHost)
            ProcessHandshakeKick(handshake);
        return true;
    case 9:
        if (isTheirs(handshake._leftGame._UniqueID))
            ProcessHandshakeLeftGame(handshake);
        return true;
    case 10:
        if (_isHost) {
            for (CNetPlayer &player : _game._Player)
                if (!player._bEmpty && wire::MachineOf(player._inAddr.S_un.S_addr) == wire::MachineOf(pSender->_inAddr.S_un.S_addr))
                    player._bConnected = true;
            SendConnected(pSender, _game.GetHostPlayer());
            _bLobbyChanged = true;
        }
        return true;
    case 11:
        ProcessHandshakePing(handshake);
        return true;
    case 13:
        _skipCinematic = true;
        return true;
    case 15:
        if (isTheirs(handshake._status._UniqueID))
            ProcessHandshakeStatus(handshake);
        return true;
    case 16:
        if (bFromHost)
            ProcessHandshakeNewClient(handshake);
        return true;
    case 18:
        if (bFromHost)
            ProcessHandshakeConnected(handshake);
        return true;
    case 19:
        if (isTheirs(handshake._lobby._UniqueID))
            ProcessHandshakeLobby(handshake);
        return true;
    case 29:
        if (isTheirs(handshake._chatMessage._UniqueID))
            ProcessHandshakeChatMessage(handshake);
        return true;
    case 30:
        if (bFromHost)
            ProcessHandshakeDropPlayer(handshake);
        return true;
    default:
        return false;
    }
}

bool CNetManager::ProcessInGameMessages(const CNetHandshake &handshake) {
    if (handshake._type != 7)
        return false;
    return true;  // nobody sends it: Redeploy
}

// One per call in the original
void CNetManager::ProcessAllMessages() {
    CNetHandshake handshake(0);
    sockaddr_in address;
    while (_state != MULTIPLAYER_GAME_STATE_NONE && _handshake.RecvFrom(handshake, address)) {
        ProcessMessages(handshake, address);
        ProcessInGameMessages(handshake);
    }
    if (!_begin.empty()) {
        const CNetHandshake begin = _begin.front();
        _begin.clear();
        ProcessHandshakeLobby(begin);
    }
    _handshake.Update();
}

// Once a turn, for every player at this machine: the first set waiting, or a heartbeat that says there is none
void CNetManager::SendCommands() {
    const uint32_t turn = CNetTimeStamp::GetTickCount()._netTime;
    // The others wait for this machine's first turn, and that waits for what it needs of the host's.
    if (std::string speech; _bWaitForSpeech && wire::Fetched(wire::Block::Speech, _epoch, speech)) {
        _bWaitForSpeech = false;
        std::printf("network: the lengths of %u spoken lines are %s\n", static_cast<unsigned>(speech.size() / 8),
                speech == s_OwnSpeech ? "the same as the host's" : "the host's");
        if (!speech_lengths::Use(speech))
            std::fprintf(stderr, "network: the host's lengths of the spoken lines can't be read\n");
    }
    if (_bWaitForSpeech || _bSaveUnusable)
        return;
    _lastNetTurn = turn;
    if (static_cast<int32_t>(turn - _lastTurnSent) <= 0)
        return;
    if (CNetState::Get()._bNetworking)
        CNetSyncHash::UpdateAll(turn);
    int index = 0;
    for (CNetPlayer &player : _game._Player) {
        if (player._bEmpty || !player._bLocal)
            continue;
        const int local = index++;
        if (!player._bSynced)
            continue;
        _lastTurnSent = turn;
        CNetCommandSet *pSet = _out[local].GetFirst();
        const CNetCommandSet heartbeat = CNetCommandSet::GetHeartbeat(_lag);
        CNetCommandSet set = pSet ? *pSet : heartbeat;
        set.SetOnTime(CNetTimeStamp::GetTickCount());
        if (pSet) {
            set.SetCmdTime(_lag.GetCmdTime());
            set.SetSyncHash(CNetSyncHash::GetGameHash());
        }
        set.SetFrom(player._UserID._UniqueID);
        if (GetNumRemotePlayers())
            _socket.SendToPeers(&set, _history[local].GetLast());
        if (pSet) {
            _in.MergeInsert(set);
            _out[local].RemoveFirst();
        }
        _history[local].UniqueInsert(set, CNetQueue::POP_FIRST);
        if (local == 0)
            _syncHistory.AddLocal(set.GetSyncHash(), set.GetOnTime());
    }
}

void CNetManager::SendHeartbeat() {
    SendCommands();  // which sends one when there is nothing else
}

void CNetManager::SendKeepAlive() {
    UpdateKeepAlive();  // nobody called it
}

void CNetManager::ProcessHandshakePing(const CNetHandshake &rHandshake) {
    if (const CNetPlayer *pPlayer = _game.GetPlayerByUniqueID(rHandshake._ping._UniqueID))
        _keepAliveDropTimer[pPlayer->_Index & 7].Restart();
}

// Every 120 ms the turns that somebody may not have. One whose set of turn n has arrived had all sets up to n - 2, or he
// would have waited; the original gave up one turn too early and could wait for ever on a bad line.
void CNetManager::DoResends() {
    if (!_resendTimer.IsFinished())
        return;
    _resendTimer.Restart();
    const auto resend = [&](SentQueue &queue) {
        const CNetCommandSet *pFirst = nullptr;
        for (CNetCommandSet *pSet = queue.GetFirst(); pSet; pSet = queue.GetNext()) {
            if (static_cast<int32_t>(pSet->_Header.onTimeStamp._netTime + kTurnsAhead - _syncHistory._LastTurn) <= 0)
                continue;
            if (!pFirst) {
                pFirst = pSet;
                continue;
            }
            _socket.SendToPeers(pSet, pFirst);
            pFirst = nullptr;
        }
        if (pFirst)
            _socket.SendToPeers(pFirst, nullptr);
    };
    for (int i = 0; i < local_players::kMax; i++)
        resend(_history[i]);
    for (uint32_t i = 0; _isHost && i < 8; i++)
        if (_dropped[i].epoch == _epoch && !_dropped[i].repeat.IsFinished() && !_game._Player[i]._bEmpty)
            resend(_received[i]);
}

void CNetManager::UpdateDropPlayer() {
    if (_isConfirmingDropPlayer || !_dropPlayerTimer.IsFinished())
        return;
    _bLinkStatus = CNetSocket::IsLinkStatusOK();
    if (!_bLinkStatus)
        CNetError::HandleError(static_cast<HRESULT>(XONLINE_E_LOGON_NO_NETWORK_CONNECTION));
    _isConfirmingDropPlayer = true;
}

// He and the others at his machine, at once. The index is the place in the game (the original meant the nth player there
// is, which was somebody else once a place before him was empty).
void CNetManager::RemoveRemotePlayer(const uint32_t index) {
    if (index >= 8 || _game._Player[index]._bEmpty || _game._Player[index]._bLocal)
        return;
    const uint32_t machine = wire::MachineOf(_game._Player[index]._inAddr.S_un.S_addr);
    const bool bHost = _game._Player[index]._bHost;
    for (uint32_t i = 0; i < 8; i++) {
        CNetPlayer &player = _game._Player[i];
        if (player._bEmpty || player._bLocal || wire::MachineOf(player._inAddr.S_un.S_addr) != machine)
            continue;
        _voice.RemovePlayer(player);
        _handshake.Expire(player._inAddr);
        _dropped[i] = {};
        if (_isHost)
            wire::Drop(player._inAddr.S_un.S_addr);
        _game.RemovePlayer(i, false);
    }
    _bLobbyChanged = _bPriorityChanged = _isHost;
    if (_bLAN)
        return;
    if (bHost)
        CNetService::Get().EndMatch(_isHost);
    else if (_isHost)
        CLiveManager::Get().RemovePlayer();
}

void CNetManager::HandleRestoreFailure(bool bRestoreRequiredLogon) {
    UNPORTED("CNetManager::HandleRestoreFailure");  // no caller in the original
}

void CNetManager::SetRestoreCancelledEnabled(bool enable) {
    UNPORTED("CNetManager::SetRestoreCancelledEnabled");  // no caller in the original
}

bool CNetManager::TransferSavepointData(const uint32_t index) {
    UNPORTED_RETURN("CNetManager::TransferSavepointData", bool);  // no caller in the original
}

void CNetManager::ContinueFromSavepointHandling(bool saved) {
    UNPORTED("CNetManager::ContinueFromSavepointHandling");  // no caller in the original
}

CNetGame &CNetManager::GetGame() {
    return _game;  // inlined
}

bool CNetManager::IsGamePaused() const {
    return _isPaused;  // inlined
}

bool CNetManager::IsInLobby() const {
    return _state == MULTIPLAYER_GAME_STATE_IN_LOBBY;  // inlined
}

bool CNetManager::IsRequestJoin() const {
    return _state == MULTIPLAYER_GAME_STATE_REQUEST_JOIN;  // inlined
}

bool CNetManager::IsInGame() const {
    return _state == MULTIPLAYER_GAME_STATE_IN_GAME;  // inlined
}

const CNetGameSearch &CNetManager::GetGameSearch() const {
    return _GameSearch;  // inlined
}

void CNetManager::CancelDropPlayer() {
    _isConfirmingDropPlayer = false;  // inlined
}

void CNetManager::ClearTimeout() {
    _timeout.Clear();  // inlined
}

bool CNetManager::IsGameSynced() const {
    return _synced;  // inlined
}

void CNetManager::SetSynced(bool value) {
    _synced = value;  // inlined
}

bool CNetManager::IsHost() const {
    return _isHost;  // inlined
}

bool CNetManager::IsLANGame() const {
    return _bLAN;  // inlined
}

uint32_t CNetManager::GetHostTime() const {
    return _hostTime;  // inlined
}

void CNetManager::SetHostTime(uint32_t value) {
    _hostTime = value;  // inlined
}

const CNetLag &CNetManager::GetLag() const {
    return _lag;  // inlined
}

CNetVoiceManager &CNetManager::GetVoiceManager() {
    return _voice;  // inlined
}

bool CNetManager::IsAllowCancelReady() const {
    return _bAllowCancelReady;  // inlined
}

bool CNetManager::IsBeginGame() const {
    return _bBeginGame;  // inlined
}

bool CNetManager::IsLobbyChanged() const {
    return _bLobbyChanged;  // inlined
}

void CNetManager::SetLobbyChanged(const bool value) {
    _bLobbyChanged = value;  // inlined
}

bool CNetManager::IsProcessLobby() const {
    return _bProcessLobby;  // inlined
}

void CNetManager::SetProcessLobby(const bool value) {
    _bProcessLobby = value;  // inlined
}

void CNetManager::ClearLobbyFlags() {
    _bBeginGame = _bAllowCancelReady = false;  // inlined
}

void CNetManager::SetPriorityChanged(const bool value) {
    _bPriorityChanged = value;  // inlined
}

bool CNetManager::GetPriorityChanged() const {
    return _bPriorityChanged;  // inlined
}

bool CNetManager::WasIKicked() {
    return _wasIKicked;  // inlined
}

void CNetManager::ClearKickedStatus() {
    _wasIKicked = false;  // inlined
}

void CNetManager::RebootForSaves() {
    UNPORTED("CNetManager::RebootForSaves");  // inlined
}

CNetGameSearchResult::~CNetGameSearchResult() {
}

const wchar *CNetGameSearchResult::GetGameName() const {
    return _wszGameName;  // inlined
}

bool CNetGameSearchResult::IsLocked() const {
    return _bLocked;  // inlined
}

uint32_t CNetGameSearchResult::GetNumPlayers() const {
    return _NumPlayers;  // inlined
}

uint32_t CNetGameSearchResult::GetMaxPlayers() const {
    return _MaxPlayers;  // inlined
}

CRC CNetGameSearchResult::GetLevel() const {
    return _crcLevel;  // inlined
}

TConnectionQualityType CNetGameSearchResult::GetQuality() const {
    return _Quality;  // inlined
}

CQuickMatchResult *CNetGameSearchResult::GetQuickMatchResult() const {
    return _pQuickMatchResult;  // inlined
}

COptiMatchResult *CNetGameSearchResult::GetOptiMatchResult() const {
    return _pOptiMatchResult;  // inlined
}

void CNetGameSearchResult::SetGameName(const wchar *value) {
    str::Copy(_wszGameName, value, 32);  // inlined
}

void CNetGameSearchResult::SetLocked(const bool value) {
    _bLocked = value;  // inlined
}

void CNetGameSearchResult::SetNumPlayers(const uint32_t value) {
    _NumPlayers = value;  // inlined
}

void CNetGameSearchResult::SetMaxPlayers(const uint32_t value) {
    _MaxPlayers = value;  // inlined
}

void CNetGameSearchResult::SetLevel(const CRC value) {
    _crcLevel = value;  // inlined
}

void CNetGameSearchResult::SetQuality(const TConnectionQualityType value) {
    _Quality = value;  // inlined
}

void CNetGameSearchResult::SetQuickMatchResult(CQuickMatchResult *value) {
    _pQuickMatchResult = value;  // inlined
}

void CNetGameSearchResult::SetOptiMatchResult(COptiMatchResult *value) {
    _pOptiMatchResult = value;  // inlined
}

CNetGameSearchResult::CNetGameSearchResult()
    : _wszGameName{}, _bLocked(false), _bAllowSpectators(false), _NumPlayers(0), _MaxPlayers(0), _inAddr{},
      _Quality(eConnectionQuality_Any), _pQuickMatchResult(nullptr), _pOptiMatchResult(nullptr) {
}

void CNetManager::ClearTurns() {
    for (int i = 0; i < local_players::kMax; i++) {
        _CommandSet[i].Clear();
        _out[i].Clear();
        _history[i].Clear();
    }
    _in.Clear();
    _duplicates.Clear();
    _syncHistory.Clear();
    for (SentQueue &received : _received)
        received.Clear();
    std::fill(std::begin(_lastReceived), std::end(_lastReceived), 0xffffffff);
    _lag.Reset();
    _dropPlayerTimer.Restart();
    _resendTimer.Restart();
    for (CNetTimer &timer : _keepAliveDropTimer)
        timer.Start(s_nPatience);
    _keepAliveResendTimer.Restart();
    _linkTestTimer.Restart();
    _timeout.Clear();
    _leftPlayer = 0;
    _lastNetTurn = 0;
    _lastTurnSent = 0;
    _turnBefore = 0xffffffff;
    _skipCinematic = false;
    _frameStats = {};
}

// The join request with everybody at this machine; the way to the host is known (CNetGame::RegisterClient).
bool CNetManager::SendRequestJoin() {
    CNetHandshake handshake(4);
    const std::vector<CNetPlayer> party = local_session::PartyPlayers();
    handshake._requestJoin._NumPlayers = static_cast<uint8_t>(party.size());
    for (size_t i = 0; i < party.size(); i++)
        *reinterpret_cast<CNetPlayer *>(handshake._requestJoin._peerPlayer[i]._bytes) = party[i];
    handshake._requestJoin._bVoicePuckIn = _voice.IsVoicePuckIn();
    if (!_handshake.SendToHost(handshake))
        return false;
    coop_save::Enter(true);
    _timeout.Start(CNetTimeout::CLIENT_WAITING_TO_BE_ACCEPTED_INTO_GAME);
    _state = MULTIPLAYER_GAME_STATE_REQUEST_JOIN;
    return true;
}

bool CNetManager::IsExpected(const CNetPlayer &player, uint32_t turn) const {
    const DroppedPlayer &dropped = _dropped[player._Index & 7];
    return !dropped.epoch || dropped.epoch != _epoch || static_cast<int32_t>(turn - dropped.lastTurn) <= 0;
}

// Once to every other machine; the original sent once to every player.
void CNetManager::SendToMachines(const CNetHandshake &rHandshake, const CNetPlayer *pExcept) {
    for (const CNetPlayer &player : _game._Player) {
        const uint32_t address = player._inAddr.S_un.S_addr;
        if (player._bEmpty || player._bLocal || wire::FirstAt(address) != address)
            continue;
        if (_dropped[player._Index & 7].epoch || (pExcept && wire::MachineOf(pExcept->_inAddr.S_un.S_addr) == wire::MachineOf(address)))
            continue;
        _handshake.SendTo(rHandshake, player);
    }
}

// The command with it was executed: this turn is the same on every machine.
void CNetManager::PlayerIsOut(uint32_t UniqueID) {
    _outOfGame.push_back(UniqueID);
}

// Joined: a place for every player at that machine, then the whole game for them and the news for the others. The
// original let one console after the other in and turned a second one away in between.
void CNetManager::AcceptClient(const CNetHandshake &handshake, sockaddr_in &clientAddr) {
    const CNetHandshakeRequestJoin &request = handshake._requestJoin;
    const uint32_t address = wire::FirstAt(clientAddr.sin_addr.S_un.S_addr);
    in_addr first{};
    first.S_un.S_addr = address;
    if (!_game.GetPlayerByInAddr(first)) {
        for (int i = 0; i < request._NumPlayers; i++) {
            CNetPlayer player = *reinterpret_cast<const CNetPlayer *>(request._peerPlayer[i]._bytes);
            player._inAddr.S_un.S_addr = address | static_cast<uint32_t>(i);
            player._UserID._UniqueID = 0xffffffff;
            player._bHost = player._bReady = player._bConnected = player._bSpectator = false;
            player._bEmpty = false;
            player._bSynced = true;
            player._Rank = 0xffffffff;
            CNetPlayer *const pAdded = _game.SetPlayer(&player, false);
            if (!pAdded)
                break;
            if (i == 0)
                _pJoiningPlayer = pAdded;
            _dropped[pAdded->_Index] = {};
            _lobbySeqNum[pAdded->_Index] = 0;
            _ConnectionsTimer[pAdded->_Index].Restart();
            _keepAliveDropTimer[pAdded->_Index].Start(s_nPatience);
            _voice.AddPlayer(*pAdded);
        }
        wire::Admit(address);
        if (_state == MULTIPLAYER_GAME_STATE_IN_LOBBY)
            _state = MULTIPLAYER_GAME_STATE_NET_TIME_SYNC;
        if (_pJoiningPlayer)
            _SyncDataIndex = static_cast<int32_t>(_pJoiningPlayer->_Index);
    }
    CNetHandshake accept(5);
    accept._acceptJoin.SetGame(_game);
    _handshake.SendTo(accept, clientAddr);
    if (_state == MULTIPLAYER_GAME_STATE_NET_TIME_SYNC)
        UpdateTimeSync();
    else
        SendNewClient();
    _bLobbyChanged = true;
}

void CNetManager::ProcessHandshakeRequestJoin(const CNetHandshake &rHandshake, sockaddr_in &clientAddr) {
    const CNetHandshakeRequestJoin &request = rHandshake._requestJoin;
    CNetHandshake deny(6);
    CNetHandshakeDenyJoin::REASON &reason = deny._denyJoin._reason;
    if (request._Version != CNetHandshake::kVersion)
        reason = CNetHandshakeDenyJoin::OTHER_VERSION;
    else if (IsBanned(reinterpret_cast<const CNetPlayer *>(request._peerPlayer[0]._bytes)->_UserID))
        reason = CNetHandshakeDenyJoin::BANNED;
    else if (_epoch && coop_save::IsActive() && !AsOriginal() && _game._NumPlayers < _game._MaxPlayers) {
        reason = CNetHandshakeDenyJoin::RUNNING;
        wchar name[kNameSize];
        str::Copy(name, reinterpret_cast<const CNetPlayer *>(request._peerPlayer[0]._bytes)->_szPlayerName, kNameSize);
        const wchar *pName = name;
        wchar text[260];
        LocationFormatStringArray(text, 260, LocationGetString("ui.port.net.wants"), &pName, 1);
        g_HUDMessageTicker->AddString(text);
    } else if (IsPending() && !coop_save::IsActive() && !AsOriginal())
        reason = _game._NumPlayers < _game._MaxPlayers ? CNetHandshakeDenyJoin::RUNNING : CNetHandshakeDenyJoin::FULL;
    else if (_game._bLocked || IsPending())
        reason = CNetHandshakeDenyJoin::LOCKED;
    else if (_game._NumPlayers + request._NumPlayers > _game._MaxPlayers)
        reason = CNetHandshakeDenyJoin::FULL;
    else {
        AcceptClient(rHandshake, clientAddr);
        return;
    }
    _handshake.SendTo(deny, clientAddr);
    _handshake.Expire(clientAddr.sin_addr);
}

// Answers the searches on the local network.
void CNetManager::UpdateStartNewGame() {
    CNetHandshake handshake(0);
    sockaddr_in address;
    while (_isHost && _bLAN && _broadcast.RecvBroadcast(handshake, address)) {
        if (handshake._type != 2)
            continue;
        CNetHandshake found(3);
        found._gameFound._Nonce = handshake._findGame._Nonce;
        found._gameFound.SetGame(_game);
        wire::Answer(address.sin_addr.S_un.S_addr, net_encoding::Encode(found));
    }
}

// Received: once into the turn it is for, and its hash for the comparison
void CNetManager::AddSet(const CNetCommandSet &set) {
    const uint32_t turn = set._Header.onTimeStamp._netTime;
    const int32_t ahead = static_cast<int32_t>(turn - _syncHistory._LastTurn);
    if (set.IsEmpty() || _bSaveUnusable)
        return;
    // Everybody has the same first turn. With another one each would wait for the other's for ever.
    if (_syncHistory._LastTurn == _turnBefore && (ahead <= 0 || ahead > 12))
        _synced = false;
    if (ahead <= 0 || ahead > 12)
        return;
    const CNetPlayer *const pPlayer = _game.GetPlayerByUniqueID(set._UniqueID);
    if (!pPlayer || !IsExpected(*pPlayer, turn))
        return;
    for (const CNetCommandSet *pSet = _duplicates.GetFirst(); pSet; pSet = _duplicates.GetNext())
        if (*pSet == set)
            return;
    _duplicates.UniqueInsert(set, CNetQueue::POP_FIRST);
    if (!set.IsHeartbeat())
        _in.MergeInsert(set);
    _syncHistory.AddPeer(set._UniqueID, set.GetSyncHash(), set.GetOnTime());
    if (!_isHost)
        return;
    SentQueue &received = _received[pPlayer->_Index & 7];
    received.UniqueInsert(set, CNetQueue::POP_FIRST);
    uint32_t &last = _lastReceived[pPlayer->_Index & 7];
    while (received.GetAtOnTime(CNetTimeStamp(last + 1)))
        last++;
}

}  // namespace fswth
