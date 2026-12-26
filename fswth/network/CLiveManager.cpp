#include "fswth/network/CLiveManager.h"

#include <algorithm>
#include <cstring>

#include "engine/once.h"
#include "fswth/input/InputSysPort.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/main/Settings.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/network/CNetError.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetPlayer.h"
#include "fswth/network/CNetState.h"
#include "fswth/network/leaderboards.h"
#include "fswth/network/live_service.h"
#include "fswth/network/wire.h"
#include "fswth/runtime/strings.h"
#include "fswth/ui/manager/CUILeaderBoardManager.h"
#include "fswth/ui/menusystem/CShellHandler.h"
#include "fswth/ui/menusystem/UIGlobals.h"

// The console's online service for the game: Xbox Live there, WarriorSpy here (live_service.h).

namespace fswth {

[[maybe_unused]] static const unsigned short s_StatID[18] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14,
        65533, 65534, 65535};
unsigned char ExtraBuffer[10696];

CLiveAccounts::CLiveAccounts() : _usersCount(0), _Users() {
}

uint32_t CLiveAccounts::GetCount() const {
    return _usersCount;
}

const _XONLINE_USER &CLiveAccounts::GetUser(uint32_t index) const {
    return _Users[index];
}

const _XONLINE_USER *CLiveAccounts::GetUserByXUID(const _XUID &xuid) const {
    for (uint32_t i = 0; i < _usersCount; i++)
        if (_Users[i].xuid.qwUserID == xuid.qwUserID && !((_Users[i].xuid.dwUserFlags ^ xuid.dwUserFlags) & 3))
            return &_Users[i];
    return nullptr;
}

const _XONLINE_USER &CLiveAccounts::operator[](uint32_t index) const {
    return _Users[index];
}

CLiveManager &CLiveManager::Get() {
    return fsw::Once([]() -> auto & {
        static CLiveManager Singleton;
        return Singleton;
    });
}

bool CLiveManager::Login() {
    return true;
}

bool CLiveManager::Login(const _XONLINE_USER &user) {
    if (!_isInit)
        return false;
    _XONLINE_USER users[4] = {};
    const uint32_t port = static_cast<uint32_t>(g_InputSysPort->_PrimaryPort) & 3;
    users[port] = user;
    return Login(users, port);
}

bool CLiveManager::Login(_XONLINE_USER *users, uint32_t primaryGamepadIndex) {
    if (!_logon.Login(users))
        return false;
    _primaryGamepadIndex = primaryGamepadIndex;
    g_InputSysPort->SetPrimaryPort(primaryGamepadIndex);
    return true;
}

bool CLiveManager::SilentLogin() {
    if (!_isInit)
        return false;
    _primaryGamepadIndex = g_InputSysPort->_PrimaryPort;
    return _logon.SilentLogon(_primaryGamepadIndex);
}

// The console started the program anew for that after its download program; nothing does here.
bool CLiveManager::RestoreLogin() {
    return false;
}

// The way out after an error and at the end of a session. The account stays signed in at WarriorSpy, and the login comes
// back with the next Update that finds it so; CNetState::SignOutInit is the player's own wish to sign out.
bool CLiveManager::SignOut() {
    if (!_isInit)
        return false;
    _Messages.Cancel();
    _mutelist.CloseList();
    _friends.Kill();
    _session.Reset();
    OptiMatchCancel();
    QuickMatchCancel();
    return _logon.SignOff();
}

bool CLiveManager::IsGuest(uint32_t AccountIndex) const {
    return _isInit && _accounts._Users[AccountIndex].xuid.dwUserFlags & 3;
}

const CLiveAccounts &CLiveManager::GetAccounts(const bool bForceRefresh) {
    if (!bForceRefresh && !_accountsRefresh.IsFinished())
        return _accounts;
    _accountsRefresh.Start(1000);
    _accounts._usersCount = 0;
    for (const live_service::Account &account : live_service::GetAccounts()) {
        if (_accounts._usersCount == 16)
            break;
        _XONLINE_USER &user = _accounts._Users[_accounts._usersCount++];
        user = {};
        user.xuid.qwUserID = static_cast<uint64_t>(account.id);
        str::Copy(user.szGamertag, account.name.c_str(), kNameSize);
        user.hr = account.bNeedsPassword ? static_cast<HRESULT>(XONLINE_E_LOGON_INVALID_USER) : 0;
    }
    return _accounts;
}

