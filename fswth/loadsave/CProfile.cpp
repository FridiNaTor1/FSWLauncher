#include "fswth/loadsave/CProfile.h"

#include <cstring>

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroWideStr.h"
#include "fswth/network/CNetManager.h"
#include "fswth/runtime/unported.h"
#include "fswth/ui/manager/CBonusManager.h"

namespace fswth {

const uint32_t g_BasicRemapTagNamesCount = 14;
const uint32_t g_AdvancedRemapTagNamesCount = 2;
const uint32_t g_OrdersRemapTagNamesCount = 7;
const uint32_t g_MOUSEPhIDToTextureTblCount = 3;
const uint32_t g_PADPhIDToTextureTblCount = 16;
static const wchar g_szdefaultProfileName[4] = u"FSW";
bool g_defaultProfanity = true;
bool g_defaultGore = true;
char *g_BasicRemapTagNames[14] = {const_cast<char *>("eAction2"), const_cast<char *>("eAction3"),
        const_cast<char *>("eCancel"), const_cast<char *>("eFireSector"), const_cast<char *>("ePrecisionFire"),
        const_cast<char *>("eSwitchTeams"), const_cast<char *>("eTLSelect"), const_cast<char *>("eARSelect"),
        const_cast<char *>("eGSelect"), const_cast<char *>("eRSelect"), const_cast<char *>("eTeamSelect"),
        const_cast<char *>("eReports"), const_cast<char *>("eZoom"), const_cast<char *>("ePause")};
char *g_AdvancedRemapTagNames[2] = {const_cast<char *>("eMoveCursor"), const_cast<char *>("eReloadMenu")};
char *g_OrdersRemapTagNames[7] = {const_cast<char *>("eFragGrenade"), const_cast<char *>("eSmokeGrenade"),
        const_cast<char *>("eTakeCover"), const_cast<char *>("eSetFallback"), const_cast<char *>("eFallback"),
        const_cast<char *>("eHotMove"), const_cast<char *>("eInteract")};
KeyScanIndexTable g_UnknowKeys[13] = {{const_cast<char *>("Home"), 199}, {const_cast<char *>("Up"), 200},
        {const_cast<char *>("PgUp"), 201}, {const_cast<char *>("Left"), 203}, {const_cast<char *>("Right"), 205},
        {const_cast<char *>("End"), 207}, {const_cast<char *>("Down"), 208}, {const_cast<char *>("PgDown"), 209},
        {const_cast<char *>("Insert"), 210}, {const_cast<char *>("Ctrl Right"), 157},
        {const_cast<char *>("Num Enter"), 156}, {const_cast<char *>("Num /"), 181}, {const_cast<char *>("Pause"),
        197}};
uint32_t g_UknownKeyCount = 13;
bool g_defaultSubTitles;
static CRC g_AnyLevelCRC;
PhysicalIDToTexture g_MOUSEPhIDToTextureTbl[3];
PhysicalIDToTexture g_PADPhIDToTextureTbl[16];

// The files hold them as they are
static_assert(sizeof(CProfile) == 0x2a2c && sizeof(CScore) == 0x88);

static int FindName(const char (&names)[12][261], int count, const char *name) {
    for (int i = 0; i < count; i++)
        if (!str::CompareNoCase(names[i], name))
            return i;
    return -1;
}

static int FindReplay(const CProfile &profile, const wchar *name) {
    for (uint32_t i = 0; i < profile._ReplayCount; i++)
        if (!str::CompareNoCase(profile._replays[i]._name, name))
            return i;
    return -1;
}

CGameSettings::CGameSettings()
    : _gameName(), _allowSpectators(false), _allowManualSlotSelection(false), _automaticallyRecycle(true),
      _bOnlyPrivate(false), _optiMatchOptions(), _level(g_AnyLevelCRC), _lastMPCampaign(g_defaultMPCampaign),
      _lastMPLevel(g_defaultMPLevel), _lastJoinedMPCampaign(g_AnyLevelCRC), _lastJoinedMPLevel(g_AnyLevelCRC),
      _lastSPCampaign(g_defaultSPCampaign), _lastSPLevel(g_defaultSPLevel), _mpDifficulty(eEasy) {
    str::Copy(_gameName, u"FSW", 32);
}

CScore::CScore()
    : _campaignName(-1), _levelName(-1), _difficulty(eEasy), _noofPlays(0), _avgPerformance(0.0f), _feats(), _ribbons(),
      _ribbonCount(0), _time() {}

CProfile::CProfile()
    : _signature(), _difficulty(eEasy), _missionsFinished(0), _unlockedBonuses(0), _SaveCount(0), _SaveName(),
      _SaveMultiplayer(), _ReplacementSaveCount(0), _ReplacementSaveName(), _ReplayCount(0), _replays() {
    _name.Set(g_szdefaultProfileName);
}

void CProfile::SetName(ZeroWideStrT<17> &name) {
    _name = name;
}

void CProfile::SetDifficulty(TProfileDifficulty difficulty) {
    _difficulty = difficulty;
}

void CProfile::SetAllChaptersDone() {
    _missionsFinished = 0xffffffff;
}

void CProfile::SetChapterDone(unsigned int chapterdone) {
    _missionsFinished |= 1u << (chapterdone & 31);
}

void CProfile::UnlockBonus(unsigned int bonus) {
    if (bonus == 0xffffffff)
        _unlockedBonuses = 0xffffffff;
    else
        _unlockedBonuses |= 1u << (bonus & 31);
}

void CProfile::SetCurrentOptions(const COptions &inOpt) {
    _options = inOpt;
}

const ZeroWideStrT<17> &CProfile::GetName() const {
    return _name;
}

TProfileDifficulty CProfile::GetDifficulty() {
    return _difficulty;
}

int CProfile::GetChaptersDone() {
    int done = 0;
    while (done < 16 && _missionsFinished & 1u << done)
        done++;
    return done;
}

int CProfile::GetUnlockedBonusCount() {
    return CBonusManager::Get().GetNumUnlockedBonuses();
}

bool CProfile::IsChapterUnlocked(unsigned int chapter) {
    return _missionsFinished & 1u << ((chapter - 1) & 31);
}

const COptions &CProfile::GetCurrentOptions() const {
    return _options;
}

const char *CProfile::GetSaveName(int index) {
    return _SaveName[index];
}

bool CProfile::IsSaveMultiplayer(int index) {
    return _SaveMultiplayer[index];
}

bool CProfile::IsSaveMultiplayer(const char *name) {
    const int index = FindName(_SaveName, _SaveCount, name);
    return index >= 0 && _SaveMultiplayer[index];
}

void CProfile::AddSave(const char *name) {
    int index = FindName(_SaveName, _SaveCount, name);
    if (index < 0) {
        if (_SaveCount == 12)  // the original writes behind the list
            return;
        index = _SaveCount++;
        std::memset(_SaveName[index], 0, sizeof _SaveName[index]);
        str::Copy(_SaveName[index], name, 261);
    }
    const MULTIPLAYER_GAME_STATE state = CNetManager::Get()._state;
    _SaveMultiplayer[index] = state == MULTIPLAYER_GAME_STATE_NET_TIME_SYNC || state == MULTIPLAYER_GAME_STATE_IN_GAME ||
            state == MULTIPLAYER_GAME_STATE_IN_LOBBY;
}

void CProfile::RemoveSave(const char *name) {
    const int index = FindName(_SaveName, _SaveCount, name);
    if (index < 0)
        return;
    _SaveCount--;
    for (int i = index; i < _SaveCount; i++) {
        std::memcpy(_SaveName[i], _SaveName[i + 1], sizeof _SaveName[i]);
        _SaveMultiplayer[i] = _SaveMultiplayer[i + 1];
    }
}

void CProfile::RemoveReplacementSave(const char *name) {
    const int index = FindName(_ReplacementSaveName, _ReplacementSaveCount, name);
    if (index < 0)
        return;
    _ReplacementSaveCount--;
    for (int i = index; i < _ReplacementSaveCount; i++)
        std::memcpy(_ReplacementSaveName[i], _ReplacementSaveName[i + 1], sizeof _ReplacementSaveName[i]);
}

const char *CProfile::GetReplacementSaveName(int index) {
    return _ReplacementSaveName[index];
}

void CProfile::AddReplacementSave(const char *name) {
    if (FindName(_ReplacementSaveName, _ReplacementSaveCount, name) >= 0 || _ReplacementSaveCount == 12)
        return;
    char(&entry)[261] = _ReplacementSaveName[_ReplacementSaveCount++];
    std::memset(entry, 0, sizeof entry);
    str::Copy(entry, name, 261);
}

const CReplay &CProfile::GetReplay(uint32_t index) const {
    return _replays[index];
}

void CProfile::AddReplay(const wchar *name, CRC levelCRC, TProfileDifficulty difficulty) {
    int index = FindReplay(*this, name);
    if (index < 0) {
        if (_ReplayCount >= 8)
            return;
        index = _ReplayCount++;
        _replays[index] = CReplay();
        str::Copy(_replays[index]._name, name, 261);
    }
    _replays[index]._levelName = levelCRC;
    _replays[index]._difficulty = difficulty;
}

const wchar *CProfile::GetReplayName(uint32_t index) const {
    return _replays[index]._name;
}

void CProfile::RemoveReplay(const wchar *name) {
    const int index = FindReplay(*this, name);
    if (index < 0)
        return;
    _ReplayCount--;
    for (uint32_t i = index; i < _ReplayCount; i++)
        _replays[i] = _replays[i + 1];
}

CRC CProfile::GetLevelNameFromReplayName(const wchar *name) const {
    const int index = FindReplay(*this, name);
    return index < 0 ? CRC() : _replays[index]._levelName;
}

TProfileDifficulty CProfile::GetDifficultyFromReplayName(const wchar *name) const {
    const int index = FindReplay(*this, name);
    return index < 0 ? eEasy : _replays[index]._difficulty;
}

bool CProfile::ReplayExists(const wchar *name) const {
    return FindReplay(*this, name) >= 0;
}

int GetLParamKeyName(int32_t lParam, char *pString, int nSize) {
    return 0;
}

CControllerOptions::CControllerOptions() {
    _bInvertCameraHorizontal = false;
    _bInvertCameraVertical = false;
    _bRumble = true;
    _bToggleAB = true;
}

CControllerOptions::CControllerOptions(bool bLeftHanded, bool bMouse) {
    _bInvertCameraHorizontal = false;
    _bInvertCameraVertical = false;
    _bRumble = true;
    _bToggleAB = true;
}

const KeyRemap *CControllerOptions::FindKeymap(CRC) const {
    return nullptr;
}

CScore::~CScore() {}

CProfile::~CProfile() {}

void CProfile::UnlockAllBonus() {
    _unlockedBonuses = 0xffffffff;
}

unsigned int CProfile::GetUnlockedBonusMask() {
    return _unlockedBonuses;
}

void CProfile::SetLastSPCampaign(CRC name) {
    _gameSettings._lastSPCampaign = name;
}

void CProfile::SetLastSPLevel(CRC name) {
    _gameSettings._lastSPLevel = name;
}

void CProfile::SetLastMPCampaign(CRC name) {
    _gameSettings._lastMPCampaign = name;
}

void CProfile::SetLastMPLevel(CRC name) {
    _gameSettings._lastMPLevel = name;
}

void CProfile::SetLastJoinedMPCampaign(CRC name) {
    _gameSettings._lastJoinedMPCampaign = name;
}

void CProfile::SetLastJoinedMPLevel(CRC name) {
    _gameSettings._lastJoinedMPLevel = name;
}

CRC CProfile::GetLastSPCampaign() const {
    return _gameSettings._lastSPCampaign;
}

CRC CProfile::GetLastSPLevel() const {
    return _gameSettings._lastSPLevel;
}

CRC CProfile::GetLastMPCampaign() const {
    return _gameSettings._lastMPCampaign;
}

CRC CProfile::GetLastMPLevel() const {
    return _gameSettings._lastMPLevel;
}

CRC CProfile::GetLastJoinedMPCampaign() const {
    return _gameSettings._lastJoinedMPCampaign;
}

CRC CProfile::GetLastJoinedMPLevel() const {
    return _gameSettings._lastJoinedMPLevel;
}

void CProfile::SetMPDifficulty(TProfileDifficulty difficulty) {
    _gameSettings._mpDifficulty = difficulty;
}

TProfileDifficulty CProfile::GetMPDifficulty() {
    return _gameSettings._mpDifficulty;
}

const CGameSettings &CProfile::GetGameSettings() const {
    return _gameSettings;  // inlined
}

void CProfile::SetGameSettings(const CGameSettings &value) {
    _gameSettings = value;  // inlined
}

int CProfile::GetSaveCount() {
    return _SaveCount;  // inlined
}

int CProfile::GetReplacementSaveCount() {
    return _ReplacementSaveCount;  // inlined
}

int CProfile::GetReplayCount() const {
    return _ReplayCount;
}

CAudioOptions::CAudioOptions()
    : _soundVolume(1.0f), _musicVolume(1.0f), _voiceVolume(1.0f), _moviesVolume(1.0f), _bUseSpeakers(false),
      _bProfanity(g_defaultProfanity) {}

CVideoOptions::CVideoOptions()
    : _gamma(250), _width(1024), _height(768), _lTextureDetail(2), _lCharacterDetail(2), _lParticleDetail(2),
      _bDynamicShadows(true), _bBloom(true), _bDynamicLights(true), _bWindowedMode(false),
      _bSubtitles(g_defaultSubTitles), _bGore(g_defaultGore) {}

KeyRemap::KeyRemap(CRC, CRC) {
    UNPORTED("KeyRemap::KeyRemap");  // inlined
}

KeyRemap::KeyRemap() {
    UNPORTED("KeyRemap::KeyRemap");  // inlined
}

COptions::COptions() {}

}  // namespace fswth
