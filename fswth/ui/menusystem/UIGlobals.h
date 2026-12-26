#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroStr.h"
#include "fswth/loadsave/CProfile.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/network/CNetPlayer.h"
#include "fswth/runtime/xbox_types.h"
#include "fswth/ui/video/VideoObject.h"

namespace fswth {

enum TOptionType : int {
    eStatus, eConnectionQuality, ePlayerRanking, eGameType, eSpectators, eManualSlotSelection, eRecycle, eOptionCount,
};
enum TOptionSetting : int {
    eAny, eOption1, eOption2, eOption3, eOption4, eOptions,
};
enum TFriendState : int {
    eOffline, eOnline, eOnlineIn, ePlaying,
};

struct CShellVariableData {
    CRC _triggerName;
    bool _bFlag;
};

struct CShellVariable {
    int _shellVariablesCount;
    CShellVariableData _shellVariables[24];
};

class CUIGlobals {
public:
    CUIGlobals();
    ~CUIGlobals();
    static CUIGlobals &Get();
    void Clear();
    void Cleanup();
    void RegisterStrings();
    void RegisterUnicodeStrings();
    CVideoObject &GetVideo();
    void PauseVideo(bool flag);
    bool GetVideoDoneFlag();
    void SetVideoDone(bool flag);
    uint32_t GetLastVideoFrame();
    void SetLastVideoFrame(uint32_t frame);
    bool GetVideoPausedFlag() const;
    void SetVideoPausedFlag(bool flag);
    const ZeroStrT<64> &GetPausedVideoName() const;
    void SetPausedVideoName(const ZeroStrT<64> &name);
    bool IsCoopOptionSelected();
    void SetCoopOptionSelected(bool flag);
    void SetDiskSpaceMessage(uint32_t shortby);
    void SetSaveSpaceMessage(uint32_t shortby);
    void SetStartupSpaceWarning(uint32_t shortby);
    bool AreOptionSettingsDone();
    void SetOptionsSettingsDone(bool);
    void SetCoopType(int);
    unsigned int GetCoopType();
    bool IsUserReady();
    void SetUserReadyFlag(bool);
    bool IsLoadingDone() const;
    void SetLoadingDoneFlag(bool flag);
    bool IsCreateServer();
    void SetCreateServerFlag(bool);
    int GetSelectedFriendIndex();
    void SetSelectedFriendIndex(int);
    const char *GetSelectedFriend() const;
    void SetSelectedFriend(const char *);
    const CNetUserID &GetSelectedFriendUserID() const;
    void SetSelectedFriendUserID(const CNetUserID &);
    void SetFriendBlockMsg();
    void SetFriendRemoveMsg();
    float GetMosaicLevel();
    void SetMosaicLevel(float);
    void SetPlayMenuLevelName(const wchar *text);
    void SetPlayMenuDifficulty(TProfileDifficulty difficulty);
    void SetPlayMenuScore(int score);
    void SetHint(const wchar *text);
    void InitMultiPlayerInfo();
    void SetMultiPlayerInfo(int index, const wchar *name);
    void SetMultiPlayerInfo(int index, const char *name);
    void SetProfileInfo(int index, const wchar *name);
    void InitMPFactionNames();
    void SetMPFactionInfo(int, const wchar *);
    void InitMPFactionPerformance();
    void SetMPFactionPerformanceInfo(int index, unsigned int data);
    void SetMPFactionPerformanceInfo(int index, const wchar *name);
    void SetMPOptimatchSettings(TOptionType type, TOptionSetting selection);
    void SetOptiMatchGameInfo(int index, const wchar *match, const wchar *level, uint32_t players,
            uint32_t openslots, const wchar *quality);
    void InitSinglePlayerPerformance();
    void SetSinglePlayerPerformance(int perf);
    void InitControllerLostMsg();
    void SetControllerLostMsg(uint32_t portno);
    void InitCampaigns();
    void SetCampaign(int index, const wchar *text);
    void InitCampaignName();
    void SetCampaignName(const wchar *text);
    void InitLevelName();
    void SetLevelName(const wchar *text);
    void InitLevelDifficulty();
    void SetLevelDifficulty(TProfileDifficulty difficulty);
    void SetLevelScore(int score);
    void SetLevelTime(_SYSTEMTIME &time);
    void InitChapters();
    void SetChapter(int index, const wchar *text);
    void InitLevels();
    void SetLevel(int index, const wchar *text);
    void InitLiveAccounts();
    void SetLiveAccount(int index, const char *text);
    void InitReplayNames();
    void SetReplayName(int index, const wchar *text);
    void InitMPCampaigns();
    void SetMPCampaign(int index, const wchar *text);
    void SetMPFaction(int index, const wchar *text);
    void SetMPSlot(int index, const wchar *text);
    void SetMPSlotStatus(int index, const wchar *text);
    void InitFriendState();
    void SetFriendState(const wchar *text);
    void SetFriendState(TFriendState state, const char *friendname, const wchar *gamename);
    void SetFriendName(int index, const char *text);
    void SetFriendName(const char *name);
    void SetMovieName(ZeroStrT<64> &name);
    ZeroStrT<64> &GetMovieName();
    void SetCrossGameInviteAcceptFlag(bool flag);
    bool GetCrossGameInviteAcceptFlag();
    void InitTestString();
    void SetTestString(const wchar *str);
    void SetHasSave(bool flag);
    bool GetHasSave() const;
    void InitBattleDrills();
    void SetBattleDrill(int index, const wchar *text);
    void InitDrillDescription();
    void SetDrillDescription(const wchar *str);
    void InitBonusMovies();
    void SetBonusMovie(int index, const wchar *text);
    void InitMovieDescription();
    void SetMovieDescription(const wchar *str);
    void SetStartCoop(bool flag);
    bool GetStartCoop();
    void InitScoreOverviewHeading();
    void SetScoreOverviewHeading(const wchar *str);
    void SetRunTimeFactionName(int index, const wchar *factionName);
    void InitScorePlayerNames();
    void SetScorePlayerName(int index, const wchar *text);
    void SetPlayerPerformance(int index, const wchar *perf);
    void SetPlayerMedal(int index, int medalno, int *medalCount);
    void SetPlayerRibbon(int index, int *ribbon);
    void SetPlayerReprimand(int index, int *rep);
    void SetPlayerKills(int index, const wchar *rep);
    void SetPlayerCommand(int index, const wchar *rep);
    void SetPlayerCover(int index, const wchar *rep);
    void SetPlayerFire(int index, const wchar *rep);
    void SetPlayerTact(int index, const wchar *rep);
    void SetPlayerCollateral(int index, const wchar *rep);
    void SetRadarMenuHeading(wchar *heading);
    void SetRadarMenuAction(wchar *action);
    void SetCallInString(const wchar *callIn);
    void SetCreateMatchLevelName(const wchar *name);
    void SetCreateMatchGameName(wchar *name);
    void SetProcessStateFlag(bool);
    bool GetProcessStateFlag();
    void SetMPBriefingUpdate();
    void SetCrossGameWarning(wchar *gamename);
    void SetCrossGameInsertDiskMsg(wchar *gamename);
    void SetCrossGameInviteMsg(const char *player1, const char *player2);
    void InitPlayerNames();
    void SetPlayerName(int index, const char *text);
    void SetCurrentUser(const _XONLINE_USER &user);
    _XONLINE_USER &GetCurrentUser();
    void AddPasswordByte(unsigned char key);
    const unsigned char *GetCurrentPasscode() const;
    int GetCurrentByteIndex();
    void ClearPassword();
    bool IsPasswordNeeded() const;
    bool IsPasswordValid() const;
    void InitMessageList();
    void SetMessageHeading(int index, const wchar *text);
    void InitMessageSummary();
    void SetMessageSummary(const wchar *text);
    const wchar *GetMessageSummary();
    void SetMessageSendFlag(bool flag);
    bool GetMessageSendFlag();
    bool GetSaveOverwriteFlag();
    void SetSaveOverwriteFlag(bool);
    CRC GetSelectedLevel();
    void SetSelectedLevel(CRC);
    void SetLoadingFailedFlag(bool);
    bool GetLoadingFailedFlag() const;
    uint32_t GetLastSelectedOptimatchIndex();
    void SetLastSelectedOptimatchIndex(uint32_t);
    void SetLeaderBoardHeading(uint32_t topIdx, uint32_t bottomIdx);

