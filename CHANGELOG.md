# Changelog

One section per release, newest first. The release workflow publishes the section whose heading is the release's
version (`## 0.1.0`, the CMake project version; text after the version on that line is ignored) as the GitHub
release text and as the launcher's "what's new" (RELEASING.md). Write it for players: what is new, what was fixed.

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
