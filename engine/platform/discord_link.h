#pragma once
// "Open Link" of both games' Discord pages: the link and its opener, which the runtime sets (fsw::platform::openUrl; none:
// the pages have no such button). It runs on a worker thread where the opener says so: a slow desktop handler never holds
// up the frame.
#include <functional>

namespace fsw::discord {

inline constexpr const char* kUrl = "https://discord.gg/yAqEFXQV2f";

// opener(url): true when the platform accepted the link. `threaded`: call it on a worker thread.
using LinkOpener = std::function<bool(const char* url)>;
void SetLinkOpener(LinkOpener opener, bool threaded);
// The platform's own. Dev (screen checks): FSW_DEV_OPEN_URL=ok / fail answers so without opening anything.
void SetLinkOpener(bool (*platformOpener)(const char* url));
bool CanOpenLinks();

// Starts the opener (no-op while one still runs)
void OpenLink();
// True once the last attempt failed (cleared by the call): the page asks every frame and shows the message.
bool TakeFailure();
// Waits for a running attempt (tests, shutdown).
void Finish();

}  // namespace fsw::discord
