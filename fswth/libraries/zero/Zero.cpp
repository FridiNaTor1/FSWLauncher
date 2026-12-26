#include "fswth/libraries/zero/Zero.h"

#include "fswth/runtime/unported.h"

namespace fswth {

[[maybe_unused]] static bool startup_called;

void ZeroStartup::InitEngine() {
    UNPORTED("ZeroStartup::InitEngine");  // the engine starts by itself here
}

ZeroStartup::Startup::Startup() {
    UNPORTED("ZeroStartup::Startup::Startup");  // inlined
}

}  // namespace fswth
