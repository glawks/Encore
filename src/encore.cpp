// SPDX-License-Identifier: GPL-3.0-or-later
// Encore (native): fight Going Commando's bosses again, as often as you like (README.md).
//
// Three ways a boss is brought back, on a planet chosen in the settings or by "Rematch now":
//   1. Recipes (recipes.hpp): as the level starts loading, the boss's progress flags are put back
//      to their values from before the fight. Snivelak's and others are built in; more
//      are learned when the player beats the boss, or pasted into kBuiltinRecipes.
//   2. The boss's own group: Oozla's and Endako's bosses look, on their first update, at
//      their object group's "done" bit (g_moby_group_flags[(moby[0xB0] & 0x7F) + level * 16] &
//      0x80) and remove themselves when it is set. The mod watches each moby's first update and
//      clears that bit just before it for the bosses' classes, so no recipe is needed for them.
//   3. Rematch now (OpenRAC's menu, the ` key: the Encore tab): arms
//      the planet you are on and reloads it at once with play_travel.
#include <algorithm>
#include <array>
#include <atomic>
#include <map>
#include <cstdlib>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "openrac/games/rac2.hpp"
#include "openrac/mod.hpp"
#include "prompt_label.hpp"
#include "recipes.hpp"

namespace {

using openrac::gaddr;

// ---- The game, per disc ----------------------------------------------------------------------

// Addresses (NTSC-U v1.01 from rac2-decomp's names; PAL and USA v2.00 from OpenRAC's
// port/game/rac2-<disc>/release/release_names.json and host/rac2_addresses.h).
struct Disc {
    const char* version;
    gaddr story;   // g_game_flag_table, 256 bytes (save chunk 5)
    gaddr map;     // g_current_map_index, i32
    gaddr groups;  // g_moby_group_flags, 16 bytes a level (chunk 3004)
    gaddr counts;  // g_moby_nibble_table, 0x400 bytes a level (chunk 3005)
    gaddr mobys;   // the moby table: u32 first moby, +4 first dynamic, +8 end
    gaddr hero;    // g_heroPos: the hero's position (3 floats); his struct starts 0x80 before it
    gaddr killed;      // g_bolt_collection_table: +0x464, a byte per moby uid, its group + 2 once killed
    gaddr checkpoint;  // g_bolt_collection_checkpoint: the same at the last checkpoint, and where he respawns
    gaddr owned;       // g_item_owned_flags: a byte by item number
    gaddr available;   // g_abLevelAvailableFlags: a byte by level, on the ship's map (+0x20: visited markers)
    gaddr landing;     // g_class_l00_flags_table, in level 0's program: the planet's 16 group bytes as at its
                       // last full load (relocate_level from level 0 to the program loaded now)
};

constexpr Disc kDiscs[] = {
    {"ntsc", 0x001395B8u, 0x001A79F0u, 0x0019B2E8u, 0x0019B4A8u, 0x001B1B5Cu, 0x00189EA0u, 0x00210D40u, 0x002119B0u, 0x001A7AF8u, 0x001A7BC8u, 0x001B1CE0u},
    {"pal", 0x00139638u, 0x001A7A78u, 0x0019B368u, 0x0019B528u, 0x001B1B5Cu, 0x00189F20u, 0x00210D70u, 0x002119E0u, 0x001A7B80u, 0x001A7C50u, 0x001B1CE0u},
    {"ntsc2", 0x001395B8u, 0x001A79F8u, 0x0019B2E8u, 0x0019B4A8u, 0x001B1ADCu, 0x00189EA0u, 0x00210CF0u, 0x00211960u, 0x001A7B00u, 0x001A7BD0u, 0x001B1C60u},
};

constexpr gaddr kMobySize = 0x100;
constexpr gaddr kMobyState = 0x20;  // u8, 0 until its first update
constexpr gaddr kMobyGroup = 0xB0;  // u8, its object group, 0xFF none
constexpr gaddr kMobyUid = 0xB2;    // i16
constexpr gaddr kMobyClass = 0xAA;  // u16

// The hero's struct, from g_heroPos (OpenRAC's rac2 play.c): rotation (z the yaw), the tick's move,
// and a vehicle that drives him.
constexpr gaddr kHeroRot = 0x10;
constexpr gaddr kHeroVelocity = 0xE0;
constexpr gaddr kHeroVehicle = 0x2234;
constexpr gaddr kHeroFlush = 0x2241;
// In the killed tables (level_capture_checkpoint_state): the bytes by uid, and the checkpoint's
// active word, respawn position and rotation.
constexpr gaddr kKilled = 0x464;
constexpr int kKilledCount = 0x7FF;
constexpr gaddr kCheckpointActive = 0x00;
constexpr gaddr kCheckpointPos = 0x10;
constexpr gaddr kCheckpointRot = 0x20;  // g_hero_state + 0x22C1: the level loop reloads in place

// Built in. Snivelak: proven by OpenRAC's save editor (story byte 0x83, 2 = beaten).
// Left out on purpose (tom, 0.5.4): Dobbo's and Damosel Orbit's giant Clank fights (repeatable in
// the game anyway) and Yeedil's Protopet (his arena only loads through the warp pad).
// To ship more bosses, add a player's "Learned bosses" text here, after a ';'.
// Learned in the game (tom, 0.3.7 and 0.4.0): Oozla's Swamp Monsters I and II and Snivelak, each with a rematch start
// just before the fight.
constexpr const char* kBuiltinRecipes =
    "1:s7b=00,s9e=01,sa8=00,g8=00,ga=00,gc=3f,ne4,ne5,nfd,p297.57/519.53/109.00/2.742,r272.35/543.47/109.00;"
    "1.2:s9e=00,g0=00,g3=00,n1,n5c,n22c,n22d,n22e,n22f,n230,p406.34/635.15/128.30/0.020,r402.20/635.00/127.40;"
    "3:s0a=00,s0b=00,s0d=00,g4=00,g5=00,g8=00,gb=00,n6,n4f,ncb,ncc,nce,n105,n10b,n10c,n10d,n10e,n10f,n110,n111,n112,n115,n116,n11b,n11c,n11d,n11e,n11f,n120,n121,n122,n123,n124,n125,n126,n127,n165,n1bf,n1c0,n1c2,n1c3,n1c4,n1c5,n1c6,n1c7,n1c8,n1c9,n1ca,n1cb,n1cc,n1cd,n1ce,n1cf,n1d5,n207,n20a,n20b,n20c,n20d,n215,n216,n217,n218,n219,n21a,n21b,n21c,n21d,n21e,n21f,n220,n22a,n22b,n22c,n22d,n22e,n22f,n230,n231,n232,n233,n234,n235,n4f7,n4fc,n4fd,n5a4,n5a5,n620,p433.95/374.98/155.00/-0.884,r437.10/371.40/155.00;"
    "7:s72=00,s9c=04,g0=00,g1=00,g3=00,g4=00,n52,p312.71/746.74/210.00/-1.564,r484.10/227.80/217.20;"
    "16:s83=00,s99=04,n86,n9b,n9c,n9d,n9e,n9f,na0,na1,na2,na3,na4,p633.40/521.31/100.00/-2.923,r339.00/298.60/106.00";

// Boss classes per level (rac2-decomp docs/game/moby-dispatch.tsv and the bosses' update code).
// A first update of one is where its group bit is cleared; a death of one starts learning.
// `gate`: its update reads its own group's "done" bit at its first update and removes itself when
// set (read in the decompiled code), so clearing that bit brings it back with no recipe.
struct Boss {
    int level;
    int number;  // which of the planet's bosses, from 1 (its recipe's key)
    int oclass;
    const char* name;
    bool gate;
    // `own`: the boss himself, a moby of the level's data (made at every load unless his group or
    // his kill counter keeps him out), whose object group is done once he is beaten. `group`: that
    // group when known (from the death logs), else -1: learned at his first death Encore sees.
    bool own;
    int group;
};

constexpr Boss kBosses[] = {
    {1, 1, 2701, "Swamp Monster I", true, true, 8},     // L01_003CC930: reads its group (8: moby 228)
    {1, 1, 2702, "Swamp Monster I", false, false, -1},
    {1, 2, 2644, "Swamp Monster II", true, true, 3},    // L01_003C09C0: reads and marks its group
    {3, 1, 3210, "Endako boss", true, true, -1},        // L03_003F4638 / 003F5590: reads and marks its group
    {7, 1, 3679, "the Thief", false, true, 3},          // moby 82, group 3 (tom's log); beaten: Tabora unlocked
    {16, 1, 3961, "Thug Leader", false, false, -1},     // story byte 0x83 (built-in recipe)
};

// How many bosses a planet has (at least 1), and the name of its boss `number`.
int bosses_on(int level) {
    int n = 1;
    for (const Boss& b : kBosses) {
        if (b.level == level && b.number > n) n = b.number;
    }
    return n;
}

const char* boss_name(int level, int number) {
    for (const Boss& b : kBosses) {
        if (b.level == level && b.number == number) return b.name;
    }
    return "the boss";
}

const Boss* boss_of(int level, int oclass) {
    for (const Boss& b : kBosses) {
        if (b.level == level && b.oclass == oclass) return &b;
    }
    return nullptr;
}

const char* level_name(int level) {
    static const char* const names[encore::kLevels] = {
        "Aranos", "Oozla", "Maktar Nebula", "Endako", "Barlow", "Feltzin System", "Notak", "Siberius",
        "Tabora", "Dobbo", "Hrugis Cloud", "Joba", "Todano", "Boldan", "Aranos Prison", "Gorn",
        "Snivelak", "Smolg", "Damosel", "Grelbin", "Yeedil", nullptr, "Dobbo Orbit", "Damosel Orbit",
        "Ship Shack", "Wupash Nebula", "Jamming Array", nullptr, nullptr, nullptr, "Insomniac Museum",
    };
    return level >= 0 && level < encore::kLevels && names[level] != nullptr ? names[level] : "a level";
}

// ---- The mod's state (the game's thread only) ------------------------------------------------

constexpr long kLearnDelay = 15 * 60;   // ticks after a boss's death before learning
constexpr long kNoticeTicks = 4 * 60;   // how long a notice stays up
constexpr int kPlaceSettle = 30;      // frames of play after the reload before the hero is moved
constexpr int kPlaceSettleMax = 6 * 60; // past this, moved even if he never stood still
constexpr int kStillFrames = 10;       // frames standing still that end the landing's walk
constexpr float kStillSpeed = 0.5f;    // game units a second that count as still
constexpr long kQuickTicks = 5 * 60;   // how long a quick rematch waits for the level loop
constexpr long kPlaceTicks = 60 * 60;   // how long a rematch start waits for the level and the hero

struct State {
    openrac::Mod* mod = nullptr;
    const Disc* disc = nullptr;
    encore::Recipes builtin;
    encore::Recipes learned;

