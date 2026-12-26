#pragma once
// The port's own menu text (QoL, owner's decision 2026-12-15: the menus are the same on every install, so their text
// is part of the port, in every language the game has). Three tables per language, embedded from fsw/data/text/:
//   game-<CODE>.txt  every "menu.*" / "code.*" string of the PC, PS2 PAL and Xbox Europe releases (the PC's wording
//                    first; tools/text/menu_text.py builds it from the releases' LNG files)
//   port-<CODE>.txt  the port's wording over those (console wording made neutral: memory cards, DUALSHOCK, console
//                    button names, network configuration files) and keys of its own
//   ui-<CODE>.txt    translations of the port's native English captions ("Video", "Quit"...), by English text
//   say-<CODE>.txt   how a lesson's spoken line names the touch screen's buttons or the bound keys (Spoken below)
// Lines are `<name or English text> TAB <text>`, '#' starts a comment line, \n \r \t \\ are escapes. A name may be
// `0xxxxxxxxx` (the key's CRC in lower-case hex, for keys whose name is unknown: lesson text the level data names by
// CRC) and may end in `@kbm`: that row is the key's wording while the player uses keyboard and mouse (lesson text
// whose steps differ there, from the PC release's own wording) or `@touch`: the wording on the touch screen (the
// title's press-start line).
// QoL (owner, 2026-12-15): lesson / hint text that names buttons is the port's too, so it names the buttons of the
// device in use on every install (PS2 PAL wording for controllers, the PC's for keyboard and mouse).
// LocationGetString answers a level's override table first, then these (port, then game), then the install's table.
// Button tokens in the text become the active device's names through the labeler the UI sets: {OK} / {BACK} the
// menus' accept / back (South / North on a pad, Return / Escape), {A} {B} {X} {Y} the pad's positional face buttons
// (South, East, West, North: PS2 Cross / Circle / Square / Triangle; the keyboard's Action / Cancel / Take cover /
// Switch teams keys), {FACE} (turn the team: South, the keyboard's Facing key), {START}; the other pad buttons {LB} {RB} {LT} {RT} (PS2 L1 R1 L2 R2), {LSB} {RSB} (L3 R3),
// {SELECT}, {LS} {RS} (the sticks), {DPAD} and {DUP} {DDOWN} {DLEFT} {DRIGHT}; and the PC's commands by their KeyMap
// names ({ACTION_BUTTON}, {FACING}, {INDIRECT_FIRE} ...: the bound key, or the pad button that does the same).
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace fsw::menutext {

// Loads the tables of a TLanguage (none for an unknown one); Clear drops them (LocationCleanup).
void Setup(int language);
void Clear();
int Language();  // the language Setup loaded (0: none)

// The text of a key (CalcStrCRC of the name), tokens expanded; nullptr when the tables have none. The pointer stays
// valid until Clear / Setup.
const char16_t* Find(uint32_t key);
bool Has(uint32_t key);
// A native caption in the current language (nullptr: none, or English); Tr: the translation or the caption itself.
const char16_t* Translate(std::u16string_view english);
const char16_t* Translate(std::string_view english);  // UTF-8
inline const char16_t* Tr(const char16_t* caption) {
    const char16_t* t = caption ? Translate(std::u16string_view(caption)) : nullptr;
    return t ? t : caption;
}
inline const char16_t* Tr(const std::u16string& caption) {
    const char16_t* t = Translate(std::u16string_view(caption));
    return t ? t : caption.c_str();
}

// The labeler: the active device's name for a token ("A", "Cross", "Left mouse"); `state` changes whenever the names
// change (device or bindings) so cached expansions are redone.
using Labeler = std::function<std::u16string(std::u16string_view token)>;
void SetLabeler(Labeler labeler);
void SetLabelState(uint32_t state);
// Whether the `@kbm` rows answer (the player uses keyboard and mouse).
void SetKeyboard(bool keyboard);
// Whether the `@touch` rows answer (the player uses the Android touch screen; they win over `@kbm`).
void SetTouch(bool touch);
// In a headset the `@hands` or `@vr` (controllers) rows answer before those.
enum class Headset { None, Controllers, Hands };
void SetHeadset(Headset headset);
Headset InHeadset();
// The key of a table row's name (CalcStrCRC, or the `0x` CRC) and whether it is an `@kbm` row.
uint32_t KeyOf(std::string_view name, bool* keyboard);
// Expands the tokens of `text` with the labeler (unknown tokens stay as written).
std::u16string Expand(std::u16string_view text);

// A lesson's spoken line (its subtitle, in the language of the level's records) names the pad's buttons. With touch or
// the keyboard in use the say-<CODE> table's rows turn that into the names there, one after the other; with a pad the
// line stays. `xbox`: the line is an Xbox or PC release's, whose pad has other names.
// In a headset only that pad's names go (English), for lesson::wording() to find.
std::u16string Spoken(int language, bool xbox, std::u16string line);

// For tests and tools: parse one table (the embedded format) into `out`, keys as CalcStrCRC of the first field.
// Returns the number of rows.
int ParseTable(std::string_view data, const std::function<void(std::string_view, std::u16string)>& row);
// Every embedded table's name ("game-ENG") and bytes, for the tests.
void ForEachTable(const std::function<void(std::string_view name, std::string_view data)>& fn);

}  // namespace fsw::menutext
