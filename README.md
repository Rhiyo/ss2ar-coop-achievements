# Co-op Achievements for System Shock 2: 25th Anniversary Remaster

The Remaster never unlocks achievements during a multiplayer game. This mod makes them work in co-op
and decides which players get each one.

> **Status: 0.0.2, lightly tested.** In a live co-op session (Steam, Proton, March 2026 build) the
> first achievements unlocked for both host and client. On the machine whose logs were checked, only
> `winhttp.dll` was active: "Co-op Achievements" was not enabled in the Mods menu, so the script
> part, including the new backfill command, has not been exercised yet. Expect bugs. See [Known limits](#known-limits) and
> [Testing](#testing-in-co-op).

## Install

Every player in the co-op session needs both parts. Download them from the
[Releases](../../releases) page or from
[Nexus Mods](https://www.nexusmods.com/systemshock225thanniversaryremaster/mods/26).

1. Extract the release zip into the game folder (the one with `SystemShock2Remastered.exe`). The zip
   mirrors the game's layout:

   ```
   winhttp.dll                  -> next to SystemShock2Remastered.exe
   mods/mp_achievements.kpf     -> the game's mods/ folder
   ```
2. Nothing is overwritten: the game ships neither file.
3. **Linux / Steam Deck only:** set the Steam launch option

   ```
   WINEDLLOVERRIDES="winhttp=n,b" %command%
   ```

   Without it, Proton uses its own winhttp and the fix never loads.
4. Start the game and open the Mods menu. It isn't on the main menu: go to **New Game** first and
   you'll find **Mods** there. Enable **Co-op Achievements**, then press **Apply**. If you leave
   without pressing Apply, the mod stays off. Keep Nightdive's own "System Shock 2: 25th Anniversary
   Remaster" mod enabled: this mod uses its script library.

From a source checkout on Linux, `./install.sh` builds and copies both files for the default Steam library
(`./install.sh /path/to/game` for another location, `./install.sh --uninstall` to remove).

To uninstall by hand, delete the two files and remove the launch option.

Single player is unaffected: the checks the DLL removes only block unlocks in multiplayer, and the
script does nothing outside multiplayer. Cheats still disable achievements as normal.

## Why achievements don't work in co-op

Every unlock goes through one function in `SystemShock2Remastered.exe`. That includes unlocks from the
Squirrel achievement script, from Nightdive's `allobjs` script module and from the engine itself. The
function has two multiplayer locks:

1. When a session starts, the engine stores `IsNetworkGame()` in a flag. The function returns `false`
   straight away while that flag is set.

   ```
   cmp  byte [session_is_networked], 0
   je   continue
   xor  al, al            ; return false
   ```

2. Further down it asks the net manager directly, and only unlocks when the answer is no.

   ```
   call [rax+20h]         ; INetManager::IsNetworkGame (same call as Squirrel Networking.IsMultiplayer)
   test eax, eax
   je   do_unlock
   ```

Nothing is logged or shown when an unlock is refused, which is why it looks like a bug.

Removing the locks isn't enough, because in co-op most triggers run only on the **host**:

| Achievements | Where they fire | With the locks removed and nothing else |
|---|---|---|
| Story triggers (Hard Reboot, Antitoxin, Egg Hunt, Mind Blowing, Join Us, I'm a Lover, Little Rebellion, Backdoor Attack, ...) | a script on mission objects, on the host | host only |
| Career (I want you! etc.) and ending (Captain/Striker/Mastermind) | host | host only |
| Kills (Chop Suey, Stunning, Overkill, Fire and Forget, Right Tool, You Can't See Me) | `allobjs` death handler. It only credits the object named `Player`, which is the local player | other players never get them |
| Strange Bedfellows | same handler: any kill by a charmed monster credits the local player | host only |
| Skill/stat level 6 and Service Pack | upgrade screen, on your own machine | work |
| Archivist | audio log pickup (count reaches 139) | depends on where the pickup runs |

## Logic choices

| Achievement group | Who gets it | How |
|---|---|---|
| Story / progress | **Everyone in the session** | The machine that fires the trigger unlocks it and relays it to every other player. Co-op progress is shared, so the achievement is too. |
| Career choice | **Each player, for their own branch** | The door trigger becomes an event sent to every machine. Each machine reads its own player's Service (Marines/Navy/OSA) and unlocks that one. A player with no branch set yet gets nothing. |
| Ending (Captain/Striker/Mastermind) | **Each player, for their own branch** | Same event mechanism. |
| Deus Ex Machina | **Single player only** | Left alone on purpose. See below. |
| Kills | **The player who made the kill** | A script on every monster works out the killer with Nightdive's rules (the same `CulpableFor` / `CurWeapon` / `Firer` links and the same archetypes). The machine that owns the monster checks the victim-side conditions (robot hit by armor-piercing, frozen, weapon type). It then tells the killer's machine, which checks the killer-side conditions (invisible within the last 200 ms, Fusion Cannon at modification level 2) and unlocks. |
| Strange Bedfellows | **Everyone** | The game doesn't record who charmed the monster, so the charmer can't be credited alone. |
| Archivist | **Everyone** | Each machine checks the shared audio log counter every few seconds. |
| Hacks, psi powers, weapon modification, skill levels | **Whoever's machine fires them** | Left as the game does it. See Known limits. |

### Manual backfill

For a co-op campaign that was already under way before you installed the mod, or anything a player
missed, there is a command. It never runs by itself. During a co-op session, open the console and
type:

```
set mpach_backfill 1
```

Your game then works out which achievements the current state already proves **for your own
player** and unlocks them. A message on screen says how many qualified, and `kexengine.log` lists
them. Each player runs it on their own game. Running it again is harmless: unlocking something you
already have does nothing.

To put it on a key instead, add a line like `bind f9+alt "set mpach_backfill 1"` to `user.bnd` in
the save folder.

Only what the game state proves is granted:

| Source | Achievements |
|---|---|
| Your own character | Career (your Service branch), the 14 "reach level 6" skills and stats, Service Pack (4 OS upgrades) |
| How far the campaign is | Story steps the game can't be progressed without: Welcome aboard (on MedSci 2 or later), Into the guts and Hard Reboot (past Engineering), Antitoxin (on Operations or later), Backdoor attack (on Recreation or later), Primary Data Loop Compromised (on Command or later), Mind Blowing (on the SHODAN level) |
| Campaign counters | I'm a lover (all four rooms visited), Archivist (139 logs) |

Not backfilled, because they leave no trace: kills, hacks, psi powers, weapon modification,
Strange Bedfellows, the optional story ones (Join us?, Little Rebellion, Egg Hunt) and the ending.

The story steps are judged from the deck you are standing on, so run the command as far into the
campaign as you have got. Someone who joins a late-game session and runs it gets the story
achievements up to that point.

The console's `set` command is not a cheat command and does not disable achievements.

### Deus Ex Machina stays single player

"Complete the game from start to finish on Impossible difficulty" still has to be earned in single
player. Co-op has no difficulty choice: it always runs on its own fifth setting ("Multiplayer"),
which is mostly Hard's numbers with Impossible's psi pool, plus respawns. The game's check asks for
Impossible, so it never passes in co-op.

This mod doesn't change that. Deciding what a co-op run would have to look like to count as
Impossible is a judgement call about game balance, and that is out of scope here.

## How it works

**`winhttp.dll`** (`native/mpach.c`): the game loads it in place of the system `winhttp.dll`, and it
passes every winhttp call through to the real one. At startup it:

- changes the `je` of both locks into `jmp`;
- hooks the unlock function's entry so unlock attempts are logged to `mpach.log` next to the exe
  (each achievement and result once per run). A refused unlock also logs the game's lockout flags.

Both locations are found by byte pattern, not fixed address. If a game update changes the code so a
pattern no longer matches exactly once, the DLL patches nothing and says so in `mpach.log`. It only
touches `SystemShock2Remastered.exe`, and it doesn't change any file on disk.

**`mp_achievements.kpf`** (`mod/sq_scripts/mp_achievements.nut`): a Squirrel script that

- wraps `Social.UnlockAchievement`, so every script-side unlock passes through the rules above;
- registers a handler with Nightdive's `PlayerCore` to receive relayed unlocks, kills and events on
  each machine's own player;
- adds one script to the `Monsters` archetype to see kills. It creates no new archetypes, so object
  IDs in existing saves don't shift.

## Known limits

- **The backfill command is untested.** The console's `set` reaching the script is confirmed from
  the game's code, not from a live session.
- **The script has not been run yet.** It was checked by hand against Nightdive's scripts and the
  engine's function tables. A mistake would show as a script error in `kexengine.log` right after
  `mp_achievements.nut 0.0.2 loading`. If that line is missing, the mod isn't enabled: the game's
  `stdout.txt` lists it under "All mods in folder" but not under "Mods to load".
- **With only `winhttp.dll`** (mod not enabled), achievements unlock on whichever machine the game
  fires them. In the first test the career achievement fired on the choosing player's own machine.
- **An extra mod may itself disable achievements.** The engine has a "packages were loaded" lockout.
  The five stock mods don't trip it, but that isn't confirmed for a sixth mod enabled through the
  Mods menu. If it trips, `mpach.log` shows `REFUSED` with `mods-loaded flag=1`.
- **Hacks, psi powers and weapon modification** unlock wherever the game fires them. If co-op runs
  those on the host for another player's action, the host gets the achievement.
- **Career achievements** depend on each player's Service being recorded on their own machine. If it
  isn't, the log says `no Service set` and nothing unlocks.
- **Game updates** can break the byte patterns. The DLL then does nothing until it's updated.
- Only the Steam build has been looked at.

## Testing in co-op

Two logs show what happened:

- `mpach.log` (game folder): unlock attempts seen by the exe, with the result and the calling module.
- `kexengine.log` (`Saved Games/Nightdive Studios/System Shock 2 Remastered/`, inside the Proton
  prefix on Linux): lines starting with `[MPAch]` show this mod's decisions.

Check list for a host and a second player:

1. `mpach.log` says `multiplayer gate patched` and `session lock patched`. `kexengine.log` has
   `[MPAch] ready` and no script error.
2. Earth: each player walks through a different career door → each instance logs
   `unlock SS2R_..._CHOSEN (career event, Service=N)` for its own branch (0 Marines, 1 Navy, 2 OSA).
3. Leave Cryo Recovery B for Medical → everyone gets Welcome aboard, soldier.
4. Second player kills an enemy with the Laser Rapier → their log shows
   `unlock SS2R_CHOP_SUEY (kill relayed from host)`.
5. Second player hacks a turret, uses a psi power or modifies a weapon → `mpach.log` shows which
   machine unlocked it.

Bug reports with both logs attached are welcome.

## Build

```
./build.sh          # needs x86_64-w64-mingw32-gcc and zip; output in dist/
```

Offline self-test. It maps the real exe without running it, applies the patches and checks the
resulting bytes. Works under Wine:

```
x86_64-w64-mingw32-gcc -O1 -o selftest.exe tools/selftest.c
wine selftest.exe 'Z:\path\to\SystemShock2Remastered.exe' 'Z:\path\to\dist\winhttp.dll'
```

## Files

```
native/mpach.c        winhttp proxy, patcher and unlock logger
native/winhttp.def    export list
mod/                  contents of mp_achievements.kpf
tools/selftest.c      offline patcher test
tools/*.py            analysis scripts (capstone, pefile) used to find the code described above
build.sh, install.sh
```

Not affiliated with Nightdive Studios. Use at your own risk.
