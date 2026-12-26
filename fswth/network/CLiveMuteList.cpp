#include "fswth/network/CLiveMuteList.h"

#include <algorithm>

#include "fswth/network/CLiveManager.h"
#include "fswth/network/CNetPlayer.h"

// The players the account does not want to hear. Xbox Live kept the list; here it lasts as long as the program.
namespace fswth {

CLiveMuteList::CLiveMuteList() : _hStartupTask(nullptr), _hListTask(nullptr), _mutelist(), _userIndex(0), _count(0) {
}

CLiveMuteList::~CLiveMuteList() = default;

bool CLiveMuteList::IsInit() const {
    return CLiveManager::Get().IsLoggedIn();
}

bool CLiveMuteList::IsWorking() const {
    return false;
}

void CLiveMuteList::Init(uint32_t userIndex) {
    _userIndex = userIndex;
}

void CLiveMuteList::Kill() {
    CloseList();
}

// Full: the 25 oldest go.
bool CLiveMuteList::SetMuted(const _XUID &player, bool isMuted) {
    CNetGame &game = CNetManager::Get()._game;
    for (uint32_t i = 0; i < 8; i++)
        if (const CNetPlayer &other = game._Player[i];
                !other._bEmpty && !other._bLocal && other._UserID._xuid.qwUserID == player.qwUserID)
            CNetManager::Get()._voice.SetRemotePlayerMuted(i, isMuted);
    const int index = FindPlayer(player);
    if (isMuted == (index >= 0))
        return true;
    if (!isMuted) {
        std::copy(_mutelist + index + 1, _mutelist + _count, _mutelist + index);
        _count--;
        return true;
    }
    if (_count == 250) {
        std::copy(_mutelist + 25, _mutelist + 250, _mutelist);
        _count -= 25;
    }
    _mutelist[_count++] = {player, 0};
    return true;
}

bool CLiveMuteList::IsMuted(const _XUID &player) const {
    return FindPlayer(player) >= 0;
}

void CLiveMuteList::Update() {
}

void CLiveMuteList::OpenList() {
}

void CLiveMuteList::UpdateList() {
}

void CLiveMuteList::CloseList() {
    _count = 0;
}

int CLiveMuteList::FindPlayer(const _XUID &player) const {
    for (uint32_t i = 0; i < _count; i++)
        if (_mutelist[i].xuid.qwUserID == player.qwUserID && !((_mutelist[i].xuid.dwUserFlags ^ player.dwUserFlags) & 3))
            return static_cast<int>(i);
    return -1;
}

}  // namespace fswth
