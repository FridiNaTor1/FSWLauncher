#include "fswth/ui/manager/CUIScoreManager.h"

#include <cstdio>

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

static wchar szUnknown[8] = u"Unknown";
static int ZERO_SCORE;
CUIScoreManager g_ScoreManager;

template <int N>
static void Percent(wchar (&to)[N], int number, const char *format = "%d%%") {
    char text[N];
    std::snprintf(text, sizeof text, format, number);
    str::Copy(to, text, N);
}

static CScoreUIPlayer *GetUIPlayer(CScoreUIData &data, int factionIndex, int playerIndex) {
    CScoreUIFaction *pFaction = data.GetFaction(factionIndex);
    return pFaction ? pFaction->GetPlayer(playerIndex) : nullptr;
}

CUIScoreManager &CUIScoreManager::Get() {
    return g_ScoreManager;
}

void CUIScoreManager::Init() {
    CScoreManager::Get().ClearFeatData();
    CScoreManager::Get().InitializeFeats();
    CScoreManager::Get().CleanupFeats();
    _medalCount = 4;
    _data.Initialize();
    _data.UpdateData();
}

void CUIScoreManager::CleanUp() {
    _data.ClearData();
}

int CUIScoreManager::GetNoOfFactions() {
    return _data._factionList.count;
}

int CUIScoreManager::GetNoOfPlayers(int factionno) {
    CScoreUIFaction *pFaction = _data.GetFaction(factionno);
    return pFaction ? pFaction->_playerList.GetCount() : 0;
}

void CUIScoreManager::SetScoreOverViewHeading() {
    globals.InitScoreOverviewHeading();
    CFactionManager &factions = CFactionManager::Get();
    const CRC winner = CScoreManager::Get()._cWinningFaction;
    CFaction *pFaction;
    if (CCampaignManager::Get().IsVSMultiplayer()) {
        pFaction = factions.GetFaction(winner);
    } else {
        pFaction = factions.GetFaction(CPlayerManager::Get().GetLocalPlayer()->_cFactionName);
        if (!pFaction)
            pFaction = factions.GetFaction(CRC("FirstFaction"));
    }
    if (!pFaction)
        return;
    wchar heading[129] = {};
    if (CScriptManager::Get()._bGameOver && pFaction->_crcFactionName != SPECTATOR_FACTION) {
        const wchar *strings[] = {LocationGetString(pFaction->_cDisplayName)};
        LocationFormatStringArray(heading, 128,
                LocationGetString(winner == pFaction->_crcFactionName ? "UI.Score.General.OverViewTAB.Victory"
                                                                      : "UI.Score.General.OverViewTAB.Defeat"),
                strings, 1);
    }
    globals.SetScoreOverviewHeading(heading);
}

void CUIScoreManager::SetFactionName(int index) {
    CScoreUIFaction *pFaction = _data.GetFaction(index);
    globals.SetRunTimeFactionName(index, pFaction ? LocationGetString(pFaction->_cFactionDisplayName) : szUnknown);
}

wchar *CUIScoreManager::GetPlayerName(int factionIndex, int playerIndex) {
    CScoreUIPlayer *pPlayer = GetUIPlayer(_data, factionIndex, playerIndex);
    return pPlayer ? pPlayer->_szPlayerName : szUnknown;
}

wchar *CUIScoreManager::GetPlayerPerformance(int factionIndex, int playerIndex) {
    CScoreUIPlayer *pPlayer = GetUIPlayer(_data, factionIndex, playerIndex);
    return pPlayer ? pPlayer->_szPerformance : szUnknown;
}

int *CUIScoreManager::GetPlayerMedal(int factionIndex, int playerIndex, int medalCat) {
    CScoreUIPlayer *pPlayer = GetUIPlayer(_data, factionIndex, playerIndex);
    if (!pPlayer)
        return &ZERO_SCORE;
    switch (medalCat) {
    case 0: return &pPlayer->_iMedalsA;
    case 1: return &pPlayer->_iMedalsB;
    case 2: return &pPlayer->_iMedalsC;
    case 3: return &pPlayer->_iMedalsD;
    default: return &ZERO_SCORE;
    }
}

int *CUIScoreManager::GetPlayerRibbon(int factionIndex, int playerIndex) {
    CScoreUIPlayer *pPlayer = GetUIPlayer(_data, factionIndex, playerIndex);
    return pPlayer ? &pPlayer->_iRibbons : &ZERO_SCORE;
}

