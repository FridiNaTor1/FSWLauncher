// See upgrade.h.
#include "upgrade.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <map>
#include <memory>
#include <set>

#include "assets/vfs.h"
#include "epilogue3.h"
#include "folder_lock.h"
#include "platform/fs_util.h"
#include "platform/settings_ini.h"
#include "platform/sha256.h"
#include "prepare.h"
#include "xbox_manifest.h"

namespace fsw::install {
namespace {
std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
    return out;
}
}  // namespace

// ---------------------------------------------------------------- releases and levels
std::span<const Release> releases() {
    static constexpr auto th = [](size_t i) { return thReleases()[i].platform == ThRelease::Platform::Pc     ? Family::Pc
                                                     : thReleases()[i].platform == ThRelease::Platform::Xbox ? Family::Xbox
                                                                                                             : Family::Ps2; };
    static const Release table[] = {
        {"ps2-eu", "PS2 Europe (review build)", Family::Ps2, &defaultManifest},
        {"ps2-eu-retail", "PS2 Europe", Family::Ps2, &ps2PalManifest},
        {"ps2-usa", "PS2 USA", Family::Ps2, &ps2UsaManifest},
        {"ps2-japan", "PS2 Japan", Family::Ps2, &ps2JapanManifest},
        {"ps2-korea", "PS2 Korea", Family::Ps2, &ps2KoreaManifest},
        {"pc", "PC (Steam / GOG)", Family::Pc, &pcManifest},
        {"xbox-eu10", "Xbox Europe 1.0", Family::Xbox, [] () -> const Manifest& { return kXboxReleases[0].manifest; }},
        {"xbox-eu11", "Xbox Europe 1.1", Family::Xbox, [] () -> const Manifest& { return kXboxReleases[1].manifest; }},
        {"xbox-usa", "Xbox USA", Family::Xbox, [] () -> const Manifest& { return kXboxReleases[2].manifest; }},
        {"xbox-asia", "Xbox Asia", Family::Xbox, [] () -> const Manifest& { return kXboxReleases[3].manifest; }},
#define TH_RELEASE(i) {thReleases()[i].folder, thReleases()[i].manifest.disc.title, th(i), [] () -> const Manifest& { return thReleases()[i].manifest; }}
        TH_RELEASE(0), TH_RELEASE(1), TH_RELEASE(2), TH_RELEASE(3), TH_RELEASE(4),
        TH_RELEASE(5), TH_RELEASE(6), TH_RELEASE(7), TH_RELEASE(8), TH_RELEASE(9),
#undef TH_RELEASE
    };
    return table;
}
const Release* releaseOf(const Manifest& manifest) {
    for (const Release& r : releases())
        if (&r.manifest() == &manifest) return &r;
    return nullptr;
}
const Release* releaseById(std::string_view id) {
    for (const Release& r : releases())
        if (id == r.id) return &r;
    return nullptr;
}

const LevelInfo kLevels[kLevelCount] = {
    {"Training1", "Training", "Chapters/Training1.PAK", "CINEMATI/TRAIN1.CIN"},
    {"Chapter1_1", "Chapter 1", "Chapters/Chapter1_1.PAK", "CINEMATI/CHAP1_1.CIN"},
    {"Chapter1_2", "Chapter 2", "Chapters/Chapter1_2.PAK", "CINEMATI/CHAP1_2.CIN"},
    {"Chapter2_1", "Chapter 3", "Chapters/Chapter2_1.PAK", "CINEMATI/CHAP2_1.CIN"},
    {"Chapter2_2", "Chapter 4", "Chapters/Chapter2_2.PAK", "CINEMATI/CHAP2_2.CIN"},
    {"Chapter3_1", "Chapter 5", "Chapters/Chapter3_1.PAK", "CINEMATI/CHAP3_1.CIN"},
    {"Chapter3_2", "Chapter 6", "Chapters/Chapter3_2.PAK", "CINEMATI/CHAP3_2.CIN"},
    {"Chapter4_1", "Chapter 7", "Chapters/Chapter4_1.PAK", "CINEMATI/CHAP4_1.CIN"},
    {"Chapter4_2", "Chapter 8", "Chapters/Chapter4_2.PAK", "CINEMATI/CHAP4_2.CIN"},
    {"Chapter5_1", "Chapter 9", "Chapters/Chapter5_1.PAK", "CINEMATI/CHAP5_1.CIN"},
    {"Chapter6_1", "Chapter 10", "Chapters/Chapter6_1.PAK", "CINEMATI/CHAP6_1.CIN"},
    {"Chapter6_2", "Chapter 11", "Chapters/Chapter6_2.PAK", "CINEMATI/CHAP6_2.CIN"},
    {"Epilogue1", "Epilogue 1", "Chapters/DL1.PAK", "CINEMATI/DL1.CIN"},
    {"Epilogue2", "Epilogue 2", "Chapters/DL2.PAK", "CINEMATI/DL2.CIN"},
    {"Epilogue3", "Epilogue 3", "Chapters/DL3.PAK", "CINEMATI/DL3.CIN"},
};

namespace {
int levelIndex(std::string_view name) {
    for (int i = 0; i < kLevelCount; ++i)
        if (lower(name) == lower(kLevels[i].name)) return i;
    return -1;
}
bool hasFile(const Manifest& m, std::string_view path) {
    for (const ManifestFile& f : m.files)
        if (lower(f.path) == lower(path)) return true;
    return false;
}
}  // namespace

LevelSet levelsOf(const Release& release) {
    LevelSet set = 0;
    for (int i = 0; i < kLevelCount; ++i)
        if (hasFile(release.manifest(), release.family == Family::Ps2 ? kLevels[i].ps2Cin : kLevels[i].pcPak)) set |= 1u << i;
    return set;
}

std::vector<std::string> languagesOf(const Release& release) {
    static const std::pair<const char*, const char*> kNames[] = {
        {"eng", "English"}, {"english", "English"}, {"fre", "French"}, {"french", "French"}, {"ger", "German"},
        {"german", "German"}, {"ita", "Italian"}, {"italian", "Italian"}, {"spa", "Spanish"}, {"spanish", "Spanish"},
        {"japanese", "Japanese"}, {"jap", "Japanese"}, {"korean", "Korean"}, {"kor", "Korean"}, {"chinese", "Chinese"}, {"portuguese", "Portuguese"},
    };
    std::vector<std::pair<std::string, std::string>> tables;  // name, sha256
    for (const ManifestFile& f : release.manifest().files) {
        const std::string p = lower(f.path);
        if (!p.ends_with(".lng") || f.size < 1024) continue;  // the PC's 14-byte Chinese / Portuguese placeholders
        const std::string stem = p.substr(p.rfind("text_") + 5, p.size() - p.rfind("text_") - 9);
        for (const auto& [key, name] : kNames)
            if (stem == key) tables.push_back({name, f.sha256});
    }
    // a copy of another table is not a language of its own (English first)
    std::stable_sort(tables.begin(), tables.end(), [](auto& a, auto& b) { return (a.first == "English") > (b.first == "English"); });
    std::vector<std::string> out;
    std::set<std::string> seen;
    for (const auto& [name, sha] : tables)
        if (seen.insert(sha).second) out.push_back(name);
    return out;
}

size_t moviesOf(const Release& release) {
    size_t n = 0;
    for (const ManifestFile& f : release.manifest().files) {
        const std::string p = lower(f.path);
        n += p.starts_with("movies/") || p.starts_with("attract/") || p.starts_with("video/") || p.starts_with("bolt/mmivid");
    }
    return n;
}

// ---------------------------------------------------------------- measured quality
// `fsw --asset-inventory` on the owner's installs (2026-12-15), compared with tools/assets/inventory.py: PS2 Europe
// (the PS2 USA copy has the same sizes and meshes), Xbox Europe 1.1 (1.0 and USA: the same), PC Steam (GOG: the same
// files). Order of kLevels; zero = the family has no such level.
namespace {
constexpr LevelQuality kQuality[3][kLevelCount] = {
    {{268, 2671, 220735}, {231, 2112, 221865}, {232, 2128, 219151}, {232, 2129, 217855}, {234, 2137, 256616},
     {232, 2119, 229509}, {233, 2135, 189969}, {238, 2152, 248824}, {235, 2138, 237188}, {234, 2074, 220868},
     {227, 2099, 205075}, {231, 2127, 226393}, {228, 2007, 208042}, {232, 2035, 230871}, {232, 2119, 211393}},
    {{261, 2762, 313365}, {224, 2170, 267566}, {225, 2234, 268394}, {225, 2238, 291689}, {227, 2270, 329315},
     {225, 2198, 283932}, {226, 2262, 237246}, {231, 2318, 312483}, {228, 2262, 295548}, {227, 2194, 291454},
     {220, 2118, 262825}, {224, 2230, 291004}, {}, {}, {}},
    {{311, 6743, 313735}, {268, 6215, 267984}, {269, 6647, 268776}, {269, 6187, 291371}, {271, 6683, 330319},
     {269, 5475, 284377}, {270, 5907, 237222}, {275, 6875, 312405}, {272, 6675, 295526}, {271, 6415, 291900},
     {264, 6019, 262798}, {268, 6643, 290977}, {265, 4499, 262957}, {269, 5123, 287225}, {}},
};
// [from][to][level]: surfaces bigger in `to`
constexpr uint16_t kBigger[3][3][kLevelCount] = {
    {{}, {46, 47, 48, 48, 50, 48, 49, 53, 50, 50, 43, 47}, {53, 57, 58, 58, 60, 55, 56, 63, 60, 59, 53, 57, 52, 56}},
    {{3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3}, {}, {9, 15, 12, 13, 12, 12, 9, 15, 12, 11, 12, 12}},
    {{4, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3}, {1}, {}},
};
// most sounds' rate; sounds stored as PCM (PS2: 7,458 of 7,541 at 12 kHz ADPCM; Xbox: 9,899 of 10,761 at 44.1 kHz
// Xbox ADPCM, 89 PCM; PC: 7,092 of 11,410 at 44.1 kHz ADPCM, 3,795 PCM)
constexpr AudioQuality kAudio[3] = {{12000, 0}, {44100, 89}, {44100, 3795}};
int fam(Family f) { return static_cast<int>(f); }
}  // namespace

