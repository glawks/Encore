// SPDX-License-Identifier: GPL-3.0-or-later
// The built mod in a fake OpenRAC playing Up Your Arsenal: landings (Level_GiveItems, then the
// landing's copy of the groups), leaving (Level_Load), restarts in place, boss deaths.
#include <dlfcn.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "gameplay_file.hpp"
#include "openrac/openrac_mod.h"

static int failures = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                 \
        } else {                                                        \
            std::printf("PASS %s\n", #cond);                            \
        }                                                               \
    } while (0)

// PAL's places. The level's program moves its own by MOVED, as another level than Veldin does. NTSC-U's
// Veldin has them 0x80 on, so there the move is that much less and they land in the same places.
constexpr uint32_t MOVED = 0x400;
static uint32_t moved = MOVED;
constexpr uint32_t STORY = 0x1426E0, MAP = 0x1D545C, GROUPS = 0x1BBC40, COUNTS = 0x1BBE90, PACKED = 0x1D4B54;
constexpr uint32_t HERO = 0x1A4C60, FLUSH = 0x1A71D2, VEHICLE = 0x1A65C0;
constexpr uint32_t MOBYS = 0x1E001C + MOVED, LIVE = 0x236B90 + MOVED, SAVED = 0x237800 + MOVED, LANDING = 0x1DFE80 + MOVED;
constexpr uint32_t TABLE = 0x800000, FILE_AT = 0x1000000;

static std::vector<uint8_t> memory(32u << 20);
static std::map<std::string, std::string> settings;
static std::map<std::string, void*> hooks;
static std::vector<std::pair<openrac_frame_fn, void*>> frames;
static std::pair<openrac_tick_boundary_fn, void*> boundary{};
static std::vector<uint32_t> menu_actions;
static int travelled = -2;
static uint32_t loads = 1;
static bool gate = false;
static std::string hud_line;
static float hero_at[3] = {1, 2, 3};

template <class T> static void poke(uint32_t a, T v) { std::memcpy(&memory[a], &v, sizeof v); }
template <class T> static T peek(uint32_t a) { T v; std::memcpy(&v, &memory[a], sizeof v); return v; }
static uint8_t& story(int off) { return memory[STORY + off]; }
static uint8_t& group(int level, int n) { return memory[GROUPS + level * 16 + n]; }
static uint8_t& count(int level, int uid) { return memory[COUNTS + level * 0x400 + (uid >> 1)]; }

static int next_level = 0;
static int32_t level_load_original() { poke<int32_t>(MAP, next_level); return 1; }
static void give_items_original() {}
static void record_death_original(uint32_t, int32_t, int32_t) {}

static void tick(int n = 1) {
    for (int i = 0; i < n; ++i) for (auto& [fn, user] : frames) fn(user);
}
static void menu(uint32_t action) {
    menu_actions.push_back(action);
    boundary.first(boundary.second, 0);
    tick();
}
static void place(int slot, int oclass, int grp, int uid) {
    const uint32_t m = TABLE + slot * 0x100u;
    std::memset(&memory[m], 0, 0x100);
    poke<uint16_t>(m + 0xAA, static_cast<uint16_t>(oclass));
    poke<uint8_t>(m + 0xB0, static_cast<uint8_t>(grp));
    poke<int16_t>(m + 0xB2, static_cast<int16_t>(uid));
    poke<uint32_t>(MOBYS, TABLE);
    poke<uint32_t>(MOBYS + 8, TABLE + 8 * 0x100u);
}