    CVideoObject _video;
    bool _bVideoDone;
    uint32_t _videoFrameCount;
    bool _bvideoPaused;
    ZeroStrT<64> _pausedVideoName;
    bool _coopOption;
    unsigned int _coopType;
    bool _bUserReady;
    bool _bLoadingDone;
    bool _bLevelLoadingFailed;
    bool _bCreateServer;
    bool _bCrossGameInviteAccept;
    bool _bMessageSend;
    int _selectedFriendIndex;
    char _selectedFriend[kNameSize];
    CNetUserID _selectedFriendUserID;
    float _fMosaicLevel;
    bool _bSaveOverwrite;
    CRC _SelectedlevelName;
    bool _optionsDone : 1;
    bool _hasSave : 1;
    bool _startCoop : 1;
    bool _processState : 1;
    _XONLINE_USER _currentUser;
    unsigned char _currentPassword[4];
    int _bytes;
    union {
        wchar _shortbyMsg[513];
        wchar _winningFaction[513];
        wchar _preScoreText[513];
        wchar _friendstate[513];
        wchar _campaignName[513];
        wchar _test[65];
        wchar _msgSummary[65];
        wchar _scoreOverviewHeading[129];
        wchar _lobbybriefingHeading[513];
        wchar _crossgameWarning[513];
        wchar _crossgameInsertDiskMsg[513];
        wchar _crossgameInviteMsg[513];
        wchar _friendRemoveMsg[513];
        wchar _friendBlockMsg[513];
        wchar _leaderBoardHeading[513];
        wchar _friendName[kNameSize];
    };
    union {
        wchar _tempdata[65];
        wchar _singleplayerPerformance[65];
        wchar _levelName[513];
    };
    float _playMenuScore;
    union {
        wchar _factionNames[8][65];
        wchar _slotNames[4][65];
        wchar _optimatchNames[17][65];
        wchar _campaignNames[16][65];
        wchar _liveAccts[16][65];
        wchar _replayNames[8][65];
        wchar _battleDrills[24][65];
        wchar _bonusMovies[24][65];
        wchar _scorePlayers[8][65];
        wchar _recentplayers[16][kNameSize];
        wchar _friendplayers[20][kNameSize];
        wchar _msgs[32][65];  // was 16, but 32 are set up
    };
    uint32_t _opplayers[17];
    uint32_t _opopenslots[17];
    wchar _opQuality[17][32] = {};  // not in the original, whose words had no mark
    uint32_t _lastSelectedOptimatchIndex;
    wchar _chapterNames[16][65];  // was 8, but 16 are set up
    wchar _levelNames[16][65];
    wchar _controllerLostText[513];
    wchar _multiplayerName[32][kNameSize];
    wchar _levelTime[513];
    wchar _levelDifficulty[513];
    wchar _levelScore[513];
    ZeroStrT<64> _szMovieName;
};

class CUIAudioSettings {
public:
    static CUIAudioSettings &Get();
    void SetAudioOptions(const CAudioOptions &audioOptions);
    void SetSoundVolume(float volume);
    void SetMusicVolume(float volume);
    void SetVoiceVolume(float volume);
    void SetMovieVolume(float volume);
    void SetEAXEnable(bool);
    void SetSoundEnable(bool);
    void SetUseSpeakersFlag(bool flag);
    void SaveUseSpeakersFlag();
    void SetProfanity(bool bProfanity);
    const CAudioOptions &GetAudioOptions() const;
    float GetSoundVolume() const;
    float GetMusicVolume() const;
    float GetVoiceVolume() const;
    float GetMovieVolume() const;
    bool GetEAXEnable();
    bool GetSoundEnable();
    bool GetUseSpeakersFlag() const;
    bool GetProfanity() const;
    void RestoreDefault();
    void RestoreProfileValues();
    void SaveChanges();
    void ApplyChanges();
    CUIAudioSettings();
    ~CUIAudioSettings() = default;

