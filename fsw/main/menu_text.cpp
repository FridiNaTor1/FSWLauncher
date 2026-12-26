#include "main/menu_text.h"

#include <algorithm>
#include <map>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "interface/crc.h"
#include "interface/location_table.h"
#include "main/location.h"

#include "text_game_ENG.h"
#include "text_game_FRE.h"
#include "text_game_GER.h"
#include "text_game_SPA.h"
#include "text_game_ITA.h"
#include "text_game_JPN.h"
#include "text_game_KOR.h"
#include "text_game_RUS.h"
#include "text_port_ENG.h"
#include "text_port_FRE.h"
#include "text_port_GER.h"
#include "text_port_SPA.h"
#include "text_port_ITA.h"
#include "text_port_JPN.h"
#include "text_port_KOR.h"
#include "text_port_RUS.h"
#include "text_say_ENG.h"
#include "text_say_FRE.h"
#include "text_say_GER.h"
#include "text_say_SPA.h"
#include "text_say_ITA.h"
#include "text_say_JPN.h"
#include "text_say_KOR.h"
#include "text_say_RUS.h"
#include "text_ui_ENG.h"
#include "text_ui_FRE.h"
#include "text_ui_GER.h"
#include "text_ui_SPA.h"
#include "text_ui_ITA.h"
#include "text_ui_JPN.h"
#include "text_ui_KOR.h"
#include "text_ui_RUS.h"

namespace fsw::menutext {
namespace {

struct Embedded {
    const char* name;
    int language;
    int kind;  // 0 game, 1 port, 2 ui, 3 say
    const unsigned char* data;
    size_t size;
};
#define FSW_TEXT(kind, index, code, language) \
    {#kind "-" #code, language, index, text_##kind##_##code, sizeof text_##kind##_##code}
#define FSW_TEXTS(code, language) \
    FSW_TEXT(game, 0, code, language), FSW_TEXT(port, 1, code, language), FSW_TEXT(ui, 2, code, language), \
    FSW_TEXT(say, 3, code, language)
const Embedded kTables[] = {
    FSW_TEXTS(ENG, kLanguageEnglish), FSW_TEXTS(FRE, kLanguageFrench), FSW_TEXTS(GER, kLanguageGerman),
    FSW_TEXTS(SPA, kLanguageSpanish), FSW_TEXTS(ITA, kLanguageItalian), FSW_TEXTS(JPN, kLanguageJapanese),
    FSW_TEXTS(KOR, kLanguageKorean), FSW_TEXTS(RUS, kLanguageRussian),
};
#undef FSW_TEXTS
#undef FSW_TEXT

int sLanguage = 0;
std::unordered_map<uint32_t, std::u16string> sKeys;         // port over game
std::unordered_map<uint32_t, std::u16string> sKeyboard;     // "<name>@kbm" rows: the wording for keyboard and mouse
bool sKeyboardVariant = false;
std::unordered_map<uint32_t, std::u16string> sTouch;        // "<name>@touch" rows: the wording on the touch screen
bool sTouchVariant = false;
std::unordered_map<uint32_t, std::u16string> sWorn[2];      // "<name>@vr", "<name>@hands": a headset's controllers, bare hands
Headset sHeadset = Headset::None;
std::unordered_map<std::u16string, std::u16string> sNative;  // English caption -> translation
// Expanded copies of texts with tokens, per label state; node-based so pointers stay valid until Clear.
std::map<std::pair<uint32_t, uint32_t>, std::u16string> sExpanded;
Labeler sLabeler;
uint32_t sLabelState = 0;

std::u16string Unescape(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '\\' || i + 1 >= s.size()) {
            out.push_back(s[i]);
            continue;
        }
        const char c = s[++i];
        out.push_back(c == 'n' ? '\n' : c == 'r' ? '\r' : c == 't' ? '\t' : c);
    }
    return LocationFromUtf8(out);
}

bool HasToken(const std::u16string& s) {
    const size_t open = s.find(u'{');
    return open != std::u16string::npos && s.find(u'}', open) != std::u16string::npos;
}

}  // namespace

uint32_t KeyOf(std::string_view name, bool* keyboard) {
    *keyboard = name.size() > 4 && name.substr(name.size() - 4) == "@kbm";
    if (*keyboard) name.remove_suffix(4);
    if (name.size() == 10 && name.substr(0, 2) == "0x") {  // a key without a known name: its CRC in hex
        uint32_t v = 0;
        bool ok = true;
        for (char c : name.substr(2)) {
            const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
            ok = ok && d >= 0;
            v = v << 4 | uint32_t(d < 0 ? 0 : d);
        }
        if (ok) return v;
    }
    const std::string s(name);
    return CalcStrCRC(s.c_str());
}

int ParseTable(std::string_view data, const std::function<void(std::string_view, std::u16string)>& row) {
    int rows = 0;
    while (!data.empty()) {
        const size_t end = data.find('\n');
        std::string_view line = data.substr(0, end);
        data = end == std::string_view::npos ? std::string_view() : data.substr(end + 1);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (line.empty() || line.front() == '#') continue;
        const size_t tab = line.find('\t');
        if (tab == std::string_view::npos || tab == 0) continue;
        row(line.substr(0, tab), Unescape(line.substr(tab + 1)));
        ++rows;
    }
    return rows;
}

void ForEachTable(const std::function<void(std::string_view, std::string_view)>& fn) {
    for (const Embedded& t : kTables) fn(t.name, std::string_view(reinterpret_cast<const char*>(t.data), t.size));
}

