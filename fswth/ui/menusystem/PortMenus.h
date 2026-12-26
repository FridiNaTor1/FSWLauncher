#pragma once

#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

// The port's own entries, added to the menus of menu.ui after they were read
void AddPortMenus();
CUIMenu *FindMenu(CRC name);
void SwitchVoice();
CRC GetRefusal();  // the line that says why the last save can't be loaded
void SaveSettings();   // settings::Save. A page over the player's says so when it fails, once until it works again
bool IsUnsavedNews();  // that page is due; true once

// Pages of the port's own, made of the controls of menu.ui
namespace port_menus {

using Text = const wchar *(*)(CRC);
using Update = void (*)(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times);

// A page with a heading, a dark panel (or none) and an empty list; null: menu.ui hasn't been read
CUIMenu *MakePage(CRC name, CRC heading, bool bPanel = true);
// Entries of its list: a value with an arrow on both sides, a check box, one just to be chosen
CUIControl *MakeSelector(CRC name, CRC label, Text text, Update update);
CUIControl *MakeCheckBox(CRC name, CRC label, bool (*checked)(unsigned int, CUIControl *), Update update);
CUIControl *MakeEntry(CRC name, CRC label);
CUIStaticTextControl *MakeText(CRC key);

CUIControl *Copy(CUIControl *pFrom, CUIControl *pTo);
// Off its parent and gone; after CUIControl::RemoveChild it is the caller's
void Drop(CUIControl *pParent, CUIControl *pChild);
void Place(CUIControl *pControl, float x, float y);
CUIStaticTextControl *AsText(CUIControl *pControl);

}  // namespace port_menus

}  // namespace fswth
