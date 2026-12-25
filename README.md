# Co-op mods for System Shock 2: 25th Anniversary Remaster

Three separate mods for the Remaster's co-op, each with its own download:

| Mod | What it does | Nexus Mods |
|---|---|---|
| [**Co-op Achievements**](#co-op-achievements) | The Remaster never unlocks achievements during a multiplayer game. This mod makes them work in co-op and decides which players get each one. | [mods/26](https://www.nexusmods.com/systemshock225thanniversaryremaster/mods/26) |
| [**Custom Difficulty**](#custom-difficulty) | A Custom Difficulty screen in the game's own menus, with a slider for every number the difficulty controls. In co-op the host sets it in the lobby, and it adds **Stay dead until revived**: dead players spectate their team until a teammate gets them rebuilt. | [mods/27](https://www.nexusmods.com/systemshock225thanniversaryremaster/mods/27) |
| [**Co-op Body Fix**](#co-op-body-fix) | Fixes a co-op bug: after loading a save, the bodies of enemies that were already dead are missing for every player except the host, so nothing on them can be looted. | [mods/28](https://www.nexusmods.com/systemshock225thanniversaryremaster/mods/28) |

Use any one of them, or any combination. They share one small [mod loader](#mod-loader).

> **Status: 0.0.4, lightly tested.** Tested in two copies of the game on one PC (Steam, Proton,
> March 2026 build), never between two real machines. What has been seen working is listed under
> each mod. Expect bugs.

## Install

Download the zips from the [Releases](../../releases) page, or from Nexus Mods:
[Co-op Achievements](https://www.nexusmods.com/systemshock225thanniversaryremaster/mods/26),
[Custom Difficulty](https://www.nexusmods.com/systemshock225thanniversaryremaster/mods/27) and
[Co-op Body Fix](https://www.nexusmods.com/systemshock225thanniversaryremaster/mods/28).
Every player in a co-op session needs the same mods.

1. Extract each zip into the game folder (the one with `SystemShock2Remastered.exe`). The zips
   mirror the game's layout:

   ```
   winhttp.dll                  -> next to SystemShock2Remastered.exe (the mod loader, in every zip)
   mods/mp_achievements.dll     -> Co-op Achievements
   mods/mp_achievements.kpf
   mods/custom_difficulty.dll   -> Custom Difficulty
   mods/custom_difficulty.kpf
   mods/coop_body_fix.kpf       -> Co-op Body Fix
   ```

   **Every zip contains the same `winhttp.dll`.** When a second zip asks to overwrite it, say yes:
   the zips can be extracted in any order and overwrite each other's copy. If your versions differ,
   keep the newest. Nothing of the game's is overwritten: it ships none of these files.
2. **Linux / Steam Deck only:** set the Steam launch option

   ```
   WINEDLLOVERRIDES="winhttp=n,b" %command%
   ```

   Without it, Proton uses its own winhttp and the mods' DLLs never load. (Co-op Body Fix has no DLL
   and works without it.)
3. Start the game and open the Mods menu. It isn't on the main menu: go to **New Game** first and
   you'll find **Mods** there. Select each mod you want under "Available Mods" and press **Add**
   so it moves up to "Installed Mods", then press **Apply**. The game reloads on the spot and the
   mods are on; no restart is needed. Keep Nightdive's own "System Shock 2: 25th Anniversary
   Remaster" mod in the list: all three use its script library.
4. You only do step 3 once. By itself the game forgets the Mods menu's list when it closes (each
   launch starts with only Nightdive's own mods). The mod loader (`winhttp.dll`) makes it stick:
   at every launch it restores the list you last applied, for our mods and any others. If the
   loader isn't running (Linux without the launch option from step 2), repeat step 3 each launch.

**A mod that isn't in the "Installed Mods" list does nothing at all**, even with its files in the
folder. The DLLs ask the game for its current mod list whenever they are about to do something, so
they switch on and off together with the Mods menu. The mods work in any position in the list.

From a source checkout on Linux, `./install.sh` builds and copies the loader and all three mods for
the default Steam library (`./install.sh /path/to/game` for another location, `./install.sh
--uninstall` to remove). You still enable them in the Mods menu.

To uninstall a mod, disable it in the Mods menu or delete its files. Delete `winhttp.dll` and the
launch option only when no mod with a DLL is left.

Single player is unaffected by Co-op Achievements and Co-op Body Fix, which do nothing outside
multiplayer. Custom Difficulty works in single player too.

## Co-op Achievements

Status: in a live session the native part patched the game and the first achievements unlocked for
host and client. "Co-op Achievements" was not enabled in the Mods menu on the machine whose logs
were checked, so the script part, including the backfill command, has not been exercised yet. See
[Known limits](#known-limits) and [Testing](#testing-in-co-op).

Cheats still disable achievements as normal.

### Why achievements don't work in co-op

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

### Logic choices

| Achievement group | Who gets it | How |
|---|---|---|
| Story / progress | **Everyone in the session** | The machine that fires the trigger unlocks it and relays it to every other player. Co-op progress is shared, so the achievement is too. |
| Career choice | **Each player, for their own branch** | The door trigger becomes an event sent to every machine. Each machine reads its own player's Service (Marines/Navy/OSA) and unlocks that one. A player with no branch set yet gets nothing. |
| Ending (Captain/Striker/Mastermind) | **Each player, for their own branch** | Same event mechanism. |
| Deus Ex Machina | **Everyone, if the session counts as Impossible** | Needs Custom Difficulty. See below. |
| Kills | **The player who made the kill** | A script on every monster works out the killer with Nightdive's rules (the same `CulpableFor` / `CurWeapon` / `Firer` links and the same archetypes). The machine that owns the monster checks the victim-side conditions (robot hit by armor-piercing, frozen, weapon type). It then tells the killer's machine, which checks the killer-side conditions (invisible within the last 200 ms, Fusion Cannon at modification level 2) and unlocks. |
| Strange Bedfellows | **Everyone** | The game doesn't record who charmed the monster, so the charmer can't be credited alone. |
| Archivist | **Everyone** | Each machine checks the shared audio log counter every few seconds. |
| Hacks, psi powers, weapon modification, skill levels | **Whoever's machine fires them** | Left as the game does it. See Known limits. |

#### Manual backfill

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

#### Deus Ex Machina in co-op

"Complete the game from start to finish on Impossible difficulty" can't be earned in stock co-op.
Co-op always runs on its own fifth difficulty setting ("Multiplayer"), which is mostly Hard's
numbers with Impossible's psi pool, plus respawns. The game's check asks for Impossible, so it
never passes.

With [Custom Difficulty](#custom-difficulty) the host can start a new co-op session on
**Impossible** or **Impossible (Custom)**. In co-op that also needs **Stay dead until revived**:
respawning on the level is easier than any standard difficulty allows, so it makes the setting
plain "Custom". Custom Difficulty then records in the campaign that the session counts as
Impossible. The settings can't change during a co-op game, so that covers the run from start to
finish. When the ending fires, this mod gives Deus Ex Machina to every player in the session.

Without Custom Difficulty, or in a session that was started on anything easier (including sessions
started before Custom Difficulty 0.0.3), it stays single player only. Untested: it needs a co-op
run to the end.

### How it works

**`mods/mp_achievements.dll`** (`native/mp_achievements.c`): loaded by the [mod loader](#mod-loader)
when the game starts. If "Co-op Achievements" is enabled in the Mods menu, it:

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

### Known limits

- **The backfill command is untested.** The console's `set` reaching the script is confirmed from
  the game's code, not from a live session.
- **The script part is only lightly tested.** It loads and registers in a live co-op session
  (`kexengine.log` shows `mp_achievements.nut 0.0.4 loading` and then `[MPAch] ready`). If those
  lines are missing, the mod isn't enabled: the game's `stdout.txt` lists it under "All mods in
  folder" but not under "Mods to load".
- **Not enabled in the Mods menu:** the DLL does nothing at all, so achievements stay off in co-op as
  in the stock game. It follows the game's live mod list, so it switches on when you press Apply.
- **An extra mod may itself disable achievements.** The engine has a "packages were loaded" lockout.
  The five stock mods don't trip it, but that isn't confirmed for a sixth mod enabled through the
  Mods menu, which includes this mod's own script part, Custom Difficulty and Co-op Body Fix. If it
  trips, `mpach.log` shows `REFUSED` with `mods-loaded flag=1`.
- **Deus Ex Machina in co-op is untested.** See [above](#deus-ex-machina-in-co-op).
- **Hacks, psi powers and weapon modification** unlock wherever the game fires them. If co-op runs
  those on the host for another player's action, the host gets the achievement.
- **Career achievements** depend on each player's Service being recorded on their own machine. If it
  isn't, the log says `no Service set` and nothing unlocks.
- **Game updates** can break the byte patterns. The DLL then does nothing until it's updated.
- Only the Steam build has been played. The Epic Games exe was checked offline: both patches
  apply to it, but unlocking through Epic's achievement system has not been tried.

### Testing in co-op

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

## Custom Difficulty

Full description: [CUSTOM_DIFFICULTY.md](CUSTOM_DIFFICULTY.md).

- **New Game** gets a **Custom Difficulty** button, and **Options > Game** a Difficulty line, both
  opening a screen with the standard difficulties as presets and seven sliders: upgrade cost,
  starting hit points, hit points per Endurance, starting psi, psi per Psi stat, loot removed and
  replicator prices, plus whether reconstruction costs 10 nanites.
- A custom setting **counts as** the hardest standard difficulty whose every value it meets, so
  achievements and level contents follow that level. Impossible (Custom) still qualifies for Deus Ex
  Machina, in co-op too when Co-op Achievements is installed (see
  [Deus Ex Machina in co-op](#deus-ex-machina-in-co-op)).
- **Extra autosaves** (0.0.5-dev5, barely played): tick boxes for an autosave after a fight, when an
  objective changes, when you pick up or use something, and when you spend nanites or cyber modules. For normal games too.
- **Iron Man and Hardcore** (0.0.5-dev5, barely played): Iron Man removes saving and keeps one
  autosave (on map changes, at the ticked moments, and when you end the game); Hardcore also deletes that save when you die for good. The name shows it, for example
  "Easy (Custom) (Hardcore)".
- **Co-op:** the host sets the difficulty in the lobby of a new session, and can change it during
  the game under Options > Game (0.0.5-dev5, tested over LAN). It is stored in the save, so a loaded
  session keeps it.
- **Stay dead until revived** (co-op): a player who dies without an active reconstruction machine,
  or without the nanites, stays dead and watches a teammate in third person, with their health,
  psi, nanites and ammo shown. They are rebuilt when a teammate activates the deck's machine, or
  with **R**, which takes the rest of the cost from the teammate they are watching. When everyone
  is dead, the host's game loads the session's newest save.

Seen working in a two-copy co-op session: the lobby setting, presets, the tickbox, stay dead,
spectating and switching players, R with split payment, and dead players staying dead after loading
a save. Not yet seen: everyone dying and the last save loading, and changing deck with a dead player.

## Co-op Body Fix

The bug, in the stock game: after a co-op save is loaded, every enemy that was already dead is
missing on every machine except the host's. On a joining player's machine the body starts out
right, lying where the save has it. A fraction of a second later the game starts it up again as if
it were alive: it gets its standing animation, loses its place and ends up at the origin of the
map, where nobody can see or loot it. The host's game is unaffected, so only joining players miss
the loot. Enemies killed after the load are fine.

The game only does this to dead enemies that still have physics on the joining machine. On the
first frames after every load, the mod takes the physics away from each dead enemy that is a copy
of the host's. The body then stays exactly as saved. Nothing is sent over the network or stored in
the save, the host's own objects are never touched, and it does nothing in single player.

Script only: `mods/coop_body_fix.kpf` (`body_fix/mod/sq_scripts/coop_body_fix.nut`). Only joining
players need it, but it is harmless for the host, so everyone can keep it on. Its log lines in
`kexengine.log` start with `[BodyFix]`.

Seen working: the bodies reappeared in place and lying down on the joiner after loading. Nightdive's
own scripts contain a workaround for the same bodies, dated June 2025 and switched off, that would
replace each one with a loot box instead.

## Mod loader

**`winhttp.dll`** (`native/loader.c`): the game imports the system library `winhttp.dll`, and Windows
looks for it in the game folder first. The loader takes that place, passes every winhttp call
through to the real one, and loads every `*.dll` it finds in the game's `mods` folder. The game
itself ignores DLLs there: it only looks at `.kpf` and `.zip` files.

The loader changes nothing in the game by itself and only loads mods into
`SystemShock2Remastered.exe`. It writes what it loaded to `modloader.log` next to the exe. Each mod
DLL then checks whether its mod is enabled in the Mods menu and does nothing if it isn't.

All three release zips carry the same loader, so extracting one over another is safe.

## Build

```
./build.sh          # needs x86_64-w64-mingw32-gcc and zip; output in dist/
```

Offline self-test. It maps the real exe without running it, applies the patches and checks the
resulting bytes. Works under Wine:

```
x86_64-w64-mingw32-gcc -O1 -o selftest.exe tools/selftest.c
wine selftest.exe 'Z:\path\to\SystemShock2Remastered.exe' 'Z:\path\to\dist\winhttp.dll' \
     'Z:\path\to\dist\mods\mp_achievements.dll'
```

## Files

```
native/loader.c              winhttp.dll: winhttp proxy that loads mods/*.dll
native/winhttp.def           its export list
native/common.h              logging, pattern scanning and hooking shared by the mods
native/mp_achievements.c     co-op achievements: patcher and unlock logger
mod/                         contents of mp_achievements.kpf
native/custom_difficulty.c   custom difficulty (see CUSTOM_DIFFICULTY.md)
native/cd_builds.h           its address tables for the Steam and Epic builds (written by tools/gen_builds.py)
custom_difficulty/           its menu page (built into the DLL) and mod/ = custom_difficulty.kpf
body_fix/mod/                contents of coop_body_fix.kpf
tools/selftest.c             offline test of the loader and the co-op patcher
tools/cdtest.c               offline test of custom difficulty
tools/*.py                   analysis scripts (capstone, pefile) used to find the code described above
build.sh, install.sh
```

Not affiliated with Nightdive Studios. Use at your own risk.
