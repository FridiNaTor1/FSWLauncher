#include "fswth/runtime/menu_text.h"

#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

#include "fswth/import/text.h"
#include "fswth/runtime/as_original.h"
#include "fswth/runtime/prompts.h"
#include "fswth/runtime/text_rules.h"
#include "th_text_game_ENG.h"
#include "th_text_game_FRE.h"
#include "th_text_game_GER.h"
#include "th_text_game_ITA.h"
#include "th_text_port_ENG.h"
#include "th_text_port_FRE.h"
#include "th_text_port_GER.h"
#include "th_text_port_ITA.h"

namespace fswth::menu_text {

struct Lines {
    std::unordered_map<uint32_t, std::u16string> all, keyboard;
};
static Lines g_LinesOf[LANGUAGE_COUNT];  // they stay: pages keep pointers to them
static TLanguage g_Language = LANGUAGE_NONE;

// UTF-8, `bEscapes`: with those of the tables; every text is in the basic plane
static std::u16string Decode(std::string_view s, bool bEscapes) {
    std::u16string out;
    for (size_t i = 0; i < s.size();) {
        const auto c = static_cast<unsigned char>(s[i]);
        const auto next = [&](size_t n) { return i + n < s.size() ? static_cast<unsigned char>(s[i + n]) & 0x3fu : 0u; };
        if (const size_t end = c == '{' ? s.find('}', i) : 0; end != std::string_view::npos && end > i + 2) {
            // a command or a key by its name: one character, as the console's buttons have
            const wchar code = prompts::GetCode(s.substr(i + 1, end - i - 1));
            out += code ? std::u16string{u'{', code, u'}'} : std::u16string();
            i = end + 1;
        } else if (bEscapes && c == '\\' && i + 1 < s.size()) {
            const char e = s[i + 1];
            out.push_back(e == 'n' ? u'\n' : e == 'r' ? u'\r' : e == 't' ? u'\t' : static_cast<char16_t>(e));
            i += 2;
        } else if (c < 0x80) {
            out.push_back(c);
            i++;
        } else if (c < 0xe0) {
            out.push_back(static_cast<char16_t>((c & 0x1fu) << 6 | next(1)));
            i += 2;
        } else {
            out.push_back(static_cast<char16_t>((c & 0xfu) << 12 | next(1) << 6 | next(2)));
            i += 3;
        }
    }
    return out;
}

static void Read(std::string_view table, Lines &lines) {
    constexpr std::string_view KEYBOARD = "@kbm";
    for (const bool bKeyboard : {false, true})
        for (std::string_view rest = table; !rest.empty();) {
            const size_t end = rest.find('\n');
            const std::string_view line = rest.substr(0, end);
            rest = end == std::string_view::npos ? std::string_view() : rest.substr(end + 1);
            const size_t tab = line.find('\t');
            if (line.empty() || line.front() == '#' || tab == std::string_view::npos)
                continue;
            std::string_view name = line.substr(0, tab);
            const std::string_view text = line.substr(tab + 1);
            if (name.ends_with(KEYBOARD) != bKeyboard)
                continue;
            if (bKeyboard)
                name.remove_suffix(KEYBOARD.size());
            const CRC key(std::string(name).c_str());
            if (!bKeyboard)
                lines.all[key.crc] = Decode(text, true);
            lines.keyboard[key.crc] = Decode(bKeyboard ? std::string(text) : text_rules::ChangeMenu(key, text, true), true);
        }
}

void Setup(TLanguage language) {
    if (language == g_Language)
        return;
    g_Language = language;
    auto &lines = g_LinesOf[language];
    if (!lines.all.empty())
        return;
    const auto Tables = [&](const auto &game, const auto &port) {
        Read({reinterpret_cast<const char *>(game), sizeof game}, lines);
        Read({reinterpret_cast<const char *>(port), sizeof port}, lines);
    };
    switch (language) {
    case LANGUAGE_ENGLISH: Tables(th_text_game_ENG, th_text_port_ENG); break;
    case LANGUAGE_GERMAN: Tables(th_text_game_GER, th_text_port_GER); break;
    case LANGUAGE_FRENCH: Tables(th_text_game_FRE, th_text_port_FRE); break;
    case LANGUAGE_ITALIAN: Tables(th_text_game_ITA, th_text_port_ITA); break;
    default: break;
    }
}

const wchar *Find(CRC key) {
    const auto &lines = prompts::IsKeyboard() ? g_LinesOf[g_Language].keyboard : g_LinesOf[g_Language].all;
    const auto line = lines.find(key.crc);
    return line == lines.end() ? nullptr : line->second.c_str();
}

// They stay: pages and the HUD keep pointers to them
static const wchar *Keep(std::string_view text) {
    static std::unordered_set<std::u16string> texts;
    return texts.insert(Decode(text, false)).first->c_str();
}

struct Changed {
    std::u16string source;
    const wchar *text[text_rules::DEVICES];
};

static text_rules::Device GetDevice() {
    return prompts::IsKeyboard() ? text_rules::KEYBOARD : prompts::IsTouch() ? text_rules::TOUCH : text_rules::CONTROLLER;
}

const wchar *ChangeInstalls(CRC key, const wchar *text, TLanguage language) {
    if (AsOriginal())
        return text;
    static std::unordered_map<uint32_t, Changed> cache;
    static TLanguage of = LANGUAGE_NONE;
    if (of != language) {
        cache.clear();
        of = language;
    }
    Changed &changed = cache[key.crc];
    if (!changed.text[0] || changed.source != text) {
        changed.source = text;
        const std::string source = import::ToUtf8(changed.source);
        for (int device = 0; device < text_rules::DEVICES; device++)
            changed.text[device] = Keep(text_rules::Change(key, source, language, static_cast<text_rules::Device>(device)));
    }
    return changed.text[GetDevice()];
}

const wchar *ChangeFilms(const wchar *text, TLanguage language) {
    if (AsOriginal())
        return text;
    // A subtitle is asked for with every picture
    static Changed changed;
    static TLanguage of = LANGUAGE_NONE;
    if (!changed.text[0] || of != language || changed.source != text) {
        changed.source = text;
        of = language;
        const std::string source = import::ToUtf8(changed.source);
        for (int device = 0; device < text_rules::DEVICES; device++)
            changed.text[device] = Keep(text_rules::ChangeFilm(source, language, device == text_rules::KEYBOARD));
    }
    return changed.text[GetDevice()];
}

}  // namespace fswth::menu_text