LevelQuality levelQuality(Family family, int level) {
    return level >= 0 && level < kLevelCount ? kQuality[fam(family)][level] : LevelQuality{};
}
uint32_t biggerTextures(Family from, Family to, int level) {
    return level >= 0 && level < kLevelCount ? kBigger[fam(from)][fam(to)][level] : 0;
}
AudioQuality audioQuality(Family family) { return kAudio[fam(family)]; }

namespace {
// Better copy of a level: more texels, then more triangles, then the better sound.
int compareLevel(Family a, Family b, int level) {
    const LevelQuality qa = levelQuality(a, level), qb = levelQuality(b, level);
    if (qa.ktexels != qb.ktexels) return qa.ktexels < qb.ktexels ? -1 : 1;
    if (qa.triangles != qb.triangles) return qa.triangles < qb.triangles ? -1 : 1;
    const AudioQuality aa = audioQuality(a), ab = audioQuality(b);
    if (aa.rate != ab.rate) return aa.rate < ab.rate ? -1 : 1;
    if (aa.pcm != ab.pcm) return aa.pcm < ab.pcm ? -1 : 1;
    return 0;
}
}  // namespace

// ---------------------------------------------------------------- state
std::vector<ExtraFile> extraFiles(const fs::path& dest) {
    std::vector<ExtraFile> out;
    std::string text;
    if (!ini::readFile(dest / kUpgradeRecord, text)) return out;
    const ini::Document doc = ini::parse(text);
    if (const auto* section = doc.section("files"))
        for (const auto& e : section->entries)
            if (const Release* r = releaseById(e.value); r && hasFile(r->manifest(), e.key)) out.push_back({e.key, r});
    return out;
}

namespace {
const Release* ps2Release(const std::string& source, const std::string& serial) {
    for (const Release& r : releases())
        if (r.family == Family::Ps2 && manifestId(r.manifest()) == source) return &r;
    // Old subset imports recorded the subset hash and the original disc serial.
    for (const Release& r : releases())
        if (r.family == Family::Ps2 && serial == r.manifest().disc.serial) return &r;
    return nullptr;
}
}  // namespace

InstallState installState(const fs::path& dest) {
    InstallState s;
    const Manifest& manifest = installedManifest(dest);
    if (quickCheck(dest, manifest).kind != VerifyReport::Kind::Ok) return s;
    s.primary = releaseOf(manifest);
    if (!s.primary) return s;
    s.extras = extraFiles(dest);
    std::string source, serial;
    const std::vector<std::string> levels = importedLevels(dest, &source, &serial);
    if (!levels.empty()) s.imported = ps2Release(source, serial);
    if (s.imported)
        for (const auto& l : levels)
            if (const int i = levelIndex(l); i >= 0) s.importedLevels |= 1u << i;
    std::string text;
    if (ini::readFile(dest / kUpgradeRecord, text)) {
        const ini::Document doc = ini::parse(text);
        if (const auto* b = doc.find("upgrade", "base")) s.base = releaseById(*b);
        if (const auto* w = doc.find("upgrade", "with"))
            for (size_t at = 0; at <= w->size();) {
                const size_t comma = std::min(w->find(',', at), w->size());
                if (const Release* r = releaseById(w->substr(at, comma - at))) s.upgradedWith.push_back(r);
                at = comma + 1;
            }
    }
    if (!s.base) s.base = s.primary;
    const LevelSet own = levelsOf(*s.primary);
    for (int i = 0; i < kLevelCount; ++i)
        s.levelSource[size_t(i)] = own & (1u << i) ? s.primary : s.importedLevels & (1u << i) ? s.imported : nullptr;
    s.languages = currentLanguages(dest);
    return s;
}

// ---------------------------------------------------------------- plan
UpgradePlan planUpgrade(const InstallState& state, const Release& source) {
    UpgradePlan plan;
    plan.source = &source;
    plan.levelSource = state.levelSource;
    if (!state.primary) {
        plan.blocked = "Install the game first.";
        return plan;
    }
    if (state.primary->th() != source.th()) {
        plan.blocked = "That is the other game.";
        return plan;
    }
    if (source.th()) return planUpgradeTh(state, source);
    const LevelSet sourceLevels = levelsOf(source);
    // languages per language (languages.h): the install's now (its primary's merged with the language packages it
    // keeps), the source's own
    const auto haveLanguages = state.languages.empty()
                                   ? mergeLanguagePacks(state.primary->manifest(), state.primary->id, {})
                                   : state.languages;
    const auto sourceLanguages = mergeLanguagePacks(source.manifest(), source.id, {});

    // A: the source becomes the primary (a PC / Xbox release over anything, or a PS2 release over a PS2 primary).
    // Between PS2 releases the levels are the same, but each level holds the subtitles of its disc's languages only: the
    // disc with English, then the one with more languages, is the better primary, and the other's text is added to it.
    auto subtitles = [](const Release& r) {
        const auto names = languagesOf(r);
        return std::pair(std::ranges::find(names, "English") != names.end(), names.size());
    };
    const bool canSwitch = &source != state.primary &&
                           (source.family != Family::Ps2 ||
                            (state.primary->family == Family::Ps2 && subtitles(source) > subtitles(*state.primary)));
    bool switchOk = canSwitch;
    std::array<const Release*, kLevelCount> after = state.levelSource;
    LevelSet keep = 0;
    const Release* keepFrom = state.primary->family == Family::Ps2 ? state.primary : state.imported;
    for (int i = 0; switchOk && i < kLevelCount; ++i) {
        const Release* now = state.levelSource[size_t(i)];
        if (sourceLevels & (1u << i)) {
            // the source's copy, unless a PS2 copy we keep anyway is better (never: the table has no such level)
            if (now && now->family == Family::Ps2 && compareLevel(source.family, now->family, i) < 0 && now == keepFrom)
                after[size_t(i)] = now, keep |= 1u << i;
            else if (now && compareLevel(source.family, now->family, i) < 0)
                switchOk = false;  // the source's copy is worse and the old one cannot stay
            else
                after[size_t(i)] = &source;
        } else if (now) {
            if (now->family == Family::Ps2 && now == keepFrom) keep |= 1u << i;  // stays through the PS2 import
            else switchOk = false;  // a PC / Xbox level of the old primary would be lost
        }
    }
    if (switchOk) {
        plan.switchPrimary = true;
        plan.keepImported = keep;
        plan.keepFrom = keep ? keepFrom : nullptr;
        plan.keepFromPrimary = keep && keepFrom == state.primary;
        plan.levelSource = after;
    } else if (source.family == Family::Ps2 && state.primary->family != Family::Ps2) {
        // B: the primary stays; the PS2 levels it lacks come from the source (the import is made again with the old
        // import's levels too, so it has one release's files)
        LevelSet add = 0;
        for (int i = 0; i < kLevelCount; ++i)
            if ((sourceLevels & (1u << i)) && !state.levelSource[size_t(i)]) add |= 1u << i;
        if (add) {
            plan.importFromSource = add | (state.importedLevels & sourceLevels);
            for (int i = 0; i < kLevelCount; ++i)
                if (plan.importFromSource & (1u << i)) plan.levelSource[size_t(i)] = &source;
        }
    }

    // gains
    auto gain = [](Gain::Kind kind) {
        Gain g;
        g.kind = kind;
        return g;
    };
    Gain levels = gain(Gain::Kind::Levels), textures = gain(Gain::Kind::Textures), models = gain(Gain::Kind::Models);
    for (int i = 0; i < kLevelCount; ++i) {
        const Release* was = state.levelSource[size_t(i)];
        const Release* now = plan.levelSource[size_t(i)];
        if (!now || now == was) continue;
        if (!was) {
            levels.names.push_back(kLevels[i].title);
            levels.source = now;
            continue;
        }
        if (was->family == now->family) continue;
        textures.count += biggerTextures(was->family, now->family, i);
        textures.source = now;
        const uint32_t t0 = levelQuality(was->family, i).triangles, t1 = levelQuality(now->family, i).triangles;
        if (t1 > t0 + t0 / 100) {
            ++models.count;
            models.from += t0, models.to += t1;
            models.source = now;
        }
    }
    levels.count = uint32_t(levels.names.size());
    if (levels.count) plan.gains.push_back(levels);
    if (textures.count) plan.gains.push_back(textures);
    if (models.count) plan.gains.push_back(models);
    auto newText = [&](const std::vector<LanguagePart>& parts) {  // languages whose text a part brings
        Gain g = gain(Gain::Kind::Languages);
        for (const auto& p : parts)
            if (p.text) g.names.push_back(p.folder);
        g.count = uint32_t(g.names.size());
        g.source = &source;
        return g;
    };
    auto movieLanguages = [&](const std::vector<LanguagePart>& parts, Gain::Kind kind, const Release* from) {
        Gain g = gain(kind);
        for (const auto& p : parts)
            if (!p.movies.empty()) g.names.push_back(p.folder);
        g.count = uint32_t(g.names.size());
        g.source = from;
        return g;
    };
    if (plan.switchPrimary) {
        const AudioQuality a0 = audioQuality(state.primary->family), a1 = audioQuality(source.family);
        if (a1.rate > a0.rate || (a1.rate == a0.rate && a1.pcm > a0.pcm))
            plan.gains.push_back({Gain::Kind::Audio, a1.rate > a0.rate ? 0 : a1.pcm - a0.pcm, {}, a0.rate, a1.rate, &source});
        // speech: English in every release (languages.h); the better levels bring the better English speech
        if (a1.rate > a0.rate) plan.gains.push_back({Gain::Kind::Speech, 1, {"English"}, a0.rate, a1.rate, &source});
        // the source's languages the install lacks; the install's the source lacks stay (text and movies)
        if (Gain lang = newText(languagesToKeep(sourceLanguages, haveLanguages)); lang.count) plan.gains.push_back(lang);
        if (source.family != state.primary->family && moviesOf(source))
            plan.gains.push_back({Gain::Kind::Movies, uint32_t(moviesOf(source)), {}, 0, 0, &source});
        plan.keepLanguages = languagesToKeep(haveLanguages, sourceLanguages);
    } else if (&source != state.primary && (source.family == Family::Ps2)) {
        // the primary stays: the source's languages and per-language movies the install lacks become language packages
        plan.addLanguages = languagesToKeep(sourceLanguages, haveLanguages);
        if (Gain lang = newText(plan.addLanguages); lang.count) plan.gains.push_back(lang);
        if (Gain m = movieLanguages(plan.addLanguages, Gain::Kind::LanguageMovies, &source); m.count)
            plan.gains.push_back(m);
    }
    if (!plan.gains.empty() && plan.switchPrimary) {
        // what stays: shown after the gains (not a gain by itself)
        Gain text = gain(Gain::Kind::KeptText);
        for (const auto& p : plan.keepLanguages)
            if (p.text) text.names.push_back(p.folder), text.source = releaseById(p.textSource);
        text.count = uint32_t(text.names.size());
        if (text.count) plan.gains.push_back(text);
        if (Gain m = movieLanguages(plan.keepLanguages, Gain::Kind::KeptMovies, nullptr); m.count) {
            for (const auto& p : plan.keepLanguages)
                if (!p.movies.empty()) m.source = releaseById(p.movieSource);
            plan.gains.push_back(m);
        }
    }
    if (plan.gains.empty()) {
        plan.switchPrimary = false;
        plan.keepLanguages.clear();
        plan.addLanguages.clear();
        plan.importFromSource = plan.keepImported = 0;
        plan.keepFrom = nullptr;
        plan.levelSource = state.levelSource;
        plan.blocked = "Nothing to gain: you already have everything from this version.";
    }
    return plan;
}

