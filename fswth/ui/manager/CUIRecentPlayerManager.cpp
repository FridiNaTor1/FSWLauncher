#include "fswth/ui/manager/CUIRecentPlayerManager.h"

#include "fswth/network/CNetPlayer.h"
#include "fswth/runtime/strings.h"

namespace fswth {

CUIRecentPlayerManager *CUIRecentPlayerManager::_pRPManager;

void CUIRecentPlayerManager::Init() {
    delete _pRPManager;
    _pRPManager = new CUIRecentPlayerManager;
}

void CUIRecentPlayerManager::Cleanup() {
    delete _pRPManager;
    _pRPManager = nullptr;
}

CUIRecentPlayerManager &CUIRecentPlayerManager::Get() {
    if (!_pRPManager)
        Init();
    return *_pRPManager;
}

// The newest first
void CUIRecentPlayerManager::AddPlayer(const CUIRecentPlayer &player) {
    RemovePlayer(player);
    _playerCount = std::min(_playerCount, 15);
    std::copy_backward(_players, _players + _playerCount, _players + _playerCount + 1);
    _players[0] = player;
    _playerCount++;
}

CUIRecentPlayer &CUIRecentPlayerManager::GetPlayer(int index) {
    return _players[index];
}

CUIRecentPlayer &CUIRecentPlayerManager::GetPlayer(const CNetUserID &UserID) {
    for (int i = 0; i < _playerCount; i++)
        if (UserID == _players[i]._UserID)
            return _players[i];
    return _players[0];
}

CUIRecentPlayer &CUIRecentPlayerManager::GetPlayer(char *gamerTag) {
    for (int i = 0; i < _playerCount; i++)
        if (!str::CompareNoCase(_players[i]._szGamertag, static_cast<const char *>(gamerTag)))
            return _players[i];
    return _players[0];
}

bool CUIRecentPlayerManager::FindPlayer(const CUIRecentPlayer &player) {
    for (int i = 0; i < _playerCount; i++)
        if (_players[i]._UserID.AreUsersIdentical(player._UserID))
            return true;
    return false;
}

void CUIRecentPlayerManager::RemovePlayer(const CUIRecentPlayer &player) {
    for (int i = 0; i < _playerCount; i++)
        if (_players[i]._UserID.AreUsersIdentical(player._UserID)) {
            std::copy(_players + i + 1, _players + _playerCount, _players + i);
            _playerCount--;
            return;
        }
}

CUIRecentPlayerManager::CUIRecentPlayerManager() : _playerCount(0), _currentIndex(0), _currentFeedback(eGreatSession) {
}

bool CUIRecentPlayer::operator==(const CUIRecentPlayer &other) const {
    return _UserID.AreUsersIdentical(other._UserID);
}

const char *CUIRecentPlayer::GetGamertag() const {
    return _szGamertag;
}

bool CUIRecentPlayer::ToggleMuted() {
    _bMuted = !_bMuted;
    return _bMuted;
}

bool CUIRecentPlayer::IsMuted() const {
    return _bMuted;  // inlined
}

int CUIRecentPlayerManager::GetCount() {
    return _playerCount;
}

void CUIRecentPlayerManager::SetCurrentIndex(int value) {
    _currentIndex = value;  // inlined
}

int CUIRecentPlayerManager::GetCurrentIndex() {
    return _currentIndex;  // inlined
}

void CUIRecentPlayerManager::SetCurrentFeedback(CUIRecentPlayerManager::TFeedback value) {
    _currentFeedback = value;  // inlined
}

CUIRecentPlayerManager::TFeedback CUIRecentPlayerManager::GetCurrentFeedback() {
    return _currentFeedback;  // inlined
}

void CUIRecentPlayerManager::RemoveAllPlayers() {
    _playerCount = 0;
}

CUIRecentPlayer::CUIRecentPlayer() : _szGamertag{}, _bMuted(false) {}

CUIRecentPlayer::CUIRecentPlayer(const CNetPlayer *pPlayer)
    : _UserID(pPlayer->GetUserID()), _szGamertag{}, _bMuted(false) {
    str::Copy(_szGamertag, pPlayer->GetPlayerName(), sizeof _szGamertag);
}

const CNetUserID CUIRecentPlayer::GetUserID() const {
    return _UserID;
}

}  // namespace fswth
