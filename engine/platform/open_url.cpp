#include "platform/open_url.h"

#ifdef __vita__
#include <psp2/apputil.h>

#include <cstring>
#else
#include <SDL.h>
#endif

namespace fsw::platform {
#ifdef __vita__
bool openUrl(const char* url) {
    if (!url || !*url) return false;
    SceAppUtilInitParam init{};
    SceAppUtilBootParam boot{};
    sceAppUtilInit(&init, &boot);  // (already initialised is fine)
    SceAppUtilWebBrowserParam param{};
    param.str = url;
    param.strlen = std::strlen(url);
    return sceAppUtilLaunchWebBrowser(&param) >= 0;
}
#elif !defined(__ANDROID__)
bool openUrl(const char* url) { return url && *url && SDL_OpenURL(url) == 0; }
#endif
}