int *CUIScoreManager::GetPlayerReprimand(int factionIndex, int playerIndex) {
    CScoreUIPlayer *pPlayer = GetUIPlayer(_data, factionIndex, playerIndex);
    return pPlayer ? &pPlayer->_iReprimands : &ZERO_SCORE;
}

wchar *CUIScoreManager::GetPlayerKills(int factionIndex, int playerIndex) {
    CScoreUIPlayer *pPlayer = GetUIPlayer(_data, factionIndex, playerIndex);
    return pPlayer ? pPlayer->_szKills : szUnknown;
}

wchar *CUIScoreManager::GetPlayerCommand(int factionIndex, int playerIndex) {
    CScoreUIPlayer *pPlayer = GetUIPlayer(_data, factionIndex, playerIndex);
    return pPlayer ? pPlayer->_szCommand : szUnknown;
}

wchar *CUIScoreManager::GetPlayerCover(int factionIndex, int playerIndex) {
    CScoreUIPlayer *pPlayer = GetUIPlayer(_data, factionIndex, playerIndex);
    return pPlayer ? pPlayer->_szCover : szUnknown;
}

wchar *CUIScoreManager::GetPlayerFire(int factionIndex, int playerIndex) {
    CScoreUIPlayer *pPlayer = GetUIPlayer(_data, factionIndex, playerIndex);
    return pPlayer ? pPlayer->_szFire : szUnknown;
}

wchar *CUIScoreManager::GetPlayerTact(int factionIndex, int playerIndex) {
    CScoreUIPlayer *pPlayer = GetUIPlayer(_data, factionIndex, playerIndex);
    return pPlayer ? pPlayer->_szTact : szUnknown;
}

wchar *CUIScoreManager::GetPlayerCollateral(int factionIndex, int playerIndex) {
    CScoreUIPlayer *pPlayer = GetUIPlayer(_data, factionIndex, playerIndex);
    return pPlayer ? pPlayer->_szCollateral : szUnknown;
}

CScoreUILocalPlayerData::CScoreUILocalPlayerData() {
    ClearData();
}

void CScoreUILocalPlayerData::ClearData() {
    _iMedalA = 0;
    _iMedalB = 0;
    _iMedalC = 0;
    _iMedalD = 0;
    _iReprimands = 0;
    _iRibbons = 0;
    _playerName[0] = 0;
    _pScoreTarget = nullptr;
}

CScoreUIData::CScoreUIData() {

}

CScoreUIData::~CScoreUIData() {
    ClearData();
}

CScoreUIFaction *CScoreUIData::GetFaction(int iIndex) {
    if (iIndex < 0 || iIndex >= static_cast<int>(_factionList.GetCount()))
        return nullptr;
    auto it = _factionList.GetHead();
    while (iIndex-- > 0)
        ++it;
    return *it;
}

int CScoreUIData::GetFactionCount() {
    return _factionList.count;
}

void CScoreUIData::ClearData() {
    _factionList.DeleteAll();
    _localPlayerData.ClearData();
}

void CScoreUIData::Initialize() {
    ClearData();
    for (auto it = CFactionManager::Get()._factionList.GetHead(); it.GetNode(); ++it) {
        CScoreUIFaction *pFaction = new CScoreUIFaction;
        pFaction->Initialize((*it)->_crcFactionName);
        if (pFaction->_playerList.GetCount() < 1)
            delete pFaction;
        else
            _factionList.Append(pFaction);
    }
}

void CScoreUIData::UpdateData() {
    for (auto it = _factionList.GetHead(); it.GetNode(); ++it)
        (*it)->UpdateData();
    CPlayer *pPlayer = CPlayerManager::Get().GetLocalPlayer();
    _localPlayerData._pScoreTarget = CScoreManager::Get().FindPlayerScoreTarget(pPlayer->_playerID);
    CScoreTarget *pTarget = _localPlayerData._pScoreTarget;
    if (!pTarget) {
        _localPlayerData._playerName[0] = 0;
        return;
    }
    _localPlayerData._iMedalA = pTarget->GetFeatCount(CFeatTable::CFeatData::FC_A);
    _localPlayerData._iMedalB = pTarget->GetFeatCount(CFeatTable::CFeatData::FC_B);
    _localPlayerData._iMedalC = pTarget->GetFeatCount(CFeatTable::CFeatData::FC_C);
    _localPlayerData._iMedalD = pTarget->GetFeatCount(CFeatTable::CFeatData::FC_D);
    _localPlayerData._iReprimands = pTarget->GetFeatCount(CFeatTable::CFeatData::FC_Z);
    str::Copy(_localPlayerData._playerName, pPlayer->_playerName, kNameSize);
    _localPlayerData._iRibbons = 0;
    if (!CCampaignManager::Get().GetCampaign(CSettings::Get()._currentCampaign)._bMultiplayer)
        _localPlayerData._iRibbons = CScoreManager::Get().GetRibbonCount();
}

