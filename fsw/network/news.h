#pragma once
// The online menus' news ticker (native addition; the PS2, PC and Xbox builds have no news or message-of-the-day
// service: notes/WARRIORSPY.md "News ticker"). The WarriorSpy server keeps one message that its admins set on the
// website (tools/warriorspy/webadmin.py); the client asks for it over the account channel (account.h newsRequest),
// so it comes from the pinned server key like a sign-in.
#include "network/warriorspy.h"

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace fsw::warriorspy {
class NewsFeed {
public:
    // Asks `address` when a menu first shows the ticker and every `refresh` while one keeps showing it.
    // `game`: the title whose news they are.
    explicit NewsFeed(std::string address = host, std::chrono::milliseconds refresh = std::chrono::seconds(60),
                      std::string_view game = title);
    ~NewsFeed();
    NewsFeed(const NewsFeed&) = delete;
    NewsFeed& operator=(const NewsFeed&) = delete;
    // A menu drew the ticker this frame (keeps the refresh going; nothing is fetched while no menu shows it).
    void shown();
    // The newest message (UTF-8; empty: none yet, the server has none, or it cannot be reached).
    std::string text() const;
    // The seconds until the restart the server announced (counting down locally between answers, 0 once due), or
    // nullopt when none is announced (the red line under the ticker: ui/news_ticker.h).
    std::optional<int> restartSeconds() const;
    // Why the last request failed (empty after an answer; the ticker logs it once).
    std::string error() const;
    // How many answers arrived (tests).
    uint32_t answers() const;

    struct State;  // (news.cpp: the worker's view)
private:
    std::shared_ptr<State> state;  // shared with the worker, which may still be inside a request at destruction
};

// The feed the online menus share (one worker per process while any menu holds it).
std::shared_ptr<NewsFeed> SharedNewsFeed(std::string_view game = title);

// The newest restart announcement any feed received in this process, as restartSeconds(); the online menus name a
// lost connection "the server is restarting" while one is due within RestartNear seconds.
std::optional<int> AnnouncedRestart();
inline constexpr int RestartNear = 120;

// A release newer than this build, as the server last named it: in the news, or when it refused a sign-in or a game.
// seconds: until it takes this build no more, counting down (0: it does not take it now); nullopt: it goes on taking it.
struct NewerRelease {
    std::string version;
    std::optional<int> seconds;
};
std::optional<NewerRelease> AnnouncedRelease();
// The server refused this build. `newest` may be empty, `oldest` is the oldest version it takes.
void NoteRefused(const std::string& newest, const std::string& oldest);
unsigned Refusals();  // how often it did in this run

// How a countdown is told: the minutes rounded up, 0 when the time is up.
constexpr int MinutesLeft(int seconds) { return seconds <= 0 ? 0 : (seconds + 59) / 60; }
// Where a player gets the new version from.
enum class UpdateFrom { Launcher, GitHub };
UpdateFrom WhereToUpdate();
}
