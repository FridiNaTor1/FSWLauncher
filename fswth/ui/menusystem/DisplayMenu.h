#pragma once

namespace fswth {

// The port's DISPLAY page behind OPTIONS (window, resolution, pictures a second, language), built from the controls of
// menu.ui. Its state is the original's NETSTATE_VIDEOOPTIONSRESOLUTION, which has a name and a place in the state flow
// but no page. Its last entry opens the page PICTURE (sharp fonts, the HUD's shape, field of view, anti-aliasing),
// NETSTATE_VIDEOOPTIONSADVANCED, and that one's last two the pages RENDERING (resolution of the world, anisotropy) and
// DETAILS (shadows, bloom, shine), the port's NETSTATE_RENDERINGOPTIONS and NETSTATE_DETAILOPTIONS.
void AddDisplayMenu();
enum class DisplayPage { Window, Picture, Rendering, Details };
int PageBehind(DisplayPage page, int selected);  // 1 for the first page that an entry of this one opens, 0: opens none

// On the page: to the values of a new install. When it is left: use a size that was only chosen, write the file
void RestoreDisplayDefaults();
void RestorePictureDefaults();
void RestoreRenderingDefaults();
void RestoreDetailDefaults();
void LeaveDisplayMenu();

}  // namespace fswth
