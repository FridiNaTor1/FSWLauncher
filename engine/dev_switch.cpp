// A program that brings its own (dev_switch_off.cpp) never takes this file out of the library, so nothing else goes in here.
#include "dev_switch.h"

#include <cstdlib>

namespace fsw {
// (the text without a name is what tools/release/check_contents.py looks for in a package)
const char* DevSwitch(const char* name) { return name ? std::getenv(name) : "fsw: development switches on"; }
bool DevSwitches() { return DevSwitch(nullptr) != nullptr; }
}  // namespace fsw
