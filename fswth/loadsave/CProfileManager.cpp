#include "fswth/loadsave/CProfileManager.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <iterator>
#include <string>
#include <vector>

#include "engine/platform/fs_util.h"
#include "engine/platform/log.h"
#include "engine/platform/whole_file.h"
#include "fswth/input/InputSysRumble.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroWideStr.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/CDiskSpaceManager.h"
#include "fswth/loadsave/CProfile.h"
#include "fswth/loadsave/CReplaySaveManager.h"
#include "fswth/loadsave/coop_save.h"
#include "fswth/main/Constants.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CLoadSaveManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetState.h"
#include "fswth/runtime/files.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/saves.h"
#include "fswth/script/feats/CFeat.h"
#include "fswth/ui/manager/CBonusManager.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/ui/menusystem/CShellHandler.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

using fsw::FileRead;

static const wchar g_szGlobalProfileSettings[17] = u"Profile-Settings";
static const char g_szProfile[8] = "Profile";
static const char g_szPriority[9] = "Priority";
static const char g_szScore[6] = "Score";
ZeroWideStrT<17> g_DefaultProfile(u"Default");
wchar CProfileManager::_newProfileName[17];
CProfileManager *CProfileManager::_pProfileManager;

static_assert(sizeof(CGlobalOptions) == 0x3c);

static constexpr char SETTINGS_FILE[] = "Profile-Settings";
static constexpr uint32_t PROFILE_BLOCKS = 0x185, SAVE_SIZE = 320000;

static FileRead ReadFile(const wchar *saveGame, const char *name, std::vector<unsigned char> &data) {
    return files::Load((saves::Folder(saveGame) + name).c_str(), data);
}

static bool WriteFile(const wchar *saveGame, const char *name, const void *data, size_t size) {
    const unsigned char *bytes = static_cast<const unsigned char *>(data);
    return files::Write((saves::Folder(saveGame) + name).c_str(), std::vector<unsigned char>(bytes, bytes + size));
}

// The names of replays are typed or the level's; what one byte cannot hold becomes its code
static std::string NarrowName(const wchar *name) {
    const std::string folder = saves::Folder(name);
    return folder.substr(3, folder.size() - 4);
}

static ZeroWideStrT<64> ReplaySaveName(const wchar *replay) {
    ZeroWideStrT<64> name(replay);
    str::Append(&name._buf[0], u"_S", 64);
    return name;
}

// Ours: a saved game as it was last read or written in this run. A mission reads it on the page, at the end of its loading
// and after a defeat: when the disk doesn't give it again it is taken from here, else the mission would begin at its start
// and its first checkpoint would take the place of the save.
static struct {
    std::string file;
    std::vector<unsigned char> data;
} g_KnownSave;

static constexpr char PROFILE_BEFORE[] = "Profile.before";  // as it was before it was last written
static constexpr CRC UNREAD_PART("ui.port.unread.part");
static std::vector<LeftOutFile> g_LeftOut;

// A file that isn't whole gets another name: it stays for whoever can still use it, and the game writes a new one. One that
// isn't there at all, as after a crash between two writes, is nothing to tell about.
static void SetAside(const CProfile &profile, const std::string &file, CRC what, const wchar *name = u"") {
    const std::string folder = saves::Folder(profile._name._buf);
    if (!files::Exists((folder + file).c_str()))
        return;
    std::string aside = file + ".damaged";
    for (int i = 2; files::Exists((folder + aside).c_str()); i++)
        aside = file + ".damaged" + std::to_string(i);
    std::error_code ec;
    std::filesystem::rename(files::Resolve((folder + file).c_str()), files::Resolve((folder + aside).c_str()), ec);
    g_LeftOut.push_back({profile._name, what, ZeroWideStrT<64>(name)});
}

static std::string SaveName(CRC campaign) {
    if (coop_save::IsActive())
        return coop_save::GetFileName(campaign);
    return CCampaignManager::_pCampaignManager->GetCampaign(campaign)._Data->_Campaign.saveName;
}

static std::string SaveName() {
    return SaveName(CSettings::Get()._currentCampaign);
}

bool CProfileManager::SavesProfile() {
    return !_bUnsaved && (_saveDefault || !IsProfileDefault());
}

static int LevelIndex(CRC level) {
    const CCampaign &campaign = CCampaignManager::_pCampaignManager->GetCampaign(CRC_DEFAULT_SPCAMPAIGN);
    for (int i = 0; i < campaign._LevelCount; i++)
        if (campaign._Levels[i].displayName == level)
            return i;
    return 0;
}

static CFactionPriority *FindPriority(CProfileManager &profiles, CRC faction) {
    for (uint32_t i = 0; i < profiles._slotpriorityCount; i++) {
        CSlotPriority &level = profiles._slotpriorities[i];
        if (level._levelNameCRC == CSettings::Get()._currentLevel)
            for (uint32_t j = 0; j < level._factionCount; j++)
                if (level._factions[j]._factionName == faction)
                    return &level._factions[j];
    }
    return nullptr;
}

static FileRead ReadScores(CProfileManager &profiles, std::vector<CScore> &scores) {
    CBitStream stream(SAVE_SIZE);
    const FileRead read = profiles.ReadStream(&stream, g_szScore, profiles._currentProfile);
    if (read == FileRead::Whole) {
        const uint32_t count = stream.ReadI32();
        for (uint32_t i = 0; i < count && stream.TellByte() + sizeof(CScore) <= stream.GetByteSize(); i++) {
            CScore score;
            stream.ReadData(&score, sizeof score);
            scores.push_back(score);
        }
    }
    return read;
}

static void AddRibbon(CScore &score, CRC ribbon) {
    CRC *const end = score._ribbons + score._ribbonCount;
    if (ribbon != 0 && score._ribbonCount < 8 && std::find(score._ribbons, end, ribbon) == end)
        score._ribbons[score._ribbonCount++] = ribbon;
}

// Ours: to a mission's line of the scores comes what was played while they couldn't be read
static void Join(CScore &score, const CScore &since) {
    if (!since._noofPlays)
        return;
    const float before = static_cast<float>(score._noofPlays), after = static_cast<float>(since._noofPlays);
    score._avgPerformance = (before * score._avgPerformance + after * since._avgPerformance) / (before + after);
    score._noofPlays += since._noofPlays;
    score._difficulty = since._difficulty;
    score._time = since._time;
    for (int i = 0; i < 32; i++)
        score._feats[i] = static_cast<short>(score._feats[i] + since._feats[i]);
    score._ribbonCount = std::min<uint32_t>(score._ribbonCount, 8);
    for (uint32_t i = 0; i < std::min<uint32_t>(since._ribbonCount, 8); i++)
        AddRibbon(score, since._ribbons[i]);
}

static _SYSTEMTIME LocalTime() {
    const std::time_t now = std::time(nullptr);
    std::tm tm = {};
#ifdef _WIN32
    localtime_s(&tm, &now);
#else
    localtime_r(&now, &tm);
#endif
    const auto word = [](int value) { return static_cast<unsigned short>(value); };
    return {word(tm.tm_year + 1900), word(tm.tm_mon + 1), word(tm.tm_wday), word(tm.tm_mday), word(tm.tm_hour),
            word(tm.tm_min), word(tm.tm_sec), 0};
}

CProfileManager &CProfileManager::Get() {
    return *_pProfileManager;
}

void CProfileManager::Init() {
    Cleanup();
    _pProfileManager = new CProfileManager();
    CReplaySaveManager::Init();
}

