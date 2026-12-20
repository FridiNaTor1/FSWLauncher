#include "platform/open_url.h"

#include <SDL.h>

namespace fsw::platform {
#ifndef __ANDROID__
bool openUrl(const char* url) { return url && *url && SDL_OpenURL(url) == 0; }
#endif
}