// ---------------------------------------------------------------- the launcher's text
namespace {
struct UiText {
    const char* code;
    const char *newLevels, *textures, *models, *audioRate, *audioPcm, *languages, *movies, *nothing;
    const char *training, *chapter, *epilogue;
    const char *gainHeading, *resultHeading;
    const char *english, *french, *german, *italian, *spanish, *japanese, *korean, *chinese, *portuguese;
    const char *speech, *keptText, *languageMovies, *keptMovies, *keptFiles, *intactSounds;  // per-language lines (languages.h)
};
// %s: a list; %u: a count; the audio rate line takes two strings ("44.1", "12")
constexpr UiText kText[] = {
    {"ENG", "New levels: %s", "Higher-resolution textures (%u)", "Better models (%u levels, %u%% more triangles)",
     "Higher-quality audio (%s kHz instead of %s kHz)", "Higher-quality audio (%u more sounds uncompressed)",
     "Languages: %s", "Movies from %s (%u)", "Nothing to gain \xE2\x80\x94 you already have everything from this version.",
     "Training", "Chapter", "Epilogue", "WHAT YOU'LL GAIN", "UPGRADE COMPLETE: WHAT WAS ADDED", "English", "French", "German", "Italian", "Spanish", "Japanese", "Korean",
     "Chinese", "Portuguese",
     "Higher-quality %s speech (%s kHz instead of %s kHz)", "Keeps text in %s (from %s); its subtitles are not kept", "Attract movie in %s",
     "Keeps the attract movie in %s",
     "Keeps movies from %s (%u)", "Undamaged recordings of the soldiers' calls (%u)"},
    {"RUS", "Новые уровни — %s", "Текстуры высокого разрешения (%u)", "Модели (уровней — %u, на %u%% больше треугольников)",
     "Звук более высокого качества (%s кГц вместо %s кГц)", "Больше звуков без сжатия (%u)",
     "Языки — %s", "Ролики из %s (%u)", "Всё содержимое этой версии уже установлено.",
     "Обучение", "Глава", "Эпилог", "ЧТО ДОБАВИТСЯ", "ОБНОВЛЕНИЕ ЗАВЕРШЕНО", "английский", "французский",
     "немецкий", "итальянский", "испанский", "японский", "корейский", "китайский", "португальский",
     "Улучшенная озвучка — %s (%s кГц вместо %s кГц)", "Сохранится перевод — %s (из %s), кроме субтитров", "Язык деморолика — %s",
     "Сохранится деморолик — %s",
     "Сохранятся ролики из %s (%u)", "Неповреждённые записи возгласов солдат (%u)"},
    {"FRE", "Nouveaux niveaux : %s", "Textures en plus haute r\xC3\xA9solution (%u)",
     "Mod\xC3\xA8les plus d\xC3\xA9taill\xC3\xA9s (%u niveaux, %u %% de triangles en plus)",
     "Son de meilleure qualit\xC3\xA9 (%s kHz au lieu de %s kHz)", "Son de meilleure qualit\xC3\xA9 (%u sons de plus non compress\xC3\xA9s)",
     "Langues : %s", "Vid\xC3\xA9os de la version %s (%u)",
     "Rien \xC3\xA0 gagner \xE2\x80\x94 vous avez d\xC3\xA9j\xC3\xA0 tout ce que contient cette version.",
     "Entra\xC3\xAEnement", "Chapitre", "\xC3\x89pilogue", "CE QUE VOUS GAGNEZ", "MISE \xC3\x80 NIVEAU TERMIN\xC3\x89" "E : AJOUTS", "anglais", "fran\xC3\xA7" "ais", "allemand", "italien", "espagnol",
     "japonais", "cor\xC3\xA9" "en", "chinois", "portugais",
     "Voix de meilleure qualit\xC3\xA9 en %s (%s kHz au lieu de %s kHz)", "Conserve les textes en %s (de %s), sans leurs sous-titres",
     "Vid\xC3\xA9o de d\xC3\xA9monstration en %s", "Conserve la vid\xC3\xA9o de d\xC3\xA9monstration en %s",
     "Conserve des vid\xC3\xA9os de %s (%u)", "Enregistrements intacts des appels des soldats (%u)"},
    {"GER", "Neue Level: %s", "H\xC3\xB6her aufgel\xC3\xB6ste Texturen (%u)", "Detailliertere Modelle (%u Level, %u %% mehr Dreiecke)",
     "Bessere Tonqualit\xC3\xA4t (%s kHz statt %s kHz)", "Bessere Tonqualit\xC3\xA4t (%u Kl\xC3\xA4nge mehr unkomprimiert)",
     "Sprachen: %s", "Videos der %s-Version (%u)", "Nichts zu gewinnen \xE2\x80\x94 Sie haben bereits alles aus dieser Version.",
     "Training", "Kapitel", "Epilog", "DAS GEWINNEN SIE", "UPGRADE FERTIG: HINZUGEF\xC3\x9CGT", "Englisch", "Franz\xC3\xB6sisch", "Deutsch", "Italienisch", "Spanisch", "Japanisch",
     "Koreanisch", "Chinesisch", "Portugiesisch",
     "Bessere Sprachausgabe auf %s (%s kHz statt %s kHz)", "Beh\xC3\xA4lt Texte auf %s (aus %s), ohne Untertitel", "Demo-Video auf %s",
     "Beh\xC3\xA4lt das Demo-Video auf %s",
     "Beh\xC3\xA4lt Filme von %s (%u)", "Unbesch\xC3\xA4" "digte Aufnahmen der Rufe der Soldaten (%u)"},
    {"ITA", "Nuovi livelli: %s", "Texture a risoluzione pi\xC3\xB9 alta (%u)",
     "Modelli pi\xC3\xB9 dettagliati (%u livelli, %u%% di triangoli in pi\xC3\xB9)",
     "Audio di qualit\xC3\xA0 superiore (%s kHz invece di %s kHz)", "Audio di qualit\xC3\xA0 superiore (%u suoni in pi\xC3\xB9 non compressi)",
     "Lingue: %s", "Filmati della versione %s (%u)",
     "Niente da guadagnare \xE2\x80\x94 hai gi\xC3\xA0 tutto ci\xC3\xB2 che contiene questa versione.",
     "Addestramento", "Capitolo", "Epilogo", "COSA OTTIENI", "AGGIORNAMENTO COMPLETATO: AGGIUNTO", "inglese", "francese", "tedesco", "italiano", "spagnolo", "giapponese",
     "coreano", "cinese", "portoghese",
     "Voci di qualit\xC3\xA0 superiore in %s (%s kHz invece di %s kHz)", "Mantiene i testi in %s (da %s), senza sottotitoli",
     "Filmato dimostrativo in %s", "Mantiene il filmato dimostrativo in %s",
     "Mantiene filmati della versione %s (%u)", "Registrazioni intatte dei richiami dei soldati (%u)"},
    {"SPA", "Niveles nuevos: %s", "Texturas de mayor resoluci\xC3\xB3n (%u)",
     "Modelos m\xC3\xA1s detallados (%u niveles, %u %% m\xC3\xA1s tri\xC3\xA1ngulos)",
     "Sonido de mayor calidad (%s kHz en lugar de %s kHz)", "Sonido de mayor calidad (%u sonidos m\xC3\xA1s sin comprimir)",
     "Idiomas: %s", "V\xC3\xAD" "deos de la versi\xC3\xB3n %s (%u)",
     "Nada que ganar \xE2\x80\x94 ya tienes todo lo de esta versi\xC3\xB3n.",
     "Entrenamiento", "Cap\xC3\xADtulo", "Ep\xC3\xADlogo", "LO QUE GANAS", "MEJORA COMPLETADA: A\xC3\x91" "ADIDO", "ingl\xC3\xA9s", "franc\xC3\xA9s", "alem\xC3\xA1n", "italiano",
     "espa\xC3\xB1ol", "japon\xC3\xA9s", "coreano", "chino", "portugu\xC3\xA9s",
     "Voces de mayor calidad en %s (%s kHz en lugar de %s kHz)", "Conserva los textos en %s (de %s), sin subt\xC3\xAD""tulos",
     "V\xC3\xAD" "deo de demostraci\xC3\xB3n en %s", "Conserva el v\xC3\xAD" "deo de demostraci\xC3\xB3n en %s",
     "Conserva v\xC3\xAD" "deos de la versi\xC3\xB3n %s (%u)", "Grabaciones intactas de los gritos de los soldados (%u)"},
};
const UiText& uiText(std::string_view language) {
    for (const UiText& t : kText)
        if (language == t.code) return t;
    return kText[0];
}
std::string format(const char* f, auto... args) {
    char buffer[512];
    std::snprintf(buffer, sizeof buffer, f, args...);
    return buffer;
}
std::string levelTitle(const UiText& t, const std::string& title) {
    if (title == "Training") return t.training;
    if (title.starts_with("Chapter ")) return std::string(t.chapter) + title.substr(7);
    if (title.starts_with("Epilogue ")) return std::string(t.epilogue) + title.substr(8);
    return title;
}
std::string languageName(const UiText& t, const std::string& name) {
    const std::pair<const char*, const char*> names[] = {
        {"English", t.english}, {"French", t.french}, {"German", t.german}, {"Italian", t.italian}, {"Spanish", t.spanish},
        {"Japanese", t.japanese}, {"Korean", t.korean}, {"Chinese", t.chinese}, {"Portuguese", t.portuguese},
    };
    for (const auto& [en, local] : names)
        if (name == en) return local;
    return name;
}
std::string join(const std::vector<std::string>& items) {
    std::string out;
    for (const auto& s : items) out += (out.empty() ? "" : ", ") + s;
    return out;
}
std::string khz(uint32_t hz, const UiText& t) {
    char b[16];
    const char* point = std::string_view(t.code) == "ENG" ? "." : ",";
    if (hz % 100) std::snprintf(b, sizeof b, "%u%s%02u", hz / 1000, point, hz % 1000 / 10);
    else if (hz % 1000) std::snprintf(b, sizeof b, "%u%s%u", hz / 1000, point, hz % 1000 / 100);
    else std::snprintf(b, sizeof b, "%u", hz / 1000);
    return b;
}
}  // namespace

