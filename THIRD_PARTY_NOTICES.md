# Third-party notices

The launcher installs Full Spectrum Warrior from the player's own copy.
Every client embeds the [collision and navigation reference](fsw/data/collision/README.md)
derived from the PS2 Europe release for the 14 shared levels.
Clients also embed [soldier motion data derived from the PS2 release](fsw/data/motion/README.md)
for gameplay. Each installation supplies its own visible animations.
The game's menu text tables (`fsw/data/text/game-*.txt`, taken from the PC, PS2 and Xbox releases) are embedded
so that every client shows the same menus. Full Spectrum Warrior and its text remain the property of their rights holders.

Full Spectrum Warrior: Ten Hammers is installed from the player's own copy, too. Every client embeds
[data that makes the levels of all releases the same](fswth/data/simulation/README.md) for the simulation (walls and
objects, animation steps, the list of spoken lines) and the layout and controls of the menus, derived from the Xbox USA
release, and the game's menu text tables (`fswth/data/text/game-*.txt`, taken from the Xbox release). Ten Hammers and its
text remain the property of their rights holders.

## Satellite pictures of the menus and the loading screens

`fsw/data/maps/maps.pack` holds the port's own menu background, deploy pictures and map zoom pictures. They are made from
the imagery below: cut, turned, joined, colour adjusted, sharpened or softened, some with smoke and haze added, with the
port's own grid, ruler and logo on top. Nothing of the game's own pictures is in
them. None of the sources endorses this project.

