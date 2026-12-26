// Tests for the game's text and movie tables (fsw/main/location, fsw/utility/direct_file; fsw/video/video_table):
// LocationFormatStringArray, the CDirectFile 8.3 name mapping, the video table lookups; with `--data` all five LNG
// files load through SetupLanguage and answer names the executable uses.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "interface/crc.h"
#include "interface/location_table.h"
#include "main/location.h"
#include "main/menu_text.h"
#include "main/sharp_fonts.h"
#include "utility/direct_file.h"
#include "video/video_table.h"

static int t_failures = 0;
static int t_checks = 0;
#define TCHECK(cond)                                                                   \
    do {                                                                               \
        ++t_checks;                                                                    \
        if (!(cond)) {                                                                 \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
            ++t_failures;                                                              \
        }                                                                              \
    } while (0)

static void testFormat() {
    char16_t out[64];
    const char16_t* args[] = {u"A", u"bc"};
    TCHECK(LocationFormatStringArray(out, 64, u"x%2y%1%%z", args, 2) && std::u16string(out) == u"xbcyA%z");
    TCHECK(LocationFormatStringArray(out, 64, u"plain", args, 0) && std::u16string(out) == u"plain");
    TCHECK(!LocationFormatStringArray(out, 4, u"abcdef", args, 0) && std::u16string(out) == u"abc");
    TCHECK(!LocationFormatStringArray(out, 64, u"end%", args, 2));
}

static void testNames() {
    TCHECK(CDirectFilePath("d:\\Language\\Text_Portuguese.lng") == "Language\\Text_Por.lng");
    TCHECK(std::string(LocationGetLanguageName(12)) == "Error");
    TCHECK(std::u16string(LocationGetString(CalcStrCRC("menu.x"))) == u"#UNINITIALIZED");  // before SetupLanguage
}

static void testServiceText() {
    constexpr char16_t label[] = u"GameSpy %1 GAMESPY FSW gamespy!";
    uint8_t table[22 + sizeof label] = {1,0,0,0, 1,0,0,0, sizeof label + 2,0,0,0, 7,0,0,0, 2};
    std::memcpy(table + 22, label, sizeof label);
    LocationOverridesSetup(table, sizeof table);
    TCHECK(std::u16string(LocationGetString(7)) == u"WarriorSpy %1 WarriorSpy WarriorSpy!");  // no "FSW WarriorSpy"
    TCHECK(std::memcmp(table + 22, label, sizeof label) == 0);
    LocationOverridesSetup(nullptr, 0);
    TCHECK(!LocationStringExists(7));
}

// The language without the PS2 language menu: fsw.ini's, else the system's, else English, else the first one.
static void testLanguagePick() {
    const std::vector<int> pal = {kLanguageEnglish, kLanguageFrench, kLanguageGerman, kLanguageSpanish, kLanguageItalian};
    TCHECK(PickLanguage(kLanguageGerman, kLanguageFrench, pal) == kLanguageGerman);
    TCHECK(PickLanguage(0, kLanguageFrench, pal) == kLanguageFrench);
    TCHECK(PickLanguage(0, 0, pal) == kLanguageEnglish);
    TCHECK(PickLanguage(kLanguageItalian, kLanguageGerman, {kLanguageEnglish}) == kLanguageEnglish);  // PS2 USA
    TCHECK(PickLanguage(0, kLanguageGerman, {kLanguageJapanese, kLanguageKorean}) == kLanguageJapanese);
    TCHECK(PickLanguage(0, 0, {}) == kLanguageEnglish);
    TCHECK(LanguageFromLocale("de_AT.UTF-8") == kLanguageGerman && LanguageFromLocale("FR") == kLanguageFrench);
    TCHECK(LanguageFromLocale("ja") == kLanguageJapanese && LanguageFromLocale("pt_BR") == 0 && LanguageFromLocale("") == 0);
    TCHECK(LanguageFromCode("spa") == kLanguageSpanish && std::string(LanguageCode(kLanguageKorean)) == "KOR");
    TCHECK(std::string(LanguageDisplayName(kLanguageFrench)) == "Fran\xC3\xA7" "ais");
    TCHECK(LocationFromUtf8("Fran\xC3\xA7" "ais \xE6\x97\xA5") == u"Français 日");
    TCHECK(LocationFromUtf8("a\xC3") == u"a\uFFFD" && LocationFromUtf8("\xF0\x9F\x98\x80") == u"\uFFFD");
    TCHECK(LocationToUtf8(LocationFromUtf8("Espa\xC3\xB1ol").c_str()) == "Espa\xC3\xB1ol");
}

