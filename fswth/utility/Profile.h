#pragma once
#include "fswth/fwd.h"

namespace fswth {

class ProfileTimer {
public:
    ProfileTimer();
    int GetElapsedTime() const;

    int64_t _lCounter;
};

}  // namespace fswth