// A level's program starts: its packed file in memory, the items given, then the landing's copy.
static void start(int level, const std::vector<encore_test::Moby>& mobys) {
    poke<int32_t>(MAP, level);
    const auto packed = encore_test::wad(encore_test::gameplay_file(mobys));
    std::copy(packed.begin(), packed.end(), memory.begin() + FILE_AT);
    poke<uint32_t>(PACKED, mobys.empty() ? 0 : FILE_AT);
    reinterpret_cast<void (*)()>(hooks.at("rac3.level.give_items"))();
    std::memcpy(&memory[LANDING], &memory[GROUPS + level * 16], 16);
    std::memset(&memory[FILE_AT], 0xCC, packed.size());  // the game reuses it
    std::memset(&memory[TABLE], 0, 0x800);
    ++loads;
    int slot = 0;
    for (const auto& m : mobys) place(slot++, m.oclass, m.group, m.uid);
    tick();
}
static void travel(int level, const std::vector<encore_test::Moby>& mobys) {
    next_level = level;
    reinterpret_cast<int32_t (*)()>(hooks.at("rac3.level.load"))();
    start(level, mobys);
}
static void die(uint32_t slot) {
    reinterpret_cast<void (*)(uint32_t, int32_t, int32_t)>(hooks.at("rac3.moby.record_death"))(TABLE + slot * 0x100, 0, 3);
}

