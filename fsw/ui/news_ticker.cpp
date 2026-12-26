#include "ui/news_ticker.h"
#include "interface/crc.h"
#include "main/level.h"
#include "mmi/system.h"
#include "main/location.h"
#include "network/account.h"
#include "network/news.h"
#include "network/ticker.h"
#include "ui/ui_core.h"

#include <cmath>

namespace ui {
namespace {
constexpr float kBandHeight = 18.0f;    // UI units: the font's line and a little air
constexpr float kFade = 24.0f;          // the text fades out over this much at either end of the band
constexpr uint32_t kBand = 0xa0000000;  // the message boxes' translucent black
constexpr uint32_t kText = 0xffffffff;
constexpr uint32_t kRestartText = 0xffff4040;  // red (ZeroColor 0xAARRGGBB)

uint32_t WithAlpha(uint32_t colour, float a) {
    const auto alpha = uint32_t(std::lround(float(colour >> 24) * std::clamp(a, 0.0f, 1.0f)));
    return (colour & 0x00ffffffu) | alpha << 24;
}
}

namespace {
CountdownLine Countdown(int seconds, const char* now, const char* one, const char* more) {
    const int minutes = fsw::warriorspy::MinutesLeft(seconds);
    return {minutes == 0 ? now : minutes == 1 ? one : more, minutes};
}
std::u16string Plain(std::string_view text) { return {text.begin(), text.end()}; }
std::u16string PortText(const char* key, const std::u16string& first = {}, const std::u16string& second = {}) {
    const auto crc = CalcStrCRC(key);
    if (!LocationStringExists(crc)) return {};
    const char16_t* args[] = {first.c_str(), second.c_str()};
    char16_t text[400] = {};
    return LocationFormatStringArray(text, 400, LocationGetString(crc), args, 2) ? text : LocationGetString(crc);
}
std::u16string WhereToUpdate() {
    return PortText(fsw::warriorspy::WhereToUpdate() == fsw::warriorspy::UpdateFrom::GitHub ? "menu.port.online.UpdateGitHub"
                                                                                         : "menu.port.online.UpdateLauncher");
}
}

CountdownLine RestartText(int seconds) {
    return Countdown(seconds, "menu.port.online.RestartNow", "menu.port.online.RestartOne", "menu.port.online.Restart");
}
CountdownLine UpdateText(int seconds) {
    return Countdown(seconds, "menu.port.online.NewerNow", "menu.port.online.NewerOne", "menu.port.online.Newer");
}

std::u16string UpdateLine() {
    const auto release = fsw::warriorspy::AnnouncedRelease();
    if (!release || !release->seconds) return {};
    const auto line = UpdateText(*release->seconds);
    return PortText(line.key, Plain(release->version), Plain(std::to_string(line.minutes)));
}

std::u16string UpdateNotice() {
    const auto line = UpdateLine();
    return line.empty() ? line : line + u" " + WhereToUpdate();
}

std::u16string UpdateRequired() {
    const auto release = fsw::warriorspy::AnnouncedRelease();
    if (!release) return PortText("menu.port.accounts.Update");
    return PortText("menu.port.online.UpdateRequired", Plain(fsw::warriorspy::clientVersion()), Plain(release->version)) +
           u" " + WhereToUpdate();
}

NewsTicker::NewsTicker(std::shared_ptr<fsw::warriorspy::NewsFeed> f) : CUIControl(0), feed(std::move(f)) {
    font = CalcStrCRC("OCRAEXT12");
}

void NewsTicker::Render() {
    if (hidden || !feed) return;
    feed->shown();
    if (auto why = feed->error(); why != loggedError) {
        if (!why.empty()) MMI::BootLog("WarriorSpy news: %s", why.c_str());
        loggedError = std::move(why);
    }
    const FontRef f = FontSysGetFont(font);
    if (!f.font) return;
    const auto has = [&](char16_t c) { return f.font->hasGlyph(c); };
    if (auto text = feed->text(); text != message) {
        message = std::move(text);
        shown = fsw::ticker::Text(message, has);
        while (!shown.empty() && shown.back() == u' ') shown.pop_back();
        start = SysClock();
    }
    std::u16string restart;
    if (const auto left = feed->restartSeconds()) {
        const auto line = RestartText(*left);
        restart = PortText(line.key, Plain(std::to_string(line.minutes)));
        if (restart.empty()) restart = u"Server will restart in " + Plain(std::to_string(line.minutes)) + u" minutes";
    }
    // The countdowns change the texts every minute; they keep scrolling from where they are.
    const auto show = [&](std::u16string& on, uint32_t& since, std::u16string text) {
        for (char16_t& c : text)
            if (!has(c)) c = has(u'?') ? u'?' : u' ';
        if (on.empty()) since = SysClock();
        on = std::move(text);
    };
    show(restartShown, restartStart, std::move(restart));
    show(updateShown, updateStart, UpdateLine());
    if (shown.empty() && restartShown.empty() && updateShown.empty()) return;
    // The band spans the frame's top edge (the menu plane is wider and taller than the frame: the UI camera's
    // overscan), so it fits every output aspect: the shell stays 4:3 inside its pillar box.
    const Vec2 topLeft = UnprojectUi(0, 0), bottomRight = UnprojectUi(fsw::render::kFrameWidth, 0);
    const float left = topLeft.x, right = bottomRight.x, top = std::max(topLeft.y, 0.0f) + 1.0f;
    const float xs = ConvertPixelWidth(1), ys = ConvertPixelHeight(1);
    auto draw = [&](const std::u16string& line, float bandTop, uint32_t since, uint32_t colour) {
        const QuadCorner band[4] = {{left, bandTop, 0, 0}, {left, bandTop + kBandHeight, 0, 1},
                                    {right, bandTop + kBandHeight, 1, 1}, {right, bandTop, 1, 0}};
        DrawQuad(nullptr, band, kBand);
        const float textW = float(TextWidth(*f.font, line.c_str())) * xs;
        const float y = bandTop + (kBandHeight - float(f.font->headerByte(5)) * ys) * 0.5f;
        float x = left + fsw::ticker::Position(SysClock() - since, textW, right - left);
        // Glyphs inside the band, fading at its ends; runs of fully visible ones in one draw.
        size_t run = 0;
        float runX = x;
        auto flush = [&](size_t end) {
            if (end > run) DrawText(f, xs, ys, xs + xs, runX, y, line.c_str() + run, end - run, colour);
        };
        for (size_t i = 0; i < line.size(); ++i) {
            const float w = float(f.font->glyphW(line[i]).advance) * xs;
            const float edge = std::min(x - left, right - (x + w));
            if (edge < kFade) {
                flush(i);
                run = i + 1;
                runX = x + w;
                if (edge >= 0) DrawText(f, xs, ys, xs + xs, x, y, line.c_str() + i, 1, WithAlpha(colour, edge / kFade));
            }
            x += w;
        }
        flush(line.size());
    };
    float row = top;
    if (!shown.empty()) {
        draw(shown, row, start, kText);
        row += kBandHeight;
    }
    if (!restartShown.empty()) {
        draw(restartShown, row, restartStart, kRestartText);
        row += kBandHeight;
    }
    if (!updateShown.empty()) draw(updateShown, row, updateStart, kRestartText);
}

void AddNewsTicker(CUIMenu& menu, std::shared_ptr<fsw::warriorspy::NewsFeed> feed) {
    if (!feed) return;
    auto ticker = std::make_unique<NewsTicker>(std::move(feed));
    ticker->menu = &menu;
    ticker->crc = CalcStrCRC("NewsTicker");
    ticker->enabled = false;
    menu.controls.emplace_back(ticker->crc, std::move(ticker));
}
}
