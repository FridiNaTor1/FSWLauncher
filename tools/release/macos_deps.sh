#!/usr/bin/env bash
# Native Apple Silicon build. Keep all FFmpeg pkg-config files local to each build.
set -euo pipefail
scripts=$(cd "$(dirname "$0")" && pwd)
mkdir -p "${1:?dependency prefix}"
prefix=$(cd "$1" && pwd)
jobs=${JOBS:-4}
mkdir -p "$prefix/src" "$prefix/dl"
cd "$prefix/dl"
fetch() {
    if [[ ! -f $1 ]]; then
        curl -fsSL --retry 3 "$2" -o "$1.part"
        mv "$1.part" "$1"
    fi
    echo "$3  $1" | shasum -a 256 -c -
}
fetch SDL-release-2.32.10.tar.gz https://codeload.github.com/libsdl-org/SDL/tar.gz/refs/tags/release-2.32.10 \
    03f9d7c191a837525c9cda6406af2f2e48be02b5e7eb03d949cc9f1e9ca41c8b
fetch ffmpeg-7.1.1.tar.xz https://ffmpeg.org/releases/ffmpeg-7.1.1.tar.xz \
    733984395e0dbbe5c046abda2dc49a5544e7e0e1e2366bba849222ae9e3a03b1
fetch Vulkan-Headers-1.4.370.tar.gz https://codeload.github.com/KhronosGroup/Vulkan-Headers/tar.gz/refs/tags/v1.4.370 \
    7d26bdd22ada1173c8c537d6bea68e31a2bad9a019419d4572f24a1614d98e87
if [[ ! -d $prefix/include/vulkan ]]; then  # the version of linux_deps.sh's SDK, not Homebrew's of the day
    tar xf Vulkan-Headers-1.4.370.tar.gz -C "$prefix/src"
    mkdir -p "$prefix/include"
    cp -R "$prefix/src/Vulkan-Headers-1.4.370/include/vk_video" "$prefix/src/Vulkan-Headers-1.4.370/include/vulkan" "$prefix/include/"
fi
if [[ ! -f $prefix/lib/libSDL2.dylib ]]; then
    tar xf SDL-release-2.32.10.tar.gz -C "$prefix/src"
    CFLAGS="${CFLAGS:-} -fmacro-prefix-map=$prefix/src/=" cmake -S "$prefix/src/SDL-release-2.32.10" -B "$prefix/src/sdl-build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX="$prefix" -DCMAKE_INSTALL_LIBDIR=lib -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TEST=OFF \
        -DSDL_VULKAN=ON -DSDL_HIDAPI=ON -DCMAKE_SHARED_LINKER_FLAGS=-Wl,-headerpad_max_install_names
    cmake --build "$prefix/src/sdl-build" -j"$jobs" --target install
fi
if [[ ! -x $prefix/encoder/bin/ffmpeg ]]; then
    bash "$scripts/build_encoder.sh" macos "$prefix/encoder" "$prefix/dl"
fi
if [[ ! -f $prefix/lib/libavcodec.dylib ]]; then
    tar xf ffmpeg-7.1.1.tar.xz -C "$prefix/src"
    cd "$prefix/src/ffmpeg-7.1.1"
    ./configure --cc=clang --cxx=clang++ --prefix="$prefix" --extra-ldflags=-Wl,-headerpad_max_install_names \
        --disable-everything --disable-programs --disable-doc --disable-network --disable-autodetect \
        --enable-shared --disable-static --disable-debug --disable-avdevice --disable-avfilter --disable-postproc \
        --enable-pic --enable-decoder=mpeg2video,bink,binkaudio_dct,binkaudio_rdft,wmv2,pcm_s16le \
        --enable-parser=mpegvideo --enable-demuxer=bink,xmv --enable-protocol=file
    sed -i.bak -E '/_(CONFIGURATION|DATADIR) /s#(["= ])/[^" ]*/#\1#g' config.h  # no folders of the build machine in the library
    make -j"$jobs" install
fi
