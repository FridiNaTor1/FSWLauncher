#include "version.h"
#ifndef FSW_BUILD_COMMIT
#define FSW_BUILD_COMMIT ""
#endif
#ifndef FSW_BUILD_DATE
#define FSW_BUILD_DATE ""
#endif
#ifndef FSW_RELEASE_BUILD
#define FSW_RELEASE_BUILD 0
#endif
namespace fsw {
const char* VersionString() { return FSW_VERSION_STRING; }
const char* BuildCommit() { return FSW_BUILD_COMMIT; }
const char* BuildDate() { return FSW_BUILD_DATE; }
bool ReleaseBuild() { return FSW_RELEASE_BUILD != 0; }
std::string VersionLabel() {
    std::string label = std::string(FSW_VERSION_STRING) + (ReleaseBuild() ? "" : "-dev");
    if (*BuildCommit()) label += std::string(" (") + BuildCommit() + ")";
    return label;
}
}
