#pragma once
#include "network/way.h"

#include <functional>
#include <memory>
#include <string>

class CUIControl;
class CUIFunctionalButton;
class CUIMenu;
class CUITextEditControl;

namespace ui {
std::shared_ptr<CUIMenu> OnlinePauseLayout();
// adhoc: two nearby handhelds (network/adhoc.h) instead of a WarriorSpy account.
// lan: the local network without a server (network/lan.h, the original's system link).
void OpenOnlineAccount(const CUIFunctionalButton& style, bool adhoc = false, bool lan = false);
// The connection of the whole run (network/sign_in.h): once a frame, in the menus and in the missions.
void TickOnline();
// The OptiMatch confirmation follows the password and compatibility checks.
void ConfirmJoinGame(fsw::warriorspy::Quality quality, bool passwordRequired, std::function<void()> join);
void LeaveRoom();
void ResumeLobby();
void CancelOnline();
// The on-screen keyboard's panel for `input`: the port's own (ui/our_art.h: PC lacks SHELL_EDIT_GRID, and the PS2 /
// Xbox one has its letters drawn in) with the characters in the installed font at the input's cells. Account names,
// passwords, filters, the profile name and the cheat code entry use it on every install.
std::unique_ptr<CUIControl> EditGridArt(const CUITextEditControl& input);
// The WarriorSpy username then password editors; `done` gets both (not called when either is left empty).
void PromptAccount(std::function<void(std::string nick, std::string password)> done);
}
