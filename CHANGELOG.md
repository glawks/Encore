# Changelog

## 0.6.0

- Up Your Arsenal (PAL and NTSC-U): rematches with the bosses of Florana, Daxx, Tyhrranosis, Kerwan, Obani Draco and Holostar, and the final fight. Made from rac3-decomp and tested against a fake OpenRAC only: **not yet tried in the real game**. The same menu, prompt, starts and points as in Going Commando; no rematch starts or points are built in yet, so you land at the ship until you set one.
- There, a boss's uid and object groups are read from the level's own data as it loads, so he can be brought back on a save that beat him long ago, with nothing to learn first.
- There, what a rematch puts back in the save is given back when you leave the planet, or 15 seconds after the win, so a rematch you don't finish doesn't undo your progress. A save made during the fight still has the boss unbeaten.
- Holostar's boss is fought as Clank on another level: Rematch boss now on Ratchet's part goes there.
- The settings that name planets have one of their own for Up Your Arsenal, as the two games number planets differently. Going Commando's keep their names, and its rematches are unchanged.

## 0.5.21

- Fixed (0.5.20 regression): the Siberius thief's rematch prompt never showed after a real win. 0.5.20 read her own group 3, which the chase does not leave done; 0.5.19 only showed it from the shared "beaten" list. She now counts as beaten while Tabora is unlocked (her win's Planet_Unlock), in the save played, and not while Encore has Tabora hidden for her rematch.
- The Siberius thief's rematch start is built in (glawks's: 312.71, 746.74, 210.00, yaw -1.564, at the end of the chase just before the arena), so her rematch takes you there without a saved start of your own.
- *Log story flags and bosses here* also logs the planet's groups as at landing, Tabora's map and visited bytes, and whether each of the planet's bosses is beaten in this save.

## 0.5.20