std::vector<std::string> describeGains(const UpgradePlan& plan, std::string_view language) {
    const UiText& t = uiText(language);
    std::vector<std::string> out;
    for (const Gain& g : plan.gains) {
        switch (g.kind) {
        case Gain::Kind::Levels: {
            std::vector<std::string> titles;
            for (const auto& n : g.names) titles.push_back(levelTitle(t, n));
            out.push_back(format(t.newLevels, join(titles).c_str()));
            break;
        }
        case Gain::Kind::Textures: out.push_back(format(t.textures, g.count)); break;
        case Gain::Kind::Models:
            out.push_back(format(t.models, g.count, g.from ? unsigned((uint64_t(g.to) * 100 / g.from) - 100) : 0u));
            break;
        case Gain::Kind::Audio:
            out.push_back(g.from != g.to ? format(t.audioRate, khz(g.to, t).c_str(), khz(g.from, t).c_str()) : format(t.audioPcm, g.count));
            break;
        case Gain::Kind::Languages: {
            std::vector<std::string> names;
            for (const auto& n : g.names) names.push_back(languageName(t, n));
            out.push_back(format(t.languages, join(names).c_str()));
            break;
        }
        case Gain::Kind::Speech:
        case Gain::Kind::KeptText:
        case Gain::Kind::LanguageMovies:
        case Gain::Kind::KeptMovies: {
            std::vector<std::string> names;
            for (const auto& n : g.names) names.push_back(languageName(t, n));
            const std::string list = join(names);
            if (g.kind == Gain::Kind::Speech)
                out.push_back(format(t.speech, list.c_str(), khz(g.to, t).c_str(), khz(g.from, t).c_str()));
            else if (g.kind == Gain::Kind::KeptText)
                out.push_back(format(t.keptText, list.c_str(), g.source ? g.source->name : "?"));
            else
                out.push_back(format(g.kind == Gain::Kind::LanguageMovies ? t.languageMovies : t.keptMovies, list.c_str()));
            break;
        }
        case Gain::Kind::Movies:
        case Gain::Kind::KeptFiles:
            out.push_back(format(g.kind == Gain::Kind::Movies ? t.movies : t.keptFiles,
                                 g.source ? (g.source->family == Family::Pc ? "PC" : g.source->family == Family::Xbox ? "Xbox" : "PS2") : "", g.count));
            break;
        case Gain::Kind::IntactSounds: out.push_back(format(t.intactSounds, g.count)); break;
        }
    }
    return out;
}
std::string nothingToGainText(std::string_view language) { return uiText(language).nothing; }
std::string gainHeading(std::string_view language) { return uiText(language).gainHeading; }
std::string resultHeading(std::string_view language) { return uiText(language).resultHeading; }

// ---------------------------------------------------------------- sources
UpgradeSource identifyUpgradeSource(const fs::path& source, bool th) {
    UpgradeSource s;
    std::error_code ec;
    if (fs::is_directory(source, ec) && fs::is_regular_file(source / kMarkerName, ec)) {
        const Manifest& m = installedManifest(source);
        if (quickCheck(source, m).kind != VerifyReport::Kind::Ok) {
            s.error = "That install folder needs a repair first.";
            return s;
        }
        s.release = releaseOf(m);
        s.installFolder = true;
        s.check.kind = DiscCheck::Kind::Supported;
        return s;
    }
    s.check = th ? checkDisc(source, thManifest()) : checkDisc(source);
    if (s.check.kind != DiscCheck::Kind::Supported) {
        s.error = describe(s.check);
        return s;
    }
    s.release = releaseOf(s.check.dataManifest());
    if (!s.release) s.error = "Unknown release.";
    return s;
}

uint64_t folderBytes(const fs::path& dir) {
    uint64_t total = 0;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file(ec)) total += it->file_size(ec);
    return total;
}

