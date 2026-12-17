#pragma once
// The install side of the language packages (engine/assets/languages.h, notes/ASSETS.md section 9): which files of a
// release belong to which language, the language.ini descriptions the pack step writes, and the per-language merge
// of an upgrade (owner decision 2026-12-15: every language is kept; each part of a language comes from the release
// that has the best copy of it).
//
// Measured (`fsw --asset-inventory`, the six releases): no release has speech in more than one language: the PS2
// Europe disc's speech bank is the PS2 USA disc's byte for byte, Xbox Europe's wave banks Xbox USA's, the PC's English.
// So per language: text = the primary release's table when it has the language (its keys match its levels and menus),
// else the table of the release that had it (kept with English as the fallback for keys it lacks); speech = English,
// from the levels' release (the level merge already picks the 44.1 kHz PC / Xbox copies); movies = the per-language
// attract loops only the PS2 Europe disc has (ATTRACT1 / F / G / I / S.PSS), kept for every language whose primary
// lacks its own.
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "assets/languages.h"
#include "assets/vfs.h"
#include "assets/writer.h"
#include "install.h"

namespace fsw::install {

inline constexpr char kRussianTable[] = "Languages/Russian/Text.lng";
std::span<const uint8_t> russianTable();
// Generated files shared by desktop, Android and Vita preparation.
std::vector<assets::Source> languageSources(const assets::LanguagePack& pack);

struct KnownLanguage {
    const char* folder;  // "French"
    const char* code;    // "FRE" (fsw.ini)
    const char* locale;  // "fr"
    const char* name;    // own name, UTF-8
};
std::span<const KnownLanguage> knownLanguages();  // English, French, German, Italian, Spanish, Japanese, Korean, Russian
const KnownLanguage* knownLanguage(std::string_view folderOrCode);

// The language files of a release (from its manifest: tables, fonts, per-language movies), English first. Placeholder
// tables (under 1 KB) and copies of another table are not languages of their own.
struct ReleaseLanguage {
    std::string folder;
    std::string text;  // manifest path of the table
    std::string font;  // manifest path ("" none)
    std::vector<std::pair<std::string, std::string>> movies;  // movie name -> manifest path
};
std::vector<ReleaseLanguage> releaseLanguages(const Manifest& m);
// The language package group of a manifest file ("lang-french"), "" when it belongs to no single language.
std::string languageGroup(const Manifest& m, std::string_view path);

// The language.ini of each language of an install whose primary is `primary` (release id `primaryId`): the primary's
// own languages, merged with `existing` (language.ini of the install's own language files: kept by an upgrade, or an
// earlier pack's): a part the primary lacks (its table, a movie) comes from `existing`.
std::vector<assets::LanguagePack> mergeLanguagePacks(const Manifest& primary, std::string_view primaryId,
                                                     const std::vector<assets::LanguagePack>& existing);

// The install's files under Languages/ (`lib`: its packages, may be null), language.ini included, and the parsed
// language.ini of each language folder (loose files over the packages).
struct InstallLanguages {
    std::vector<std::string> loose, packaged;  // logical paths
    std::vector<assets::LanguagePack> packs;
};
InstallLanguages installLanguages(const fs::path& dest, const assets::Library* lib);
// The install's languages now (the merge above over its files; the preview and the game page).
std::vector<assets::LanguagePack> currentLanguages(const fs::path& dest);
// The languages the game lists: the install's and the ones its mods add (overrides.fswi: a mod's language package,
// asset_tool.h); a mod's copy of a language replaces the install's (the game mounts the overrides over the base).
std::vector<assets::LanguagePack> playableLanguages(const fs::path& dest);
// Whether Languages/ holds loose files (the pack step takes them in).
bool languagesLoose(const fs::path& dest);
// A repair: the language files in the packages come out as loose files (pack() takes them in again).
bool unpackLanguages(const fs::path& dest, std::string* error);

// The parts of `have` (an install's languages) that a primary with the languages `primary` lacks: a language whose
// table it lacks keeps its table, any language keeps the movies the primary has no copy of.
struct LanguagePart {
    std::string folder;
    bool text = false;
    std::vector<std::string> movies;  // movie names
    std::string textSource, movieSource;  // release ids
};
std::vector<LanguagePart> languagesToKeep(const std::vector<assets::LanguagePack>& have,
                                          const std::vector<assets::LanguagePack>& primary);
// Writes `parts` into `to`/Languages/<Folder>/ (Text.lng, Movies/<name>, language.ini), reading `have`'s logical
// files from the install / release in `from` (plain or packed). Text kept from another release falls back to English.
Status writeLanguageParts(const fs::path& from, const std::vector<assets::LanguagePack>& have,
                          const std::vector<LanguagePart>& parts, const fs::path& to, std::string* error);

}  // namespace fsw::install
