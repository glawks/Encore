# Encore: boss rematches for Going Commando and Up Your Arsenal

Encore is an OpenRAC mod for Ratchet & Clank: Going Commando (NTSC-U, PAL and NTSC-U v2.00) and
Ratchet & Clank: Up Your Arsenal (NTSC-U and PAL) that lets you fight bosses you've already beaten, as often as you like. Press **`**, open the **Encore**
tab, choose **Rematch boss now**, and the planet reloads with its boss waiting, with Ratchet dropped
just before the fight where a start spot is known.

## Boss status

### Going Commando

| Planet | Boss | Status | Notes |
|---|---|---|---|
| Oozla | Swamp Monster I | **Works** (tested in game) | Built in, starts just before the fight; rematch prompt by the arena |
| Oozla | Swamp Monster II | **Works** (tested in game) | Built in. Pick him with *Next boss on this planet*. Starts inside the pipe past the Box Breaker door; the door and his Box Breaker are handled even if you own it; rematch prompt built in |
| Endako | Endako boss | **Works** (tested in game) | Built in, starts just before the fight |
| Snivelak | Thug Leader's mech | **Works** (tested in game) | Built in, starts just before the fight |
| Siberius | Thief | **Works** (tested in game, 0.5.3) | Built in. Comes back even on a save past Siberius; Tabora leaves the ship's map during the fight and returns when she is beaten or you leave. Rematch start built in at the end of the chase, just before the arena (312.71, 746.74, 210.00) |
| Maktar, Joba | Arena fights | Not covered | Use the arenas themselves |
| Dobbo, Damosel Orbit | Giant Clank fights | Not covered | Repeatable in the game anyway |
| Yeedil | Protopet | Not covered | |

### Up Your Arsenal (0.6.0)

**None of these has been tried in the real game yet.** They follow the decompiled code of each fight.

| Planet | Boss | What brings the boss back |
|---|---|---|
| Florana | Qwark, on the Path of Death | Story bytes 05 to 07, both halves' groups and kill counts |
| Daxx | The gunship | Its group and kill count |
| Tyhrranosis | Momma Tyhrranoid | Story bytes 3c and 3d, kill count, the group her variables name |
| Kerwan | Giant Klunk | Story byte 28, his and the fight controller's groups |
| Obani Draco | Courtney Gears | Story bytes 2d and d5, her and the fight controller's groups |
| Holostar | The boss of Clank's film | Story bytes 32 and c2, both halves' groups. Use *Rematch boss now* on Ratchet's part: it goes to Clank's |
| Final fight | Dr. Nefarious, then the Biobliterator | Story byte 2f, both bosses' groups and kill counts |

- No rematch starts or points are built in: you land at the ship. Set them with the menu rows below.
- A rematch borrows from your save: the flags it puts back are given back when you leave the planet,
  or 15 seconds after you win. If you save (or the game autosaves) during the fight and quit, that
  save has the boss unbeaten until you beat him again.
- Annihilation Nation and the Vid-Comics are not covered: the game lets you repeat them.

Other bosses Encore doesn't know yet can be learned: beat one with Encore running (or choose
*Learn the boss just beaten*), and the recipe is saved in the `learned` setting. Share that line
to get it built in.

## Install

Paste this repository's link in OpenRAC's launcher (Mods tab), or take `encore-<version>.zip` from
the latest release and add it in the launcher. It needs a current OpenRAC (Encore is built against
mod SDK 1.42).

## Using it

Everything is in OpenRAC's menu: press **`**, open the **Encore** tab.

- **Rematch boss now** reloads the planet you're on, the same as flying back to it, and the boss is
  there again. It runs when you close the menu.
- **Next boss on this planet**: on a planet with more than one boss (Oozla: Swamp Monster I and
  II), picks which one the rematch rows and the rematch start are for. Each boss has his own reset
  and start spot; a notice says which is chosen. Saved recipes for a planet's second boss are
  written `1.2:...`.
- **Quick rematch (no reload, test)**: experimental. The same reset, but the planet is made again in place the
  way the game does after Ratchet dies (no flight in, no loading level), then he goes to the
  rematch start. Only while playing, not in a scene or on a ride. He respawns at the last
  checkpoint if no start is set. Experimental: if the game doesn't restart within 5 seconds,
  Encore drops it and says so. If the boss still isn't there after the restart (something the
  landing set keeps him out), Encore reloads the planet at once instead, and says so.
  The restart in place makes the level from what the game noted when you landed, so Encore
  updates that note for the boss as well (a boss already beaten when you landed stayed away in
  0.5.19 and before).