bool CProfileManager::SetUp(bool bJustCreated) {
    EnumerateProfiles();
    if (_bProfileVersionMismatch) {
        CleanProfileDirectory();
        _bGlobalSettingsCorrupt = false;
        CreateGlobalSettings();
        CreateDefaultProfile();
        _globalOptions._selectedProfileName = g_DefaultProfile;
        SaveGlobalSettings();
    }
    if (_bGlobalSettingsCorrupt)
        return false;
    uint32_t shortby;
    if ((!_bGlobalSettings || !DefaultProfileExists()) && !CDiskSpaceManager().HasSpace(PROFILE_BLOCKS, shortby))
        return false;
    if (!_bGlobalSettings) {
        CreateGlobalSettings();
        _bJustCreated = true;
    }
    if (DefaultProfileExists() || _bUnsaved) {  // (a new one would take the place of the one that is played without saving)
        _bJustCreated = bJustCreated;
        return true;
    }
    CreateDefaultProfile();
    if (_profileCount == 1) {
        _globalOptions._selectedProfileName = g_DefaultProfile;
        SaveGlobalSettings();
    }
    SortProfiles();
    return true;
}

void CProfileManager::Cleanup() {
    CReplaySaveManager::Cleanup();
    delete _pProfileManager;
    _pProfileManager = nullptr;
}

bool CProfileManager::DefaultProfileExists() {
    return ProfileExists(g_DefaultProfile);
}

void CProfileManager::DeleteGlobalSettings() {
    saves::SetAside(g_szGlobalProfileSettings, "damaged");  // ours: the original deletes them
}

void CProfileManager::CreateGlobalSettings() {
    _globalOptions._profileVersion = PROFILE_VERSION;
    SaveGlobalSettings();
    _bGlobalSettings = true;
}

void CProfileManager::SaveGlobalSettings() {
    // Ours: settings that couldn't be read say which profile was the last; only another one that was chosen since goes there
    std::vector<unsigned char> data;
    if (_bGlobalSettingsUnread && (IsProfileDefault() || ReadFile(g_szGlobalProfileSettings, SETTINGS_FILE, data) == FileRead::Failed))
        return;
    _bGlobalSettingsUnread = false;
    // the original puts the picture of the dashboard's save list next to it
    CGlobalOptions &options = _globalOptions;
    options._signature = CalcSignature(&options._profileVersion, sizeof options - sizeof options._signature);
    WriteFile(g_szGlobalProfileSettings, SETTINGS_FILE, &options, sizeof options);
}

wchar *CProfileManager::GetNewProfileName() {
    return _newProfileName;
}

TProfileDifficulty CProfileManager::GetNewDifficulty() {
    return _newProfile._difficulty;
}

void CProfileManager::SetNewDifficulty(TProfileDifficulty diff) {
    _newProfile._difficulty = diff;
}

void CProfileManager::CreateDefaultProfile() {
    if (_profileCount == 17)
        return;
    CreateNewProfile();
    str::Copy(_newProfileName, g_DefaultProfile.GetString(), 17);
    _newProfile._name = g_DefaultProfile;
    AddNewProfile(true);
}

bool CProfileManager::CreateNewProfile() {
    if (_profileCount == 17)
        return false;
    _newProfile = CProfile();
    str::Copy(_newProfileName, _newProfile._name.GetString(), 17);
    return true;
}

bool CProfileManager::ProfileExists() {
    _newProfile._name.Set(_newProfileName);
    // Ours: the list lacks one whose folder couldn't be found
    const std::string folder = saves::Folder(_newProfile._name._buf);
    return ProfileExists(_newProfile._name) || files::Look((folder + g_szProfile).c_str()) != files::Found::No ||
           files::Look((folder + PROFILE_BEFORE).c_str()) != files::Found::No;
}

bool CProfileManager::ProfileExists(const ZeroWideStrT<17> &name) {
    for (unsigned int i = 0; i < _profileCount; i++)
        if (!str::CompareNoCase(name.GetString(), _profiles[i].GetString()))
            return true;
    return false;
}

static void ApplyOptions(const CProfile &profile) {
    const COptions options = profile._options;
    CUIAudioSettings::Get().SetAudioOptions(options._audiooptions);
    CUIVideoSettings::Get().SetVideoOptions(options._videoptions);
    local_players::ForEach([&] {
        CUIControllerSettings &controller = CUIControllerSettings::Get();
        if (!local_players::Current())
            controller._controllerOptions = options._controllerOptions;
        g_InputSysRumbleManager->_bRumbleEnabled = controller._controllerOptions._bRumble;
    });
    CUIGameSettings::Get()._gameSettings = profile._gameSettings;
}

void CProfileManager::AddNewProfile(bool force) {
    if (!force && ProfileExists())
        return;
    _profiles[_profileCount++] = _newProfile._name;
    TakeNewProfile();
    _globalOptions._selectedProfileName = _newProfile._name;
    SaveSelectedProfile();
    SaveGlobalSettings();
}

void CProfileManager::TakeNewProfile() {
    ForgetSave();
    _bUnsaved = _bPrioritiesUnread = _bScoreUnread = false;
    _currentProfile = _newProfile;
    CSettings &settings = CSettings::Get();
    settings.SetCurrentCampaign(_currentProfile._gameSettings._lastSPCampaign);
    settings.SetCurrentLevel(_currentProfile._gameSettings._lastSPLevel);
    globals._SelectedlevelName = _currentProfile._gameSettings._lastSPLevel;
    _currentScore = CScore();
    _currentScore._campaignName = _currentProfile._gameSettings._lastSPCampaign;
    _currentScore._levelName = _currentProfile._gameSettings._lastSPLevel;
    _campaignScore = CScore();
    _slotpriorityCount = 0;
}

void CProfileManager::PlayWithoutSaving() {
    _newProfile = CProfile();
    _newProfile._name = g_DefaultProfile;
    TakeNewProfile();
    _bUnsaved = true;
    _bCurrentProfileCorrupt = _bCurrentProfileUnread = false;
    ApplyOptions(_currentProfile);
}

void CProfileManager::DeleteSelectedProfile() {
    saves::Delete(_profiles[GetSelectedProfileIndex()]._buf);
    EnumerateProfiles();
}

void CProfileManager::DeleteProfile(const ZeroWideStrT<17> &name) {
    const bool isDefault = !str::CompareNoCase(name.GetString(), g_DefaultProfile.GetString());
    saves::Delete(name._buf);
    if (isDefault)
        CreateDefaultProfile();
    EnumerateProfiles();
    if (!ProfileExists(_currentProfile._name))
        SetSelectedProfile(u"Default");
}

void CProfileManager::CleanProfileDirectory() {
    // Ours: they get another name; the original deletes them
    for (const std::u16string &name : saves::List())
        saves::SetAside(name.c_str(), "old");
    _profileCount = 0;
    _bGlobalSettings = false;
}

bool CProfileManager::SaveSelectedProfile() {
    if (!SavesProfile())
        return true;
    const files::Together together;
    Sign(_currentProfile);
    const wchar *const name = _currentProfile._name._buf;
    std::vector<unsigned char> data;
    CProfile before;
    if (ReadFile(name, g_szProfile, data) == FileRead::Whole && Decode(data, before) &&
            std::memcmp(&before._signature, &_currentProfile._signature, sizeof before._signature))
        WriteFile(name, PROFILE_BEFORE, data.data(), data.size());  // not the copy: the signature is over the bytes between its members too
    const bool saved = WriteFile(name, g_szProfile, &_currentProfile, sizeof _currentProfile);
    SaveCurrentPriorities();
    SaveCurrentScores();
    return saved;
}

void CProfileManager::SetSelectedProfile(unsigned int index) {
    if (index >= _profileCount)
        return;
    const CProfile before = _currentProfile;
    const unsigned int selectedBefore = GetSelectedProfileIndex();
    _bCurrentProfileCorrupt = false;
    LoadCurrentProfile(index);
    if (_bCurrentProfileCorrupt) {
        _currentProfile = before;
        _globalOptions._selectedProfileName = _profiles[selectedBefore];
    } else {
        _globalOptions._selectedProfileName = _profiles[index];
        SaveSelectedProfile();
        SaveGlobalSettings();
    }
    ApplyOptions(_currentProfile);
}

