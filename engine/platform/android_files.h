#pragma once
#ifdef __ANDROID__
#include <SDL_system.h>

#include <cstdlib>

namespace fsw::platform {

// The app's private files, $XDG_DATA_HOME, which the activity has set. A translated library (ARM on an x86 emulator) has
// an environment of its own and does not see it.
inline void setFilesFolder() {
    if (const char* files = SDL_AndroidGetInternalStoragePath(); files && !std::getenv("XDG_DATA_HOME")) setenv("XDG_DATA_HOME", files, 1);
}

}  // namespace fsw::platform
#endif
