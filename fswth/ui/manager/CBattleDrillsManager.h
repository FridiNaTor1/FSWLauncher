#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

struct CBattleDrill {
    CRC _diplayName;
    CRC _displayDescription;
    char _movieName[32];
};

class CBattleDrillsManager {
public:
    static CBattleDrillsManager &Get();
    bool Init();
    bool Read();
    void Cleanup();
    uint32_t GetCount() const;
    const CBattleDrill &GetDrill(CRC) const;
    const CBattleDrill &GetDrill(uint32_t index) const;
    static bool IsShown(const char *movie);
    CBattleDrillsManager(const CBattleDrillsManager &) = default;
    CBattleDrillsManager();
    ~CBattleDrillsManager() = default;
    CBattleDrillsManager &operator=(const CBattleDrillsManager &) = default;

    CBattleDrill _battleDrills[32];
    uint32_t _count;
    static const int MAX_DRILLCOUNT;
};

extern CBattleDrillsManager g_battledrillsManager;

}  // namespace fswth
