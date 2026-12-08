#!/usr/bin/env bash
# Builds dist/winhttp.dll (native part) and dist/mp_achievements.kpf (script mod).
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p dist

x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -shared -s \
    -o dist/winhttp.dll native/mpach.c native/winhttp.def \
    -static-libgcc -Wl,--enable-stdcall-fixup

# .kpf is a plain zip (stored). Paths inside are relative to the mod root.
rm -f dist/mp_achievements.kpf
(cd mod && zip -q -0 -r -D ../dist/mp_achievements.kpf modinfo.json sq_scripts)

# Release zip mirrors the game folder: extract it into the game directory.
VERSION=$(sed -n 's/.*"version": "\(.*\)".*/\1/p' mod/modinfo.json)
rm -rf dist/pkg dist/ss2ar-coop-achievements-*.zip
mkdir -p dist/pkg/mods
cp dist/winhttp.dll dist/pkg/
cp dist/mp_achievements.kpf dist/pkg/mods/
(cd dist/pkg && zip -q -r "../ss2ar-coop-achievements-$VERSION.zip" winhttp.dll mods)
rm -rf dist/pkg

echo "built:"; ls -l dist
