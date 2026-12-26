#pragma once
// Language selection and the text file path (C:/FSW/FSW/Utility/LocationStrings.cpp, C:/FSW/FSW/Main/LoadPAK.cpp
// CDirectFile), ported:
//   LocationGetLanguageName 0x15c6d0  TLanguage -> name (table 0x4f4cf8: Error, English, Japanese, German, French,
//                                     Spanish, Italian, Korean, Chinese, Portuguese; past 9: "Error")
//   LocationCurrLanguage 0x15c6c8     the language SetupLanguage loaded (0x70dd68)
//   SetupLanguage 0x15c510            "d:\Language\Text_%s.lng" with the language's name, opened by CDirectFile and
//                                     read whole (FUN_0015c460) into the text table (engine/interface/location_table.h;
//                                     format: notes/RE.md "Text")
//   LocationSetup 0x15c5e8            CSettings +0x101c's language, else English (1)
//   LocationCleanup 0x15c648, LocationOverridesSetup 0x15c698 (a level's "<Language>.lng", searched first),
//   LocationGetString 0x15c6f8, LocationStringExitsts 0x15c750, LocationFormatStringArray 0x15c7b8,
//   CUIFunctionHelper::LoadLanguage 0x1d2e10 (the options menu's language change; LocationLoadSettingsLanguage)
//   CDirectFile::CDirectFile 0x1597b8 the disc path of a game path: _splitpath; the folder without its leading '\'
//                                     and the file name are cut to 8 characters (ISO 9660 level 1 names); a name
//                                     containing "training" / "Chapter" / "Epilogue" becomes "train<rest>" /
//                                     "chap<rest>" / "DL<rest>"; then "<folder>\<name><ext>" through MMIFILE::Open.
//                                     So "d:\Language\Text_English.lng" is "Language\Text_Eng.lng" =
//                                     LANGUAGE/TEXT_ENG.LNG on the disc.
// Character set of the five files: UCS-2, Latin-1 letters plus U+2013 / U+2019; "\r\n" line breaks; two code points
// stand for console glyphs in Sony's required wording: U+00A3 ('£') a non-breaking space ("Memory£Card£(PS2)"), U+00BC
// ('¼') the registered mark of "PlayStation¼2" / "DUALSHOCK¼2" (the UI font's business; CHUDTextWordWrap breaks only
// at ' ' / '\t', so '£' never breaks a line).
// The port: the language comes from the settings (fsw.ini [game] language: a code or "system") instead of the PS2
// language menu (CUIFunctionHelper::LanguageMenu 0x1d2c38, the "LocMenu" screen), which wrote CSettings +0x101c; the
// Audio menu and the launcher change it (PickLanguage below).
// Language packages (engine/assets/languages.h, notes/ASSETS.md section 9): a packed install lists its languages in
// Languages/<Folder>/language.ini; the text then comes from the package's table (any release's, or a mod's), a
// package with a code the game does not know is a new language (TLanguage kLanguageCustom + n), and the package's
// movies replace the game's by name. Plain installs keep the disc's own tables as before.
#include <cstdint>
#include <string>
#include <vector>

enum TLanguage : int {
    kLanguageError = 0, kLanguageEnglish = 1, kLanguageJapanese = 2, kLanguageGerman = 3, kLanguageFrench = 4,
    kLanguageSpanish = 5, kLanguageItalian = 6, kLanguageKorean = 7, kLanguageChinese = 8, kLanguagePortuguese = 9,
    kLanguageRussian = 10,
};

inline constexpr int kLanguageCustom = 16;  // the first id of a language package the original has no TLanguage for

