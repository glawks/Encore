# Encore (native): boss rematches on demand

The native C++ version of Encore for Going Commando (NTSC-U, PAL and NTSC-U v2.00) on OpenRAC.
It adds **Rematch now**, which reloads the planet you're on with its boss waiting for you, so you
can fight him as many times as you like.

## Using it

- **Rematch now**: open OpenRAC's menu (the **`** key), go to the **Encore** tab and choose
  **Rematch boss now**. It runs when you close the menu. You can also use the game's pause menu
  (**Options**, then **Boss rematch**), press **F8**, or hold **L1 + R1** and press **Select** on a
  controller. The planet
  reloads, the same as flying back to it, and the boss is there again.
- **Rematch** setting: the planets whose boss comes back every time you land there. Default: Off.
- **Learn**: right after beating a boss the mod doesn't know yet, choose **Learn the boss just
  beaten** in OpenRAC's menu's Encore tab, or press F9, or hold L2 + R2 and press Select.

| Planet | Boss | How it comes back |
|---|---|---|
| Oozla | Swamp Monster I and II | **Automatic.** Clears the boss's own object-group bit just before his first update |
| Endako | Thug Leader's boss | **Automatic.** Same as Oozla |
| Snivelak | Thug Leader's mech | **Built in.** Story byte 0x83 (proven) |
| Damosel Orbit | Mothership | **Built in.** Story bytes 0xA1 and 0x88, read from the fight's end code |
| Siberius, Dobbo, Yeedil | Thief, first mech, Protopet | Learned once (automatically for Siberius and Yeedil, with the Learn key for Dobbo) |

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
  moby table. It covers Rematch now by key, pad, pause menu and OpenRAC's menu, the Endako and Oozla group resets
  on a boss's first update only, classes and planets that aren't touched, learning a Yeedil boss
  and rematching him, reloads after a death, and refusing while a level loads. 24 checks.

Neither has run in the real game yet. Two things to check there: that OpenRAC reloads the planet
you're already on (its `play_travel` code doesn't refuse it), and that the bosses read their group
bit on their first update, as the decompiled code shows.

## How it works

See `src/encore.cpp`'s header. In short: progress flags are put back as the level starts loading
(the Level_Load hook), and the moby update gate (on_moby_update) clears a boss's group bit just
before his first update. The gate belongs to one mod at a time. If another mod (multiplayer, for
example) has it, the automatic Oozla and Endako reset is off and the recipes still work.

License: GPL-3.0-or-later.
