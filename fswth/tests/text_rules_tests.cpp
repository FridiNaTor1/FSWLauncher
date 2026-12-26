// The rules for the lessons' and hints' texts (runtime/text_rules.h) over the texts of an install: every sentence that names
// a stick, a trigger, a button or a key has to be known to a rule. Those that are not are listed by their keys.
//
//   th_text_rules_tests [<install>...]                 FSW_TEST_TH_INSTALL without one
//   th_text_rules_tests --table <language> <file>...   "key TAB text" lines, as th-dump writes them
//   ... --print                                        and every changed text; not for a file that is committed
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <regex>
#include <set>
#include <string>
#include <vector>

#include "fswth/import/campaign.h"
#include "fswth/import/ps2disc.h"
#include "fswth/import/text.h"
#include "fswth/import/wld.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/text_rules.h"
#include "interface/crc.h"

using namespace fswth;
namespace fs = std::filesystem;

static int g_failures, g_checked, g_paks;
static bool g_print;

struct Words {
    const char *name;
    TLanguage language;
    const char *pad;       // what no text may say to somebody with a controller, whatever its make
    const char *keyboard;  // and with the keyboard
};
constexpr const char *CODES = R"(<|\{[^{}]{1}\})";
constexpr Words WORDS[] = {
        {"English", LANGUAGE_ENGLISH, "mouse|gamepad|[Cc]lick|thumbstick|analog|trigger|L3|(the|Press) (SELECT|BACK)\\b|directional button",
                "thumbstick|analog|trigger|D-pad|gamepad|button|(the|Press) (SELECT|BACK)\\b|Pull (and|\\{)|L3"},
        {"German", LANGUAGE_GERMAN, "Maus|Gamepad|[Kk]lick|Ministick|Analog|Schalter|SELECT(?! LZ)|\\bBACK\\b|Richtungstaste|L3",
                "[Ss]tick|Steuerkreuz|Schalter|Gamepad|-Taste\\b|[Rr]ichtungstaste|SELECT(?! LZ)|\\bBACK\\b|\\} zieh|Ziehen Sie|Ziehen und|L3"},
        {"French", LANGUAGE_FRENCH, "souris|manette|[Cc]liqu|stick|gâchette|SELECT(?! LZ)|\\bBACK\\b|touche (dir|L3)",
                "stick|gâchette|BMD|manette|bouton|touches? dir|SELECT(?! LZ)|\\bBACK\\b|\\{\\{|sur sur"},
        {"Italian", LANGUAGE_ITALIAN, "mouse|gamepad|clic|levetta|grilletto|SELECT(?! LZ)|\\bBACK\\b|tast[oi] dir|L3",
                "levetta|grilletto|tast[oi] (dir|[A-Z])|gamepad|pulsante|SELECT(?! LZ)|\\bBACK\\b|L3"}};
// A PC's code for a key
constexpr const char *PC_CODES = R"(<[LR]S>|\{[%&^ESFNP]\})";

// What a touch screen doesn't have
constexpr const char *NO_FINGER = R"([Ss]tick\b|levetta|D-pad|Steuerkreuz|BMD|<[LR]S>|\{(wheel|left_click|right_click)\})";

// Not shown by the port: the PlayStation's own pages; the menus' texts are the port's
static bool IsOurs(const std::string &name) {
    if (name.find(' ') != std::string::npos)  // a voice line
        return false;
    for (const char *other : {"ui.", "code.", "radar.", "z_ps2ui"})
        if (name.starts_with(other))
            return false;
    return true;
}

static void Check(const Words &words, const std::string &name, const std::string &text) {
    static std::map<const char *, std::regex> regexes;
    const auto Finds = [](const char *pattern, const std::string &s) {
        return std::regex_search(s, regexes.try_emplace(pattern, pattern).first->second);
    };
    const bool bFilm = name.starts_with("battledrill") && name.find(' ') != std::string::npos;
    if (!bFilm && !IsOurs(name))
        return;
    const auto Change = [&](text_rules::Device device) {
        return bFilm ? text_rules::ChangeFilm(text, words.language, device == text_rules::KEYBOARD) : text_rules::Change(CRC(name.c_str()), text, words.language, device);
    };
    const std::string pad = Change(text_rules::CONTROLLER), keyboard = Change(text_rules::KEYBOARD), touch = Change(text_rules::TOUCH);
    if (pad == text && keyboard == text && !Finds(words.pad, text) && !Finds(words.keyboard, text))
        return;
    g_checked++;
    if (g_print)
        std::printf("%s\t%s\n%s@kbm\t%s\n%s@touch\t%s\n", name.c_str(), pad.c_str(), name.c_str(), keyboard.c_str(), name.c_str(), touch.c_str());
    if (Finds(words.pad, pad) || Finds(PC_CODES, pad)) {
        std::printf("%s: no rule for %s (controller)\n", words.name, name.c_str());
        g_failures++;
    }
    if (Finds(words.keyboard, keyboard) || Finds(CODES, keyboard)) {
        std::printf("%s: no rule for %s (keyboard)\n", words.name, name.c_str());
        g_failures++;
    }
    // Its buttons are the controller's, its finger points
    const std::string finger = std::regex_replace(touch, std::regex(R"(\{mouse\})"), "");  // drawn as a finger
    if (Finds(words.pad, finger) || Finds(NO_FINGER, finger) || Finds(PC_CODES, finger)) {
        std::printf("%s: no rule for %s (touch)\n", words.name, name.c_str());
        g_failures++;
    }
}

