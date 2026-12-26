#include "fswth/managers/CCheatCodeManager.h"

#include "engine/once.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/network/CNetManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/ui/manager/CBonusManager.h"

namespace fswth {

wchar CCheatCodeManager::_NewCheat[33];

CCheatCodeManager &CCheatCodeManager::Get() {
    return fsw::Once([]() -> auto & {
        static CCheatCodeManager singleton;
        return singleton;
    });
}

// The original only knows the CRCs of the codes.
bool CCheatCodeManager::ApplyCheatStr() {
    _bLastCheatValid = false;
    if (!_NewCheat[0])
        return false;
    char name[33];
    str::Copy(name, _NewCheat, 33);
    CProfileManager &profiles = CProfileManager::Get();
    const auto unlock = [&](const char *bonus) {
        profiles.UnlockBonus(static_cast<unsigned int>(CBonusManager::Get().GetBonusIdx(bonus)));
        _bLastCheatValid = true;
    };
    switch (CalcLowerCRC(name)) {
    case 0x22016eb2:
        SetCheatFlag(eBigHeads);
        _bLastCheatValid = true;
        break;
    case 0x90c7640d:
        SetCheatFlag(eUnlockMission);
        profiles._currentProfile._missionsFinished = 0xffffffff;
        profiles.SaveSelectedProfile();
        _bLastCheatValid = true;
        break;
    case 0x4ed9daa2:
        profiles.UnlockAllBonus();
        _bLastCheatValid = true;
        [[fallthrough]];
    case 0x3245729c:
        unlock("chapter1bio");
        break;
    case 0x2bddd4ca:
        unlock("chapter2bio");
        break;
    case 0x1bf332be:
        unlock("chapter3bio");
        break;
    case 0xc813a979:
        unlock("chapter4bio");
        break;
    default:  // 0x00497326 was eUnlockMission for the press, until the end of January 2006
        break;
    }
    _bCheatPending = true;
    return _bLastCheatValid;
}

bool CCheatCodeManager::IsCheatSet(CCheatCodeManager::TCheats flags) {
    const MULTIPLAYER_GAME_STATE state = CNetManager::Get()._state;
    if (state == MULTIPLAYER_GAME_STATE_IN_GAME || state == MULTIPLAYER_GAME_STATE_IN_LOBBY ||
            state == MULTIPLAYER_GAME_STATE_NET_TIME_SYNC)
        return false;
    return (_cheat & flags) != 0;
}

CCheatCodeManager::CCheatCodeManager() : _cheat(0), _bLastCheatValid(false), _bCheatPending(false) {
    ClearCheatStr();
}

wchar *CCheatCodeManager::GetNewCheatBuffer() {
    return _NewCheat;
}

void CCheatCodeManager::SetCheatCode(uint32_t cheat) {
    _cheat = cheat;  // inlined
}

uint32_t CCheatCodeManager::GetCheatCode() {
    return _cheat;  // inlined
}

void CCheatCodeManager::ClearCheatStr() {
    for (wchar &c : _NewCheat)  // inlined
        c = 0;
}

void CCheatCodeManager::SetCheatFlag(CCheatCodeManager::TCheats flags) {
    _cheat |= flags;  // inlined
}

void CCheatCodeManager::ClearCheatFlag(CCheatCodeManager::TCheats flags) {
    _cheat &= ~flags;  // inlined
}

void CCheatCodeManager::ToggleCheatFlag(CCheatCodeManager::TCheats flags) {
    _cheat ^= flags;  // inlined
}

bool CCheatCodeManager::WasLastCheatValid() {
    return _bLastCheatValid;  // inlined
}

bool CCheatCodeManager::HaveCheatPending() {
    return _bCheatPending;  // inlined
}

void CCheatCodeManager::ClearPendingCheat() {
    _bCheatPending = false;  // inlined
}

const char *CCheatCodeManager::GetDebugName() const {
    return "CCheatCodeManager";
}

}  // namespace fswth