static void testVideos() {
    using namespace fsw;
    const int a = FindVideo("attract3.stream");
    TCHECK(a >= 0 && std::string(kVideoTable[a].file) == "ATTRACT1.PSS" && kVideoTable[a].type == 0);
    TCHECK(VideoPssPath(kVideoTable[a], kLanguageGerman) == "cdrom0:\\VIDEO\\ATTRACTG.PSS;1");
    TCHECK(VideoPssPath(kVideoTable[a], kLanguageItalian) == "cdrom0:\\VIDEO\\ATTRACTI.PSS;1");
    TCHECK(VideoPssPath(kVideoTable[a], kLanguageEnglish) == "cdrom0:\\VIDEO\\ATTRACT1.PSS;1");
    const int t = FindVideo("THQ.STREAM");
    TCHECK(t >= 0 && VideoPssPath(kVideoTable[t], kLanguageGerman) == "cdrom0:\\VIDEO\\THQ.PSS;1");
    const int f1 = FindVideo("FSW1.STREAM"), f3 = FindVideo("FSW3.STREAM");
    TCHECK(f1 >= 0 && kVideoTable[f1].member == 16 && kVideoTable[f1].type == 1);
    TCHECK(f3 >= 0 && kVideoTable[f3].member < 0 && VideoPanelV0(kVideoTable[f3]) > 0.f);
    const int i = FindVideo("FSWINTRO.STREAM");
    TCHECK(i >= 0 && kVideoTable[i].member == 0 && kVideoTable[i].audio == 1);
    TCHECK(SeparateMovieName(kVideoTable[f1]) == "FSW1");
    TCHECK(SeparateMovieName(kVideoTable[FindVideo("FSW2.STREAM")]) == "FSW6");
    TCHECK(SeparateMovieName(kVideoTable[FindVideo("FSW4.STREAM")]) == "FSW5");
    TCHECK(SeparateMovieName(kVideoTable[FindVideo("THQ.STREAM")]) == "THQ");
    TCHECK(VideoStreamMember(kVideoTable[f1], false) == 16);
    TCHECK(VideoStreamMember(kVideoTable[f1], true) == 18);
    TCHECK(VideoStreamMember(kVideoTable[i], true) == 0);
    TCHECK(FindVideo("Punisher.stream") == -1);
    TCHECK(FindVideo("STALKER.stream") == -1);
    TCHECK(FindVideo("FSWCONCEPT.stream") >= 0);
    TCHECK(FindVideo("Training5.stream") >= 0);
    TCHECK(FindVideo("FSWOUTRO.stream") >= 0);
    TCHECK(FindVideo("NOPE.STREAM") == -1);
}

