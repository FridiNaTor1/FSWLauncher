#include "ui/news_ticker.h"
#include "interface/crc.h"
#include "main/level.h"
#include "mmi/system.h"
#include "main/location.h"
#include "network/news.h"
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

std::u16string TickerText(std::string_view s, const std::function<bool(char16_t)>& has) {
    std::u16string out;
    const char16_t unknown = has(u'?') ? u'?' : u' ';
    for (size_t i = 0; i < s.size();) {
        const auto c = uint8_t(s[i]);
        uint32_t cp = 0;
        size_t n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
        bool valid = n != 0 && i + n <= s.size();
        if (valid) {
            cp = n == 1 ? c : c & (0xff >> (n + 1));
            for (size_t k = 1; k < n; ++k) {
                const auto d = uint8_t(s[i + k]);
                if ((d & 0xc0) != 0x80) valid = false;
                cp = cp << 6 | (d & 0x3f);
            }
            static constexpr uint32_t least[] = {0, 0, 0x80, 0x800, 0x10000};
            if (cp < least[n] || (cp >= 0xd800 && cp <= 0xdfff)) valid = false;
        }
        i += valid ? n : 1;
        if (!valid || cp > 0xffff) out += unknown;
        else if (cp < 0x20 || cp == 0x7f || (cp >= 0x80 && cp < 0xa0) || cp == 0xa0) out += u' ';
        else out += has(char16_t(cp)) ? char16_t(cp) : unknown;
    }
    return out;
}

float TickerPosition(uint32_t elapsedMs, float textWidth, float bandWidth) {
    const float cycle = bandWidth + textWidth;
    if (cycle <= 0) return bandWidth;
    return bandWidth - std::fmod(float(elapsedMs) * kTickerSpeed / 1000.0f, cycle);
}

RestartLine RestartText(int seconds) {
    if (seconds <= 0) return {"menu.port.online.RestartNow", 0};
    const int minutes = (seconds + 59) / 60;
    return {minutes <= 1 ? "menu.port.online.RestartOne" : "menu.port.online.Restart", minutes};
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
        shown = TickerText(message, has);
        while (!shown.empty() && shown.back() == u' ') shown.pop_back();
        start = SysClock();
    }
    std::u16string restart;
    if (const auto left = feed->restartSeconds()) {
        const auto line = RestartText(*left);
        const auto key = CalcStrCRC(line.key);
        const std::u16string minutes = [&] {
            std::u16string out;
            for (char c : std::to_string(line.minutes)) out += char16_t(c);
            return out;
        }();
        const char16_t* args[] = {minutes.c_str()};
        char16_t text[256] = {};
        if (LocationStringExists(key) && LocationFormatStringArray(text, 256, LocationGetString(key), args, 1))
            restart = text;
        else
            restart = u"Server will restart in " + minutes + u" minutes";
        // Through the font's glyph check like the message (a language whose font lacks a character).
        std::string utf8;
        for (char16_t c : restart) {
            if (c < 0x80) utf8 += char(c);
            else if (c < 0x800) utf8 += char(0xc0 | c >> 6), utf8 += char(0x80 | (c & 0x3f));
            else utf8 += char(0xe0 | c >> 12), utf8 += char(0x80 | ((c >> 6) & 0x3f)), utf8 += char(0x80 | (c & 0x3f));
        }
        restart = TickerText(utf8, has);
    }
    // The countdown changes the text every minute; it keeps scrolling from where it is.
    if (restart.empty()) restartShown.clear();
    else if (restartShown.empty()) restartStart = SysClock();
    if (!restart.empty()) restartShown = std::move(restart);
    if (shown.empty() && restartShown.empty()) return;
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
        float x = left + TickerPosition(SysClock() - since, textW, right - left);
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
    if (!restartShown.empty()) draw(restartShown, row, restartStart, kRestartText);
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
