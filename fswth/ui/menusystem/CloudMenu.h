#pragma once
// The port's NETSTATE_CLOUDSAVE, from the PROFILES page: the profile under the cursor goes to WarriorSpy, or the one there
// comes to this device. First what is on both sides and a question, then the transfer, then what became of it.
#include "fswth/ui/menusystem/CStateUpdate.h"

namespace fswth::cloud_menu {

void AddMenu();
// `profile`: the one to upload; none: a download. True: an account is there; false: first the pages of the sign-in, which
// lead to the page too.
bool Choose(const wchar *profile);
// The page is entered or left
void SetShown(bool bShown);

enum class Next { Stay, Leave, SignIn };
Next Update(bool bAccept, bool bBack, int entry);
TLegendType GetLegend();

// The place of the profile that was just downloaded in the list, once; -1: none was
int TakeInstalled();

// For tests of the page's looks: the text of that name, with the widest name and the longest lines a slot can have
void ShowExample(const char *key, bool bUpload);

}  // namespace fswth::cloud_menu
