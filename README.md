# FSW Launcher

Native ports of **Full Spectrum Warrior** and **Full Spectrum Warrior: Ten Hammers** for Linux, Windows, macOS (Apple Silicon),
Android and the PlayStation Vita, with a launcher that installs the games from your own copies. The first game can also be
played in VR on the Meta Quest 3 and 3S.

The game code is ported by hand to C++ and draws through its own Vulkan renderer (GXM on the Vita); it is not an
emulator. The repository contains no game content: **you need your own copy of each game**. The
launcher reads it, checks every file against known checksums and installs the data into a private folder.

## Supported game versions

| Platform | Full Spectrum Warrior | Ten Hammers |
|---|---|---|
| PlayStation 2 | Europe, USA, Japan, Korea | Europe, Germany, USA, Japan, Korea |
| Xbox (disc image, XISO) | Europe 1.0 and 1.1, USA, Asia | Europe, Germany, USA |
| PC | Steam, GOG (offline installer 2.1.0.7 or an installed folder), matching retail folders | Steam, GOG (offline installer 2.1.0.6 with its `.bin` files) |

One install folder holds a game. If you own more than one release, **UPGRADE WITH...** on the game page adds what
the other release does better, and the levels the install lacks (for example the PS2 version's Epilogue 3 in a PC
or Xbox install).

## Improvements over the originals

Most of these are in both games.

- **High refresh rates without a faster game**: the simulation keeps its 60 Hz (or 50 Hz PAL) rate; smooth motion
  draws the frames in between. V-Sync, a frame rate cap, internal resolution, dynamic resolution and optional
  AMD FidelityFX Super Resolution 1.
- **Widescreen**: any aspect ratio, a field of view setting, and the fixed HUD panels at 4:3, 16:9, 16:10 or the
  screen's width.
- **Colour tone**: the PC version's contrast and colours by default; the PS2 look and the port's neutral tone are
  selectable.
- **The PC version's options on every release**: draw distance, shadows, character detail, bloom, level fog, the PC
  art, stressed voices, visible flies, plus extras such as lasting bullet holes, burning buildings, faster AI
  awareness and a body limit for slow devices.
- **Keyboard and mouse** in the menus and in play, with rebindable keys (Options > Controls), and
  controller prompts for Xbox, PlayStation, Nintendo and Steam Deck layouts.
- **Touch controls** on Android, and front / rear touch on the Vita.
- **Crisp remade menu art** and outline fonts at any resolution (the original textures stay selectable).
- **Languages**: the menus and the launcher in English, French, German, Italian, Spanish, Russian, Japanese and Korean.
  Lessons, objectives and subtitles come from the installed release (Japanese and Korean: the PC, Xbox Asia and the
  PS2 disc of the country; other releases show them in English). Every release has English speech.
- **Mods**: the launcher extracts the game's assets into editable files and rebuilds the mods folder; mods load on
  every platform, the Vita included.

## PlayStation Vita

Both games run natively on the console (HENkaku / Enso), each as an application of its own. The launcher on a computer prepares
the game data from your install and downloads the package from GitHub Releases; install it with VitaShell. The data goes to
`ux0:data/FSW` and `ux0:data/FSWTH`.

## Virtual reality

Full Spectrum Warrior runs on the Meta Quest 3 and 3S alone, without a computer. You look through the team leader's eyes and command
with your bare hands or the controllers: point and pinch to mark a place, then give the Army's hand signals. The lessons teach
them. Install `FSWLauncher-Quest.apk` with developer mode on (sideloading), copy your disc image or GOG installer to the headset and
choose it in the app. OpenXR on a computer (Settings > Display) is experimental. Ten Hammers has no VR mode yet.

## Multiplayer

- **Online co-op with full cross-play** between Linux, Windows, Android, Quest and the Vita through the WarriorSpy server:
  accounts, friends, game browser, cross-save, and an encrypted relay for players behind strict NATs.
- **LAN** co-op without a server.
- **Ad hoc** between Vitas near each other, without an access point: co-op, in Ten Hammers also the team games.
- **Split screen** on one screen (not on the Vita): co-op, in Ten Hammers also the team games for up to four.

<p align="center"><img src=".github/pictures/warriorspy-poweredby.png" alt="Powered by WarriorSpy" width="560"></p>