void CProfileManager::SetSelectedProfile(const wchar *name) {
    for (unsigned int i = 0; i < _profileCount; i++)
        if (!str::CompareNoCase(_profiles[i].GetString(), name)) {
            SetSelectedProfile(i);
            return;
        }
}

bool CProfileManager::IsProfileDefault() {
    return !str::CompareNoCase(_globalOptions._selectedProfileName.GetString(), g_DefaultProfile.GetString());
}

unsigned int CProfileManager::GetProfileCount() {
    return _profileCount;
}

const wchar *CProfileManager::GetProfileName(unsigned int index) {
    return index < _profileCount ? _profiles[index]._buf : _newProfile._name._buf;
}

const ZeroWideStrT<17> &CProfileManager::GetCurrentProfileName() {
    static const ZeroWideStrT<17> invalid(u"Invalid");
    return _profileCount ? _currentProfile._name : invalid;
}

const CProfile &CProfileManager::GetCurrentProfile() {
    return _currentProfile;
}

unsigned int CProfileManager::GetChaptersDone() {
    return _profileCount ? _currentProfile.GetChaptersDone() : 0;
}

bool CProfileManager::IsChapterUnlocked(unsigned int index) {
    if (CSettings::Get()._currentCampaign != CRC_DEFAULT_SPCAMPAIGN)
        return true;
    return _profileCount && _currentProfile.IsChapterUnlocked(index);
}

bool CProfileManager::IsChapterUnlocked(CRC chapterCRC) {
    if (CSettings::Get()._currentCampaign == CRC_DEFAULT_SPCAMPAIGN)
        IsChapterUnlocked(LevelIndex(chapterCRC));  // the original does not use the answer
    return true;
}

TProfileDifficulty CProfileManager::GetCurrentDifficulty() {
    if (CCampaignManager::_pCampaignManager->IsVSMultiplayer())
        return eHard;
    return _profileCount ? _currentProfile._difficulty : eEasy;
}

unsigned int CProfileManager::GetUnlockedBonusCount() {
    return _profileCount ? CBonusManager::Get().GetNumUnlockedBonuses() : 0;
}

const COptions &CProfileManager::GetCurrentOptions() const {
    return _currentProfile._options;
}

const CVideoOptions &CProfileManager::GetVideoOptions() const {
    return _currentProfile._options._videoptions;
}

const CAudioOptions &CProfileManager::GetAudioOptions() const {
    return _currentProfile._options._audiooptions;
}

const CControllerOptions &CProfileManager::GetControllerOptions() const {
    return _currentProfile._options._controllerOptions;
}

const CGameSettings &CProfileManager::GetGameSettings() const {
    return _currentProfile._gameSettings;
}

bool CProfileManager::IsCurrentProfileDefault() {
    return !str::CompareNoCase(_currentProfile._name.GetString(), g_DefaultProfile.GetString());
}

bool CProfileManager::HasSave() {
    return HasSave(CSettings::Get()._currentCampaign);
}

bool CProfileManager::HasSave(CRC campaignName) {
    bool coop;
    return HasSave(campaignName, coop);
}

bool CProfileManager::HasSave(CRC campaignName, bool &bCoop) {
    if (coop_save::HasKept())
        return bCoop = true;
    const std::string name = SaveName(campaignName);
    const bool exists = Look(name.c_str()) != files::Found::No;  // one that can't be read now is not to be written over
    bCoop = exists && _currentProfile.IsSaveMultiplayer(name.c_str());
    return exists;
}

files::Found CProfileManager::Look(const char *szSaveName) {
    return _bUnsaved ? files::Found::No : files::Look((saves::Folder(_currentProfile._name._buf) + szSaveName).c_str());
}

bool CProfileManager::HasCoopSave() {
    bool coop;
    return HasSave(CSettings::Get()._currentCampaign, coop) && coop;
}

void CProfileManager::SetAllChaptersDone() {
    _currentProfile.SetAllChaptersDone();
    SaveSelectedProfile();
}

void CProfileManager::SetChapterDone(unsigned int chapterIndex) {
    if (!_profileCount || CSettings::Get()._currentCampaign != CRC_DEFAULT_SPCAMPAIGN)
        return;
    _currentProfile.SetChapterDone(chapterIndex);
    SaveSelectedProfile();
}

void CProfileManager::SetChapterDone(CRC levelName) {
    if (CSettings::Get()._currentCampaign == CRC_DEFAULT_SPCAMPAIGN)
        SetChapterDone(LevelIndex(levelName));
}

void CProfileManager::SetCurrentDifficulty(TProfileDifficulty diff) {
    _bChangedDifficultyFlag = true;
    if (_profileCount) {
        _currentProfile._difficulty = diff;
        SaveSelectedProfile();
    }
    switch (diff) {
    case eEasy: CRulesManager::Get()._Difficulty = DIFFICULTY_EASY; break;
    case eHard: CRulesManager::Get()._Difficulty = DIFFICULTY_HARD; break;
    case eIron: CRulesManager::Get()._Difficulty = DIFFICULTY_IRON; break;
    }
}

void CProfileManager::UnlockBonus(unsigned int bonus) {
    if (_profileCount) {
        _currentProfile.UnlockBonus(bonus);
        SaveSelectedProfile();
    }
}

void CProfileManager::UnlockAllBonus() {
    UnlockBonus(0xffffffff);
}

// How many they are, at most 40
static uint32_t ReadPriorities(CBitStream &stream, CSlotPriority *pLevels) {
    const uint32_t count = std::min<uint32_t>(stream.ReadI32(), 40);
    for (uint32_t i = 0; i < count; i++) {
        CSlotPriority &level = pLevels[i];
        level._levelNameCRC = stream.ReadCRC();
        level._factionCount = std::min<uint32_t>(stream.ReadI32(), 8);
        for (uint32_t j = 0; j < level._factionCount; j++) {
            CFactionPriority &faction = level._factions[j];
            faction._factionName = stream.ReadCRC();
            faction._slotCount = std::min<uint32_t>(stream.ReadI32(), 4);
            for (uint32_t k = 0; k < faction._slotCount; k++)
                faction._slotCRC[k] = stream.ReadCRC();
        }
    }
    return count;
}

void CProfileManager::LoadCurrentPriorities() {
    CBitStream stream(SAVE_SIZE);
    _slotpriorityCount = 0;
    const FileRead read = ReadStream(&stream, g_szPriority, _currentProfile);
    _bPrioritiesUnread = read == FileRead::Failed;
    if (read == FileRead::Whole && !_bCurrentProfileCorrupt)
        _slotpriorityCount = ReadPriorities(stream, _slotpriorities);
}

// Ours: of the levels that aren't here the file knows more, once it can be read
bool CProfileManager::JoinPriorities() {
    CBitStream stream(SAVE_SIZE);
    const FileRead read = ReadStream(&stream, g_szPriority, _currentProfile);
    if (read == FileRead::Failed)
        return false;
    _bPrioritiesUnread = false;
    std::vector<CSlotPriority> levels(40);
    levels.resize(read == FileRead::Whole ? ReadPriorities(stream, levels.data()) : 0);
    const auto end = _slotpriorities + _slotpriorityCount;
    for (const CSlotPriority &level : levels)
        if (_slotpriorityCount < 40 &&
                std::none_of(_slotpriorities, end, [&](const CSlotPriority &here) { return here._levelNameCRC == level._levelNameCRC; }))
            _slotpriorities[_slotpriorityCount++] = level;
    return true;
}

