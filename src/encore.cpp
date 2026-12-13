// SPDX-License-Identifier: GPL-3.0-or-later
// Encore (native): fight Going Commando's bosses again, as often as you like (README.md).
//
// Three ways a boss is brought back, on a planet chosen in the settings or by "Rematch now":
//   1. Recipes (recipes.hpp): as the level starts loading, the boss's progress flags are put back
//      to their values from before the fight. Snivelak's and the Mothership's are built in; others
//      are learned when the player beats the boss, or pasted into kBuiltinRecipes.
//   2. The boss's own group: Oozla's, Endako's and Yeedil's bosses look, on their first update, at
//      their object group's "done" bit (g_moby_group_flags[(moby[0xB0] & 0x7F) + level * 16] &
//      0x80) and remove themselves when it is set. The mod watches each moby's first update and
//      clears that bit just before it for the bosses' classes, so no recipe is needed for them.
//   3. Rematch now (OpenRAC's menu's Encore tab, a key, a pad combination, or the pause menu's
//      Options > Boss rematch): arms
//      the planet you are on and reloads it at once with play_travel.
#include <cstdint>
#include <set>
#include <string>
#include <vector>

#include "openrac/games/rac2.hpp"
#include "openrac/mod.hpp"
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
};

constexpr Disc kDiscs[] = {
    {"ntsc", 0x001395B8u, 0x001A79F0u, 0x0019B2E8u, 0x0019B4A8u, 0x001B1B5Cu},
    {"pal", 0x00139638u, 0x001A7A78u, 0x0019B368u, 0x0019B528u, 0x001B1B5Cu},
    {"ntsc2", 0x001395B8u, 0x001A79F8u, 0x0019B2E8u, 0x0019B4A8u, 0x001B1ADCu},
};

constexpr gaddr kMobySize = 0x100;
constexpr gaddr kMobyState = 0x20;  // u8, 0 until its first update
constexpr gaddr kMobyGroup = 0xB0;  // u8, its object group, 0xFF none
constexpr gaddr kMobyUid = 0xB2;    // i16
constexpr gaddr kMobyClass = 0xAA;  // u16

// Built in. Snivelak: proven by OpenRAC's save editor (story byte 0x83, 2 = beaten). Damosel Orbit:
// the Mothership's end (mothership_destroy_parts, L23_00416388) sets story bytes 0xA1 and 0x88.
// To ship more bosses, add a player's "Learned bosses" text here, after a ';'.
constexpr const char* kBuiltinRecipes = "16:s83=00;23:s88=00,sa1=00";

// Boss classes per level (rac2-decomp docs/game/moby-dispatch.tsv and the bosses' update code).
// A first update of one is where its group bit is cleared; a death of one starts learning.
// `gate`: its update reads its own group's "done" bit at its first update and removes itself when
// set (read in the decompiled code), so clearing that bit brings it back with no recipe.
struct Boss {
    int level;
    int oclass;
    const char* name;
    bool gate;
};

constexpr Boss kBosses[] = {
    {1, 2644, "Swamp Monster II", true},   // L01_003C09C0: reads and marks its group
    {1, 2701, "Swamp Monster I", true},    // L01_003CC930: reads its group
    {1, 2702, "Swamp Monster I", false},
    {3, 3210, "Endako boss", true},        // L03_003F4638 / 003F5590: reads and marks its group
    {7, 3679, "Siberius boss", false},
    {16, 3961, "Thug Leader", false},      // story byte 0x83 (built-in recipe)
    {20, 4509, "Yeedil boss", false},
    {20, 4576, "Yeedil boss", false},
    {23, 3967, "Mothership", false},       // story bytes 0xA1, 0x88 (built-in recipe)
};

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

struct State {
    openrac::Mod* mod = nullptr;
    const Disc* disc = nullptr;
    encore::Recipes builtin;
    encore::Recipes learned;

    long tick = 0;
    int last_level = -1;
    int armed_level = -1;  // the level whose bosses' group bits are cleared at their first update
    int force_level = -1;  // Rematch now: the level to reset at its next load, whatever the setting
    std::set<gaddr> gated;  // mobys already handled this load

    encore::Snapshot arrival;
    bool have_arrival = false;
    int boss_uid = -1;
    long boss_seen_tick = -1;
    bool learn_pending = false;

    bool pad_learn = false;
    bool pad_rematch = false;
    bool select_was = false;

    long notice_until = -1;
};

State g;

openrac::Memory mem() { return g.mod->memory(); }

