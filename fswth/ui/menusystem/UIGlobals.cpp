#include "fswth/ui/menusystem/UIGlobals.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "fswth/effects/xbeffects/WarmEffect.h"
#include "fswth/hud/hud_misc/HUDSubtitle.h"
#include "fswth/input/InputSysRumble.h"
#include "fswth/libraries/menu/dataregistry/CUIDataRegistry.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroStr.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/CReplaySaveManager.h"
#include "fswth/main/GameWorld.h"
#include "fswth/main/Settings.h"
#include "fswth/main/Constants.h"
#include "fswth/managers/CCheatCodeManager.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetState.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/unported.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/spawning/CReplacementTracker.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/ui/menueffects/CBackGroundUI.h"
#include "fswth/ui/menusystem/CShellHandler.h"
#include "fswth/ui/menusystem/PortMenus.h"
#include "fswth/ui/video/Decoder.h"
#include "fswth/ui/video/VideoManager.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

[[maybe_unused]] static const float MAXGAMMA = 0.5f;
CUIGlobals globals;
CUIAudioSettings g_UIAudioSettings;

// Empties the whole text and copies up to max letters
template <int N, typename C>
static void SetText(wchar (&to)[N], const C *text, int max) {
    std::fill(std::begin(to), std::end(to), wchar(0));
    str::Copy(to, text, std::min(max, N - 1) + 1);
}

template <typename Name>
static void Register(const Name &name, const wchar *text) {
    CUIDataRegistry::Get().UIRegisterUnicodeString(name, text);
}

template <typename Name>
static void Register(const Name &name, const int *number) {
    CUIDataRegistry::Get().UIRegisterInt(name, number);
}

static CRC Key(const char *format, int a, int b = 0) {
    char name[64];
    std::snprintf(name, sizeof name, format, a, b);
    return CRC(name);
}

// Registers the lines of a list under numbered names; they are empty until set
template <int N, int M>
static void InitList(wchar (&lines)[N][M], int count, const char *format) {
    for (int i = 0; i < count; i++) {
        str::Copy(lines[i], " ---- ", M);
        Register(Key(format, i + 1), lines[i]);
    }
}

struct Number {
    explicit Number(int number, bool percent = false) {
        char digits[16];
        std::snprintf(digits, sizeof digits, percent ? "%d%%" : "%d", number);
        str::Copy(text, digits, 16);
    }

    wchar text[16];
};

struct Wide {
    explicit Wide(const char *name) { str::Copy(text, name, kNameSize); }

    wchar text[17];
};

template <int N, typename... Args>
static void FormatText(wchar (&to)[N], const char *key, Args... args) {
    std::fill(std::begin(to), std::end(to), wchar(0));
    const wchar *strings[] = {args...};
    LocationFormatStringArray(to, 512, LocationGetString(key), strings, sizeof...(args));
}

static const char *DifficultyKey(TProfileDifficulty difficulty) {
    switch (difficulty) {
    case eHard: return "UI.Shell.DifficultySelection.Medium";
    case eIron: return "UI.Shell.DifficultySelection.Hard";
    default: return "UI.Shell.DifficultySelection.Easy";
    }
}

static int IndexOf(const CShellVariable &variables, CRC trigger) {
    for (int i = 0; i < variables._shellVariablesCount; i++)
        if (variables._shellVariables[i]._triggerName == trigger)
            return i;
    return -1;
}

CUIGlobals &CUIGlobals::Get() {
    return globals;
}

CUIGlobals::CUIGlobals()
    : _coopType(0), _selectedFriendUserID(), _SelectedlevelName(), _currentUser(), _currentPassword(), _bytes(0),
      _shortbyMsg(), _levelName(), _playMenuScore(0.0f), _msgs(), _opplayers(), _opopenslots(), _chapterNames(),
      _levelNames(), _controllerLostText(), _multiplayerName(), _levelTime(), _levelDifficulty(), _levelScore() {
    _video.Initialise();
    _selectedFriendUserID._UniqueID = 0xffffffff;
    Clear();
}

CUIGlobals::~CUIGlobals() {
    Cleanup();
}

void CUIGlobals::RegisterStrings() {
    InitMultiPlayerInfo();
    InitMPFactionNames();
    InitMPFactionPerformance();
    InitSinglePlayerPerformance();
    InitControllerLostMsg();
    InitCampaigns();
    InitCampaignName();
    InitLevelName();
    InitLevelDifficulty();
    InitChapters();
    InitLevels();
    InitLiveAccounts();
    InitReplayNames();
    InitMPCampaigns();
    InitFriendState();
    InitTestString();
    InitBattleDrills();
    InitBonusMovies();
    InitScoreOverviewHeading();
    InitScorePlayerNames();
    InitPlayerNames();
    InitMessageList();
    InitMessageSummary();
    CBackGroundUI::RegisterStrings();
}

void CUIGlobals::RegisterUnicodeStrings() {
    Register("CurrentProfile", CProfileManager::_newProfileName);
    Register("CurrentCheat", CCheatCodeManager::_NewCheat);
    Register("CurrentReplayName", CReplaySaveManager::_szreplayName);
}

void CUIGlobals::Clear() {
    _bVideoDone = true;
    _coopOption = false;
    _bUserReady = false;
    _bLoadingDone = false;
    _bLevelLoadingFailed = false;
    _bCreateServer = false;
    _bCrossGameInviteAccept = false;
    _bMessageSend = false;
    _bSaveOverwrite = false;
    _selectedFriendIndex = 0;
    _fMosaicLevel = 0.0f;
    _videoFrameCount = 0;
    std::fill(std::begin(_selectedFriend), std::end(_selectedFriend), '\0');
    _lastSelectedOptimatchIndex = 0;
    _bvideoPaused = false;
    _pausedVideoName = ZeroStrT<64>();
    _optionsDone = false;
    _hasSave = false;
    _startCoop = false;
    _processState = false;
}

void CUIGlobals::Cleanup() {
    Clear();
    _video.Cleanup();
}

void CUIGlobals::PauseVideo(bool flag) {
    if (_video._pdecoder)
        _video._pdecoder->Pause(flag);
    _bvideoPaused = flag;
    if (flag)
        _pausedVideoName = _szMovieName;
}

bool CUIGlobals::GetVideoDoneFlag() {
    return _bVideoDone;
}

void CUIGlobals::SetVideoDone(bool flag) {
    _bVideoDone = flag;
    _videoFrameCount = 0;
}

uint32_t CUIGlobals::GetLastVideoFrame() {
    return _videoFrameCount;
}

void CUIGlobals::SetLastVideoFrame(uint32_t frame) {
    _videoFrameCount = frame;
}

bool CUIGlobals::GetVideoPausedFlag() const {
    return _bvideoPaused;
}

