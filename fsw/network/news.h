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
    explicit NewsFeed(std::string address = host, std::chrono::milliseconds refresh = std::chrono::seconds(60));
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
std::shared_ptr<NewsFeed> SharedNewsFeed();

// The newest restart announcement any feed received in this process, as restartSeconds(); the online menus name a
// lost connection "the server is restarting" while one is due within RestartNear seconds.
std::optional<int> AnnouncedRestart();
inline constexpr int RestartNear = 120;
}