bool CLiveManager::HostGame() {
    if (!CNetManager::Get()._game.InitSession(_logon._loggedInUser.szGamertag, _logon._loggedInUser.xuid, _session.SessionID,
                _session.KeyExchangeKey))
        return false;
    SetJoinableStateFlag(true);
    SetPlayingStateFlag(true);
    return true;
}

bool CLiveManager::IsMatchCreated() {
    return _session.Exists();
}

bool CLiveManager::IsMatchCreateFailed() {
    return !_session.IsCreating() && !_session.Exists();
}

bool CLiveManager::CreateMatch(CRC missionCRC, uint32_t, uint32_t, uint32_t, bool) {
    if (!_isInit || !IsLoggedIn())
        return false;
    _quickmatchQuery.Cancel();
    _optimatchQuery.Cancel();
    _session.Reset();
    const CNetGame &game = CNetManager::Get()._game;
    const CNetState &state = CNetState::Get();
    // The host sits on a private place himself.
    _bPrivate = !state._bLAN && CUIGameSettings::Get()._gameSettings._bOnlyPrivate;
    _session.PrivateFilled = 1;
    if (_bPrivate)
        _session.PrivateOpen = game._MaxPlayers - _session.PrivateFilled;
    else
        _session.PublicOpen = game._MaxPlayers - _session.PrivateFilled;
    _session.SetGameVersion(CNetManager::Get().GetVersion());
    _session.SetLevelCRC(missionCRC.crc);
    _session.SetGameType(CCampaignManager::Get().IsVSMultiplayer());
    _session.SetStatus(0);
    _session.SetSettings(0);
    _session.SetGameName(reinterpret_cast<const unsigned short *>(state._wszGameName));
    _session.SetSpectatorSlots(game._bAllowSpectators);
    _session.SetManualSlotSelection(game._bManualSlotSelection);
    _session.SetAutoRecycleGames(game._bAutoRecycleGames);
    if (_session.Create() != 0)
        return false;
    _bCreateMatch = true;
    return true;
}

bool CLiveManager::AddPlayer(const _XUID &) {
    if (!_isInit)
        return false;
    (_bPrivate ? _session.PrivateFilled : _session.PublicFilled)++;
    (_bPrivate ? _session.PrivateOpen : _session.PublicOpen)--;
    return _session.Update() >= 0;
}

bool CLiveManager::RemovePlayer() {
    if (!_isInit || !IsLoggedIn())
        return false;
    (_bPrivate ? _session.PrivateFilled : _session.PublicFilled)--;
    (_bPrivate ? _session.PrivateOpen : _session.PublicOpen)++;
    return _session.Update() >= 0;
}

bool CLiveManager::CloseMatch() {
    const HRESULT hr = _session.Delete();
    _session.Reset();
    SetJoinableStateFlag(false);
    SetPlayingStateFlag(false);
    _bCreateMatch = false;
    return hr >= 0;
}

bool CLiveManager::BeginMatch() {
    return CNetManager::Get().BeginInternetGame();
}

bool CLiveManager::EndMatch(const bool bDestroySession) {
    if (bDestroySession)
        CloseMatch();
    live_service::CloseGame();
    _session.SessionID = {};
    SetJoinableStateFlag(false);
    SetPlayingStateFlag(false);
    return true;
}

const CNetGame &CLiveManager::GetGame() {
    return CNetManager::Get()._game;
}

bool CLiveManager::QuickMatch(CRC, uint32_t, uint32_t, uint32_t) {
    if (!_isInit || !IsLoggedIn())
        return false;
    _quickmatchQuery.Cancel();
    _bCancelQuickMatch = false;
    const HRESULT hr = _quickmatchQuery.Query(0x7fffffffffffffff, 1, CNetManager::Get().GetVersion(),
            CNetState::Get()._bVersusQuickMatch);
    if (hr >= 0)
        return true;
    CNetError::HandleError(hr);
    _quickmatchQuery.Cancel();
    return false;
}