void CUIGlobals::SetVideoPausedFlag(bool flag) {
    _bvideoPaused = flag;
}

const ZeroStrT<64> &CUIGlobals::GetPausedVideoName() const {
    return _pausedVideoName;
}

void CUIGlobals::SetPausedVideoName(const ZeroStrT<64> &name) {
    _pausedVideoName = name;
}

bool CUIGlobals::IsCoopOptionSelected() {
    return _coopOption;
}

void CUIGlobals::SetCoopOptionSelected(bool flag) {
    _coopOption = flag;
}

void CUIGlobals::SetDiskSpaceMessage(uint32_t shortby) {
    Register("DiskSpaceMsg", _shortbyMsg);
    FormatText(_shortbyMsg, "UI.Shell.DiskSpaceWarning.Heading", Number(static_cast<int>(shortby)).text);
}

void CUIGlobals::SetSaveSpaceMessage(uint32_t shortby) {
    SetDiskSpaceMessage(shortby);
}

void CUIGlobals::SetStartupSpaceWarning(uint32_t shortby) {
    Register("StartupSpaceMsg", _shortbyMsg);
    FormatText(_shortbyMsg, "UI.Shell.DiskSpaceWarning.StartupSpaceWarning", Number(static_cast<int>(shortby)).text);
}

bool CUIGlobals::IsLoadingDone() const {
    return _bLoadingDone;
}

void CUIGlobals::SetLoadingDoneFlag(bool flag) {
    _bLoadingDone = flag;
}

void CUIGlobals::SetFriendBlockMsg() {
    FormatText(_friendBlockMsg, "UI.Shell.FriendBlockConfirmation.Heading", Wide(_selectedFriend).text);
    Register("FriendBlockMsg", _friendBlockMsg);
}

void CUIGlobals::SetFriendRemoveMsg() {
    FormatText(_friendRemoveMsg, "UI.Shell.FriendRemoveConfirmation.Heading", Wide(_selectedFriend).text);
    Register("FriendRemoveMsg", _friendRemoveMsg);
}

void CUIGlobals::SetPlayMenuLevelName(const wchar *text) {
    Register("PlayMenuLevelName", text);
}

void CUIGlobals::SetPlayMenuDifficulty(TProfileDifficulty difficulty) {
    Register("PlayMenuDifficulty", LocationGetString(DifficultyKey(difficulty)));
}

void CUIGlobals::SetPlayMenuScore(int score) {
    SetLevelScore(score);
    Register("PlayMenuScore", _levelScore);
}

void CUIGlobals::SetHint(const wchar *text) {
    Register("Hint", text);
}

void CUIGlobals::InitMultiPlayerInfo() {
    InitList(_multiplayerName, 32, "MPPlayer%d");
}

void CUIGlobals::SetMultiPlayerInfo(int index, const char *name) {
    if (index < 32)
        SetText(_multiplayerName[index], name, kNameSize - 1);
}

void CUIGlobals::SetMultiPlayerInfo(int index, const wchar *name) {
    if (index < 32)
        SetText(_multiplayerName[index], name, kNameSize - 1);
}

void CUIGlobals::SetProfileInfo(int index, const wchar *name) {
    Register(Key("ProfileName%d", index + 1), name);
}

void CUIGlobals::InitMPFactionNames() {
    InitList(_factionNames, 8, "MPFactionName%d");
}

void CUIGlobals::InitMPFactionPerformance() {
    InitList(_factionNames, 8, "MPPerformance%d");
}

void CUIGlobals::SetMPFactionPerformanceInfo(int index, const wchar *name) {
    if (index < 8)
        SetText(_factionNames[index], name, 63);
}

void CUIGlobals::SetMPFactionPerformanceInfo(int index, unsigned int data) {
    SetMPFactionPerformanceInfo(index, Number(static_cast<int>(data), true).text);
}

void CUIGlobals::SetMPOptimatchSettings(TOptionType type, TOptionSetting selection) {
    struct Row {
        const char *name;
        const char *choices[5];
    };
    static const Row rows[eOptionCount] = {
        {"MPOPStatus", {"Any", "InProgress", "Forming"}},
        {"MPOPConnectionQuality", {"Any", "Poor", "Fair", "Good", "Great"}},
        {"MPOPPlayerRankings", {"Any", "RankingVeryClose", "RankingClose", "RankingWide"}},
        {"MPOPGameType", {"Any", "Custom", "Default"}},
        {"MPOPSpectatorSlots", {"Any", "Yes", "No"}},
        {"MPOPManualSlotSelection", {"Any", "Yes", "No"}},
        {"MPOPRecycle", {"Any", "Yes", "No"}},
    };
    const char *choice = rows[type].choices[selection];
    if (!choice)
        return;
    ZeroStrT<64> key;
    key.Printf("UI.Shell.XBox.OptimatchSettings.%s", choice);
    Register(rows[type].name, LocationGetString(key.GetString()));
}

void CUIGlobals::SetOptiMatchGameInfo(int index, const wchar *match, const wchar *level, uint32_t players, uint32_t openslots, const wchar *quality) {
    if (index > 16)
        return;
    SetText(_optimatchNames[index], match, 63);
    Register(Key("OptiMatch%d", index + 1), _optimatchNames[index]);
    Register(Key("OPLevelName%d", index + 1), level);
    _opplayers[index] = players;
    Register(Key("OPPlayerCount%d", index + 1), reinterpret_cast<const int *>(&_opplayers[index]));
    _opopenslots[index] = openslots;
    Register(Key("OPSlotCount%d", index + 1), reinterpret_cast<const int *>(&_opopenslots[index]));
    SetText(_opQuality[index], quality, 31);
    Register(Key("OPQuality%d", index + 1), _opQuality[index]);
}

void CUIGlobals::InitSinglePlayerPerformance() {
    Register("SPPerformance", _singleplayerPerformance);
}

void CUIGlobals::SetSinglePlayerPerformance(int perf) {
    SetText(_singleplayerPerformance, Number(perf, true).text, 63);
}

void CUIGlobals::InitControllerLostMsg() {
    str::Copy(_controllerLostText, " ", 513);
    Register("ControllerLost", _controllerLostText);
}

void CUIGlobals::SetControllerLostMsg(uint32_t portno) {
    FormatText(_controllerLostText, "UI.General.ControllerLost.Heading2", Number(static_cast<int>(portno + 1)).text);
}

void CUIGlobals::InitCampaigns() {
    InitList(_campaignNames, 16, "CampaignName%d");
}

void CUIGlobals::SetCampaign(int index, const wchar *text) {
    if (index < 16)
        SetText(_campaignNames[index], text, 63);
}

void CUIGlobals::InitCampaignName() {
    Register("CampaignName", _campaignName);
}

void CUIGlobals::SetCampaignName(const wchar *text) {
    SetText(_campaignName, text, 511);
}

