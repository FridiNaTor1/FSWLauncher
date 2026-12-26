#pragma once
// The pages of the menus are the same whatever the game was installed from. The makers built them three times (Xbox, PC,
// PS2): most are equal, some have another arrangement or buttons drawn into the page for one device, some exist on one
// machine only. Here the ones that differ are laid out anew, and what is left of the machines goes from the others.
namespace fswth::import {
struct MenuFile;
// They are part of the prepared levels: whoever changes what comes out here raises kRevision (fswth/prepared/level.h), or
// installs that are there already keep the old pages (tools/th/check_menu_pages.py looks after it).
// `mission`: the pages of a level, not of the shell
void StandardPages(MenuFile& file, bool mission);
}  // namespace fswth::import
