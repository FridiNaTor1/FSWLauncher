#pragma once
// The port's own: the pages for WarriorSpy's accounts, which the console made and signed in with a program of its own.
// NETSTATE_GAMESPY_LOGIN: name and password, and whether the account is a new one; NETSTATE_GAMESPY_REGISTRATION: the
// letters of one of the two. (The PC version had states of these names for its service.)
#include <string>

namespace fswth::account_menu {

void AddMenus();

// The page starts with this name (one whose password is needed) or empty.
void Start(const std::string &name);
// What the page is still waiting for: signed in (Done), a field is to be written (Edit), or the
// Discord page is asked for
enum class Next { Stay, Edit, Done, Discord };
Next Choose(int entry);
Next Wait();
void Leave();

// Letters: true when "Accept" was chosen
bool IsEntered();
void Restore();
void ChangeCase();

}  // namespace fswth::account_menu