void CUIGlobals::InitLevelName() {
    Register("LevelName", _levelName);
}

void CUIGlobals::SetLevelName(const wchar *text) {
    SetText(_levelName, text, 511);
}

void CUIGlobals::InitLevelDifficulty() {
    Register("LevelDifficulty", _levelDifficulty);
}

void CUIGlobals::SetLevelDifficulty(TProfileDifficulty difficulty) {
    FormatText(_levelDifficulty, "UI.Shell.LevelSelection.LevelDifficulty", LocationGetString(DifficultyKey(difficulty)));
}

void CUIGlobals::SetLevelScore(int score) {
    FormatText(_levelScore, "UI.Shell.LevelSelection.LevelScore", Number(score, true).text);
    Register("LevelScore", _levelScore);
}

void CUIGlobals::SetLevelTime(_SYSTEMTIME &time) {
    // was XGetGameRegion() == 1, North America
    const bool monthFirst = LocationCurrLanguage() == LANGUAGE_ENGLISH;
    char date[64] = "_ - _ - _";
    if (time.wDay)
        std::snprintf(date, sizeof date, "%d - %d - %d", monthFirst ? time.wMonth : time.wDay,
                monthFirst ? time.wDay : time.wMonth, time.wYear);
    wchar text[64];
    str::Copy(text, date, 64);
    FormatText(_levelTime, "UI.Shell.LevelSelection.LevelTime", text);
    Register("LevelTime", _levelTime);
}

void CUIGlobals::InitChapters() {
    InitList(_chapterNames, 16, "ChapterName%d");
}

void CUIGlobals::SetChapter(int index, const wchar *text) {
    if (index < 16)
        SetText(_chapterNames[index], text, 63);
}

void CUIGlobals::InitLevels() {
    InitList(_levelNames, 16, "LevelName%d");
}

void CUIGlobals::SetLevel(int index, const wchar *text) {
    if (index < 16)
        SetText(_levelNames[index], text, 63);
}

void CUIGlobals::InitLiveAccounts() {
    InitList(_liveAccts, 16, "LiveAccount%d");
}

void CUIGlobals::SetLiveAccount(int index, const char *text) {
    if (index < 16)
        SetText(_liveAccts[index], text, 63);
}

void CUIGlobals::InitReplayNames() {
    InitList(_replayNames, 8, "ReplayName%d");
}

void CUIGlobals::SetReplayName(int index, const wchar *text) {
    if (index < 8)
        SetText(_replayNames[index], text, 63);
}

void CUIGlobals::InitMPCampaigns() {
    InitList(_campaignNames, 16, "XboxCampaignName%d");
}

void CUIGlobals::SetMPCampaign(int index, const wchar *text) {
    if (index < 16)
        SetText(_campaignNames[index], text, 63);
}

void CUIGlobals::SetMPFaction(int index, const wchar *text) {
    if (index < 8)
        Register(Key("LobbyFaction%dName", index + 1), text);
}

void CUIGlobals::SetMPSlot(int index, const wchar *text) {
    if (index < 4)
        Register(Key("LobbySlot%dName", index + 1), text);
}

void CUIGlobals::SetMPSlotStatus(int index, const wchar *text) {
    if (index < 4)
        Register(Key("LobbySlot%dStatus", index + 1), text);
}

void CUIGlobals::InitFriendState() {
    Register("FriendsState", _friendstate);
}

void CUIGlobals::SetFriendState(TFriendState state, const char *friendname, const wchar *gamename) {
    const Wide name(friendname);
    switch (state) {
    case eOffline: FormatText(_friendstate, "UI.Shell.FriendsList.IsOffline", name.text); break;
    case eOnline: FormatText(_friendstate, "UI.Shell.FriendsList.IsOnline", name.text); break;
    case eOnlineIn: FormatText(_friendstate, "UI.Shell.FriendsList.IsOnlineIn", name.text, gamename); break;
    case ePlaying: FormatText(_friendstate, "UI.Shell.FriendsList.IsPlaying", name.text, gamename); break;
    default: SetText(_friendstate, u"", 511); break;
    }
}

void CUIGlobals::SetFriendState(const wchar *text) {
    SetText(_friendstate, text, 511);
}

void CUIGlobals::SetFriendName(const char *name) {
    SetText(_friendName, name, kNameSize - 1);
    if (name)
        Register("Friend1", _friendName);
}

void CUIGlobals::SetMovieName(ZeroStrT<64> &name) {
    _szMovieName = name;
}

ZeroStrT<64> &CUIGlobals::GetMovieName() {
    return _szMovieName;
}

void CUIGlobals::SetCrossGameInviteAcceptFlag(bool flag) {
    _bCrossGameInviteAccept = flag;
}

bool CUIGlobals::GetCrossGameInviteAcceptFlag() {
    return _bCrossGameInviteAccept;
}

void CUIGlobals::InitTestString() {
    Register("Test1", _test);
}

void CUIGlobals::SetTestString(const wchar *str) {
    SetText(_test, str, 64);
}

void CUIGlobals::SetHasSave(bool flag) {
    _hasSave = flag;
}

bool CUIGlobals::GetHasSave() const {
    return _hasSave;
}

void CUIGlobals::InitBattleDrills() {
    InitList(_battleDrills, 24, "BattleName%d");
}

void CUIGlobals::SetBattleDrill(int index, const wchar *text) {
    if (index < 24)
        SetText(_battleDrills[index], text, 63);
}

void CUIGlobals::SetDrillDescription(const wchar *str) {
    Register("DrillDescription", str);
}

void CUIGlobals::InitBonusMovies() {
    InitList(_bonusMovies, 24, "BonusMovieName%d");
}

void CUIGlobals::SetBonusMovie(int index, const wchar *text) {
    if (index < 24)
        SetText(_bonusMovies[index], text, 63);
}

void CUIGlobals::SetMovieDescription(const wchar *str) {
    Register("MovieDescription", str);
}

void CUIGlobals::SetStartCoop(bool flag) {
    _startCoop = flag;
}

bool CUIGlobals::GetStartCoop() {
    return _startCoop;
}

void CUIGlobals::InitScoreOverviewHeading() {
    Register("ScoreOverViewHeading", _scoreOverviewHeading);
}

void CUIGlobals::SetScoreOverviewHeading(const wchar *str) {
    SetText(_scoreOverviewHeading, str, 127);
}

void CUIGlobals::SetRunTimeFactionName(int index, const wchar *factionName) {
    Register(Key("ScoreFactionName%d", index + 1), factionName);
}

void CUIGlobals::InitScorePlayerNames() {
    InitList(_scorePlayers, 8, "ScorePlayerName%d");
}

void CUIGlobals::SetScorePlayerName(int index, const wchar *text) {
    if (index < 8)
        SetText(_scorePlayers[index], text, 63);
}

