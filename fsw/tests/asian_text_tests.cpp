// Japanese and Korean text of one install: `asian_text_tests <environment variable naming the install>` (exit 77 when
// it is not set). Every language the install has loads; the bundled fonts hold every character of its tables and of the
// levels' subtitles; the disc's own font decodes; Japanese subtitles break into lines without spaces and no line
// starts with a character that must not (the Japanese disc's rule, LocationBreaksBefore).
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>
#include <vector>

#include "game/hud_widgets.h"
#include "game/objects.h"
#include "interface/asian_font.h"
#include "interface/font.h"
#include "interface/location_table.h"
#include "main/fswfile.h"
#include "main/level.h"
#include "main/location.h"
#include "main/mission_load.h"
#include "main/settings.h"
#include "main/sharp_fonts.h"
#include "mmi/system.h"
#include "utility/direct_file.h"
#include "utility/zero_file.h"

static int g_failures = 0;
#define CHECK(cond)                                                                 \
    do {                                                                            \
        if (!(cond)) {                                                              \
            ++g_failures;                                                           \
            std::fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); \
        }                                                                           \
    } while (0)

static uint32_t Word(const std::vector<uint8_t>& d, size_t at) {
    return at + 4 <= d.size() ? uint32_t(d[at]) | uint32_t(d[at + 1]) << 8 | uint32_t(d[at + 2]) << 16 | uint32_t(d[at + 3]) << 24 : 0;
}

// Every character of a language's own table (u32 count, two words, {key, offset}, UCS-2 strings).
static std::u16string TableText(int language) {
    CDirectFile file(LanguageFilePath(language).c_str(), true);
    std::vector<uint8_t> d(file.IsOpen() ? size_t(std::max(0l, file.GetSize())) : 0);
    if (d.empty() || file.Read(d.data(), uint32_t(d.size())) != long(d.size())) return {};
    std::u16string text;
    for (size_t at = 12 + 8 * size_t(Word(d, 0)); at + 2 <= d.size(); at += 2)
        text.push_back(char16_t(d[at] | d[at + 1] << 8));
    return text;
}

static void NeedCharacters(int language, const std::u16string& text, std::set<char16_t>& missing) {
    for (char16_t c : text)
        if (c > 0xff && (c < 0xd800 || c >= 0xe000) && !fsw::sharpfonts::HasCharacter(language, c)) missing.insert(c);
}

int main(int argc, char** argv) {
    const char* root = argc > 1 ? std::getenv(argv[1]) : nullptr;
    if (!root || !*root) {
        std::printf("asian_text_tests: %s not set, skipped\n", argc > 1 ? argv[1] : "no variable");
        return 77;
    }
    MMI::SetBOLTPath(root);
    MMI::SetBootLogSink([](const char* line) { if (std::getenv("ASIAN_TEXT_LOG")) std::fprintf(stderr, "%s\n", line); });
    ResetFSWFileSystem();
    // every install offers these three: its own tables, or the menus' text over the one it has
    const auto available = AvailableLanguages();
    for (int language : {kLanguageEnglish, kLanguageJapanese, kLanguageKorean}) {
        CHECK(std::ranges::find(available, language) != available.end());
        LocationCleanup();
        CHECK(SetupLanguage(language) && LocationCurrLanguage() == language);
    }
    int own = 0;
    for (int language : {kLanguageJapanese, kLanguageKorean}) {
        LocationCleanup();
        CSettings::Get()->language = language;  // (what a mission load sets up again)
        if (!SetupLanguage(language) || LocationTableLanguage() != language) continue;
        ++own;
        const char* name = LocationGetLanguageName(language);
        std::set<char16_t> missing;
        const std::u16string table = TableText(language);
        CHECK(table.size() > 20000);
        NeedCharacters(language, table, missing);
        const auto file = LocationLanguageFont(language);
        AsianFont font;
        const bool decoded = !file.empty() && font.Read(file.data(), file.size());
        CHECK(!file.empty() && decoded != (file.size() < 0x20000));  // (the PC's files have no picture)
        size_t strings = 0, wrapped = 0, lines = 0;
        for (const char* level : {"training1", "Chapter1_1", "Chapter1_2", "Chapter2_1", "Chapter2_2", "Chapter3_1", "Chapter3_2",
                                  "Chapter4_1", "Chapter4_2", "Chapter5_1", "Chapter6_1", "Chapter6_2"}) {
            GameState state;
            if (!LoadLevel(GetPakFilePath(level).c_str(), state)) {
                CHECK(!"level loads");
                continue;
            }
            InitLevel();
            const auto* lip = ZeroFile::FindMemFile((std::string(name) + ".lip").c_str());
            CHECK(lip != nullptr);
            const Font* hud = fsw::game::HUDInfoText().font.font;
            if (!hud && !CurrentLevel()->fonts.empty()) hud = &CurrentLevel()->fonts.front().font;
            const uint32_t count = lip ? uint32_t(lip->data[0] | lip->data[1] << 8) : 0;
            std::set<std::u16string> seen;
            for (uint32_t i = 0; i < count; ++i) {
                const uint8_t* record = lip->data + 4 + 12 * size_t(i);
                const std::u16string text = fsw::game::SubtitleFromLip(lip->data, lip->size, record[0] | record[1] << 8);
                if (text.empty() || !seen.insert(text).second) continue;
                ++strings;
                NeedCharacters(language, text, missing);
                char16_t out[2048];
                unsigned used = 0;
                constexpr int kWidth = 300;
                CHECK(hud && fsw::game::HUDWordWrap(hud, text.c_str(), kWidth, out, 2048, &used));
                std::u16string joined, original;
                for (unsigned at = 0, from = 0; hud && at < used;) {
                    const std::u16string line = out + at;
                    // (after a space a line may start with anything)
                    const auto place = text.find(line, from);
                    if (at && language == kLanguageJapanese && !line.empty() && line[0] > 0xff && !LocationBreaksBefore(line[0]) &&
                        place != text.npos && place && text[place - 1] != u' ' && text[place - 1] != u'\t') {
                        std::fprintf(stderr, "%s\n", LocationToUtf8(text.c_str()).c_str());
                        CHECK(!"a line starts with a character that must not");
                    }
                    from = unsigned(place == text.npos ? from : place + line.size());
                    joined += line;
                    at += unsigned(line.size()) + 1;
                    ++lines;
                }
                for (auto* s : {&joined, &original}) {
                    if (s == &original) original = text;
                    std::erase_if(*s, [](char16_t c) { return c == u' ' || c == u'\t'; });
                }
                CHECK(joined == original);
                ++wrapped;
            }
            FreeLevel();
        }
        std::string list;
        for (char16_t c : missing) list += LocationToUtf8(std::u16string(1, c).c_str());
        if (!missing.empty())
            std::fprintf(stderr, "%s: %zu characters missing (tools/fonts/build_fonts.py --cjk --text %s:<file>): %s\n", name,
                         missing.size(), LanguageCode(language), list.c_str());
        CHECK(missing.empty());
        CHECK(strings > 500);
        CHECK(lines > wrapped + wrapped / 10);
        std::printf("%s: table %zu characters, font %zu characters, %zu subtitles, %zu wrapped into %zu lines\n", name, table.size(),
                    font.Count(), strings, wrapped, lines);
    }
    CHECK(own > 0);
    std::printf("%d failures\n", g_failures);
    return g_failures ? 1 : 0;
}
