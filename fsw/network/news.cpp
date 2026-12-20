#include "network/news.h"
#include "network/account.h"
#include "network/socket.h"

#include <algorithm>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace fsw::warriorspy {
using SteadyClock = std::chrono::steady_clock;

struct NewsFeed::State {
    std::mutex mutex;
    std::condition_variable wake;
    std::string address, text;
    std::chrono::milliseconds refresh;
    SteadyClock::time_point lastShown{}, nextFetch{};
    uint32_t answers = 0;
    std::string error;  // the last request's failure (empty after an answer)
    std::optional<SteadyClock::time_point> restart;  // the announced restart
    bool stop = false;
};

namespace {
// A menu counts as showing the ticker for this long after its last frame.
constexpr auto kShownGrace = std::chrono::seconds(2);
// After a failed request (no network, server down) ask again sooner than the refresh.
constexpr auto kRetry = std::chrono::seconds(15);

std::mutex announcedMutex;
std::optional<SteadyClock::time_point> announced;

std::optional<int> SecondsUntil(const std::optional<SteadyClock::time_point>& at) {
    if (!at) return std::nullopt;
    const auto left = std::chrono::ceil<std::chrono::seconds>(*at - SteadyClock::now()).count();
    return int(std::max<int64_t>(0, left));
}

void run(std::shared_ptr<NewsFeed::State> s) {
    std::unique_lock lock(s->mutex);
    while (!s->stop) {
        const auto now = SteadyClock::now();
        const bool visible = s->lastShown != SteadyClock::time_point{} && now - s->lastShown <= kShownGrace;
        if (!visible) {
            s->wake.wait(lock);
            continue;
        }
        if (now < s->nextFetch) {
            s->wake.wait_until(lock, s->nextFetch);
            continue;
        }
        const std::string address = s->address;
        lock.unlock();
        std::optional<News> reply;
        bool failed = false;
        try {
            const std::string server = addressText(resolveAddress(address, 0));
            reply = newsRequest(server, address, title);
        } catch (const std::exception& e) {
            failed = true;  // keep the last message
            s->error = e.what();
        }
        lock.lock();
        if (!failed) {
            s->error.clear();
            s->text = reply ? std::move(reply->text) : std::string();
            s->restart.reset();
            if (reply && reply->restartSeconds >= 0)
                s->restart = SteadyClock::now() + std::chrono::seconds(reply->restartSeconds);
            {
                std::lock_guard announce(announcedMutex);
                announced = s->restart;
            }
            ++s->answers;
        }
        s->nextFetch = SteadyClock::now() + (failed ? std::min<SteadyClock::duration>(kRetry, s->refresh) : s->refresh);
    }
}
}

NewsFeed::NewsFeed(std::string address, std::chrono::milliseconds refresh) : state(std::make_shared<State>()) {
    state->address = std::move(address);
    state->refresh = refresh;
    // Detached: a request in flight (up to its 10 s limit) must not hold up the menu that closes the feed.
    std::thread(run, state).detach();
}

NewsFeed::~NewsFeed() {
    std::lock_guard lock(state->mutex);
    state->stop = true;
    state->wake.notify_all();
}

void NewsFeed::shown() {
    std::lock_guard lock(state->mutex);
    const bool wasHidden = state->lastShown == SteadyClock::time_point{} ||
                           SteadyClock::now() - state->lastShown > kShownGrace;
    state->lastShown = SteadyClock::now();
    if (wasHidden) state->wake.notify_all();
}

std::string NewsFeed::text() const {
    std::lock_guard lock(state->mutex);
    return state->text;
}

std::optional<int> NewsFeed::restartSeconds() const {
    std::lock_guard lock(state->mutex);
    return SecondsUntil(state->restart);
}

std::optional<int> AnnouncedRestart() {
    std::lock_guard lock(announcedMutex);
    // A restart long past (the feed not asked since) no longer explains a lost connection.
    if (announced && SteadyClock::now() > *announced + std::chrono::minutes(10)) return std::nullopt;
    return SecondsUntil(announced);
}

std::string NewsFeed::error() const {
    std::lock_guard lock(state->mutex);
    return state->error;
}

uint32_t NewsFeed::answers() const {
    std::lock_guard lock(state->mutex);
    return state->answers;
}

std::shared_ptr<NewsFeed> SharedNewsFeed() {
    static std::mutex mutex;
    static std::weak_ptr<NewsFeed> shared;
    std::lock_guard lock(mutex);
    auto feed = shared.lock();
    if (!feed) shared = feed = std::make_shared<NewsFeed>();
    return feed;
}
}
