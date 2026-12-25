# Custom Difficulty for System Shock 2: 25th Anniversary Remaster

Adds a **Custom Difficulty** screen to the game's own menus, with a slider for each number the
difficulty level controls, tick boxes for **extra autosaves** in any game, and two save rules: **Iron Man** (autosaves only) and **Hardcore**
(Iron Man, and the save is deleted when you die for good).

> **Status: 0.0.4, lightly tested.** The menus have been used in the game on Steam under Proton,
> and co-op was played in two copies of the game on one PC: the lobby setting, the presets, the
> reconstruction tickbox, stay dead, spectating, R with split payment and dead players staying dead
> after a load all worked. Not yet seen: everyone dying and the last save loading, changing deck
> with a dead player, and play between two real machines. Expect bugs. To back out, disable it in
> the Mods menu.
>
> **Iron Man, Hardcore and the extra autosaves (0.0.5-dev5) have barely been played.** They pass the
> offline checks on both builds and a short co-op test with two copies over LAN. Back up your saves
> before trying Hardcore, and don't use 0.0.5-dev4 for co-op Hardcore: when the whole team died it
> could also delete a single-player save.
>
> Built for the **Steam and Epic Games builds of March 2026**; the log says which one it found. The
> Epic build has only been checked offline against its exe, never played. On any other build the
> mod detects the difference, changes nothing and says so in `custom_difficulty.log`.

## Install

