# fsw-launcher

Installs Full Spectrum Warrior from the owner's Xbox or PS2 ISO, PC game folder or GOG offline installer, edits the settings, starts the game runtime.

## Command line (headless, for scripts and tests)
```
fsw-launcher --install <source>   [--dest <dir>] [--keep-plain]   install or repair (files already right are kept),
                                  then pack into the native packages unless --keep-plain
fsw-launcher --prepare [<dir>]                   rebuild full-detail models and textures for Vulkan
fsw-launcher --verify [<dir>]                    check every file's size and SHA-256 and the install marker
fsw-launcher --check <source>                    identify the game source
fsw-launcher --uninstall [<dir>]                 remove the installed files (other files in the folder stay)
fsw-launcher --upgrade-with <source> [--dest <dir>] [--preview]   upgrade the one install with another release (disc
                                  image, PC folder, GOG .exe or another install): what is better there, every level
                                  the install lacks; --preview prints the gains only
fsw-launcher --repair [<dir>] [--source <source>]...   repair every source of an (upgraded) install: the PS2 levels
                                  from their release, the primary from its own; recorded sources are used, --source
                                  gives one now
fsw-launcher --import-epilogue3 <PS2 install> [--dest <dir>]   old name: the same as --upgrade-with <PS2 install>
fsw-launcher --print-manifest <iso>              print launcher/core/fsw_manifest.h for a disc (developers)
fsw-launcher --quiet ...                         no progress lines on stderr
fsw-launcher --check-update                      look for a newer release: exit 0 (newer or not),
                                  4 no answer from GitHub
fsw-launcher --update [--restart]                the same, then download, check (size, SHA-256) and install it in
                                  place (AppImage, Windows portable or Mac app); --restart starts the new version.
                                  Exit 0 up to date or updated, 1 the update failed (the old version stays), 4 no answer
```
Without `--dest` / `<dir>` the folder from the settings is used (default `$XDG_DATA_HOME/FSWLauncher/games/fsw`).
Exit codes: 0 ok, 1 verification failed (missing / incomplete / damaged), 2 bad command line, 3 disc image rejected
(not the supported disc, unreadable, or data that does not match the manifest), 4 I/O error / not enough space /
folder busy, 5 cancelled (SIGINT / SIGTERM).

Updates (launcher/core/update.h): release packages check GitHub's latest release at start (Settings >
Updates, on by default) and update themselves on the player's OK. `FSW_UPDATE_URL` points the check at another
"latest release" API URL (tests: `tools/release/test_update.py`); with it any build checks.

Screenshot hook (hidden window, offscreen framebuffer): `fsw-launcher --screenshot <png> --size WxH --page
game|tenhammers|tenhammers-upgrade|tenhammers-upgrade-run|tenhammers-upgrade-result|install|install-progress|install-preparing|install-live|upgrade|upgrade-run|upgrade-result|vita|vita-th|settings|settings-updates|update|update-progress|update-failed|about [--device pad|keyboard|mouse] [--iso <image>]`.
`install-progress` is a fixed fixture (nothing runs); `install-live` starts a real install and shots it at 40 %,
closing the window then cancels it. `upgrade` is the UPGRADE WITH... page with `--iso` as the source (the preview);
`upgrade-run` starts that upgrade and shots it at 40 % (closing cancels it), `upgrade-result` runs it to the end
and shots the result summary (it changes the install in the settings: use a private copy).

## Ten Hammers

The Ten Hammers page installs any release into its own folder (`games/fswth`), files as they are: an Xbox image (USA, Europe,
Germany) or its folder, a PS2 image (USA, Europe, Germany, Japan, Korea), the Steam folder, GOG's offline installer 2.1.0.6
with its .bin files beside it. `--install`, `--check`, `--verify` and `--uninstall` see from the files which game they have. The
manifests are `core/th_manifest.h`; executables, `media/` and debug symbols are left out. PLAY starts `fswth` next to the launcher.

