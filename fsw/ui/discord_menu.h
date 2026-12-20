#pragma once
// The port's "Join our Discord!" screen (owner 2026-12-17; no counterpart in the original): the Online menu's entry
// opens a page with the community's QR card (tools/brand/discord_qr.py -> fsw/ui/assets/discord-qr.png) large in
// the middle, and two buttons below it: Open Link (the link in the device's browser) and Back (the Online menu;
// the platform's back / cancel button does the same).
//
// The link opener is the runtime's (fsw/runtime/main.cpp: SDL_OpenURL on the desktop, an ACTION_VIEW intent on
// Android; vita_main.cpp: the system web browser). Without one the Open Link button is not shown. The call runs on a
// worker thread where the opener says so, so a slow desktop handler never holds up the frame; a failure shows
// "Could not open the link." (port text port.discord.openFailed) in the front end's message box.
#include <functional>

class CUIFunctionalButton;

namespace ui::discord {

inline constexpr const char* kUrl = "https://discord.gg/yAqEFXQV2f";

// opener(url): true when the platform accepted the link. `threaded`: call it on a worker thread.
using LinkOpener = std::function<bool(const char* url)>;
void SetLinkOpener(LinkOpener opener, bool threaded);
bool CanOpenLinks();

// The screen, its buttons in `style`'s art and font (the Online menu's entry). Back returns to the current menu.
void Open(const CUIFunctionalButton& style);

// Open Link's action: starts the opener (no-op while one still runs). Poll: true once the last attempt failed
// (cleared by the call); the screen asks every frame and shows the message.
void OpenLink();
bool TakeFailure();
// Waits for a running attempt (tests, shutdown).
void Finish();

}  // namespace ui::discord
