#include "fswth/utility/Profile.h"

#include "fswth/runtime/unported.h"

namespace fswth {

ProfileTimer::ProfileTimer() {
    UNPORTED("ProfileTimer::ProfileTimer");  // inlined
}

int ProfileTimer::GetElapsedTime() const {
    UNPORTED_RETURN("ProfileTimer::GetElapsedTime", int);  // the makers' stopwatch
}

}  // namespace fswth
