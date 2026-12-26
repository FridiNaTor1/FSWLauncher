#!/usr/bin/env bash
# Run at the repository root on an Apple Silicon Mac with Xcode 26 and Homebrew.
set -euo pipefail
[[ $(uname -sm) == 'Darwin arm64' ]]
export MACOSX_DEPLOYMENT_TARGET=15.0
export CC=clang CXX=clang++
deps="$PWD/build/macos-deps"
build="$PWD/build/macos-release"
version=$(python3 tools/release/release_info.py version)
commit=$(git rev-parse --short=8 HEAD)
date=${BUILD_DATE:-$(date -u +%Y-%m-%d)}
tools/release/macos_deps.sh "$deps"
export PKG_CONFIG_PATH="$deps/lib/pkgconfig"
cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64 \
    -DCMAKE_PREFIX_PATH="$deps;$(brew --prefix xz);$(brew --prefix)" \
    -DPython3_EXECUTABLE="$(command -v python3)" -DOPENSSL_ROOT_DIR="$(brew --prefix openssl@3)" -DOPENSSL_USE_STATIC_LIBS=ON \
    -DVulkan_INCLUDE_DIR="$deps/include" -DFSW_OPUS_DOWNLOAD=ON -DFSW_VITA_ENCODER="$deps/encoder/bin/ffmpeg" \
    -DFSW_BUILD_TOOLS=OFF -DFSW_BUILD_TESTS=ON -DFSW_WARRIORSPY_DEV_SERVER=OFF \
    -DFSW_RELEASE_BUILD=ON -DFSW_BUILD_COMMIT="$commit" -DFSW_BUILD_DATE="$date"
cmake --build "$build" -j"${JOBS:-4}"
python3 -B tools/release/package_macos.py --build "$build" --deps "$deps" --output dist --version "$version"