void CUIGlobals::SetPlayerPerformance(int index, const wchar *perf) {
    Register(Key("ScorePerformance%d", index + 1), perf);
}

void CUIGlobals::SetPlayerMedal(int index, int medalno, int *medalCount) {
    Register(Key("ScoreMedals%d_%d", medalno, index + 1), medalCount);
}

void CUIGlobals::SetPlayerRibbon(int index, int *ribbon) {
    Register(Key("ScoreRibbon%d", index + 1), ribbon);
}

void CUIGlobals::SetPlayerReprimand(int index, int *rep) {
    Register(Key("ScoreReprimand%d", index + 1), rep);
}

void CUIGlobals::SetPlayerKills(int index, const wchar *rep) {
    Register(Key("ScoreKills%d", index + 1), rep);
}

void CUIGlobals::SetPlayerCommand(int index, const wchar *rep) {
    Register(Key("ScoreCommand%d", index + 1), rep);
}

void CUIGlobals::SetPlayerCover(int index, const wchar *rep) {
    Register(Key("ScoreCover%d", index + 1), rep);
}

void CUIGlobals::SetPlayerFire(int index, const wchar *rep) {
    Register(Key("ScoreFire%d", index + 1), rep);
}

void CUIGlobals::SetPlayerTact(int index, const wchar *rep) {
    Register(Key("ScoreTact%d", index + 1), rep);
}

void CUIGlobals::SetPlayerCollateral(int index, const wchar *rep) {
    Register(Key("ScoreCollateral%d", index + 1), rep);
}

void CUIGlobals::SetRadarMenuHeading(wchar *heading) {
    Register("RadarMenuHeading", heading);
}

void CUIGlobals::SetRadarMenuAction(wchar *action) {
    Register("RadarMenuAction", action);
}

void CUIGlobals::SetCallInString(const wchar *callIn) {
    Register("CallInString", callIn);
}

void CUIGlobals::SetCreateMatchLevelName(const wchar *name) {
    Register("CreateMatchLevelName", name);
}

void CUIGlobals::SetCreateMatchGameName(wchar *name) {
    Register("CreateMatchGameName", name);
}

void CUIGlobals::SetMPBriefingUpdate() {
    CCampaignManager &campaigns = *CCampaignManager::_pCampaignManager;
    const CSettings &settings = CSettings::Get();
    FormatText(_lobbybriefingHeading, "UI.MPLobby.BriefingHeading",
            campaigns.GetCampaign(settings._currentCampaign)._Data->GetString(settings._currentLevel));
    Register("LobbyBriefingHeading", _lobbybriefingHeading);
}

void CUIGlobals::SetCrossGameWarning(wchar *gamename) {
    const char *key = "UI.Shell.CrossInviteDiskWarning.Heading";
    if (CNetManager::Get()._state == MULTIPLAYER_GAME_STATE_IN_LOBBY || !g_pShellHandler._bShellRunning) {
        if (CNetManager::Get()._isHost)
            key = "UI.Shell.CrossInviteDiskWarning.HeadingHost";
        else if (g_pShellHandler._bShellRunning)
            key = "UI.Shell.CrossInviteDiskWarning.HeadingClient";
        else
            key = "UI.Shell.CrossInviteDiskWarning.HeadingInGame";
    }
    FormatText(_crossgameWarning, key, gamename);
    Register("CrossGameWarning", _crossgameWarning);
}

void CUIGlobals::SetCrossGameInsertDiskMsg(wchar *gamename) {
    FormatText(_crossgameInsertDiskMsg, "UI.Shell.CrossInviteDiskInsertMsg.Heading", gamename);
    Register("CrossGameInsertMsg", _crossgameInsertDiskMsg);
}

void CUIGlobals::SetCrossGameInviteMsg(const char *player1, const char *player2) {
    FormatText(_crossgameInviteMsg, "UI.Shell.XBox.CrossGameInviteWarning.Heading1", Wide(player1).text, Wide(player2).text);
    Register("CrossGameInviteAcceptMsg", _crossgameInviteMsg);
}

void CUIGlobals::InitPlayerNames() {
    InitList(_recentplayers, 16, "Player%d");
}

void CUIGlobals::SetPlayerName(int index, const char *text) {
    if (index < 16)
        SetText(_recentplayers[index], text, kNameSize - 1);
}

void CUIGlobals::SetFriendName(int index, const char *text) {
    if (index >= 20)
        return;
    SetText(_friendplayers[index], text, kNameSize - 1);
    if (text)
        Register(Key("Friend%d", index + 1), _friendplayers[index]);
}

void CUIGlobals::SetCurrentUser(const _XONLINE_USER &user) {
    _currentUser = user;
    std::fill(std::begin(_currentPassword), std::end(_currentPassword), static_cast<unsigned char>(0));
    _bytes = 0;
}

_XONLINE_USER &CUIGlobals::GetCurrentUser() {
    return _currentUser;
}

void CUIGlobals::AddPasswordByte(unsigned char key) {
    if (_bytes < 4)
        _currentPassword[_bytes++] = key;
}

const unsigned char *CUIGlobals::GetCurrentPasscode() const {
    return _currentPassword;
}

int CUIGlobals::GetCurrentByteIndex() {
    return _bytes;
}

void CUIGlobals::ClearPassword() {
    _currentPassword[0] = 0;
    _currentPassword[1] = 0;
    _currentPassword[2] = 0;
    _currentPassword[3] = 0;
    _bytes = 0;
}

bool CUIGlobals::IsPasswordNeeded() const {
    return _currentUser.dwUserOptions & 1;
}

void CUIGlobals::InitMessageList() {
    InitList(_msgs, 32, "MessageName%d");
}

void CUIGlobals::SetMessageHeading(int index, const wchar *text) {
    if (index < 32)
        SetText(_msgs[index], text, 63);
}

void CUIGlobals::InitMessageSummary() {
    SetText(_msgSummary, u"", 63);
    Register("LiveMessageSummary", _msgSummary);
}

void CUIGlobals::SetMessageSummary(const wchar *text) {
    SetText(_msgSummary, text, 63);
}

const wchar *CUIGlobals::GetMessageSummary() {
    return _msgSummary;
}

void CUIGlobals::SetMessageSendFlag(bool flag) {
    _bMessageSend = flag;
}

bool CUIGlobals::GetMessageSendFlag() {
    return _bMessageSend;
}

void CUIGlobals::SetLeaderBoardHeading(uint32_t topIdx, uint32_t bottomIdx) {
    Register("LeaderBoardListHeading", LocationGetString("UI.Shell.LeaderBoards.Heading2"));
}

CUIAudioSettings &CUIAudioSettings::Get() {
    return g_UIAudioSettings;
}

