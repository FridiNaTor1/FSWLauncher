#!/usr/bin/env bash
# The Linux release build (RELEASING.md): Ubuntu 22.04 (the AppImage's glibc baseline), g++-12, the libraries of
# tools/release/linux_deps.sh, the tests, then FSWLauncher-Linux-x86_64.AppImage. The release workflow runs it; so
# can a local Ubuntu 22.04 container (podman run --rm -v "$PWD:/src" -w /src ubuntu:22.04 tools/release/build_linux.sh --apt).
#
#   tools/release/build_linux.sh [--apt] [--deps DIR] [--build DIR] [--output DIR] [--commit C] [--date D] [--no-tests]
#
#   --apt      install the Ubuntu packages first (as root, or with sudo)
#   --deps     the linux_deps.sh prefix (default build/linux-deps; CI caches it)
#   --build    the build folder (default build/linux-release)
#   --output   where the AppImage goes (default dist)
#   --commit / --date   compiled in (default: git rev-parse --short HEAD, today in UTC)
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
cd "$root"
apt=0 tests=1 deps=build/linux-deps build=build/linux-release output=dist commit='' date=''
while (($#)); do
    case $1 in
        --apt) apt=1 ;;
        --no-tests) tests=0 ;;
        --deps) deps=$2; shift ;;
        --build) build=$2; shift ;;
        --output) output=$2; shift ;;
        --commit) commit=$2; shift ;;
        --date) date=$2; shift ;;
        *) echo "unknown argument $1" >&2; exit 2 ;;
    esac
    shift
done
jobs=${JOBS:-4}
export JOBS=$jobs

if ((apt)); then
    sudo=''
    [[ $(id -u) == 0 ]] || sudo=sudo
    export DEBIAN_FRONTEND=noninteractive
    $sudo apt-get update
    # the compiler and tools; the launcher's and game's libraries (OpenSSL linked statically, the rest the system's);
    # SDL2's and GLFW's headers (their drivers are loaded at run time: no hard dependency)
    $sudo apt-get install -y --no-install-recommends g++-12 cmake ninja-build pkg-config python3 curl ca-certificates \
        file desktop-file-utils patchelf git make nasm xz-utils zstd \
        libssl-dev liblzma-dev zlib1g-dev \
        libasound2-dev libpulse-dev libpipewire-0.3-dev libudev-dev libdbus-1-dev libdecor-0-dev libdrm-dev libgbm-dev \
        libgl-dev libegl-dev libx11-dev libxext-dev libxfixes-dev libxss-dev libxrandr-dev libxinerama-dev \
        libxcursor-dev libxi-dev libwayland-dev libwayland-bin wayland-protocols libxkbcommon-dev
fi

[[ -n $commit ]] || commit=$(git -c safe.directory="$root" rev-parse --short=8 HEAD 2>/dev/null || echo unknown)
[[ -n $date ]] || date=$(date -u +%Y-%m-%d)
version=$(python3 tools/release/release_info.py version)

export CC=gcc-12 CXX=g++-12
tools/release/linux_deps.sh "$deps"
deps=$(realpath "$deps")
export VULKAN_SDK=$deps/vulkan PATH=$deps/vulkan/bin:$PATH PKG_CONFIG_PATH=$deps/lib/pkgconfig
cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$deps" \
    -DFSW_VITA_ENCODER="$deps/encoder/bin/ffmpeg" -DFSW_RELEASE_BUILD=ON -DFSW_BUILD_COMMIT="$commit" -DFSW_BUILD_DATE="$date" \
    -DOPENSSL_USE_STATIC_LIBS=ON -DFSW_OPUS_DOWNLOAD=ON -DFSW_BUILD_TESTS=$((tests ? 1 : 0)) \
    -DFSW_WARRIORSPY_DEV_SERVER=OFF  # (on by itself with the tests)
cmake --build "$build" -j"$jobs"
if ((tests)); then
    # (the game's tests that need the game's files skip themselves)
    LD_LIBRARY_PATH=$deps/lib SDL_AUDIODRIVER=dummy ctest --test-dir "$build" --output-on-failure -j"$jobs"
fi

# the AppImage tools, pinned (as SafeHouse's release build)
tools=$build/appimage-tools
mkdir -p "$tools"
fetch() {  # url sha256 file
    if [[ ! -f $3 ]] || ! echo "$2  $3" | sha256sum -c - >/dev/null 2>&1; then
        curl -fsSL --retry 3 "$1" -o "$3.part"
        mv "$3.part" "$3"
    fi
    echo "$2  $3" | sha256sum -c - >/dev/null
}
fetch https://github.com/AppImage/appimagetool/releases/download/1.9.0/appimagetool-x86_64.AppImage \
    46fdd785094c7f6e545b61afcfb0f3d98d8eab243f644b4b17698c01d06083d1 "$tools/appimagetool"
fetch https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64 \
    2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d "$tools/runtime-x86_64"
chmod +x "$tools/appimagetool"
python3 tools/release/package_linux.py --build "$build" --output "$output" --appimagetool "$tools/appimagetool" \
    --runtime "$tools/runtime-x86_64" --deps "$deps" --version "$version"
APPIMAGE_EXTRACT_AND_RUN=1 "$output/FSWLauncher-Linux-x86_64.AppImage" --version