- **Set rematch start here**: stand just outside a boss's arena, on solid ground, and choose it.
  From then on, Rematch boss now on that planet puts Ratchet on that spot once the planet has
  reloaded and the landing has settled (about half a second). Going Commando's OpenRAC has no
  "place the hero" call yet, so Encore moves him the way a teleport does (no invulnerability).
  One spot per planet; setting it again moves it. It is saved in the `learned` setting as
  `p<x>/<y>/<z>/<yaw>`, so it can be shared and baked into the built-in recipes too. Pick a spot
  before the arena, not inside it: some fights only start when you walk in.
- **Clear rematch start** goes back to the planet's normal landing spot.
- **Set rematch point here (prompt)** marks a spot, like a vendor: once that boss is beaten, standing
  there shows *Press Square to fight him again* in Oxanium (Square, X or your bound key, as
  OpenRAC sees your controller), and pressing it starts the fast refight (Quick rematch) for him. A
  yellow glow marks the spot while he is beaten. The prompt only
  shows while he is beaten **in the save you are playing**: Encore reads it from the game (the
  boss's own object group, or Snivelak's story flag), or it saw him die since you landed. A boss
  whose group Encore doesn't know yet (Endako's) learns it the first time he dies (the *Boss
  groups* setting). **Clear rematch point** removes it. Saved as `r<x>/<y>/<z>` in the
  boss's recipe.
- **Learn the boss just beaten**: choose it right after beating a boss the mod doesn't know yet.
- **Log story flags and bosses here** writes the story flags that are set, this planet's object groups and its boss mobys to the log, to find what keeps a boss away.

Players don't need any setting. In the launcher, everything is under **Dev settings** and is
ignored unless **Enable dev options** is on (it is off by default): **Rematch** (planets whose boss
comes back every time you land there; it takes away their prompts), automatic learning, the
learned list, the bosses' groups, and the detailed log.

Learned recipes use the same text as the Luau version's **Learned bosses** setting, so a line
learned with either version works in both. To ship them to everyone, add the line to
`kBuiltinRecipes` in `src/encore.cpp`, after a `;`.

## Building

The build needs Python 3 and internet access once: it makes the rematch prompt's Oxanium glyph
atlas from Google Fonts (Pillow is fetched into a cache if it isn't installed). See
THIRD_PARTY_NOTICES.md.

On Windows, run `build.cmd`. On Linux or macOS, run `./build.sh`. Each one downloads the pinned SDK
into `.sdk/`, builds, runs the tests, and leaves the mod's zip in `dist/`. They need Python 3,
CMake 3.20 or newer, and a C++ compiler (Visual Studio 2019 or newer with C++ on Windows).

By hand:

```sh
python3 tools/fetch_sdk.py            # the SDK sdk.lock pins (1.42.0), into .sdk/
cmake -S . -B build -G Ninja
cmake --build build && ctest --test-dir build
python3 .sdk/openrac-mod-sdk-1.42.0/tools/package_mod.py build/package/encore -o dist
```

Or pass `-DOPENRAC_SDK=<OpenRAC>/sdk` to build against an OpenRAC checkout.

The build workflow (`.github/workflows/build.yml`, the SDK template's) runs only for a version tag or when started
by hand (Actions, build, Run workflow), not on pushes or pull requests. It builds and tests on
Windows, Linux, macOS and Android, and attests each archive's build provenance. A `v<version>` tag
publishes the archives and `SHA256SUMS` on that release, so players can install by pasting the
repository's link in the launcher. Check a download with
`gh attestation verify encore-<version>.zip --repo glawks/Encore`.

## Tests

- `tests/test_recipes.cpp`: the recipe text (shared with the Luau version), merging, and learning.
- `tests/test_placed_mobys.cpp`: Up Your Arsenal's level data reader, damaged data too.
- `tests/host_test_rac3.cpp`: the built library playing Up Your Arsenal in a fake OpenRAC, on both discs.
- `tests/host_test.cpp`: the same for Going Commando. It loads the built library into a fake OpenRAC with a pretend game memory and
  moby table. It covers Rematch now and Learn from OpenRAC's menu, the Endako and Oozla group resets
  on a boss's first update only, classes and planets that aren't touched, learning the Endako boss
  and rematching him, reloads after a death, and refusing while a level loads.

The bosses marked tested in the table were checked by hand in the real game.

## How it works

See `src/encore.cpp`'s header. In short: progress flags are put back as the level starts loading
(the Level_Load hook), and the moby update gate (on_moby_update) clears a boss's group bit just
before his first update. (Up Your Arsenal needs no gate: the boss's groups are read from the level's
packed data and put back before the level makes its mobys.) The gate belongs to one mod at a time. If another mod (multiplayer, for
example) has it, the automatic Oozla and Endako reset is off and the recipes still work.

License: GPL-3.0-or-later.