bool CLiveManager::QuickMatchUpdate() {
    if (_quickmatchQuery.IsRunning() || _quickmatchQuery.IsProbing()) {
        if (!_logon.Update() || _bCancelQuickMatch) {
            _bCancelQuickMatch = false;
            _quickmatchQuery.Cancel();
            return false;
        }
        _quickmatchQuery.Process();
    }
    if (_quickmatchQuery.IsRunning() || _quickmatchQuery.IsProbing() || !_quickmatchQuery.Succeeded())
        return true;
    if (_quickmatchQuery.Results.Size())
        _quickmatchQuery.Probe();
    return false;
}

void CLiveManager::QuickMatchCancel() {
    CNetManager::Get()._timeout.Clear();
    _quickmatchQuery.Cancel();
    _bCancelQuickMatch = true;
}

CQuickMatchQueryResults &CLiveManager::GetQuickMatchResult() {
    return _quickmatchQuery.Results;
}

bool CLiveManager::OptiMatch(CRC missionCRC, uint32_t, uint32_t, uint32_t) {
    _bCancelOptiMatch = false;
    _optimatchQuery.Cancel();
    if (!_isInit || !IsLoggedIn())
        return false;
    // Any, the first answer, the second
    const auto wanted = [](TOptionType type) -> uint64_t {
        const TOptionSetting option = CUIGameSettings::Get()._gameSettings._optiMatchOptions[type];
        return option == eOption1 ? 1 : option == eOption2 ? 0 : 0x7fffffffffffffff;
    };
    const HRESULT hr = _optimatchQuery.Query(missionCRC.crc ? static_cast<uint32_t>(missionCRC.crc) : 0x7fffffffffffffff,
            wanted(eRecycle), wanted(eManualSlotSelection), wanted(eSpectators), wanted(eGameType),
            0x7fffffffffffffff, 0x7fffffffffffffff, 1);
    if (hr >= 0) {
        _optimatchQueryTimer.Start(6000);
        return true;
    }
    CNetError::HandleError(hr);
    _optimatchQuery.Cancel();
    return false;
}

// The original searched once and then only measured the ways to what it had found; the list is looked up again here.
bool CLiveManager::OptiMatchUpdate() {
    if (!_logon.Update() || _bCancelOptiMatch) {
        _bCancelOptiMatch = false;
        _optimatchQuery.Cancel();
        return false;
    }
    if (_optimatchQuery.Done() && _optimatchQueryTimer.IsFinished()) {
        _optimatchQueryTimer.Restart();
        _optimatchQuery.Refresh();
    }
    _optimatchQuery.Process();
    return _optimatchQuery.IsRunning();
}

void CLiveManager::OptiMatchCancel() {
    CNetManager::Get()._timeout.Clear();
    _optimatchQuery.Cancel();
    _bCancelOptiMatch = true;
}

COptiMatchQueryResults &CLiveManager::GetOptiMatchResult() {
    return _optimatchQuery.Results;
}

// The statistics of Xbox Live are WarriorSpy's leaderboards (leaderboards.h): the server adds up, so there is nothing to
// read before a result is handed in, and it sorts the friends as well.
bool CLiveManager::LeaderboardResetStats() {
    return false;  // no caller in the original either
}

bool CLiveManager::LeaderboardResetStatsUpdate() {
    return false;
}

// Asked for beside the game and not waited for, unlike the original: it is there a moment later.
uint32_t CLiveManager::GetPlayerRank(const CNetUserID &UserID, const bool bOverride) {
    CCampaignManager &campaigns = CCampaignManager::Get();
    const CRC level = CNetManager::Get()._game._crcLevel;
    const int board = !bOverride ? CUILeaderBoardManager::Get()._selectedLeaderBoardID
            : campaigns.CampaignExistsFromLevel(level) ? campaigns.GetLeaderBoardID(level) : -1;
    return board < 0 ? 0xffffffff : leaderboards::GetRank(static_cast<int>(UserID._xuid.qwUserID), static_cast<uint32_t>(board));
}

bool CLiveManager::DownloadStats() {
    _CurrentLeaderboard = static_cast<uint32_t>(CUILeaderBoardManager::Get()._selectedLeaderBoardID + 1);
    return !_bFriendsLeaderboard || LeaderboardFriendsStats();
}

