#pragma once
// Opens a web link in the device's browser (both games' Discord pages, platform/discord_link.h). Desktop: SDL_OpenURL
// (the desktop's default handler); Android: GameActivity.openLink, an ACTION_VIEW intent (android/open_link.cpp); Vita:
// the system browser, the game is suspended meanwhile. Returns false when the platform refused it (no handler, no
// browser). May take a moment on the desktop (the handler is started as a process): call it off the frame's thread.

namespace fsw::platform {
bool openUrl(const char* url);
}
