# Changelog

One section per release, newest first. The release workflow publishes the section whose heading is the release's
version (`## 0.1.0`, the CMake project version; text after the version on that line is ignored) as the GitHub
release text and as the launcher's "what's new" (RELEASING.md). Write it for players: what is new, what was fixed.

## 0.1.2

### New

- Mouse: separate sensitivity settings and invert Y (Controls). Grenades, smoke, the M203, indirect fire, point fire
  and suppression fire can be aimed and confirmed with the mouse.
- PC game data: the heat shimmer over fires (with the PC art option).
- PlayStation Vita preparation works in the released Linux and Windows launchers: they now include their own movie
  encoder (a separate FFmpeg program with x264, GPL; the launcher itself stays MIT).

### Fixed

- Loading a save made while a soldier carried a casualty: the casualty is no longer selectable and the team no longer
  crashes the game when it moves.
- Loading a save puts the camera back where you saved instead of at the start of the chapter.
- Retry after a lost mission and Redeploy from the pause menu no longer hang or crash (worst in Chapter 2 and on the
  PlayStation Vita).
- Save points: no orders are taken while the radio reply after a save plays, as in the original.
- Chapter 3 intro: the soldiers no longer fly into place and the platoon leader no longer reappears next to the Humvee.

## 0.1.1

### Fixed

- Chapter 1: the game froze (in single player and online) when a team picked up the downed driver while enemies
  attacked. While a soldier lifts and carries a casualty, the rest of his team takes new orders again, as in the
  original, and the carrier makes his carry comments on the way.
- Linux and Windows: low frame rates with smooth motion and in online games with a PlayStation Vita (the frames
  between game steps cost far too much CPU time).
- PC game data: the vehicles' turrets, tracks, wheels and truck covers were missing, and fires showed grey squares.
- Escape (and the Android back button) opens the pause menu again.
- Cross-save Upload / Download closed the game after typing the WarriorSpy account.
- The game could crash when quitting after a mission.

## 0.1.0

The first public release of the native Full Spectrum Warrior port and its launcher.

### New

- The launcher installs the game from your own copy: the PS2 disc image (Europe or USA), the Xbox disc image, the PC
  game folder or the GOG offline installer. Other releases you own can upgrade the one install (UPGRADE WITH...).
- The native port runs the PS2 version's game with a Vulkan renderer, high frame rates without a faster game, widescreen
  and the PC version's look options.
- Online and LAN co-op through the WarriorSpy server, and ad hoc co-op on the PlayStation Vita.
- PlayStation Vita: the launcher prepares the game data; install `FSWPORT01.vpk` with VitaShell.
- Android: the app installs the game from your disc image or GOG installer.
- The Linux AppImage and the Windows portable launcher check for new releases at start and update themselves
  (Settings > Updates; the check can be turned off).
