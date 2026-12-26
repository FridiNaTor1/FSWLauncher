#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroWideStr.h"
#include "fswth/runtime/xbox_types.h"

namespace fswth {

enum TProfileDifficulty : int {
    eEasy, eHard, eIron,
};

struct XCALCSIG_SIGNATURE {
    unsigned char Signature[20];
};

struct PhysicalIDToTexture {
    uint32_t _PhysicalID;
    CRC _pTextureName;
    CRC _pTextureFile;
};

struct CAudioOptions {
    CAudioOptions();
    ~CAudioOptions() = default;

    float _soundVolume;
    float _musicVolume;
    float _voiceVolume;
    float _moviesVolume;
    bool _bUseSpeakers;
    bool _bProfanity;
};

struct CVideoOptions {
    CVideoOptions();
    ~CVideoOptions() = default;

    uint32_t _gamma;
    uint32_t _width;
    uint32_t _height;
    uint32_t _lTextureDetail;
    uint32_t _lCharacterDetail;
    uint32_t _lParticleDetail;
    bool _bDynamicShadows;
    bool _bBloom;
    bool _bDynamicLights;
    bool _bWindowedMode;
    bool _bSubtitles;
    bool _bGore;
};

struct KeyRemap {
    KeyRemap(const KeyRemap &) = default;
    KeyRemap(CRC, CRC);
    KeyRemap();
    KeyRemap &operator=(const KeyRemap &) = default;

    CRC _RemapTag;
    unsigned short _kbdigitalID;
    unsigned short _digitalID;
    unsigned char _deviceIndex;
};

struct CReplay {
    wchar _name[261];
    CRC _levelName;
    TProfileDifficulty _difficulty;
};

struct KeyScanIndexTable {
    char *pName;
    uint32_t ScanCode;
};

struct CGameSettings {
    CGameSettings(const CGameSettings &) = default;
    CGameSettings();
    ~CGameSettings() = default;
    CGameSettings &operator=(const CGameSettings &) = default;

    wchar _gameName[32];
    bool _allowSpectators;
    bool _allowManualSlotSelection;
    bool _automaticallyRecycle;
    bool _bOnlyPrivate;
    TOptionSetting _optiMatchOptions[7];
    CRC _level;
    CRC _lastMPCampaign;
    CRC _lastMPLevel;
    CRC _lastJoinedMPCampaign;
    CRC _lastJoinedMPLevel;
    CRC _lastSPCampaign;
    CRC _lastSPLevel;
    TProfileDifficulty _mpDifficulty;
};

struct CScore {
    CScore(const CScore &) = default;
    CScore();
    ~CScore();
    CScore &operator=(const CScore &) = default;

    CRC _campaignName;
    CRC _levelName;
    TProfileDifficulty _difficulty;
    uint32_t _noofPlays;
    float _avgPerformance;
    short _feats[32];
    CRC _ribbons[8];
    uint32_t _ribbonCount;
    _SYSTEMTIME _time;
};

struct CControllerOptions {
    CControllerOptions(bool bLeftHanded, bool bMouse);
    CControllerOptions();
    ~CControllerOptions() = default;
    const KeyRemap *FindKeymap(CRC) const;

    bool _bInvertCameraHorizontal;
    bool _bInvertCameraVertical;
    bool _bRumble;
    bool _bToggleAB;
};

struct COptions {
    COptions();
    ~COptions() = default;