bool CProfileManager::SaveCurrentPriorities() {
    if (_bPrioritiesUnread && !JoinPriorities())
        return false;
    CBitStream stream(SAVE_SIZE);
    stream.WriteI32(_slotpriorityCount);
    for (uint32_t i = 0; i < _slotpriorityCount; i++) {
        const CSlotPriority &level = _slotpriorities[i];
        stream.WriteCRC(level._levelNameCRC);
        stream.WriteI32(level._factionCount);
        for (uint32_t j = 0; j < level._factionCount; j++) {
            const CFactionPriority &faction = level._factions[j];
            stream.WriteCRC(faction._factionName);
            stream.WriteI32(faction._slotCount);
            for (uint32_t k = 0; k < faction._slotCount; k++)
                stream.WriteCRC(faction._slotCRC[k]);
        }
    }
    return SavePrioritySave(&stream, _currentProfile);
}

void CProfileManager::AddPriorityForCurrentLevel() {
    const CSettings &settings = CSettings::Get();
    for (uint32_t i = 0; i < _slotpriorityCount; i++)
        if (_slotpriorities[i]._levelNameCRC == settings._currentLevel)
            return;
    if (_slotpriorityCount == 40)  // the original writes behind the list
        return;
    const CamLevel &level = CCampaignManager::_pCampaignManager->GetCampaign(settings._currentCampaign)
                                    .GetLevel(settings._currentLevel);
    CSlotPriority &priority = _slotpriorities[_slotpriorityCount++];
    priority = CSlotPriority();
    priority._levelNameCRC = settings._currentLevel;
    priority._factionCount = std::min(level.count, 8);
    for (uint32_t i = 0; i < priority._factionCount; i++) {
        const CamFaction &faction = level.factions[i];
        CFactionPriority &slots = priority._factions[i];
        slots._factionName = faction.name;
        for (int j = 0; j < faction.count && slots._slotCount < 4; j++)
            if (!faction.slots[j].optional)
                slots._slotCRC[slots._slotCount++] = faction.slots[j].name;
    }
}

CFactionPriority &CProfileManager::GetFactionPriority(CRC factionNameCRC) {
    AddPriorityForCurrentLevel();
    CFactionPriority *priority = FindPriority(*this, factionNameCRC);
    return priority ? *priority : _slotpriorities[0]._factions[0];
}

void CProfileManager::SetFactionPriority(const CFactionPriority &facRef) {
    if (CFactionPriority *priority = FindPriority(*this, facRef._factionName))
        *priority = facRef;
}

void CProfileManager::CleanLevelInfo() {
    _levelInfo.DeleteAll();
}

void CProfileManager::UpdateLevelInfoList() {
    CleanLevelInfo();
    std::vector<CScore> scores;
    ReadScores(*this, scores);
    for (const CScore &score : scores)
        _levelInfo.Append(new CLevelInfo{score._levelName, score._time, static_cast<int>(score._avgPerformance),
                score._difficulty});
}

CLevelInfo *CProfileManager::GetLevelInfo(CRC levelCRC) {
    for (auto it = _levelInfo.GetHead(); it.GetNode(); ++it)
        if (*it && (*it)->_levelName == levelCRC)
            return *it;
    return nullptr;
}

void CProfileManager::LoadScores(CRC levelName, bool bOther) {
    const CRC campaign = CCampaignManager::_pCampaignManager->GetCampaignFromLevel(levelName);
    _campaignScore = CScore();
    std::vector<CScore> scores;
    const bool bUnread = ReadScores(*this, scores) == FileRead::Failed;
    if (bUnread && bOther)
        _currentScore = CScore();
    for (CScore &score : scores) {
        if (score._levelName == levelName) {
            if (_bScoreUnread && _currentScore._levelName == levelName && !bOther)
                Join(score, _currentScore);
            _currentScore = score;
        }
        if (score._campaignName == campaign)
            UpdateCampaignScore(score);
    }
    if (_currentScore._levelName != levelName) {
        _currentScore = CScore();
        _currentScore._levelName = levelName;
        _currentScore._campaignName = campaign;
        UpdateCampaignScore(_currentScore);
        _bScoreUnread = bUnread;
    }
    _bScoreUnread = _bScoreUnread && bUnread;
}

bool CProfileManager::UpdateCurrentScores() {
    if (g_pShellHandler._bShellRunning)
        return false;
    CScoreManager &scores = CScoreManager::Get();
    if (scores._bDebugUsed)  // ours: such a mission counts for nothing
        return false;
    scores.ClearFeatData();
    scores.InitializeFeats();
    scores._featList.DeleteAll();
    const CScoreTarget *target = scores.FindPlayerScoreTarget(CPlayerManager::Get().GetLocalPlayer()->_playerID);
    if (!target)
        return false;
    _currentScore._time = LocalTime();
    _currentScore._difficulty = GetCurrentDifficulty();
    const float plays = static_cast<float>(_currentScore._noofPlays++);
    _currentScore._avgPerformance = (plays * _currentScore._avgPerformance +
                                            static_cast<float>(scores.GetFilteredOverallPerformance(target))) /
            static_cast<float>(_currentScore._noofPlays);
    for (int i = 0; i < 32; i++)
        _currentScore._feats[i] = static_cast<short>(_currentScore._feats[i] + target->_featList[i]);
    _currentScore._ribbonCount = std::min<uint32_t>(_currentScore._ribbonCount, 8);
    for (const CRC ribbon : scores._cRibbonTable)
        AddRibbon(_currentScore, ribbon);
    return true;
}

bool CProfileManager::SaveCurrentScores() {
    std::vector<CScore> scores;
    if (ReadScores(*this, scores) == FileRead::Failed)
        return false;  // ours: the other missions' lines are there
    const auto same = std::find_if(scores.begin(), scores.end(),
            [&](const CScore &score) { return score._levelName == _currentScore._levelName; });
    if (same != scores.end() && _bScoreUnread) {
        Join(*same, _currentScore);
        _currentScore = *same;
    } else if (same != scores.end())
        *same = _currentScore;
    else
        scores.push_back(_currentScore);
    _bScoreUnread = false;
    CBitStream stream(SAVE_SIZE);
    stream.WriteI32(static_cast<uint32_t>(scores.size()));
    for (const CScore &score : scores)
        stream.WriteData(&score, sizeof score);
    return SaveScoreSave(&stream, _currentProfile);
}

CScore &CProfileManager::GetCurrentScore() {
    GetScore(CSettings::Get()._currentLevel);
    return _currentScore;
}

void CProfileManager::UpdateCampaignScore(CScore &levelScore) {
    if (levelScore._avgPerformance == 0.0f)
        return;
    const float plays = static_cast<float>(_campaignScore._noofPlays++);
    _campaignScore._avgPerformance = (plays * _campaignScore._avgPerformance + levelScore._avgPerformance) /
            static_cast<float>(_campaignScore._noofPlays);
    for (int i = 0; i < 32; i++)
        _campaignScore._feats[i] = static_cast<short>(_campaignScore._feats[i] + levelScore._feats[i]);
    _campaignScore._ribbonCount += levelScore._ribbonCount;
}

CScore &CProfileManager::GetCurrentCampaignScore() {
    return _campaignScore;
}

void CProfileManager::SetCurrentOptions(const COptions &inOpt) {
    if (_profileCount) {
        _currentProfile._options = inOpt;
        SaveSelectedProfile();
    }
}

void CProfileManager::SetVideoOptions(const CVideoOptions &inOpt) {
    if (_profileCount) {
        _currentProfile._options._videoptions = inOpt;
        SaveSelectedProfile();
    }
}

void CProfileManager::SetAudioOptions(const CAudioOptions &inOpt) {
    if (_profileCount) {
        _currentProfile._options._audiooptions = inOpt;
        SaveSelectedProfile();
    }
}

void CProfileManager::SetControllerOptions(const CControllerOptions &inOpt) {
    if (_profileCount) {
        _currentProfile._options._controllerOptions = inOpt;
        SaveSelectedProfile();
    }
}

void CProfileManager::SetGameSettings(const CGameSettings &inSettings, bool save) {
    _currentProfile._gameSettings = inSettings;
    if (save)
        SaveSelectedProfile();
}

