#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

struct CBonus {
    CRC _diplayName;
    CRC _displayDescription;
    char _movieName[32];
};

class CBonusManager {
public:
    static CBonusManager &Get();
    bool Init();
    bool Read();
    uint32_t GetCount() const;
    const CBonus &GetBonus(CRC) const;
    const CBonus &GetBonus(uint32_t index) const;
    int GetBonusIdx(const char *name) const;
    int GetNumUnlockedBonuses() const;
    const CBonus &GetUnlockedBonus(int iUnlockedBonus) const;
    CBonusManager(const CBonusManager &) = default;
    CBonusManager();
    ~CBonusManager() = default;
    CBonusManager &operator=(const CBonusManager &) = default;

    CBonus _bonus[24];
    uint32_t _count;
    static const int MAX_BONUSCOUNT;
};

}  // namespace fswth
