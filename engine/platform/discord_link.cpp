#include "platform/discord_link.h"

#include <atomic>
#include <string_view>
#include <thread>
#include <utility>

#include "dev_switch.h"
#include "mmi/system.h"

namespace fsw::discord {
namespace {

LinkOpener gOpener;
bool gThreaded = false;

// One attempt at a time. The worker only touches the atomics; the log and the message are the main thread's.
struct Attempt {
    std::thread worker;
    std::atomic<bool> running{false};
    std::atomic<int> result{0};  // 0 none, 1 opened, 2 failed
    ~Attempt() {
        if (worker.joinable()) worker.join();
    }
};
Attempt& State() {
    static Attempt attempt;
    return attempt;
}

}  // namespace

void SetLinkOpener(LinkOpener opener, bool threaded) {
    Finish();
    gOpener = std::move(opener);
    gThreaded = threaded;
}

void SetLinkOpener(bool (*platformOpener)(const char* url)) {
#ifdef __vita__
    SetLinkOpener(platformOpener, false);  // only asks the system to switch to the browser
#else
    if (const char* dev = DevSwitch("FSW_DEV_OPEN_URL"); dev && *dev) {
        const bool ok = std::string_view(dev) == "ok";
        SetLinkOpener([ok](const char*) { return ok; }, true);
    } else {
        SetLinkOpener(platformOpener, true);
    }
#endif
}

bool CanOpenLinks() { return bool(gOpener); }

void OpenLink() {
    Attempt& a = State();
    if (!gOpener || a.running) return;
    if (a.worker.joinable()) a.worker.join();
    MMI::BootLog("Discord: opening %s", kUrl);
    a.running = true;
    auto run = [&a, opener = gOpener] {
        bool ok = false;
        try {
            ok = opener(kUrl);
        } catch (...) {
            ok = false;
        }
        a.result = ok ? 1 : 2;
        a.running = false;
    };
    if (gThreaded) a.worker = std::thread(std::move(run));
    else run();
}

bool TakeFailure() {
    const int result = State().result.exchange(0);
    if (result) MMI::BootLog("Discord: the link %s", result == 1 ? "was opened" : "could not be opened");
    return result == 2;
}

void Finish() {
    Attempt& a = State();
    if (a.worker.joinable()) a.worker.join();
}

}  // namespace fsw::discord