CScoreUIFaction::CScoreUIFaction() {
    ClearData();
}

CScoreUIFaction::~CScoreUIFaction() {
    ClearData();
}

void CScoreUIFaction::ClearData() {
    _playerList.DeleteAll();
    _cFactionDisplayName = CRC();
    _cFactionCRC = CRC();
    _iPerformance = 0;
    _iKills = 0;
    _iCommand = 0;
    _iCover = 0;
    _iFire = 0;
    _iTact = 0;
    _iCollateral = 0;
}

CScoreUIPlayer *CScoreUIFaction::GetPlayer(int iIndex) {
    if (iIndex < 0 || iIndex >= static_cast<int>(_playerList.GetCount()))
        return nullptr;
    auto it = _playerList.GetHead();
    while (iIndex-- > 0)
        ++it;
    return *it;
}

int CScoreUIFaction::GetPlayerCount() {
    return _playerList.count;
}

void CScoreUIFaction::Initialize(CRC cFactionCRC) {
    ClearData();
    _cFactionCRC = cFactionCRC;
    if (CFaction *pFaction = CFactionManager::Get().GetFaction(cFactionCRC))
        _cFactionDisplayName = pFaction->_cDisplayName;
    for (auto it = CPlayerManager::Get()._PlayerList.GetHead(); it.GetNode(); ++it) {
        CPlayer *pPlayer = *it;
        if (pPlayer->_cFactionName != _cFactionCRC || pPlayer->_bIsSpectator)
            continue;
        CScoreUIPlayer *pUIPlayer = new CScoreUIPlayer;
        pUIPlayer->Initialize(pPlayer);
        _playerList.Append(pUIPlayer);
    }
}

void CScoreUIFaction::UpdateData() {
    CScoreManager &scores = CScoreManager::Get();
    const CScoreTarget target(_cFactionCRC);
    _iKills = scores.GetFilteredKillPerformance(&target);
    _iCommand = scores.GetFilteredCommandPerformance(&target);
    _iCover = scores.GetFilteredCoverPerformance(&target);
    _iFire = scores.GetFilteredPrecisionPerformance(&target);
    _iTact = scores.GetFilteredAmmoPerformance(&target);
    _iCollateral = scores.GetFilteredGenevaPerformance(&target);
    _iPerformance = scores.GetFilteredOverallPerformance(&target);
    Percent(_szPerformance, _iPerformance);
    Percent(_szKills, _iKills);
    Percent(_szCommand, _iCommand);
    Percent(_szCover, _iCover);
    Percent(_szFire, _iFire);
    Percent(_szTact, _iTact);
    Percent(_szCollateral, _iCollateral, _iCollateral ? "-%d%%" : "%d%%");
    for (auto it = _playerList.GetHead(); it.GetNode(); ++it)
        (*it)->UpdateData();
}

CScoreUIPlayer::CScoreUIPlayer() {
    ClearData();
}

CScoreUIPlayer::~CScoreUIPlayer() {

}

void CScoreUIPlayer::ClearData() {
    _iPerformance = 0;
    _iKills = 0;
    _iCommand = 0;
    _iCover = 0;
    _iFire = 0;
    _iTact = 0;
    _iCollateral = 0;
    _szPlayerName[0] = 0;
    _iMedalsA = 0;
    _iMedalsB = 0;
    _iMedalsC = 0;
    _iMedalsD = 0;
    _iReprimands = 0;
    _iRibbons = 0;
}

void CScoreUIPlayer::Initialize(CPlayer *pPlayer) {
    _playerID = pPlayer->_playerID;
    str::Copy(_szPlayerName, pPlayer->_playerName, kNameSize);
}