1. Download the zip from the [Releases](../../releases) page or from
   [Nexus Mods](https://www.nexusmods.com/systemshock225thanniversaryremaster/mods/27), and extract
   it into the game folder (the one with `SystemShock2Remastered.exe`):

   ```
   winhttp.dll                   -> next to SystemShock2Remastered.exe (the mod loader)
   mods/custom_difficulty.dll    -> the game's mods/ folder
   mods/custom_difficulty.kpf    -> the game's mods/ folder
   ```

   Every zip from 0.0.3 on (Co-op Achievements, Custom Difficulty, Co-op Body Fix) contains the
   same `winhttp.dll`, so let them overwrite each other. A `winhttp.dll` older than 0.0.3 has to be
   replaced, and then Co-op Achievements needs its 0.0.3 or later files too.
2. **Linux / Steam Deck only:** set the Steam launch option

   ```
   WINEDLLOVERRIDES="winhttp=n,b" %command%
   ```
3. Start the game, go to **New Game > Mods**, select **Custom Difficulty** under "Available Mods",
   press **Add**, then press **Apply**. The game reloads on the spot with the mod on.
   Until it is in the "Installed Mods" list, the mod does nothing at all: no menu changes, no
   difficulty changes.
4. You only do this once. The game by itself forgets the Mods menu's list when it closes; the mod
   loader (`winhttp.dll`) restores the list you last applied at every launch.

To turn it off, disable it in the Mods menu. To uninstall, delete `mods/custom_difficulty.dll`,
`mods/custom_difficulty.kpf` (and `mods/custom_difficulty.cfg`). Saves made
with custom difficulty still load without the mod: they play as the standard difficulty they
counted as.

## Using it

- **New Game:** a **Custom Difficulty** button sits above Campaign. The four difficulty tabs work
  as before.
- **Options > Game:** the Difficulty selector is replaced by a **Difficulty** line that shows the
  current name and opens the same screen. You can change the sliders during a single-player game
  (not [Iron Man or Hardcore](#iron-man-and-hardcore), which are fixed when the game starts).
- **Co-op:** the host's lobby for a new session has a **Difficulty** button. See
  [Co-op](#co-op).
- **The screen:** a row of buttons for every standard difficulty, including Multiplayer, and seven
  sliders. Pressing a button moves the sliders to that difficulty's values. Moving a slider away
  makes the difficulty custom. Setting the sliders back to exactly a standard difficulty selects
  that difficulty again. The current name, such as "Hard (Custom)", is shown under the buttons.

| Slider | Easy | Normal | Hard | Impossible | Multiplayer | Range |
|---|---|---|---|---|---|---|
| Upgrade cost (cyber modules) | x0.85 | x1.00 | x1.40 | x1.80 | x1.40 | 0.05 to 3.00 |
| Starting hit points | 45 | 30 | 24 | 7 | 24 | 1 to 300 |
| Hit points per Endurance point | 10 | 5 | 3 | 3 | 3 | 1 to 30 |
| Starting psi points | 10 | 5 | 3 | 1 | 1 | 1 to 100 |
| Psi points per Psi stat point | 16 | 10 | 8 | 5 | 5 | 1 to 50 |
| Loot removed | 0% | 0% | 30% | 75% | 30% | 0 to 100% |
| Replicator prices | x0.85 | x1.00 | x1.25 | x2.00 | x1.25 | 0 (free) to 3.00 |
| Reconstruction costs 10 nanites (tickbox) | no | yes | yes | yes | no | yes or no |

Reconstruction cost is what a Quantum Bio-Reconstruction machine charges when you die on a deck
where you have activated it. The game only knows free or 10 nanites. In single player, dying
without the nanites (or without an active machine) ends the game. In co-op you respawn elsewhere on
the level instead, or, with [Stay dead until revived](#stay-dead-until-revived), you spectate.

The first five can't be 0 because the game reads 0 there as "not set" and falls back to a default.

These seven numbers are everything in the game's difficulty table. The values shown are read from
the game, so a mod that changes the table changes the presets too.

## Extra autosaves

The game itself only autosaves at one moment: when you travel to another map (a deck, or another
part of a deck). That can be an hour or more apart. Four tick boxes under **Extra Autosaves** in
the Custom Difficulty screen add more:

- **After a fight:** the first quiet moment after an enemy attacked you, whether or not it hurt you.
- **When an objective changes** (a new one, or one completed).
- **When you pick up or use something.** The most frequent one while looting.
- **When you spend nanites or cyber modules:** buying, hacking, repairing, modifying and upgrading.

They work in normal games too. **Normal games and Iron Man / Hardcore games have separate ticks:**
none ticked at first for normal games, which is the stock game, and all ticked at first for Iron Man
and Hardcore. The boxes shown belong to the kind of game chosen under **Saving** or being played. They can be
changed at any time, also in the middle of a game, under **Options > Game > Extra Autosaves** (in
co-op only the host has that entry), and are kept in `mods/custom_difficulty.cfg`, not in the save.

An extra autosave only happens while you are alive, out of a fight and past the two training maps,
and never less than 30 seconds after the previous save. "Out of a fight" means that for 10 seconds
no enemy has been attacking you (the game's own record of what each creature, robot and turret is
attacking; in co-op, attacking any player) and you have not lost health, which also covers
radiation, toxins and falls. There is no timer.

In a normal game they go to the usual Auto Save slot, which each autosave overwrites; your own saves
are not touched. In co-op only the host's game saves, so the host's ticks and inventory count.

## Iron Man and Hardcore

Under **Saving** in the Custom Difficulty screen. Chosen for a new game (in co-op: by the host in
the lobby) and fixed for that whole game: once it is running, the screen only shows the choice.

- **Iron Man.** You cannot save. The Save Game entry and the quick save hint are gone from the
  pause menu, and the quick save key, the gamepad shortcut and the console's save commands are
  refused with a message. The game keeps **one autosave** for you. In single player it has a slot of
  its own: the first empty numbered slot when the game's first save is made, and that same slot
  from then on. The stock Auto Save and Quick Save slots are left alone. In the Load menu the
  save reads like "Medical (Iron Man)" or "Medical (Hardcore)".
- **Hardcore.** Iron Man, and that autosave is **deleted when you die for good**: in single player,
  when you die without being reconstructed (no active machine on the deck, or not enough nanites).
  Dying and being reconstructed changes nothing.
- **The name** gets the rule added: "Easy (Custom) (Hardcore)", "Normal (Iron Man)".

**When the autosave is made.** When you travel to another map, as in the stock game; at the moments
ticked under [Extra autosaves](#extra-autosaves) (all of them unless you change it); and when you
choose End Game in the pause menu, which reads **Save and End Game** in these games. Not when you
are dead.

Closing the game any other way (Alt+F4, a crash) loses what happened since the last autosave,
which is little with every box ticked, and everything since the last deck with none.

**Things to know**

- Each single-player Iron Man game has its own numbered slot, so several can exist side by side
  and a normal game never overwrites one. If all 15 numbered slots are taken, the game falls back
  to the shared Auto Save slot (the log says so). Co-op keeps using the session's autosave file.
- Loading is not restricted. Loading the autosave takes you back to it, as in the stock game. The quick
  load key loads the game's own save (single player).
- Hardcore, single player: loading a save or ending the game from the pause menu while you are
  dying with no reconstruction coming deletes the save first, the same as waiting for the death to
  finish.
- Hardcore deletes only the save slot the game was loaded from or last saved to. A new Hardcore
  game that dies before its first autosave deletes nothing.
- Killing the game's process in the seconds between dying and the game ending keeps the save. The
  mod does not try to stop that.
- A save made in Iron Man or Hardcore stays that way for as long as this mod is installed and in
  the Mods menu's list. Without the mod the game does not know the rule.

**Co-op.** Only the host's game saves, so the rule is the host's: the session keeps its one
autosave (when the team travels, at the moments the host ticked, when the host ends the game). Hardcore needs a death that is final, so it turns on
[Stay dead until revived](#stay-dead-until-revived); when the whole team is dead, the host's mod
deletes every save of the session and the game ends for everyone instead of loading the last save.

## What a custom difficulty counts as

A custom difficulty counts as the **hardest standard difficulty whose every setting it meets or
exceeds**, and is named after it:

- Normal's values everywhere, but one slider at Easy's value: **Easy (Custom)**. It doesn't meet
  all of Normal's minimums.
- Impossible's values, or harder, on every slider: **Impossible (Custom)**.
- Easier than Easy on any slider: plain **Custom**. The game treats it as Easy, its lowest level.
- Exactly a standard difficulty: that difficulty, with no "(Custom)".
- Exactly the co-op values, in single player: **Easy (Multiplayer)**. They match Hard except that
  reconstruction is free, which only Easy allows.

"Counts as" is not only a label. The game's own difficulty setting is set to that level, so
everything else that depends on difficulty follows it:

- **Achievements.** Deus Ex Machina (finish on Impossible) needs the game to have been on
  Impossible from start to finish. Impossible (Custom) qualifies. Dropping any slider below
  Impossible's value lowers the level, and the game then marks the run as "difficulty changed", as
  it does when you lower the difficulty in the stock Options menu.
- **Level contents.** Objects that only exist on some difficulties follow the level it counts as.
  Settings easier than Easy use Easy's.

## How settings are stored

- **In each save.** The values are stored in the campaign, so loading a save restores the settings
  it was played with, and different saves can use different settings.
- **For new games.** The last settings you chose are also written to `mods/custom_difficulty.cfg`,
  so the New Game menu starts where you left it.

## Co-op

- **Who sets it:** the host, in the lobby of a new session, with the Difficulty button next to
  Session Name. It starts on the game's Multiplayer preset every time the game is launched.
- **Lobby label:** the host sees "Difficulty: <name>" above the button. Joining players do not see
  it yet (TODO: it needs the host's choice sent to them before the game starts).
- **When it applies:** when the host starts the game.
- **Changing it during the game:** the host only, under Options > Game > Difficulty in the pause
  menu. The change goes to every player within a second or two, everyone is told on screen, and it
  is kept in the session's next save. Joined players see the difficulty there but can't change it.
  Upgrade, replicator and reconstruction prices follow at once; hit points and psi the next time
  the game works them out (an upgrade, for example); loot already placed stays. "Stay dead until
  revived" can't be switched while a player is dead or in a Hardcore game, and Iron Man and Hardcore
  can't be changed at all. Tested with two copies over LAN, not over the internet.
  Before the ship each player plays the opening alone: the page is only there once the players are together.
- **Saved games:** the settings are stored in the co-op save. Loading that save uses them again;
  the lobby for a loaded session has no Difficulty button because nothing is chosen there.
- **Every player needs the mod.** The host's values are sent to the other players through the
  game's own synchronisation of campaign variables, and each player's copy of the mod applies
  them. A player without the mod plays with the stock Multiplayer values for their own character.
- **Naming:** in co-op the game's difficulty setting stays "Multiplayer" whatever the sliders say,
  so the name shown there is only a description.
- **Deus Ex Machina:** a new co-op session started on Impossible or Impossible (Custom), with
  "Stay dead until revived", is recorded in the campaign as counting as Impossible. With the
  [Co-op Achievements](README.md#co-op-achievements) mod, every player then gets Deus Ex Machina at
  the ending. If the host goes below Impossible during the game, the session stops counting, for
  good. Untested: it needs a co-op run to the end.

### Stay dead until revived

A second co-op setting in the host's Difficulty screen, under "Death Without an Active
Reconstruction Machine". It follows the presets: Multiplayer selects "Respawn on the level" (the
stock behaviour), and Easy, Normal, Hard and Impossible select "Stay dead until revived", the
closest co-op has to single player's game over. It counts for the name too: with respawning on,
anything other than the exact Multiplayer preset is plain "Custom". With **Stay dead until
revived**:

- Dying on a deck whose machine is active (and being able to pay, if it costs) rebuilds you as
  usual.
- Otherwise you stay dead and watch a living teammate from behind. Moving the mouse turns the
  view around them, **left click** (or Space) switches to the next teammate and **right click**
  to the previous one. Their health, psi, nanites and ammo are shown.
- When a teammate activates the deck's machine, dead players are rebuilt there, each paying their
  own cost.
- A dead player who can't pay can press **R** to be rebuilt with help from the teammate they are
  watching: the dead player pays what they have and the teammate pays only the rest (with 9
  nanites, the teammate pays 1).
- When the team moves to another deck, dead players are rebuilt there if that deck's machine is
  already active (paying as above), and keep spectating if it isn't.
- When nobody is alive, the host's game loads the session's newest save (autosave, quicksave or
  numbered, whichever was written last) and everyone continues from there. If no save can be
  loaded, the game ends for everyone.
- A player who was dead when the game was saved is still dead after loading it.
- Way out if something goes wrong: the host types `set cd_revive 1` in the console to respawn
  every dead player.

This needs the mod on every player's machine, enabled in the Mods menu. A
player whose script part isn't running respawns on the level as in the stock game.

How it works: the DLL hooks the native player script's `FinishDying` and holds it back; the script
(`custom_difficulty/mod/sq_scripts/custom_difficulty.nut`) attaches the camera to a teammate, tracks
who is dead through player-to-player messages, and tells the DLL when to let the respawn through.
The two talk through `Quest.Get("CDX_...")`, which the DLL answers locally.


## Not included yet
- **Respawning.** A setting to respawn without an active reconstruction machine, as in co-op, is
  planned. Until then death works as it does in single player.

## Known limits

- **Hit and psi point maximums update late.** After moving those sliders during a game, the new
  maximum appears the next time the game recalculates your stats, for example after an upgrade or a
  level change.
- **Loot removal applies when loot is generated.** The slider is the chance that each randomly
  generated loot item is left out. Changing it doesn't affect loot the game has already generated.
- **English only.** The new menu text is not translated.
- **Gamepad navigation of the new screen is untested.**
- **It may count as a loaded mod for achievements.** It is enabled through the Mods menu, and it
  isn't confirmed whether the game's "packages were loaded" lockout counts it. See the
  [README](README.md#known-limits).

## How it works

`mods/custom_difficulty.dll` (`native/custom_difficulty.c`) is loaded by the
[mod loader](README.md#mod-loader). It changes nothing on disk except its own `.cfg` and `.log`.

- **Difficulty table.** The game keeps the seven numbers in one table and reads it in ten places.
  Those ten reads are pointed at a copy inside the mod. The game always reads its "Difficulty"
  setting just before using the table; the mod hooks that read and refreshes its copy first, with
  the save's custom values or, when the save has none, with the game's own table.
- **Iron Man and Hardcore.** Every save the game writes goes through one function. The mod hooks
  it and, in an Iron Man game, lets only the autosave through; in single player it sends that save to the game's own
  numbered slot and adds the rule to its description. An extra autosave sets the
  same flag the game sets after a map change, so the game makes the save itself on its next frame.
  The pause menu's End Game is pointed at a function that saves first. The rule is the campaign
  variable `CDiffIron` (1 Iron Man, 2 Hardcore), written when the game starts. Hardcore deletes
  the game's `save-<n>.sav` (co-op: `mpses<n>-*.sav`) in the game's save folder.
- **Menus.** The menus are RmlUi pages bound to a fixed list of variables in the exe. The mod hooks
  the function that registers those variables and adds its own, then hooks the menu file loader to
  supply the Custom Difficulty page and to add the links to the New Game and Options pages as they
  are loaded. If a game update changes those two pages so the edits no longer fit, they are left
  as they are.

`custom_difficulty.log` next to the exe records what the mod did.

## Test

```
x86_64-w64-mingw32-gcc -O1 -o cdtest.exe tools/cdtest.c
wine cdtest.exe 'Z:\path\to\SystemShock2Remastered.exe' 'Z:\path\to\dist\mods\custom_difficulty.dll' \
     new_game.rml options.rml multi_create_lobby.rml sim.rml outdir
```

The four `.rml` files come from the `menu` folder inside the game's `base.kpf` (a zip).

Not affiliated with Nightdive Studios. Use at your own risk.