- **Satellogic EarthView** (Creative Commons Attribution 4.0 International, https://creativecommons.org/licenses/by/4.0/;
  © 2025 EarthView Project, https://satellogic-earthview.s3.us-west-2.amazonaws.com/index.html), changed as described above:
  Baghdad airport on 26 July 2022 and 6 September 2022 (main menu); Kabul on 29 October, 14, 16 and 17 December 2022
  (second and third picture after the deploy picture of every chapter). The changed pictures may be used under the same
  licence.
- **NASA**, not copyrighted: Blue Marble Next Generation, 500 m, with the shaded relief and bathymetry of the Blue Marble
  (NASA Earth Observatory; deploy pictures), and MODIS corrected reflectance of Aqua (1 March 2003, 23 November 2003) and
  Terra (2 June 2001, 26 June 2003; the first zoom picture of the chapters). We acknowledge the use of imagery provided by
  services from NASA's Global Imagery Browse Services (GIBS), part of NASA's Earth Science Data and Information System
  (ESDIS).
- **USGS / USDA**, public domain: National Agriculture Imagery Program (NAIP) pictures of Fort Benning and Columbus,
  Georgia, from The National Map (training). Map services and data available from U.S. Geological Survey, National
  Geospatial Program. Imagery: USDA Farm Production and Conservation, Business Center, Geospatial Enterprise Operations.

## Code and assets in this repository

- **Dear ImGui** 1.90 WIP (MIT, Copyright (c) 2014-2023 Omar Cornut): `third_party/imgui/` (core and the GLFW / OpenGL 3
  backends, unmodified, as vendored in SafeHouse's `Libraries/include/imgui`). Licence: `licenses/imgui.txt`.
- **glad** (MIT, Copyright (c) 2013-2021 David Herberth; the generated OpenGL headers are Apache-2.0 / Khronos):
  `third_party/glad/`. Licence: `licenses/glad.txt`.
- **stb_image, stb_image_write** (MIT or public domain, Sean Barrett): `third_party/stb/`. Licence: `licenses/stb.txt`.
- **GLFW** 3.4 (zlib/libpng): downloaded at configure time from https://github.com/glfw/glfw (pinned by SHA-256 in
  `cmake/launcher_ui.cmake`); its licence ships in the downloaded sources. `third_party/glfw/` has its header and licence
  for the Android launcher, which has GLFW's interface over SDL (`android/glfw_sdl.cpp`).
- **SDL_GameControllerDB** (zlib, Copyright (C) 1997-2025 Sam Lantinga):
  `third_party/gamecontrollerdb/gamecontrollerdb.txt` (pinned commit and SHA-256 in its README), embedded into the
  runtime as extra controller mappings. Licence: `licenses/sdl-gamecontrollerdb/LICENSE.txt`.
- **SDL2** (zlib, Sam Lantinga and contributors): the runtime's window, controllers and audio device; linked from
  the system on Linux and shipped as a DLL on Windows.
- **Vulkan loader and headers** (Apache-2.0, The Khronos Group): the runtime's display; from the system / Vulkan SDK
  (not vendored). The runtime also uses the Dear ImGui core above (debug overlay) with its own Vulkan renderer.
- **Black Ops One** (SIL Open Font License 1.1, Copyright 2022 The Black-Ops Project Authors): the launcher's stencil
  headings, `launcher/assets/fonts/BlackOpsOne-Regular.ttf`. Licence: `licenses/OFL-BlackOpsOne.txt`.
- **Share Tech Mono** (SIL Open Font License 1.1, Copyright (c) 2012 Carrois Type Design, Ralph du Carrois, Reserved Font
  Name "Share"): the status readouts, `launcher/assets/fonts/ShareTechMono-Regular.ttf`, unmodified. Licence:
  `licenses/OFL-ShareTechMono.txt`.
- **Atkinson Hyperlegible** Regular and Bold (SIL Open Font License 1.1, Copyright 2020 Braille Institute of America,
  Inc.): body text, `launcher/assets/fonts/`. Licence: `licenses/OFL-AtkinsonHyperlegible.txt`.
- **Sharp fonts** (the game's text redrawn at the output's scale, Japanese / Korean; `fsw/main/sharp_fonts.h`),
  embedded in the runtime on every platform from `fsw/data/fonts/`:
  - **OCR-A** by John Sauter (public domain; https://sourceforge.net/projects/ocr-a-font/, version 1.0), after the
    METAFONT OCR-A of Tor Lillqvist and Richard B. Wales: `OCRA.ttf`, unmodified. Notice: `licenses/OCR-A.txt`.
  - `SmallCaps-FSW.ttf` is no third party's: drawn from scratch for this port.
  - **Noto Sans** Medium (SIL Open Font License 1.1, Copyright 2022 The Noto Project Authors
    (https://github.com/notofonts/latin-greek-cyrillic)): `NotoSans-Console.ttf`, cut down to Windows-1252 and Cyrillic for game and launcher text.
    Licence: `licenses/OFL-NotoSans.txt`.
  - **Noto Sans Mono CJK** JP and KR Regular (SIL Open Font License 1.1, © 2014-2021 Adobe
    (http://www.adobe.com/); https://github.com/notofonts/noto-cjk): `NotoSansMonoCJKjp-FSW.otf`,
    `NotoSansMonoCJKkr-FSW.otf`, cut down to the characters of the Japanese / Korean text. Licence:
    `licenses/OFL-NotoSansCJK.txt`.
- **Sharp fonts of Ten Hammers** (`fswth/libraries/menu/controls/SharpFont.h`), embedded in `fswth` from `fswth/data/fonts/`
  (cut down to the characters of the game's text), besides Noto Sans above:
  - **TeX Gyre Pagella** Bold (GUST Font License, © B. Jackowski and J. M. Nowacki for GUST;
    https://www.gust.org.pl/projects/e-foundry/tex-gyre/pagella): `Pagella-TH.otf`, renamed as its licence asks. Licence:
    `licenses/GUST-FONT-LICENSE.txt`.
  - **Sofia Sans Condensed** ExtraBold (SIL Open Font License 1.1, Copyright 2019 The Sofia Sans Project Authors;
    https://github.com/lettersoup/Sofia-Sans): `SofiaSansCondensed-TH.ttf`. Licence: `licenses/OFL-SofiaSans.txt`.
  - **Source Sans 3** SemiBold (SIL Open Font License 1.1, Copyright 2010-2020 Adobe (http://www.adobe.com/), with Reserved
    Font Name "Source"; https://github.com/adobe-fonts/source-sans): `Sans-TH.ttf`, renamed as its licence asks. Licence:
    `licenses/OFL-SourceSans3.txt`.
- **Noto Sans Mono CJK** JP and KR Regular (SIL Open Font License 1.1, © 2014-2021 Adobe (http://www.adobe.com/);
  https://github.com/notofonts/noto-cjk): the launcher's Japanese and Korean text,
  `launcher/assets/fonts/NotoSansMonoCJKjp-Launcher.otf`, `NotoSansMonoCJKkr-Launcher.otf`, cut down to the characters
  of that text. Licence: `licenses/OFL-NotoSansCJK.txt`.
- **Kenney Input Prompts** 1.5A (CC0, www.kenney.nl): the controller button icons and the keyboard keycaps
  and mouse icons embedded in both applications, as packed into atlases by SafeHouse (`launcher/assets/prompts/`).
  Licence: `licenses/kenney-input-prompts/License.txt`. (`prompts_vita.png` there is the project's own.)
- **Human Base Meshes** 1.4.1 by the Blender community (CC0, https://www.blender.org/download/demo-files/#assets): the hand
  "Hand  - Realistic" by Dan Ulrich is the shape under the gloves of a headset's player (its
  licence is written in the file it comes from). The glove itself is the project's own.

## Libraries linked at build time

- **FFmpeg** (LGPL-2.1-or-later, or GPL when the system build enables GPL parts). PSS video uses
  libavcodec and libavutil for MPEG-2. PC Bink video and audio also use libavformat, libswscale
  and libswresample. These are system libraries detected by pkg-config and linked dynamically.
  No FFmpeg source is in this repository. `-DFSW_WITH_FFMPEG=OFF` disables PSS video and Bink playback.
  A package that ships the libraries must ship an LGPL build with its licence and source offer.
- **Opus** 1.5.2 (BSD-3-Clause, https://opus-codec.org/, licence in `licenses/Opus.txt`). Co-op voice chat encodes
  and decodes with libopus: the system library on Linux development builds; on Windows, Android and Vita the pinned
  release tarball (`cmake/opus.cmake`, URL and SHA-256 there) built and linked statically by `tools/windows/deps.sh`,
  `android/build.py` and the Vita preset. No Opus source is in this repository. `-DFSW_WITH_OPUS=OFF` disables
  voice chat.

## Code adapted from SafeHouse

SafeHouse (the same author's Sly Cooper ports and launcher, MIT) is the source of:

- The device coordinates in `fsw/ui/controller_help.cpp` (Sly2-Release/controlspage.cpp). The corresponding
  `fsw/ui/assets/pad-*.png` are the seven non-VR pad crops from SafeHouse's Kenney CC0 prompts_devices.png.
`engine/platform/sha256.h` (SHA-256 with the x86-64 SHA extensions), `engine/platform/settings_ini.h` (INI files), the
ISO 9660 root reader and SYSTEM.CNF parsing that `engine/platform/iso9660.cpp` extends, the launcher's layout and
structure (rail, pages, prompt bar, theme tokens: `launcher/ui/theme.h`), its pad handling and prompt drawing
(`launcher/ui/input.cpp`), the asset embedding script (`cmake/embed.cmake`), the runtime's frame pacer
(`engine/platform/frame_pacer.h`), and the launcher's self-update (`launcher/core/update.h`, `http.h`, `zip.h`: the
release manifest, the checked download, the AppImage swap and the Windows helper with rollback, from SafeHouse's
`launcher/update.h`) with its release tooling (`tools/release/`, after SafeHouse's `scripts/release-manifest.py` and
`scripts/package.py`).

The game logos in `launcher/assets/games/` are the owner's launcher art for Full Spectrum Warrior and Full Spectrum
Warrior: Ten Hammers; the games and their names belong to their respective owners.

The Vita LiveArea background and start gate (`tools/vita/livearea/bg.png`, `bg-clean.png`, `startup.png`) are cut from Full Spectrum
Warrior promotional art ("Three Soldiers in Desert Light"), used with the project owner's approval (2026-12-15) for
this non-commercial community project; the artwork belongs to its respective owners. Those of Ten Hammers
(`tools/vita/livearea-th/`) are cut from that game's promotional wallpaper in the same way, with the project owner's approval
(2026-12-24). The app icons and the WarriorSpy
logos are the port's own drawings.
The Discord QR card (`.github/pictures/discord-qr.png`, `fsw/ui/assets/discord-qr*.png`)
is the port's own drawing; its QR matrix is computed by the segno library (BSD-3-Clause,
https://github.com/heuer/segno; installed separately, not in the repository or any package), and its two text lines
are DejaVu Sans glyphs (Bitstream Vera / DejaVu fonts licence) drawn into the pictures by rsvg-convert.

## liblzma

The launcher links liblzma from XZ Utils (0BSD) to decode raw
LZMA and LZMA2 streams and check CRC-32 values in GOG offline installers.

## OpenSpy

Thanks to OpenSpy (https://github.com/openspy/openspy-core) for the protocol
reference used for WarriorSpy. No OpenSpy code is included.

## FidelityFX Super Resolution

The EASU shader in engine/platform/shaders/remap.frag is adapted from SafeHouse's
fsreasu.frag and AMD FidelityFX Super Resolution 1.0 (MIT, Copyright 2021 Advanced
Micro Devices, Inc.). See licenses/fidelityfx-fsr.txt and the SafeHouse notice above.

## Windows portable package

The Windows build links OpenSSL Crypto 3.5.5 (Apache-2.0), zlib 1.3.1
(zlib), XZ liblzma 5.8.2 (0BSD) and GLFW 3.4. It ships SDL 2.32.10
(zlib) and the LLVM/MinGW libc++ and libunwind runtimes (Apache-2.0
with LLVM exceptions). See the corresponding files in `licenses/`.

The replaceable FFmpeg 7.1.1 DLLs use LGPL-2.1-or-later. See
`licenses/ffmpeg.txt`. The archive includes the unmodified source
in `source/ffmpeg-7.1.1.tar.xz` and the exact configure and build
commands in the final block of `source/deps.sh`. To rebuild just these
DLLs, extract the source under `build/src` and run that block from
`build/src` with LLVM/MinGW on PATH and `prefix` set to an absolute
installation directory. Copy the five resulting FFmpeg DLLs from
`$prefix/bin` beside the game. The GPU driver provides Vulkan.

## Linux AppImage package

`FSWLauncher-Linux-x86_64.AppImage` (`tools/release/package_linux.py`) is built on Ubuntu 22.04. It
statically links OpenSSL 3.0 libcrypto from Ubuntu (Apache-2.0; `licenses/OpenSSL.txt`) and GLFW 3.4 (zlib licence;
`licenses/GLFW.txt` in the package), and ships SDL 2.32.10 (zlib licence) and FFmpeg 7.1.1's shared libraries
(LGPL-2.1-or-later, the same minimal configuration as the Windows package) in `usr/lib`. The package's
`usr/share/doc/fsw-launcher/` has the licence texts, the unmodified FFmpeg source and `source/linux_deps.sh` with the
exact configure and build commands; to replace the FFmpeg libraries, rebuild them with that script and put them in
the extracted AppImage's `usr/lib` (`--appimage-extract`). The AppImage runtime (type2-runtime, MIT) is AppImage's
own. The system provides glibc, libstdc++, Vulkan, OpenGL, X11 / Wayland, audio, zlib, liblzma and libcurl.

## macOS arm64 package

The app bundles SDL2 2.32.10 (zlib), the Khronos Vulkan loader and MoltenVK (Apache-2.0),
the shared LGPL FFmpeg 7.1.1 decoders and liblzma (0BSD). It links GLFW, OpenSSL Crypto
and Opus. See `Contents/Resources/licenses` for the licence texts including the Apache 2.0
text in `Apache-2.0.txt`. The decoder source and build scripts are in `Contents/Resources/source`.
To replace the libraries, rebuild with `macos_deps.sh` and run `package_macos.py` with that
dependency prefix to update the library paths and sign the resulting app.

## Desktop Vita movie encoder

All desktop packages include a separate FFmpeg 7.1.1 program
with x264 (GPL-2.0-or-later). The MIT launcher sends it raw video through a
pipe. The decoder libraries above remain LGPL. See `licenses/ffmpeg-x264/`
for the licence and source details. The packages include the complete
sources and configure commands under `source/`.

## PS Vita package

The VPK statically links OpenSSL 3.5.5 libcrypto (Apache-2.0; `licenses/OpenSSL.txt`, in the VPK) for the
WarriorSpy client, built from the release archive pinned in `cmake/vita_openssl.cmake` (only libcrypto, no TLS),
and Opus (see above).

## Android debug package

The Android build uses SDL 2.30.11 including its Java activity (zlib licence),
OpenSSL 3.5.4 libcrypto (Apache-2.0) and XZ Utils 5.8.1 liblzma (0BSD).
The package includes their licence texts in assets. See android/build.py for
the source archives and checksums.

The Android package dynamically links FFmpeg 8.1.3 under LGPL-2.1-or-later.
Get the complete unmodified source at https://ffmpeg.org/releases/ffmpeg-8.1.3.tar.xz
or from the package distributor. The movies function in android/build.py gives
the configure flags and build commands. To replace the libraries, rebuild them in
build/ffmpeg-8.1.3-ABI/install/lib and rerun the script to package and sign the APK.

## OpenXR

The optional VR backend uses [Khronos OpenXR SDK 1.1.63](https://github.com/KhronosGroup/OpenXR-SDK/releases/tag/release-1.1.63)
headers in third_party/openxr (MIT or Apache-2.0). The Android loader is Apache-2.0.
See [OpenXR notices](licenses/openxr/README.txt).

## Pandemic Studios name and logo

The start-up film (`engine/intro`) shows the Pandemic Studios logo, redrawn as outlines (the
tables there), to name the studio that made the original games. The name and the logo are trademarks of their
owners and are not covered by this project's licence. This is an unofficial port; the owners neither made nor endorse it
or WarriorSpy.

`engine/intro/data/sound.bin` is the sound of that studio's own logo film, unchanged but for its packing. It belongs to its
owners and is not covered by this project's licence.

## Outlines in the start-up film

The running soldier, the head with the helmet, the helicopter, the palm, the minaret and the dome in the start-up film are
outlines traced by hand or cut out from the photographs below, all of them work of U.S. service
members in the public domain, as their pages on Wikimedia Commons say. The photographs themselves are not part of this
repository, and no face, name or badge was taken over. The U.S. Department of Defense does not endorse this project.

- Upper body with rifle and pack: Sgt. Emmanuel Ramos, U.S. Marine Corps, 17 December 2014, 141217-M-ST621-420
  (https://commons.wikimedia.org/wiki/File:15th_MEU_Marines_train_in_combined_arms_training_141217-M-ST621-420.jpg)
- Running legs: Tech. Sgt. Larry A. Simmons, U.S. Air Force, 30 May 2006
  (https://commons.wikimedia.org/wiki/File:Airmen_at_filming_of_Transformers_at_Holloman_AFB_2006-05-30_2.jpg)
- Head and shoulders: Senior Airman Tyler Woodward, U.S. Air Force, 14 November 2016, 161114-Z-CO490-001
  (https://commons.wikimedia.org/wiki/File:161114-Z-CO490-001_(30998769175).jpg)
- Helicopter: Petty Officer 2nd Class Cody R. Boyd, U.S. Navy, 8 July 2012, 120708-N-HU253-070
  (https://commons.wikimedia.org/wiki/File:Defense.gov_photo_essay_120708-N-HU253-070.jpg)
- Palm and minaret: Spc. Donte Baltimore, U.S. Army, Baghdad, 25 June 2009, 090625-A-6401B-150
  (https://commons.wikimedia.org/wiki/File:Defense.gov_photo_essay_090625-A-6401B-150.jpg)
- Dome: Lance Cpl. Joel A. Chaverri, U.S. Marine Corps, Fallujah, 10 November 2004, DM-SD-06-03823
  (https://commons.wikimedia.org/wiki/File:Fallujah.JPEG)