static bool CheckTable(const char *language, const char *file) {
    for (const Words &words : WORDS)
        if (std::string_view(words.name) == language) {
            std::ifstream in(file);
            for (std::string line; std::getline(in, line);)
                if (const size_t tab = line.find('\t'); tab != std::string::npos && line.find('\t', tab + 1) == std::string::npos)
                    Check(words, line.substr(0, tab), line.substr(tab + 1));
            return true;
        }
    return false;
}

// The menus' pak and the levels of the campaigns, from the folder of an Xbox or a PC copy or a PS2 disc's archive
static bool CheckInstall(const fs::path &root) {
    std::set<std::string> levels = {"shell"};
    for (const std::string &campaign : import::ReadCampaignList(import::ReadInstalled(root, "campaigns/campaigns.ini"))) {
        const std::vector<uint8_t> data = import::ReadInstalled(root, "campaigns/" + campaign);
        import::CampaignFile file;
        if (file.read(data))
            for (const auto &level : file.levels)
                levels.insert(fs::path(std::string(import::FixedString(level.file))).stem().string());
    }
    bool bAny = false;
    for (const std::string &level : levels) {
        const std::vector<uint8_t> bytes = import::ReadInstalled(root, "chapters/" + level + ".pak");
        if (bytes.empty())
            continue;
        import::WldPak pak;
        std::string message;
        if (!pak.load(bytes, &message)) {
            std::printf("%s: %s\n", level.c_str(), message.c_str());
            g_failures++;
            continue;
        }
        g_paks++;
        bAny = true;
        std::map<uint32_t, std::string> names;
        for (const auto &name : pak.names())
            names.emplace(CRC(std::string(name).c_str()).crc, name);
        for (const Words &words : WORDS) {
            import::UIText texts;
            if (!import::ReadUIText(pak, words.name, texts))
                continue;
            for (const auto &[key, text] : texts.lines)
                if (const auto name = names.find(key); name != names.end())
                    Check(words, name->second, import::ToUtf8(text));
            import::MovieText films;
            if (!import::ReadMovieText(pak, words.name, films))
                continue;
            for (int drill = 1; drill <= 19; drill++) {
                const std::string name = (drill < 10 ? "battledrill_0" : "battledrill_") + std::to_string(drill);
                if (const auto *film = films.find(CRC(name.c_str()).crc))
                    for (const auto &line : film->lines)
                        Check(words, name + " " + std::to_string(line.time), import::ToUtf8(line.text));
            }
        }
    }
    return bAny;
}

int main(int argc, char **argv) {
    std::vector<const char *> installs;
    bool bAny = false;
    for (int i = 1; i < argc; i++)
        g_print |= std::string_view(argv[i]) == "--print";
    for (int i = 1; i < argc; i++) {
        if (std::string_view(argv[i]) == "--print")
            continue;
        if (std::string_view(argv[i]) == "--table" && i + 2 < argc) {
            const char *language = argv[++i];
            for (; i + 1 < argc && argv[i + 1][0] != '-'; i++)
                bAny |= CheckTable(language, argv[i + 1]);
        } else {
            installs.push_back(argv[i]);
        }
    }
    if (const char *install = std::getenv("FSW_TEST_TH_INSTALL"); install && installs.empty() && !bAny)
        installs.push_back(install);
    for (const char *install : installs)
        bAny |= CheckInstall(install);
    if (!bAny) {
        std::puts("skipped: no install (FSW_TEST_TH_INSTALL)");
        return 77;
    }
    std::printf("%d paks, %d texts with controls, %d without a rule\n", g_paks, g_checked, g_failures);
    return g_failures != 0;
}