    CVideoOptions _videoptions;
    CAudioOptions _audiooptions;
    CControllerOptions _controllerOptions;
};

class CProfile {
public:
    CProfile(const CProfile &) = default;
    CProfile();
    ~CProfile();
    void SetName(ZeroWideStrT<17> &name);
    void SetDifficulty(TProfileDifficulty difficulty);
    void SetAllChaptersDone();
    void SetChapterDone(unsigned int chapterdone);
    void UnlockBonus(unsigned int bonus);
    void UnlockAllBonus();
    void SetCurrentOptions(const COptions &inOpt);
    const ZeroWideStrT<17> &GetName() const;
    TProfileDifficulty GetDifficulty();
    int GetChaptersDone();
    int GetUnlockedBonusCount();
    bool IsChapterUnlocked(unsigned int chapter);
    unsigned int GetUnlockedBonusMask();
    const COptions &GetCurrentOptions() const;
    void SetLastSPCampaign(CRC);
    void SetLastSPLevel(CRC);
    void SetLastMPCampaign(CRC);
    void SetLastMPLevel(CRC);
    void SetLastJoinedMPCampaign(CRC);
    void SetLastJoinedMPLevel(CRC);
    CRC GetLastSPCampaign() const;
    CRC GetLastSPLevel() const;
    CRC GetLastMPCampaign() const;
    CRC GetLastMPLevel() const;
    CRC GetLastJoinedMPCampaign() const;
    CRC GetLastJoinedMPLevel() const;
    void SetMPDifficulty(TProfileDifficulty);
    TProfileDifficulty GetMPDifficulty();
    const CGameSettings &GetGameSettings() const;
    void SetGameSettings(const CGameSettings &);
    int GetSaveCount();
    const char *GetSaveName(int index);
    bool IsSaveMultiplayer(const char *name);
    bool IsSaveMultiplayer(int index);
    void AddSave(const char *name);
    void RemoveSave(const char *name);
    int GetReplacementSaveCount();
    const char *GetReplacementSaveName(int index);
    void AddReplacementSave(const char *name);
    void RemoveReplacementSave(const char *name);
    int GetReplayCount() const;
    const CReplay &GetReplay(uint32_t index) const;
    void AddReplay(const wchar *name, CRC, TProfileDifficulty);
    void RemoveReplay(const wchar *name);
    bool ReplayExists(const wchar *name) const;
    CRC GetLevelNameFromReplayName(const wchar *name) const;
    TProfileDifficulty GetDifficultyFromReplayName(const wchar *name) const;
    const wchar *GetReplayName(uint32_t index) const;
    CProfile &operator=(const CProfile &) = default;

    XCALCSIG_SIGNATURE _signature;
    ZeroWideStrT<17> _name;
    TProfileDifficulty _difficulty;
    uint32_t _missionsFinished;
    unsigned int _unlockedBonuses;
    COptions _options;
    CGameSettings _gameSettings;
    int _SaveCount;
    char _SaveName[12][261];
    bool _SaveMultiplayer[12];
    int _ReplacementSaveCount;
    char _ReplacementSaveName[12][261];
    uint32_t _ReplayCount;
    CReplay _replays[8];
};

int GetLParamKeyName(int32_t lParam, char *pString, int nSize);

extern const uint32_t g_BasicRemapTagNamesCount;
extern const uint32_t g_AdvancedRemapTagNamesCount;
extern const uint32_t g_OrdersRemapTagNamesCount;
extern const uint32_t g_MOUSEPhIDToTextureTblCount;
extern const uint32_t g_PADPhIDToTextureTblCount;
extern bool g_defaultProfanity;
extern bool g_defaultGore;
extern char *g_BasicRemapTagNames[14];
extern char *g_AdvancedRemapTagNames[2];
extern char *g_OrdersRemapTagNames[7];
extern KeyScanIndexTable g_UnknowKeys[13];
extern uint32_t g_UknownKeyCount;
extern bool g_defaultSubTitles;
extern PhysicalIDToTexture g_MOUSEPhIDToTextureTbl[3];
extern PhysicalIDToTexture g_PADPhIDToTextureTbl[16];
inline CRC CRC_DEFAULT_SPCAMPAIGN("campaigns.fsw2");
inline CRC g_defaultSPCampaign("campaigns.fsw2");
inline CRC g_defaultSPLevel("levels.PR");
inline CRC g_defaultMPCampaign("campaigns.MO_MP");
inline CRC g_defaultMPLevel("campaigns.MO_MP");

}  // namespace fswth
