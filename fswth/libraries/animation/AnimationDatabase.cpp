#include "fswth/libraries/animation/AnimationDatabase.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/animation/Animation.h"

namespace fswth {

AnimDatabaseManager::AnimDatabaseManager() {
    _pCachedDatabases.count = 0;
    _pCachedDatabases.last = nullptr;
    _pCachedDatabases.first = nullptr;
}

AnimDatabaseManager &AnimDatabaseManager::Get() {
    static AnimDatabaseManager g_AnimDatabaseManager;
    return g_AnimDatabaseManager;
}

AnimationSet *AnimDatabaseManager::GetAnimationSet(CRC abk) {
    for (ZeroList<AnimationSet *>::Node *n = _pCachedDatabases.GetFirst(); n; n = n->GetNext())
        if (n->info->_Name == abk)
            return n->info;
    return nullptr;
}

void AnimDatabaseManager::AddAnimationSet(AnimationSet *set) {
    _pCachedDatabases.Append(set);
}

void AnimDatabaseManager::Cleanup() {
    _pCachedDatabases.RemoveAll();
}

}  // namespace fswth
