#pragma once
#include "fswth/fwd.h"

namespace fswth {

// Copied the movies, music and speech of a level from the disc to the console's hard disk while it was played. The
// installed game is on the disk already: every file counts as copied.
class CCacheManager {
public:
    static CCacheManager &Get();
    bool Add(const char *pszFilename);
    bool Remove(const char *pszFilename);
    bool Update();
    void Pause(bool bPause);
    bool Abort();
    void ClearQueue();
    bool IsDone(const char *pszFilename);
    bool IsAlmostDone() const;
    unsigned int GetSizeDone() const;
    unsigned int GetSizeTotal() const;
    CCacheManager();

    bool _bPaused;
};

}  // namespace fswth