    CAudioOptions _audioOptions;
};

class CUIVideoSettings {
public:
    enum eQualitySettings : int {
        eLow, eMed, eHigh, eCount,
    };

    static CUIVideoSettings &Get();
    void SetVideoOptions(const CVideoOptions &options);
    void SetGamma(uint32_t gamma);
    void SetGamma(float gamma);
    void SetWidth(uint32_t width);
    void SetHeight(uint32_t height);
    void SetTextureDetail(uint32_t tDetail);
    void SetCharacterDetail(uint32_t cDetail);
    void SetParticleDetail(uint32_t eDetail);
    void SetDynamicShadows(bool bShadow);
    void SetBloom(bool bBloom);
    void SetDynamicLights(bool bLights);
    void SetWindowedMode(bool bMode);
    void SetSubtitles(bool bSubtitles);
    void SetGore(bool flag);
    const CVideoOptions &GetVideoOptions() const;
    float GetGamma() const;
    uint32_t GetWidth() const;
    uint32_t GetHeight() const;
    uint32_t GetTextureDetail() const;
    uint32_t GetCharacterDetail() const;
    uint32_t GetParticleDetail() const;
    bool GetDynamicShadows() const;
    bool GetBloom() const;
    bool GetDynamicLights() const;
    bool GetWindowedMode() const;
    bool GetSubtitles() const;
    bool GetGore() const;
    CUIVideoSettings::eQualitySettings GetQualitySettings();
    void SetQualitySettings(unsigned char _setting);
    void RestoreDefault();
    void RestoreProfileValues();
    void SaveChanges();
    void ApplyChanges();
    void ApplyGammaSettings();
    CUIVideoSettings();
    ~CUIVideoSettings() = default;

