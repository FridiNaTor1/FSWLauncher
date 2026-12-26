#pragma once
#include "fswth/fwd.h"

namespace fswth {

class CDiskSpaceManager {
public:
    static CDiskSpaceManager &Get();
    CDiskSpaceManager() = default;
    ~CDiskSpaceManager() = default;
    bool HasSpace(uint32_t desired, uint32_t &shortby);
    bool HasSpaceForProfile(uint32_t &shortby);
    bool HasSpaceForReplay(uint32_t &shortby);
    bool HasSpaceForSave(uint32_t &shortby);
    bool HasStartUpSpace(uint32_t &shortby);
};

extern CDiskSpaceManager s_DiskSpaceManager;

}  // namespace fswth