// The port's menu text tables (main/menu_text.h): every table parses, each language's port / ui table has the English
// table's keys / the same captions, only known tokens, and Find / Translate / Expand answer from the loaded language.
static void testMenuText() {
    namespace mt = fsw::menutext;
    std::map<std::string, std::set<std::string>> keys;
    std::map<std::string, int> rows;
    bool badToken = false;
    mt::ForEachTable([&](std::string_view name, std::string_view data) {
        auto& set = keys[std::string(name)];
        if (name.starts_with("say-")) return;  // (other tokens: the keyboard's commands)
        rows[std::string(name)] = mt::ParseTable(data, [&](std::string_view first, std::u16string text) {
            set.insert(std::string(first));
            for (size_t i = text.find(u'{'); i != std::u16string::npos; i = text.find(u'{', i + 1)) {
                const size_t close = text.find(u'}', i);
                const std::u16string t = close == std::u16string::npos ? u"" : text.substr(i + 1, close - i - 1);
                static const std::set<std::u16string> known = {
                    u"A", u"B", u"X", u"Y", u"OK", u"BACK", u"START", u"LB", u"RB", u"LT", u"RT", u"LSB", u"RSB",
                    u"SELECT", u"LS", u"RS", u"DPAD", u"DUP", u"DDOWN", u"DLEFT", u"DRIGHT", u"ACTION_BUTTON",
                    u"INDIRECT_FIRE", u"FACE", u"FACING"};
                if (!known.contains(t)) badToken = true;
            }
        });
    });
    TCHECK(!badToken);
    TCHECK(keys.size() == 32);
    TCHECK(rows["game-ENG"] > 500 && rows["game-FRE"] > 500 && rows["game-JPN"] > 400);
    TCHECK(rows["port-ENG"] > 50 && rows["ui-ENG"] == 0 && rows["ui-FRE"] > 50);
    for (const char* code : {"FRE", "GER", "SPA", "ITA", "JPN", "KOR", "RUS"}) {
        TCHECK(keys[std::string("port-") + code] == keys["port-ENG"]);
        const auto& captions = keys[std::string("ui-") + code];
        // (the languages the port added to the menus translate the control, voice and network captions too)
        const std::string_view language = code;
        const bool added = language == "RUS" || language == "JPN" || language == "KOR";
        const auto& required = keys[added ? "ui-RUS" : "ui-FRE"];
        TCHECK(std::includes(captions.begin(), captions.end(), required.begin(), required.end()));
        if (!added) TCHECK(captions.size() == required.size());
    }
    for (char16_t c : std::u16string_view(u"ЁёАБВГДЕЖЗИЙКЛМНОПРСТУФХЦЧШЩЪЫЬЭЮЯабвгдежзийклмнопрстуфхцчшщъыьэюя"))
        TCHECK(fsw::sharpfonts::HasCharacter(kLanguageRussian, c));
    TCHECK(keys["game-RUS"] == keys["game-ENG"]);
    TCHECK(LanguageFromLocale("ru_RU.UTF-8") == kLanguageRussian && LanguageFromCode("rus") == kLanguageRussian);
    mt::Setup(kLanguageRussian);
    TCHECK(std::u16string_view(mt::Tr(u"Co-op voice: Off")) == u"Чат выкл.");
    TCHECK(std::u16string_view(mt::Tr(u"Language")) == u"Язык");
    mt::Setup(kLanguageFrench);
    TCHECK(mt::Language() == kLanguageFrench);
    const char16_t* back = mt::Translate(std::string_view("Back"));
    TCHECK(back && std::u16string(back) == u"Retour");
    TCHECK(mt::Translate(std::string_view("No such caption")) == nullptr);
    TCHECK(std::u16string(mt::Tr(std::u16string(u"Quit"))) == u"Quitter");
    const char16_t* online = mt::Find(CalcStrCRC("menu.Shell.Options.OptionsMenu.XboxLive"));
    TCHECK(online && std::u16string(online) == u"En ligne");
    TCHECK(mt::Has(CalcStrCRC("menu.Shell.Options.OptionsMenu.XboxLive")));
    TCHECK(!mt::Has(CalcStrCRC("menu.no.such.key")));
    mt::SetLabeler([](std::u16string_view t) { return t == u"OK" ? std::u16string(u"Cross") : std::u16string(); });
    mt::SetLabelState(1);
    TCHECK(mt::Expand(u"Press {OK} or {Q}") == u"Press Cross or {Q}");
    const char16_t* lose = mt::Find(CalcStrCRC("menu.ingame.loseoption2"));
    TCHECK(lose && std::u16string(lose).find(u"Cross") != std::u16string::npos);
    mt::Setup(kLanguageEnglish);
    TCHECK(mt::Translate(std::string_view("Back")) == nullptr);  // (English captions are drawn as written)
    const char16_t* start = mt::Find(CalcStrCRC("menu.Intro.StartMenu.PressStartBegin"));
    TCHECK(start && std::u16string(start) == u"Press {START} to Begin");  // (no START label: the token stays)
    // the touch screen's wording (`@touch` rows, Android): wins while touch is in use, also over the keyboard's
    mt::SetTouch(true);
    const char16_t* touch = mt::Find(CalcStrCRC("menu.Intro.StartMenu.PressStartBegin"));
    TCHECK(touch && std::u16string(touch) == u"Touch the Screen to Begin");
    mt::SetKeyboard(true);
    touch = mt::Find(CalcStrCRC("menu.Intro.StartMenu.PressStartBegin"));
    TCHECK(touch && std::u16string(touch) == u"Touch the Screen to Begin");
    mt::SetKeyboard(false);
    mt::SetTouch(false);
    start = mt::Find(CalcStrCRC("menu.Intro.StartMenu.PressStartBegin"));
    TCHECK(start && std::u16string(start) == u"Press {START} to Begin");
    // a headset's: its controllers' wording or bare hands', over all others; a line without one of its own keeps them
    for (const auto& [headset, text] : {std::pair{mt::Headset::Controllers, u"Pull the Trigger to Begin"},
                                        {mt::Headset::Hands, u"Pinch Thumb and Index Finger to Begin"},
                                        {mt::Headset::None, u"Press {START} to Begin"}}) {
        mt::SetHeadset(headset);
        start = mt::Find(CalcStrCRC("menu.Intro.StartMenu.PressStartBegin"));
        TCHECK(start && std::u16string(start) == text);
        online = mt::Find(CalcStrCRC("menu.Shell.Options.OptionsMenu.XboxLive"));
        TCHECK(online && std::u16string(online) == u"Online");
    }
    // every language's port table has the title line for touch, for a headset's controllers and for bare hands
    int portTables = 0, touchTitles = 0;
    mt::ForEachTable([&](std::string_view name, std::string_view data) {
        if (!name.starts_with("port-")) return;
        ++portTables;
        mt::ParseTable(data, [&](std::string_view key, std::u16string text) {
            for (const char* end : {"@touch", "@vr", "@hands"})
                if (key == std::string("menu.Intro.StartMenu.PressStartBegin") + end && !text.empty()) ++touchTitles;
        });
    });
    TCHECK(portTables >= 8 && touchTitles == 3 * portTables);
    // lesson text: a level's key by its CRC (0x rows), the keyboard wording while keyboard and mouse are in use
    mt::SetLabeler([](std::u16string_view t) {
        return t == u"X" ? std::u16string(u"Square") : t == u"ACTION_BUTTON" ? std::u16string(u"the left mouse button")
                                                                              : std::u16string();
    });
    mt::SetLabelState(2);
    const char16_t* square = mt::Find(0x80b1b352u);
    TCHECK(square && std::u16string(square) == u"Press Square to display the fire sector cursor.");
    mt::SetKeyboard(true);
    const char16_t* mouse = mt::Find(0x80b1b352u);
    TCHECK(mouse && std::u16string(mouse) == u"Press the left mouse button to display the fire sector cursor.");
    const char16_t* gps = mt::Find(0x204e90c4u);  // (no keyboard row: the pad row, its tokens named for the keyboard)
    TCHECK(gps && std::u16string(gps).starts_with(u"Pressing {RT}"));
    mt::SetKeyboard(false);
    // a lesson's spoken line: the touch screen's names, the keys' names, the pad's own; the Xbox pad's X is another button
    const std::u16string go = u"Press the X button to send your team to the corner.", aim = u"Now press the X button and let's go.";
    TCHECK(mt::Spoken(kLanguageEnglish, false, go) == go);
    mt::SetKeyboard(true);
    TCHECK(mt::Spoken(kLanguageEnglish, false, go) == u"Press the left mouse button to send your team to the corner.");
    mt::SetTouch(true);
    TCHECK(mt::Spoken(kLanguageEnglish, false, go) == u"Tap GO to send your team to the corner.");
    TCHECK(mt::Spoken(kLanguageEnglish, true, u"Press A to send your team to the corner.") == u"Tap GO to send your team to the corner.");
    TCHECK(mt::Spoken(kLanguageEnglish, false, aim) == u"Now tap GO and let's go." && mt::Spoken(kLanguageEnglish, true, aim) == u"Now tap AIM and let's go.");
    TCHECK(mt::Spoken(kLanguageRussian, false, go) == go);
    mt::SetTouch(false);
    mt::SetKeyboard(false);
    bool keyboard = false;
    TCHECK(mt::KeyOf("0x80b1b352@kbm", &keyboard) == 0x80b1b352u && keyboard);
    TCHECK(mt::KeyOf("menu.Shell", &keyboard) == CalcStrCRC("menu.Shell") && !keyboard);
    mt::SetLabeler(nullptr);
    mt::Clear();
    TCHECK(mt::Find(CalcStrCRC("menu.Shell.Options.OptionsMenu.XboxLive")) == nullptr);
}