void CProfileManager::SetAddNewProfileFlag(bool flag) {
    _bAddNewProfileFlag = flag;
}

bool CProfileManager::GetAddNewProfileFlag() {
    return _bAddNewProfileFlag;
}

void CProfileManager::SetChangedDifficultyFlag(bool flag) {
    _bChangedDifficultyFlag = flag;
}

bool CProfileManager::GetChangedDifficultyFlag() {
    return _bChangedDifficultyFlag;
}

CProfileManager::CProfileManager()
    : _profileCount(0), _bCurrentProfileCorrupt(false), _bGlobalSettings(false), _bGlobalSettingsCorrupt(false),
      _bAddNewProfileFlag(false), _bChangedDifficultyFlag(false), _bProfileVersionMismatch(false), _bSavingDone(false),
      _bSavedSuccessfully(false), _slotpriorities(), _slotpriorityCount(0), _saveDefault(true),
      _bextraProfilesFound(false), _bJustCreated(false), _bGlobalSettingsUnread(false), _bPrioritiesUnread(false),
      _bScoreUnread(false), _bCurrentProfileUnread(false), _bUnsaved(false) {}

CProfileManager::~CProfileManager() {
    CleanLevelInfo();
}

void CProfileManager::EnumerateProfiles() {
    _profileCount = 0;
    _bextraProfilesFound = false;
    _bGlobalSettingsCorrupt = false;
    _bGlobalSettingsUnread = false;
    bool defaultFound = false;
    bool bWhole;
    std::vector<std::u16string> names = saves::List(&bWhole);
    // Ours: a list that broke off may lack these
    const auto ask = [&](const wchar *name) {
        if (!bWhole && std::none_of(names.begin(), names.end(), [&](const std::u16string &there) { return !str::CompareNoCase(there.c_str(), name); }))
            names.push_back(name);
    };
    ask(g_szGlobalProfileSettings);
    ask(g_DefaultProfile._buf);
    for (size_t i = 0; i < names.size(); i++) {
        const std::u16string name = names[i];
        // Ours: a folder whose first file was never finished is none yet
        const auto has = [&](const char *file) { return files::Look((saves::Folder(name.c_str()) + file).c_str()) != files::Found::No; };
        if (name == g_szGlobalProfileSettings ? !has(SETTINGS_FILE) : !has(g_szProfile) && !has(PROFILE_BEFORE))
            continue;
        if (name == g_szGlobalProfileSettings) {
            std::vector<unsigned char> data;
            _bGlobalSettings = false;
            const FileRead read = ReadFile(name.c_str(), SETTINGS_FILE, data);
            if (read == FileRead::Failed) {  // ours: they are there, and what was known of them stays
                _bGlobalSettings = _bGlobalSettingsUnread = true;
                _bProfileVersionMismatch = false;
                _globalOptions._profileVersion = PROFILE_VERSION;
                ask(_globalOptions._selectedProfileName._buf);
                continue;
            }
            if (read != FileRead::Whole || data.size() != sizeof _globalOptions) {
                _bGlobalSettingsCorrupt = true;
                return;
            }
            std::memcpy(static_cast<void *>(&_globalOptions), data.data(), data.size());
            const XCALCSIG_SIGNATURE signature =
                    CalcSignature(&_globalOptions._profileVersion, sizeof _globalOptions - sizeof(XCALCSIG_SIGNATURE));
            if (std::memcmp(&signature, &_globalOptions._signature, sizeof signature)) {
                _bGlobalSettingsCorrupt = true;
                return;
            }
            _bProfileVersionMismatch = _globalOptions._profileVersion != PROFILE_VERSION;
            if (_bProfileVersionMismatch)
                return;
            _bGlobalSettings = true;
            ask(_globalOptions._selectedProfileName._buf);
            continue;
        }
        const bool isDefault = !str::CompareNoCase(g_DefaultProfile.GetString(), name.c_str());
        defaultFound |= isDefault;
        // the last place is kept for the default profile
        if (_profileCount > 16 || (!defaultFound && _profileCount == 16))
            _bextraProfilesFound = true;
        else
            _profiles[_profileCount++].Set(name.c_str());
    }
    if (GetSelectedProfileIndex() >= _profileCount)
        _globalOptions._selectedProfileName = g_DefaultProfile;
    SortProfiles();
}

void CProfileManager::LoadCurrentProfile(uint32_t index) {
    CProfile profile;
    bool changed = false;
    if (!LoadProfile(_profiles[index], profile, changed) || _bCurrentProfileCorrupt)
        return;
    const bool bOther = _bUnsaved || !_currentProfile._name.CompareCaseInsensitive(profile._name._buf);
    if (bOther)
        ForgetSave();
    _bUnsaved = false;
    _currentProfile = profile;
    CSettings &settings = CSettings::Get();
    settings.SetCurrentCampaign(_currentProfile._gameSettings._lastSPCampaign);
    settings.SetCurrentLevel(_currentProfile._gameSettings._lastSPLevel);
    globals._SelectedlevelName = _currentProfile._gameSettings._lastSPLevel;
    LoadCurrentPriorities();
    LoadScores(_currentProfile._gameSettings._lastSPLevel, bOther);
    if (changed)
        SaveSelectedProfile();
}

FileRead CProfileManager::ReadProfile(const wchar *name, const char *file, CProfile &profile) {
    std::vector<unsigned char> data;
    const FileRead read = ReadFile(name, file, data);
    return read == FileRead::Whole && !Decode(data, profile) ? FileRead::Missing : read;
}

bool CProfileManager::Decode(const std::vector<unsigned char> &data, CProfile &profile) {
    if (data.size() != sizeof profile)
        return false;
    CProfile read;
    std::memcpy(static_cast<void *>(&read), data.data(), data.size());
    const XCALCSIG_SIGNATURE signature = CalcSignature(&read._name, sizeof read - sizeof signature);
    if (std::memcmp(&signature, &read._signature, sizeof signature))
        return false;
    profile = read;
    return true;
}

void CProfileManager::Sign(CProfile &profile) {
    profile._signature = CalcSignature(&profile._name, sizeof profile - sizeof(XCALCSIG_SIGNATURE));
}

std::vector<std::string> CProfileManager::GetFiles(const CProfile &profile) {
    std::vector<std::string> names = {g_szPriority, g_szScore};
    for (int i = 0; i < profile._SaveCount; i++)
        names.push_back(profile._SaveName[i]);
    for (int i = 0; i < profile._ReplacementSaveCount; i++)
        names.push_back(profile._ReplacementSaveName[i]);
    for (uint32_t i = 0; i < profile._ReplayCount; i++) {
        const ZeroWideStrT<64> name(profile._replays[i]._name);
        names.push_back(NarrowName(name._buf));
        names.push_back(NarrowName(ReplaySaveName(name._buf)._buf));
    }
    return names;
}

bool CProfileManager::LoadProfile(const ZeroWideStr &name, CProfile &profile, bool &bChanged) {
    FileRead read = ReadProfile(name._buf, g_szProfile, profile);
    _bCurrentProfileUnread = false;
    if (read != FileRead::Whole) {
        if (read == FileRead::Missing)  // one that can't be read now is the newer one: the one before would be written over it
            read = ReadProfile(name._buf, PROFILE_BEFORE, profile);
        if (read != FileRead::Whole) {
            _bCurrentProfileCorrupt = true;
            _bCurrentProfileUnread = read == FileRead::Failed;
            _unreadProfile.Set(name._buf);
            return false;
        }
        SetAside(profile, g_szProfile, "ui.port.leftout.profile");
        bChanged = true;
    }
    ValidateSaves(profile, bChanged);
    return true;
}

void CProfileManager::SortProfiles() {
    for (unsigned int i = 1; i < _profileCount; i++)
        if (!str::CompareNoCase(_profiles[i].GetString(), g_DefaultProfile.GetString()))
            std::swap(_profiles[0], _profiles[i]);
}