std::uint8_t r8(gaddr a) { return mem().read<std::uint8_t>(a); }
void w8(gaddr a, std::uint8_t v) { mem().write<std::uint8_t>(a, v); }

bool verbose() { return g.mod->setting<bool>("verbose"); }

void log(const std::string& text) { g.mod->info(text); }

void notice(const std::string& text) {
    log(text);
    if (g.mod->play_notice(text)) {
        g.notice_until = g.tick + kNoticeTicks;
    }
}

int current_level() { return mem().read<std::int32_t>(g.disc->map); }

bool rematch_wanted(int level) {
    const std::string choice = g.mod->setting<std::string>("rematch");
    if (choice == "off") return false;
    if (choice == "all") return true;
    return choice == std::to_string(level);
}

void load_learned() { g.learned = encore::parse(g.mod->setting<std::string>("learned")); }

// ---- Recipes ---------------------------------------------------------------------------------

int apply(int level, const encore::Recipe& recipe) {
    int n = 0;
    char line[96];
    for (const auto& [off, value] : recipe.story) {
        const gaddr a = g.disc->story + static_cast<gaddr>(off);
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
        const gaddr a = g.disc->groups + static_cast<gaddr>(level * encore::kGroupsPerLevel + group);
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
        const gaddr a = g.disc->counts + static_cast<gaddr>(level * encore::kCountsPerLevel + (uid >> 1));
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

void reset_level(int level) {
    int n = 0;
    if (auto it = g.builtin.find(level); it != g.builtin.end()) n += apply(level, it->second);
    if (auto it = g.learned.find(level); it != g.learned.end()) n += apply(level, it->second);
    if (n > 0) log(std::string(level_name(level)) + ": boss reset for a rematch (" + std::to_string(n) + " flags put back)");
}

// ---- Learning --------------------------------------------------------------------------------

encore::Snapshot snapshot(int level) {
    encore::Snapshot s;
    s.level = level;
    const auto& m = mem();
    std::memcpy(s.story, m.pointer(g.disc->story), encore::kStorySize);
    std::memcpy(s.groups, m.pointer(g.disc->groups + static_cast<gaddr>(level * encore::kGroupsPerLevel)), encore::kGroupsPerLevel);
    std::memcpy(s.counts, m.pointer(g.disc->counts + static_cast<gaddr>(level * encore::kCountsPerLevel)), encore::kCountsPerLevel);
    return s;
}

void learn(const char* reason) {
    if (!g.have_arrival) return;
    const int level = g.arrival.level;
    const encore::Recipe found = encore::diff(g.arrival, snapshot(level), g.boss_uid);
    encore::Recipe& recipe = g.learned[level];
    const int added = encore::merge(recipe, found);
    if (recipe.empty()) g.learned.erase(level);
    if (added == 0) {
        if (verbose()) log(std::string(level_name(level)) + ": " + reason + ": nothing new to learn");
        return;
    }
    const std::string text = encore::serialize(g.learned);
    if (g.mod->set_setting("learned", text)) {
        notice(std::string(level_name(level)) + ": boss learned (" + std::to_string(added) + " flags)");
    } else {
        g.mod->warn(std::string(level_name(level)) + ": learned " + std::to_string(added)
                    + " flags but could not save them (the setting may be too long)");
    }
    if (verbose()) log("learned: " + text);
}

// ---- Rematch now -----------------------------------------------------------------------------

void rematch_now() {
    const openrac_play_status status = g.mod->play_status();
    if (status.phase != OPENRAC_PLAY_PLAYING && status.phase != OPENRAC_PLAY_MENU
        && status.phase != OPENRAC_PLAY_SCENE) {
        notice("Rematch: not while the level is loading");
        return;
    }
    const int level = current_level();
    if (level < 0 || level >= encore::kLevels) return;
    // Take what this visit set before leaving, as the load would.
    if (g.learn_pending && g.mod->setting<bool>("learn")) {
        learn("before the rematch");
        g.learn_pending = false;
    }
    g.force_level = level;
    const int result = g.mod->play_travel(level);
    if (result != OPENRAC_HOOK_OK) {
        g.force_level = -1;
        notice(result == OPENRAC_HOOK_TAKEN ? "Rematch: a level change is already on its way"
                                            : "Rematch: OpenRAC refused to reload the level here");
        return;
    }
    log(std::string(level_name(level)) + ": rematch now, reloading the level");
}

// ---- Hooks -----------------------------------------------------------------------------------

void before_level_load(int resume) {
    const int level = current_level();
    if (level < 0 || level >= encore::kLevels) return;

    if (g.learn_pending && g.have_arrival && g.mod->setting<bool>("learn")) learn("on leaving");

    const bool forced = g.force_level == level;
    g.force_level = -1;
    // A reload after a death on the same planet is not a new landing: keep the boss as he is.
    const bool fresh = forced || !(resume != 0 && g.last_level == level);
    g.last_level = level;
    if (!fresh) return;

    g.armed_level = -1;
    g.gated.clear();
    if (forced || rematch_wanted(level)) {
        reset_level(level);
        g.armed_level = level;
    }

    g.arrival = snapshot(level);
    g.have_arrival = true;
    g.boss_uid = -1;
    g.boss_seen_tick = -1;
    g.learn_pending = false;
}

// Just before a moby's first update: a boss of the armed level gets its group's "done" bit cleared.
int moby_gate(void*, int slot, int phase) {
    if (phase != OPENRAC_MOBY_BEFORE || g.armed_level < 0 || slot < 0) return 0;
    const gaddr base = mem().read<std::uint32_t>(g.disc->mobys);
    const gaddr end = mem().read<std::uint32_t>(g.disc->mobys + 8);
    const gaddr m = base + static_cast<gaddr>(slot) * kMobySize;
    if (base == 0 || m >= end || r8(m + kMobyState) != 0) return 0;
    const int level = current_level();
    if (level != g.armed_level) return 0;
    const Boss* boss = boss_of(level, mem().read<std::uint16_t>(m + kMobyClass));
    if (boss == nullptr || !boss->gate || !g.gated.insert(m).second) return 0;
    const std::uint8_t group = r8(m + kMobyGroup);
    if (group == 0xFF) return 0;
    const gaddr a = g.disc->groups + static_cast<gaddr>(level * encore::kGroupsPerLevel + (group & 0x7F));
    const std::uint8_t was = r8(a);
    if (was & 0x80) {
        w8(a, static_cast<std::uint8_t>(was & 0x7F));
        notice(std::string(boss->name) + " is back for a rematch");
    } else if (verbose()) {
        log(std::string(boss->name) + ": group " + std::to_string(group & 0x7F) + " not done, nothing to clear");
    }
    return 0;
}

void after_record_death(gaddr moby) {
    if (moby == 0) return;
    const int level = current_level();
    const Boss* boss = boss_of(level, mem().read<std::uint16_t>(moby + kMobyClass));
    if (boss == nullptr || g.boss_seen_tick >= 0) return;
    const int uid = mem().read<std::int16_t>(moby + kMobyUid);
    log(std::string(boss->name) + " beaten on " + level_name(level) + " (moby " + std::to_string(uid)
        + ", group " + std::to_string(r8(moby + kMobyGroup)) + ")");
    g.boss_uid = uid >= 0 ? uid : -1;
    g.boss_seen_tick = g.tick;
}

// ---- Input -----------------------------------------------------------------------------------

bool key_pressed(const char* setting) {
    const std::string binds = g.mod->setting<std::string>(setting);
    const openrac::Input input = g.mod->input();
    for (const std::string& name : encore::split(binds, ',')) {
        const int bind = openrac::bind_from_name(name);
        if (bind != 0 && input.pressed(bind)) return true;
    }
    return false;
}

// L2 + R2 held, Select pressed: learn. L1 + R1 held, Select pressed: rematch now. The Select press
// is taken out of the report, so the game's map does not open.
void on_pad(int port, std::uint8_t* report, int size) {
    if (port != 0 || size < 2) return;
    const std::uint16_t word = static_cast<std::uint16_t>(report[0] | (report[1] << 8));
    const std::uint16_t held = static_cast<std::uint16_t>(~word);  // a bit is clear while held
    const bool select = (held & OPENRAC_PAD_SELECT) != 0;
    const bool learn_combo = (held & OPENRAC_PAD_L2) && (held & OPENRAC_PAD_R2);
    const bool rematch_combo = (held & OPENRAC_PAD_L1) && (held & OPENRAC_PAD_R1);
    if (select && !g.select_was) {
        if (learn_combo) g.pad_learn = true;
        else if (rematch_combo) g.pad_rematch = true;
    }
    g.select_was = select;
    if (select && (learn_combo || rematch_combo)) {
        report[0] = static_cast<std::uint8_t>(report[0] | OPENRAC_PAD_SELECT);  // not held
    }
}

void on_frame() {
    ++g.tick;
    if (g.notice_until >= 0 && g.tick >= g.notice_until) {
        g.mod->play_notice("");
        g.notice_until = -1;
    }
    const bool want_rematch = key_pressed("rematch_key") || g.pad_rematch;
    const bool want_learn = key_pressed("learn_key") || g.pad_learn;
    g.pad_rematch = g.pad_learn = false;

    if (want_learn) {
        if (!g.have_arrival) {
            notice("Learn: land on a planet first");
        } else {
            g.boss_uid = -1;  // by hand: the boss is not known, so the visit's counts too
            learn("learn key");
            g.learn_pending = true;
        }
    }
    if (want_rematch) rematch_now();

    if (g.boss_seen_tick >= 0 && !g.learn_pending && g.tick - g.boss_seen_tick >= kLearnDelay
        && g.mod->setting<bool>("learn")) {
        learn("boss beaten");
        g.learn_pending = true;
    }
}

// ---- The pause menu --------------------------------------------------------------------------

openrac::UiContent page_content() {
    openrac::UiContent c;
    c.title = "Boss rematch";
    const int level = current_level();
    const bool known = g.builtin.count(level) != 0 || g.learned.count(level) != 0;
    bool gated = false;
    for (const Boss& b : kBosses) gated = gated || (b.level == level && b.gate);
    c.items.push_back(openrac::UiItem::button("Rematch boss now"));
    c.items.push_back(openrac::UiItem::text(
        known || gated ? std::string("Boss known on ") + level_name(level)
                       : std::string("No boss known on ") + level_name(level) + " yet"));
    return c;
}

void on_page(const openrac::UiPage& page, const openrac::UiEvent& event) {
    if (event.is(OPENRAC_UI_SHOW)) {
        page.set(page_content());
    } else if (event.is(OPENRAC_UI_CHOOSE) && event.item() == 0) {
        page.confirm("Reload the planet and fight its boss again?", 1);
    } else if (event.is(OPENRAC_UI_ANSWER) && event.tag() == 1 && event.value() == 1) {
        rematch_now();
    }
}

// ---- OpenRAC's own menu (the ` key) ----------------------------------------------------------

// A tab "Encore" in OpenRAC's menu: the same two actions as the keys, for players whose function
// keys another program takes. The menu pauses the game, so a press reaches the mod when it closes.
enum MenuAction : std::uint32_t { kMenuRematch = 1, kMenuLearn = 2 };

void on_tick_boundary(std::uint32_t) {
    std::uint32_t action;
    while ((action = g.mod->take_developer_menu_action()) != 0) {
        if (action == kMenuRematch) g.pad_rematch = true;  // carried out by the next tick
        if (action == kMenuLearn) g.pad_learn = true;
    }
}

void add_developer_menu(openrac::Mod& mod) {
    static const openrac_developer_menu_item items[] = {
        {"Rematch boss now", "F8", kMenuRematch, "Rematch"},
        {"Learn the boss just beaten", "F9", kMenuLearn, "Learning"},
    };
    if (!mod.has_developer_menu() || !mod.developer_menu("Encore", items, 2)) {
        mod.warn("no tab in OpenRAC's menu on this port: use the keys or the pause menu");
        return;
    }
    mod.on_tick_boundary(&on_tick_boundary);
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
    mod.on_settings([] { load_learned(); });

    mod.hook<openrac::rac2::Level_Load>([](auto original, std::int32_t load, std::int32_t resume) {
        before_level_load(resume);
        return original(load, resume);
    });
    mod.hook<openrac::rac2::Moby_RecordDeath>(
        [](auto original, std::uint32_t moby, std::int32_t flags, std::int32_t arg) {
            original(moby, flags, arg);
            after_record_death(moby);
        });

    try {
        mod.on_moby_update(&moby_gate);
    } catch (const openrac::Error& e) {
        mod.warn(std::string("no boss auto-reset (another mod has the moby update gate): ") + e.what()
                 + "; learned and built-in recipes still work");
    }

    mod.on_pad(&on_pad);
    mod.on_frame(&on_frame);
    add_developer_menu(mod);

    if (mod.has_pause_items()) {
        const openrac::UiPage page = mod.ui_page(&on_page);
        mod.ui_pause_item("Boss rematch", page);
    } else {
        mod.warn("this OpenRAC has no pause menu items: use the Rematch key instead");
    }

    log(std::string("ready on ") + g.disc->version + ": rematch '" + mod.setting<std::string>("rematch")
        + "', " + std::to_string(g.learned.size()) + " planets learned");
}

}  // namespace

OPENRAC_MOD_CPP("encore", "0.3.0", load)