UPGRADE WITH... works as for the first game (next sections), with `core/upgrade_th.cpp` for what each release has. PC goes over
Xbox and Xbox over PS2 as a whole, for the textures of the levels lie in one file together; between PS2 releases the one with more
languages. What only the other release has is kept beside it file by file (`[files]` in `fsw_upgrade.ini`): the Xbox's two
attract films (the PC has none), the PS2's own one, and for GOG the undamaged speech bank. Verify and repair know from which
release each file is. The game shows the attract films that there are by turns. Tried with images: PS2 USA, then Xbox USA, then
Steam; GOG, then Steam, PS2 Europe and Xbox Germany.

## PC data

Use a Steam, GOG or matching retail folder, or the GOG 2.1.0.7 offline .exe. The launcher reads the installer
as data. It uses system liblzma and copies only the 81 entries in `core/pc_manifest.h`. The original ISO
commands remain available. To resume after cancellation, run Install again with the same destination.

## One install, UPGRADE WITH... (2026-12-15)
There is one install folder (the settings' install folder), whatever release it came from. A second release the
player owns does not get its own folder: UPGRADE WITH... on the game page (or `--upgrade-with`) takes what is better
there and every level the install lacks (launcher/core/upgrade.h). Installing a
different release into a folder that holds one already is refused with that hint. Installs of older launchers in the
`pc`, `ps2-usa` and `xbox-*` subfolders: the one the old settings selected becomes the install at start when the
folder has none (`launcher::migrateInstall`, a rename); the game page lists the others with REMOVE OLD INSTALLS, and
UPGRADE WITH... offers them as sources.
PC and Xbox movies and their soundtracks require a build with FFmpeg including libavformat, libavcodec, libswscale and libswresample.

## The PS2 install folder
PS2 USA (SLUS-21145) has `SLUS_211.45`, `BOLT/MMIVIDUS.BLT` and English text. The 27 files total
1,679,148,161 bytes. See `core/ps2_usa_manifest.h`. Set `FSW_TEST_PS2_USA_INSTALL` to such an install for the US
route tests.

PS2 Japan (SLPM-66263) has `SLPM_662.63`, `BOLT/MMIVIDJP.BLT`, `LANGUAGE/TEXT_JAP.LNG` and `JAPANESE.FON`; PS2 Korea
(SLKA-25264) `SLKA_252.64`, `BOLT/MMIVIDKR.BLT`, `TEXT_KOR.LNG` and `KOREAN.FON`: 28 files each
(`core/ps2_japan_manifest.h`, `core/ps2_korea_manifest.h`). Set `FSW_TEST_IMAGES` to the folders with disc images
(separated by `:`) for the `release_image_*` tests, one per disc release.

The European disc's own paths and names (upper case, as on the disc): `SLES_531.14`, `SYSTEM.CNF`, `FSW.BLT`, `MODULES.BLT`,
`BOLT/*.BLT`, `CINEMATI/*.CIN`, `VIDEO/*.PSS`, `LANGUAGE/TEXT_*.LNG` (35 files, 1,748,028,486 bytes; list with hashes
in `core/fsw_manifest.h`). Not copied: `DNAS300.IMG`, `NETGUI.ELF`, `NETGUI/`, `CNF/`, `MODULES/*.IRX`.
`fsw_install.ini` is the marker: removed before an install / repair / uninstall changes anything and written last,
after every file matched, so a folder without it is never a good install. Files are written as `<name>.part` and
renamed once their SHA-256 matched. An install, repair or uninstall holds an exclusive `flock` on the folder.

## Prepared levels

The desktop and Android launchers prepare models and textures in
`prepared/` inside the install. This runs after installation or upgrade
and when the format changes. Keep the source files or their native
packages in place. The game still uses them for scripts, collision,
audio and other original data. Allow roughly 390 MiB of extra space
for PS2, 915 MiB for Xbox or 1.6 GiB for PC. A rebuild needs space for
the replacement images while the old set is still in use.

Turn off **Prepared levels** in desktop settings or put `prepared = 0`
under `[game]` in fsw.ini to use the original importer and skip
automatic preparation. You can then remove the generated directory
with the launcher and game closed. A missing or outdated file, a
failed read or a texture override also leaves source import available.
Run `fsw-launcher --prepare` to regenerate the files explicitly.
The Vita export has its own format and settings.

## Android

Phones and tablets run this launcher (`launcher/ui`, `launcher/core`) as `liblauncher.so` in `MainActivity`; the game is
`GameActivity` in its own process. `ui/platform.h` has everything that depends on the system: what a phone does not offer
(`folders`, `windows`, `tools`, `vita`, `openXr`) and the calls (file picker, keep awake, cutouts, touch).
`ui/platform.cpp` is the computers' side, `android/launcher_platform.cpp` with `MainActivity.java` the phone's.
`android/glfw_sdl.cpp` implements the part of GLFW that the window uses over SDL. `ChildProcess::start` gives `GameActivity`
the game's name (`fsw` or `fswth`): the library it loads and the files it uses. The Quest package keeps a small Java
launcher (`android/java-quest`, `android/installer.cpp`).

## Runtime contract (Play)
Play starts the runtime `fsw` (`fsw.exe` on Windows) next to the launcher, or the path in Settings > Launcher > Game
runtime, without a shell:
```
fsw --data <install dir> --settings <config dir>/fsw.ini
```
- `--data`: the install folder above (verified by the launcher's marker; the runtime may check `fsw_install.ini`).
- `--settings`: the game settings the launcher edits, INI:
  `[game] language = system|ENG|FRE|GER|ITA|SPA|RUS|JPN|KOR` (system: the game's own language menu, "Choose in game" in
  the launcher; a code skips it),
  `[display] width, height` (0 0: desktop), `window_mode = windowed|borderless|fullscreen`, `vsync = 0|1`,
  `fps_limit` (0: none), `[input] button_prompts = auto|xbox|playstation|nintendo|steamdeck`,
  `[audio] sound, music, speech` (0..100, default 100: the options' sound effects / music / speech levels).
  Unknown keys are kept when the launcher saves.
The config folder is `$XDG_CONFIG_HOME/FSWLauncher` (`launcher.ini` for the launcher's own settings, `fsw.ini`).
On macOS the config and data folders share `~/Library/Application Support/FSWLauncher`.
The button is disabled with a note while no runtime exists.
In the game's menus the keyboard and mouse work too (QoL, `fsw/ui/ui_kbm.h`): the keyboard's pad keys, Escape = Back,
Return / keypad Enter = select; the mouse focuses and clicks the menus' controls, the right button is Back, the wheel
moves the focus (or steps a selector). The button legend shows keycaps after keyboard / mouse input and the game's own
icons after pad input.

## KDE Wayland and Steam Input

On Linux, the launcher and runtime prefer X11 when `DISPLAY` is set. On a Wayland desktop this opens the
window through XWayland, where Steam can see it. Set `FSW_VIDEO_DRIVER=wayland` to use native Wayland or
`FSW_VIDEO_DRIVER=auto` to let SDL and GLFW choose. The runtime also honors `SDL_VIDEODRIVER` when
`FSW_VIDEO_DRIVER` is unset or set to `auto`.

To use Steam Input directly, add the runtime as a non-Steam game. Set its launch options to
`--data "<install dir>" --settings "<config dir>/fsw.ini"` and enable Steam Input for that shortcut.
You can also add the launcher as a non-Steam shortcut and use Play from its window.

## Options in the game

Everything is under Options, in the main menu and in the pause menu (also during co-op):

- Video: brightness, field of view and quality. Display has the window, resolution, HUD aspect ratio, frame cap and
  colours, Advanced the detail settings, level fog and draw distance, Rendering the scaling and filters, PC extras the
  rest.
- Controls: vibration and camera axes, then the mapping tables. In Keyboard / mouse every command has three keys. Choose
  a cell with the mouse, the arrow keys or the D-pad, press Enter or the south face button (or click it), then press the
  new key, mouse button or wheel direction. Esc or ten seconds without a key cancel, Delete clears. A key that another
  command had changes places with the old one, and the page names that command. Controller has a column for each split
  screen player.

Changes are saved to `fsw.ini` at once.

### Keys of the port

| Key | |
|---|---|
| F9 | the debug menu |
| F12 | a screenshot, in the user data folder's `FSWLauncher/screenshots` |
| Alt+Enter | fullscreen / window |
| V | talk in co-op with "Push to talk" (`fsw.ini` `[audio] voice_key`) |

None of them is bound in the game by default. A key that you bind to a command only does the command: with F9 bound, the
debug menu does not open. With Enter or the Alt key bound, Alt+Enter does nothing.

## Xbox data

Choose a European or USA Xbox XISO on the Install page or pass it to
`--install`. The launcher identifies the build by the hash of default.xbe
and copies only the retail data files into the one install folder (or upgrades the
install with them, see above). Run Install again with the matching image to resume or repair. To test the installed
files, set `FSW_TEST_XBOX_INSTALL` to such an install. Each Xbox install
contains 70 (Europe) or 69 (USA) data files and a marker. No Xbox executable is installed.
XMV playback needs FFmpeg with the XMV demuxer and WMV2 decoder.

### Developer squad controls

Use the debug menu (F9) during play for **Soldiers can't die**, **Infinite downs** and
**Squad roster**. The first prevents damage. Infinite downs allows
injuries and pickup, pauses the aid countdown and disables squad loss.
Turning it off resumes the countdown and checks the current casualty
count. Scripted mission failures still apply.

To set startup defaults, add these optional keys to `fsw.ini`.

```ini
[developer]
soldiers_cant_die=0
infinite_downs=0
alpha_exclude=0
bravo_exclude=0
charlie_exclude=0
```

Each exclusion number adds the original ranks to remove. Use 8 for
the leader, 4 for the automatic rifleman, 2 for the grenadier and
1 for the rifleman. For example, 14 leaves the rifleman alone and
15 removes the whole team. Charlie only lists available members.
Roster changes wait for uninterruptible actions to finish. Reinstated
members join near their team, or at their last position if alone.

## PlayStation Vita

The PlayStation Vita page uses the current verified installation, including its
upgrades. Check the listed levels and sources, select a local folder
or the root of the card mounted via VitaShell USB, and press Prepare. The
launcher creates `data/FSW`. Keep any existing folder elsewhere, including
your saves. Interrupted writes use `data/FSW.partial`. The launcher refuses
to overwrite an existing folder.

Desktop packages include a separate ffmpeg program with libx264 for offline
Vita preparation. For a development build, enable the FFmpeg movie decoders
and place an ffmpeg with libx264 beside fsw-launcher (ffmpeg.exe on Windows).
The launcher only looks in its own directory. Set
`-DFSW_VITA_ENCODER=/path/to/ffmpeg` to copy the program there during
the build and enable the encoder test. Desktop release builds require it.
No encoder is needed on Vita.

```
fsw-launcher --prepare-vita <install> <existing-output-folder>
fsw-launcher --verify-vita <existing-output-folder>/data/FSW
```

The pack keeps the importer inputs and omits the disc boot executable and SYSTEM.CNF. The patch fingerprint
covers collision, soldier motion, text and sound timing. The game applies the
edits when it imports each level. PC and Xbox keep the original wave banks and
use the texture cache in `vita/pc`. The PS2 cache is in `vita/textures`.
Movies use `.h264` (Annex B) and `.avc` (timing and frame lengths). Bink, XMV
and PSS sound goes in `.pcm` (48 kHz stereo). PS2 in-game movies retain their
original audio in the archive. The six menu panels share one lossless 4:2:0
reel in `vita/panels.yuv`. Prepare earlier PC and Xbox cards again to include
the movie tracks and panel index. Allow about 3 GB on the card for an upgraded
install, plus space for saves and mods. See `engine/platform/vita_pack.h` for the layout.

Use **Download** to save the release as `FSW.vpk` beside the data folder
(requires libcurl 7.85 or newer). In Settings, set the GitHub release asset
URL and optionally pin a lowercase SHA-256. With no pin the launcher
requires a companion `.vpk.sha256` containing the hexadecimal digest first.
The default asset name is `FSWPORT01.vpk`. A companion checksum detects
corruption. A pin obtained independently also protects against replacement
of both files. **Use local VPK file** works offline and checks the same pin
if present. Without a pin, select only a trusted build. The launcher checks
the written copy and never runs the package.
