# FFmpeg with x264 for Vita preparation

The desktop packages contain an independent FFmpeg command-line program
under the GNU General Public License version 2 or later. See GPL-2.0.txt
in this directory in the package. The launcher is MIT licensed.

## Complete corresponding source

All desktop packages supply the following unmodified sources and the exact
configure and build commands in `source/build_encoder.sh`. On Windows
look under `source/` beside the launcher. In the Linux AppImage look under
`usr/share/doc/fsw-launcher/source/` after running `--appimage-extract`.
On macOS see `FSWLauncher.app/Contents/Resources/source/`. With Xcode and pkg-config installed,
run `bash source/build_encoder.sh macos ./encoder source` from a writable copy of Resources.
After replacing the helper, sign the helper and then the app again with `codesign --force --sign -`.

* [FFmpeg 7.1.1](https://ffmpeg.org/releases/ffmpeg-7.1.1.tar.xz)
  SHA-256 `733984395e0dbbe5c046abda2dc49a5544e7e0e1e2366bba849222ae9e3a03b1`
* [x264 31e19f92f00c7003fa115047ce50978bc98c3a0d](https://codeload.github.com/mirror/x264/tar.gz/31e19f92f00c7003fa115047ce50978bc98c3a0d)
  SHA-256 `d053c9d86988d6bc78237ca5205865c5ddf99c98ef4cd9927eec8f6d388f6dd9`

On Linux with Bash, GNU Make, pkg-config, NASM, tar, gzip and xz, run
one of these from the package's documentation directory. The Linux
release uses GCC 12. The Windows cross build uses LLVM/MinGW 20260616
(UCRT) with its bin directory on PATH.

```sh
CC=gcc-12 bash source/build_encoder.sh linux ./encoder source
bash source/build_encoder.sh windows ./encoder source
```

Replace the program beside the launcher with the one in `encoder/bin/`.
The shared FFmpeg libraries for playback are built separately under the LGPL.
