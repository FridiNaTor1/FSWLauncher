#pragma once
// Language packages (notes/ASSETS.md section 9): every language of an install is one package of the asset pipeline,
// `assets/lang-<folder>.fswp`, holding the language's logical files: its text table, its movies (the PS2 Europe
// disc's attract loop per language), its fonts, and `Languages/<Folder>/language.ini`, the description the game reads
// to list the language. The pack step writes the descriptions from the install's own files (the primary release's
// tables stay logical files under their disc names, only their chunks move into the language's package); an upgrade
// keeps a language the new primary lacks as files of its own (`Languages/<Folder>/Text.lng`, `Movies/...`); a mod
// adds or changes a language through the override build (fsw --rebuild-assets with a `languages/<Folder>/` folder:
// its language.ini, text.txt and per-language speech). Every platform reads the same packages (the Vita through
// its stored-chunk copy).
//
// language.ini:
//   [language]
//   name = Français          the language's own name (UTF-8), shown in the game's and the launcher's lists
//   code = FRE               fsw.ini [game] language; built-in ENG FRE GER ITA SPA JPN KOR, anything else a new one
//   locale = fr              ISO 639-1, matched against the system language
//   text = LANGUAGE/TEXT_FRE.LNG   logical path of the LNG table (install-relative)
//   font = Language/Japanese.font  optional
//   fallback = English       optional: keys the table lacks come from this language (a table of another release
//                            or a partial translation); without it a missing key stays missing as in the original
//   [movies]                 the game's movie file name -> logical path of this language's copy
//   ATTRACT1.PSS = VIDEO/ATTRACTF.PSS
//   [sources]                where each part comes from (release ids, fsw_upgrade.ini; "mod" for a mod)
//   text = ps2-eu
//   speech = pc              the release whose levels' speech plays (no release has speech in two languages)
//   movies = ps2-eu
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fsw::assets {

inline constexpr const char* kLanguagesDir = "Languages";
inline constexpr const char* kLanguageInfoName = "language.ini";

struct LanguagePack {
    std::string folder;  // "French" (the folder under Languages/)
    std::string name, code, locale;
    std::string text, font, fallback;
    std::vector<std::pair<std::string, std::string>> movies;   // movie name (upper case) -> logical path
    std::vector<std::pair<std::string, std::string>> sources;  // part -> release id
    std::string source(std::string_view part) const;
    std::string movie(std::string_view name) const;  // "" when the language has no copy of its own
};

// language.ini <-> LanguagePack. Parse needs `code` and `text` (or a fallback: a speech / movie-only package); the
// folder name stands in for a missing name.
bool ParseLanguagePack(std::string_view folder, std::string_view ini, LanguagePack* out);
std::string SerializeLanguagePack(const LanguagePack& pack);
// "Languages/French/language.ini"
std::string LanguageInfoPath(std::string_view folder);
// The package group of a language ("lang-french"): assets/lang-french.fswp.
std::string LanguagePackGroup(std::string_view folder);

// The language packages of the install in `root`: Languages/*/language.ini read through the mounted packages (and the
// override build: mods), else from loose files. Sorted by folder.
std::vector<LanguagePack> ListLanguagePacks(const std::filesystem::path& root);

// Speech per language: a sound override that holds only while that language is active (kLanguageSoundOverride), keyed
// by SHA-256 over "FSWLANG1\0", the upper-case code, '\0' and the original sound's key. FindSoundOverride asks for the
// active language's first.
void LanguageSoundKey(std::string_view code, const uint8_t key[32], uint8_t out[32]);
void SetAssetLanguage(std::string_view code);  // the game's current language (its code); "" = none
std::string AssetLanguage();

}  // namespace fsw::assets
