#pragma once
// The online menus' news ticker (native addition, notes/WARRIORSPY.md "News ticker"): the WarriorSpy server's
// message scrolling right to left in a dark band along the top edge of the sign-in, lobby and game-list menus. The
// original has no such widget on any platform (no news / message-of-the-day service in the PS2, PC or Xbox shells),
// so it is drawn in the shell's own style: the menus' OCRAEXT12 font, white with the static text's outline, the
// message boxes' translucent black. Scrolling is time-based on the menu clock: kTickerSpeed UI units (pixels of the
// 640-wide menu) per second, one pixel per frame at the 60 Hz design rate.
// A restart the server announced (tools/warriorspy/updater.py; NewsFeed::restartSeconds) scrolls in red in a second
// band directly under the message (in the message's place when there is none): "Server will restart in N minutes",
// counting down, in the game's language (port text menu.port.online.Restart*).
#include "ui/ui_menu.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace fsw::warriorspy { class NewsFeed; }

namespace ui {
inline constexpr float kTickerSpeed = 60.0f;  // UI units per second
// The message as the font draws it: UTF-8 decoded, whitespace and control characters as spaces, a character the font
// cannot draw (`has` false; also beyond the BMP or malformed UTF-8) as '?'.
std::u16string TickerText(std::string_view utf8, const std::function<bool(char16_t)>& has);
// The text's left edge, relative to the band's left, `elapsedMs` after it entered at the right edge; it leaves at
// the left and enters again at the right.
float TickerPosition(uint32_t elapsedMs, float textWidth, float bandWidth);
// The restart line's text key and its minutes (rounded up) for `seconds` left: Restart (%1 minutes), RestartOne
// (one minute or less) or RestartNow (due).
struct RestartLine {
    const char* key;
    int minutes;
};
RestartLine RestartText(int seconds);

class NewsTicker final : public CUIControl {
public:
    explicit NewsTicker(std::shared_ptr<fsw::warriorspy::NewsFeed> feed);
    std::unique_ptr<CUIControl> Clone() const override { return {}; }
    bool ShouldBlink() const override { return false; }
    void Render() override;
    // The text drawn now (tests): the message and the restart line (empty: none).
    const std::u16string& Shown() const { return shown; }
    const std::u16string& RestartShown() const { return restartShown; }

private:
    std::shared_ptr<fsw::warriorspy::NewsFeed> feed;
    std::string message, loggedError;
    std::u16string shown, restartShown;
    uint32_t start = 0, restartStart = 0;
};
// The ticker for a WarriorSpy menu, placed along the top edge (no-op without a feed).
void AddNewsTicker(CUIMenu& menu, std::shared_ptr<fsw::warriorspy::NewsFeed> feed);
}
