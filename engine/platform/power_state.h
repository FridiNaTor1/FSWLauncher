#pragma once
// The battery, for the log of a headset's pictures (headset_log.h): its temperature in degrees Celsius, its charge in per cent and whether
// it is being charged (1), as "36.5,87,0". Only Android tells (GameActivity.powerState); it takes a question to the system, so it is not
// for the thread that makes the pictures.
#include <string>

namespace fsw::platform {
#ifdef __ANDROID__
std::string powerState();
#else
inline std::string powerState() { return ",,"; }
#endif
}  // namespace fsw::platform