uint64_t installBytes(const fs::path& dir) {
    uint64_t total = 0;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(dir, ec)) {
        if (e.is_directory(ec)) {
            // another install inside (an older launcher's per-release folder) and an upgrade's stage are not this one
            if (e.path().filename() == ".fsw-upgrade" || fs::is_regular_file(e.path() / kMarkerName, ec)) continue;
            total += folderBytes(e.path());
        } else if (e.is_regular_file(ec)) {
            total += e.file_size(ec);
        }
    }
    return total;
}

// ---------------------------------------------------------------- run
namespace {
// A manifest made at run time (the PS2 files an import needs, out of a disc's manifest).
struct OwnedManifest {
    std::vector<ManifestFile> files;
    Manifest manifest;
};
std::unique_ptr<OwnedManifest> ps2Subset(const Manifest& m, LevelSet levels) {
    auto out = std::make_unique<OwnedManifest>();
    for (const ManifestFile& f : m.files) {
        const std::string p = lower(f.path);
        bool take = p == "fsw.blt" || p == "bolt/fswaudio.blt" || p == "cinemati/common.cin" ||
                    (p.starts_with("language/") && p.ends_with(".lng"));
        for (int i = 0; i < kLevelCount; ++i)
            if ((levels & (1u << i)) && p == lower(kLevels[i].ps2Cin)) take = true;
        if (take) out->files.push_back(f);
    }
    out->manifest = Manifest{out->files, m.disc};
    return out;
}
std::vector<std::string> levelNames(LevelSet set) {
    std::vector<std::string> out;
    for (int i = 0; i < kLevelCount; ++i)
        if (set & (1u << i)) out.push_back(kLevels[i].name);
    return out;
}
// Moves `from` (a file or folder) to `to`; a folder that exists there already gets the entries one by one.
bool moveInto(const fs::path& from, const fs::path& to) {
    std::error_code ec;
    if (fs::is_directory(from, ec) && fs::is_directory(to, ec)) {
        for (const auto& e : fs::directory_iterator(from, ec))
            if (!moveInto(e.path(), to / e.path().filename())) return false;
        fs::remove(from, ec);
        return true;
    }
    fs::rename(from, to, ec);
    return !ec;
}
// Copies the manifest files of an install folder (plain or packed) into `to` as plain files (checked by SHA-256)
// and writes its marker ([install] only).
Status copyInstall(const fs::path& from, const Manifest& m, const fs::path& to, const ProgressFn& report, Progress& p) {
    std::shared_ptr<assets::Library> lib;
    if (packed(from)) lib = assets::Library::Load(from / assets::kFolder, assets::kIndexName);
    std::vector<char> buffer(1 << 20);
    std::error_code ec;
    for (const ManifestFile& f : m.files) {
        p.file = f.path;
        const fs::path target = to / f.path;
        fs::create_directories(target.parent_path(), ec);
        std::unique_ptr<assets::File> logical;
        std::ifstream plain;
        if (auto index = lib ? lib->find(f.path) : std::nullopt) logical = lib->open(*index);
        else plain.open(from / f.path, std::ios::binary);
        if (!logical && !plain) return Status::IoError;
        std::ofstream out(target, std::ios::binary);
        Sha256 h;
        for (uint64_t at = 0; at < f.size;) {
            if (report && !report(p)) return Status::Cancelled;
            const size_t n = size_t(std::min<uint64_t>(f.size - at, buffer.size()));
            const bool ok = logical ? logical->read(at, buffer.data(), n) : bool(plain.read(buffer.data(), std::streamsize(n)));
            if (!ok || !out.write(buffer.data(), std::streamsize(n))) return Status::IoError;
            h.update(buffer.data(), n);
            at += n;
            p.bytesDone += n;
        }
        out.close();
        if (!out) return Status::IoError;
        if (h.hex() != f.sha256) return Status::BadData;
        ++p.fileIndex;
    }
    std::string marker;
    if (!ini::readFile(from / kMarkerName, marker)) return Status::IoError;
    if (auto pos = marker.find("\n[assets]"); pos != std::string::npos) marker.resize(pos + 1);
    return ini::writeFileAtomic(to / kMarkerName, marker) ? Status::Ok : Status::IoError;
}
// The files of `extras` that `from` gives, as a manifest.
OwnedManifest filesOf(const std::vector<ExtraFile>& extras, const Release* from) {
    OwnedManifest out;
    for (const ManifestFile& f : from->manifest().files)
        for (const ExtraFile& e : extras)
            if (e.from == from && e.path == f.path) out.files.push_back(f);
    const Manifest& all = from->manifest();
    out.manifest = Manifest{out.files, all.disc, all.game};
    return out;
}
// Copies the files `subset` names from an install folder or a disc into `to`, checked by SHA-256.
Result takeFiles(const fs::path& sourcePath, const UpgradeSource& source, const Manifest& subset, const fs::path& to,
                 const ProgressFn& progress) {
    if (!source.installFolder) return install(sourcePath, to, progress, subset);
    Progress p;
    p.phase = Progress::Phase::Copying;
    p.fileCount = subset.files.size();
    p.bytesTotal = totalBytes(subset);
    const Status s = copyInstall(sourcePath, subset, to, progress, p);
    if (s == Status::Cancelled) return {s, "Cancelled."};
    if (s != Status::Ok) return {s, "Cannot copy the install in " + sourcePath.string() + "."};
    return {Status::Ok, {}, subset.files.size(), 0, p.bytesTotal};
}
// Moves the files `subset` names from `from` to `to`, over what stands there.
bool moveFiles(const fs::path& from, const Manifest& subset, const fs::path& to) {
    for (const ManifestFile& f : subset.files) {
        std::error_code ec;
        fs::create_directories((to / f.path).parent_path(), ec);
        fs::rename(from / f.path, to / f.path, ec);
        if (ec) return false;
    }
    return true;
}
// Removes the old primary's files from `dest`: the marker first, the packages (not the rebuilt mods), every manifest
// file, the PS2 import, the folders that became empty.
bool removePrimary(const fs::path& dest, const Manifest& m, std::string* error) {
    std::error_code ec;
    fs::remove(dest / kMarkerName, ec);
    if (fs::exists(dest / kMarkerName, ec)) return *error = "Cannot remove the install marker.", false;
    if (fs::is_directory(dest / assets::kFolder, ec))
        for (const auto& e : fs::directory_iterator(dest / assets::kFolder, ec))
            if (!isOverrideFile(e.path().filename().string())) fs::remove_all(e.path(), ec);
    fs::remove_all(dest / "assets.partial", ec);
    std::string e3;
    removeEpilogue3(dest, &e3);
    std::set<fs::path> folders;
    for (const ManifestFile& f : m.files) {
        fs::remove(dest / f.path, ec);
        for (fs::path parent = (dest / f.path).parent_path(); parent != dest && parent.has_parent_path(); parent = parent.parent_path())
            folders.insert(parent);
    }
    std::vector<fs::path> ordered(folders.begin(), folders.end());
    std::sort(ordered.begin(), ordered.end(), [](const fs::path& a, const fs::path& b) { return a.native().size() > b.native().size(); });
    for (const fs::path& folder : ordered)
        if (fs::is_empty(folder, ec)) fs::remove(folder, ec);
    for (const ManifestFile& f : m.files)
        if (fs::exists(dest / f.path, ec)) return *error = "Cannot remove " + (dest / f.path).string() + ".", false;
    return true;
}
// The record's [sources] (release id -> path) of `dest`, with the install marker's source for the primary when the
// record has none for it.
std::map<std::string, fs::path> recordedSources(const fs::path& dest) {
    std::map<std::string, fs::path> out;
    std::string text;
    const ini::Document doc = ini::readFile(dest / kUpgradeRecord, text) ? ini::parse(text) : ini::Document{};
    if (const auto* section = doc.section("sources"))
        for (const auto& e : section->entries)
            if (releaseById(e.key) && !e.value.empty()) out[e.key] = pathFromUtf8(e.value);
    if (const Release* primary = releaseOf(installedManifest(dest)))
        if (!out.count(primary->id))
            if (const fs::path p = installSource(dest); !p.empty()) out[primary->id] = p;
    return out;
}
// Where to find `release` again for a repair: the path the player chose, or for an install folder the source that
// folder was installed from (an install folder can give PS2 levels back, not a primary).
fs::path sourceToRecord(const fs::path& chosen, bool installFolder) {
    const fs::path path = sourceRecord(chosen);
    if (installFolder)
        if (const fs::path from = installSource(path); !from.empty()) return from;
    return path.empty() ? chosen : path;
}
bool writeRecord(const fs::path& dest, const InstallState& before, const UpgradePlan& plan,
                 const std::map<std::string, fs::path>& sources) {
    ini::Writer w;
    w.comment("The releases this install was made from (fsw-launcher, notes/ASSETS.md section 8). Do not edit.");
    w.section("upgrade");
    w.value("base", before.base ? before.base->id : "");
    std::string with;
    for (const Release* r : before.upgradedWith) with += std::string(with.empty() ? "" : ",") + r->id;
    with += std::string(with.empty() ? "" : ",") + plan.source->id;
    w.value("with", with);
    w.section("levels");
    for (int i = 0; i < kLevelCount; ++i)
        if (plan.levelSource[size_t(i)]) w.value(kLevels[i].name, plan.levelSource[size_t(i)]->id);
    if (!plan.extras.empty()) w.section("files");
    for (const ExtraFile& f : plan.extras) w.value(f.path, f.from->id);
    w.section("gained");
    int n = 0;
    for (const auto& line : describeGains(plan, "ENG")) w.value(std::to_string(++n), line);
    // where each release came from: a repair takes every release's files from its own source again
    w.section("sources");
    for (const auto& [id, path] : sources) w.value(id, pathToUtf8(path));
    return ini::writeFileAtomic(dest / kUpgradeRecord, w.str());
}
// Rewrites the record's [sources] with `sources`, the rest as it is.
bool updateRecordSources(const fs::path& dest, const std::map<std::string, fs::path>& sources) {
    std::string text;
    if (!ini::readFile(dest / kUpgradeRecord, text)) return true;  // (an install that was never upgraded)
    if (const auto at = text.find("\n[sources]"); at != std::string::npos) text.resize(at + 1);
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();  // (no blank lines piling up)
    text += "\n\n[sources]\n";
    for (const auto& [id, path] : sources) text += id + " = " + pathToUtf8(path) + "\n";
    return ini::writeFileAtomic(dest / kUpgradeRecord, text);
}
// The PS2 levels `levels` of `source` (a disc image / folder, or a PS2 install folder) into `dest`/PS2 (importPs2Levels;
// a disc's PS2 files are extracted into `stage` first).
Result importFromSource(const fs::path& sourcePath, const UpgradeSource& source, LevelSet levels, const fs::path& dest,
                        const fs::path& stage, const ProgressFn& progress) {
    const Manifest& sourceManifest = source.release->manifest();
    if (source.installFolder) return importPs2Levels(sourcePath, sourceManifest, levelNames(levels), dest, progress, &sourceManifest);
    const auto subset = ps2Subset(sourceManifest, levels);
    std::error_code ec;
    if (fs::space(dest, ec).available < totalBytes(subset->manifest) * 2 + (256ull << 20) && !ec)
        return Result{Status::NoSpace, "Not enough free space in " + dest.string() + "."};
    const Result r = install(sourcePath, stage / "ps2", progress, subset->manifest);
    if (r.status != Status::Ok) return r;
    return importPs2Levels(stage / "ps2", subset->manifest, levelNames(levels), dest, progress, &sourceManifest);
}
}  // namespace