    long tick = 0;
    int last_level = -1;
    int armed_level = -1;  // the level whose bosses' group bits are cleared at their first update
    int force_level = -1;  // Rematch now: the level to reset at its next load, whatever the setting
    int force_boss = 0;    // with it: which boss (0 every one)
    int armed_boss = 0;    // which boss of the armed level the gate brings back (0 every one)
    int learn_boss = 1;    // whose recipe this visit's learning goes to
    std::map<int, int> chosen;  // by level: the boss Rematch now brings back (1 when not chosen)
    std::set<gaddr> gated;  // mobys already handled this load

    encore::Snapshot arrival;
    bool have_arrival = false;
    int boss_uid = -1;
    long boss_seen_tick = -1;
    bool learn_pending = false;

    bool want_learn = false;    // chosen in OpenRAC's menu, done at the next tick
    bool want_rematch = false;
    bool want_set_start = false;
    bool want_clear_start = false;
    bool want_quick = false;
    bool want_next_boss = false;
    bool want_dump = false;
    bool want_set_point = false;
    bool want_clear_point = false;

    int prompt_key = -1;           // the boss whose rematch prompt is on the HUD now (-1 none)

    int place_level = -1;          // Rematch now: put the hero at this level's start once it has loaded
    int place_key = -1;            // the recipe whose start it is
    std::uint32_t place_loads = 0; // play_status().loads when the reload was asked
    bool place_loaded = false;     // the level's load has run since (Level_Load: a reload in place too)
    long place_tick = 0;           // when it was asked
    int place_settle = 0;          // frames played since the reloaded level came up
    int place_still = 0;           // of those, the last frames he stood still
    long quick_tick = -1;          // when Quick rematch asked the level loop to reload
    int check_level = -1;          // after a quick rematch's restart: the level whose boss must be back
    int check_boss = 0;            // which of its bosses
    int check_frames = 0;          // frames of play since the restart
    long check_tick = 0;           // when the restart ran