void CUIAudioSettings::SetAudioOptions(const CAudioOptions &audioOptions) {
    _audioOptions = audioOptions;
    ApplyChanges();
}

void CUIAudioSettings::SetSoundVolume(float volume) {
    if (volume != _audioOptions._soundVolume) {
        _audioOptions._soundVolume = volume;
        ApplyChanges();
    }
}

void CUIAudioSettings::SetMusicVolume(float volume) {
    if (volume != _audioOptions._musicVolume) {
        _audioOptions._musicVolume = volume;
        ApplyChanges();
    }
}

void CUIAudioSettings::SetVoiceVolume(float volume) {
    if (volume != _audioOptions._voiceVolume) {
        _audioOptions._voiceVolume = volume;
        ApplyChanges();
    }
}

void CUIAudioSettings::SetMovieVolume(float volume) {
    if (volume != _audioOptions._moviesVolume) {
        _audioOptions._moviesVolume = volume;
        ApplyChanges();
    }
}

void CUIAudioSettings::SetUseSpeakersFlag(bool flag) {
    _audioOptions._bUseSpeakers = flag;
    ApplyChanges();
}

void CUIAudioSettings::SaveUseSpeakersFlag() {
    CProfileManager &profiles = CProfileManager::Get();
    if (profiles._currentProfile._options._audiooptions._bUseSpeakers != _audioOptions._bUseSpeakers)
        profiles.SetAudioOptions(_audioOptions);
}

void CUIAudioSettings::SetProfanity(bool bProfanity) {
    _audioOptions._bProfanity = bProfanity;
    ApplyChanges();
}

float CUIAudioSettings::GetSoundVolume() const {
    return _audioOptions._soundVolume;
}

float CUIAudioSettings::GetMusicVolume() const {
    return _audioOptions._musicVolume;
}

float CUIAudioSettings::GetVoiceVolume() const {
    return _audioOptions._voiceVolume;
}

float CUIAudioSettings::GetMovieVolume() const {
    return _audioOptions._moviesVolume;
}

bool CUIAudioSettings::GetUseSpeakersFlag() const {
    return _audioOptions._bUseSpeakers;
}

bool CUIAudioSettings::GetProfanity() const {
    return LocationCurrLanguage() != LANGUAGE_ENGLISH || _audioOptions._bProfanity;
}

void CUIAudioSettings::RestoreDefault() {
    _audioOptions._soundVolume = 1.0f;
    _audioOptions._musicVolume = 1.0f;
    _audioOptions._voiceVolume = 1.0f;
    _audioOptions._moviesVolume = 1.0f;
    _audioOptions._bUseSpeakers = false;
    _audioOptions._bProfanity = g_defaultProfanity;
    ApplyChanges();
}

void CUIAudioSettings::RestoreProfileValues() {
    SetAudioOptions(CProfileManager::Get()._currentProfile._options._audiooptions);
}

void CUIAudioSettings::SaveChanges() {
    CProfileManager::Get().SetAudioOptions(_audioOptions);
}

void CUIAudioSettings::ApplyChanges() {
    CVideoManager::Get()._SoundVolume = _audioOptions._moviesVolume;
    if (CSoundEngine *engine = CSoundEngine::_pInstance) {
        engine->SetCategoryVolume(CSoundEngine::CATEGORY_MUSIC, _audioOptions._musicVolume, 0.0f);
        engine->SetCategoryVolume(CSoundEngine::CATEGORY_EFFECTS, _audioOptions._soundVolume, 0.0f);
        engine->SetCategoryVolume(CSoundEngine::CATEGORY_UI, _audioOptions._soundVolume, 0.0f);
        engine->SetCategoryVolume(CSoundEngine::CATEGORY_SPEECH, _audioOptions._voiceVolume, 0.0f);
        engine->SetCategoryVolume(CSoundEngine::CATEGORY_MOVIES, _audioOptions._moviesVolume, 0.0f);
    }
    CNetState::Get()._bVoiceThroughSpeakers = _audioOptions._bUseSpeakers;
    CNetManager::Get()._voice.UpdateWhereVoiceIsHeard();
}

CUIVideoSettings &CUIVideoSettings::Get() {
    static CUIVideoSettings g_VideoSettings;
    return g_VideoSettings;
}

void CUIVideoSettings::SetVideoOptions(const CVideoOptions &options) {
    _videoOptions = options;
    ApplyChanges();
}

void CUIVideoSettings::SetGamma(uint32_t gamma) {
    if (gamma != _videoOptions._gamma) {
        _videoOptions._gamma = gamma;
        g_EnableGamma = true;
        g_MaxGamma = static_cast<int>(gamma);
    }
}

void CUIVideoSettings::SetGamma(float gamma) {
    // the original compares the share with the stored whole number, so this always sets it
    _videoOptions._gamma = static_cast<uint32_t>(std::clamp(gamma, 0.5f, 1.0f) * 250.0f);
    g_MaxGamma = static_cast<int>(_videoOptions._gamma);
    g_EnableGamma = true;
}

void CUIVideoSettings::SetWidth(uint32_t width) {
    _videoOptions._width = width;
}

void CUIVideoSettings::SetHeight(uint32_t height) {
    _videoOptions._height = height;
}

void CUIVideoSettings::SetTextureDetail(uint32_t tDetail) {
    _videoOptions._lTextureDetail = tDetail;
}

void CUIVideoSettings::SetCharacterDetail(uint32_t cDetail) {
    _videoOptions._lCharacterDetail = cDetail;
}

void CUIVideoSettings::SetParticleDetail(uint32_t eDetail) {
    _videoOptions._lParticleDetail = eDetail;
}

void CUIVideoSettings::SetDynamicShadows(bool bShadow) {
    _videoOptions._bDynamicShadows = bShadow;
}

void CUIVideoSettings::SetBloom(bool bBloom) {
    _videoOptions._bBloom = bBloom;
}

void CUIVideoSettings::SetDynamicLights(bool bLights) {
    _videoOptions._bDynamicLights = bLights;
}

void CUIVideoSettings::SetWindowedMode(bool bMode) {
    _videoOptions._bWindowedMode = bMode;
}

void CUIVideoSettings::SetSubtitles(bool bSubtitles) {
    if (bSubtitles != _videoOptions._bSubtitles) {
        _videoOptions._bSubtitles = bSubtitles;
        ApplyChanges();
    }
}

void CUIVideoSettings::SetGore(bool flag) {
    _videoOptions._bGore = flag;
    ApplyChanges();
}

float CUIVideoSettings::GetGamma() const {
    return std::clamp(static_cast<float>(_videoOptions._gamma) * 0.004f, 0.5f, 1.0f);
}

uint32_t CUIVideoSettings::GetWidth() const {
    return _videoOptions._width;
}