// The bundled CJK fonts (fsw/data/fonts/) hold every character of the Japanese / Korean menu tables; when this fails,
// run tools/fonts/build_fonts.py (it adds the new characters).
static void testFontCoverage() {
    namespace mt = fsw::menutext;
    std::u16string missing;
    mt::ForEachTable([&](std::string_view name, std::string_view data) {
        const bool jp = name.size() > 4 && name.substr(name.size() - 3) == "JPN";
        const bool kr = name.size() > 4 && name.substr(name.size() - 3) == "KOR";
        if (!jp && !kr) return;
        mt::ParseTable(data, [&](std::string_view, std::u16string text) {
            for (char16_t c : text)
                if (c > 0xff && (c < 0xd800 || c >= 0xe000) &&
                    !fsw::sharpfonts::HasCharacter(jp ? kLanguageJapanese : kLanguageKorean, c) &&
                    missing.find(c) == std::u16string::npos)
                    missing.push_back(c);
        });
    });
    if (!missing.empty()) std::fprintf(stderr, "font coverage: %s missing\n", LocationToUtf8(missing.c_str()).c_str());
    TCHECK(missing.empty());
    TCHECK(fsw::sharpfonts::CoversLanguage(kLanguageJapanese) && fsw::sharpfonts::CoversLanguage(kLanguageKorean));
}