const char* LocationGetLanguageName(int language);
int LocationCurrLanguage();
// The language of the loaded table: another one than LocationCurrLanguage for a language the install has only the
// menus of (the port's menu text over the install's own table).
int LocationTableLanguage();
// Japanese has no spaces to break lines at: a line may break before any of its characters that is not one of the 35 a
// line must not start with (the Japanese disc's HUDWordWrap, SLPM_662.63 0x1fd930, table 0x500580). False when neither
// the language nor the loaded table is Japanese, and for Hangul, which breaks at spaces.
bool LocationBreaksBefore(char16_t c, int language, int tableLanguage);
inline bool LocationBreaksBefore(char16_t c) { return LocationBreaksBefore(c, LocationCurrLanguage(), LocationTableLanguage()); }
// fsw.ini's language code (ENG, FRE, GER, ITA, SPA, JPN, KOR; case ignored) -> TLanguage; 0 for anything else.
int LanguageFromCode(const std::string& code);
// TLanguage -> fsw.ini's code ("" for none).
const char* LanguageCode(int language);
// The language's own name in UTF-8 ("Français"), for the language choices.
const char* LanguageDisplayName(int language);
// An ISO 639-1 code ("fr", "de-AT", "ja_JP.UTF-8": the first two letters count) -> TLanguage; 0 when the game has
// no such language.
int LanguageFromLocale(const std::string& locale);
// The languages whose text table the install has and holds strings (the PC's Chinese / Portuguese tables are empty)
// and the menu-only ones (English, Japanese, Korean), in menu order (English first).
std::vector<int> AvailableLanguages();
bool LocationFontsCover(int language);  // the UI fonts can draw the language's script
// The language to use (QoL, replaces the PS2 language menu): `wanted` when the install has it, else the system's
// language, else English, else the first one the install has (an Asian release without English).
int PickLanguage(int wanted, int system, const std::vector<int>& available);
// Switches the text to `language` (LocationCleanup + SetupLanguage, English when it fails); unlike
// LocationLoadSettingsLanguage it also goes back to English.
bool LocationSwitchLanguage(int language);
// CDirectFile's path rule (see above): game path -> the path MMIFILE::Open gets.
std::string CDirectFilePath(const char* path);
// SetupLanguage's file for a language: the game path ("d:\Language\Text_English.lng").
std::string LanguageFilePath(int language);
// The Asian releases' font file of a language (Language/JAPANESE.FON, Japanese.font or a language package's), empty when
// the install has none.
std::vector<uint8_t> LocationLanguageFont(int language);
// SetupLanguage 0x15c510: loads the language's text table; true when the file exists, is not empty and holds a valid
// table (`size` receives the file size). Sets LocationCurrLanguage on success. As in the original, a table that is
// already set up refuses new data (SetupLanguage then cleans up and fails): call LocationCleanup first.
bool SetupLanguage(int language, int* size = nullptr);
bool LocationSetup();
void LocationCleanup();
void LocationOverridesSetup(const uint8_t* data, uint32_t size);  // the caller keeps `data` alive
// The string for a name key (CalcStrCRC of "menu.Shell.Profile.SaveProfile" etc.): the override table's, else the
// language table's; "" for an unknown key, "#UNINITIALIZED" before SetupLanguage.
const char16_t* LocationGetString(uint32_t key);
bool LocationStringExitsts(uint32_t key);  // (sic, the original's name)
inline bool LocationStringExists(uint32_t key) { return LocationStringExitsts(key); }
// Expands "%1".."%9" (args[0..n-1], n capped at 9) and "%%" into dst (dstLen characters including the NUL). Returns
// false when dst fills up (it is then NUL-terminated at its end) or the format ends in a lone '%'.
bool LocationFormatStringArray(char16_t* dst, uint32_t dstLen, const char16_t* fmt, const char16_t* const* args,
                               uint32_t n);
// CUIFunctionHelper::LoadLanguage without the mission-name refresh (CUIMissionDataManager::ResolveNames, UI code):
// reloads the text when the settings language is not English.
void LocationLoadSettingsLanguage(int settingsLanguage);
// Reads the install's language packages again (the asset mount changed; tests). Done on first use.
void LocationRescanLanguages();
// The logical path (install-relative) of the current language's own copy of a movie ("ATTRACT1.PSS"), "" when it
// has none.
std::string LocationLanguageMovie(const char* movieName);