uint32_t CUIVideoSettings::GetHeight() const {
    return _videoOptions._height;
}

uint32_t CUIVideoSettings::GetTextureDetail() const {
    return _videoOptions._lTextureDetail;
}

uint32_t CUIVideoSettings::GetCharacterDetail() const {
    return _videoOptions._lCharacterDetail;
}

uint32_t CUIVideoSettings::GetParticleDetail() const {
    return _videoOptions._lParticleDetail;
}

bool CUIVideoSettings::GetDynamicShadows() const {
    return _videoOptions._bDynamicShadows;
}

bool CUIVideoSettings::GetBloom() const {
    return _videoOptions._bBloom;
}

bool CUIVideoSettings::GetDynamicLights() const {
    return _videoOptions._bDynamicLights;
}

bool CUIVideoSettings::GetWindowedMode() const {
    return _videoOptions._bWindowedMode;
}

bool CUIVideoSettings::GetSubtitles() const {
    return _videoOptions._bSubtitles;
}

bool CUIVideoSettings::GetGore() const {
    return _videoOptions._bGore && g_defaultGore;
}

CUIVideoSettings::eQualitySettings CUIVideoSettings::GetQualitySettings() {
    return _QualitySetting;
}

void CUIVideoSettings::SetQualitySettings(unsigned char _setting) {
    _QualitySetting = static_cast<eQualitySettings>(_setting);
}

void CUIVideoSettings::RestoreDefault() {
    CVideoOptions options;
    options._gamma = 250;
    options._width = 1024;
    options._height = 768;
    options._lTextureDetail = 2;
    options._lCharacterDetail = 2;
    options._lParticleDetail = 2;
    options._bDynamicShadows = true;
    options._bBloom = true;
    options._bDynamicLights = true;
    options._bWindowedMode = false;
    options._bSubtitles = false;
    options._bGore = g_defaultGore;
    SetVideoOptions(options);
}

void CUIVideoSettings::RestoreProfileValues() {
    SetVideoOptions(CProfileManager::Get()._currentProfile._options._videoptions);
}

void CUIVideoSettings::SaveChanges() {
    CProfileManager::Get().SetVideoOptions(_videoOptions);
}

void CUIVideoSettings::ApplyChanges() {
    HUDSubtitleManager::s_bVisible = _videoOptions._bSubtitles;
    const MULTIPLAYER_GAME_STATE state = CNetManager::Get()._state;
    if (state != MULTIPLAYER_GAME_STATE_IN_GAME && state != MULTIPLAYER_GAME_STATE_IN_LOBBY &&
            state != MULTIPLAYER_GAME_STATE_NET_TIME_SYNC) {
        const CSettings &settings = CSettings::Get();
        CGameWorld::_bGoreOption = settings._bLoadingReplay ? settings._bReplayGore : _videoOptions._bGore;
    }
    g_EnableGamma = true;
    g_MaxGamma = static_cast<int>(_videoOptions._gamma);
}

void CUIVideoSettings::ApplyGammaSettings() {
    g_MaxGamma = _videoOptions._gamma;
    g_EnableGamma = true;
}

CUIControllerSettings &CUIControllerSettings::Get() {
    static local_players::PerPlayer<CUIControllerSettings> g_ControllerSettings;
    return *g_ControllerSettings;
}

void CUIControllerSettings::SetControllerOptions(const CControllerOptions &options, uint32_t flags) {
    _controllerOptions = options;
    g_InputSysRumbleManager->_bRumbleEnabled = _controllerOptions._bRumble;
}

void CUIControllerSettings::SetInvertCameraHorizonatal(bool flag) {
    if (flag != _controllerOptions._bInvertCameraHorizontal) {
        _controllerOptions._bInvertCameraHorizontal = flag;
        g_InputSysRumbleManager->_bRumbleEnabled = _controllerOptions._bRumble;
    }
}

void CUIControllerSettings::SetInvertCameraVertical(bool flag) {
    if (flag != _controllerOptions._bInvertCameraVertical) {
        _controllerOptions._bInvertCameraVertical = flag;
        g_InputSysRumbleManager->_bRumbleEnabled = _controllerOptions._bRumble;
    }
}

void CUIControllerSettings::SetRumble(bool flag) {
    if (flag == _controllerOptions._bRumble)
        return;
    _controllerOptions._bRumble = flag;
    g_InputSysRumbleManager->_bRumbleEnabled = flag;
    if (flag) {  // a sample of it
        const bool enabled = g_InputSysRumbleManager->_bRumbleEnabled2;
        g_InputSysRumbleManager->_bRumbleEnabled2 = true;
        g_InputSysRumbleManager->StartLinearFallofRumble(0.6f, 0.75f, 0.6f, 0.75f);
        g_InputSysRumbleManager->_bRumbleEnabled2 = enabled;
    }
}

void CUIControllerSettings::SetToggleAB(bool flag) {
    if (flag != _controllerOptions._bToggleAB) {
        _controllerOptions._bToggleAB = flag;
        g_InputSysRumbleManager->_bRumbleEnabled = _controllerOptions._bRumble;
    }
}

bool CUIControllerSettings::GetInvertCameraHorizontal() const {
    return _controllerOptions._bInvertCameraHorizontal;
}

bool CUIControllerSettings::GetInvertCameraVertical() const {
    return _controllerOptions._bInvertCameraVertical;
}

bool CUIControllerSettings::GetRumble() const {
    return _controllerOptions._bRumble;
}

bool CUIControllerSettings::GetToggleAB() const {
    return _controllerOptions._bToggleAB;
}

void CUIControllerSettings::RestoreDefault(uint32_t flags) {
    _lookSpeed = 100;
    _deadZone = 50;
    _controllerOptions._bInvertCameraHorizontal = false;
    _controllerOptions._bInvertCameraVertical = false;
    _controllerOptions._bRumble = true;
    _controllerOptions._bToggleAB = true;
    g_InputSysRumbleManager->_bRumbleEnabled = _controllerOptions._bRumble;
}

void CUIControllerSettings::RestoreProfileValues() {
    _controllerOptions = CProfileManager::Get()._currentProfile._options._controllerOptions;
    g_InputSysRumbleManager->_bRumbleEnabled = _controllerOptions._bRumble;
}

void CUIControllerSettings::SaveChanges() {
    if (!local_players::Current())
        CProfileManager::Get().SetControllerOptions(_controllerOptions);
    SaveSettings();
}

void CUIControllerSettings::ApplyChanges(uint32_t flags) {
    g_InputSysRumbleManager->_bRumbleEnabled = _controllerOptions._bRumble;
}

CUIGameSettings &CUIGameSettings::Get() {
    static CUIGameSettings g_gameSettings;
    return g_gameSettings;
}

void CUIGameSettings::SetGameSettings(const CGameSettings &settings) {
    _gameSettings = settings;
}

