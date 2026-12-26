#pragma once
// The port's own menu art (tools/ui-art/ui_art.py, fsw/ui/assets/<name>.png; notes/MISSING_ASSETS.md "Our art"):
// the pictures that a release of the game lacks (PS2 NTSC / PAL, Xbox, PC; owner rule 2026-12-15: a picture every
// release has stays each install's own original, even where the releases draw it differently). An install may carry its own replacement
// as the logical file port/ui/<name>.png (a mod's files/port/ui/<name>.png after REBUILD MODS); else the picture
// built into the program is used.
#include <vector>

struct XBSurfaceRef;

namespace ui {

enum class OurArt {
    OptionButton, OptionButtonFocus, OptionSelector, OptionSelectorFocus, OptionTrack, OptionTrackFocus,
    OptionCursor, OptionCursorFocus, OptionBox, OptionBoxFocus, OptionChecked, OptionCheckedFocus,
    EditGrid, EditCursor,
    BrowserVoice, BrowserVoiceOff, BrowserLock, TradeAvailable,
    FriendOnline, FriendRequestReceived, FriendRequestSent, GameInviteReceived,
    VitaTouchRear, VitaTouchFront, VitaTouchIcons,
    Controller, ControllerVita,
    PadXbox, PadNintendo, PadSteamDeck, PadSteamController, PadPS4, PadPS5, PadSteamController2026,
    // the remade menu textures (tools/ui-art/ui_remake.py, notes/UI_REMAKE.md)
    ListWindow, ListWindowFocus, ListRow, ListRowFocus, ListArrowUp, ListArrowDown,
    ShellButton, ShellButtonFocus, ShellSelector, ShellSelectorFocus, Slider, SliderFocus,
    SliderCursor, SliderCursorFocus, TimelineBar, TimelineBarFocus, TimelineCursor, TimelineCursorFocus,
    PanelFrame, VideoBorder, EditBox, Password, PasswordFocus, BusyBox,
    HudBackTL, HudBackAR, HudBackG, HudBackR, HudFrameTL, HudFrameAR, HudFrameG, HudFrameR,
    // the main menu's game logo (tools/brand/render.py from launcher/assets/games/fsw.png)
    MainMenuLogo,
    // the Android touch controls' icons (tools/ui-art/touch_icons.py, ui/touch_ui.h)
    TouchIcons,
    // the Online menu's Discord card (tools/brand/discord_qr.py, ui/discord_menu.h; the Vita's copy is 512 lines high)
    DiscordQr,
    Count
};

// The picture as a menu surface (decoded on first use, kept for the program's life); null if it cannot be decoded.
const XBSurfaceRef* OurArtSurface(OurArt art);
// The file name stem (fsw/ui/assets/<name>.png, port/ui/<name>.png).
const char* OurArtName(OurArt art);
// Only the install's own replacement (port/ui/<name>.png), null without one: for pictures every release has, where
// ours is the last resort after the install's original.
const XBSurfaceRef* OurArtReplacement(OurArt art);

// The remade menu textures (owner 2026-12-15, notes/UI_REMAKE.md): the simple menu pictures every release has
// (window and list frames, buttons, arrows ...), drawn again at a high resolution with mip levels so they stay crisp
// at any output size. Used on every install unless "Original menu textures" (fsw.ini [graphics]
// original_menu_art) is on; a port/ui/<name>.png replacement still wins.
//
// RemadeArt(surface name, with or without its extension): the remade picture of an original surface, Count if it
// has none.
OurArt RemadeArt(const char* surfaceName);
// The remade picture standing in for `original`: the same texture with the original's logical size (width /
// height, which layouts read), or the picture's design size when the install lacks the original. Null on failure.
const XBSurfaceRef* RemadeSurface(OurArt art, const XBSurfaceRef* original);

// The wide satellite pictures of the menus (ui/map_pictures.h): the picture standing in for a surface that is one of
// them (SHELL_BACKGROUND, SHELL_MapZoomStart ..), built for the output as it is now and kept until the output or the
// surface changes. Null: draw the install's own, as "Original menu textures" asks or because it is another picture.
// `extent`: its width in 4:3 frames.
const XBSurfaceRef* WidePicture(const XBSurfaceRef* original, const char* name, float* extent);
bool HasWidePicture(const XBSurfaceRef* original, const char* name);  // without building it
void ReleaseWidePictures();
// The install's own port/ui/map-<name>.png or .jpg.
std::vector<unsigned char> InstallMapPicture(const char* name);
// The option: true = the installs' original pictures (default false: the remade ones).
bool OriginalMenuArt();

}  // namespace ui
