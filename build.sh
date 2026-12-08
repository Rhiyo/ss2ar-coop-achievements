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

echo "built:"; ls -l dist
