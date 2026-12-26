// See platform.h: Linux, Windows and macOS.
#include "platform.h"

namespace fsw::ui::platform {
Metrics metrics() { return {}; }
void pickFile() {}
std::optional<Picked> picked() { return {}; }
std::optional<Copy> copying() { return {}; }
void cancelCopy() {}
void dropCopy() {}
std::string displayName(const std::string& path) { return path; }
void installUpdate(const std::string&) {}
std::string installState() { return {}; }
void openInstallSetting() {}
void keepAwake(bool) {}
void background() {}
bool takeContextLost() { return false; }
bool touch() { return false; }
}  // namespace fsw::ui::platform
