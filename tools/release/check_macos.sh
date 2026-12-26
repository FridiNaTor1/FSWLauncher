#!/usr/bin/env bash
# A private test home and null Vulkan display. No game files are available in CI.
set -euo pipefail
build="$PWD/build/macos-release"
zip="$PWD/dist/FSWLauncher-macOS-arm64.zip"
work=$(mktemp -d "$build/test.XXXXXXXX")
trap 'rm -rf "$work"' EXIT
export HOME="$work/home" XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_STATE_HOME="$work/state"
export XDG_CACHE_HOME="$work/cache" XDG_RUNTIME_DIR="$work/run" TMPDIR="$work/tmp" SDL_AUDIODRIVER=dummy
mkdir -p "$HOME" "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$XDG_STATE_HOME" "$XDG_CACHE_HOME" "$XDG_RUNTIME_DIR" "$TMPDIR"
unset FSW_TEST_INSTALL FSW_TEST_TH_INSTALL
ctest --test-dir "$build" --output-on-failure -E '_route$|_intro$|media_data'
ctest --test-dir "$build" -V -R '^determinism_trace$' --no-tests=error
ditto -x -k "$zip" "$work"
app="$work/FSWLauncher.app"
bin="$app/Contents/MacOS"
codesign --verify --deep --strict --verbose=2 "$app"
version=$(python3 tools/release/release_info.py version)
actual=$("$bin/fsw-launcher" --version)
echo "$actual"
[[ $actual == "fsw-launcher $version ($(git rev-parse --short=8 HEAD))" ]]
"$bin/fswth" --version | grep -F "$version"
mkdir "$work/empty"
VK_DRIVER_FILES="$work/no-icd.json" VK_ICD_FILENAMES="$work/no-icd.json" \
    "$bin/fsw" --headless --data "$work/empty" --frames 2 --log "$work/boot.log"
grep -F 'null display' "$work/boot.log"
grep -F 'exit after 2 frames' "$work/boot.log"
python3 -B tools/release/test_macos_update.py "$zip"
# The test uses its own sibling encoder. Keep its output outside the signed app.
mkdir "$work/encode"
cp "$bin/ffmpeg" "$build/bin/vita_encoder_test" "$work/encode/"
(cd "$work/encode" && ./vita_encoder_test)
python3 -B - "$app/Contents" <<'PY'
from pathlib import Path
import sys
sys.path.insert(0, 'tools/release')
from check_encoder import check_files
contents = Path(sys.argv[1])
check_files(contents / 'MacOS/ffmpeg', contents / 'Resources')
PY