The WarriorSpy server has a repository of its own, [WarriorSpy](https://github.com/FridiNaTor1/WarriorSpy) (MIT licence).
You can run your own, for example for a LAN party.

## Discord

<p align="center"><img src=".github/pictures/discord-qr.png" alt="Discord QR code" width="280"></p>

<p align="center"><a href="https://discord.gg/yAqEFXQV2f">https://discord.gg/yAqEFXQV2f</a></p>

## Getting it

Download the latest release from the [GitHub Releases](https://github.com/FridiNaTor1/FSWLauncher/releases) page:

| File | For |
|---|---|
| `FSWLauncher-Linux-x86_64.AppImage` | Linux and Steam Deck (x86-64) |
| `FSWLauncher-Windows-x64-Portable.zip` | Windows 10 / 11 x64 (extract the whole folder) |
| `FSWLauncher-macOS-arm64.zip` | Apple Silicon with macOS 15 or later |
| `FSWLauncher-Android.apk` | Android 9+ with Vulkan 1.1 (arm64-v8a, x86_64) |
| `FSWLauncher-Quest.apk` | Meta Quest 3 and 3S, Full Spectrum Warrior in VR |
| `FSWPORT01.vpk` | PlayStation Vita (VitaShell), Full Spectrum Warrior |
| `FSWPORT02.vpk` | PlayStation Vita, Ten Hammers |

The launchers for computers and Android check for a new release at start and update themselves after you
confirm (Settings > Updates; the check can be turned off). The Android app of 0.1.3 and older has no check: install the
new APK once over it, your game and saves stay. The Vita and Quest packages are plain downloads.

Start the launcher, choose your disc image, game folder or GOG installer on the Install page, then press **Play**.

### Opening the Mac app

Extract the zip and move **FSWLauncher.app** into a writable folder such as `~/Applications`. The app includes
MoltenVK and its own movie codecs. Installs, settings, logs and saves live in `~/Library/Application Support/FSWLauncher`.

The app is ad-hoc signed and has no Apple notarization. If macOS blocks the first launch, check the download
against the release checksum with `shasum -a 256 FSWLauncher-macOS-arm64.zip`. Only if you trust the release,
try opening it again using **System Settings → Privacy & Security → Open Anyway**.
See [Apple's instructions](https://support.apple.com/en-us/102445). If you use Terminal, you can instead remove
quarantine from that one verified copy with `xattr -dr com.apple.quarantine "$HOME/Applications/FSWLauncher.app"`.

## Building from source

Linux (x86-64), with CMake 3.22+, Ninja, a C++20 compiler, Python 3.10+, the Vulkan headers and `glslc`, SDL2,
OpenSSL (libcrypto), zlib and liblzma; FFmpeg is optional (movies):

```sh
cmake -S . -B build/rel -G Ninja
cmake --build build/rel
ctest --test-dir build/rel
build/rel/bin/fsw-launcher
```

On Apple Silicon, with macOS 15, Xcode 26 and Python 3.10+:

```sh
brew install cmake ninja pkgconf xz openssl@3 shaderc vulkan-loader molten-vk
bash tools/release/build_macos.sh
bash tools/release/check_macos.sh
```

Windows packages are cross-built from Linux with LLVM/MinGW (`tools/windows/deps.sh`, `cmake --preset
windows-cross`), the Android APK with `python3 android/build.py`, the Vita VPK with the VitaSDK (`cmake --preset
vita`), the Quest APK with `python3 android/build.py --quest`.
The release builds run in GitHub Actions (`.github/workflows/release.yml`).
The launcher's command line, install layout and the runtime's options: [launcher/README.md](launcher/README.md).

## Future goals

- ARM builds for Windows and Linux
- Ten Hammers in VR

## Licence

FSW Launcher is released under the [MIT licence](LICENSE). Third-party code, fonts and art keep their own licences:
see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) and the `licenses/` folder. Full Spectrum Warrior itself and the
game-derived tables described in the notices are not covered by the MIT licence.

The launcher stays MIT. The desktop packages bundle a separate GPLv2+
FFmpeg program with x264 for offline Vita movie encoding. All three packages include
its [licence and source information](licenses/ffmpeg-x264/README.md), source
archives and build script.

## Legal

This is an unofficial fan project. It is not affiliated with, endorsed or sponsored by Pandemic Studios, THQ, Sony
Interactive Entertainment, Microsoft or any rights holder of Full Spectrum Warrior. All trademarks belong to their
owners. The repository contains no game assets (models, textures, sounds, movies) and no original executables;
the few tables the port embeds for every client (collision and motion reference data, menu text) are described in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Bring your own legally obtained copy of the game.