int main(int argc, char** argv) {
    if (argc < 3) return 2;  // the library, the disc
    if (std::string(argv[2]) == "ntsc") moved = MOVED - 0x80;
    void* lib = dlopen(argv[1], RTLD_NOW);
    if (!lib) { std::printf("dlopen: %s\n", dlerror()); return 2; }
    auto load = reinterpret_cast<int (*)(const openrac_api*, openrac_mod*)>(dlsym(lib, "openrac_mod_load"));

    static openrac_api api{};
    api.size = sizeof api;
    api.api_major = OPENRAC_MOD_API_MAJOR;
    api.api_minor = 60;
    api.game = "rac3";
    api.version = argv[2];
    api.memory = memory.data();
    api.relocate_data = [](openrac_gaddr a) { return a; };
    api.relocate_level_data = [](int level, openrac_gaddr a) { return level == 1 ? a + moved : 0u; };
    api.log = [](openrac_mod*, int, const char* t) { std::printf("  [log] %s\n", t); };
    api.fail = [](openrac_mod*, const char* r) { std::printf("  [fail] %s\n", r); };
    api.setting_bool = [](openrac_mod*, const char* k) { return settings[k] == "true" ? 1 : 0; };
    api.setting_string = [](openrac_mod*, const char* k) { return settings[k].c_str(); };
    api.setting_set_string = [](openrac_mod*, const char* k, const char* v) { settings[k] = v; return OPENRAC_HOOK_OK; };
    api.on_settings = [](openrac_mod*, openrac_frame_fn, void*) { return OPENRAC_HOOK_OK; };
    api.hook = [](openrac_mod*, const char* name, const char*, void* repl, void** original) {
        hooks[name] = repl;
        const std::string n = name;
        *original = n == "rac3.level.load"         ? reinterpret_cast<void*>(&level_load_original)
                    : n == "rac3.level.give_items" ? reinterpret_cast<void*>(&give_items_original)
                                                   : reinterpret_cast<void*>(&record_death_original);
        return OPENRAC_HOOK_OK;
    };
    api.on_frame = [](openrac_mod*, openrac_frame_fn fn, void* u) { frames.push_back({fn, u}); return 0; };
    api.on_pad = [](openrac_mod*, openrac_pad_fn, void*) { return 0; };
    api.play_status = [](openrac_play_status* s) {
        s->phase = OPENRAC_PLAY_PLAYING; s->level = peek<int32_t>(MAP); s->loads = loads; return OPENRAC_HOOK_OK;
    };
    api.play_travel = [](openrac_mod*, int level) { travelled = level; return OPENRAC_HOOK_OK; };
    api.play_notice = [](openrac_mod*, const char*) { return OPENRAC_HOOK_OK; };
    api.on_moby_update = [](openrac_mod*, openrac_moby_update_fn, void*) { gate = true; return OPENRAC_HOOK_OK; };
    api.developer_menu = [](openrac_mod*, const char*, const openrac_developer_menu_item*, uint32_t) { return OPENRAC_HOOK_OK; };
    api.take_developer_menu_action = [](openrac_mod*) -> uint32_t {
        if (menu_actions.empty()) return 0;
        const uint32_t a = menu_actions.front();
        menu_actions.erase(menu_actions.begin());
        return a;
    };
    api.developer_menu_set_label = [](openrac_mod*, uint32_t, const char*) { return OPENRAC_HOOK_OK; };
    api.hero_pose = [](openrac_pose* p) {
        std::copy(hero_at, hero_at + 3, p->position);
        p->level = peek<int32_t>(MAP);
        return OPENRAC_HOOK_OK;
    };
    api.hero_place = [](openrac_mod*, const float*, float, uint32_t) { return OPENRAC_HOOK_REFUSED; };  // as on rac3
    api.hud_text_set = [](openrac_mod*, const openrac_hud_text* l, int n) { hud_line = n > 0 && l ? l[0].text : ""; return OPENRAC_HOOK_OK; };
    api.button_label = [](openrac_mod*, uint32_t, char* out, uint32_t n) { std::snprintf(out, n, "X"); return int(OPENRAC_BUTTONS_LETTERS); };
    api.prop_create = [](openrac_mod*, const char*) { static int made = 0; return made++; };
    api.prop_pose = [](openrac_mod*, int, const openrac_prop_pose*) { return OPENRAC_HOOK_OK; };
    api.prop_hide = [](openrac_mod*, int, int) { return OPENRAC_HOOK_OK; };
    api.prop_remove = [](openrac_mod*, int) { return OPENRAC_HOOK_OK; };
    api.overlay_image_create = [](openrac_mod*, const openrac_overlay_image*) { return 0; };
    api.overlay_image_destroy = [](openrac_mod*, int) { return OPENRAC_HOOK_OK; };
    api.on_overlay_phases = [](openrac_mod*, openrac_overlay_fn, void*, uint32_t) { return int(OPENRAC_HOOK_UNKNOWN); };
    api.on_tick_boundary = [](openrac_mod*, openrac_tick_boundary_fn fn, void* u) { boundary = {fn, u}; return OPENRAC_HOOK_OK; };

    static char handle[64];
    CHECK(load(&api, reinterpret_cast<openrac_mod*>(handle)) == 0);
    CHECK(hooks.size() == 3 && !gate);  // rac3's hook points only, and the moby gate left to others

    // 1. Daxx, landed on with its boss beaten: nothing changes until a rematch is asked for.
    const std::vector<encore_test::Moby> daxx = {{100, 3, 2, 1, {}}, {6675, 61, 6, 1, {}}};
    group(5, 6) = 0x80;
    group(5, 2) = 0x80;
    count(5, 61) = 0x15;  // uid 61 in the high nibble; 60's count in the low one
    start(5, daxx);
    CHECK(group(5, 6) == 0x80 && count(5, 61) == 0x15);
    // Rematch: his group and count are found in the level's data and put back before the landing's
    // copy is made; the rest of the planet stays as it was.
    menu(1);
    CHECK(travelled == 5);
    travel(5, daxx);
    CHECK(group(5, 6) == 0 && memory[LANDING + 6] == 0 && count(5, 61) == 0x05);
    CHECK(group(5, 2) == 0x80 && memory[LANDING + 2] == 0x80);
    // Leaving without beating him: the save has its win back.
    travel(8, {});
    CHECK(group(5, 6) == 0x80 && count(5, 61) == 0x15);

    // 2. Quick rematch: the resets at once (the restart in place runs no hook), the landing's copy and
    // both killed lists put right, then the game's own respawn request.
    travel(5, daxx);
    CHECK(memory[LANDING + 6] == 0x80);
    memory[LIVE + 0x464 + 61] = 8;
    memory[SAVED + 0x464 + 61] = 8;
    memory[SAVED + 0x464 + 3] = 4;  // another moby, killed this visit
    travelled = -2;
    menu(5);
    CHECK(travelled == -2 && memory[FLUSH] == 1);
    CHECK(group(5, 6) == 0 && memory[LANDING + 6] == 0 && count(5, 61) == 0x05);
    CHECK(memory[LIVE + 0x464 + 61] == 0 && memory[SAVED + 0x464 + 61] == 0 && memory[SAVED + 0x464 + 3] == 4);
    memory[FLUSH] = 0;  // the restart clears the hero's struct
    tick(30);
    CHECK(travelled == -2);  // he is there: no planet reload
    // He is beaten again: a while later the save is whole, and stays so on leaving.
    die(1);
    group(5, 6) = 0x80;
    tick(15 * 60 + 2);
    CHECK(count(5, 61) == 0x15);
    group(5, 9) = 0x80;  // new progress after it
    travel(8, {});
    CHECK(group(5, 6) == 0x80 && group(5, 9) == 0x80);

    // 3. Not back after a restart in place: the planet is loaded. Not on a ride (a moby's address).
    travel(5, daxx);
    poke<uint32_t>(VEHICLE, 0x812300);
    menu(5);
    CHECK(memory[FLUSH] == 0);
    poke<uint32_t>(VEHICLE, 0);
    menu(5);
    CHECK(memory[FLUSH] == 1);
    memory[FLUSH] = 0;
    place(1, 100, 1, 1);
    travelled = -2;
    tick(30);
    CHECK(travelled == 5);
    travel(8, {});

    // 4. Tyhrranosis: the story bytes, and the group his variables name.
    const std::vector<encore_test::Moby> tyhrranosis = {{6623, 40, -1, 4, {{0xD5C, 11}}}};
    story(0x3C) = 0x08;
    story(0x3D) = 1;
    group(9, 11) = 0x80;
    count(9, 40) = 0x01;
    travel(9, tyhrranosis);
    menu(1);
    travel(9, tyhrranosis);
    CHECK(story(0x3C) == 0 && story(0x3D) == 0 && group(9, 11) == 0 && count(9, 40) == 0);
    travel(8, {});
    CHECK(story(0x3C) == 8 && story(0x3D) == 1 && group(9, 11) == 0x80 && count(9, 40) == 1);

    // 5. Holostar: asked for on Ratchet's part, fought on Clank's.
    story(0x32) = story(0xC2) = 1;
    group(23, 1) = group(23, 2) = 0x80;
    travel(13, {});
    travelled = -2;
    menu(5);  // quick or not, it needs the other level
    CHECK(travelled == 23 && memory[FLUSH] == 0);
    travel(23, {{7129, 9, -1, 0, {}}, {7016, 10, -1, 0, {{0x14, 1}, {0x18, 2}}}});
    CHECK(story(0x32) == 0 && story(0xC2) == 0 && group(23, 1) == 0 && group(23, 2) == 0);
    travel(13, {});
    CHECK(story(0x32) == 1 && group(23, 2) == 0x80);

    // 6. The final fight: Nefarious's end is not the fight's, so nothing is given back before the
    // Biobliterator's.
    const std::vector<encore_test::Moby> last = {{6909, 20, 3, 1, {}}, {6554, 21, 4, 1, {}}, {7552, 22, 3, 1, {}}};
    story(0x2F) = 1;
    group(20, 3) = group(20, 4) = 0x80;
    travel(20, last);
    menu(1);
    travel(20, last);
    CHECK(story(0x2F) == 0 && group(20, 3) == 0 && group(20, 4) == 0);
    die(0);
    tick(20 * 60);
    CHECK(group(20, 4) == 0);
    die(1);
    tick(15 * 60 + 2);
    CHECK(group(20, 4) == 0x80 && story(0x2F) == 1);

    // 7. Another save loaded from the title in the middle of a rematch: nothing of the first is put in it.
    travel(5, daxx);
    menu(1);
    travel(5, daxx);
    CHECK(group(5, 6) == 0);
    start(8, {});
    travel(4, {});
    CHECK(group(5, 6) == 0);

    // 8. The prompt at a rematch point (the player's own), only while beaten in this save.
    travel(5, daxx);
    menu(8);
    CHECK(settings["learned_rac3"] == "5:r1.00/2.00/3.00" && settings["learned"].empty());
    tick();
    CHECK(hud_line.empty());
    group(5, 6) = 0x80;
    tick();
    CHECK(hud_line == "Press X to fight the Daxx gunship again");

    // 9. Unreadable level data: no crash, his story bytes still go back.
    travel(16, {{6666, 1, 1, 1, {}}});
    story(0x28) = 1;
    menu(1);
    travel(16, {});
    CHECK(story(0x28) == 0);

    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