void CScoreUIPlayer::UpdateData() {
    CScoreManager &scores = CScoreManager::Get();
    CScoreTarget *pTarget = scores.FindPlayerScoreTarget(_playerID);
    if (!pTarget)
        return;
    _iKills = scores.GetFilteredKillPerformance(pTarget);
    _iCommand = scores.GetFilteredCommandPerformance(pTarget);
    _iCover = scores.GetFilteredCoverPerformance(pTarget);
    _iFire = scores.GetFilteredPrecisionPerformance(pTarget);
    _iTact = scores.GetFilteredAmmoPerformance(pTarget);
    _iCollateral = scores.GetFilteredGenevaPerformance(pTarget);
    _iPerformance = scores.GetFilteredOverallPerformance(pTarget);
    _iMedalsA = pTarget->GetFeatCount(CFeatTable::CFeatData::FC_A);
    _iMedalsB = pTarget->GetFeatCount(CFeatTable::CFeatData::FC_B);
    _iMedalsC = pTarget->GetFeatCount(CFeatTable::CFeatData::FC_C);
    _iMedalsD = pTarget->GetFeatCount(CFeatTable::CFeatData::FC_D);
    _iReprimands = pTarget->GetFeatCount(CFeatTable::CFeatData::FC_Z);
    _iRibbons = CCampaignManager::Get().IsVSMultiplayer() ? 0 : scores.GetRibbonCount();
    Percent(_szPerformance, _iPerformance);
    Percent(_szKills, _iKills);
    Percent(_szCommand, _iCommand);
    Percent(_szCover, _iCover);
    Percent(_szFire, _iFire);
    Percent(_szTact, _iTact);
    Percent(_szCollateral, _iCollateral, _iCollateral ? "-%d%%" : "%d%%");
}

wchar *CScoreUIPlayer::GetPlayerName() {
    return _szPlayerName;
}

const CNetUserID &CScoreUIPlayer::GetPlayerID() {
    return _playerID;  // inlined
}

wchar *CScoreUIPlayer::GetPerformance() {
    return _szPerformance;
}

wchar *CScoreUIPlayer::GetKills() {
    return _szKills;
}

wchar *CScoreUIPlayer::GetCommand() {
    return _szCommand;
}

wchar *CScoreUIPlayer::GetCover() {
    return _szCover;
}

wchar *CScoreUIPlayer::GetFire() {
    return _szFire;
}

wchar *CScoreUIPlayer::GetTact() {
    return _szTact;
}

wchar *CScoreUIPlayer::GetCollateral() {
    return _szCollateral;
}

int *CScoreUIPlayer::GetMedalsA() {
    return &_iMedalsA;  // inlined
}

int *CScoreUIPlayer::GetMedalsB() {
    return &_iMedalsB;  // inlined
}

int *CScoreUIPlayer::GetMedalsC() {
    return &_iMedalsC;  // inlined
}

int *CScoreUIPlayer::GetMedalsD() {
    return &_iMedalsD;  // inlined
}

int *CScoreUIPlayer::GetReprimands() {
    return &_iReprimands;  // inlined
}

int *CScoreUIPlayer::GetRibbons() {
    return &_iRibbons;  // inlined
}

CRC CScoreUIFaction::GetFactionCRC() {
    return _cFactionCRC;
}

CRC CScoreUIFaction::GetFactionDisplayName() {
    return _cFactionDisplayName;
}

wchar *CScoreUIFaction::GetPerformance() {
    return _szPerformance;
}

wchar *CScoreUIFaction::GetKills() {
    return _szKills;
}

wchar *CScoreUIFaction::GetCommand() {
    return _szCommand;
}

wchar *CScoreUIFaction::GetCover() {
    return _szCover;
}

wchar *CScoreUIFaction::GetFire() {
    return _szFire;
}

wchar *CScoreUIFaction::GetTact() {
    return _szTact;
}

wchar *CScoreUIFaction::GetCollateral() {
    return _szCollateral;
}

void CScoreUILocalPlayerData::InitializeFeatList() {
    CScoreManager::Get()._featTable.Initialize();
}

CScoreUIData &CUIScoreManager::GetData() {
    return _data;  // inlined
}

int CUIScoreManager::GetMedalCount() {
    return _medalCount;  // inlined
}

CUIScoreManager::CUIScoreManager() {
    _medalCount = 0;
}

CUIScoreManager::~CUIScoreManager() {

}

}  // namespace fswth