Result upgrade(const fs::path& sourcePath, const fs::path& dest, const InstallOptions& options, const ProgressFn& progress,
               UpgradePlan* planOut, std::string* packNote) {
    Result result;
    auto finish = [&](Status status, std::string message) {
        result.status = status;
        result.message = std::move(message);
        return result;
    };
    const InstallState state = installState(dest);
    if (!state.primary) return finish(Status::BadData, "Install the game first, or verify / repair it.");
    if (const auto kind = checkImportedLevels(dest, false).kind;
        kind != VerifyReport::Kind::Ok && kind != VerifyReport::Kind::NotInstalled)
        return finish(Status::BadData, "Verify or repair the installation first.");
    const UpgradeSource source = identifyUpgradeSource(sourcePath, state.primary->th());
    if (!source.release) return finish(Status::DiscRejected, source.error);
    std::error_code ec;
    if (source.installFolder && fs::equivalent(sourcePath, dest, ec)) return finish(Status::DiscRejected, "That is this install.");
    const UpgradePlan plan = planUpgrade(state, *source.release);
    if (planOut) *planOut = plan;
    if (!plan.worthwhile()) return finish(Status::DiscRejected, plan.blocked);

    FolderLock lock;
    if (!lock.acquire(dest)) return finish(Status::Busy, "Another install or repair is using " + dest.string() + ".");
    const fs::path stage = dest / ".fsw-upgrade";
    fs::remove_all(stage, ec);
    fs::create_directories(stage, ec);
    if (ec) return finish(Status::IoError, "Cannot create " + stage.string() + ".");
    struct Cleanup {
        fs::path dir;
        ~Cleanup() {
            std::error_code e;
            if (!dir.empty()) fs::remove_all(dir, e);
        }
    } cleanup{stage};
    Progress p;
    auto stepProgress = [&](const Progress& q) { return !progress || progress(q); };
    const Manifest& sourceManifest = source.release->manifest();
    const bool th = state.primary->th();
    // Ten Hammers: the files other releases give, those of the source out of it, the others from where they stand now
    OwnedManifest taken = filesOf(plan.extras, source.release);
    std::erase_if(taken.files, [&](const ManifestFile& f) {
        return std::ranges::any_of(state.extras, [&](const ExtraFile& e) { return e.from == source.release && e.path == f.path; });
    });
    taken.manifest.files = taken.files;

    // where each release came from (the record's [sources]; the old primary's from its marker)
    std::map<std::string, fs::path> sources = recordedSources(dest);
    sources[source.release->id] = sourceToRecord(sourcePath, source.installFolder);
    if (!plan.switchPrimary) {
        // B: PS2 levels from the source into <dest>/PS2 (the primary stays)
        if (plan.importFromSource) {
            Result r = importFromSource(sourcePath, source, plan.importFromSource, dest, stage, stepProgress);
            if (r.status != Status::Ok) return r;
            result.filesWritten = r.filesWritten;
            result.bytesWritten = r.bytesWritten;
        }
        if (!taken.files.empty()) {
            const Result r = takeFiles(sourcePath, source, taken.manifest, stage / "files", stepProgress);
            if (r.status != Status::Ok) return r;
            result.filesWritten = r.filesWritten;
            result.bytesWritten = r.bytesWritten;
            if (!moveFiles(stage / "files", taken.manifest, dest)) return finish(Status::IoError, "Cannot move the files into place.");
        }
        // the source's languages / per-language movies the install lacks, as language packages (languages.h)
        if (!plan.addLanguages.empty()) {
            const auto sourceLanguages = source.installFolder ? currentLanguages(sourcePath)
                                                              : mergeLanguagePacks(sourceManifest, source.release->id, {});
            fs::path from = sourcePath;
            if (!source.installFolder) {
                OwnedManifest subset;
                for (const auto& part : plan.addLanguages)
                    for (const auto& l : sourceLanguages) {
                        if (!ini::equalNoCase(l.folder, part.folder)) continue;
                        std::vector<std::string> paths;
                        if (part.text) paths.push_back(l.text);
                        for (const auto& name : part.movies) paths.push_back(l.movie(name));
                        for (const ManifestFile& f : sourceManifest.files)
                            for (const auto& path : paths)
                                if (lower(f.path) == lower(path)) subset.files.push_back(f);
                    }
                subset.manifest = Manifest{subset.files, sourceManifest.disc};
                from = stage / "lang";
                const Result r = install(sourcePath, from, stepProgress, subset.manifest);
                if (r.status != Status::Ok) return r;
                result.filesWritten += r.filesWritten;
                result.bytesWritten += r.bytesWritten;
            }
            std::string error;
            if (writeLanguageParts(from, sourceLanguages, plan.addLanguages, dest, &error) != Status::Ok)
                return finish(Status::IoError, error);
        }
    } else {
        // A: the source becomes the primary: build it in the stage, keep the PS2 levels, swap, pack
        const Manifest& oldManifest = state.primary->manifest();
        const fs::path fresh = stage / "new";
        fs::create_directories(fresh, ec);
        if (fs::space(dest, ec).available < totalBytes(sourceManifest) * 2 + (512ull << 20) && !ec)
            return finish(Status::NoSpace, "Not enough free space in " + dest.string() + ".");
        if (plan.keepImported && plan.keepFromPrimary) {
            const Result r = importPs2Levels(dest, oldManifest, levelNames(plan.keepImported), fresh, stepProgress);
            if (r.status != Status::Ok) return r;
        }
        if (source.installFolder) {
            p.phase = Progress::Phase::Copying;
            p.fileCount = sourceManifest.files.size();
            p.bytesTotal = totalBytes(sourceManifest);
            const Status s = copyInstall(sourcePath, sourceManifest, fresh, progress, p);
            if (s == Status::Cancelled) return finish(s, "Cancelled.");
            if (s != Status::Ok) return finish(s, "Cannot copy the install in " + sourcePath.string() + ".");
            result.filesWritten = sourceManifest.files.size();
            result.bytesWritten = totalBytes(sourceManifest);
        } else {
            const Result r = install(sourcePath, fresh, stepProgress, sourceManifest);
            if (r.status != Status::Ok) return r;
            result.filesWritten = r.filesWritten;
            result.bytesWritten = r.bytesWritten;
        }
        if (plan.keepImported && !plan.keepFromPrimary) {
            // A later failure (including language packaging) discards the stage. Keep the old import until the swap.
            std::string error;
            if (!unpackEpilogue3(dest, &error) || !trimPs2Import(dest, fresh, levelNames(plan.keepImported), &error))
                return finish(Status::IoError, error);
        }
        // the install's languages the new primary lacks stay as language packages (languages.h)
        if (!plan.keepLanguages.empty()) {
            std::string error;
            if (writeLanguageParts(dest, state.languages, plan.keepLanguages, fresh, &error) != Status::Ok)
                return finish(Status::IoError, error);
        }
        // the files that stay go beside the new primary's as links, or copies where the disk has no links
        for (const ExtraFile& f : plan.extras) {
            if (f.from == source.release) continue;
            const fs::path to = fresh / f.path;
            fs::create_directories(to.parent_path(), ec);
            fs::remove(to, ec);
            fs::create_hard_link(dest / f.path, to, ec);
            if (ec) fs::copy_file(dest / f.path, to, ec);
            if (ec) return finish(Status::IoError, "Cannot keep " + f.path + ".");
        }
        // swap: the old primary goes, the new one moves in (the marker last)
        if (progress) {
            p.phase = Progress::Phase::Finishing;
            p.file.clear();
            progress(p);
        }
        std::string error;
        if (!removePrimary(dest, oldManifest, &error)) return finish(Status::IoError, error);
        for (const ExtraFile& f : state.extras) fs::remove(dest / f.path, ec);
        fs::remove_all(dest / assets::kLanguagesDir, ec);  // (loose language files: the stage has what stays)
        for (const auto& e : fs::directory_iterator(fresh, ec)) {
            if (e.path().filename() == kMarkerName) continue;
            if (!moveInto(e.path(), dest / e.path().filename()))
                return finish(Status::IoError, "Cannot move " + e.path().string() + " into place.");
        }
        fs::rename(fresh / kMarkerName, dest / kMarkerName, ec);
        if (ec) return finish(Status::IoError, "Cannot write the install marker.");
    }
    if (!writeRecord(dest, state, plan, sources)) return finish(Status::IoError, "Cannot write " + (dest / kUpgradeRecord).string() + ".");
    fs::remove_all(stage, ec);
    cleanup.dir.clear();
    lock.release();
    result.status = Status::Ok;
    result.message = "Upgraded with " + std::string(source.release->name) + ".";
    if (th) return options.prepareGraphics ? finishPrepared(std::move(result), dest, progress, packNote) : result;
    return finishPacked(result, dest, options, progress, packNote);
}

