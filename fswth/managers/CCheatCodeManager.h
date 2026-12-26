#pragma once
#include "fswth/fwd.h"

namespace fswth {

class CCheatCodeManager {
public:
    enum TCheats : int {
        eUnlockMission = 1, eUnlimitedPrecision, eDoubleShield = 4, eSuperSniper = 8, eGoBoom = 16, eRangers = 32,
        eNakedOpfor = 64, eUnlimitedAmmo = 128, eUnlimitedGrenades = 256, eBigHeads = 512,
    };

    static CCheatCodeManager &Get();
    static wchar *GetNewCheatBuffer();
    void SetCheatCode(uint32_t);
    uint32_t GetCheatCode();
    bool ApplyCheatStr();
    void ClearCheatStr();
    void SetCheatFlag(CCheatCodeManager::TCheats);
    void ClearCheatFlag(CCheatCodeManager::TCheats);
    void ToggleCheatFlag(CCheatCodeManager::TCheats);
    bool IsCheatSet(CCheatCodeManager::TCheats flags);
    bool WasLastCheatValid();
    bool HaveCheatPending();
    void ClearPendingCheat();
    virtual const char *GetDebugName() const;
    CCheatCodeManager(const CCheatCodeManager &) = default;
    CCheatCodeManager();
    ~CCheatCodeManager() = default;
    CCheatCodeManager &operator=(const CCheatCodeManager &) = default;

    uint32_t _cheat;
    bool _bLastCheatValid;
    bool _bCheatPending;
    static wchar _NewCheat[33];
};

}  // namespace fswth
