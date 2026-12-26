#pragma once
// What the state hash is made of, for one frame: tests compare two runs with it.
#include <cstdint>
#include <cstdio>

#include "fswth/managers/CRandomManager.h"
#include "fswth/network/CNetSyncHash.h"

namespace fswth {

struct StateParts {
    static constexpr int COUNT = 8;
    static constexpr const char *NAMES[COUNT] = {"ragdoll", "script", "projectile", "ai", "mission seed", "ai seed",
                                                 "prop seed", "projectile seed"};
    uint32_t parts[COUNT];
};

inline StateParts TakeParts() {
    const CRandomManager &random = CRandomManager::Get();
    return {{CNetSyncHash::GetHavokHash()._hash, CNetSyncHash::GetScriptHash()._hash,
             CNetSyncHash::GetProjectileHash()._hash, CNetSyncHash::GetSoldierHash()._hash, random._missionRand._seed,
             random._aiRand._seed, random._propRand._seed, random._projectileRand._seed}};
}

// True: the same
inline bool ShowDifference(uint32_t time, const StateParts &now, const StateParts &then) {
    bool same = true;
    for (int i = 0; i < StateParts::COUNT; i++)
        if (now.parts[i] != then.parts[i]) {
            std::printf("%u ms: another %s than the first time\n", time, StateParts::NAMES[i]);
            same = false;
        }
    return same;
}

}  // namespace fswth
