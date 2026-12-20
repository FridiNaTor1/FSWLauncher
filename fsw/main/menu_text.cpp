#include "main/menu_text.h"

#include <map>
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
    int kind;  // 0 game, 1 port, 2 ui
    const unsigned char* data;
    size_t size;
};
#define FSW_TEXT(kind, index, code, language) \
    {#kind "-" #code, language, index, text_##kind##_##code, sizeof text_##kind##_##code}
#define FSW_TEXTS(code, language) \
    FSW_TEXT(game, 0, code, language), FSW_TEXT(port, 1, code, language), FSW_TEXT(ui, 2, code, language)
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
                               const bool touch = first.size() > 6 && first.substr(first.size() - 6) == "@touch";
                               if (touch) first.remove_suffix(6);
                               const uint32_t key = KeyOf(first, &keyboard);
                               (touch ? sTouch : keyboard ? sKeyboard : sKeys)[key] = std::move(text);  // (port wins)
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

const char16_t* Find(uint32_t key) {
    auto it = sKeys.find(key);
    if (it == sKeys.end()) return nullptr;
    // the keyboard wording when the player uses keyboard and mouse (the label state differs per device, so the
    // cached expansions keep apart)
    unsigned variant = 0;
    if (sTouchVariant) {
        if (const auto t = sTouch.find(key); t != sTouch.end()) it = t, variant = 2;
    } else if (sKeyboardVariant) {
        if (const auto kb = sKeyboard.find(key); kb != sKeyboard.end()) it = kb, variant = 1;
    }
    if (!HasToken(it->second)) return it->second.c_str();
    auto& expanded = sExpanded[{key, sLabelState * 3u + variant}];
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