// ---------------------------------------------------------------- older launchers' folders
std::vector<fs::path> legacyInstalls(const fs::path& installDir) {
    std::vector<fs::path> out;
    std::error_code ec;
    std::vector<std::string> names = {"pc", "ps2-usa"};
    for (const auto& r : kXboxReleases) names.push_back(r.folder);
    for (const auto& n : names)
        if (fs::is_regular_file(installDir / n / kMarkerName, ec)) out.push_back(installDir / n);
    return out;
}

bool migrateLegacyInstall(const fs::path& installDir, const std::string& preferred) {
    std::error_code ec;
    if (fs::exists(installDir / kMarkerName, ec)) return false;
    for (const char* f : {"FSW.BLT", "Chapters", "assets"})
        if (fs::exists(installDir / f, ec)) return false;  // a damaged install of its own: the user repairs it
    const auto legacy = legacyInstalls(installDir);
    fs::path from;
    for (const auto& l : legacy)
        if (!preferred.empty() && l.filename() == preferred) from = l;
    if (from.empty() && legacy.size() == 1) from = legacy.front();
    if (from.empty()) return false;
    FolderLock lock;
    if (!lock.acquire(from)) return false;
    for (const auto& e : fs::directory_iterator(from, ec)) {
        if (e.path().filename() == kMarkerName) continue;
        if (fs::exists(installDir / e.path().filename(), ec)) return false;
    }
    for (const auto& e : fs::directory_iterator(from, ec))
        if (e.path().filename() != kMarkerName && !moveInto(e.path(), installDir / e.path().filename())) return false;
    fs::rename(from / kMarkerName, installDir / kMarkerName, ec);
    if (ec) return false;
    lock.release();
    for (const char* partial : {"fsw_pc.partial", "ps2-usa.partial"}) fs::remove(installDir / partial, ec);
    if (fs::is_empty(from, ec)) fs::remove(from, ec);
    return true;
}

}  // namespace fsw::install

