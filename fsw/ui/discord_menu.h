#pragma once
// The port's "Join our Discord!" screen (owner 2026-12-17; no counterpart in the original): the Online menu's entry
// opens a page with the community's QR card (tools/brand/discord_qr.py -> fsw/ui/assets/discord-qr.png) large in
// the middle, and two buttons below it: Open Link (the link in the device's browser) and Back (the Online menu;
// the platform's back / cancel button does the same).
//
// The link and its opener: platform/discord_link.h, shared with Ten Hammers. A failure shows "Could not open the link."
// (port text port.discord.openFailed) in the front end's message box.
#include "platform/discord_link.h"

class CUIFunctionalButton;

namespace ui::discord {

using namespace fsw::discord;

// The screen, its buttons in `style`'s art and font (the Online menu's entry). Back returns to the current menu.
void Open(const CUIFunctionalButton& style);

}  // namespace ui::discord
