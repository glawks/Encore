# Encore (native): boss rematches on demand

The native C++ version of Encore for Going Commando (NTSC-U, PAL and NTSC-U v2.00) on OpenRAC.
It adds **Rematch now**, which reloads the planet you're on with its boss waiting for you, so you
can fight him as many times as you like.

## Using it

Everything is in OpenRAC's menu: press **`**, open the **Encore** tab.

- **Rematch boss now** reloads the planet you're on, the same as flying back to it, and the boss is
  there again. It runs when you close the menu.
- **Next boss on this planet**: on a planet with more than one boss (Oozla: Swamp Monster I and
  II), picks which one the rematch rows and the rematch start are for. Each boss has his own reset
  and start spot; a notice says which is chosen. Saved recipes for a planet's second boss are
  written `1.2:...`.
- **Quick rematch (no reload, test)**: the same reset, but the planet is made again in place the
  way the game does after Ratchet dies (no flight in, no loading level), then he goes to the
  rematch start. Only while playing, not in a scene or on a ride. He respawns at the last
  checkpoint if no start is set. Experimental: if the game doesn't restart within 5 seconds,
  Encore drops it and says so.
- **Set rematch start here**: stand just outside a boss's arena, on solid ground, and choose it.
  From then on, Rematch boss now on that planet puts Ratchet on that spot once the planet has
  reloaded and the landing has settled (about half a second). Going Commando's OpenRAC has no
  "place the hero" call yet, so Encore moves him the way a teleport does (no invulnerability).
  One spot per planet; setting it again moves it. It is saved in the `learned` setting as
  `p<x>/<y>/<z>/<yaw>`, so it can be shared and baked into the built-in recipes too. Pick a spot
  before the arena, not inside it: some fights only start when you walk in.
- **Clear rematch start** goes back to the planet's normal landing spot.
- **Learn the boss just beaten**: choose it right after beating a boss the mod doesn't know yet.
- **Log story flags and bosses here** writes the story flags that are set, this planet's object groups and its boss mobys to the log, to find what keeps a boss away.

After the Protopet, the end screen's Timewarp choice reads **Timewarp and fight the Protopet again**:
it takes you back to Yeedil's landing with the Protopet reset; take the warp pad there to fight him.
Challenge mode is unchanged.

In the launcher's settings, **Rematch** picks planets whose boss comes back every time you land
there (default: Off).

| Planet | Boss | How it comes back |
|---|---|---|
| Oozla | Swamp Monster I and II | **Built in.** Learned in game (proven), each with its own start |
| Endako | Thug Leader's boss | **Built in.** Learned in game, with a start just before the fight |
| Snivelak | Thug Leader's mech | **Built in.** Story byte 0x83 (proven) |
| Damosel Orbit | Mothership | **Built in.** Story bytes 0xA1 and 0x88, read from the fight's end code |
| Dobbo | First mech | **Built in.** Learned in game (story byte 0x2D) |
| Yeedil | Protopet | **Built in.** Learned in game; no start: the arena is a zone the warp pad by the landing loads, so a rematch leaves you at the landing |
| Siberius | Thief | Learned once, automatically |

Learned recipes use the same text as the Luau version's **Learned bosses** setting, so a line
learned with either version works in both. To ship them to everyone, add the line to
`kBuiltinRecipes` in `src/encore.cpp`, after a `;`.

## Building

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

There's no CI yet. When you want release builds for every platform, copy the SDK template's
workflow (`sdk/template/.github/workflows/build.yml` in OpenRAC) to `.github/workflows/` and push a
`v0.3.0` tag. Players can then install by pasting the repository's link in the launcher.

## Tests

- `tests/test_recipes.cpp`: the recipe text (shared with the Luau version), merging, and learning.
- `tests/host_test.cpp`: loads the built library into a fake OpenRAC with a pretend game memory and
  moby table. It covers Rematch now and Learn from OpenRAC's menu, the Endako and Oozla group resets
  on a boss's first update only, classes and planets that aren't touched, learning a Yeedil boss
  and rematching him, reloads after a death, and refusing while a level loads.

Neither has run in the real game yet. Two things to check there: that OpenRAC reloads the planet
you're already on (its `play_travel` code doesn't refuse it), and that the bosses read their group
bit on their first update, as the decompiled code shows.

## How it works

See `src/encore.cpp`'s header. In short: progress flags are put back as the level starts loading
(the Level_Load hook), and the moby update gate (on_moby_update) clears a boss's group bit just
before his first update. The gate belongs to one mod at a time. If another mod (multiplayer, for
example) has it, the automatic Oozla and Endako reset is off and the recipes still work.

License: GPL-3.0-or-later.
