#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

class AnimDatabaseManager {
public:
    AnimDatabaseManager(const AnimDatabaseManager &) = default;
    AnimDatabaseManager();
    void AddAnimationSet(AnimationSet *set);
    AnimationSet *GetAnimationSet(CRC);
    void Cleanup();
    static AnimDatabaseManager &Get();
    AnimDatabaseManager &operator=(const AnimDatabaseManager &) = default;

    ZeroList<AnimationSet *> _pCachedDatabases;
};

}  // namespace fswth