void CUIGameSettings::SetSpectatorFlag(bool flag) {
    _gameSettings._allowSpectators = flag;
}

void CUIGameSettings::SetManualFlag(bool flag) {
    _gameSettings._allowManualSlotSelection = flag;
}

void CUIGameSettings::SetRecycleFlag(bool flag) {
    _gameSettings._automaticallyRecycle = flag;
}

void CUIGameSettings::SetPrivateFlag(bool flag) {
    _gameSettings._bOnlyPrivate = flag;
}

bool CUIGameSettings::GetSpectatorFlag() {
    return _gameSettings._allowSpectators;
}

bool CUIGameSettings::GetManualFlag() {
    return _gameSettings._allowManualSlotSelection;
}

bool CUIGameSettings::GetRecycleFlag() {
    return _gameSettings._automaticallyRecycle;
}

bool CUIGameSettings::GetPrivateFlag() {
    return !CNetState::Get()._bLAN && _gameSettings._bOnlyPrivate;
}

void CUIGameSettings::SetGameName(const wchar *name) {
    SetText(_gameSettings._gameName, name, 31);
}

void CUIGameSettings::SetGameName(const char *name) {
    SetText(_gameSettings._gameName, name, 31);
}

void CUIGameSettings::SetOptimatchOption(TOptionType otype, TOptionSetting opt) {
    _gameSettings._optiMatchOptions[otype] = opt;
}

void CUIGameSettings::SetLevelName(CRC levelName) {
    _gameSettings._level = levelName;
}

TOptionSetting CUIGameSettings::GetOptimatchOption(TOptionType otype) {
    return _gameSettings._optiMatchOptions[otype];
}

CRC CUIGameSettings::GetLevelName() {
    return _gameSettings._level;
}

void CUIGameSettings::SetLastMPCampaign(CRC crc) {
    _gameSettings._lastMPCampaign = crc;
}

void CUIGameSettings::SetLastMPLevel(CRC crc) {
    _gameSettings._lastMPLevel = crc;
}

void CUIGameSettings::SetLastJoinedMPCampaign(CRC crc) {
    _gameSettings._lastJoinedMPCampaign = crc;
}

void CUIGameSettings::SetLastJoinedMPLevel(CRC crc) {
    _gameSettings._lastJoinedMPLevel = crc;
}

TProfileDifficulty CUIGameSettings::GetMPDifficulty() {
    return _gameSettings._mpDifficulty;
}

void CUIGameSettings::SetMPDifficulty(TProfileDifficulty dif) {
    _gameSettings._mpDifficulty = dif;
}

void CUIGameSettings::ApplyChanges() const {
    CProfileManager::Get()._currentProfile._gameSettings = _gameSettings;
}

void CUIGameSettings::SaveChanges() {
    CNetState::Get()._crcOptiMatchLevel = _gameSettings._lastJoinedMPLevel;
    _gameSettings._lastJoinedMPLevel = CRC_ANYLEVEL;
    CProfileManager &profiles = CProfileManager::Get();
    profiles._currentProfile._gameSettings = _gameSettings;
    profiles.SaveSelectedProfile();
}

void CUIGameSettings::AddShellVariable(CShellVariableData &data) {
    if (_shellVariable._shellVariablesCount < 24)
        _shellVariable._shellVariables[_shellVariable._shellVariablesCount++] = data;
}

void CUIGameSettings::RemoveShellVariable(CShellVariableData &data) {
    RemoveShellVariable(data._triggerName);
}

void CUIGameSettings::RemoveShellVariable(CRC triggerName) {
    const int index = IndexOf(_shellVariable, triggerName);
    if (index < 0)
        return;
    _shellVariable._shellVariablesCount--;
    for (int i = index; i < _shellVariable._shellVariablesCount; i++)
        _shellVariable._shellVariables[i] = _shellVariable._shellVariables[i + 1];
}

void CUIGameSettings::ReplaceShellVariable(CRC triggerName, CShellVariableData &data) {
    for (int i = 0; i < _shellVariable._shellVariablesCount; i++)
        if (_shellVariable._shellVariables[i]._triggerName == triggerName)
            _shellVariable._shellVariables[i] = data;
}

CShellVariableData &CUIGameSettings::GetShellVariable(CRC triggerName) {
    return _shellVariable._shellVariables[std::max(IndexOf(_shellVariable, triggerName), 0)];
}

bool CUIGameSettings::FindShellVariable(CRC triggerName) {
    return IndexOf(_shellVariable, triggerName) >= 0;
}

bool CUIGameSettings::IsCustom() {
    static bool bLastState;
    if (!CCampaignManager::_bInited)
        return bLastState;
    if (!CCampaignManager::_pCampaignManager->IsVSMultiplayer() || !CNetState::Get().IsMultiplayer())
        return false;
    bLastState = false;
    const CamChapter &chapter =
            CCampaignManager::_pCampaignManager->GetCampaign(CSettings::Get()._currentCampaign)._Chapters[0];
    for (int i = 0; i < _shellVariable._shellVariablesCount; i++) {
        const CShellVariableData &variable = _shellVariable._shellVariables[i];
        bool changed = true;
        for (int j = 0; j < chapter.paramCount; j++) {
            const CamParam &param = chapter.params[j];
            if (param.triggers[0] != variable._triggerName)
                continue;
            // at its default: -1 has none, a single choice is off, the first of several is on
            if (param.count == -1 || (param.count == 1 && !variable._bFlag) || (param.count > 1 && variable._bFlag))
                changed = false;
        }
        if (changed)
            return bLastState = true;
    }
    return false;
}

uint32_t CUIGameSettings::GetShellVariablesSize() {
    return CCampaignManager::_pCampaignManager->IsVSMultiplayer() ? sizeof(CShellVariable) : sizeof(CReplacementNetworkPacket);
}

unsigned char *CUIGameSettings::GetShellVariables() {
    if (CCampaignManager::_pCampaignManager->IsVSMultiplayer())
        return reinterpret_cast<unsigned char *>(&_shellVariable);
    return reinterpret_cast<unsigned char *>(&CSpawnManager::Get()._repNetPacket);
}

void CUIGameSettings::SetShellVariables(const unsigned char *pdata) {
    if (!CCampaignManager::_pCampaignManager->IsVSMultiplayer())
        std::memcpy(static_cast<void *>(&CSpawnManager::Get()._repNetPacket), pdata, sizeof(CReplacementNetworkPacket));
    else if (pdata && !CNetManager::Get()._isHost)
        std::memcpy(static_cast<void *>(&_shellVariable), pdata, sizeof _shellVariable);
}