// True: not yet done
bool CLiveManager::DownloadStatsUpdate() {
    if (_bFriendsLeaderboard)
        return LeaderboardFriendsStatsUpdate();
    if (leaderboards::GetState() == leaderboards::State::Working)
        return true;
    if (!_bLeaderboardInvalidate) {
        TakeStats();
        return false;
    }
    if (!_LeaderboardEnumerateTimer.IsFinished())
        return true;
    _LeaderboardEnumerateTimer.Restart();
    using leaderboards::View;
    leaderboards::Query query;
    query.board = _CurrentLeaderboard - 1;
    query.count = static_cast<int>(std::clamp<uint32_t>(_LeaderboardNumEntries, 1, 100));
    if (_bLeaderboardPivot) {
        query.view = _LeaderboardNumEntries == 1 ? View::Player : View::Around;
        query.at = static_cast<int64_t>(_LeaderboardPivotXUID.qwUserID);
    } else if (_LeaderboardRankStart == 0xffffffff) {
        query.view = View::Bottom;
    } else {
        query.at = _LeaderboardRankStart;
    }
    leaderboards::Ask(query);
    _LeaderboardSize = 0;
    _NumStatSpecs = 0;
    _bLeaderboardInvalidate = false;
    return true;
}

void CLiveManager::TakeStats() {
    _LeaderboardSize = static_cast<uint32_t>(leaderboards::GetPlayers());
    _NumStatSpecs = static_cast<uint32_t>(leaderboards::GetLines().size());
}

void CLiveManager::LeaderboardSetPivotUser(const CNetUserID *pUserID) {
    _LeaderboardPivotXUID = pUserID ? pUserID->_xuid : _logon._loggedInUser.xuid;
    _bLeaderboardPivot = true;
    _bLeaderboardInvalidate = true;
}

void CLiveManager::LeaderboardSetRankStart(const uint32_t LeaderboardRankStart) {
    _LeaderboardRankStart = LeaderboardRankStart;
    _bLeaderboardPivot = false;
    _bLeaderboardInvalidate = true;
}

void CLiveManager::LeaderboardSetNumEntries(const uint32_t NumEntries) {
    _LeaderboardNumEntries = NumEntries;
}

void CLiveManager::LeaderboardFriends(const bool bFriendsLeaderboard) {
    _bFriendsLeaderboard = bFriendsLeaderboard;
    _bLeaderboardInvalidate = true;
}

uint32_t CLiveManager::LeaderboardGetSize() const {
    return _LeaderboardSize;
}

uint32_t CLiveManager::LeaderboardGetNumEntries() const {
    return _NumStatSpecs;
}

static const leaderboards::BoardLine &StatsLine(uint32_t index) {
    static const leaderboards::BoardLine s_None;
    const auto &lines = leaderboards::GetLines();
    return index < lines.size() ? lines[index] : s_None;
}

// The columns as leaderboards.cpp hands them in: performance, the four medals, reprimands
static uint32_t StatsColumn(uint32_t index, size_t column) {
    const auto &columns = StatsLine(index).columns;
    return column < columns.size() ? static_cast<uint32_t>(columns[column]) : 0;
}

uint32_t CLiveManager::LeaderboardGetStatsRank(const uint32_t index) const {
    return static_cast<uint32_t>(StatsLine(index).rank);
}

uint64_t CLiveManager::LeaderboardGetStatsRating(const uint32_t index) const {
    return static_cast<uint64_t>(StatsLine(index).rating);
}

uint32_t CLiveManager::LeaderboardGetStatsPerformance(const uint32_t index) const {
    return StatsColumn(index, 0) / static_cast<uint32_t>(std::max<int64_t>(StatsLine(index).games, 1));
}

uint32_t CLiveManager::LeaderboardGetStatsMedalA(const uint32_t index) const {
    return StatsColumn(index, 1);
}

uint32_t CLiveManager::LeaderboardGetStatsMedalB(const uint32_t index) const {
    return StatsColumn(index, 2);
}

uint32_t CLiveManager::LeaderboardGetStatsMedalC(const uint32_t index) const {
    return StatsColumn(index, 3);
}

uint32_t CLiveManager::LeaderboardGetStatsMedalD(const uint32_t index) const {
    return StatsColumn(index, 4);
}

uint32_t CLiveManager::LeaderboardGetStatsReprimands(const uint32_t index) const {
    return StatsColumn(index, 5);
}

uint32_t CLiveManager::LeaderboardGetStatsFeats(const uint32_t index, const unsigned char feat) const {
    const auto &counters = StatsLine(index).counters;
    return feat < counters.size() ? static_cast<uint32_t>(counters[feat]) : 0;
}

