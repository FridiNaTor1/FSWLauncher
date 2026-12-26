#include "fswth/main/Settings.h"

#include "fswth/hud/hud_indicators/CHUDObjectiveBox.h"
#include "fswth/hud/hud_misc/ReplayDisplay.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/input/InputSysManager.h"
#include "fswth/input/InputSysRumble.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroStr.h"
#include "fswth/libraries/zero/ZeroWideStr.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/CProfile.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/loadsave/coop_save.h"
#include "fswth/managers/CLoadSaveManager.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetState.h"
#include "fswth/network/leaderboards.h"
#include "fswth/runtime/files.h"
#include "fswth/runtime/local_players.h"
#include "fswth/ui/manager/CUIRecentPlayerManager.h"
#include "fswth/ui/menusystem/CShellHandler.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/LocationStrings.h"
#include "fswth/utility/OS.h"

namespace fswth {

static constexpr uint32_t SAVE_SIZE = 320000;
// of the signature at the end
static constexpr int SAVE_SIGNATURE_BITS = 0xb0;

ZeroStrT<64> g_NotCommandLine = "PA_NOTCOMMANDLINE";
CSettings *CSettings::_pSettings;
CBitStream *CSettings::_pSaveStream;

CSettings &CSettings::Get() {
    return *_pSettings;
}

void CSettings::Init() {
    Cleanup();
    _pSettings = new CSettings;
    CUIRecentPlayerManager::Init();
}

void CSettings::Cleanup() {
    delete _pSettings;
    _pSettings = nullptr;
    CUIRecentPlayerManager::Cleanup();
    delete _pSaveStream;
    _pSaveStream = nullptr;
}

void CSettings::Update() {
    if (_bSavingQueued && --_SavingDelay == 0) {
        Save(true, _bSavingQueuedFake);
        _SavingDelay = 2;
    }
}

void CSettings::LoadShell() {
    SetLevel("shell.pak");
}

void CSettings::LoadLevel() {
    SetLevel(_commandLevel.GetString());
}

// A level's pak, "profile.name.replay" or "profile.campaign.save"
void CSettings::SetLevel(const char *filename) {
    _bLoadingSave = false;
    _bLoadingReplay = false;
    _bLoadShell = false;
    std::string name = filename, ext;
    if (const size_t slash = name.find_last_of("\\/:"); slash != std::string::npos)
        name.erase(0, slash + 1);
    if (const size_t dot = name.rfind('.'); dot != std::string::npos) {
        ext = name.substr(dot);
        name.erase(dot);
    }
    const auto word = [&](size_t index) {
        size_t at = 0;
        while (index--)
            at = name.find('.', at) == std::string::npos ? name.size() : name.find('.', at) + 1;
        return name.substr(at, name.find('.', at) - at);
    };
    CCampaignManager &campaigns = CCampaignManager::Get();
    if (ext.empty() || !str::CompareNoCase(ext.c_str(), ".pak")) {
        if (!str::CompareNoCase(name.c_str(), "Shell")) {
            _bIsInShell = true;
            _bLoadShell = true;
            return;
        }
        CRC level, campaign;
        if (!campaigns.ResolvePakName(name.c_str(), level, campaign)) {
            campaigns.AddCampaign(name.c_str());
            level = campaign = CRC(name.c_str());
        }
        SetCurrentCampaign(campaign);
        SetCurrentLevel(level);
        if (!campaigns.GetCampaign(_currentCampaign)._bMultiplayer)
            CProfileManager::Get().SetLastPlayedL(campaign, level, false);
    } else if (!str::CompareNoCase(ext.c_str(), ".replay")) {
        ZeroWideStrT<256> profile;
        profile.Set(word(0).c_str());
        CProfileManager::Get().SetSelectedProfile(profile.GetString());
        ZeroWideStrT<64> replay;
        replay.Set(word(1).c_str());
        LoadReplay(replay);
    } else if (!str::CompareNoCase(ext.c_str(), ".save")) {
        ZeroWideStrT<256> profile;
        profile.Set(word(0).c_str());
        CProfileManager::Get().SetSelectedProfile(profile.GetString());
        CRC level, campaign;
        campaigns.ResolvePakName(word(1).c_str(), level, campaign);
        SetCurrentCampaign(campaign);
        SetCurrentLevel(level);
        CProfileManager::Get().SetLastPlayedL(campaign, level, false);
        LoadSave(true);
    }
    campaigns.SetCurrentPakName(campaigns.GetCampaign(_currentCampaign).GetLevel(_currentLevel).file);
}

bool CSettings::LoadReplay(const ZeroWideStrT<64> &replayName) {
    if (!CReplayManager::Get().LoadPlayback(replayName))
        return false;
    _replayName = replayName;
    _bReplayGore = CReplayManager::Get().GetPlayBackReplayHeader()->_kData._bGore;
    _bLoadingReplay = true;
    _bLoadingSave = false;
    const CRC level = CProfileManager::Get().GetLevelNameFromReplayName(replayName);
    const CRC campaign = CCampaignManager::Get().GetCampaignFromLevel(level);
    CRulesManager::Get().SetDifficulty(static_cast<TDifficulty>(
            CProfileManager::Get().GetDifficultyFromReplayName(replayName)));
    SetCurrentCampaign(campaign);
    SetCurrentLevel(level);
    if (!g_pShellHandler.IsShellRunning()) {
        g_HUDStateMachine->SetState(&g_HUDStateMachine->_HUDStateReplayControls, false);
        g_HUDStateMachine->SetSystemLocked(true);
        g_InputSysManager->_PrimaryCaptureQueue.SetFocus(&CReplayDisplay::Get()._InputCapture);
    }
    return true;
}

bool CSettings::LoadSave(bool bDelSaveStream) {
    if (!_pSaveStream)
        _pSaveStream = new CBitStream(SAVE_SIZE);
    _pSaveStream->SeekBit(0);
    _bLoadingSave = false;
    _bLoadingReplay = false;
    bool coop, loaded = false;
    if (CProfileManager::Get().HasSave(_currentCampaign, coop)) {
        const CRC level = _currentLevel;
        // The original looks into the stream also when the file isn't whole, at whatever is there.
        if (CProfileManager::Get().GetSavedGame(_pSaveStream))
            loaded = LoadSaveStream(_pSaveStream);
        else
            CLoadSaveManager::s_Last = CLoadSaveManager::DAMAGED;
        _bLoadingSave = loaded;
        if (level != _currentLevel) {
            _bLoadingSave = false;
            SetCurrentLevel(level);
        }
    }
    if (bDelSaveStream) {
        delete _pSaveStream;
        _pSaveStream = nullptr;
    }
    return loaded;
}

bool CSettings::LoadReplaySave() {
    if (!_bLoadingReplay)
        return false;
    if (!_pSaveStream)
        _pSaveStream = new CBitStream(SAVE_SIZE);
    _pSaveStream->SeekBit(0);
    if (CProfileManager::Get().GetReplaySave(_pSaveStream, _replayName) && LoadSaveStream(_pSaveStream))
        return true;
    delete _pSaveStream;
    _pSaveStream = nullptr;
    return false;
}

bool CSettings::LoadSaveStream(CBitStream *pSaveStream) {
    CRC campaign, level;
    pSaveStream->ReadData(&campaign.crc, sizeof campaign.crc);
    pSaveStream->ReadData(&level.crc, sizeof level.crc);
    SetCurrentCampaign(campaign);
    SetCurrentLevel(level);
    if (!_bLoadingReplay)
        CProfileManager::Get().SetLastPlayedL(campaign, level, false);
    _bLoadingSave = true;
    return CLoadSaveManager::Check(pSaveStream) == CLoadSaveManager::READABLE;
}

// Not at once: two updates later, when the message is on the screen
void CSettings::Save(bool bImmediate, bool bFake) {
    _bSavingQueued = !bImmediate;
    _bSavingQueuedFake = bFake;
    if (!bImmediate) {
        if (!bFake)
            local_players::ForEach([] { HUDObjectiveBox->ShowSave(LocationGetString("code.saving")); });
        _SavingDelay = 2;
        return;
    }
    CProfileManager &profiles = CProfileManager::Get();
    profiles.SetSaveSavedSuccessfully(false);
    profiles.SetSaveSavingDone(false);
    CBitStream stream(SAVE_SIZE);
    bool saved = SaveSaveStream(&stream);
    const int size = stream.GetBitSize() - SAVE_SIGNATURE_BITS;
    if (size < 0)
        saved = false;
    if (saved && coop_save::IsActive())
        leaderboards::WriteRun(stream);
    stream.SeekBit(size);
    // In a mission nothing waits for the disk: HandleLateFailure tells when it could not be written after all.
    const files::Behind behind;
    if (saved && !_bSavingQueuedFake)
        saved = profiles.SaveSavedGame(&stream);
    else if (saved && CNetState::Get()._bNetworking && coop_save::IsActive() && !coop_save::IsWriter())
        coop_save::SetKept(CProfileManager::Pack(&stream));
    profiles.SetSaveSavedSuccessfully(saved);
    profiles.SetSaveSavingDone(true);
}

bool CSettings::SaveSaveStream(CBitStream *pSaveStream) {
    const CRC campaign = GetCurrentCampaign(), level = GetCurrentLevel();
    pSaveStream->WriteData(&campaign.crc, sizeof campaign.crc);
    pSaveStream->WriteData(&level.crc, sizeof level.crc);
    return CLoadSaveManager::Get().Save(pSaveStream);
}

bool CSettings::IsInShell() {
    const enetstate state = CNetState::Get().GetState();
    return (_bIsInShell || g_pShellHandler.IsShellRunning()) && state != NETSTATE_SHELLLOAD &&
            state != NETSTATE_SHELLLOADFADEOUT;
}

bool CSettings::GetLoadShellFlag() {
    return _bLoadShell;
}

void CSettings::SetLoadShellFlag(bool flag) {
    _bLoadShell = flag;
}

const ZeroStrT<64> &CSettings::GetPakFilePath() {
    const char *downloaded = CCampaignManager::GetCurrentDLPath();
    if (downloaded[0])
        _path.Printf("%s\\", downloaded);
    else
        _path.Printf("%sChapters\\", g_DataPath);
    _path += CCampaignManager::GetCurrentPakName();
    _path += ".pak";
    return _path;
}

const ZeroStrT<64> &CSettings::GetShellPakFilePath() {
    _path.Printf("%sChapters\\Shell.pak", g_DataPath);
    return _path;
}

bool CSettings::IsLoadingReplay() {
    return _bLoadingReplay;
}

const ZeroWideStrT<64> &CSettings::GetReplayName() {
    return _replayName;
}

bool CSettings::IsLoadingSavedGame() {
    return _bLoadingSave;
}

// The campaign's last played level, or its first
void CSettings::SetCurrentCampaign(CRC name) {
    _currentCampaign = name;
    CCampaign &campaign = CCampaignManager::Get().GetCampaign(name);
    const CProfileManager &profiles = CProfileManager::Get();
    const MULTIPLAYER_GAME_STATE state = CNetManager::Get()._state;
    if (!campaign._bMultiplayer && state != MULTIPLAYER_GAME_STATE_IN_GAME &&
            state != MULTIPLAYER_GAME_STATE_IN_LOBBY && state != MULTIPLAYER_GAME_STATE_NET_TIME_SYNC) {
        SetCurrentLevel(profiles.GetLastSPCampaign() == name ? profiles.GetLastSPLevel() :
                                                                campaign._Levels->displayName);
        return;
    }
    if (profiles.GetLastMPCampaign() != name) {
        SetCurrentLevel(campaign._Levels->displayName);
        return;
    }
    if (g_pShellHandler.IsShellRunning()) {
        CUIGameSettings::Get().ResetShellVariables();
        const CamChapter &chapter = campaign._Chapters[0];
        for (int i = 0; i < chapter.paramCount; i++) {
            const CamParam &param = chapter.params[i];
            if (param.count != -1 && param.count < 1)
                continue;
            CShellVariableData data = {param.triggers[0], param.count != 1};
            CUIGameSettings::Get().AddShellVariable(data);
        }
    }
    SetCurrentLevel(profiles.GetLastMPLevel());
}

void CSettings::SetCurrentLevel(CRC level) {
    globals._SelectedlevelName = level;
    _currentLevel = level;
}

CRC CSettings::GetCurrentCampaign() {
    return _currentCampaign;
}

CRC CSettings::GetCurrentLevel() {
    return _currentLevel;
}

void CSettings::SetLevelDone(bool flag) {
    _bLevelFinished = flag;
}

bool CSettings::GetLevelDoneFlag() {
    return _bLevelFinished;
}

bool CSettings::IsGotoPlayMenu() {
    return _bGotoPlayMenu;
}

void CSettings::SetGotoPlayMenu(bool flag) {
    _bGotoPlayMenu = flag;
}

void CSettings::SetCommandLineLevel(const ZeroStrT<64> &level) {
    _commandLevel = level;
}

const ZeroStrT<64> &CSettings::GetCommandLineLevel() const {
    return _commandLevel;
}

bool CSettings::WasCommandLineUsed() const {
    return str::CompareNoCase(_commandLevel.GetString(), g_NotCommandLine.GetString()) != 0;
}

void CSettings::ApplyOptionSettings() const {
    const COptions &options = CProfileManager::Get().GetCurrentOptions();
    CUIVideoSettings::Get()._videoOptions = options._videoptions;
    CUIVideoSettings::Get().ApplyChanges();
    g_UIAudioSettings._audioOptions = options._audiooptions;
    g_UIAudioSettings.ApplyChanges();
    local_players::ForEach([&] {
        CUIControllerSettings &controller = CUIControllerSettings::Get();
        if (!local_players::Current())
            controller._controllerOptions = options._controllerOptions;
        g_InputSysRumbleManager->SetRumbleFlag(controller._controllerOptions._bRumble);
    });
}

CSettings::CSettings() :
    _bShownExcessProfilesMsg(false), _bLoadingReplay(false), _bReplayGore(false), _bLoadingSave(false), _bSavingQueued(false),
    _bSavingQueuedFake(false), _SavingDelay(0), _bIsInShell(false), _bLoadShell(false), _bLevelFinished(false),
    _commandLevel(g_NotCommandLine), _bGotoPlayMenu(false) {
    _pSaveStream = nullptr;
}

CSettings::~CSettings() {
    delete _pSaveStream;
    _pSaveStream = nullptr;
}

void CSettings::SetIsInShellFlag(bool flag) {
    _bIsInShell = flag;
}

CBitStream *CSettings::GetSaveStream(unsigned int size) {
    if (!_pSaveStream && size)
        _pSaveStream = new CBitStream(size);
    return _pSaveStream;
}

bool CSettings::GetShownExcessProfileMsg() {
    return _bShownExcessProfilesMsg;
}

void CSettings::SetShownExcessProfileMsg(bool flag) {
    _bShownExcessProfilesMsg = flag;
}

}  // namespace fswth
