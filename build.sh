#!/usr/bin/env bash
# Builds everything into dist/:
#   winhttp.dll                 mod loader (goes in the game folder)
#   mods/mp_achievements.dll    co-op achievements, native part
#   mods/mp_achievements.kpf    co-op achievements, script part
#   mods/custom_difficulty.dll  custom difficulty
#   mods/custom_difficulty.kpf  custom difficulty, script part
#   mods/coop_body_fix.kpf      co-op body fix (script only)
# and one release zip per mod. Each zip mirrors the game folder and includes the loader.
set -euo pipefail
cd "$(dirname "$0")"
rm -rf dist
mkdir -p dist/mods

CC=x86_64-w64-mingw32-gcc
CFLAGS="-O2 -Wall -Wextra -shared -s -static-libgcc"

$CC $CFLAGS -o dist/winhttp.dll native/loader.c native/winhttp.def -Wl,--enable-stdcall-fixup
$CC $CFLAGS -o dist/mods/mp_achievements.dll native/mp_achievements.c
$CC $CFLAGS -o dist/mods/custom_difficulty.dll native/custom_difficulty.c

# .kpf is a plain zip (stored). Paths inside are relative to the mod root.
(cd mod && zip -q -0 -r -D ../dist/mods/mp_achievements.kpf modinfo.json sq_scripts)

ACH_VERSION=$(sed -n 's/.*"version": "\(.*\)".*/\1/p' mod/modinfo.json)
CD_VERSION=$(sed -n 's/#define CD_VERSION "\(.*\)"/\1/p' native/custom_difficulty.c)
(cd dist && zip -q "ss2ar-coop-achievements-$ACH_VERSION.zip" winhttp.dll mods/mp_achievements.dll mods/mp_achievements.kpf)
(cd custom_difficulty/mod && zip -q -0 -r -D ../../dist/mods/custom_difficulty.kpf modinfo.json sq_scripts)
(cd dist && zip -q "ss2ar-custom-difficulty-$CD_VERSION.zip" winhttp.dll mods/custom_difficulty.dll mods/custom_difficulty.kpf)

# Co-op body fix: script only. The loader goes in its zip too, so every zip is the same set-up.
(cd body_fix/mod && zip -q -0 -r -D ../../dist/mods/coop_body_fix.kpf modinfo.json sq_scripts)
BF_VERSION=$(sed -n 's/.*"version": "\(.*\)".*/\1/p' body_fix/mod/modinfo.json)
(cd dist && zip -q "ss2ar-coop-body-fix-$BF_VERSION.zip" winhttp.dll mods/coop_body_fix.kpf)

echo "built:"; find dist -type f | sort | xargs ls -l