const unsigned short *const CLiveManager::LeaderboardGetStatsNickname(const uint32_t index) const {
    static wchar s_Name[kNameSize];
    static_assert(sizeof(wchar) == sizeof(unsigned short));
    str::Copy(s_Name, StatsLine(index).name.c_str(), kNameSize);
    return reinterpret_cast<const unsigned short *>(s_Name);
}

bool CLiveManager::UploadStats() {
    leaderboards::HandIn();
    return true;
}

bool CLiveManager::UploadStatsUpdate() {
    return false;
}

// Oneself and the friends who are on the board, in the order of their ranks: all at once
bool CLiveManager::LeaderboardFriendsStats() {
    leaderboards::Ask({_CurrentLeaderboard - 1, leaderboards::View::Friends, 0, 100});
    _LeaderboardSize = 0;
    _NumStatSpecs = 0;
    return true;
}

int compare(const void *pA, const void *pB) {
    return static_cast<const tsort *>(pA)->Rank - static_cast<const tsort *>(pB)->Rank;
}

bool CLiveManager::LeaderboardFriendsStatsUpdate() {
    if (leaderboards::GetState() == leaderboards::State::Working)
        return true;
    TakeStats();
    return false;
}

bool CLiveManager::LeaderboardFriendsStatsCancel() {
    return true;
}

bool CLiveManager::JoinGame(const CNetGameSearchResult &GameResult) {
    if (const COptiMatchResult *pResult = GameResult._pOptiMatchResult)
        return JoinGame(pResult->SessionID, pResult->KeyExchangeKey, pResult->HostAddress);
    if (const CQuickMatchResult *pResult = GameResult._pQuickMatchResult)
        return JoinGame(pResult->SessionID, pResult->KeyExchangeKey, pResult->HostAddress);
    return false;
}

bool CLiveManager::JoinGame(const XNKID &xnHostKeyID, const XNKEY &xnHostKeyExchange, const XNADDR &xnHostAddr) {
    uint32_t machine;
    std::memcpy(&machine, &xnHostKeyID, sizeof machine);
    _quickmatchQuery.Cancel();
    _optimatchQuery.Cancel();
    _session.SessionID = xnHostKeyID;
    SetOnlineStateFlag(true);
    SetPlayingStateFlag(true);
    SetJoinableStateFlag(true);
    if (!wire::Open())
        return false;
    live_service::Join(machine);
    CNetGame game;
    game._key._xnHostKeyID = xnHostKeyID;
    game._key._xnHostKeyExchange = xnHostKeyExchange;
    game._key._xnHostAddr = xnHostAddr;
    return CNetManager::Get().JoinInternetGame(game);
}

bool CLiveManager::SendFeedback(const CNetUserID &rUserID, XONLINE_FEEDBACK_TYPE feedback) {
    return _feedback.SendFeedback(_primaryGamepadIndex, rUserID._xuid, feedback);
}

CLiveFriends &CLiveManager::GetFriends() {
    _friends.Update();
    return _friends;
}

void CLiveManager::ReleaseFriends() {
    _Messages.Cancel();
}

bool CLiveManager::JoinFromGameInvite(const _XONLINE_FRIEND *pFriend) {
    if (!_isInit || !IsLoggedIn() || !pFriend)
        return false;
    const int account = static_cast<int>(pFriend->xuid.qwUserID);
    const std::string name = pFriend->szGamertag;
    const bool bInvited = pFriend->dwFriendState & fsw::friends::ReceivedInvite;
    CNetManager &manager = CNetManager::Get();
    if (manager._state != MULTIPLAYER_GAME_STATE_NONE)
        manager.EndInternetGame();
    _session.Reset();
    RevokeAllGameInvites();
    SetOnlineStateFlag(true);
    SetPlayingStateFlag(true);
    if (!wire::Open())
        return false;
    live_service::JoinFriend(account, name, bInvited);
    CNetGame game;  // the host tells which one it is
    return manager.JoinInternetGame(game);
}

bool CLiveManager::RejectGameInvite(const _XUID &player) {
    const _XONLINE_FRIEND *const pFriend = GetFriends().GetFriend(player);
    return pFriend && _friends.AnswerGameInvite(*pFriend, XONLINE_GAMEINVITE_ANSWER_TYPE(0));
}