static bool IsOfCurrentProfile(const LeftOutFile &file) {
    return !str::CompareNoCase(file.profile.GetString(), CProfileManager::Get()._currentProfile._name.GetString());
}

std::vector<LeftOutFile> CProfileManager::GetLeftOut() {
    std::vector<LeftOutFile> files;
    std::copy_if(g_LeftOut.begin(), g_LeftOut.end(), std::back_inserter(files), IsOfCurrentProfile);
    return files;
}

void CProfileManager::ForgetLeftOut() {
    std::erase_if(g_LeftOut, IsOfCurrentProfile);
}

// Ours: a file of the profile that isn't whole is left out. In the original one of them costs the whole profile, and a
// replay longer than a save's 320,000 bytes is one of them. It also deletes the games saved in co-op here, as its campaign
// only goes on with one player; ours stay. So does what can't be read now: it may be whole the next time.
void CProfileManager::ValidateSaves(CProfile &profile, bool &bChanged) {
    bool bUnread = false;
    const auto start = std::chrono::steady_clock::now();
    const auto isLost = [&](const std::string &file) {
        if (bUnread && std::chrono::steady_clock::now() - start > std::chrono::seconds(3))
            return false;  // the disk doesn't answer: each question takes seconds
        std::vector<unsigned char> data;
        const FileRead read = ReadFile(profile._name._buf, file.c_str(), data);
        bUnread |= read == FileRead::Failed;
        return read == FileRead::Missing || (read == FileRead::Whole && !IsSigned(data));
    };
    if (isLost(g_szPriority))
        SetAside(profile, g_szPriority, "ui.port.leftout.priority");
    if (isLost(g_szScore))
        SetAside(profile, g_szScore, "ui.port.leftout.score");
    for (int i = 0; i < profile._SaveCount;) {
        const std::string file = profile._SaveName[i];
        if (!isLost(file)) {
            i++;
            continue;
        }
        SetAside(profile, file, file.ends_with("_C") ? "ui.port.leftout.coopsave" : "ui.port.leftout.save");
        profile.RemoveSave(file.c_str());
        bChanged = true;
    }
    for (int i = 0; i < profile._ReplacementSaveCount;) {
        const std::string file = profile._ReplacementSaveName[i];
        if (!isLost(file)) {
            i++;
            continue;
        }
        SetAside(profile, file, "ui.port.leftout.replacements");
        profile.RemoveReplacementSave(file.c_str());
        bChanged = true;
    }
    for (uint32_t i = 0; i < profile._ReplayCount;) {
        const ZeroWideStrT<64> name(profile._replays[i]._name);
        const std::string file = NarrowName(name._buf), save = NarrowName(ReplaySaveName(name._buf)._buf);
        const bool bLost = isLost(file);
        // (not each replay begins with a save)
        if (!bLost && (files::Look((saves::Folder(profile._name._buf) + save).c_str()) == files::Found::No || !isLost(save))) {
            i++;
            continue;
        }
        SetAside(profile, bLost ? file : save, "ui.port.leftout.replay", name._buf);
        profile.RemoveReplay(name._buf);
        bChanged = true;
    }
    std::erase_if(g_LeftOut, [&](const LeftOutFile &file) { return file.what == UNREAD_PART && profile._name.CompareCaseInsensitive(file.profile._buf); });
    if (bUnread)
        g_LeftOut.insert(g_LeftOut.begin(), LeftOutFile{profile._name, UNREAD_PART, {}});
}

// For the message when a save or a replay can't be loaded
static bool IsWhole(FileRead read) {
    CLoadSaveManager::s_Last = read == FileRead::Failed ? CLoadSaveManager::UNREADABLE : CLoadSaveManager::DAMAGED;
    return read == FileRead::Whole;
}

bool CProfileManager::GetSavedGame(CBitStream *pOData) {
    if (coop_save::HasKept())
        return IsWhole(FileRead::Whole) && Unpack(coop_save::GetKept(), pOData);
    std::vector<unsigned char> data;
    return IsWhole(ReadSave(SaveName().c_str(), data)) && Unpack(data, pOData);
}

FileRead CProfileManager::ReadSave(const char *szSaveName, std::vector<unsigned char> &data) {
    if (_bUnsaved)
        return FileRead::Missing;
    const std::string file = saves::Folder(_currentProfile._name._buf) + szSaveName;
    const FileRead read = files::Load(file.c_str(), data);
    if (read == FileRead::Whole) {
        g_KnownSave.file = file;
        g_KnownSave.data = data;
    } else if (read == FileRead::Failed && g_KnownSave.file == file) {
        data = g_KnownSave.data;
        return FileRead::Whole;
    }
    return read;
}

void CProfileManager::ForgetSave() {
    g_KnownSave = {};
}

bool CProfileManager::SaveSavedGame(CBitStream *pData) {
    const files::Together together;
    _bSavedSuccessfully = false;
    _bSavingDone = false;
    if (_bUnsaved && coop_save::IsActive() && CNetState::Get()._bNetworking)
        coop_save::SetKept(Pack(pData));  // the others go on from it in this session
    if (!SavesProfile())
        return !_bUnsaved;
    _bSavedSuccessfully = SaveStream(pData, SaveName().c_str(), _currentProfile);
    if (_bSavedSuccessfully) {
        g_KnownSave.file = saves::Folder(_currentProfile._name._buf) + SaveName();
        g_KnownSave.data.assign(pData->_pBuffer, pData->_pBuffer + ((pData->TellBit() + 7) >> 3));
        coop_save::SetKept({});
        _currentProfile.AddSave(SaveName().c_str());
        _bSavedSuccessfully = SaveSelectedProfile();
    }
    _bSavingDone = true;
    return _bSavedSuccessfully;
}

void CProfileManager::LookAhead() {
    if (!files::KeepsKnown() || !SavesProfile())
        return;
    const std::string folder = saves::Folder(_currentProfile._name._buf);
    std::vector<unsigned char> data;
    for (const char *file : {g_szProfile, PROFILE_BEFORE, g_szPriority, g_szScore})
        if (files::Exists((folder + file).c_str()))
            files::Read((folder + file).c_str(), data);
    files::Exists((folder + SaveName()).c_str());
}

bool CProfileManager::HandleLateFailure() {
    std::filesystem::path file;
    std::vector<unsigned char> data;
    if (!files::TakeFailure(file, data))
        return false;
    fsw::log::print("not written: %s", fsw::pathToUtf8(file.filename()).c_str());
    _bSavedSuccessfully = false;
    const std::string name = SaveName();
    if (fsw::pathToUtf8(file.filename()) != name || data.empty())  // the profile, or a newer save is on its way
        return true;
    if (Look(name.c_str()) == files::Found::No)
        _currentProfile.RemoveSave(name.c_str());
    if (coop_save::IsActive() && CNetState::Get()._bNetworking)
        coop_save::SetKept(std::move(data));  // to go on from it in this session
    return true;
}

bool CProfileManager::DeleteSavedGame() {
    const std::string name = SaveName();
    if (!HasSave() || !DeleteProfileFile(name.c_str(), _currentProfile))
        return false;
    _currentProfile.RemoveSave(name.c_str());
    SaveSelectedProfile();
    return true;
}

FileRead CProfileManager::ReadReplacementSave(CBitStream *pOData) {
    return ReadStream(pOData, (SaveName() + "_R").c_str(), _currentProfile);
}

bool CProfileManager::GetReplacementSave(CBitStream *pOData) {
    return ReadReplacementSave(pOData) == FileRead::Whole;
}

bool CProfileManager::SaveReplacementSave(CBitStream *pData) {
    const files::Together together;
    _bSavedSuccessfully = false;
    _bSavingDone = false;
    if (!SavesProfile())
        return true;
    const std::string name = SaveName() + "_R";
    _bSavedSuccessfully = SaveStream(pData, name.c_str(), _currentProfile);
    if (_bSavedSuccessfully) {
        _currentProfile.AddReplacementSave(name.c_str());
        SaveSelectedProfile();
    }
    _bSavingDone = true;
    return _bSavedSuccessfully;
}

