#!/usr/bin/env bash
# Cross dependencies for the windows-cross preset. Run from the repository root.
set -euo pipefail
export PATH="${FSW_MINGW_ROOT:?Set FSW_MINGW_ROOT to LLVM/MinGW}/bin:$PATH"
prefix=$PWD/build/windows-deps
tool=$PWD/cmake/mingw.cmake
encoder=$PWD/tools/release/build_encoder.sh
mkdir -p "$prefix"/{include,lib} build/src
cd build/src

fetch() {
    local file=${1##*/}
    if [[ ! -f $file ]]; then
        curl -fsSL --retry 3 "$1" -o "$file.part"
        mv "$file.part" "$file"
    fi
    echo "$2  $file" | sha256sum -c -
    if [[ $file != *.def ]]; then tar xf "$file"; fi
}
fetch https://codeload.github.com/openssl/openssl/tar.gz/refs/tags/openssl-3.5.5 4ca7d770686ae621c88c78ee20a49c11aaa984c354ed038137ba87850e5386b8
fetch https://codeload.github.com/tukaani-project/xz/tar.gz/refs/tags/v5.8.2 f21fdf2c1ee004de30ca40377a273e3369186e6b7ab7b50a410eaa2e2bbefafb
fetch https://codeload.github.com/madler/zlib/tar.gz/refs/tags/v1.3.1 17e88863f3600672ab49182f217281b6fc4d3c762bde361935e436a95214d05c
fetch https://codeload.github.com/libsdl-org/SDL/tar.gz/refs/tags/release-2.32.10 03f9d7c191a837525c9cda6406af2f2e48be02b5e7eb03d949cc9f1e9ca41c8b
fetch https://downloads.xiph.org/releases/opus/opus-1.5.2.tar.gz 65c1d2f78b9f2fb20082c38cbe47c951ad5839345876e46941612ee87f9a7ce1
fetch https://ffmpeg.org/releases/ffmpeg-7.1.1.tar.xz 733984395e0dbbe5c046abda2dc49a5544e7e0e1e2366bba849222ae9e3a03b1
fetch https://raw.githubusercontent.com/KhronosGroup/Vulkan-Loader/v1.4.321/loader/vulkan-1.def 9ba339b7f5ee2df28487698a6840ecf095fac58b415c2c89ad9f161e9d316378
# The loader itself is installed by the Windows GPU driver. The headers: the Vulkan SDK's when VULKAN_SDK is set (the
# release workflow, tools/release/linux_deps.sh), else the system's.
vk_include=${VULKAN_SDK:+$VULKAN_SDK/include}
vk_include=${vk_include:-/usr/include}
cp -r "$vk_include/vulkan" "$vk_include/vk_video" "$prefix/include"
x86_64-w64-mingw32-dlltool -d vulkan-1.def -D vulkan-1.dll -l "$prefix/lib/libvulkan-1.a"

build_lib() {
    local src=$1
    shift
    CFLAGS="${CFLAGS:-} -fmacro-prefix-map=$PWD/=" cmake -S "$src" -B "$src-out" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$tool" \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$prefix" "$@"
    cmake --build "$src-out" -j4 --target install
}
build_lib xz-5.8.2 -DBUILD_SHARED_LIBS=OFF -DBUILD_TESTING=OFF
build_lib zlib-1.3.1 -DZLIB_BUILD_EXAMPLES=OFF
build_lib SDL-release-2.32.10 -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TEST=OFF
# co-op voice (cmake/opus.cmake finds the installed OpusConfig.cmake); static, licence in licenses/Opus.txt
build_lib opus-1.5.2 -DBUILD_SHARED_LIBS=OFF -DOPUS_BUILD_PROGRAMS=OFF -DOPUS_BUILD_TESTING=OFF \
    -DOPUS_FORTIFY_SOURCE=OFF -DOPUS_STACK_PROTECTOR=OFF

# (No openssl.cnf is read by itself: its folder is compiled in, and anybody could make one of that name on a PC. Not the
# folder of this build either.)
(
    cd openssl-openssl-3.5.5
    CC=clang AR=ar RANLIB=ranlib perl Configure mingw64 \
        --cross-compile-prefix=x86_64-w64-mingw32- no-shared no-tests no-apps no-docs no-module no-asm \
        no-autoload-config --prefix=/usr/local --libdir=lib
    make -j4 build_generated
    make -j4 libcrypto.a
    mkdir -p "$prefix/lib" "$prefix/include"
    cp libcrypto.a "$prefix/lib/"
    cp -r include/openssl "$prefix/include/"
)
"$encoder" windows "$prefix/encoder" "$PWD"
(
    cd ffmpeg-7.1.1
    ./configure \
        --prefix="$prefix" \
        --disable-everything \
        --disable-programs \
        --disable-doc \
        --disable-network \
        --disable-autodetect \
        --enable-shared \
        --disable-static \
        --disable-debug \
        --disable-avdevice \
        --disable-avfilter \
        --disable-postproc \
        --enable-decoder=mpeg2video,bink,binkaudio_dct,binkaudio_rdft,wmv2,pcm_s16le \
        --enable-parser=mpegvideo \
        --enable-demuxer=bink,xmv \
        --enable-protocol=file \
        --enable-cross-compile \
        --target-os=mingw32 \
        --arch=x86_64 \
        --cross-prefix=x86_64-w64-mingw32- \
        --cc=x86_64-w64-mingw32-clang \
        --cxx=x86_64-w64-mingw32-clang++ \
        --ar=llvm-ar \
        --ranlib=llvm-ranlib \
        --nm=llvm-nm \
        --strip=llvm-strip
    sed -i.bak -E '/_(CONFIGURATION|DATADIR) /s#(["= ])/[^" ]*/#\1#g' config.h  # no folders of the build machine in the library
    make -j4 install
)
