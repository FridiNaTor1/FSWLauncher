# Releasing

A release is a version tag `v<major>.<minor>.<patch>` on `main`. Pushing the tag runs
`.github/workflows/release.yml`, which builds every package, tests them and publishes the GitHub release.
Nothing is published by hand and nothing else publishes.

## The version: one place

`project(FSWLauncher VERSION x.y.z)` in `CMakeLists.txt` is the only place the version is set. From there:

| Where | What |
|---|---|
| launcher and game (`engine/version.h`) | `VersionString()` = `x.y.z`; `VersionLabel()` = `x.y.z (commit)` in a release package, `x.y.z-dev` in any other build. The launcher shows it in the rail (BUILD), About and Settings > Updates; `fsw-launcher --version` prints it |
| Vita (`cmake/vita.cmake`) | the VPK's APP_VER `MM.mm` (major and minor; the Vita has no patch digit) |
| Android (`android/build.py`) | versionName `x.y.z`, versionCode `major*1000000 + minor*1000 + patch` |
| the release | the tag must be `v<x.y.z>` (`tools/release/release_info.py check-tag`) |
| the WarriorSpy server | its own archive and version check use the same version (`tools/warriorspy`, `DEPLOY.md`) |

CI passes `-DFSW_RELEASE_BUILD=ON -DFSW_BUILD_COMMIT=<8 hex> -DFSW_BUILD_DATE=<YYYY-MM-DD>`. Only release builds
look for updates by themselves.

## Steps

1. On `main`, with everything for the release merged and the full gate run done:
   - set the new version in `CMakeLists.txt` (`project(FSWLauncher VERSION 0.2.0)`);
   - add a `## 0.2.0` section at the top of `CHANGELOG.md`, written for players (New / Fixed). This text becomes the
     GitHub release text and the launcher's "what's new";
   - `python3 tools/release/release_info.py check-tag v0.2.0` must print `ok`;
   - `python3 tools/release/release_info.py notes --version 0.2.0` shows the release text as it will appear.
2. Commit (`Release 0.2.0`) and push `main`. Every push to `main` runs the "Release" workflow; when the version in
   `CMakeLists.txt` has no `v<version>` tag yet, the workflow builds everything and publishes the release, creating
   the tag on that commit. A push that keeps an already released version only builds and checks. (Pushing a tag
   `v0.2.0` by hand still works too.)

3. Watch the "Release" workflow in the Actions tab. When it is green, the release is published and marked latest;
   launchers find it at their next start. A failed run publishes nothing: fix on `main` and push again
   (the tag only exists once a release was published).
4. Before tagging, a dry run builds everything without publishing: Actions > Release > Run workflow (on `main`). Its
   packages are the run's artifacts (`release` has the files exactly as they would be published).

## What a release contains