- Fixed: the rematch prompt and glow showed in every save once a boss was beaten in any save. Whether a boss is beaten is now read from the save being played (the boss's own object group: Swamp Monster I 8, Swamp Monster II 3, the thief 3; Snivelak's story byte 0x83), plus kills seen since landing. Endako's group is learned at his first death (new *Boss groups* setting; the old *Beaten bosses* setting is gone).
- Fixed: Quick rematch didn't bring the boss back on a planet landed on with him already beaten (after loading a save, or flying away and back). A full load copies the planet's object groups aside (`g_class_l00_flags_table`, in level 0's program: 0x1B1CE0 NTSC v1.01 and PAL, 0x1B1C60 v2.00) and a restart in place makes the moby list from that copy, so Encore's reset of the live groups came too late. Quick rematch now puts the boss's groups right in the copy too. The copy's address is checked at each full load (it must equal the planet's groups); where it doesn't match, Quick rematch reloads the planet instead.
- Quick rematch checks the boss is in the level after the restart in place (Oozla's, Endako's and Siberius's bosses); if not, it reloads the planet at once.

## 0.5.19

- Fixed a crash on Quick rematch with the NTSC v2.00 (Greatest Hits) disc, and the same wrong memory on PAL: the killed lists and checkpoint were read and written at NTSC v1.01's addresses. They now use each release's own (from OpenRAC's version map): v2.00 0x210CF0 / 0x211960, PAL 0x210D70 / 0x2119E0.

## 0.5.18

- Endako's rematch point built in (tom's): every built-in boss now has one.

## 0.5.17

- Snivelak's rematch point built in (tom's).

## 0.5.16

- Every setting is now under *Dev settings*, led by *Enable dev options* (off). While it is off the others are ignored: no landing resets, no auto-learning, no detailed log, so players can't turn them on by mistake. Rematches don't need them (the prompt, or Rematch boss now in OpenRAC's menu). The Rematch setting no longer lists removed planets.

## 0.5.15

- Siberius's rematch point moved to tom's new spot (484.1, 227.8, 217.2).

## 0.5.14

- The glow is softer and smaller: eight faint layers that build to a bright core (about 1.1 units across) instead of three bold ones with hard rings.

## 0.5.13

- The Rematch setting no longer lists Dobbo, Damosel Orbit, Grelbin or Yeedil, and says to leave it Off for the prompts (a landing reset brings the boss back, so his prompt goes).

## 0.5.12

- Siberius's rematch point built in (tom's), and her prompt reads "fight the Thief again".

## 0.5.11

- The glow's model is now in the release: it lives in the manifest's `assets` folder, the only extra folder OpenRAC's packager keeps (0.5.9 and 0.5.10 zips left `glow.glb` out, so no glow was drawn).

## 0.5.10

- The glow logs what it does (made where, or why not), to find why it didn't show in game.

## 0.5.9

- A yellow glow marks a rematch point while its boss is beaten (a soft sphere of light, breathing slowly; `assets/glow.glb`, made by `tools/make_glow.py`).
- The prompt's button now starts the fast refight (the planet made again in place, as Quick rematch does) instead of reloading the planet.

## 0.5.8

- The rematch prompt only shows for a boss that is really beaten: Encore now remembers the bosses it sees die (the *Beaten bosses* setting) and forgets one when his rematch resets him. Oozla's flags that are set on the way to the fight no longer count. For saves from before Encore, Swamp Monster I and II and Snivelak are read from their own flags; other bosses get the prompt after the next win.

## 0.5.7

- The rematch prompt is drawn in Oxanium through OpenRAC's overlay (the font atlas is made at build time, as in Expanded Quick Select), with the button written out: "Square", "X" or your bound key. Where OpenRAC can't draw overlay images, it falls back to the game's HUD font.

## 0.5.6

- The rematch prompt's button shows now: "#" (the Square icon) on a PlayStation pad, the letter on an Xbox-style pad ("X"), the bound key on keyboard and mouse. The button token drew nothing in game.
- Rematch points built in for Oozla's Swamp Monster I and II (tom's).

## 0.5.5

- Rematch points: set one per boss from the menu (*Set rematch point here*). Once he is beaten, standing there shows "Press Square to fight him again" (drawn as your device's button) and the button starts the rematch. No points are built in yet.

## 0.5.4

- Removed Dobbo's and Damosel Orbit's giant Clank fights (you can replay them in the game anyway) and Yeedil's Protopet, with the end screen's Timewarp relabel. Encore no longer touches those fights or that screen.

## 0.5.3

- Siberius thief rematch: Encore takes Tabora off the ship's map (and its "visited" mark) while you fight her, because the chase and the truck door stay shut while Tabora is unlocked. Tabora comes back as soon as she is beaten (without a second copy on the map) or when you leave Siberius.

## 0.5.2

- Rematch now also takes the boss's mobys and his groups' off the killed lists of the visit, as Quick rematch does: reloading the planet you are on kept them (Siberius's chase stayed done, the truck door shut).

## 0.5.1

- The Siberius thief is built in: she comes back even on a save that is past Siberius.

## 0.5.0 (first public release)

- **Rematch boss now** in OpenRAC's Encore tab: reloads the planet with its boss back.
- Built-in rematches for Swamp Monster I and II (Oozla), the Endako boss, the Thug Leader's mech
  (Snivelak), Dobbo's first mech, the Protopet (Yeedil) and the Mothership (Damosel Orbit, untested).
- Rematch start spots: Ratchet is put just before the fight; set your own with *Set rematch start here*.
- *Next boss on this planet* for Oozla's two Swamp Monsters.
- Swamp Monster II works even with the Box Breaker owned.
- The Protopet's end screen: Timewarp becomes *Timewarp and fight the Protopet again*.
- Learning: bosses Encore doesn't know are learned when beaten, and saved in the `learned` setting.
- *Quick rematch* (experimental): restarts the planet in place, like after a death.
- *Log story flags and bosses here*, for finding what keeps a boss away.
- Known gaps: the Siberius thief doesn't come back on a save past Siberius; the Mothership is untested.