namespace fsw::install {
// ---------------------------------------------------------------- repair
namespace {
// The PS2 levels the install takes from another release than its primary, and that release: the record's [levels]
// (an upgraded install), else the import marker.
LevelSet importNeeded(const fs::path& dest, const Release* primary, const Release** from) {
    LevelSet levels = 0;
    *from = nullptr;
    std::string text;
    if (ini::readFile(dest / kUpgradeRecord, text)) {
        const ini::Document doc = ini::parse(text);
        if (const auto* section = doc.section("levels"))
            for (const auto& e : section->entries) {
                const Release* r = releaseById(e.value);
                const int i = levelIndex(e.key);
                if (!r || i < 0 || r == primary || r->family != Family::Ps2) continue;
                levels |= 1u << i;
                *from = r;
            }
        return levels;
    }
    std::string source, serial;
    for (const auto& l : importedLevels(dest, &source, &serial))
        if (const int i = levelIndex(l); i >= 0) levels |= 1u << i;
    *from = ps2Release(source, serial);
    return *from ? levels : 0;
}
}  // namespace

std::vector<RepairSource> repairSources(const fs::path& dest) {
    std::vector<RepairSource> out;
    const Release* primary = releaseOf(installedManifest(dest));
    if (!primary) return out;
    const auto sources = recordedSources(dest);
    auto path = [&](const Release* r) {
        const auto it = sources.find(r->id);
        return it == sources.end() ? fs::path() : it->second;
    };
    out.push_back({primary, path(primary), 0});
    const Release* from = nullptr;
    if (const LevelSet levels = importNeeded(dest, primary, &from); levels && from) out.push_back({from, path(from), levels});
    for (const ExtraFile& f : extraFiles(dest))
        if (std::ranges::none_of(out, [&](const RepairSource& s) { return s.release == f.from; })) out.push_back({f.from, path(f.from), 0});
    return out;
}

VerifyReport checkImportedLevels(const fs::path& dest, bool hash, const ProgressFn& progress) {
    const Release* primary = releaseOf(installedManifest(dest));
    const Release* from = nullptr;
    const LevelSet need = primary ? importNeeded(dest, primary, &from) : 0;
    VerifyReport report;
    if (!need && !hasEpilogue3(dest)) return report;
    if (need) {
        std::string source, serial;
        auto have = importedLevels(dest, &source, &serial);
        auto want = levelNames(need);
        std::sort(have.begin(), have.end());
        std::sort(want.begin(), want.end());
        if (have != want || ps2Release(source, serial) != from) {
            report.kind = VerifyReport::Kind::Damaged;
            report.bad.push_back({kPs2ImportMarker, hasEpilogue3(dest) ? FileState::Kind::WrongHash : FileState::Kind::Missing});
            return report;
        }
    }
    return checkEpilogue3(dest, hash, progress);
}

namespace {
// One file of another release: it takes the primary's file's place in the report.
void checkExtra(const fs::path& dest, const ExtraFile& f, const ProgressFn* progress, VerifyReport& report) {
    const auto& files = f.from->manifest().files;
    const auto want = std::ranges::find_if(files, [&](const ManifestFile& m) { return f.path == m.path; });
    if (want == files.end()) return;
    std::erase_if(report.bad, [&](const FileState& b) { return b.path == f.path; });
    ++report.checked;
    std::error_code ec;
    const uint64_t size = fs::file_size(dest / f.path, ec);
    if (ec) report.bad.push_back({f.path, FileState::Kind::Missing});
    else if (size != want->size) report.bad.push_back({f.path, FileState::Kind::WrongSize});
    else if (progress) {
        Progress p;
        p.phase = Progress::Phase::Verifying;
        p.file = f.path;
        p.bytesTotal = size;
        bool cancelled = false;
        const std::string hash = hashFile(dest / f.path, [&](uint64_t n) {
            p.bytesDone += n;
            cancelled = *progress && !(*progress)(p);
            return !cancelled;
        });
        if (cancelled) report.kind = VerifyReport::Kind::Cancelled;
        else if (hash != want->sha256) report.bad.push_back({f.path, FileState::Kind::WrongHash});
    }
    if (report.kind == VerifyReport::Kind::Ok || report.kind == VerifyReport::Kind::Damaged)
        report.kind = report.bad.empty() ? VerifyReport::Kind::Ok : VerifyReport::Kind::Damaged;
}
}  // namespace

VerifyReport verifyAll(const fs::path& dest, const ProgressFn& progress) {
    VerifyReport report = verify(dest, progress, installedManifest(dest));
    const bool same = report.kind != VerifyReport::Kind::Damaged || report.markerManifest == manifestId(installedManifest(dest));
    for (const ExtraFile& f : extraFiles(dest))
        if (same && (report.kind == VerifyReport::Kind::Ok || report.kind == VerifyReport::Kind::Damaged)) checkExtra(dest, f, &progress, report);
    return report;
}

VerifyReport quickCheckAll(const fs::path& dest) {
    VerifyReport report = quickCheck(dest, installedManifest(dest));
    if (report.kind != VerifyReport::Kind::Ok) return report;
    if (holdsTh(dest)) {
        for (const ExtraFile& f : extraFiles(dest)) checkExtra(dest, f, nullptr, report);
        return report;
    }
    const VerifyReport e3 = checkImportedLevels(dest, false);
    if (e3.kind == VerifyReport::Kind::Ok || e3.kind == VerifyReport::Kind::NotInstalled) return report;
    report.kind = VerifyReport::Kind::Damaged;
    if (e3.bad.empty()) report.bad.push_back({std::string(kPs2ImportDir) + "/" + kPs2ImportMarker, FileState::Kind::Missing});
    for (const auto& f : e3.bad) report.bad.push_back({std::string(kPs2ImportDir) + "/" + f.path, f.kind});
    return report;
}

bool hasUpgradeRecord(const fs::path& dest) {
    std::error_code ec;
    return fs::is_regular_file(dest / kUpgradeRecord, ec);
}

Result repair(const fs::path& dest, const std::vector<fs::path>& chosen, const InstallOptions& options,
              const ProgressFn& progress, std::string* packNote) {
    Result result;
    auto finish = [&](Status status, std::string message) {
        result.status = status;
        result.message = std::move(message);
        return result;
    };
    const Manifest& manifest = installedManifest(dest);
    const Release* primary = releaseOf(manifest);
    std::error_code ec;
    if (!primary || !fs::is_regular_file(dest / kMarkerName, ec))
        return finish(Status::BadData, "No install to repair in " + dest.string() + ": install the game again.");
    std::map<std::string, fs::path> sources = recordedSources(dest);
    std::map<std::string, std::pair<fs::path, UpgradeSource>> picked;  // the sources the player chose now, by release
    for (const fs::path& c : chosen) {
        UpgradeSource s = identifyUpgradeSource(c, primary->th());
        if (!s.release) return finish(Status::DiscRejected, s.error);
        sources[s.release->id] = sourceToRecord(c, s.installFolder);
        picked[s.release->id] = {c, s};
    }
    auto sourceOf = [&](const Release* r, fs::path* path, UpgradeSource* s) -> std::string {
        if (const auto it = picked.find(r->id); it != picked.end()) {
            *path = it->second.first;
            *s = it->second.second;
            return {};
        }
        const auto it = sources.find(r->id);
        if (it == sources.end() || !sourceExists(it->second))
            return "Choose your " + std::string(r->name) + " source (disc image, game folder or installer) to repair " +
                   (it == sources.end() ? std::string("this install.") : "it: " + pathToUtf8(it->second) + " is not there.");
        *path = it->second;
        *s = identifyUpgradeSource(*path, primary->th());
        if (s->release != r) return pathToUtf8(*path) + " is no longer " + r->name + ": choose your " + r->name + " source.";
        return {};
    };
    std::vector<std::string> repaired;
    // 1. the PS2 levels taken from another release (<install>/PS2): from their source when missing or damaged
    const Release* from = nullptr;
    const LevelSet need = importNeeded(dest, primary, &from);
    if (need && from) {
        const auto report = checkImportedLevels(dest, true, progress);
        if (report.kind == VerifyReport::Kind::Cancelled) return finish(Status::Cancelled, "Cancelled.");
        if (report.kind != VerifyReport::Kind::Ok) {
            fs::path path;
            UpgradeSource s;
            if (const std::string why = sourceOf(from, &path, &s); !why.empty()) return finish(Status::DiscRejected, why);
            if (s.release->family != Family::Ps2) return finish(Status::DiscRejected, "Choose a PS2 source for the PS2 levels.");
            FolderLock lock;
            if (!lock.acquire(dest)) return finish(Status::Busy, "Another install or repair is using " + dest.string() + ".");
            const fs::path stage = dest / ".fsw-upgrade";
            fs::remove_all(stage, ec);
            fs::create_directories(stage, ec);
            const Result r = importFromSource(path, s, need, dest, stage, progress);
            fs::remove_all(stage, ec);
            if (r.status != Status::Ok) return r;
            result.filesWritten += r.filesWritten;
            result.bytesWritten += r.bytesWritten;
            std::vector<std::string> titles;
            for (int i = 0; i < kLevelCount; ++i)
                if (need & (1u << i)) titles.push_back(kLevels[i].title);
            std::string list;
            for (const auto& t : titles) list += (list.empty() ? "" : ", ") + t;
            repaired.push_back(std::string(from->name) + " (" + list + ")");
        }
    }
    // 2. the primary release: every file's SHA-256 (through the packages of a packed install). A file of another release
    // that stands in the place of one of its own is not looked at here and stays aside while the primary is repaired.
    const auto extras = extraFiles(dest);
    const auto extraOf = [&](std::string_view path) {
        return std::ranges::find_if(extras, [&](const ExtraFile& f) { return f.path == path; });
    };
    VerifyReport v = verify(dest, progress, manifest);
    if (v.kind == VerifyReport::Kind::Cancelled) return finish(Status::Cancelled, "Cancelled.");
    if (const auto n = std::erase_if(v.bad, [&](const FileState& f) { return extraOf(f.path) != extras.end(); });
        n && v.bad.empty() && v.kind == VerifyReport::Kind::Damaged)
        v.kind = VerifyReport::Kind::Ok;
    const fs::path aside = dest / ".fsw-upgrade" / "aside";
    if (v.kind != VerifyReport::Kind::Ok) {
        fs::path path;
        UpgradeSource s;
        if (const std::string why = sourceOf(primary, &path, &s); !why.empty()) return finish(Status::DiscRejected, why);
        if (s.installFolder)
            return finish(Status::DiscRejected, "Choose your " + std::string(primary->name) + " disc image, game folder or installer to repair it.");
        std::vector<fs::path> put;
        for (const ManifestFile& f : manifest.files)
            if (const auto e = extraOf(f.path); e != extras.end() && fs::exists(dest / f.path, ec)) {
                fs::create_directories((aside / f.path).parent_path(), ec);
                fs::rename(dest / f.path, aside / f.path, ec);
                if (!ec) put.push_back(f.path);
            }
        Result r = install(path, dest, progress, manifest);
        for (const fs::path& f : put) fs::rename(aside / f, dest / f, ec);
        fs::remove_all(aside.parent_path(), ec);
        result.filesWritten += r.filesWritten;
        result.filesKept = r.filesKept;
        result.bytesWritten += r.bytesWritten;
        if (r.status != Status::Ok) return finish(r.status, r.message);
        repaired.insert(repaired.begin(), std::string(primary->name) + " (" + std::to_string(r.filesWritten) + (r.filesWritten == 1 ? " file)" : " files)"));
    }
    // 3. the files of other releases, each from its own source
    std::set<const Release*> givers;
    for (const ExtraFile& f : extras) givers.insert(f.from);
    for (const Release* giver : givers) {
        std::vector<ExtraFile> bad;
        for (const ExtraFile& f : extras) {
            VerifyReport one;
            one.kind = VerifyReport::Kind::Ok;
            if (f.from == giver) checkExtra(dest, f, &progress, one);
            if (one.kind == VerifyReport::Kind::Cancelled) return finish(Status::Cancelled, "Cancelled.");
            if (one.kind != VerifyReport::Kind::Ok) bad.push_back(f);
        }
        if (bad.empty()) continue;
        fs::path path;
        UpgradeSource s;
        if (const std::string why = sourceOf(giver, &path, &s); !why.empty()) return finish(Status::DiscRejected, why);
        const OwnedManifest files = filesOf(bad, giver);
        const fs::path stage = dest / ".fsw-upgrade";
        fs::remove_all(stage, ec);
        const Result r = takeFiles(path, s, files.manifest, stage / "files", progress);
        const bool moved = r.status == Status::Ok && moveFiles(stage / "files", files.manifest, dest);
        fs::remove_all(stage, ec);
        if (r.status != Status::Ok) return r;
        if (!moved) return finish(Status::IoError, "Cannot move the files into place.");
        result.filesWritten += r.filesWritten;
        result.bytesWritten += r.bytesWritten;
        repaired.push_back(std::string(giver->name) + " (" + std::to_string(bad.size()) + (bad.size() == 1 ? " file)" : " files)"));
    }
    updateRecordSources(dest, sources);
    if (repaired.empty()) {
        if (!options.prepareGraphics || preparedCurrent(dest)) return finish(Status::Ok, "Nothing to repair: every file is right.");
        // only the prepared levels are missing or of an older version
        return finishPrepared(finish(Status::Ok, "Every file is right."), dest, progress, packNote);
    }
    std::string message = "Repaired: ";
    for (size_t i = 0; i < repaired.size(); ++i) message += (i ? "; " : "") + repaired[i];
    result.status = Status::Ok;
    result.message = message + ".";
    if (primary->th()) return options.prepareGraphics ? finishPrepared(std::move(result), dest, progress, packNote) : result;
    return finishPacked(result, dest, options, progress, packNote);
}

}  // namespace fsw::install