| File | What | Updates itself |
|---|---|---|
| `FSWLauncher-Linux-x86_64.AppImage` | Linux and Steam Deck; Ubuntu 22.04 glibc baseline | yes: the file is replaced |
| `FSWLauncher-Windows-x64-Portable.zip` | Windows 10/11 x64; one folder `FSWLauncher-Windows-x64/`, no installer | yes: the folder's files are replaced |
| `FSWLauncher-macOS-arm64.zip` | Apple Silicon, macOS 15 or later | yes, the whole app is exchanged |
| `FSWPORT01.vpk` | PlayStation Vita (VitaShell) | no (plain download; the launcher's Vita page fetches it) |
| `FSWLauncher-Android.apk` | Android 9+, arm64-v8a and x86_64, release key | no (plain download) |
| `FSWLauncher-update.json` | the update manifest: version, tag, commit, date, notes, every package's file, size and SHA-256 | |
| `SHA256SUMS`, `<file>.sha256` | the checksums (`sha256sum -c SHA256SUMS`) | |
| `warriorspy-server-<version>.tar.gz` (+ `.sha256`, `.sig`) | the WarriorSpy server, Ed25519-signed (`.github/workflows/server-release.yml`, `DEPLOY.md`) | the server's own self-update |

These names are fixed: launchers already out there look for them.

## How the launcher updates (launcher/core/update.h)

- The AppImage and Windows portable zip carry `fsw-package.ini` (`kind = linux-appimage` /
  `windows-portable`) beside the programs. The Mac app has `kind = macos-arm64` in `Contents/Resources/fsw-package.ini`.
  Other builds (source builds, distribution packages, Android, Vita) never
  look for updates unless `FSW_UPDATE_URL` is set (tests).
- At start (Settings > Updates > "Check for updates at start", on by default) and with CHECK FOR UPDATES it reads
  `https://api.github.com/repos/FridiNaTor1/FSWLauncher/releases/latest` (drafts and pre-releases are never offered)
  and that release's `FSWLauncher-update.json`. No network, or GitHub not answering: the start's check says nothing.
- A newer version shows a dialog with the release's notes; UPDATE NOW downloads the package, checks its size and
  SHA-256 against the manifest (a mismatch: refused, nothing changes), then:
  - AppImage: the new file replaces the old one atomically (rename in the same folder), then it starts again;
  - On macOS the launcher stages the zip in a private folder beside the app, restores execute permission on
    the three programs and verifies the extracted signature with `codesign`. A single `renamex_np(RENAME_SWAP)`
    exchanges the bundles before the new launcher starts. Keep personal files outside the app.
  - Windows: a copy of the new `fsw-launcher.exe` in `<folder>\.update\helper` waits for the launcher to exit,
    replaces the folder's files (the old ones kept as a backup and put back if anything fails) and starts the new
    launcher.
- Settings, installs, saves and logs live outside the package (`$XDG_CONFIG_HOME` / `$XDG_DATA_HOME`,
  `%APPDATA%` / `%LOCALAPPDATA%`, or `~/Library/Application Support/FSWLauncher` on Mac).
- Desktop packages rely on SHA-256 over HTTPS from GitHub for updates. The Mac ad-hoc signature checks bundle integrity only.
  The server archive is signed (Ed25519) because the server installs it unattended.
- Command line: `fsw-launcher --check-update`, `fsw-launcher --update [--restart]` (launcher/README.md).

## Owner setup (once)

GitHub repository settings:

- Settings > Actions > General > Workflow permissions: "Read repository contents" is enough (the release job asks
  for `contents: write` itself). Allow GitHub Actions to create releases is part of that permission.
- Settings > Secrets and variables > Actions > Repository secrets:

  | Secret | What |
  |---|---|
  | `FSW_ANDROID_KEYSTORE_BASE64` | the Android release keystore, `base64 -w0 release.keystore` |
  | `FSW_ANDROID_KEYSTORE_PASSWORD` | its store password |
  | `FSW_ANDROID_KEY_ALIAS` | the key's alias |
  | `FSW_ANDROID_KEY_PASSWORD` | the key's password (if different from the store password) |
  | `WARRIORSPY_SIGNING_KEY` | the server archive's Ed25519 key (`tools/warriorspy/release.py keygen`; DEPLOY.md) |

  Make the Android keystore once (`keytool -genkeypair -keystore release.keystore -alias fsw -keyalg RSA -keysize 4096
  -validity 36500`) and keep a backup outside the repository: every later APK must be signed with the same key or
  Android refuses to update the installed app. Without the keystore secrets a tag release stops at the Android job;
  a manual run then builds a debug-signed APK.
- The secrets are only in GitHub and on the owner's machine, never in the repository.

## Testing the updater locally

```sh
tools/release/test_update.py build/rel/bin/fsw-launcher --shots build/shots/update
```

serves a fake "latest release" from a local HTTP server and checks: the check, a download with the wrong SHA-256
(refused, nothing changed), a cut download, no server (exit 4, the window shows nothing), the curl program instead
of libcurl, then the update with a relaunch, and that settings, saves and the install stay unchanged. With two real
AppImages: `--appimage OLD NEW`. The Windows package under Wine: `tools/release/test_update.py wine <wine64>
FSWLauncher-Windows-x64-Portable.zip`. By hand, any packages: `tools/release/test_update.py serve DIR --version 9.0.0`
and `FSW_UPDATE_URL=http://127.0.0.1:8765/releases/latest fsw-launcher`.

The Linux package locally, in the same Ubuntu 22.04 as CI:

```sh
podman run --rm -v "$PWD:/src:Z" -w /src ubuntu:22.04 \
  bash -c 'apt-get update && apt-get install -y sudo && tools/release/build_linux.sh --apt'
```

## macOS arm64

The `macos.yml` workflow builds `FSWLauncher-macOS-arm64.zip` on Apple Silicon for `ci-macos` and the release workflow.
To reproduce it on macOS 15 with Xcode 26 selected and Python 3.10 or later on PATH, run these from the repository root.

```sh
brew install cmake ninja pkgconf xz openssl@3 shaderc vulkan-headers vulkan-loader molten-vk
bash tools/release/build_macos.sh
bash tools/release/check_macos.sh
```

The first script builds SDL2, the LGPL playback libraries and the separate GPL encoder, then packages the app
with a [bundle-local Vulkan loader and ICD](https://vulkan.lunarg.com/doc/view/1.4.328.1/mac/getting_started.html).
The second runs the fast tests, including a bit-for-bit comparison against the Linux math trace. It checks
the extracted signature and version, two headless frames with an empty data folder, a Vita encode and a local
update with bad-checksum, invalid-signature and successful replacement cases. Data-dependent tests skip in CI.

### Checks on a physical Mac

- On a machine without Homebrew or the Vulkan SDK, launch the extracted app from Finder. Install and verify
  your copy. Check each available source (PS2 Europe and USA, PC folder, GOG and Xbox).
- In `~/Library/Application Support/FSWLauncher/logs/fsw.log`, check for an Apple Vulkan device. Compare a
  4:3 scene with the reference, including colour, shadows and movies. Try Retina resizing and fullscreen.
- Compare Profiles and the main menu with anti-aliasing off and at 4x MSAA. Check for bands across the
  video panels. On a display above 60 Hz, enable Smooth motion and set the frame rate cap to Unlocked.
  Follow a running soldier and check that the camera and limbs move smoothly at normal game speed.
- Test audio, keyboard and mouse, controller, pause, saves and reload. Prepare and verify a Vita folder.
- Check LAN discovery and voice permission. With a second platform, check online co-op,
  matching simulation traces and cross-save. Check that an update relaunches and keeps the install and saves.
