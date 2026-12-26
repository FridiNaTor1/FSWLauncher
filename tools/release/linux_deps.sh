#!/usr/bin/env bash
# The Linux release build's own libraries (RELEASING.md), built on Ubuntu 22.04 (the glibc baseline of the AppImage):
#   SDL2 2.32.10   shared, with ALSA / PulseAudio / PipeWire / udev / HIDAPI / X11 / Wayland (all loaded at run time)
#   FFmpeg 7.1.1   shared, LGPL, only the movies' decoders (the same set as tools/windows/deps.sh)
#   ffmpeg       standalone GPL encoder for Vita preparation (build_encoder.sh)
#   Vulkan SDK     LunarG 1.4.370.0: headers, the loader to link against (the system's at run time) and glslc
# Every download is pinned by SHA-256. Usage: tools/release/linux_deps.sh <prefix> [vulkan] (CI caches the prefix;
# "vulkan": only the Vulkan SDK, for the Windows cross build's headers and glslc).
# The packages it needs from Ubuntu: see .github/workflows/release.yml (Linux job, "Build packages").
set -euo pipefail
scripts=$(cd "$(dirname "$0")" && pwd)
prefix=$(realpath -m "${1:?usage: linux_deps.sh <prefix> [vulkan]}")
only=${2:-}
jobs=${JOBS:-4}
mkdir -p "$prefix/src" "$prefix/dl"
cd "$prefix/dl"

fetch() {  # url sha256 [name]
    local file=${3:-${1##*/}}
    if [[ ! -f $file ]]; then
        curl -fsSL --retry 3 "$1" -o "$file.part"
        mv "$file.part" "$file"
    fi
    echo "$2  $file" | sha256sum -c - >/dev/null
    echo "$prefix/dl/$file"
}

if [[ ! -x $prefix/vulkan/bin/glslc ]]; then
    sdk=$(fetch https://sdk.lunarg.com/sdk/download/1.4.370.0/linux/vulkansdk-linux-x86_64-1.4.370.0.tar.xz \
        bb620dd5874ca198e07aebaff9a5824af6dc15074927dc93c43dc525bf42fdc4)
    rm -rf "$prefix/src/vulkansdk" && mkdir -p "$prefix/src/vulkansdk"
    tar -xJf "$sdk" -C "$prefix/src/vulkansdk"
    # only what the build uses (the SDK is 2 GB unpacked): the headers, glslc and the loader to link against
    sdk=$prefix/src/vulkansdk/1.4.370.0/x86_64
    rm -rf "$prefix/vulkan" && mkdir -p "$prefix/vulkan/bin" "$prefix/vulkan/lib"
    mv "$sdk/include" "$prefix/vulkan/include"
    mv "$sdk/bin/glslc" "$prefix/vulkan/bin/glslc"
    cp -P "$sdk"/lib/VulkanLoader/lib/libvulkan.so* "$prefix/vulkan/lib/"
    rm -rf "$prefix/src/vulkansdk"
fi
if [[ $only == vulkan ]]; then
    echo "Vulkan SDK ready in $prefix/vulkan"
    exit 0
fi

if [[ ! -f $prefix/lib/libSDL2-2.0.so.0 ]]; then
    sdl=$(fetch https://codeload.github.com/libsdl-org/SDL/tar.gz/refs/tags/release-2.32.10 \
        03f9d7c191a837525c9cda6406af2f2e48be02b5e7eb03d949cc9f1e9ca41c8b SDL-release-2.32.10.tar.gz)
    tar -xzf "$sdl" -C "$prefix/src"
    CFLAGS="${CFLAGS:-} -fmacro-prefix-map=$prefix/src/=" cmake -S "$prefix/src/SDL-release-2.32.10" -B "$prefix/src/sdl-build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX="$prefix" -DCMAKE_INSTALL_LIBDIR=lib -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TEST=OFF \
        -DSDL_ALSA=ON -DSDL_PULSEAUDIO=ON -DSDL_PIPEWIRE=ON -DSDL_HIDAPI=ON -DSDL_X11=ON -DSDL_WAYLAND=ON
    cmake --build "$prefix/src/sdl-build" -j"$jobs" --target install
    # the build must have its audio and controller drivers (else: no sound, no pads)
    cfg="$prefix/include/SDL2/SDL_config.h"
    for d in SDL_AUDIO_DRIVER_ALSA SDL_AUDIO_DRIVER_PULSEAUDIO SDL_JOYSTICK_HIDAPI HAVE_LIBUDEV_H; do
        grep -Eq "^#define $d 1" "$cfg" || { echo "SDL was built without $d" >&2; exit 1; }
    done
fi

ffmpeg=$(fetch https://ffmpeg.org/releases/ffmpeg-7.1.1.tar.xz 733984395e0dbbe5c046abda2dc49a5544e7e0e1e2366bba849222ae9e3a03b1)
if [[ ! -x $prefix/encoder/bin/ffmpeg ]]; then
    "$scripts/build_encoder.sh" linux "$prefix/encoder" "$prefix/dl"
fi
if [[ ! -f $prefix/lib/libavcodec.so ]]; then
    tar -xJf "$ffmpeg" -C "$prefix/src"
    (
        cd "$prefix/src/ffmpeg-7.1.1"
        ./configure --cc="${CC:-gcc}" --cxx="${CXX:-g++}" --prefix="$prefix" --libdir="$prefix/lib" --disable-everything --disable-programs --disable-doc \
            --disable-network --disable-autodetect --enable-shared --disable-static --disable-debug --disable-avdevice \
            --disable-avfilter --disable-postproc --enable-pic \
            --enable-decoder=mpeg2video,bink,binkaudio_dct,binkaudio_rdft,wmv2,pcm_s16le --enable-parser=mpegvideo \
            --enable-demuxer=bink,xmv --enable-protocol=file
        sed -i.bak -E '/_(CONFIGURATION|DATADIR) /s#(["= ])/[^" ]*/#\1#g' config.h  # no folders of the build machine in the library
        make -j"$jobs" install
    )
fi
echo "linux deps ready in $prefix"
