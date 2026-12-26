#include "fswth/utility/OS.h"

#include "fswth/runtime/xbox_types.h"
#include "fswth/runtime/unported.h"

namespace fswth {

const char *g_DataPath = "D:\\";
_LAUNCH_DATA g_LaunchData;
uint32_t g_LaunchDataType;

const char *GetXBEName() {
    UNPORTED_RETURN("GetXBEName", const char *);  // no caller in the original
}

}  // namespace fswth
