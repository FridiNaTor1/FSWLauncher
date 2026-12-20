#pragma once
#include <string>
namespace fsw {
// Version of this source tree (the CMake project version, "0.1.0"; the same in every build of a commit).
const char* VersionString();
// The commit and UTC build date CI compiled in ("" in local builds).
const char* BuildCommit();
const char* BuildDate();
// True in the published release packages (-DFSW_RELEASE_BUILD=ON): the launcher checks for updates only in them.
bool ReleaseBuild();
// For people: "0.1.0" in a release, "0.1.0-dev" otherwise, with " (<commit>)" when known.
std::string VersionLabel();
}
