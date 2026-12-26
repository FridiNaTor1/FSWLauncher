#pragma once
#include <vector>

namespace fswth {

// The unported functions this run has reached, in order: what `fswth --unported` prints.
std::vector<const char *> GetUnportedCalls();
// No log line per function (the list is kept).
void SetUnportedQuiet(bool quiet);

}  // namespace fswth
