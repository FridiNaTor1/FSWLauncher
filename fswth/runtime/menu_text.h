#pragma once
// Where the game's texts come from; LocationGetString is the only one that asks. The menus' text is the port's, the same on
// every install (as in the first game), from two tables per language, built into the program from fswth/data/text:
//   game-<CODE>.txt  the game's own strings "ui.*", "code.*", "radar.*" (tools/th/menu_text.py)
//   port-<CODE>.txt  the port's wording over them (no console, WarriorSpy) and entries of its own
// Every other text is the install's, with its names of buttons changed by rules (runtime/text_rules.h).
// Lines: <name> TAB <text>, \n \r \t \\ escaped, '#' a comment. A second line for the same text, <name>@kbm, is the one with
// the keyboard and the mouse. "{A}" is a button, "{confirm}" or "{=ESC}" a command's or a certain key (runtime/prompts.h).
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth::menu_text {

// The tables of a language; none for one the port has no text in: the install's answers
void Setup(TLanguage language);
// null: not one of ours
const wchar *Find(CRC key);
// A text of the install for the device in use
const wchar *ChangeInstalls(CRC key, const wchar *text, TLanguage language);
// A film's subtitle
const wchar *ChangeFilms(const wchar *text, TLanguage language);

}  // namespace fswth::menu_text
