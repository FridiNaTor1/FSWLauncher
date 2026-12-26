#include "fswth/ui/manager/CUILeaderBoardManager.h"

#include <algorithm>

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/network/CLiveManager.h"
#include "fswth/runtime/as_original.h"
#include "fswth/runtime/strings.h"

namespace fswth {

// Entries a page of the list shows, and how many are read at once
static constexpr uint32_t SHOWN = 8, READ = 16;

CLBPlayer::CLBPlayer() : _name{}, _perf{}, _medals{}, _reprimands(0), _featCount(0), _feats{}, _rank(0) {}

CUILeaderBoardManager::CUILeaderBoardManager() {
    _campaignName = CRC("campaigns.fsw2");
    _selectedPlayerIndex = 0;
    _pivot = 0;
    _playerCount = 0;
    _leaderboardsize = 0;
    _bNeedsUpdate = false;
    _selectedLeaderBoardID = 0;
    _leaderboardType = eLRanks;
    _listType = eLTop;
    _bResetToPivot = false;
    _myRank = -1;
    _numEntries = 16;
    _bIsInGameLobby = false;
}

CUILeaderBoardManager::~CUILeaderBoardManager() {
    _playerList.DeleteAll();
}

void CUILeaderBoardManager::Cleanup() {
    CUILeaderBoardManager &board = Get();
    board._playerList.DeleteAll();
    board._playerCount = 0;
    board._selectedPlayerIndex = 0;
    board._pivot = 0;
    board._bNeedsUpdate = false;
    board._selectedLeaderBoardID = 0;
    board._leaderboardType = eLRanks;
    board._listType = eLTop;
    board._myRank = -1;
    board._bResetToPivot = false;
}

CUILeaderBoardManager &CUILeaderBoardManager::Get() {
    static CUILeaderBoardManager g_LeaaderBoardManager;
    return g_LeaaderBoardManager;
}

void CUILeaderBoardManager::SetCampaignName(CRC campaignName) {
    _campaignName = campaignName;
}

CRC CUILeaderBoardManager::GetCampaignName() {
    return _campaignName;
}

void CUILeaderBoardManager::SetLeaderBoardID(int id) {
    _selectedLeaderBoardID = id;
}

int CUILeaderBoardManager::GetLeaderBoardID() {
    return _selectedLeaderBoardID;
}

void CUILeaderBoardManager::SetSelectedPlayerIndex(uint32_t index) {
    _selectedPlayerIndex = index;
}

uint32_t CUILeaderBoardManager::GetSelectedPlayerIndex() {
    return _selectedPlayerIndex;
}

bool CUILeaderBoardManager::MoveUp(uint32_t &itemIndex) {
    if (!_selectedPlayerIndex)
        return true;
    _selectedPlayerIndex--;
    if (itemIndex) {
        itemIndex--;
        return true;
    }
    _pivot = _pivot > 8 ? _pivot - 8 : 0;
    _bNeedsUpdate = true;
    return false;
}

bool CUILeaderBoardManager::MoveDown(uint32_t &itemIndex) {
    const uint32_t next = _selectedPlayerIndex + 1;
    if (next >= _pivot && next < _playerCount + _pivot) {
        _selectedPlayerIndex = next;
        itemIndex++;
    } else if (next < _leaderboardsize) {
        _bNeedsUpdate = true;
        _pivot += SHOWN;
        // The original went below 0 with fewer than eight entries.
        if (_pivot >= _leaderboardsize)
            _pivot = _leaderboardsize > SHOWN ? _leaderboardsize - SHOWN : 0;
        _selectedPlayerIndex = next;
        return false;
    }
    return true;
}

bool CUILeaderBoardManager::IsLastItem() const {
    return _selectedPlayerIndex + 1 >= _leaderboardsize;
}

bool CUILeaderBoardManager::IsFirstPage() const {
    return _pivot == 0;
}

// -1 until the server has answered (CLiveManager::GetPlayerRank); the filters' page asks again.
void CUILeaderBoardManager::SetMyRank() {
    CNetUserID id;
    id._xuid = CLiveManager::Get()._logon._loggedInUser.xuid;
    _myRank = static_cast<int>(CLiveManager::Get().GetPlayerRank(id, false));
}

int CUILeaderBoardManager::GetMyRank() {
    return _myRank;
}

// What CLiveManager has read becomes the list: a piece of the ranks, or a piece of the friends, who are all there
void CUILeaderBoardManager::UpdatePlayers() {
    CLiveManager &live = CLiveManager::Get();
    _playerList.DeleteAll();
    _playerCount = 0;
    const uint32_t entries = live.LeaderboardGetNumEntries();
    uint32_t first = 0, end = entries;
    if (_leaderboardType == eLRanks) {
        _leaderboardsize = live.LeaderboardGetSize();
        live.LeaderboardSetNumEntries(static_cast<uint32_t>(_numEntries));
        if (entries)
            _pivot = live.LeaderboardGetStatsRank(0) - 1;
    } else {
        _leaderboardsize = entries;
        if (_bResetToPivot && _listType == eLBottom) {
            _bResetToPivot = false;
            _pivot = entries > READ ? entries - READ : 0;
            _selectedPlayerIndex = entries ? entries - 1 : 0;
        } else if (_bResetToPivot && _listType == eLNearest && _myRank != -1) {
            // The original looked for the own entry, and then left the list at its beginning.
            for (uint32_t i = 0; i < entries && !AsOriginal(); i++)
                if (live.LeaderboardGetStatsRank(i) == static_cast<uint32_t>(_myRank))
                    _pivot = i;
        }
        first = std::min(_pivot, entries);
        end = std::min(first + READ, entries);
    }
    for (uint32_t i = first; i < end; i++) {
        CLBPlayer *pPlayer = new CLBPlayer;
        str::Copy(pPlayer->_name, reinterpret_cast<const wchar *>(live.LeaderboardGetStatsNickname(i)), 16);
        pPlayer->_medals[0] = live.LeaderboardGetStatsMedalA(i);
        pPlayer->_medals[1] = live.LeaderboardGetStatsMedalB(i);
        pPlayer->_medals[2] = live.LeaderboardGetStatsMedalC(i);
        pPlayer->_medals[3] = live.LeaderboardGetStatsMedalD(i);
        pPlayer->_reprimands = live.LeaderboardGetStatsReprimands(i);
        pPlayer->_rank = live.LeaderboardGetStatsRank(i);
        str::Copy(pPlayer->_perf, (std::to_string(live.LeaderboardGetStatsPerformance(i)) + "%").c_str(), 9);
        for (unsigned char feat = 0; feat < 32; feat++)
            if (live.LeaderboardGetStatsFeats(i, feat))
                pPlayer->_feats[pPlayer->_featCount++] = feat;
        _playerList.Append(pPlayer);
        _playerCount++;
    }
    if (_leaderboardType == eLRanks) {
        if (_bResetToPivot) {
            _selectedPlayerIndex = _pivot && _playerCount ? _pivot - 1 + _playerCount : 0;
            // The own entry, where the original selected the last one of the piece it stands in
            for (uint32_t i = 0; i < _playerCount && _listType == eLNearest && !AsOriginal(); i++)
                if (live.LeaderboardGetStatsRank(i) == static_cast<uint32_t>(_myRank))
                    _selectedPlayerIndex = _pivot + i;
        } else if (_selectedPlayerIndex && _pivot + _playerCount < _selectedPlayerIndex) {
            _selectedPlayerIndex--;
        }
    } else if (_bResetToPivot) {
        _selectedPlayerIndex = _pivot;
    }
    _bResetToPivot = false;
}

uint32_t CUILeaderBoardManager::GetPlayerCount() {
    return _playerCount;
}

const CLBPlayer &CUILeaderBoardManager::GetPlayer(uint32_t index) const {
    auto it = const_cast<ZeroList<CLBPlayer *> &>(_playerList).GetHead();
    while (index--)
        ++it;
    return **it;
}

uint32_t CUILeaderBoardManager::GetPivot() {
    return _pivot;  // inlined
}

void CUILeaderBoardManager::SetPivot(uint32_t value) {
    _pivot = value;  // inlined
}

bool CUILeaderBoardManager::GetNeedsUpdate() {
    return _bNeedsUpdate;  // inlined
}

void CUILeaderBoardManager::SetNeedsUpdate(bool value) {
    _bNeedsUpdate = value;  // inlined
}

void CUILeaderBoardManager::SetNumEntries(int value) {
    _numEntries = value;  // inlined
}

int CUILeaderBoardManager::GetNumEntries() {
    return _numEntries;  // inlined
}

void CUILeaderBoardManager::SetLeaderBoardType(TLeaderBoardType value) {
    _leaderboardType = value;  // inlined
}

TLeaderBoardType CUILeaderBoardManager::GetLeaderBoardType() {
    return _leaderboardType;  // inlined
}

void CUILeaderBoardManager::SetListType(TListType value) {
    _listType = value;  // inlined
}

TListType CUILeaderBoardManager::GetListType() {
    return _listType;  // inlined
}

bool CUILeaderBoardManager::IsInGameLobby() {
    return _bIsInGameLobby;  // inlined
}

void CUILeaderBoardManager::SetIsInGameLobby(bool value) {
    _bIsInGameLobby = value;  // inlined
}

void CUILeaderBoardManager::SetResetToPivot(bool value) {
    _bResetToPivot = value;  // inlined
}

}  // namespace fswth
