#!/usr/bin/env bash
# Installs (or with --uninstall removes) the mod loader and both mods into the Steam copy of
# System Shock 2: 25th Anniversary Remaster.   Usage: ./install.sh [--uninstall] [game dir]
set -euo pipefail
cd "$(dirname "$0")"
mode=install
[[ "${1:-}" == "--uninstall" ]] && { mode=uninstall; shift; }
GAME="${1:-$HOME/.local/share/Steam/steamapps/common/System Shock 2 Remastered}"
[[ -f "$GAME/SystemShock2Remastered.exe" ]] || { echo "game not found in: $GAME" >&2; exit 1; }

if [[ $mode == uninstall ]]; then
    rm -fv "$GAME/winhttp.dll" "$GAME/mods/mp_achievements.kpf" "$GAME/mods/mp_achievements.dll" \
           "$GAME/mods/custom_difficulty.dll" "$GAME/mods/custom_difficulty.kpf" "$GAME/mods/custom_difficulty.cfg" \
           "$GAME/mods/coop_body_fix.kpf"
    exit 0
fi

[[ -f dist/winhttp.dll && -f dist/mods/custom_difficulty.dll ]] || ./build.sh
if [[ -f "$GAME/winhttp.dll" ]] && ! cmp -s dist/winhttp.dll "$GAME/winhttp.dll"; then
    grep -qa -e "mpach" -e "modloader.log" "$GAME/winhttp.dll" || { echo "a different winhttp.dll is already in the game folder - not overwriting it" >&2; exit 1; }
fi
cp -v dist/winhttp.dll "$GAME/winhttp.dll"
cp -v dist/mods/mp_achievements.dll dist/mods/mp_achievements.kpf dist/mods/custom_difficulty.dll dist/mods/custom_difficulty.kpf \
      dist/mods/coop_body_fix.kpf "$GAME/mods/"
cat <<'MSG'

Installed. Two things left to do by hand:
  1. Steam > System Shock 2: 25th Anniversary Remaster > Properties > Launch Options:
         WINEDLLOVERRIDES="winhttp=n,b" %command%
     (Linux/Steam Deck only - Proton otherwise uses its own winhttp and ignores the loader.)
  2. In game, New Game > Mods: select each mod you want ("Co-op Achievements", "Custom Difficulty",
     "Co-op Body Fix"), press Add, then press Apply. The loader restores that list at every
     launch (the game alone forgets it). A mod that is not in the installed list does nothing at all.
     Every player in a co-op session needs the same ones.
MSG
