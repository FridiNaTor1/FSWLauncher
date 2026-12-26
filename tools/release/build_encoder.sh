#!/usr/bin/env bash
# Standalone GPL encoder. All headers, archives and pkg-config metadata
# stay in this private prefix, outside the launcher's decoder search path.
# Usage: build_encoder.sh linux|windows|macos <prefix> <directory with the two source archives>
set -euo pipefail
target=${1:?linux, windows or macos}
if [[ $target == macos ]]; then
    mkdir -p "${2:?private encoder prefix}"
    prefix=$(cd "$2" && pwd)
    dl=$(cd "${3:?source directory}" && pwd)
    digest=(shasum -a 256)
else
    prefix=$(realpath -m "${2:?private encoder prefix}")
    dl=$(realpath "${3:?source directory}")
    digest=(sha256sum)
fi
jobs=${JOBS:-4}
rev=31e19f92f00c7003fa115047ce50978bc98c3a0d
ffmpeg=ffmpeg-7.1.1.tar.xz
x264=x264-$rev.tar.gz
cd "$dl"
if [[ ! -f $x264 ]]; then
    curl -fsSL --retry 3 "https://codeload.github.com/mirror/x264/tar.gz/$rev" -o "$x264.part"
    mv "$x264.part" "$x264"
fi
echo "d053c9d86988d6bc78237ca5205865c5ddf99c98ef4cd9927eec8f6d388f6dd9  $x264" | "${digest[@]}" -c -
# https://ffmpeg.org/releases/ffmpeg-7.1.1.tar.xz (also used by the separate LGPL decoder build)
echo "733984395e0dbbe5c046abda2dc49a5544e7e0e1e2366bba849222ae9e3a03b1  $ffmpeg" | "${digest[@]}" -c -
xopts=()
fopts=()
exe=ffmpeg
case "$target" in
    linux) export CC=${CC:-gcc} ;;
    macos)
        export CC=${CC:-clang}
        xopts=(--enable-pic)
        fopts=(--enable-pic)
        ;;
    windows)
        exe=ffmpeg.exe
        export CC=x86_64-w64-mingw32-clang
        xopts=(--host=x86_64-w64-mingw32 --cross-prefix=x86_64-w64-mingw32-)
        fopts=(--enable-cross-compile --target-os=mingw32 --arch=x86_64 --cross-prefix=x86_64-w64-mingw32-
               --cxx=x86_64-w64-mingw32-clang++ --ar=llvm-ar --ranlib=llvm-ranlib --nm=llvm-nm --strip=llvm-strip)
        ;;
    *) exit 2 ;;
esac
mkdir -p "$prefix/bin"
work=$(mktemp -d "$prefix/build.XXXXXXXX")
trap 'rm -rf "$work"' EXIT
tar xf "$x264" -C "$work"
tar xf "$ffmpeg" -C "$work"
cd "$work/x264-$rev"
./configure --prefix="$prefix" --enable-static --disable-cli --disable-opencl --bit-depth=8 --chroma-format=420 "${xopts[@]}"
make -j"$jobs" install
cd "$work/ffmpeg-7.1.1"
PKG_CONFIG_PATH= PKG_CONFIG_LIBDIR="$prefix/lib/pkgconfig" ./configure --prefix="$prefix" --cc="$CC" \
    --disable-everything --disable-autodetect --disable-network --disable-doc --disable-debug \
    --disable-shared --enable-static --disable-avdevice --disable-postproc --disable-ffplay --disable-ffprobe \
    --enable-gpl --enable-libx264 --pkg-config=pkg-config --pkg-config-flags=--static \
    --enable-protocol=pipe --enable-demuxer=rawvideo --enable-decoder=rawvideo --enable-encoder=libx264 \
    --enable-muxer=h264 "${fopts[@]}"
sed -i.bak -E '/_(CONFIGURATION|DATADIR) /s#(["= ])/[^" ]*/#\1#g' config.h  # no folders of the build machine in the library
make -j"$jobs" "$exe"
install -m 755 "$exe" "$prefix/bin/$exe"
