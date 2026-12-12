# Encore: boss rematches for Going Commando

An OpenRAC script mod for Ratchet & Clank: Going Commando (NTSC-U, PAL and NTSC-U v2.00) that
lets you fight a boss again after you've beaten him. Pick a planet, or every planet, in the mod's
settings. Each time you land there, the boss is waiting for you again.

It's a script mod, so there's nothing to build. The same folder runs on Windows, Linux, macOS and
Android.

## Install

1. In the OpenRAC launcher, open **Mods**, then **Add a mod**, and choose `encore-0.2.0.zip`.
2. Set **Rematch** to the planet you want, or leave it on **Every boss the mod knows**.
3. Play. Fly to the planet and the boss is back.

## Which bosses work

| Planet | Boss | How the game remembers the win | Status |
|---|---|---|---|
| Snivelak | Thug Leader's second mech | story byte 0x83 (2 = beaten) | **Built in**, proven by OpenRAC |
| Oozla | Swamp Monster I and II | an object group's "done" bit | Learned automatically (class 2701/2702/2644) |
| Endako | Thug Leader's boss | an object group's "done" bit | Learned automatically (class 3210), or with the Learn key |
| Damosel Orbit | Mothership | not yet read | Learned automatically (class 3967) |
| Siberius | The thief | an object group's "done" bit | Learn key |
| Dobbo | Thug Leader's first mech | not yet read | Learn key |
| Yeedil | Protopet | not yet read | Learn key |

Every boss except Snivelak's remembers the win in an object group. The group's number comes from the
level's data on the disc, not from the code, so it can't be read from the decompilation. The mod has
to see each of those bosses beaten once. After that you can share the recipe (see below).

You can already replay the arena bosses (Chainblade, B2 Brawler, Megapede and others) from the
arena's own menu, so the mod leaves them alone.

### Learning a boss

- **Automatically**: as each planet loads, the mod notes the game's progress flags. When a boss it
  recognises on that planet dies, it waits 15 seconds for the victory scene. Then it saves what
  changed as that planet's recipe. The log says `Oozla: boss beaten: learned 3 flags`.
- **By hand**: for any other boss, press **F9** (rebindable), or on a controller hold **L2 + R2 and
  press Select**, right after the win. The mod keeps what changed since you landed. It looks again
  as you leave the planet, to catch flags set by the last scenes.

To learn a boss you've already beaten, load an older save from before the fight, or start a
challenge-mode game.

### Shipping a mod with every boss known

Recipes are kept in the **Learned bosses** setting as one line of text, for example
`1:s40=00,g3=00,n21;16:s83=00`. To build them into the mod so nobody has to learn anything, paste
that line into `BUILTIN_TEXT` near the top of `main.luau`, separating it from what's already there
with `;`. Then bump the version and zip the folder again. Clear the setting to forget what was
learned.

## How it works

A boss stays gone because the game records the win in three places. The mod puts his entries back
to their values from before the fight, as the level starts loading and before any moby reads them:

- **the story bytes**: save chunk 5, `g_game_flag_table`, 0x1395B8 on NTSC-U and 0x139638 on PAL
- **the level's object-group states**: chunk 3004, 16 bytes per level, bit 7 = group done
- **the level's moby counts**: chunk 3005, one nibble per moby uid, raised when the moby is done

Reloading after a death on the same planet doesn't reset the boss. Only a fresh landing does.

## Things to know

- A rematch may replay the boss's intro scene. A reward that's given at the win (bolts, a planet
  on the map) can be given again. Items you already own aren't given twice by the game.
- A recipe learned by hand also restores the enemies and crates you cleared on that visit. They
  come back next landing, the same as when you first arrive.
- If a boss doesn't come back, turn on **Detailed log**, land on the planet and beat him with the
  mod on. Send the log lines starting with `encore` so the flag can be added to the built-in table.

## Testing

`tests/` runs the mod against a mock of OpenRAC's script API, with a fake game memory. It covers the
Snivelak reset, automatic and by-hand learning, the controller combo, reloads after a death,
Rematch off, a single planet, and a big enemy on another planet being ignored, on NTSC-U and
PAL addresses (`DISC=pal node tests/run.mjs ... tests/scenario_pal.luau`). It needs Node.js and the `luau-web`
package:

```sh
npm install luau-web@1.5.1
node tests/run.mjs tests/harness.luau main.luau tests/scenario.luau
```

It hasn't been tested in the real game yet.

## Sources

The addresses and flags come from OpenRAC's own reverse engineering:
`launcher/docs/RAC2_SAVE_FORMAT.md` and `launcher/core/src/rac2_flags/`, the item randomizer's
`src/rac2/discs2.h`, the PAL and v2.00 `release_names.json`, and rac2-decomp's
`include/moby_classes.h` and `config/names.tsv`.

License: GPL-3.0-or-later.
