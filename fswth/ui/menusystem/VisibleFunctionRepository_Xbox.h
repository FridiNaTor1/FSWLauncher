#pragma once
#include "fswth/fwd.h"

namespace fswth {

bool IsXbox();
bool IsPC();
bool AsianJewelVisible(unsigned int dt, CUIControl *pControl);
bool AccountVisible(unsigned int dt, CUIControl *pControl);
bool ChooseAccountDownArrowVisible(unsigned int dt, CUIControl *pControl);
bool RecordReplayVisible(unsigned int dt, CUIControl *pControl);
bool ReplayerPlayVisible(unsigned int dt, CUIControl *pControl);
bool ReplayerPauseVisible(unsigned int dt, CUIControl *pControl);
bool XboxMessageVisible(unsigned int dt, CUIControl *pControl);
bool XboxFriendsMessageVisible(unsigned int dt, CUIControl *pControl);
bool XboxPasscodeOutlineSelectedVisible(unsigned int dt, CUIControl *pControl);
bool XboxPasscodeOutlineVisible(unsigned int dt, CUIControl *pControl);
bool XboxPasscodeVisible(unsigned int dt, CUIControl *pControl);

extern CUIDataRegistryObj g_RegistryAccountVisible;
extern CUIDataRegistryObj g_RegistryChooseAccountUpArrowVisible;
extern CUIDataRegistryObj g_RegistryChooseAccountDownArrowVisible;
extern CUIDataRegistryObj g_RegistryAsianJewelVisible;
extern CUIDataRegistryObj g_RegistryRecordReplayVisible;
extern CUIDataRegistryObj g_RegistryReplayerPlayVisible;
extern CUIDataRegistryObj g_RegistryReplayerPauseVisible;
extern CUIDataRegistryObj g_RegistryXboxMessageVisible;
extern CUIDataRegistryObj g_RegistryXboxFriendsMessageVisible;
extern CUIDataRegistryObj g_RegistryXboxPasscodeOutlineVisible;
extern CUIDataRegistryObj g_RegistryXboxPasscodeOutlineSelectedVisible;
extern CUIDataRegistryObj g_RegistryXboxPasscodeVisible;

}  // namespace fswth
