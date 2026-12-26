#include "fswth/managers/CacheManager.h"

namespace fswth {

// The original copies the next level's files from the disc to the hard disk's cache in the background. The port reads its
// install from the disk, so the queue is always empty, and every function answers as the original's does for an empty one.
CCacheManager &CCacheManager::Get() {
    static CCacheManager kInstance;
    return kInstance;
}

CCacheManager::CCacheManager() : _bPaused(false) {}

// False also in the original when the file was there
bool CCacheManager::Add(const char *pszFilename) {
    return false;
}

bool CCacheManager::Remove(const char *pszFilename) {
    return true;
}

bool CCacheManager::Update() {
    return true;
}

void CCacheManager::Pause(bool bPause) {
    _bPaused = bPause;
}

bool CCacheManager::Abort() {
    return true;
}

bool CCacheManager::IsDone(const char *pszFilename) {
    return true;
}

bool CCacheManager::IsAlmostDone() const {
    return true;
}

unsigned int CCacheManager::GetSizeDone() const {
    return 0;
}

void CCacheManager::ClearQueue() {}

unsigned int CCacheManager::GetSizeTotal() const {
    return 0;
}

}  // namespace fswth
