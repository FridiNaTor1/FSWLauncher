#include "fswth/ui/menusystem/NewsTicker.h"

#include <algorithm>
#include <chrono>
#include <string_view>

#include "engine/once.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/network/CNetState.h"
#include "fswth/network/live_service.h"
#include "fswth/network/local_session.h"
#include "fswth/runtime/as_original.h"
#include "fswth/ui/menusystem/CMenuSystem.h"
#include "fswth/ui/menusystem/CShellHandler.h"
#include "fswth/ui/menusystem/PageDrawing.h"
#include "fswth/utility/LocationStrings.h"
#include "network/account.h"
#include "network/news.h"
#include "network/ticker.h"

namespace fswth::news_ticker {

namespace spy = fsw::warriorspy;
namespace draw = page_drawing;

namespace {

constexpr float BAND = 18.0f;
constexpr uint32_t RED = 0xffff5040;

struct Line {
    std::u16string text;
    uint32_t since = 0;

    void Set(std::u16string next, uint32_t now) {
        if (text.empty())
            since = now;  // a countdown's next minute goes on where the last one was
        text = std::move(next);
    }
};

struct State {
    std::string message;
    Line news, restart, update;
};

State &Get() {
    return fsw::Once([]() -> auto & {
        static State state;
        return state;
    });
}

std::u16string Widen(std::string_view text) {
    return {text.begin(), text.end()};
}

std::u16string Countdown(int seconds, const char *now, const char *one, const char *more, const std::u16string &version) {
    const int minutes = spy::MinutesLeft(seconds);
    const std::u16string number = Widen(std::to_string(minutes));
    const char *const key = minutes == 0 ? now : minutes == 1 ? one : more;
    return version.empty() ? draw::Get(key, number) : draw::Get(key, version, number);
}

// The server's message in letters that the font has. A button's name in braces would become its picture.
std::u16string Readable(const std::string &message) {
    CUIFont *const pFont = draw::GetFont();
    std::u16string text = fsw::ticker::Text(message, [pFont](char16_t c) { return pFont && pFont->HasChar(c); });
    std::ranges::replace(text, u'{', u'(');
    std::ranges::replace(text, u'}', u')');
    text.erase(text.find_last_not_of(u' ') + 1);
    return text;
}

}  // namespace

bool IsShown() {
    const CNetState &state = CNetState::Get();
    const enetstate page = state.GetState();
    return live_service::GetNews() && g_pShellHandler._bShellRunning && state._bNetworking && !state._bLAN
            && page != NETSTATE_LEAVEGAME && page != NETSTATE_SHELLLOAD && page != NETSTATE_SHELLLOADFADEOUT
            && page != NETSTATE_LEVELLOADING && !local_session::IsRunning() && !AsOriginal();
}

std::u16string UpdateLine() {
    const auto release = spy::AnnouncedRelease();
    if (!release || !release->seconds)
        return {};
    return Countdown(*release->seconds, "ui.port.news.newernow", "ui.port.news.newerone", "ui.port.news.newer",
            Widen(release->version));
}

std::u16string UpdateRequired(char16_t between) {
    const auto release = spy::AnnouncedRelease();
    if (!release)
        return draw::Get("ui.nwerrors.xonline_e_logon_update_required");
    const bool bGitHub = spy::WhereToUpdate() == spy::UpdateFrom::GitHub;
    return draw::Get("ui.port.news.own", Widen(spy::clientVersion())) + between
            + draw::Get("ui.port.news.needed", Widen(release->version)) + between + draw::Get(bGitHub ? "ui.port.news.github" : "ui.port.news.launcher");
}

void Render() {
    if (!IsShown())
        return;
    spy::NewsFeed &feed = *live_service::GetNews();
    feed.shown();
    State &s = Get();
    const auto now = static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
    if (std::string message = feed.text(); message != s.message) {
        s.message = std::move(message);
        s.news = {Readable(s.message), now};
    }
    const auto left = feed.restartSeconds();
    s.restart.Set(left ? Countdown(*left, "ui.port.news.restartnow", "ui.port.news.restartone", "ui.port.news.restart", {})
                       : std::u16string(), now);
    s.update.Set(UpdateLine(), now);
    // Over the whole width of the display, which the pages leave free at its top
    const float width = 640.0f * draw::GetWide(), edge = 320.0f - width * 0.5f;
    float top = 0.0f;
    for (const Line *const pLine : {&s.news, &s.restart, &s.update}) {
        if (pLine->text.empty())
            continue;
        draw::Fill(edge, top, width, BAND, draw::SHADE);
        const float length = draw::GetTextWidth(pLine->text);
        draw::Text(pLine->text, edge + fsw::ticker::Position(now - pLine->since, length, width), top + BAND * 0.5f, length + 1.0f,
                draw::Side::LEFT, pLine == &s.news ? draw::WHITE : RED);
        top += BAND;
    }
}

}  // namespace fswth::news_ticker