bool CProfileManager::GetPrioritySave(CBitStream *pOData, const CProfile &profile) {
    return GetStream(pOData, g_szPriority, profile);
}

bool CProfileManager::SavePrioritySave(CBitStream *pData, const CProfile &profile) {
    _bSavedSuccessfully = false;
    _bSavingDone = false;
    if (_bUnsaved || (!_saveDefault && !str::CompareNoCase(profile._name.GetString(), g_DefaultProfile.GetString())))
        return true;
    _bSavedSuccessfully = SaveStream(pData, g_szPriority, profile);
    _bSavingDone = true;
    return _bSavedSuccessfully;
}

bool CProfileManager::GetScoreSave(CBitStream *pOData, const CProfile &profile) {
    return GetStream(pOData, g_szScore, profile);
}

bool CProfileManager::SaveScoreSave(CBitStream *pData, const CProfile &profile) {
    _bSavedSuccessfully = false;
    _bSavingDone = false;
    if (_bUnsaved || (!_saveDefault && !str::CompareNoCase(profile._name.GetString(), g_DefaultProfile.GetString())))
        return true;
    _bSavedSuccessfully = SaveStream(pData, g_szScore, profile);
    _bSavingDone = true;
    return _bSavedSuccessfully;
}

bool CProfileManager::SaveStream(CBitStream *pOData, const wchar *szSaveName, const CProfile &profile) {
    return SaveStream(pOData, NarrowName(szSaveName).c_str(), profile);
}

bool CProfileManager::SaveStream(CBitStream *pData, const char *szSaveName, const CProfile &profile) {
    if (!pData || !files::Write((saves::Folder(profile._name._buf) + szSaveName).c_str(), Pack(pData)))
        return false;
    _bSavingDone = true;
    _bSavedSuccessfully = true;
    return true;
}

// What was written to the stream and its signature
std::vector<unsigned char> CProfileManager::Pack(CBitStream *pData) {
    const XCALCSIG_SIGNATURE signature = CalcSignature(pData->_pBuffer, (pData->TellBit() + 7) >> 3);
    for (const unsigned char byte : signature.Signature)
        pData->WriteBits(byte, 8);
    return {pData->_pBuffer, pData->_pBuffer + ((pData->TellBit() + 7) >> 3)};
}

bool CProfileManager::GetStream(CBitStream *pOData, const wchar *szSaveName, const CProfile &profile) {
    return GetStream(pOData, NarrowName(szSaveName).c_str(), profile);
}

bool CProfileManager::GetStream(CBitStream *pOData, const char *szSaveName, const CProfile &profile) {
    return ReadStream(pOData, szSaveName, profile) == FileRead::Whole;
}

FileRead CProfileManager::ReadStream(CBitStream *pOData, const char *szSaveName, const CProfile &profile) {
    std::vector<unsigned char> data;
    const FileRead read = _bUnsaved ? FileRead::Missing : ReadFile(profile._name._buf, szSaveName, data);
    return read == FileRead::Whole && !Unpack(data, pOData) ? FileRead::Missing : read;
}

// A file's data and its signature
bool CProfileManager::IsSigned(const std::vector<unsigned char> &data) {
    if (data.size() <= sizeof(XCALCSIG_SIGNATURE))
        return false;
    const size_t size = data.size() - sizeof(XCALCSIG_SIGNATURE);
    const XCALCSIG_SIGNATURE signature = CalcSignature(const_cast<unsigned char *>(data.data()), static_cast<uint32_t>(size));
    return !std::memcmp(&signature, data.data() + size, sizeof signature);
}

// The stream stands at the start of the data then. The save a replay starts with fills it to the last byte.
bool CProfileManager::Unpack(const std::vector<unsigned char> &data, CBitStream *pOData) {
    if (!pOData || !IsSigned(data) || data.size() - sizeof(XCALCSIG_SIGNATURE) > pOData->GetByteSize())
        return false;
    std::memcpy(pOData->_pBuffer, data.data(), data.size() - sizeof(XCALCSIG_SIGNATURE));
    return pOData->SeekBit(0);
}

bool CProfileManager::DeleteProfileFile(const wchar *szSaveName, const CProfile &profile) {
    return DeleteProfileFile(NarrowName(szSaveName).c_str(), profile);
}

bool CProfileManager::DeleteProfileFile(const char *szSaveName, const CProfile &profile) {
    const std::string file = saves::Folder(profile._name._buf) + szSaveName;
    if (file == g_KnownSave.file)
        ForgetSave();
    return files::Remove(file.c_str());
}

void CProfileManager::SetLastPlayedL(CRC cCRC, CRC lCRC, bool save) {
    const MULTIPLAYER_GAME_STATE state = CNetManager::Get()._state;
    if (state == MULTIPLAYER_GAME_STATE_IN_GAME || state == MULTIPLAYER_GAME_STATE_IN_LOBBY ||
            state == MULTIPLAYER_GAME_STATE_NET_TIME_SYNC) {
        SetLastMPCampaign(cCRC, false);
        SetLastMPLevel(lCRC, save);
    } else if (!CCampaignManager::_pCampaignManager->GetCampaign(CSettings::Get()._currentCampaign)._bMultiplayer) {
        SetLastSPCampaign(cCRC, false);
        SetLastSPLevel(lCRC, save);
    }
}

void CProfileManager::SetLastSPCampaign(CRC name, bool save) {
    if (!_profileCount)
        return;
    _currentProfile._gameSettings._lastSPCampaign = name;
    if (save)
        SaveSelectedProfile();
}

void CProfileManager::SetLastSPLevel(CRC name, bool save) {
    if (!_profileCount)
        return;
    _currentProfile._gameSettings._lastSPLevel = name;
    if (save)
        SaveSelectedProfile();
}

void CProfileManager::SetLastMPCampaign(CRC name, bool save) {
    if (!_profileCount)
        return;
    _currentProfile._gameSettings._lastMPCampaign = name;
    if (save)
        SaveSelectedProfile();
}

void CProfileManager::SetLastMPLevel(CRC name, bool save) {
    if (!_profileCount)
        return;
    _currentProfile._gameSettings._lastMPLevel = name;
    if (save)
        SaveSelectedProfile();
}

void CProfileManager::SetLastJoinedMPCampaign(CRC name, bool save) {
    if (!_profileCount)
        return;
    _currentProfile._gameSettings._lastJoinedMPCampaign = name;
    if (save)
        SaveSelectedProfile();
}

void CProfileManager::SetLastJoinedMPLevel(CRC name, bool save) {
    if (!_profileCount)
        return;
    _currentProfile._gameSettings._lastJoinedMPLevel = name;
    if (save)
        SaveSelectedProfile();
}

CRC CProfileManager::GetLastSPCampaign() const {
    if (!_profileCount)
        return CRC();
    const CRC &campaign = _currentProfile._gameSettings._lastSPCampaign;
    if (!CCampaignManager::_pCampaignManager->CampaignExists(campaign)) {
        _pProfileManager->SetLastSPCampaign(g_defaultSPCampaign, false);
        _pProfileManager->SetLastSPLevel(g_defaultSPLevel, true);
    }
    return campaign;
}

CRC CProfileManager::GetLastSPLevel() const {
    return _profileCount ? _currentProfile._gameSettings._lastSPLevel : CRC();
}

CRC CProfileManager::GetLastMPCampaign() const {
    if (!_profileCount)
        return CRC();
    const CRC &campaign = _currentProfile._gameSettings._lastMPCampaign;
    if (!CCampaignManager::_pCampaignManager->CampaignExists(campaign)) {
        _pProfileManager->SetLastMPCampaign(g_defaultMPCampaign, false);
        _pProfileManager->SetLastMPLevel(g_defaultMPLevel, true);
    }
    return campaign;
}

