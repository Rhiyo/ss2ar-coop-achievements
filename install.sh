#!/usr/bin/env bash
# Installs (or with --uninstall removes) the co-op achievements fix into the Steam copy of
# System Shock 2: 25th Anniversary Remaster.   Usage: ./install.sh [--uninstall] [game dir]
set -euo pipefail
cd "$(dirname "$0")"
mode=install
[[ "${1:-}" == "--uninstall" ]] && { mode=uninstall; shift; }
GAME="${1:-$HOME/.local/share/Steam/steamapps/common/System Shock 2 Remastered}"
[[ -f "$GAME/SystemShock2Remastered.exe" ]] || { echo "game not found in: $GAME" >&2; exit 1; }

if [[ $mode == uninstall ]]; then
    rm -fv "$GAME/winhttp.dll" "$GAME/mods/mp_achievements.kpf"
    exit 0
fi

[[ -f dist/winhttp.dll && -f dist/mp_achievements.kpf ]] || ./build.sh
if [[ -f "$GAME/winhttp.dll" ]] && ! cmp -s dist/winhttp.dll "$GAME/winhttp.dll"; then
    grep -qa "mpach" "$GAME/winhttp.dll" || { echo "a different winhttp.dll is already in the game folder - not overwriting it" >&2; exit 1; }
fi
cp -v dist/winhttp.dll "$GAME/winhttp.dll"
cp -v dist/mp_achievements.kpf "$GAME/mods/mp_achievements.kpf"
cat <<'MSG'

Installed. Two things left to do by hand:
  1. Steam > System Shock 2: 25th Anniversary Remaster > Properties > Launch Options:
         WINEDLLOVERRIDES="winhttp=n,b" %command%
     (Linux/Steam Deck only - Proton otherwise uses its own winhttp and ignores the fix.)
  2. In game: Mods > enable "Co-op Achievements". Every player in the session needs both parts.
MSG