bool CLiveManager::JoinFriendsGame(const _XUID &player, bool reboot) {
    const _XONLINE_FRIEND *const pFriend = GetFriends().GetFriend(player);
    return pFriend && _friends.JoinFriendsGame(*pFriend, reboot);
}

bool CLiveManager::SetOnlineStateFlag(bool flag) {
    return SetStateFlag(1, flag && !CNetState::Get()._bAppearOffline);
}

bool CLiveManager::SetJoinableStateFlag(bool flag) {
    if (_session.Exists()) {
        _session.SetStatus(flag);
        _session.Update();
    }
    return SetStateFlag(0x10, flag);
}

bool CLiveManager::SetPlayingStateFlag(bool flag) {
    return SetStateFlag(2, flag);
}

bool CLiveManager::SetVoiceStateFlag(bool flag) {
    return SetStateFlag(8, flag);
}

bool CLiveManager::SetStateFlag(uint32_t state, bool flag) {
    _stateFlags = flag ? _stateFlags | state : _stateFlags & ~state;
    return true;
}

CLiveMuteList &CLiveManager::GetMuteList() {
    return _mutelist;
}

// What the friends see. A mission counts whoever plays it with whom: the server adds up the time played from that.
void CLiveManager::ShowPresence() const {
    const bool bMission = !g_pShellHandler._bShellRunning;
    live_service::ShowPresence(bMission, bMission ? static_cast<uint32_t>(CSettings::Get()._currentLevel.crc) : 0,
            _stateFlags & 8, !CNetState::Get()._bAppearOffline);
}

void CLiveManager::Update() {
    if (!_isInit)
        return;
    live_service::Update();
    leaderboards::Update();
    ShowPresence();
    if (!_logon.Update() || !IsLoggedIn())
        return;
    if (_bCreateMatch) {
        const HRESULT hr = _session.Process();
        if (hr > 0 || _session.Exists())
            _bCreateMatch = false;
        else if (hr < 0 || !_session.IsCreating())
            _bCreateMatch = false;
    }
    _downloadableContentHelper.Update();
    _Messages.Update();
    _friends.Update();
    _mutelist.Update();
    _feedback.Update();
    const CNetManager &manager = CNetManager::Get();
    if (!_session.Exists() || manager._bLAN)
        return;
    // Others came and went, several at once from one machine.
    const uint32_t open = _session.PublicOpen + _session.PrivateOpen, filled = _session.PublicFilled + _session.PrivateFilled;
    const uint32_t now = std::clamp<uint32_t>(manager._game._NumPlayers, 1, filled + open);
    const uint64_t custom = CUIGameSettings::Get().IsCustom();
    if (now == filled && custom == _session.GetSettings())
        return;
    (_bPrivate ? _session.PrivateFilled : _session.PublicFilled) += now - filled;
    (_bPrivate ? _session.PrivateOpen : _session.PublicOpen) -= now - filled;
    _session.SetSettings(custom);
    _session.Update();
}

void CLiveManager::Kill() {
    if (!_isInit)
        return;
    SignOut();
    leaderboards::End();
    live_service::End();
    _isXInit = false;
    _isInit = false;
}

// STAND-IN: Xbox Live's servers looked for bad words.
bool CLiveManager::IsStringAllowable(const wchar *pwString) {
    return pwString != nullptr;
}

bool CLiveManager::RevokeAllGameInvites() {
    return GetFriends().RevokeAllInvites(_session.SessionID);
}

bool CLiveManager::BootstrapFriendsObject() {
    GetFriends();
    return _friends._isInit;
}

CLiveManager::CLiveManager()
    : _accountsRefresh(1000), _isInit(true), _isXInit(true), _qosData(), _optimatchQueryTimer(6000),
      _LeaderboardEnumerateTimer(1200), _primaryGamepadIndex(0), _stateFlags(0), _bCancelQuickMatch(false),
      _bCancelOptiMatch(false), _bCreateMatch(false), _LatestAcceptedGameInvite(), _bAcceptedCrossGameInvite(false),
      _StatUsers(), _Spec(), _Attributes(), _hStatsTask(nullptr), _UploadState(UPLOADSTATS_NONE), _CurrentLeaderboard(0),
      _LeaderboardNumEntries(16), _NumStatSpecs(0), _LeaderboardRankStart(0), _LeaderboardSize(0), _LeaderboardPivotXUID(),
      _bLeaderboardPivot(false), _bLeaderboardInvalidate(false), _bFriendsLeaderboard(false), _bPrivate(false) {
}

