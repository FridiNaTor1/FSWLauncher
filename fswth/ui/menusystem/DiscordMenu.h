#pragma once
// JOIN OUR DISCORD, the port's NETSTATE_DISCORD: the community's card with its QR code, OPEN LINK and BACK. The link and its
// opener are the first game's too (engine/platform/discord_link.h).

namespace fswth::discord_menu {

void AddMenu();
enum Entry { OPEN, BACK };
// A page is entered or left: the card is only in memory while its page is there
void SetShown(bool bShown);

}  // namespace fswth::discord_menu
