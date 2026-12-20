#pragma once
// The launcher's own text in the game's languages (owner, 2026-12-15): English, French, German, Italian, Spanish, Russian,
// Japanese, Korean (the launcher's fonts cover Latin and Cyrillic; Japanese / Korean add the glyphs of their text from the
// bundled Noto Sans Mono CJK subsets, launcher/ui/theme.cpp). The English text is
// the key; a string without a translation shows in English. Wording: the game's own terms where it has them (its menus'
// "Options", "Profils", "Sprachausgabe", ...), short and plain otherwise.
#include <string>
#include <string_view>

namespace fsw::launcher::l10n {

// Sets the launcher's language (a kLauncherLanguages code: ENG FRE GER ITA SPA RUS JPN KOR; anything else is English).
void setLanguage(std::string_view code);
std::string language();
// The translation of `english` in the launcher's language. An ImGui label "TEXT##id" keeps its "##id". The result
// stays valid for the process (English: `english` itself).
const char* tr(const char* english);
std::string tr(const std::string& english);
// All the Japanese ("JPN") or Korean ("KOR") text (UTF-8, the font atlas' glyphs); empty for the other languages.
std::string cjkText(std::string_view code);
// The rows without a Japanese / Korean translation (0 for the other languages; the tests).
int missingRows(std::string_view code);

}  // namespace fsw::launcher::l10n