void Clear() {
    sLanguage = 0;
    sKeys.clear();
    sKeyboard.clear();
    sTouch.clear();
    for (auto& rows : sWorn) rows.clear();
    sNative.clear();
    sExpanded.clear();
}

void Setup(int language) {
    Clear();
    for (int kind = 0; kind < 3; ++kind) {
        for (const Embedded& t : kTables) {
            if (t.language != language || t.kind != kind) continue;
            sLanguage = language;
            ParseTable(std::string_view(reinterpret_cast<const char*>(t.data), t.size),
                       [kind](std::string_view first, std::u16string text) {
                           if (kind == 2) {
                               sNative[Unescape(first)] = std::move(text);
                           } else {
                               bool keyboard = false;
                               auto* rows = &sKeys;
                               for (const auto& [end, own] : {std::pair{"@touch", &sTouch}, {"@vr", &sWorn[0]}, {"@hands", &sWorn[1]}})
                                   if (first.ends_with(end)) first.remove_suffix(std::string_view(end).size()), rows = own;
                               const uint32_t key = KeyOf(first, &keyboard);
                               (keyboard ? sKeyboard : *rows)[key] = std::move(text);  // (port wins)
                           }
                       });
        }
    }
}

int Language() { return sLanguage; }

void SetLabeler(Labeler labeler) { sLabeler = std::move(labeler); }
void SetLabelState(uint32_t state) { sLabelState = state; }
void SetKeyboard(bool keyboard) { sKeyboardVariant = keyboard; }
void SetTouch(bool touch) { sTouchVariant = touch; }
void SetHeadset(Headset headset) { sHeadset = headset; }
Headset InHeadset() { return sHeadset; }

std::u16string Expand(std::u16string_view text) {
    std::u16string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == u'{' && sLabeler) {
            const size_t close = text.find(u'}', i);
            if (close != std::u16string_view::npos && close - i <= 24) {
                std::u16string label = sLabeler(text.substr(i + 1, close - i - 1));
                if (!label.empty()) {
                    out += label;
                    i = close;
                    continue;
                }
            }
        }
        out.push_back(text[i]);
    }
    return out;
}

std::u16string Spoken(int language, bool xbox, std::u16string line) {
    // (a headset has its own words, which know one pad's names: game/lesson_vr.h, wording)
    const bool worn = sHeadset != Headset::None;
    if (worn ? !xbox || language != kLanguageEnglish : !sTouchVariant && !sKeyboardVariant) return line;
    std::string spoken = LocationToUtf8(line.c_str());  // as the rows after the @xbox ones look for their words
    const auto meant = [&](std::string_view words) {
        if (words == "*") return true;
        if (words == "@xbox") return xbox;
        for (size_t at = 0; at < words.size();) {
            const size_t end = std::min(words.size(), words.find(';', at));
            if (spoken.find(words.substr(at, end - at)) != spoken.npos) return true;
            at = end + 1;
        }
        return false;
    };
    for (const Embedded& t : kTables) {
        if (t.language != language || t.kind != 3) continue;
        ParseTable(std::string_view(reinterpret_cast<const char*>(t.data), t.size), [&](std::string_view words, std::u16string row) {
            if (!meant(words) || (worn && words != "@xbox")) return;
            const size_t touch = row.find(u'|');
            if (touch == 0 || touch == row.npos) return;
            const size_t keys = std::min(row.size(), row.find(u'|', touch + 1));
            std::u16string to = sTouchVariant || keys == row.size() ? row.substr(touch + 1, keys - touch - 1) : row.substr(keys + 1);
            if (to == u"-") return;
            to = Expand(to);
            row.resize(touch);
            for (size_t i = line.find(row); i != line.npos; i = line.find(row, i + to.size())) line.replace(i, row.size(), to);
            if (words == "@xbox") spoken = LocationToUtf8(line.c_str());
        });
    }
    return line;
}

const char16_t* Find(uint32_t key) {
    // The wording for what the player has in hand, also of a line that is the install's own otherwise (nullptr: that one answers). The label state
    // differs per device, so the cached expansions keep apart.
    const auto* rows = &sKeys;
    unsigned variant = 0;
    const auto* worn = sHeadset == Headset::None ? nullptr : &sWorn[sHeadset == Headset::Hands];
    if (worn && worn->contains(key)) rows = worn, variant = 2 + unsigned(sHeadset);
    else if (sTouchVariant && sTouch.contains(key)) rows = &sTouch, variant = 2;
    else if (!sTouchVariant && sKeyboardVariant && sKeyboard.contains(key)) rows = &sKeyboard, variant = 1;
    const auto it = rows->find(key);
    if (it == rows->end()) return nullptr;
    if (!HasToken(it->second)) return it->second.c_str();
    auto& expanded = sExpanded[{key, sLabelState * 5u + variant}];
    if (expanded.empty()) expanded = Expand(it->second);
    return expanded.c_str();
}

bool Has(uint32_t key) { return sKeys.contains(key); }

const char16_t* Translate(std::u16string_view english) {
    if (sNative.empty() || english.empty()) return nullptr;
    const auto it = sNative.find(std::u16string(english));
    return it == sNative.end() ? nullptr : it->second.c_str();
}

const char16_t* Translate(std::string_view english) {
    if (sNative.empty() || english.empty()) return nullptr;
    return Translate(LocationFromUtf8(english));
}

}  // namespace fsw::menutext