    CVideoOptions _videoOptions;
    CUIVideoSettings::eQualitySettings _QualitySetting;
};

class CUIControllerSettings {
public:
    enum : int {
        eControllerSelectUI = 1, eControllerSetupUI, eMouseSetupUI = 4, eKeyMappingBasicUI = 8, eInputAll = 14,
    };

    // The current player's: the first one's are the profile's, those of the others the port keeps (fswth.ini)
    static CUIControllerSettings &Get();
    CUIControllerSettings();
    ~CUIControllerSettings() = default;
    void SetControllerOptions(const CControllerOptions &options, uint32_t flags);
    void SetInvertCameraHorizonatal(bool flag);
    void SetInvertCameraVertical(bool flag);
    void SetRumble(bool flag);
    void SetToggleAB(bool flag);
    void SetPrimaryControllerName(const CRC);
    const CRC GetPrimaryControllerName();
    int32_t GetPrimaryControllerIndex();
    const CControllerOptions &GetControllerOptions() const;
    bool GetInvertCameraHorizontal() const;
    bool GetInvertCameraVertical() const;
    bool GetRumble() const;
    bool GetToggleAB() const;
    void RestoreDefault(uint32_t flags);
    void RestoreProfileValues();
    void SaveChanges();
    void ApplyChanges(uint32_t flags);

    CControllerOptions _controllerOptions;
    int _lookSpeed = 100;  // of the camera with the stick, per cent; in the port's own settings for everybody
    int _deadZone = 50;    // of the sticks, per cent of their way
};

class CUIGameSettings {
public:
    static CUIGameSettings &Get();
    void SetGameSettings(const CGameSettings &settings);
    void SetSpectatorFlag(bool flag);
    void SetManualFlag(bool flag);
    void SetRecycleFlag(bool flag);
    void SetPrivateFlag(bool flag);
    bool GetSpectatorFlag();
    bool GetManualFlag();
    bool GetRecycleFlag();
    bool GetPrivateFlag();
    wchar *GetGameName();
    void SetGameName(const char *name);
    void SetGameName(const wchar *name);
    void SetOptimatchOption(TOptionType otype, TOptionSetting opt);
    void SetLevelName(CRC);
    TOptionSetting GetOptimatchOption(TOptionType otype);
    CRC GetLevelName();
    void SetLastMPCampaign(CRC);
    void SetLastMPLevel(CRC);
    void SetLastJoinedMPCampaign(CRC);
    void SetLastJoinedMPLevel(CRC);
    TProfileDifficulty GetMPDifficulty();
    void SetMPDifficulty(TProfileDifficulty dif);
    void ApplyChanges() const;
    void SaveChanges();
    void ResetShellVariables();
    uint32_t GetShellVariableCount();
    void AddShellVariable(CShellVariableData &data);
    void RemoveShellVariable(CRC);
    void RemoveShellVariable(CShellVariableData &data);
    void ReplaceShellVariable(CRC, CShellVariableData &);
    CShellVariableData &GetShellVariable(CRC);
    bool FindShellVariable(CRC);
    bool IsCustom();
    unsigned char *GetShellVariables();
    uint32_t GetShellVariablesSize();
    void SetShellVariables(const unsigned char *pdata);
    void SetupShellVariables();
    void SetFactionPriority(const CFactionPriority &facRef, CRC);
    CFactionPriority &GetFactionPriority();
    CRC GetFactionPriorityCRC();
    void SavePriorityChanges();
    void SetNewGame(bool flag);
    bool IsNewGame();

    CGameSettings _gameSettings;
    CShellVariable _shellVariable;
    CFactionPriority _factionPriority;
    CRC _factionPriorityCRC;
    bool _bNewGame;
};

extern CUIGlobals globals;
extern CUIAudioSettings g_UIAudioSettings;

}  // namespace fswth
