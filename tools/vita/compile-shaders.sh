#!/bin/bash
# Developer-only. Run from the project root, with a private extracted
# Vita3K AppImage at build/emu and a provisioned build/pref.
set -euo pipefail
: "${VITASDK:?Set VITASDK}" "${MEMCAP:?Set MEMCAP to the absolute path of memcap.sh}"
root=$PWD/build
pref=$root/pref
export HOME=$root/shader-home APPDIR=$root/emu
export XDG_CONFIG_HOME=$HOME/config XDG_DATA_HOME=$HOME/data XDG_CACHE_HOME=$HOME/cache
export XDG_STATE_HOME=$HOME/state XDG_RUNTIME_DIR=$HOME/run SDL_AUDIODRIVER=dummy
export APPIMAGE=$APPDIR/AppRun
unset WAYLAND_DISPLAY DISPLAY
mkdir -pm700 "$XDG_CONFIG_HOME/Vita3K" "$XDG_DATA_HOME" "$XDG_CACHE_HOME" "$XDG_STATE_HOME" "$XDG_RUNTIME_DIR"
config=$XDG_CONFIG_HOME/Vita3K/config.yml
printf 'pref-path: %s/\nbackend-renderer: OpenGL\ninitial-setup: true\naudio-volume: 0\n' "$pref" >"$config"
nice -n 19 ionice -c3 sh tools/vita/build-compiler.sh
unzip -oq build/vita-compiler/compile.vpk -d "$pref/ux0/app/FSWC00001"
src=engine/platform/gxm
out=$pref/ux0/data/FSW/shaders
mkdir -p "$out"
# Never consume leftovers after a crash or overwrite an existing source directory.
if [[ -n $(ls -A "$out") ]]; then echo "Empty $out before regeneration" >&2; exit 1; fi
files=("$src"/*.[vf]p)
cp "${files[@]}" "$out/"
"$MEMCAP" 8 timeout -k 5 120 gamescope --backend headless -- env SDL_VIDEODRIVER=x11 \
    "$APPDIR/AppRun" --frontend SDL -c "$config" -r FSWC00001
cat "$out/compile.log"
grep -qx "${#files[@]} shaders, 0 failures" "$out/compile.log"
sha() { sha256sum "$1" | cut -d' ' -f1; }
for f in "${files[@]}"; do
    name=${f##*/}
    cmp "$f" "$out/$name"
    profile=${name##*.}
    stage=vertex
    if [[ $profile == fp ]]; then stage=fragment; fi
    echo "${name%.*} $stage $(sha "$f") SCE_SHACCCG_PROFILE_${profile^^} $(sha "$out/$name.gxp")"
done >"$out/manifest"
cp "$out/"*.gxp "$out/manifest" "$src/"
for f in "${files[@]}"; do rm "$out/${f##*/}" "$out/${f##*/}.gxp"; done
rm "$out/manifest" "$out/compile.log"