CLiveManager::~CLiveManager() = default;  // the program's end calls Kill

CLiveMessage &CLiveManager::GetMessages() {
    return _Messages;
}

CNetUserID CLiveManager::GetFriendUserID(const uint32_t index) const {
    return _friends.GetFriendUserID(index);
}

uint32_t CLiveManager::GetFriendIndex(const CNetUserID &UserID) const {
    return _friends.GetFriendIndex(UserID);
}

uint32_t CLiveManager::GetFriendsCount() const {
    return _friends._count;
}

bool CLiveManager::IsFriendOnline(const uint32_t index) const {
    return _friends.IsFriendOnline(index);
}

bool CLiveManager::IsAlreadyFriend(const CNetUserID &UserID) const {
    return _friends.IsAlreadyFriend(UserID);
}

bool CLiveManager::AddFriend(const CNetUserID &UserID) {
    return _friends.AddFriend(UserID);
}

bool CLiveManager::RemoveFriend(const uint32_t index) {
    return _friends.RemoveFriend(_friends[index]);
}

bool CLiveManager::AcceptRequest(const uint32_t index) {
    return _friends.AcceptRequest(_friends[index]);
}

bool CLiveManager::RejectRequest(const uint32_t index, const bool bBlock) {
    return _friends.RejectRequest(_friends[index], bBlock);
}

bool CLiveManager::WithdrawRequest(const CNetUserID &userID) {
    const _XONLINE_FRIEND *const pFriend = _friends.GetFriend(userID._xuid);
    return pFriend && _friends.WithdrawRequest(*pFriend);
}

bool CLiveManager::WithdrawRequest(const uint32_t index) {
    return _friends.WithdrawRequest(_friends[index]);
}

bool CLiveManager::SendGameInvite(const uint32_t index) {
    CNetManager &manager = CNetManager::Get();
    manager.ClearBan(_friends.GetFriendUserID(index));
    return _friends.GameInvite(manager._game._key._xnHostKeyID, _friends[index]);
}

const char *CLiveManager::GetLatestInvitingUserGamertag() const {
    return _bAcceptedCrossGameInvite ? _LatestAcceptedGameInvite.szInvitingUserGamertag : nullptr;
}

const char *CLiveManager::GetLatestAcceptedUserGamertag() {
    const _XONLINE_USER *const pUser = GetLatestAcceptedUser();
    return pUser ? pUser->szGamertag : nullptr;
}

const _XONLINE_USER *CLiveManager::GetLatestAcceptedUser() {
    return _bAcceptedCrossGameInvite ? GetAccounts(true).GetUserByXUID(_LatestAcceptedGameInvite.xuidAcceptedUser) : nullptr;
}

CLiveLogon &CLiveManager::GetLiveLogon() {
    return _logon;
}

bool CLiveManager::IsOptiMatchQueryDone() {
    return _optimatchQuery.Done();  // inlined
}

const CLiveFeedback &CLiveManager::GetFeedback() const {
    return _feedback;  // inlined
}

bool CLiveManager::IsSessionJoinable() const {
    return _stateFlags >> 4 & 1;  // inlined
}

const _XONLINE_USER &CLiveManager::GetLoggedInUser() {
    return _logon._loggedInUser;
}

unsigned int CLiveManager::GetPrimaryGamepadIndex() {
    return _primaryGamepadIndex;
}

bool CLiveManager::IsAcceptedCrossGameInvite() const {
    return _bAcceptedCrossGameInvite;  // inlined
}

CLiveManager::QosData::QosData() : _gamerTag(), _voiceEnabled(false), _savepointIndex(0) {
}  // inlined

CLiveAccounts::~CLiveAccounts() = default;

bool CLiveManager::IsLoggedIn() const {
    return _logon._state == CLiveLogon::LOGON_STATE_ESTABLISHED;
}

bool CLiveManager::IsLoginFailed() const {
    return _logon._state == CLiveLogon::LOGON_STATE_NONE;
}

}  // namespace fswth
