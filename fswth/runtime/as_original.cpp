#include "fswth/runtime/as_original.h"

#include <cstdlib>
#include <cstring>

#include "engine/once.h"

namespace fswth {

// From the environment, as the script manager is made before main() runs
bool AsOriginal() {
    return fsw::Once([]() -> auto & {
        static const bool original = [] {
            const char *value = std::getenv("FSWTH_AS_ORIGINAL");
            return value && *value && std::strcmp(value, "0") != 0;
        }();
        return original;
    });
}

}  // namespace fswth
