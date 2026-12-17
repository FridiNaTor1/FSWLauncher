#!/bin/sh
set -eu
: "${VITASDK:?Set VITASDK to the SDK root}"
export PATH="$VITASDK/bin:$PATH"
out=${1:-build/vita-compiler}
mkdir -p "$out"
arm-vita-eabi-gcc -O2 -Wall -Wextra -Werror "$(dirname "$0")/compile.c" -o "$out/compile.elf" \
    -lSceShaccCg_stub_weak -lSceKernelModulemgr_stub
vita-elf-create "$out/compile.elf" "$out/compile.velf"
vita-make-fself -s "$out/compile.velf" "$out/eboot.bin"
vita-mksfoex -s TITLE_ID=FSWC00001 'FSW Shader Compiler' "$out/param.sfo"
vita-pack-vpk -s "$out/param.sfo" -b "$out/eboot.bin" "$out/compile.vpk"
