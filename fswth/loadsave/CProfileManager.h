#pragma once
#include <string>
#include <vector>

#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroWideStr.h"
#include "fswth/loadsave/CProfile.h"
#include "fswth/runtime/files.h"
#include "fswth/runtime/xbox_types.h"

namespace fswth {

inline constexpr unsigned int PROFILE_VERSION = 28;

struct CGlobalOptions {
    CGlobalOptions(const CGlobalOptions &) = default;
    CGlobalOptions();
    ~CGlobalOptions() = default;
    CGlobalOptions &operator=(const CGlobalOptions &) = default;

    XCALCSIG_SIGNATURE _signature;
    unsigned int _profileVersion;
    ZeroWideStrT<17> _selectedProfileName;
};

// A file that was not whole when its profile was read, and got another name; or `what` says that one can't be read now
struct LeftOutFile {
    ZeroWideStrT<17> profile;
    CRC what;  // the text that names it to the player
    ZeroWideStrT<64> name;
};

struct CLevelInfo {
    CRC _levelName;
    _SYSTEMTIME _time;
    int _avgPerformance;
    TProfileDifficulty _difficulty;
};

struct CFactionPriority {
    CRC _factionName;
    uint32_t _slotCount;
    CRC _slotCRC[4];
};

struct CSlotPriority {
    CRC _levelNameCRC;
    uint32_t _factionCount;
    CFactionPriority _factions[8];
};

class CProfileManager {
public:
    static CProfileManager &Get();
    static void Init();
    bool SetUp(bool bJustCreated);
    static void Cleanup();
    bool DefaultProfileExists();
    void EnumerateProfiles();
    void LoadCurrentProfile(uint32_t index);
    bool LoadProfile(const ZeroWideStr &name, CProfile &profile, bool &bChanged);
    void DeleteGlobalSettings();
    void CreateGlobalSettings();
    void SaveGlobalSettings();
    void CreateDefaultProfile();
    static wchar *GetNewProfileName();
    TProfileDifficulty GetNewDifficulty();
    void SetNewDifficulty(TProfileDifficulty diff);
    bool CreateNewProfile();
    bool ProfileExists(const ZeroWideStrT<17> &name);
    bool ProfileExists();
    void AddNewProfile(bool force);
    // Ours, for the player whose profile can't be read now: a new one in memory alone, until another is chosen or made
    void PlayWithoutSaving();
    bool SavesProfile();  // what happens to the current one is written
    void DeleteSelectedProfile();
    void DeleteProfile(const ZeroWideStrT<17> &name);
    void CleanProfileDirectory();
    bool SaveSelectedProfile();  // false: the disk is full
    void SetSelectedProfile(const wchar *name);
    void SetSelectedProfile(unsigned int index);
    bool IsProfileDefault();
    unsigned int GetProfileCount();
    const ZeroWideStrT<17> &GetCurrentProfileName();
    const CProfile &GetCurrentProfile();
    const wchar *GetProfileName(unsigned int index);
    unsigned int GetChaptersDone();
    bool IsChapterUnlocked(CRC);
    bool IsChapterUnlocked(unsigned int index);
    TProfileDifficulty GetCurrentDifficulty();
    unsigned int GetUnlockedBonusCount();
    unsigned int GetUnlockedBonusMask();
    const COptions &GetCurrentOptions() const;
    const CVideoOptions &GetVideoOptions() const;
    const CAudioOptions &GetAudioOptions() const;
    const CControllerOptions &GetControllerOptions() const;
    const CGameSettings &GetGameSettings() const;
    bool IsCurrentProfileDefault();
    bool IsHorizCameraInverted();
    bool IsVerticalCameraInverted();
    bool IsRumbleEnabled();
    bool HasSave(CRC, bool &);
    bool HasSave(CRC);
    bool HasSave();
    bool HasCoopSave();
    void SetAllChaptersDone();
    void SetChapterDone(CRC);
    void SetChapterDone(unsigned int chapterIndex);
    void SetCurrentDifficulty(TProfileDifficulty diff);
    void SetCurrentOptions(const COptions &inOpt);
    void SetVideoOptions(const CVideoOptions &inOpt);
    void SetAudioOptions(const CAudioOptions &inOpt);
    void SetControllerOptions(const CControllerOptions &inOpt);
    void SetGameSettings(const CGameSettings &inSettings, bool save);
    void UnlockBonus(unsigned int bonus);
    void UnlockAllBonus();
    void LoadCurrentPriorities();
    bool UpdateCurrentScores();
    bool SaveCurrentPriorities();
    void AddPriorityForCurrentLevel();
    CFactionPriority &GetFactionPriority(CRC);
    void SetFactionPriority(const CFactionPriority &facRef);
    void LoadScores(CRC, bool bOther = false);  // bOther: the score at hand is another profile's
    bool SaveCurrentScores();
    CScore &GetCurrentScore();
    void UpdateCampaignScore(CScore &levelScore);
    CScore &GetCurrentCampaignScore();
    void SetAddNewProfileFlag(bool flag);
    bool GetAddNewProfileFlag();
    void SetChangedDifficultyFlag(bool flag);
    bool GetChangedDifficultyFlag();
    void ValidateSaves(CProfile &profile, bool &bChanged);
    bool GetSavedGame(CBitStream *pOData);
    bool SaveSavedGame(CBitStream *pData);
    bool DeleteSavedGame();
    // Ours: the bytes of a campaign's saved game; those it is known to have if it can't be read again
    fsw::FileRead ReadSave(const char *szSaveName, std::vector<unsigned char> &data);
    static void ForgetSave();
    fsw::FileRead ReadReplacementSave(CBitStream *pOData);
    bool GetReplacementSave(CBitStream *pOData);
    bool SaveReplacementSave(CBitStream *pData);
    bool GetPrioritySave(CBitStream *pOData, const CProfile &profile);
    bool SavePrioritySave(CBitStream *pData, const CProfile &profile);
    bool GetScoreSave(CBitStream *pOData, const CProfile &profile);
    bool SaveScoreSave(CBitStream *pData, const CProfile &profile);
    bool SaveStream(CBitStream *pData, const char *szSaveName, const CProfile &profile);
    bool SaveStream(CBitStream *pOData, const wchar *szSaveName, const CProfile &profile);
    bool GetStream(CBitStream *pOData, const char *szSaveName, const CProfile &profile);
    static std::vector<unsigned char> Pack(CBitStream *pData);
    // Ours: a file that can't be read now is something else than none or a damaged one. It keeps its name and its place in the
    // profile, and nothing is written over it. Missing here: there is none, or a damaged one.
    fsw::FileRead ReadStream(CBitStream *pOData, const char *szSaveName, const CProfile &profile);
    static fsw::FileRead ReadProfile(const wchar *name, const char *file, CProfile &profile);
    files::Found Look(const char *szSaveName);  // a file of the current profile
    static bool Decode(const std::vector<unsigned char> &data, CProfile &profile);  // false: not whole
    static void Sign(CProfile &profile);
    static std::vector<std::string> GetFiles(const CProfile &profile);  // all but the profile itself; not each has to be there
    static std::vector<LeftOutFile> GetLeftOut();  // of the current profile, until the player was told
    static void ForgetLeftOut();
    static bool IsSigned(const std::vector<unsigned char> &data);
    static bool Unpack(const std::vector<unsigned char> &data, CBitStream *pOData);
    bool GetStream(CBitStream *pOData, const wchar *szSaveName, const CProfile &profile);
    bool DeleteProfileFile(const char *szSaveName, const CProfile &profile);
    bool DeleteProfileFile(const wchar *szSaveName, const CProfile &profile);
    bool SaveSavedSuccessfully();
    // While a level loads: asks the Vita's card for all a save in the mission will want to know (files::KeepsKnown)
    void LookAhead();
    // Whether a save that was written behind the game's back (files::Behind) could not be written
    bool HandleLateFailure();
    bool SaveSavingDone();
    void SetSaveSavedSuccessfully(bool);
    void SetSaveSavingDone(bool);
    bool GetProfileExcessFlag();
    void SaveInitialProfile();
    bool InitialProfileSame();
    void RevertProfile();
    void SetLastPlayedL(CRC, CRC, bool);
    void SetLastSPCampaign(CRC, bool);
    void SetLastSPLevel(CRC, bool);
    void SetLastMPCampaign(CRC, bool);
    void SetLastMPLevel(CRC, bool);
    void SetLastJoinedMPCampaign(CRC, bool);
    void SetLastJoinedMPLevel(CRC, bool);
    CRC GetLastSPCampaign() const;
    CRC GetLastSPLevel() const;
    CRC GetLastMPCampaign() const;
    CRC GetLastMPLevel() const;
    CRC GetLastJoinedMPCampaign() const;
    CRC GetLastJoinedMPLevel() const;
    void SetMPDifficulty(TProfileDifficulty dif);
    TProfileDifficulty GetMPDifficulty();
    bool SaveWhenDefault() const;
    const float *GetScore(CRC);
    static XCALCSIG_SIGNATURE CalcSignature(void *buffer, uint32_t size);
    bool IsGlobalSettingsCorrupt();
    bool IsProfileCorrupt();
    unsigned int GetSelectedProfileIndex() const;
    void SetProfileToBeDeleted(const ZeroWideStr &str);
    const ZeroWideStrT<17> &GetProfileToBeDeleted() const;
    bool SaveReplay(CBitStream *data, const ZeroWideStrT<64> &name);
    bool DeleteReplay(const ZeroWideStrT<64> &name);
    bool GetReplay(CBitStream *data, const ZeroWideStrT<64> &name);
    bool GetReplaySave(CBitStream *data, const ZeroWideStrT<64> &name);
    bool ReplayExists(const ZeroWideStrT<64> &name);
    CRC GetLevelNameFromReplayName(const ZeroWideStrT<64> &name);
    TProfileDifficulty GetDifficultyFromReplayName(const ZeroWideStrT<64> &name);
    int GetReplayCount();
    bool IsJustCreated();
    void SetJustCreated(bool);
    void UpdateLevelInfoList();
    void CleanLevelInfo();
    CLevelInfo *GetLevelInfo(CRC);
    CProfileManager(const CProfileManager &) = default;
    CProfileManager();
    ~CProfileManager();
    void SortProfiles();
    bool SaveExists();
    void TakeNewProfile();
    bool JoinPriorities();
    CProfileManager &operator=(const CProfileManager &) = default;