    long notice_until = -1;
};

State g;

// Between the pad report and the game's tick: whether the prompt is up, and a press of its button.
std::atomic<bool> g_prompt_up{false};
std::atomic<bool> g_prompt_pressed{false};


openrac::Memory mem() { return g.mod->memory(); }

// The PlayStation 2's 32 MB: a game address past it is not memory (a bad pointer read as one).
constexpr gaddr kRamSize = 0x02000000u;

bool in_ram(gaddr a, gaddr size = 1) { return a < kRamSize && size <= kRamSize - a; }

// Where one of the executable's globals is now. The port moves them (OPENRAC_DATA), so a global's
// address from the decompilation must be asked for each time, never used as it is.
gaddr G(gaddr symbol) { return g.mod->relocate(symbol); }

std::uint8_t r8(gaddr a) { return in_ram(a) ? mem().read<std::uint8_t>(a) : 0; }
void w8(gaddr a, std::uint8_t v) {
    if (in_ram(a)) mem().write<std::uint8_t>(a, v);
}

// The launcher's settings are all dev options, ignored unless "Enable dev options" is on: a
// player can't turn on a landing reset, auto-learning or the detailed log by mistake (tom, 0.5.16).
bool dev() { return g.mod->setting<bool>("dev"); }
bool verbose() { return dev() && g.mod->setting<bool>("verbose"); }
bool learning() { return dev() && g.mod->setting<bool>("learn"); }
std::string rematch_setting() { return dev() ? g.mod->setting<std::string>("rematch") : std::string("off"); }

void log(const std::string& text) { g.mod->info(text); }

void notice(const std::string& text) {
    log(text);
    if (g.mod->play_notice(text)) {
        g.notice_until = g.tick + kNoticeTicks;
    }
}

int current_level() {
    const gaddr a = G(g.disc->map);
    return in_ram(a, 4) ? mem().read<std::int32_t>(a) : -1;
}

bool rematch_wanted(int level) {
    const std::string choice = rematch_setting();
    if (choice == "off") return false;
    if (choice == "all") return true;
    return choice == std::to_string(level);
}

void load_learned() { g.learned = encore::parse(g.mod->setting<std::string>("learned")); }

// The boss Rematch now brings back on a level, and its recipes' key.
int chosen_boss(int level) {
    auto it = g.chosen.find(level);
    return it == g.chosen.end() || it->second < 1 || it->second > bosses_on(level) ? 1 : it->second;
}
int chosen_key(int level) { return encore::key(level, chosen_boss(level) - 1); }

// The start Rematch now uses for a boss (a recipe key): the player's own, else a built-in one.
const encore::Start* start_of(int k) {
    if (auto it = g.learned.find(k); it != g.learned.end() && it->second.start.set) return &it->second.start;
    if (auto it = g.builtin.find(k); it != g.builtin.end() && it->second.start.set) return &it->second.start;
    return nullptr;
}

// ---- Recipes ---------------------------------------------------------------------------------

int apply(int level, const encore::Recipe& recipe) {
    int n = 0;
    char line[96];
    for (const auto& [off, value] : recipe.story) {
        const gaddr a = G(g.disc->story) + static_cast<gaddr>(off);
        const std::uint8_t was = r8(a);
        if (was == value) continue;
        w8(a, value);
        ++n;
        if (verbose()) {
            std::snprintf(line, sizeof line, "%s: story byte 0x%02X %u -> %u", level_name(level), off, was, value);
            log(line);
        }
    }
    for (const auto& [group, value] : recipe.groups) {
        const gaddr a = G(g.disc->groups) + static_cast<gaddr>(level * encore::kGroupsPerLevel + group);
        const std::uint8_t was = r8(a);
        if (was == value) continue;
        w8(a, value);
        ++n;
        if (verbose()) {
            std::snprintf(line, sizeof line, "%s: group %d 0x%02X -> 0x%02X", level_name(level), group, was, value);
            log(line);
        }
    }
    for (const int uid : recipe.counts) {
        const gaddr a = G(g.disc->counts) + static_cast<gaddr>(level * encore::kCountsPerLevel + (uid >> 1));
        const std::uint8_t was = r8(a);
        const std::uint8_t now = encore::clear_count(was, (uid & 1) != 0);
        if (was == now) continue;
        w8(a, now);
        ++n;
        if (verbose()) {
            std::snprintf(line, sizeof line, "%s: moby %d's count cleared", level_name(level), uid);
            log(line);
        }
    }
    return n;
}

// ---- Siberius and Tabora ---------------------------------------------------------------------

// The thief's chase on Siberius only starts while Tabora, which beating her unlocks, is neither on
// the ship's map nor visited (tested by hand in the save editor). A Siberius rematch hides both,
// and puts them back when she unlocks Tabora again (Planet_Unlock, whose own call is then skipped:
// Tabora never left the map's order list) or when Ratchet leaves Siberius without beating her.
constexpr int kSiberius = 7;
constexpr int kTabora = 8;
constexpr gaddr kVisited = 0x20;  // g_levelVisitedMarkers, after g_abLevelAvailableFlags

struct TaboraHidden {
    bool hidden = false;
    std::uint8_t available = 0, visited = 0;
} g_tabora;

void hide_tabora() {
    if (g_tabora.hidden) return;
    const gaddr a = G(g.disc->available) + kTabora;
    if (!in_ram(a, kVisited + 1)) return;
    g_tabora.available = r8(a);
    g_tabora.visited = r8(a + kVisited);
    if (g_tabora.available == 0 && g_tabora.visited == 0) return;  // not unlocked yet: nothing to do
    g_tabora.hidden = true;
    w8(a, 0);
    w8(a + kVisited, 0);
    log("Siberius: Tabora off the ship's map for the thief's rematch (back when she is beaten or you leave)");
}

void show_tabora(const char* why) {
    if (!g_tabora.hidden) return;
    const gaddr a = G(g.disc->available) + kTabora;
    w8(a, g_tabora.available);
    w8(a + kVisited, g_tabora.visited);
    g_tabora.hidden = false;
    log(std::string("Tabora back on the ship's map (") + why + ")");
}

// Puts back a level's boss `boss` (0 every one of them).
void mark_beaten(int k, bool beaten_now);  // the rematch prompt's memory (below)
int own_group(int k);                      // a boss's own object group, -1 unknown (below)

void reset_level(int level, int boss) {
    if (level == kSiberius && boss <= 1) hide_tabora();
    for (int b = 1; b <= bosses_on(level); ++b) {
        if (boss == 0 || boss == b) mark_beaten(encore::key(level, b - 1), false);
    }
    int n = 0;
    for (const encore::Recipes* rs : {&g.builtin, &g.learned}) {
        for (const auto& [k, recipe] : *rs) {
            if (encore::key_level(k) != level || (boss > 0 && encore::key_boss(k) != boss - 1)) continue;
            n += apply(level, recipe);
        }
    }
    if (n > 0) {
        log(std::string(level_name(level)) + ": " + (boss > 0 ? boss_name(level, boss) : "bosses")
            + " reset for a rematch (" + std::to_string(n) + " flags put back)");
    }
}

// ---- Learning --------------------------------------------------------------------------------

encore::Snapshot snapshot(int level) {
    encore::Snapshot s;
    s.level = level;
    const auto& m = mem();
    const gaddr story = G(g.disc->story);
    const gaddr groups = G(g.disc->groups) + static_cast<gaddr>(level * encore::kGroupsPerLevel);
    const gaddr counts = G(g.disc->counts) + static_cast<gaddr>(level * encore::kCountsPerLevel);
    if (in_ram(story, encore::kStorySize)) std::memcpy(s.story, m.pointer(story), encore::kStorySize);
    if (in_ram(groups, encore::kGroupsPerLevel)) std::memcpy(s.groups, m.pointer(groups), encore::kGroupsPerLevel);
    if (in_ram(counts, encore::kCountsPerLevel)) std::memcpy(s.counts, m.pointer(counts), encore::kCountsPerLevel);
    return s;
}

void learn(const char* reason) {
    if (!g.have_arrival) return;
    const int level = g.arrival.level;
    const encore::Snapshot now = snapshot(level);
    const encore::Recipe found = encore::diff(g.arrival, now, g.boss_uid);
    const int k = encore::key(level, g.learn_boss - 1);
    encore::Recipe& recipe = g.learned[k];
    const int added = encore::merge(recipe, found);
    if (recipe.empty()) g.learned.erase(k);
    // What comes after belongs to whatever is beaten next (the planet's other boss).
    g.arrival = now;
    if (added == 0) {
        if (verbose()) log(std::string(level_name(level)) + ": " + reason + ": nothing new to learn");
        return;
    }
    const std::string text = encore::serialize(g.learned);
    if (g.mod->set_setting("learned", text)) {
        notice(std::string(level_name(level)) + ": " + boss_name(level, g.learn_boss) + " learned ("
               + std::to_string(added) + " flags)");
    } else {
        g.mod->warn(std::string(level_name(level)) + ": learned " + std::to_string(added)
                    + " flags but could not save them (the setting may be too long)");
    }
    if (verbose()) log("learned: " + text);
}

// ---- Rematch now -----------------------------------------------------------------------------

// A level made again in place (as after a death) leaves out every moby killed this visit, whatever
// the flags say. So for a quick rematch the bosses' mobys are taken off both lists: those of the
// recipe's groups and its uids. Returns how many.
int unkill_bosses(int k) {
    std::set<int> groups, uids;
    for (const encore::Recipes* rs : {&g.builtin, &g.learned}) {
        auto it = rs->find(k);
        if (it == rs->end()) continue;
        for (const auto& [group, value] : it->second.groups) groups.insert(group);
        uids.insert(it->second.counts.begin(), it->second.counts.end());
    }
    int n = 0;
    for (const gaddr table : {G(g.disc->killed), G(g.disc->checkpoint)}) {
        const gaddr list = table + kKilled;
        if (!in_ram(list, kKilledCount)) continue;
        for (int uid = 0; uid < kKilledCount; ++uid) {
            const std::uint8_t v = r8(list + uid);
            if (v == 0) continue;
            if (uids.count(uid) != 0 || (v >= 2 && groups.count(v - 2) != 0)) {
                w8(list + uid, 0);
                ++n;
            }
        }
    }
    return n;
}

// ---- The planet's groups as at landing -------------------------------------------------------

// A full load copies the planet's 16 group bytes (g_moby_group_flags) into the level program's
// g_class_l00_flags_table (LoadLevelArchiveResources, only when it loads the level's files), and
// the moby list is made from that copy (LoadLevelData: a moby of a done group is left out). A restart
// in place (a death, Quick rematch) makes the list again from the copy as it was at landing, so a
// boss beaten before the landing stayed away whatever Encore put back (0.5.19: Quick rematch failed
// after loading a save, or flying away and back). Encore puts the copy right for the boss too.
//
// Its address is checked at each full load: right after it, the copy must equal the planet's bytes.
// Until a load has shown that (or if it showed otherwise), the copy is not written.
struct Landing {
    int level = -1;   // the level whose full load showed the copy where it should be
    bool ok = false;
} g_landing;

gaddr landing_groups() {
    if (g.disc->landing == 0) return 0;
    const gaddr a = g.mod->relocate_level(0, g.disc->landing);
    return in_ram(a, encore::kGroupsPerLevel) ? a : 0;
}

// After a full load of `level`: whether the copy is where Encore looks.
void check_landing(int level) {
    const gaddr copy = landing_groups();
    const gaddr live = G(g.disc->groups) + static_cast<gaddr>(level * encore::kGroupsPerLevel);
    g_landing.level = level;
    g_landing.ok = copy != 0 && in_ram(live, encore::kGroupsPerLevel)
                   && std::memcmp(mem().pointer(copy), mem().pointer(live), encore::kGroupsPerLevel) == 0;
    if (!g_landing.ok && verbose()) {
        log(std::string(level_name(level)) + ": the landing's group copy is not where Encore looks; quick "
            "rematches here reload the planet when the boss's group was done at landing");
    }
}

// The groups that hold boss `k` back: those his recipes put back (built in and learned) and his own.
std::set<int> groups_of(int k) {
    std::set<int> groups;
    for (const encore::Recipes* rs : {&g.builtin, &g.learned}) {
        auto it = rs->find(k);
        if (it == rs->end()) continue;
        for (const auto& [group, value] : it->second.groups) groups.insert(group);
    }
    if (const int own = own_group(k); own >= 0) groups.insert(own);
    return groups;
}

// Whether a restart in place could leave boss `k` out by the landing's copy with Encore unable to put
// it right: he has groups, and the copy was not seen where Encore looks at this planet's landing.
bool landing_unknown(int level, int k) {
    if (groups_of(k).empty()) return false;
    return landing_groups() == 0 || !g_landing.ok || g_landing.level != level;
}

// For a restart in place: the copy's bytes of boss `k`'s groups made the planet's (as the reset
// left them), as a full load would. Returns how many changed.
int refresh_landing(int level, int k) {
    const gaddr copy = landing_groups();
    if (copy == 0 || !g_landing.ok || g_landing.level != level) return 0;
    int n = 0;
    for (const int group : groups_of(k)) {
        const gaddr from = G(g.disc->groups) + static_cast<gaddr>(level * encore::kGroupsPerLevel + group);
        const std::uint8_t now = r8(from);
        if (r8(copy + static_cast<gaddr>(group)) == now) continue;
        w8(copy + static_cast<gaddr>(group), now);
        ++n;
    }
    return n;
}

// Whether one of boss `number`'s own mobys (0: any of the level's bosses) is in the moby table now;
// -1 when Encore can't tell (no own moby known for him, or no table).
int boss_in_table(int level, int number) {
    bool known = false;
    for (const Boss& b : kBosses) known = known || (b.level == level && b.own && (number == 0 || b.number == number));
    if (!known) return -1;
    const gaddr table = G(g.disc->mobys);
    if (!in_ram(table, 12)) return -1;
    const gaddr base = mem().read<std::uint32_t>(table);
    const gaddr end = mem().read<std::uint32_t>(table + 8);
    if (base == 0 || end <= base || !in_ram(base, end - base) || (end - base) % kMobySize != 0) return -1;
    for (gaddr m = base; m < end; m += kMobySize) {
        const Boss* b = boss_of(level, mem().read<std::uint16_t>(m + kMobyClass));
        if (b != nullptr && b->own && (number == 0 || b->number == number)) return 1;
    }
    return 0;
}

// Quick rematch with a start: the checkpoint's respawn point moved there, so the game itself puts
// him on it. False with no checkpoint yet this visit.
bool move_checkpoint(const encore::Start& st) {
    const gaddr cp = G(g.disc->checkpoint);
    if (!in_ram(cp, kKilled) || mem().read<std::int32_t>(cp + kCheckpointActive) == 0) return false;
    auto m = mem();
    m.write<float>(cp + kCheckpointPos, st.x);
    m.write<float>(cp + kCheckpointPos + 4, st.y);
    m.write<float>(cp + kCheckpointPos + 8, st.z);
    m.write<float>(cp + kCheckpointRot + 8, st.yaw);
    return true;
}

// Rematch now. `quick`: no travel, the level made again in place as after a death (the level loop
// reloads when the hero's flush byte is set: hero_record_play_counters' last step, without its
// death counts or fade), so no landing and no in-between level.
void rematch_now(bool quick) {
    const openrac_play_status status = g.mod->play_status();
    // Where Encore can't put the landing's copy of the groups right, a restart in place may leave the
    // boss out: the planet is loaded again instead.
    if (quick && status.phase == OPENRAC_PLAY_PLAYING) {
        const int here = current_level();
        if (here >= 0 && here < encore::kLevels && landing_unknown(here, chosen_key(here))) {
            log(std::string(level_name(here)) + ": the landing's copy of the groups can't be checked here, so "
                + boss_name(here, chosen_boss(here)) + "'s rematch reloads the planet");
            quick = false;
        }
    }
    if (quick ? status.phase != OPENRAC_PLAY_PLAYING
              : status.phase != OPENRAC_PLAY_PLAYING && status.phase != OPENRAC_PLAY_MENU
                    && status.phase != OPENRAC_PLAY_SCENE) {
        notice(quick ? "Quick rematch: only while playing (not in a scene or loading)"
                     : "Rematch: not while the level is loading");
        return;
    }
    const int level = current_level();
    if (level < 0 || level >= encore::kLevels) return;
    const gaddr pos = G(g.disc->hero);
    if (quick && (!in_ram(pos - 0x80, 0x80 + kHeroFlush + 1) || r8(pos + kHeroVehicle) != 0
                  || r8(pos + kHeroFlush) != 0)) {
        notice("Quick rematch: not now (on a ride, or the level is already restarting)");
        return;
    }
    // Take what this visit set before leaving, as the load would; a boss beaten moments ago
    // (before the learning delay) too, or his kill counter would keep him away.
    if ((g.learn_pending || g.boss_seen_tick >= 0) && learning()) {
        learn("before the rematch");
        g.learn_pending = false;
    }
    g.force_level = level;
    g.force_boss = chosen_boss(level);
    bool placed_by_game = false;
    if (quick) {
        const int unkilled = unkill_bosses(chosen_key(level));
        const encore::Start* st = start_of(chosen_key(level));
        placed_by_game = st != nullptr && move_checkpoint(*st);
        w8(pos + kHeroFlush, 1);
        g.quick_tick = g.tick;
        log(std::string(level_name(level)) + ": quick rematch (" + boss_name(level, chosen_boss(level))
            + "), the level made again in place ("
            + std::to_string(unkilled) + " boss mobys brought back"
            + (placed_by_game ? ", respawn at the rematch start)" : ")"));
    }
    const int result = quick ? OPENRAC_HOOK_OK : g.mod->play_travel(level);
    if (result != OPENRAC_HOOK_OK) {
        g.force_level = -1;
        notice(result == OPENRAC_HOOK_TAKEN ? "Rematch: a level change is already on its way"
                                            : "Rematch: OpenRAC refused to reload the level here");
        return;
    }
    if (!quick) {
        // A reload of the planet he is on keeps this visit's killed lists, and the level skips what
        // they name: the boss's mobys and his groups' (Siberius's chase) come off them first.
        const int unkilled = unkill_bosses(chosen_key(level));
        log(std::string(level_name(level)) + ": rematch now (" + boss_name(level, g.force_boss)
            + "), reloading the level (" + std::to_string(unkilled) + " mobys off the killed lists)");
    }
    // Moved there after the reload too: a level's own start can put him elsewhere after a restart in
    // place (Endako's, by its story byte 0x0D), whatever the checkpoint says.
    if (start_of(chosen_key(level)) != nullptr) {
        g.place_level = level;
        g.place_key = chosen_key(level);
        g.place_loads = status.loads;
        g.place_loaded = false;
        g.place_tick = g.tick;
        g.place_settle = g.place_still = 0;
    }
}

// ---- Rematch start ---------------------------------------------------------------------------

void save_learned(const std::string& what) {
    if (!g.mod->set_setting("learned", encore::serialize(g.learned))) {
        g.mod->warn(what + " but could not save it (the setting may be too long)");
    }
}

void set_start() {
    const int level = current_level();
    if (level < 0 || level >= encore::kLevels) return;
    openrac_pose pose;
    if (!g.mod->hero_pose(pose)) {
        notice("Rematch start: Ratchet is not in the level");
        return;
    }
    encore::Start& st = g.learned[chosen_key(level)].start;
    st.set = true;
    st.x = pose.position[0];
    st.y = pose.position[1];
    st.z = pose.position[2];
    st.yaw = pose.rotation[2];
    char line[128];
    std::snprintf(line, sizeof line, "%s: %s's rematch start set at %.1f, %.1f, %.1f", level_name(level),
                  boss_name(level, chosen_boss(level)), st.x, st.y, st.z);
    save_learned(line);
    notice(std::string(boss_name(level, chosen_boss(level))) + ": rematch start set here");
    if (verbose()) log(line);
}

void clear_start() {
    const int level = current_level();
    auto it = g.learned.find(chosen_key(level));
    if (it == g.learned.end() || !it->second.start.set) {
        notice(std::string("Rematch start: none set for ") + boss_name(level, chosen_boss(level)));
        return;
    }
    it->second.start = {};
    if (it->second.empty()) g.learned.erase(it);
    save_learned(std::string(level_name(level)) + ": rematch start cleared");
    notice(std::string(level_name(level)) + ": rematch start cleared");
}

// ---- Rematch points --------------------------------------------------------------------------

// Like a vendor: standing at a boss's rematch point once he is beaten, the HUD reads "Press Square
// to fight him again" (the button as the player's device has it: Square, X, or the bound key) and
// that button reloads the planet with him back, as Rematch boss now does.
constexpr float kPointRadius = 3.0f;  // game units from the point that show the prompt
constexpr std::uint16_t kPromptButton = OPENRAC_PAD_SQUARE;

const encore::Start* point_of(int k) {
    if (auto it = g.learned.find(k); it != g.learned.end() && it->second.point.set) return &it->second.point;
    if (auto it = g.builtin.find(k); it != g.builtin.end() && it->second.point.set) return &it->second.point;
    return nullptr;
}

// Whether a boss (a recipe key) is beaten in the game being played. The recipes' flags can't tell:
// some are set on the way to the fight (Oozla's group 12, group 0 before Swamp Monster II), so the
// prompt showed with the boss alive (0.5.7). What tells is the save's own memory: the boss's own
// object group done (Swamp Monster I's 8, Swamp Monster II's 3, the thief's 3, Endako's as
// learned), or Snivelak's story byte 0x83; and a boss Encore saw die since the planet was landed on.
// Encore's own lists are never the answer across landings: a launcher setting is the same for
// every save, so a kill in one save showed the prompt in all of them (0.5.19 and before).
std::set<int> g_beaten;               // boss keys seen dying since this landing
std::map<int, int> g_learned_groups;  // boss key -> his own object group, learned at a death

std::string key_text(int k) {
    std::string t = std::to_string(encore::key_level(k));
    if (encore::key_boss(k) > 0) t += "." + std::to_string(encore::key_boss(k) + 1);
    return t;
}

// The "boss_groups" setting: "<planet>[.<boss>]:<group>" entries, comma separated. What it holds is
// the level data's, the same in every save.
void load_boss_groups() {
    g_learned_groups.clear();
    const std::string text = g.mod->setting<std::string>("boss_groups");
    std::size_t at = 0;
    while (at <= text.size()) {
        const std::size_t end = std::min(text.find(',', at), text.size());
        const std::string part = text.substr(at, end - at);
        at = end + 1;
        if (part.empty()) continue;
        char* stop = nullptr;
        const long level = std::strtol(part.c_str(), &stop, 10);
        long boss = 1;
        if (*stop == '.') boss = std::strtol(stop + 1, &stop, 10);
        if (*stop != ':') continue;
        const long group = std::strtol(stop + 1, &stop, 10);
        if (*stop != 0 || level < 0 || level >= encore::kLevels || boss < 1 || boss > 9 || group < 0
            || group >= encore::kGroupsPerLevel) {
            continue;
        }
        g_learned_groups[encore::key(static_cast<int>(level), static_cast<int>(boss - 1))] = static_cast<int>(group);
    }
}

void save_boss_groups() {
    std::string text;
    for (const auto& [k, group] : g_learned_groups) {
        text += (text.empty() ? "" : ",") + key_text(k) + ":" + std::to_string(group);
    }
    g.mod->set_setting("boss_groups", text);
}

// A boss's own object group: built in, else learned; -1 unknown.
int own_group(int k) {
    for (const Boss& b : kBosses) {
        if (b.own && b.group >= 0 && encore::key(b.level, b.number - 1) == k) return b.group;
    }
    auto it = g_learned_groups.find(k);
    return it == g_learned_groups.end() ? -1 : it->second;
}

void mark_beaten(int k, bool beaten_now) {
    if (beaten_now) g_beaten.insert(k);
    else g_beaten.erase(k);
}

bool beaten(int level, int k) {
    if (g_beaten.count(k) != 0) return true;
    // The thief: beating her unlocks Tabora (Planet_Unlock(8)), and that stays in the save; her own
    // group 3 is not left done after the chase (0.5.20 read it and lost her prompt). While Encore
    // has Tabora hidden for her rematch, she is not beaten.
    if (k == encore::key(kSiberius, 0)) {
        const gaddr a = G(g.disc->available) + kTabora;
        return !g_tabora.hidden && in_ram(a) && r8(a) != 0;
    }
    if (k == encore::key(16, 0)) {
        const gaddr a = G(g.disc->story) + 0x83;
        return in_ram(a) && r8(a) != 0;
    }
    const int group = own_group(k);
    if (group < 0) return false;
    const gaddr a = G(g.disc->groups) + static_cast<gaddr>(level * encore::kGroupsPerLevel + group);
    return in_ram(a) && (r8(a) & 0x80) != 0;
}

// The prompt's button as the player's device has it. The HUD's button token drew nothing in game
// (0.5.5), so it is text: the HUD font's '#' (its Square icon) on a PlayStation pad, else the
// letter ("X") or the bound key ("RMB") OpenRAC gives.
encore::PromptLabel g_label;  // the prompt in Oxanium, where OpenRAC draws overlay images
bool g_label_ready = false;

std::string prompt_button() {
    int kind = OPENRAC_HOOK_UNKNOWN;
    std::string label = g.mod->button_label(kPromptButton, &kind);
    if (kind == OPENRAC_BUTTONS_LETTERS || kind == OPENRAC_BUTTONS_KEYS) {
        std::string out;
        for (const char c : label) {
            if (c >= 32 && c <= 126) out += c;
        }
        if (!out.empty()) return out;
    }
    return g_label_ready ? "Square" : "#";
}

std::string g_prompt_label;

void show_prompt(int level, int k) {
    const std::string button = k >= 0 ? prompt_button() : std::string();
    if (k == g.prompt_key && button == g_prompt_label) return;
    g.prompt_key = k;
    g_prompt_label = button;
    g_prompt_up = k >= 0;
    if (k < 0) {
        if (g_label_ready) g_label.show("");
        else g.mod->hud_text_set({});
        return;
    }
    if (g_label_ready) {
        g_label.show("Press " + button + " to fight " + boss_name(level, encore::key_boss(k) + 1) + " again");
        return;
    }
    openrac_hud_text line{};
    std::snprintf(line.text, sizeof line.text, "Press %s to fight %s again", button.c_str(),
                  boss_name(level, encore::key_boss(k) + 1));
    line.x = 0.5f;
    line.y = 0.78f;
    line.scale = 1.0f;
    line.rgba[0] = line.rgba[1] = line.rgba[2] = 128;
    line.rgba[3] = 255;
    line.flags = OPENRAC_HUD_SHADOW;
    g.mod->hud_text_set({line});
}

// ---- The glow at a rematch point: a yellow light where a beaten boss's prompt waits ----------
// Eight spheres of assets/glow.glb, one inside the other, tinted yellow and added to the frame,
// breathing slowly. Each adds only a little, so where they overlap the light builds up to a bright
// core and the edge of each is faint: a soft ball (three bold layers showed hard rings, 0.5.12).
// Props go with their level: made again after each load.
constexpr int kGlowLayers = 8;
constexpr float kGlowRadius[kGlowLayers] = {0.06f, 0.10f, 0.15f, 0.21f, 0.28f, 0.36f, 0.45f, 0.55f};
constexpr float kGlowAlpha[kGlowLayers] = {0.16f, 0.14f, 0.12f, 0.10f, 0.08f, 0.06f, 0.045f, 0.03f};
constexpr float kGlowLift = 0.7f;  // above the point (Ratchet's feet)

struct Glow {
    std::uint32_t loads = ~0u;
    std::map<int, std::array<int, kGlowLayers>> props;  // by boss key
    bool failed = false;
    bool pose_warned = false;
} g_glow;

void update_glow(int level, const openrac_play_status& status) {
    if (!g.mod->has_props()) {
        static bool said = false;
        if (!said) log("no glow: this OpenRAC has no props");
        said = true;
        return;
    }
    if (status.loads != g_glow.loads) {  // a new level: the last one's props are gone
        g_glow = Glow{};
        g_glow.loads = status.loads;
    }
    if (level < 0 || level >= encore::kLevels || status.phase != OPENRAC_PLAY_PLAYING) return;
    for (int b = 1; b <= bosses_on(level); ++b) {
        const int k = encore::key(level, b - 1);
        const encore::Start* pt = point_of(k);
        auto it = g_glow.props.find(k);
        const bool want = pt != nullptr && beaten(level, k);
        if (!want) {
            if (it != g_glow.props.end()) {
                for (const int id : it->second) g.mod->prop_hide(id, true);
            }
            continue;
        }
        if (it == g_glow.props.end()) {
            if (g_glow.failed) continue;
            std::array<int, kGlowLayers> ids{};
            for (int i = 0; i < kGlowLayers; ++i) ids[i] = g.mod->prop_create("assets/glow.glb");
            if (std::any_of(ids.begin(), ids.end(), [](int id) { return id < 0; })) {
                for (const int id : ids) {
                    if (id >= 0) g.mod->prop_remove(id);
                }
                g_glow.failed = true;  // once a level: no room, or no mesh
                log("the rematch point's glow could not be made here (prop_create(\"assets/glow.glb\") answered "
                    + std::to_string(ids[0]) + "; is assets/glow.glb in the mod's folder?)");
                continue;
            }
            it = g_glow.props.emplace(k, ids).first;
            char line[160];
            std::snprintf(line, sizeof line, "%s: glow at %s's rematch point (%.1f, %.1f, %.1f), props %d to %d",
                          level_name(level), boss_name(level, b), pt->x, pt->y, pt->z + kGlowLift, ids[0], ids[kGlowLayers - 1]);
            log(line);
        }
        const float breathe = 1.0f + 0.08f * std::sin(static_cast<float>(g.tick) * 0.07f);
        for (int i = 0; i < kGlowLayers; ++i) {
            const float s = kGlowRadius[i] * breathe;
            const float m[16] = {s, 0, 0, 0, 0, s, 0, 0, 0, 0, s, 0, pt->x, pt->y, pt->z + kGlowLift, 1};
            const float tint[4] = {1.0f, 0.82f, 0.2f, kGlowAlpha[i]};
            if (!g.mod->prop_pose(it->second[i], m, tint, OPENRAC_PROP_ADD) && !g_glow.pose_warned) {
                g_glow.pose_warned = true;
                log("the glow's prop_pose was refused");
            }
            g.mod->prop_hide(it->second[i], false);
        }
    }
}

// Each tick: the prompt of the beaten boss whose point Ratchet stands at, if any.
void update_prompt() {
    const int level = current_level();
    const openrac_play_status status = g.mod->play_status();
    openrac_pose pose;
    int found = -1;
    if (level >= 0 && level < encore::kLevels && status.phase == OPENRAC_PLAY_PLAYING
        && g.mod->hero_pose(pose)) {
        for (int b = 1; b <= bosses_on(level) && found < 0; ++b) {
            const int k = encore::key(level, b - 1);
            const encore::Start* pt = point_of(k);
            if (pt == nullptr) continue;
            const float dx = pose.position[0] - pt->x, dy = pose.position[1] - pt->y, dz = pose.position[2] - pt->z;
            if (dx * dx + dy * dy + dz * dz <= kPointRadius * kPointRadius && beaten(level, k)) found = k;
        }
    }
    show_prompt(level, found);
    if (g_prompt_pressed.exchange(false) && found >= 0) {
        g.chosen[level] = encore::key_boss(found) + 1;
        show_prompt(level, -1);
        rematch_now(true);  // the fast refight: the planet made again in place, no flight in
    }
    update_glow(level, status);
}

// The pad's report, before the game reads it: while the prompt is up its button is the rematch's,
// so the game doesn't see it (no wrench swing).
void on_pad(int port, std::uint8_t* report, int size) {
    if (port != 0 || size < 2 || !g_prompt_up) return;
    const std::uint16_t released = static_cast<std::uint16_t>(report[0] | (report[1] << 8));
    static bool held = false;
    const bool down = (released & kPromptButton) == 0;
    if (down && !held) g_prompt_pressed = true;
    held = down;
    if (down) {
        report[0] = static_cast<std::uint8_t>(report[0] | (kPromptButton & 0xFF));
        report[1] = static_cast<std::uint8_t>(report[1] | (kPromptButton >> 8));
    }
}

void set_point() {
    const int level = current_level();
    if (level < 0 || level >= encore::kLevels) return;
    openrac_pose pose;
    if (!g.mod->hero_pose(pose)) {
        notice("Rematch point: Ratchet is not in the level");
        return;
    }
    encore::Start& pt = g.learned[chosen_key(level)].point;
    pt.set = true;
    pt.x = pose.position[0];
    pt.y = pose.position[1];
    pt.z = pose.position[2];
    char line[128];
    std::snprintf(line, sizeof line, "%s: %s's rematch point set at %.1f, %.1f, %.1f", level_name(level),
                  boss_name(level, chosen_boss(level)), pt.x, pt.y, pt.z);
    save_learned(line);
    log(line);
    notice(std::string(boss_name(level, chosen_boss(level))) + ": rematch point set here");
}

void clear_point() {
    const int level = current_level();
    auto it = g.learned.find(chosen_key(level));
    if (it == g.learned.end() || !it->second.point.set) {
        notice(std::string("Rematch point: none set for ") + boss_name(level, chosen_boss(level)));
        return;
    }
    it->second.point = {};
    if (it->second.empty()) g.learned.erase(it);
    save_learned(std::string(level_name(level)) + ": rematch point cleared");
    notice(std::string(level_name(level)) + ": rematch point cleared");
}

// Writes the hero's position and yaw, his move stopped. Not while a vehicle drives him.
bool write_hero(const encore::Start& st) {
    const gaddr pos = G(g.disc->hero);
    const gaddr base = pos - 0x80;
    if (!in_ram(base, 0x80 + kHeroVehicle + 1) || r8(pos + kHeroVehicle) != 0) return false;
    auto m = mem();
    m.write<float>(pos, st.x);
    m.write<float>(pos + 4, st.y);
    m.write<float>(pos + 8, st.z);
    m.write<float>(pos + kHeroRot + 8, st.yaw);
    for (gaddr i = 0; i < 3; ++i) m.write<float>(pos + kHeroVelocity + 4 * i, 0.0f);
    return true;
}

// After Rematch now's reload: once the planet itself is up (not the loading level between, 98)
// and Ratchet is in it, he goes to its start. OpenRAC holds a place asked in a scene until the
// player is in control; a refused one is asked again each frame for a while.
void place_after_rematch() {
    if (g.place_level < 0) return;
    const int level = g.place_level;
    const openrac_play_status status = g.mod->play_status();
    if (status.phase == OPENRAC_PLAY_FRONT_END || status.phase == OPENRAC_PLAY_NONE
        || g.tick - g.place_tick > kPlaceTicks) {
        g.mod->warn(std::string(level_name(level)) + ": OpenRAC would not move Ratchet to the rematch start");
        g.place_level = -1;
        return;
    }
    if ((status.loads == g.place_loads && !g.place_loaded) || status.phase == OPENRAC_PLAY_LOADING) return;
    if (status.level != level || current_level() != level) return;
    openrac_pose pose;
    if (!g.mod->hero_pose(pose) || pose.level != level) return;
    const encore::Start* st = start_of(g.place_key);
    if (st == nullptr) {
        g.place_level = -1;
        return;
    }
    // Give the landing a moment to finish putting him at the planet's own spot.
    if (status.phase != OPENRAC_PLAY_PLAYING) {
        g.place_settle = g.place_still = 0;
        return;
    }
    // The landing walks him out a few steps on his own; moved during that, he would walk on from
    // the start. So wait until he has stood still a moment (or, held moving, give up waiting).
    const float speed2 = pose.velocity[0] * pose.velocity[0] + pose.velocity[1] * pose.velocity[1]
                         + pose.velocity[2] * pose.velocity[2];
    g.place_still = speed2 < kStillSpeed * kStillSpeed ? g.place_still + 1 : 0;
    if (++g.place_settle < kPlaceSettle) return;
    if (g.place_still < kStillFrames && g.place_settle < kPlaceSettleMax) return;
    const float position[3] = {st->x, st->y, st->z};
    // OpenRAC's own place where the port has it (Ratchet & Clank 1 today), else his position
    // written as a teleport does, which his next update carries to his body and the camera.
    if (g.mod->hero_place(position, st->yaw, OPENRAC_PLACE_INVULNERABLE | OPENRAC_PLACE_GROUND)
        || write_hero(*st)) {
        log(std::string(level_name(level)) + ": Ratchet put at the rematch start");
        g.place_level = -1;
    }
}

// After a quick rematch's restart in place: if the boss is not in the level once it plays (something
// the landing set still keeps him out), the planet is loaded again with him back, at once.
constexpr int kCheckFrames = 10;

void check_quick_rematch() {
    if (g.check_level < 0) return;
    if (g.tick - g.check_tick > kPlaceTicks || current_level() != g.check_level) {
        g.check_level = -1;
        return;
    }
    if (g.mod->play_status().phase != OPENRAC_PLAY_PLAYING || ++g.check_frames < kCheckFrames) return;
    const int level = g.check_level;
    const int boss = g.check_boss;
    g.check_level = -1;
    if (boss_in_table(level, boss) != 0) return;  // back, or no way to tell
    notice(std::string(boss_name(level, boss > 0 ? boss : 1)) + " didn't come back in place: reloading the planet");
    if (boss > 0) g.chosen[level] = boss;
    rematch_now(false);
}

// ---- Hooks -----------------------------------------------------------------------------------

void before_level_load(int resume) {
    const int level = current_level();
    if (level < 0 || level >= encore::kLevels) return;

    if ((g.learn_pending || g.boss_seen_tick >= 0) && g.have_arrival && learning()) {
        learn("on leaving");
    }

    g.place_loaded = true;
    g.prompt_key = -1;  // the HUD's lines go with the level
    if (g_label_ready) g_label.show("");
    g_prompt_up = false;
    if (level != kSiberius) show_tabora("left Siberius");
    const bool forced = g.force_level == level;
    const int forced_boss = g.force_boss;
    const bool quick = forced && g.quick_tick >= 0;
    g.force_level = -1;
    g.force_boss = 0;
    g.quick_tick = -1;
    g.check_level = -1;
    // A reload after a death on the same planet is not a new landing: keep the boss as he is.
    const bool fresh = forced || !(resume != 0 && g.last_level == level);
    g.last_level = level;
    if (!fresh) return;
    // A new landing, maybe in another save: what Encore saw die before is not this game's.
    if (!forced) g_beaten.clear();

    g.armed_level = -1;
    g.armed_boss = 0;
    g.gated.clear();
    if (forced || rematch_wanted(level)) {
        g.armed_boss = forced ? forced_boss : 0;
        reset_level(level, g.armed_boss);
        g.armed_level = level;
    }
    if (forced) {
        // The moby list a restart in place makes comes from the landing's copy of the groups.
        int n = 0;
        for (int b = 1; b <= bosses_on(level); ++b) {
            if (forced_boss == 0 || forced_boss == b) n += refresh_landing(level, encore::key(level, b - 1));
        }
        if (n > 0 && verbose()) log(std::string(level_name(level)) + ": " + std::to_string(n) + " groups put back in the landing's copy");
    }
    if (quick) {
        // Checked once he could be there: if the restart in place still left him out, the planet is loaded.
        g.check_level = level;
        g.check_boss = forced_boss;
        g.check_frames = 0;
        g.check_tick = g.tick;
    }

    g.arrival = snapshot(level);
    g.have_arrival = true;
    g.boss_uid = -1;
    g.boss_seen_tick = -1;
    g.learn_pending = false;
    g.learn_boss = chosen_boss(level);
}

// Just before a moby's first update: a boss of the armed level gets its group's "done" bit cleared.
int moby_gate(void*, int slot, int phase) {
    if (phase != OPENRAC_MOBY_BEFORE || g.armed_level < 0 || slot < 0) return 0;
    const gaddr table = G(g.disc->mobys);
    if (!in_ram(table, 12)) return 0;
    const gaddr base = mem().read<std::uint32_t>(table);
    const gaddr end = mem().read<std::uint32_t>(table + 8);
    // A table that is not one (mid-load, or another build's layout) is left alone.
    if (base == 0 || end <= base || !in_ram(base, end - base) || (end - base) % kMobySize != 0) return 0;
    const gaddr m = base + static_cast<gaddr>(slot) * kMobySize;
    if (m >= end || r8(m + kMobyState) != 0) return 0;
    const int level = current_level();
    if (level != g.armed_level) return 0;
    const Boss* boss = boss_of(level, mem().read<std::uint16_t>(m + kMobyClass));
    if (boss == nullptr || !boss->gate || (g.armed_boss > 0 && boss->number != g.armed_boss)
        || !g.gated.insert(m).second) {
        return 0;
    }
    const std::uint8_t group = r8(m + kMobyGroup);
    if (group == 0xFF) return 0;
    const gaddr a = G(g.disc->groups) + static_cast<gaddr>(level * encore::kGroupsPerLevel + (group & 0x7F));
    const std::uint8_t was = r8(a);
    if (was & 0x80) {
        w8(a, static_cast<std::uint8_t>(was & 0x7F));
        notice(std::string(boss->name) + " is back for a rematch");
    } else if (verbose()) {
        log(std::string(boss->name) + ": group " + std::to_string(group & 0x7F) + " not done, nothing to clear");
    }
    return 0;
}

// Before the game records a death: if it is the planet's other boss, what the first one set is
// his, so it is learned now, before this one's own flags change.
void before_record_death(gaddr moby) {
    if (moby == 0 || !in_ram(moby, kMobySize) || g.boss_seen_tick < 0 || g.learn_pending) return;
    const Boss* boss = boss_of(current_level(), mem().read<std::uint16_t>(moby + kMobyClass));
    if (boss == nullptr || boss->number == g.learn_boss) return;
    if (learning()) {
        learn("before the next boss");
        g.learn_pending = true;
    }
}

void after_record_death(gaddr moby) {
    if (moby == 0 || !in_ram(moby, kMobySize)) return;
    const int level = current_level();
    const Boss* boss = boss_of(level, mem().read<std::uint16_t>(moby + kMobyClass));
    if (boss == nullptr) return;
    if (g.boss_seen_tick >= 0 && boss->number == g.learn_boss) return;  // another of his mobys
    const int uid = mem().read<std::int16_t>(moby + kMobyUid);
    log(std::string(boss->name) + " beaten on " + level_name(level) + " (moby " + std::to_string(uid)
        + ", group " + std::to_string(r8(moby + kMobyGroup)) + ")");
    g.boss_uid = uid >= 0 ? uid : -1;
    g.boss_seen_tick = g.tick;
    g.learn_pending = false;
    g.learn_boss = boss->number;
    const int k = encore::key(level, boss->number - 1);
    mark_beaten(k, true);
    // His own group, for the prompt in later visits and other saves (it is the level data's).
    const int group = r8(moby + kMobyGroup);
    if (boss->own && group != 0xFF && own_group(k) < 0) {
        g_learned_groups[k] = group & 0x7F;
        save_boss_groups();
        log(std::string(boss->name) + ": his own group is " + std::to_string(group & 0x7F)
            + " (the rematch prompt shows while it is done)");
    }
}

// For finding what holds a boss back: every story byte set, this planet's object groups, and
// each of its boss mobys in the moby table (or that none is there).
void dump_state() {
    const int level = current_level();
    if (level < 0 || level >= encore::kLevels) return;
    std::string line = std::string(level_name(level)) + ": story bytes set:";
    const gaddr story = G(g.disc->story);
    for (int i = 0; i < 256; ++i) {
        const std::uint8_t v = r8(story + static_cast<gaddr>(i));
        if (v == 0) continue;
        char e[16];
        std::snprintf(e, sizeof e, " %02x=%02x", i, v);
        line += e;
    }
    log(line);
    line = std::string(level_name(level)) + ": groups:";
    for (int i = 0; i < encore::kGroupsPerLevel; ++i) {
        char e[16];
        std::snprintf(e, sizeof e, " %x=%02x", i, r8(G(g.disc->groups) + static_cast<gaddr>(level * encore::kGroupsPerLevel + i)));
        line += e;
    }
    log(line);
    if (const gaddr copy = landing_groups(); copy != 0) {
        line = std::string(level_name(level)) + ": groups at landing (" + (g_landing.ok && g_landing.level == level ? "checked" : "unchecked") + "):";
        for (int i = 0; i < encore::kGroupsPerLevel; ++i) {
            char e[16];
            std::snprintf(e, sizeof e, " %x=%02x", i, r8(copy + static_cast<gaddr>(i)));
            line += e;
        }
        log(line);
    }
    {
        const gaddr a = G(g.disc->available) + kTabora;
        char e[160];
        std::snprintf(e, sizeof e, "Tabora: on the ship's map %u, visited %u%s", r8(a), r8(a + kVisited),
                      g_tabora.hidden ? " (hidden by Encore for the thief's rematch)" : "");
        log(e);
    }
    for (int b = 1; b <= bosses_on(level); ++b) {
        log(std::string(boss_name(level, b)) + ": " + (beaten(level, encore::key(level, b - 1)) ? "beaten" : "not beaten")
            + " in this save, own group " + std::to_string(own_group(encore::key(level, b - 1))));
    }
    int found = 0;
    const gaddr table = G(g.disc->mobys);
    if (in_ram(table, 12)) {
        const gaddr base = mem().read<std::uint32_t>(table);
        const gaddr end = mem().read<std::uint32_t>(table + 8);
        if (base != 0 && end > base && in_ram(base, end - base) && (end - base) % kMobySize == 0) {
            for (gaddr m = base; m < end; m += kMobySize) {
                const int cls = mem().read<std::uint16_t>(m + kMobyClass);
                const Boss* boss = boss_of(level, cls);
                if (boss == nullptr) continue;
                ++found;
                log(std::string(boss->name) + ": moby " + std::to_string(mem().read<std::int16_t>(m + kMobyUid))
                    + " class " + std::to_string(cls) + ", group " + std::to_string(r8(m + kMobyGroup))
                    + ", state " + std::to_string(r8(m + kMobyState)));
            }
        }
    }
    if (found == 0) log(std::string(level_name(level)) + ": no boss moby in the level now");
    notice("Encore: story flags and bosses written to the log");
}

// Chooses the planet's next boss for Rematch now, Quick rematch and the rematch start.
void next_boss() {
    const int level = current_level();
    if (level < 0 || level >= encore::kLevels) return;
    const int count = bosses_on(level);
    if (count < 2) {
        notice(std::string(level_name(level)) + " has one boss: " + boss_name(level, 1));
        return;
    }
    const int next = chosen_boss(level) % count + 1;
    g.chosen[level] = next;
    g.learn_boss = next;  // and Learn by hand is for him
    notice(std::string("Rematch: ") + boss_name(level, next) + " (" + std::to_string(next) + " of "
           + std::to_string(count) + ")");
}

void on_frame() {
    ++g.tick;
    if (g.notice_until >= 0 && g.tick >= g.notice_until) {
        g.mod->play_notice("");
        g.notice_until = -1;
    }
    const bool want_rematch = g.want_rematch;
    const bool want_learn = g.want_learn;
    const bool want_set_start = g.want_set_start;
    const bool want_clear_start = g.want_clear_start;
    const bool want_quick = g.want_quick;
    const bool want_next_boss = g.want_next_boss;
    g.want_rematch = g.want_learn = g.want_set_start = g.want_clear_start = g.want_quick = false;
    g.want_next_boss = false;

    if (want_next_boss) next_boss();
    if (g.want_dump) {
        g.want_dump = false;
        dump_state();
    }

    place_after_rematch();
    if (want_set_start) set_start();
    if (want_clear_start) clear_start();
    if (g.want_set_point) set_point();
    if (g.want_clear_point) clear_point();
    g.want_set_point = g.want_clear_point = false;

    if (want_learn) {
        if (!g.have_arrival) {
            notice("Learn: land on a planet first");
        } else {
            g.boss_uid = -1;  // by hand: the boss is not known, so the visit's counts too
            learn("learn key");
            g.learn_pending = true;
        }
    }
    if (want_rematch) rematch_now(false);
    if (want_quick) rematch_now(true);
    update_prompt();
    check_quick_rematch();
    // A quick rematch the game never carried out leaves no reset waiting for a later death.
    if (g.quick_tick >= 0 && g.tick - g.quick_tick > kQuickTicks) {
        g.quick_tick = -1;
        g.force_level = -1;
        g.place_level = -1;
        notice("Quick rematch: the game did not restart the level; try Rematch boss now");
    }

    if (g.boss_seen_tick >= 0 && !g.learn_pending && g.tick - g.boss_seen_tick >= kLearnDelay
        && learning()) {
        learn("boss beaten");
        g.learn_pending = true;
    }
}

// ---- OpenRAC's own menu (the ` key) ----------------------------------------------------------

// A tab "Encore" in OpenRAC's menu, the mod's only controls (function keys are often taken by
// other programs). The menu pauses the game, so a press reaches the mod when it closes.
enum MenuAction : std::uint32_t { kMenuRematch = 1, kMenuLearn = 2, kMenuSetStart = 3, kMenuClearStart = 4, kMenuQuick = 5, kMenuNextBoss = 6, kMenuDump = 7,
                                 kMenuSetPoint = 8, kMenuClearPoint = 9 };

void on_tick_boundary(std::uint32_t) {
    std::uint32_t action;
    while ((action = g.mod->take_developer_menu_action()) != 0) {
        if (action == kMenuRematch) g.want_rematch = true;  // carried out by the next tick
        if (action == kMenuLearn) g.want_learn = true;
        if (action == kMenuSetStart) g.want_set_start = true;
        if (action == kMenuClearStart) g.want_clear_start = true;
        if (action == kMenuQuick) g.want_quick = true;
        if (action == kMenuNextBoss) g.want_next_boss = true;
        if (action == kMenuDump) g.want_dump = true;
        if (action == kMenuSetPoint) g.want_set_point = true;
        if (action == kMenuClearPoint) g.want_clear_point = true;
    }
}

void add_developer_menu(openrac::Mod& mod) {
    static const openrac_developer_menu_item items[] = {
        {"Rematch boss now", nullptr, kMenuRematch, "Rematch"},
        {"Next boss on this planet", nullptr, kMenuNextBoss, "Rematch"},
        {"Quick rematch (no reload, test)", nullptr, kMenuQuick, "Rematch"},
        {"Set rematch start here", nullptr, kMenuSetStart, "Rematch"},
        {"Clear rematch start", nullptr, kMenuClearStart, "Rematch"},
        {"Set rematch point here (prompt)", nullptr, kMenuSetPoint, "Rematch"},
        {"Clear rematch point", nullptr, kMenuClearPoint, "Rematch"},
        {"Learn the boss just beaten", nullptr, kMenuLearn, "Learning"},
        {"Log story flags and bosses here", nullptr, kMenuDump, "Learning"},
    };
    if (!mod.has_developer_menu() || !mod.developer_menu("Encore", items, sizeof items / sizeof items[0])) {
        throw openrac::Error("Encore needs OpenRAC's menu tabs (mod interface 1.10 or later)");
    }
    mod.on_tick_boundary(&on_tick_boundary);
}

// ---- Swamp Monster II and the Box Breaker ----------------------------------------------------

// Swamp Monster II holds the Box Breaker pickup (class 4688) through his fight, and once it is gone
// he ends as beaten (L01_003C09C0). The pickup removes itself while the Box Breaker (item 50) is
// owned, so in a rematch he broke at once. While he is back for one, the pickup's update sees the
// item as not owned; what it gives stays given.
constexpr int kBoxBreaker = 50;
constexpr int kOozla = 1;
constexpr int kSwampMonsterII = 2;

bool swamp_monster_ii_back() {
    return g.armed_level == kOozla && current_level() == kOozla
           && (g.armed_boss == 0 || g.armed_boss == kSwampMonsterII);
}

// ---- Load ------------------------------------------------------------------------------------

void load(openrac::Mod& mod) {
    if (mod.game() != "rac2") throw openrac::Error("Encore is for Going Commando");
    for (const Disc& d : kDiscs) {
        if (mod.version() == d.version) g.disc = &d;
    }
    if (g.disc == nullptr) throw openrac::Error("Encore does not know this disc: " + std::string(mod.version()));
    if (!mod.has_play()) throw openrac::Error("Encore needs OpenRAC with mod interface 1.9 or later");

    g.mod = &mod;
    g.builtin = encore::parse(kBuiltinRecipes);
    load_learned();
    load_boss_groups();
    mod.on_settings([] {
        load_learned();
        load_boss_groups();
    });

    mod.hook<openrac::rac2::Level_Load>([](auto original, std::int32_t load, std::int32_t resume) {
        before_level_load(resume);
        const std::int32_t result = original(load, resume);
        const int level = current_level();
        if (load != 0 && level >= 0 && level < encore::kLevels) check_landing(level);
        return result;
    });
    mod.hook<openrac::rac2::Moby_RecordDeath>(
        [](auto original, std::uint32_t moby, std::int32_t flags, std::int32_t arg) {
            before_record_death(moby);
            original(moby, flags, arg);
            after_record_death(moby);
        });

    mod.hook<openrac::rac2::Planet_Unlock>([](auto original, std::int32_t level) {
        if (level == kTabora && g_tabora.hidden) {
            show_tabora("the thief beaten");
            return;
        }
        original(level);
    });

    mod.hook<openrac::rac2::Moby_BoxBreakerPickup_Update>([](auto original, std::uint32_t moby) {
        const gaddr item = G(g.disc->owned) + kBoxBreaker;
        if (!swamp_monster_ii_back() || !in_ram(item)) return original(moby);
        const std::uint8_t had = r8(item);
        w8(item, 0);
        original(moby);
        if (had != 0) w8(item, had);
    });


    try {
        mod.on_moby_update(&moby_gate);
    } catch (const openrac::Error& e) {
        mod.warn(std::string("no boss auto-reset (another mod has the moby update gate): ") + e.what()
                 + "; learned and built-in recipes still work");
    }

    mod.on_frame(&on_frame);
    mod.on_pad(&on_pad);
    g_label_ready = g_label.init(mod);
    log(g_label_ready ? "rematch prompt in Oxanium" : "rematch prompt in the game's HUD font (no overlay images here)");
    add_developer_menu(mod);

    log(std::string("ready on ") + g.disc->version + ": dev options " + (dev() ? "on" : "off") + ", rematch '" + rematch_setting()
        + "', " + std::to_string(g.learned.size()) + " planets learned");
}

}  // namespace

OPENRAC_MOD_CPP("encore", "0.5.21", load)