void CUIGameSettings::SetupShellVariables() {
    for (int i = 0; i < _shellVariable._shellVariablesCount; i++)
        CManualTrigger::SetManualTrigger(_shellVariable._shellVariables[i]._triggerName,
                _shellVariable._shellVariables[i]._bFlag, CRC());
}

void CUIGameSettings::SetFactionPriority(const CFactionPriority &facRef, CRC facCRC) {
    _factionPriority._factionName = facRef._factionName;
    _factionPriority._slotCount = facRef._slotCount;
    _factionPriority._slotCRC[0] = facRef._slotCRC[0];
    _factionPriority._slotCRC[1] = facRef._slotCRC[1];
    _factionPriority._slotCRC[2] = facRef._slotCRC[2];
    _factionPriority._slotCRC[3] = facRef._slotCRC[3];
    _factionPriorityCRC = facCRC;
}

CFactionPriority &CUIGameSettings::GetFactionPriority() {
    return _factionPriority;
}

CRC CUIGameSettings::GetFactionPriorityCRC() {
    return _factionPriorityCRC;
}

void CUIGameSettings::SavePriorityChanges() {
    CProfileManager &profiles = CProfileManager::Get();
    profiles.SetFactionPriority(_factionPriority);
    profiles.SaveCurrentPriorities();
}

void CUIGameSettings::SetNewGame(bool flag) {
    _bNewGame = flag;
}

bool CUIGameSettings::IsNewGame() {
    return _bNewGame;
}

wchar *CUIGameSettings::GetGameName() {
    return _gameSettings._gameName;
}

void CUIGameSettings::ResetShellVariables() {
    _shellVariable._shellVariablesCount = 0;
}

uint32_t CUIGameSettings::GetShellVariableCount() {
    return _shellVariable._shellVariablesCount;
}

void CUIControllerSettings::SetPrimaryControllerName(const CRC) {
    UNPORTED("CUIControllerSettings::SetPrimaryControllerName");  // inlined
}

const CRC CUIControllerSettings::GetPrimaryControllerName() {
    UNPORTED_RETURN("CUIControllerSettings::GetPrimaryControllerName", const CRC);  // inlined
}

int32_t CUIControllerSettings::GetPrimaryControllerIndex() {
    UNPORTED_RETURN("CUIControllerSettings::GetPrimaryControllerIndex", int32_t);  // inlined
}

const CControllerOptions &CUIControllerSettings::GetControllerOptions() const {
    return _controllerOptions;
}

const CVideoOptions &CUIVideoSettings::GetVideoOptions() const {
    return _videoOptions;
}

void CUIAudioSettings::SetEAXEnable(bool) {
    // the Xbox build has no such setting
}

void CUIAudioSettings::SetSoundEnable(bool) {
    // the Xbox build has no such setting
}

const CAudioOptions &CUIAudioSettings::GetAudioOptions() const {
    return _audioOptions;
}

bool CUIAudioSettings::GetEAXEnable() {
    return true;
}

bool CUIAudioSettings::GetSoundEnable() {
    return true;
}

CVideoObject &CUIGlobals::GetVideo() {
    return _video;
}

bool CUIGlobals::AreOptionSettingsDone() {
    return _optionsDone;
}

void CUIGlobals::SetOptionsSettingsDone(bool flag) {
    _optionsDone = flag;
}

void CUIGlobals::SetCoopType(int type) {
    _coopType = type;
}

unsigned int CUIGlobals::GetCoopType() {
    return _coopType;  // inlined
}

bool CUIGlobals::IsUserReady() {
    return _bUserReady;  // inlined
}

void CUIGlobals::SetUserReadyFlag(bool flag) {
    _bUserReady = flag;
}

bool CUIGlobals::IsCreateServer() {
    return _bCreateServer;  // inlined
}

void CUIGlobals::SetCreateServerFlag(bool flag) {
    _bCreateServer = flag;
}

int CUIGlobals::GetSelectedFriendIndex() {
    return _selectedFriendIndex;  // inlined
}

void CUIGlobals::SetSelectedFriendIndex(int value) {
    _selectedFriendIndex = value;  // inlined
}

const char *CUIGlobals::GetSelectedFriend() const {
    return _selectedFriend;
}

void CUIGlobals::SetSelectedFriend(const char *name) {
    str::Copy(_selectedFriend, name, kNameSize);
}

const CNetUserID &CUIGlobals::GetSelectedFriendUserID() const {
    return _selectedFriendUserID;  // inlined
}

void CUIGlobals::SetSelectedFriendUserID(const CNetUserID &value) {
    _selectedFriendUserID = value;  // inlined
}

float CUIGlobals::GetMosaicLevel() {
    return _fMosaicLevel;  // inlined
}

void CUIGlobals::SetMosaicLevel(float value) {
    _fMosaicLevel = value;  // inlined
}

void CUIGlobals::SetMPFactionInfo(int index, const wchar *name) {
    if (index < 8)
        SetText(_factionNames[index], name, 63);
}

void CUIGlobals::InitDrillDescription() {
    Register("DrillDescription", u"");
}

void CUIGlobals::InitMovieDescription() {
    Register("MovieDescription", u"");
}

void CUIGlobals::SetProcessStateFlag(bool flag) {
    _processState = flag;
}

bool CUIGlobals::GetProcessStateFlag() {
    return _processState;
}

bool CUIGlobals::IsPasswordValid() const {
    return !std::memcmp(_currentPassword, _currentUser.passcode, sizeof _currentPassword);
}

bool CUIGlobals::GetSaveOverwriteFlag() {
    return _bSaveOverwrite;
}

void CUIGlobals::SetSaveOverwriteFlag(bool flag) {
    _bSaveOverwrite = flag;
}

CRC CUIGlobals::GetSelectedLevel() {
    return _SelectedlevelName;
}

void CUIGlobals::SetSelectedLevel(CRC level) {
    _SelectedlevelName = level;
}

void CUIGlobals::SetLoadingFailedFlag(bool flag) {
    _bLevelLoadingFailed = flag;
}

bool CUIGlobals::GetLoadingFailedFlag() const {
    return _bLevelLoadingFailed;
}

uint32_t CUIGlobals::GetLastSelectedOptimatchIndex() {
    return _lastSelectedOptimatchIndex;  // inlined
}

void CUIGlobals::SetLastSelectedOptimatchIndex(uint32_t value) {
    _lastSelectedOptimatchIndex = value;  // inlined
}

CUIAudioSettings::CUIAudioSettings() : _audioOptions() {}

CUIVideoSettings::CUIVideoSettings() : _videoOptions(), _QualitySetting(eLow) {}

CUIControllerSettings::CUIControllerSettings() {
    _controllerOptions._bInvertCameraHorizontal = false;
    _controllerOptions._bInvertCameraVertical = false;
    _controllerOptions._bRumble = true;
    _controllerOptions._bToggleAB = true;
}

}  // namespace fswth
