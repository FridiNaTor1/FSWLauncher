#include "fswth/utility/LocationStrings.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/runtime/files.h"
#include "fswth/runtime/menu_text.h"
#include "fswth/runtime/missing.h"
#include "fswth/loadsave/CProfile.h"
#include "fswth/main/LoadPAK.h"

namespace fswth {

static const char *s_LanguageFiles[10] = {"Error", "English", "Japanese", "German", "French",
        "Spanish", "Italian", "Korean", "Chinese", "Portuguese"};
static CUITable *g_UITable;
static TLanguage s_CurrLanguage = LANGUAGE_NONE;
static TLanguage s_ConsoleLanguage = LANGUAGE_NONE;  // was XGetLanguage()

void LocationSetConsoleLanguage(TLanguage Language) {
    s_ConsoleLanguage = Language;
}

// size 0: no texts, every line is null
void CUITable::Init(wchar *data, int size) {
    _Data.clear();
    if (size > 0)
        _Data.assign(data, data + size / 2);
    _Data.push_back(0);
    const wchar *text = _Data.data(), *end = text + _Data.size();
    for (UILine &line : _Lines) {
        line.text = size > 0 && text < end ? text : nullptr;
        if (text < end)
            text += str::Len(text) + 1;
    }
}

void CUITable::Free() {
    _Data.clear();
    for (UILine &line : _Lines)
        line.text = nullptr;
}

static int CmpUILines(const void *line1, const void *line2) {
    const CRC &a = static_cast<const UILine *>(line1)->key, &b = static_cast<const UILine *>(line2)->key;
    return a < b ? -1 : b < a;
}

const wchar *LocationGetString(const char *KeyName) {
    return LocationGetString(CRC(KeyName));
}

const UILine *CUITable::FindLine(CRC key) {
    const UILine line = {key, nullptr};
    return static_cast<const UILine *>(std::bsearch(&line, _Lines.data(), _Lines.size(), sizeof(UILine), CmpUILines));
}

// The language of the console, as far as the disc has it. Ours comes from the settings (fsw_install.ini's language
// or the menu's); us.sku, europe.sku and german.sku are the discs' marks.
void LocationInit() {
    const TLanguage console = s_ConsoleLanguage;
    s_CurrLanguage = LANGUAGE_ENGLISH;
    if (!files::Exists("D:\\us.sku") && !files::Exists("D:\\europe.sku") && files::Exists("D:\\german.sku")) {
        g_defaultProfanity = false;
        g_defaultGore = false;
        g_defaultSubTitles = true;
        s_CurrLanguage = LANGUAGE_GERMAN;
        return;
    }
    if (console == LANGUAGE_GERMAN || console == LANGUAGE_FRENCH || console == LANGUAGE_ITALIAN) {
        g_defaultSubTitles = true;
        s_CurrLanguage = console;
    }
}

void LocationSetup(char *table) {
    char name[128];
    std::snprintf(name, sizeof name, "%s.ui", LocationGetLanguageName(s_CurrLanguage));
    if (!TMPFileExists(CRC(name)))
        std::snprintf(name, sizeof name, "English.ui");
    menu_text::Setup(s_CurrLanguage);
    static CUITable uiTable;
    g_UITable = &uiTable;
    // {count, 0}, {key, 0} x count
    int32_t count;
    std::memcpy(&count, table, 4);
    uiTable._Lines.assign(static_cast<size_t>(count), {});
    for (int i = 0; i < count; i++)
        std::memcpy(&uiTable._Lines[static_cast<size_t>(i)].key.crc, table + 8 + i * 8, 4);
    ZeroFile file(name, "rb");
    uiTable.Init(reinterpret_cast<wchar *>(file.GetBuffer()), file.Size());
}

void LocationCleanup() {
    if (g_UITable)
        g_UITable->Free();
}

TLanguage LocationCurrLanguage() {
    return s_CurrLanguage;
}

void LocationSetLanguage(TLanguage Language) {
    s_ConsoleLanguage = s_CurrLanguage = Language;
    menu_text::Setup(Language);
}

const char *LocationGetLanguageName(TLanguage Language) {
    return s_LanguageFiles[Language >= 0 && Language < LANGUAGE_COUNT ? Language : 0];
}

const wchar *LocationGetString(CRC KeyCRC) {
    if (const wchar *own = menu_text::Find(KeyCRC))
        return own;
    const UILine *line = g_UITable ? g_UITable->FindLine(KeyCRC) : nullptr;
    if (!line || !line->text || !*line->text)
        missing::Note(line ? missing::EMPTY_TEXT : missing::TEXT, KeyCRC.crc);
    return line && line->text ? menu_text::ChangeInstalls(KeyCRC, line->text, s_CurrLanguage) : u"";
}

bool LocationStringExitsts(CRC KeyCRC) {
    return menu_text::Find(KeyCRC) || (g_UITable && g_UITable->FindLine(KeyCRC));
}

// "%1".."%9" are the strings, "%%" a percent sign. False: it did not fit, or the format ends in a "%".
bool LocationFormatStringArray(wchar *Dest, unsigned int DestSize, const wchar *Format, const wchar **Strings,
        unsigned int StringCount) {
    if (!Dest || !DestSize)
        return false;
    *Dest = 0;
    if (!Format || !Strings)
        return false;
    StringCount = std::min(StringCount, 9u);
    wchar *const end = Dest + DestSize;
    for (; *Format; Format++) {
        if (*Format == '%') {
            Format++;
            if (!*Format) {
                *Dest = 0;
                return false;
            }
            if (*Format >= '1' && *Format <= '9') {
                const unsigned int index = *Format - u'1';
                for (const wchar *s = index < StringCount ? Strings[index] : nullptr; s && *s; s++) {
                    *Dest++ = *s;
                    if (Dest >= end) {
                        end[-1] = 0;
                        return false;
                    }
                }
                continue;
            }
        }
        *Dest++ = *Format;
        if (Dest >= end) {
            end[-1] = 0;
            return false;
        }
    }
    *Dest = 0;
    return true;
}

}  // namespace fswth
