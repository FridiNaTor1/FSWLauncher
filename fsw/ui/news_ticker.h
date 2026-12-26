#pragma once
// The online menus' news ticker (native addition, notes/WARRIORSPY.md "News ticker"): the WarriorSpy server's
// message scrolling right to left in a dark band along the top edge of the sign-in, lobby and game-list menus. The
// original has no such widget on any platform (no news / message-of-the-day service in the PS2, PC or Xbox shells),
// so it is drawn in the shell's own style: the menus' OCRAEXT12 font, white with the static text's outline, the
// message boxes' translucent black. Scrolling is time-based on the menu clock: ticker::kSpeed UI units (pixels of the
// 640-wide menu, network/ticker.h) per second, one pixel per frame at the 60 Hz design rate.
// A restart the server announced (tools/warriorspy/updater.py; NewsFeed::restartSeconds) scrolls in red in a second
// band directly under the message (in the message's place when there is none): "Server will restart in N minutes",
// counting down, in the game's language (port text menu.port.online.Restart*). Under it, in red too: a new release is out and
// this build is refused in N minutes, or is refused already (menu.port.online.Newer*; network/news.h AnnouncedRelease).
#include "ui/ui_menu.h"

#include <cstdint>
#include <memory>
#include <string>

namespace fsw::warriorspy { class NewsFeed; }

namespace ui {
// A countdown's text key and its minutes (rounded up; 0: it is due) for `seconds` left.
struct CountdownLine {
    const char* key;
    int minutes;
};
CountdownLine RestartText(int seconds);
CountdownLine UpdateText(int seconds);
// The line about a release that this build is refused for, now or soon; empty without one. For a box: the same with
// where to get it, and what a refused player reads.
std::u16string UpdateLine();
std::u16string UpdateNotice();
std::u16string UpdateRequired();

class NewsTicker final : public CUIControl {
public:
    explicit NewsTicker(std::shared_ptr<fsw::warriorspy::NewsFeed> feed);
    std::unique_ptr<CUIControl> Clone() const override { return {}; }
    bool ShouldBlink() const override { return false; }
    void Render() override;
    // The text drawn now (tests): the message, the restart line and the release's (empty: none).
    const std::u16string& Shown() const { return shown; }
    const std::u16string& RestartShown() const { return restartShown; }
    const std::u16string& UpdateShown() const { return updateShown; }

private:
    std::shared_ptr<fsw::warriorspy::NewsFeed> feed;
    std::string message, loggedError;
    std::u16string shown, restartShown, updateShown;
    uint32_t start = 0, restartStart = 0, updateStart = 0;
};
// The ticker for a WarriorSpy menu, placed along the top edge (no-op without a feed).
void AddNewsTicker(CUIMenu& menu, std::shared_ptr<fsw::warriorspy::NewsFeed> feed);
}