CRC CProfileManager::GetLastMPLevel() const {
    return _profileCount ? _currentProfile._gameSettings._lastMPLevel : CRC();
}

CRC CProfileManager::GetLastJoinedMPCampaign() const {
    if (!_profileCount)
        return CRC();
    const CRC &campaign = _currentProfile._gameSettings._lastJoinedMPCampaign;
    if (campaign != CRC_ANYLEVEL && !CCampaignManager::_pCampaignManager->CampaignExists(campaign)) {
        _pProfileManager->SetLastJoinedMPCampaign(g_defaultMPCampaign, false);
        _pProfileManager->SetLastJoinedMPLevel(g_defaultMPLevel, true);
    }
    return campaign;
}

CRC CProfileManager::GetLastJoinedMPLevel() const {
    return _profileCount ? _currentProfile._gameSettings._lastJoinedMPLevel : CRC();
}

void CProfileManager::SetMPDifficulty(TProfileDifficulty dif) {
    if (_profileCount)
        _currentProfile._gameSettings._mpDifficulty = dif;
}

TProfileDifficulty CProfileManager::GetMPDifficulty() {
    return _profileCount ? _currentProfile._gameSettings._mpDifficulty : eEasy;
}

const float *CProfileManager::GetScore(CRC levelName) {
    if (_currentScore._levelName != levelName)
        LoadScores(levelName);
    return &_currentScore._avgPerformance;
}

void CProfileManager::SaveInitialProfile() {
    _intialProfile = GetCurrentProfileName();
}

bool CProfileManager::InitialProfileSame() {
    return !str::CompareNoCase(_intialProfile.GetString(), GetCurrentProfileName().GetString());
}

void CProfileManager::RevertProfile() {
    SetSelectedProfile(_intialProfile._buf);
}

XCALCSIG_SIGNATURE CProfileManager::CalcSignature(void *buffer, uint32_t size) {
    // The console signs with a key of the title; here it finds broken files
    XCALCSIG_SIGNATURE signature;
    const unsigned char *data = static_cast<const unsigned char *>(buffer);
    for (uint32_t i = 0; i < sizeof signature.Signature; i += 4) {
        uint32_t hash = 0x811c9dc5 + i;
        for (uint32_t j = 0; j < size; j++)
            hash = (hash ^ data[j]) * 0x01000193;
        std::memcpy(signature.Signature + i, &hash, 4);
    }
    return signature;
}

unsigned int CProfileManager::GetSelectedProfileIndex() const {
    for (unsigned int i = 0; i < _profileCount; i++)
        if (!str::CompareNoCase(_profiles[i].GetString(), _globalOptions._selectedProfileName.GetString()))
            return i;
    return 0;
}

bool CProfileManager::SaveReplay(CBitStream *data, const ZeroWideStrT<64> &name) {
    const files::Together together;
    _bSavedSuccessfully = false;
    _bSavingDone = false;
    if (!SavesProfile())
        return true;
    // Ours: it is two files, so while they are written over those of an older one, the profile has none of that name.
    if (ReplayExists(name)) {
        _currentProfile.RemoveReplay(name._buf);
        SaveSelectedProfile();
    }
    _bSavedSuccessfully = SaveStream(data, name._buf, _currentProfile);
    if (_bSavedSuccessfully) {
        // the saved game the replay starts from
        const ZeroWideStrT<64> save = ReplaySaveName(name._buf);
        DeleteProfileFile(save._buf, _currentProfile);
        std::vector<unsigned char> start;
        if (files::Read(g_szReplayFileName, start)) {
            CBitStream stream(static_cast<uint32_t>(start.size() + sizeof(XCALCSIG_SIGNATURE)));
            stream.WriteData(start.data(), static_cast<uint32_t>(start.size()));
            _bSavedSuccessfully = SaveStream(&stream, save._buf, _currentProfile);
            if (!_bSavedSuccessfully) {
                DeleteProfileFile(name._buf, _currentProfile);
                DeleteProfileFile(save._buf, _currentProfile);
            }
        }
    }
    if (_bSavedSuccessfully) {
        _currentProfile.AddReplay(name._buf, CSettings::Get()._currentLevel,
                static_cast<TProfileDifficulty>(CRulesManager::Get()._Difficulty));
        _bSavedSuccessfully = SaveSelectedProfile();
    }
    _bSavingDone = true;
    return _bSavedSuccessfully;
}

bool CProfileManager::DeleteReplay(const ZeroWideStrT<64> &name) {
    if (DeleteProfileFile(name._buf, _currentProfile)) {
        _currentProfile.RemoveReplay(name._buf);
        SaveSelectedProfile();
    }
    return true;
}

bool CProfileManager::GetReplay(CBitStream *data, const ZeroWideStrT<64> &name) {
    return IsWhole(ReadStream(data, NarrowName(name._buf).c_str(), _currentProfile));
}

bool CProfileManager::GetReplaySave(CBitStream *data, const ZeroWideStrT<64> &name) {
    return IsWhole(ReadStream(data, NarrowName(ReplaySaveName(name._buf)._buf).c_str(), _currentProfile));
}

bool CProfileManager::ReplayExists(const ZeroWideStrT<64> &name) {
    return _currentProfile.ReplayExists(name._buf);
}

CRC CProfileManager::GetLevelNameFromReplayName(const ZeroWideStrT<64> &name) {
    return _currentProfile.GetLevelNameFromReplayName(name._buf);
}

int CProfileManager::GetReplayCount() {
    return _currentProfile._ReplayCount;
}

TProfileDifficulty CProfileManager::GetDifficultyFromReplayName(const ZeroWideStrT<64> &name) {
    return _currentProfile.GetDifficultyFromReplayName(name._buf);
}

unsigned int CProfileManager::GetUnlockedBonusMask() {
    return _currentProfile._unlockedBonuses;
}

bool CProfileManager::IsHorizCameraInverted() {
    return _currentProfile._options._controllerOptions._bInvertCameraHorizontal;
}

bool CProfileManager::IsVerticalCameraInverted() {
    return _currentProfile._options._controllerOptions._bInvertCameraVertical;
}

bool CProfileManager::IsRumbleEnabled() {
    return _currentProfile._options._controllerOptions._bRumble;
}

bool CProfileManager::SaveSavedSuccessfully() {
    return _bSavedSuccessfully;
}

bool CProfileManager::SaveSavingDone() {
    return _bSavingDone;
}

void CProfileManager::SetSaveSavedSuccessfully(bool flag) {
    _bSavedSuccessfully = flag;
}

void CProfileManager::SetSaveSavingDone(bool flag) {
    _bSavingDone = flag;
}

bool CProfileManager::GetProfileExcessFlag() {
    return _bextraProfilesFound;
}

bool CProfileManager::SaveWhenDefault() const {
    return _saveDefault;
}

bool CProfileManager::IsGlobalSettingsCorrupt() {
    return _bGlobalSettingsCorrupt;  // inlined
}

bool CProfileManager::IsProfileCorrupt() {
    return _bCurrentProfileCorrupt;
}

const ZeroWideStrT<17> &CProfileManager::GetProfileToBeDeleted() const {
    return _profileToBeDeleted;  // inlined
}

bool CProfileManager::IsJustCreated() {
    return _bJustCreated;  // inlined
}

void CProfileManager::SetJustCreated(bool value) {
    _bJustCreated = value;  // inlined
}

bool CProfileManager::SaveExists() {
    return HasSave();
}

CGlobalOptions::CGlobalOptions() : _signature(), _profileVersion(0) {
    _selectedProfileName.Set(u"Default");
}

void CProfileManager::SetProfileToBeDeleted(const ZeroWideStr &name) {
    _profileToBeDeleted.Set(name._buf);
}

}  // namespace fswth
