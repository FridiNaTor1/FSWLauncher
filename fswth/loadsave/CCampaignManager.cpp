#include "fswth/loadsave/CCampaignManager.h"

#include <algorithm>

#include "fswth/hud/hud_misc/HUDSubtitle.h"
#include "fswth/import/campaign.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroDirectFile.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/libraries/zero/ZeroWideStr.h"
#include "fswth/main/Settings.h"
#include "fswth/ui/menueffects/CBackGroundAnim.h"
#include "fswth/ui/menueffects/CBackGroundUI.h"
#include "fswth/utility/LocationStrings.h"
#include "fswth/utility/OS.h"

namespace fswth {

char CCampaignManager::_DLPath[260];
char CCampaignManager::_pakName[64];
CCampaignManager *CCampaignManager::_pCampaignManager;
bool CCampaignManager::_bInited;
CRC CCampaignManager::_CamPath;

// The n-th of the co-op campaigns or of the versus ones
static CCampaign &GetCampaignOfKind(CCampaignManager &manager, int index, bool multiplayer) {
    for (int i = 0; i < manager._campaignCount; i++)
        if (manager._campaigns[i]._bMultiplayer == multiplayer && index-- == 0)
            return manager._campaigns[i];
    return manager._campaigns[0];
}

static int GetIndexOfKind(CCampaignManager &manager, CRC name, bool multiplayer) {
    int index = 0;
    for (int i = 0; i < manager._campaignCount; i++) {
        if (manager._campaigns[i]._bMultiplayer != multiplayer)
            continue;
        if (manager._campaigns[i]._DisplayName == name)
            return index;
        index++;
    }
    return 0;
}

// Null: no campaign has it.
static const CCampaign *FindLevel(const CCampaignManager &manager, CRC levelName) {
    for (int i = 0; i < manager._campaignCount; i++)
        for (int k = 0; k < manager._campaigns[i]._LevelCount; k++)
            if (manager._campaigns[i]._Levels[k].displayName == levelName)
                return &manager._campaigns[i];
    return nullptr;
}

// Puts one of the level's pictures into the menus' texture "image0", "image1", ...
static void CopyImage(CCampaign &campaign, int level, int index) {
    const void *pixels = campaign.GetImage(level, index);
    CRC name("image");
    const char digit[2] = {static_cast<char>('0' + index), 0};
    name.Append(digit);
    ZeroSurface *pSurface = pixels ? ZeroVideo::GetVideo()->GetSurface(name) : nullptr;
    void *to = pSurface ? pSurface->Lock(0) : nullptr;
    if (!to)
        return;
    // The menu's texture has the format of the release: DXT1, or 32 bits for the PS2's pictures with a palette
    const auto size = static_cast<size_t>(campaign.GetImageSize());
    std::vector<uint32_t> texels;
    if (import::PaletteImage({static_cast<const unsigned char *>(pixels), size}, campaign.GetImageWidth(),
                campaign.GetImageHeight(), texels))
        std::memcpy(to, texels.data(), texels.size() * sizeof texels[0]);
    else
        std::memcpy(to, pixels, size);
    pSurface->Unlock(0);
}

CCampaignManager &CCampaignManager::Get() {
    return *_pCampaignManager;
}

void CCampaignManager::Init(bool shell) {
    _pCampaignManager = new CCampaignManager;
    const CRC campaign = shell ? CRC() : _CamPath;
    _pCampaignManager->ReadCampaigns(campaign);
    _pCampaignManager->EnumDownloadedCampaigns(campaign);
    _bInited = true;
}

void CCampaignManager::Cleanup() {
    if (_pCampaignManager) {
        if (CCampaign *pCampaign = _pCampaignManager->_lastCampaign) {
            pCampaign->FreeBriefing();
            pCampaign->FreeFirstImages();
        }
        _bInited = false;
        delete _pCampaignManager;
    }
    _pCampaignManager = nullptr;
}

bool CCampaignManager::ReadCampaigns(CRC campaign) {
    char name[260];
    std::snprintf(name, sizeof name, "%sCampaigns\\Campaigns.ini", g_DataPath);
    ZeroFile list(name, "rt");
    if (list.Size() < 0)
        return false;
    while (!list.Eof()) {
        char line[128];
        // The last line has no end and gives a null pointer; its text counts.
        list.Gets(line, sizeof line);
        line[std::strcspn(line, "\r\n")] = 0;
        std::snprintf(name, sizeof name, "%sCampaigns\\%s", g_DataPath, line);
        if (!*line || (campaign != CRC() && CRC(name) != campaign))
            continue;
        ZeroDirectFile file(name, true, false);
        if (file.IsValid())
            _campaignCount += CCampaign::ReadCampaign(file, name, _campaigns + _campaignCount, 16 - _campaignCount, nullptr);
    }
    return true;
}

// Xbox Live's downloads: none here.
bool CCampaignManager::EnumDownloadedCampaigns(CRC campaign) {
    return true;
}

ZeroWideStrT<1024> *CCampaignManager::GetDLError() {
    if (_DLError && !_bDLErrorInited) {
        wchar text[1024];
        const wchar *strings[1] = {_DLError->GetString()};
        LocationFormatStringArray(text, 1024, LocationGetString(CRC("UI.Shell.XBDownloaderMsg.CamCorrupted")), strings, 1);
        *_DLError = text;
        _bDLErrorInited = true;
    }
    return _DLError;
}

CCampaign &CCampaignManager::GetCampaign(int index) {
    return _campaigns[index < _campaignCount ? index : 0];
}

CCampaign &CCampaignManager::GetCampaign(CRC name) {
    for (int i = 0; i < _campaignCount; i++)
        if (_campaigns[i]._DisplayName == name)
            return _campaigns[i];
    return _campaigns[0];
}

const CCampaign &CCampaignManager::GetCoopCampaign(int index) {
    return GetCampaignOfKind(*this, index, false);
}

const int CCampaignManager::GetCoopCampaignIndex(CRC name) {
    return GetIndexOfKind(*this, name, false);
}

const CCampaign &CCampaignManager::GetVersusCampaign(int index) {
    return GetCampaignOfKind(*this, index, true);
}

const int CCampaignManager::GetVersusCampaignIndex(CRC name) {
    return GetIndexOfKind(*this, name, true);
}

int CCampaignManager::GetSinglePlayerCampaignCount() {
    return _campaignCount - GetMultiplayerCampaignCount();
}

int CCampaignManager::GetMultiplayerCampaignCount() {
    return static_cast<int>(std::count_if(_campaigns, _campaigns + _campaignCount, [](const CCampaign &c) { return c._bMultiplayer; }));
}

int CCampaignManager::GetCount() {
    return _campaignCount;
}

CRC CCampaignManager::GetCampaignFromLevel(CRC levelName) {
    const CCampaign *pCampaign = FindLevel(*this, levelName);
    return pCampaign ? pCampaign->_DisplayName : levelName;
}

void CCampaignManager::AddCampaign(const char *fname) {
    if (_campaignCount < 16)
        _campaigns[_campaignCount++].CreateNew(fname);
}

bool CCampaignManager::GetLevelLoadingFlag() {
    return _bLevelLoadingFlag;
}

void CCampaignManager::SetLevelLoadingFlag(bool flag) {
    _bLevelLoadingFlag = flag;
}

bool CCampaignManager::GetCampaignLoadingFlag() {
    return _bCampaignLoadingFlag;
}

void CCampaignManager::SetCampaignLoadingFlag(bool flag) {
    _bCampaignLoadingFlag = flag;
}

CCampaignManager::CCampaignManager()
    : _MBKTime(0.0f), _campaignCount(0), _bLevelLoadingFlag(false), _bCampaignLoadingFlag(false), _bLoadingAnims(false),
      _bDLErrorInited(false), _lastCampaign(nullptr), _DLError(nullptr) {
    _bInited = false;
}

CCampaignManager::~CCampaignManager() {
    delete _DLError;
}

void CCampaignManager::SetCurrentDLPath(const char *path) {
    str::Copy(_DLPath, path ? path : "", static_cast<int>(sizeof _DLPath));
}

void CCampaignManager::SetCurrentPakName(const char *pakName) {
    str::Copy(_pakName, pakName, static_cast<int>(sizeof _pakName));
}

bool CCampaignManager::ResolvePakName(const char *pakName, CRC &levelName, CRC &campaignName) {
    levelName = CRC();
    campaignName = CRC();
    for (int i = 0; i < _campaignCount; i++) {
        for (int k = 0; k < _campaigns[i]._LevelCount; k++) {
            if (!str::CompareNoCase(static_cast<const char *>(_campaigns[i]._Levels[k].file), pakName)) {
                levelName = _campaigns[i]._Levels[k].displayName;
                campaignName = _campaigns[i]._DisplayName;
                return true;
            }
        }
    }
    return false;
}

CRC CCampaignManager::GetSlotImage(CRC slotNameCRC) {
    return CRC("SHL_SLOT_01");
}

bool CCampaignManager::CampaignExists(CRC campaignName) {
    return std::any_of(_campaigns, _campaigns + _campaignCount, [&](const CCampaign &c) { return c._DisplayName == campaignName; });
}

bool CCampaignManager::CampaignExistsFromLevel(CRC levelName) {
    return FindLevel(*this, levelName) != nullptr;
}

CRC CCampaignManager::GetDefaultCampaign() {
    return _campaigns[0]._DisplayName;
}

CRC CCampaignManager::GetDefaultLevel() {
    return _campaigns[0]._Levels->displayName;
}

// The menus' background: the shell's own (no campaign), or the pictures and the speech of a level's briefing.
void CCampaignManager::InitLevelAnimations(CCampaign *pCampaign, int levelIdx, bool lobby) {
    if (!_lastCampaign) {
        if (pCampaign)
            _MBKTime = g_backgroundAnim._Time;
    } else if (_lastCampaign != pCampaign) {
        g_BriefingSubtitleManager.Clear();
    }
    if (!pCampaign) {
        if (_lastCampaign)
            _lastCampaign->FreeBriefing();
        ZeroFile file("Shell.mbk", "rt");
        if (file.GetBuffer())
            g_backgroundAnim.Init(file.GetBuffer());
        g_backgroundAnim._Time = _MBKTime;
        _bLoadingAnims = false;
        return;
    }
    if (_lastCampaign != pCampaign) {
        if (_lastCampaign) {
            _lastCampaign->FreeFirstImages();
            _lastCampaign->FreeBriefing();
            _bLoadingAnims = false;
        }
        if (pCampaign->LoadFirstImages())
            _lastCampaign = pCampaign;
    }
    if (_lastCampaign != pCampaign || levelIdx == pCampaign->_CurLevel)
        return;
    _lastCampaign->FreeBriefing();
    if (_lastCampaign->_bMultiplayer) {
        _lastCampaign->LoadBriefing(levelIdx);
        _lastCampaign->FinalizeBriefing();
    } else if (!lobby) {
        _lastCampaign->LoadBriefing(levelIdx);
    }
    g_BriefingSubtitleManager.Clear();
    const int images = _lastCampaign->_bMultiplayer ? _lastCampaign->_Levels[levelIdx].imageCount : 1;
    for (int i = 0; i < images; i++)
        CopyImage(*_lastCampaign, levelIdx, i);
    if (!_lastCampaign->_bMultiplayer && !lobby) {
        g_backgroundAnim.InitEmpty();
        _bLoadingAnims = true;
    }
}

// Once the briefing is in memory: its other pictures and its animation
void CCampaignManager::UpdateLevelAnimations() {
    if (!_bLoadingAnims || !_lastCampaign || _lastCampaign->_bMultiplayer || !_lastCampaign->IsBriefingLoaded())
        return;
    _bLoadingAnims = false;
    if (!_lastCampaign->FinalizeBriefing())
        return;
    const int level = _lastCampaign->_CurLevel, images = _lastCampaign->_Levels[level].imageCount;
    for (int i = 1; i < images; i++)
        CopyImage(*_lastCampaign, level, i);
    g_backgroundAnim.Init(_lastCampaign->GetBriefingAnimation());
}

bool CCampaignManager::IsVSMultiplayer() {
    return GetCampaign(CSettings::Get()._currentCampaign)._bMultiplayer;
}

int CCampaignManager::GetLeaderBoardID(CRC levelName) {
    return GetCampaign(GetCampaignFromLevel(levelName))._Levels->leaderboard;
}

CCampaign *CCampaignManager::GetLastCampaign() {
    return _lastCampaign;
}

const char *CCampaignManager::GetCurrentPakName() {
    return _pakName;
}

const char *CCampaignManager::GetCurrentDLPath() {
    return _DLPath;
}

void CCampaignManager::SetCampaignPath(CRC path) {
    _CamPath = path;
}

bool CCampaignManager::IsInited() {
    return _bInited;  // inlined
}

}  // namespace fswth