// Line breaks in Japanese text: before every character but the 35 a line must not start with, and only when the
// language is Japanese (without a table loaded no text breaks there).
static void testLineBreaks() {
    LocationCleanup();
    TCHECK(LocationBreaksBefore(u'日', kLanguageJapanese, kLanguageJapanese) && LocationBreaksBefore(u'か', kLanguageJapanese, 0));
    for (char16_t c : std::u16string_view(u"。、ーっョ？”")) TCHECK(!LocationBreaksBefore(c, kLanguageJapanese, kLanguageJapanese));
    TCHECK(LocationBreaksBefore(u'日', kLanguageEnglish, kLanguageJapanese));   // Japanese lessons, English menus
    TCHECK(!LocationBreaksBefore(u'’', kLanguageEnglish, kLanguageJapanese));
    TCHECK(!LocationBreaksBefore(u'한', kLanguageKorean, kLanguageKorean) && !LocationBreaksBefore(u'한', kLanguageJapanese, kLanguageKorean));
    TCHECK(!LocationBreaksBefore(u'日', kLanguageEnglish, kLanguageEnglish) && !LocationBreaksBefore(u'A', kLanguageJapanese, 0));
}

int TextTests(int* checks) {
    testLineBreaks();
    testFontCoverage();
    testServiceText();
    testFormat();
    testNames();
    testLanguagePick();
    testMenuText();
    testVideos();
    *checks += t_checks;
    return t_failures;
}

// The install's five LNG files (BOLT path already set to the install).
int TextDataTests(int* checks) {
    int loaded = 0;
    for (int lang : {kLanguageEnglish, kLanguageGerman, kLanguageFrench, kLanguageSpanish, kLanguageItalian}) {
        LocationCleanup();
        const bool ok = SetupLanguage(lang);
        TCHECK(ok);
        if (!ok) continue;
        ++loaded;
        TCHECK(LocationCurrLanguage() == lang);
        const uint32_t k = CalcStrCRC("menu.Shell.Profile.SaveProfile");
        TCHECK(LocationStringExists(k) && LocationGetString(k)[0] != 0);
        TCHECK(!LocationStringExists(CalcStrCRC("no.such.string.name")));
        TCHECK(!SetupLanguage(lang));  // a set-up table refuses new data (LocationCleanup first)
    }
    LocationCleanup();
    std::printf("text data: %d LNG files loaded\n", loaded);
    TCHECK(loaded == 5);
    *checks += t_checks;
    return t_failures;
}