    CProfile _newProfile;
    ZeroWideStrT<17> _profiles[17];
    unsigned int _profileCount;
    CProfile _currentProfile;
    bool _bCurrentProfileCorrupt;
    bool _bGlobalSettings;
    bool _bGlobalSettingsCorrupt;
    CGlobalOptions _globalOptions;
    bool _bAddNewProfileFlag;
    bool _bChangedDifficultyFlag;
    bool _bProfileVersionMismatch;
    bool _bSavingDone;
    bool _bSavedSuccessfully;
    CSlotPriority _slotpriorities[40];
    uint32_t _slotpriorityCount;
    CScore _currentScore;
    CScore _campaignScore;
    bool _saveDefault;
    ZeroWideStrT<17> _profileToBeDeleted;
    bool _bextraProfilesFound;
    ZeroWideStrT<17> _intialProfile;
    bool _bJustCreated;
    ZeroList<CLevelInfo *> _levelInfo;
    // Ours: what couldn't be read, so that what stands here for it is not all there is
    bool _bGlobalSettingsUnread, _bPrioritiesUnread, _bScoreUnread;
    bool _bCurrentProfileUnread;  // the reason of _bCurrentProfileCorrupt
    ZeroWideStrT<17> _unreadProfile;
    bool _bUnsaved;  // PlayWithoutSaving
    static CProfileManager *_pProfileManager;
    static wchar _newProfileName[17];
};

extern ZeroWideStrT<17> g_DefaultProfile;

}  // namespace fswth
