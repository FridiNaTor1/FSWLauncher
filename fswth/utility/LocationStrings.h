#pragma once
#include <vector>

#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

enum TLanguage : int {
    LANGUAGE_NONE, LANGUAGE_ENGLISH, LANGUAGE_JAPANESE, LANGUAGE_GERMAN, LANGUAGE_FRENCH, LANGUAGE_SPANISH,
    LANGUAGE_ITALIAN, LANGUAGE_KOREAN, LANGUAGE_CHINESE, LANGUAGE_PORTUGUESE, LANGUAGE_COUNT,
};

struct UILine {
    CRC key;
    const wchar *text;
};

class CUITable {
public:
    void Init(wchar *data, int size);
    void Free();
    const UILine *FindLine(CRC);

    std::vector<UILine> _Lines;  // sorted by key; was {count, text} with the lines behind it in the pak
    std::vector<wchar> _Data;
};

const wchar *LocationGetString(const char *KeyName);
void LocationInit();
void LocationSetup(char *table);
void LocationCleanup();
TLanguage LocationCurrLanguage();
// What the console's own setting was, before LocationInit
void LocationSetConsoleLanguage(TLanguage Language);
void LocationSetLanguage(TLanguage Language);  // while the front end runs: the pages at once, the level's own texts when it is loaded
const char *LocationGetLanguageName(TLanguage Language);
const wchar *LocationGetString(CRC);
bool LocationStringExitsts(CRC);
bool LocationFormatStringArray(wchar *Dest, unsigned int DestSize, const wchar *Format, const wchar **Strings,
        unsigned int StringCount);

}  // namespace fswth
