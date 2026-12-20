// SPDX-License-Identifier: GPL-3.0-or-later
// Loads the built mod library into a fake OpenRAC (a game memory of zeros, the hooks and callbacks
// it asks for, a pretend moby table) and plays the scenarios the real game would: landing on a
// planet, a boss's first update, a boss's death, the Rematch now key, the pause menu.
#include <dlfcn.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "openrac/keys.h"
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

// NTSC-U v1.01's places (src/encore.cpp).
constexpr uint32_t STORY = 0x1395B8, MAP = 0x1A79F0, GROUPS = 0x19B2E8, COUNTS = 0x19B4A8, MOBYS = 0x1B1B5C;
constexpr uint32_t TABLE = 0x00800000;  // where the pretend moby table lives
constexpr uint32_t LANDING = 0x1B1CE0;   // g_class_l00_flags_table: the groups as at the last full load

static std::vector<uint8_t> memory(32u << 20);
static std::map<std::string, std::string> settings = {
    {"rematch", "off"}, {"learn", "true"}, {"learn_key", "F9"}, {"rematch_key", "F8"},
    {"learned", ""}, {"verbose", "true"}, {"dev", "true"}, {"boss_groups", ""},
};
static std::map<std::string, void*> hooks;
static std::vector<std::pair<openrac_frame_fn, void*>> frames;
static std::pair<openrac_pad_fn, void*> pad{};
static openrac_moby_update_fn gate = nullptr;
static openrac_ui_fn page_fn = nullptr;
static void* page_user = nullptr;
static std::string hud_line;
static int props_made = 0, props_shown = 0;
static std::map<int, bool> prop_visible;
static float glow_tint[4];
static int button_kind = OPENRAC_BUTTONS_PLAYSTATION;
static std::string pause_label, notice_text, last_question;
static int travelled = -2, phase = OPENRAC_PLAY_PLAYING;
static openrac_input input_state{};
static std::vector<uint32_t> menu_actions;
static std::vector<std::string> menu_rows;
static std::pair<openrac_tick_boundary_fn, void*> boundary{};
static uint32_t loads = 1;
static float hero_at[4] = {12.5f, -40.25f, 7.0f, 1.5f};  // where hero_pose says the hero stands
static float hero_speed = 0;  // his velocity's x, as hero_pose says
static float placed[4] = {0, 0, 0, 0};
static uint32_t placed_flags = 0;
static int places = 0, place_refusals = 0;

template <class T> static void poke(uint32_t a, T v) { std::memcpy(&memory[a], &v, sizeof v); }
template <class T> static T peek(uint32_t a) { T v; std::memcpy(&v, &memory[a], sizeof v); return v; }

// A full load copies the planet's groups aside; the moby list (a restart in place too) comes from that.
static bool landing_copies = true;  // false: the copy is not where Encore looks (another build)
static int32_t level_load_original(int32_t load, int32_t) {
    if (load != 0 && landing_copies) std::memcpy(&memory[LANDING], &memory[GROUPS + peek<int32_t>(MAP) * 16], 16);
    return 1;
}
static void record_death_original(uint32_t, int32_t, int32_t) {}
static int unlocked = -1;
static void planet_unlock_original(int32_t level) { unlocked = level; }
// The game's texts: id 0x123 is the end screen's Timewarp choice, 0x7F10 the port's first slot.
static constexpr uint32_t kTextAt = 0x300000, kSlotAt = 0x301000;
static int32_t text_original(int32_t id) { return id == 0x7F10 ? int32_t(kSlotAt) : int32_t(kTextAt); }
// The Box Breaker pickup: it removes itself while item 50 is owned.
static bool pickup_removed = false;
static void pickup_original(uint32_t) { pickup_removed = memory[0x1A7AF8 + 50] != 0; }

static void load_level(int level, int resume = 0) {
    poke<int32_t>(MAP, level);
    auto fn = reinterpret_cast<int32_t (*)(int32_t, int32_t)>(hooks.at("rac2.level.load"));
    fn(resume != 0 ? 0 : 1, resume);  // a restart in place (a resume) loads no files
}

static void tick(int n = 1) {
    for (int i = 0; i < n; ++i) {
        for (auto& [fn, user] : frames) fn(user);
        std::memset(input_state.keys, 0, sizeof input_state.keys);
    }
}

// A moby in table slot `slot`: class, group, uid, state 0 (not updated yet).
static uint32_t place(int slot, int oclass, int group, int uid) {
    const uint32_t m = TABLE + slot * 0x100u;
    std::memset(&memory[m], 0, 0x100);
    poke<uint16_t>(m + 0xAA, static_cast<uint16_t>(oclass));
    poke<uint8_t>(m + 0xB0, static_cast<uint8_t>(group));
    poke<int16_t>(m + 0xB2, static_cast<int16_t>(uid));
    poke<uint32_t>(MOBYS, TABLE);
    poke<uint32_t>(MOBYS + 8, TABLE + 64 * 0x100u);
    return m;
}

// Chooses a row of the Encore tab in OpenRAC's menu (1 Rematch, 2 Learn), then a tick runs.
static void menu(uint32_t action) {
    menu_actions.push_back(action);
    boundary.first(boundary.second, 0);
    tick();
}

static void ui(uint32_t kind, int item = -1, int value = 0, uint32_t tag = 0) {
    openrac_ui_event e{};
    e.size = sizeof e;
    e.kind = kind;
    e.item = item;
    e.value = value;
    e.tag = tag;
    page_fn(page_user, 0, &e);
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    void* lib = dlopen(argv[1], RTLD_NOW);
    if (!lib) { std::printf("dlopen: %s\n", dlerror()); return 2; }
    auto load = reinterpret_cast<int (*)(const openrac_api*, openrac_mod*)>(dlsym(lib, "openrac_mod_load"));

    static openrac_api api{};
    api.size = sizeof api;
    api.api_major = OPENRAC_MOD_API_MAJOR;
    api.api_minor = 60;
    api.game = "rac2";
    api.version = "ntsc";
    api.memory = memory.data();
    api.relocate_data = [](openrac_gaddr a) { return a; };
    api.relocate_level_data = [](int, openrac_gaddr a) { return a; };
    api.log = [](openrac_mod*, int, const char* t) { std::printf("  [log] %s\n", t); };
    api.fail = [](openrac_mod*, const char* r) { std::printf("  [fail] %s\n", r); };
    api.setting_bool = [](openrac_mod*, const char* k) { return settings[k] == "true" ? 1 : 0; };
    api.setting_string = [](openrac_mod*, const char* k) { return settings[k].c_str(); };
    api.setting_set_string = [](openrac_mod*, const char* k, const char* v) { settings[k] = v; return OPENRAC_HOOK_OK; };
    api.on_settings = [](openrac_mod*, openrac_frame_fn, void*) { return OPENRAC_HOOK_OK; };
    api.hook = [](openrac_mod*, const char* name, const char*, void* repl, void** original) {
        hooks[name] = repl;
        const std::string n = name;
        *original = n == "rac2.level.load"                       ? reinterpret_cast<void*>(&level_load_original)
                    : n == "rac2.moby.box_breaker_pickup.update" ? reinterpret_cast<void*>(&pickup_original)
                    : n == "rac2.text.by_id"                     ? reinterpret_cast<void*>(&text_original)
                    : n == "rac2.planet.unlock"                  ? reinterpret_cast<void*>(&planet_unlock_original)
                                                                 : reinterpret_cast<void*>(&record_death_original);
        return OPENRAC_HOOK_OK;
    };
    api.on_frame = [](openrac_mod*, openrac_frame_fn fn, void* u) { frames.push_back({fn, u}); return 0; };
    api.on_pad = [](openrac_mod*, openrac_pad_fn fn, void* u) { pad = {fn, u}; return 0; };
    api.input = []() -> const openrac_input* { return &input_state; };
    api.play_status = [](openrac_play_status* s) { s->phase = phase; s->level = peek<int32_t>(MAP); s->loads = loads; return OPENRAC_HOOK_OK; };
    api.play_travel = [](openrac_mod*, int level) { travelled = level; return OPENRAC_HOOK_OK; };
    api.play_skip = [](openrac_mod*) { return OPENRAC_HOOK_OK; };
    api.play_notice = [](openrac_mod*, const char* t) { notice_text = t ? t : ""; return OPENRAC_HOOK_OK; };
    api.on_moby_update = [](openrac_mod*, openrac_moby_update_fn fn, void*) { gate = fn; return OPENRAC_HOOK_OK; };
    api.ui_page = [](openrac_mod*, uint32_t, openrac_ui_fn fn, void* u) { page_fn = fn; page_user = u; return 0; };
    api.ui_set = [](openrac_mod*, int, const openrac_ui_content*) { return OPENRAC_HOOK_OK; };
    api.ui_open = [](openrac_mod*, int) { return OPENRAC_HOOK_OK; };
    api.ui_sound = [](openrac_mod*, int) { return OPENRAC_HOOK_OK; };
    api.ui_cursor = [](openrac_mod*, int, int) { return 0; };
    api.ui_confirm = [](openrac_mod*, int, const char* q, uint32_t) { last_question = q; return OPENRAC_HOOK_OK; };
    api.ui_pause_item = [](openrac_mod*, const char* label, int) { pause_label = label; return OPENRAC_HOOK_OK; };
    api.developer_menu = [](openrac_mod*, const char*, const openrac_developer_menu_item* items, uint32_t n) {
        for (uint32_t i = 0; i < n; ++i) menu_rows.push_back(items[i].label);
        return OPENRAC_HOOK_OK;
    };
    api.take_developer_menu_action = [](openrac_mod*) -> uint32_t {
        if (menu_actions.empty()) return 0;
        const uint32_t a = menu_actions.front();
        menu_actions.erase(menu_actions.begin());
        return a;
    };
    api.developer_menu_set_label = [](openrac_mod*, uint32_t, const char*) { return OPENRAC_HOOK_OK; };
    api.hero_pose = [](openrac_pose* p) {
        p->position[0] = hero_at[0]; p->position[1] = hero_at[1]; p->position[2] = hero_at[2];
        p->rotation[2] = hero_at[3];
        p->level = peek<int32_t>(MAP);
        p->velocity[0] = hero_speed;
        return OPENRAC_HOOK_OK;
    };
    api.hero_place = [](openrac_mod*, const float pos[3], float yaw, uint32_t flags) {
        placed[0] = pos[0]; placed[1] = pos[1]; placed[2] = pos[2]; placed[3] = yaw;
        if (place_refusals > 0) { --place_refusals; return OPENRAC_HOOK_REFUSED; }
        placed_flags = flags;
        ++places;
        return OPENRAC_HOOK_OK;
    };
    api.hud_text_set = [](openrac_mod*, const openrac_hud_text* l, int n) { hud_line = n > 0 && l ? l[0].text : ""; return OPENRAC_HOOK_OK; };
    api.button_label = [](openrac_mod*, uint32_t, char* out, uint32_t n) {
        std::snprintf(out, n, "%s", button_kind == OPENRAC_BUTTONS_LETTERS ? "X" : OPENRAC_UI_SQUARE);
        return button_kind;
    };
    api.prop_create = [](openrac_mod*, const char* mesh) { CHECK(std::string(mesh) == "assets/glow.glb"); prop_visible[props_made] = false; return props_made++; };
    api.prop_pose = [](openrac_mod*, int, const openrac_prop_pose* p) { std::copy(p->tint, p->tint + 4, glow_tint); return OPENRAC_HOOK_OK; };
    api.prop_hide = [](openrac_mod*, int id, int hidden) {
        prop_visible[id] = !hidden;
        props_shown = 0;
        for (auto& [i, v] : prop_visible) props_shown += v ? 1 : 0;
        return OPENRAC_HOOK_OK;
    };
    api.prop_remove = [](openrac_mod*, int id) { prop_visible.erase(id); return OPENRAC_HOOK_OK; };
    // No overlay images here: the prompt falls back to the game's HUD text.
    api.overlay_image_create = [](openrac_mod*, const openrac_overlay_image*) { return 0; };
    api.overlay_image_destroy = [](openrac_mod*, int) { return OPENRAC_HOOK_OK; };
    api.on_overlay_phases = [](openrac_mod*, openrac_overlay_fn, void*, uint32_t) { return int(OPENRAC_HOOK_UNKNOWN); };
    api.hook_entry = [](const char*, const char*) { return reinterpret_cast<void*>(&text_original); };
    api.on_tick_boundary = [](openrac_mod*, openrac_tick_boundary_fn fn, void* u) { boundary = {fn, u}; return OPENRAC_HOOK_OK; };

    static char handle[64];
    CHECK(load(&api, reinterpret_cast<openrac_mod*>(handle)) == 0);
    CHECK(hooks.count("rac2.level.load") && hooks.count("rac2.moby.record_death"));
    CHECK(gate != nullptr && boundary.first != nullptr);
    CHECK(menu_rows.size() == 9 && menu_rows[0] == "Rematch boss now" && menu_rows[1] == "Next boss on this planet"
          && menu_rows[2] == "Quick rematch (no reload, test)" && menu_rows[3] == "Set rematch start here"
          && menu_rows[4] == "Clear rematch start" && menu_rows[5] == "Set rematch point here (prompt)"
          && menu_rows[6] == "Clear rematch point" && menu_rows[7] == "Learn the boss just beaten"
          && menu_rows[8] == "Log story flags and bosses here");
    CHECK(pad.first != nullptr && page_fn == nullptr);  // the pad only for the rematch point's prompt

    // 0. Dev options off: "every boss" on landing is ignored, so a beaten boss stays beaten.
    settings["dev"] = "false";
    settings["rematch"] = "all";
    poke<uint8_t>(STORY + 0x83, 2);
    load_level(16);
    CHECK(peek<uint8_t>(STORY + 0x83) == 2);
    settings["rematch"] = "off";
    settings["dev"] = "true";

    // 1. Rematch off: landing on Snivelak with the boss beaten leaves him beaten.
    poke<uint8_t>(STORY + 0x83, 2);
    load_level(16);
    CHECK(peek<uint8_t>(STORY + 0x83) == 2);

    // 2. Rematch now on Snivelak: travel to the same level, whose load resets the boss.
    menu(1);
    CHECK(travelled == 16);
    load_level(16);
    CHECK(peek<uint8_t>(STORY + 0x83) == 0);

    // 3. Endako, Rematch now: the boss's group bit is cleared at his first update.
    travelled = -2;
    load_level(3);
    const uint32_t boss = place(5, 3210, 0x86, 77);  // group 6 (bit 7 of the byte is masked off)
    poke<uint8_t>(GROUPS + 3 * 16 + 6, 0x80);
    menu(1);
    CHECK(travelled == 3);
    load_level(3);
    CHECK(peek<uint8_t>(GROUPS + 3 * 16 + 6) == 0x80);  // still set until he updates
    gate(nullptr, 5, OPENRAC_MOBY_BEFORE);
    CHECK(peek<uint8_t>(GROUPS + 3 * 16 + 6) == 0x00);
    CHECK(notice_text.find("back for a rematch") != std::string::npos);
    // Only his first update: once he runs, a later done bit stays.
    poke<uint8_t>(boss + 0x20, 1);
    poke<uint8_t>(GROUPS + 3 * 16 + 6, 0x80);
    gate(nullptr, 5, OPENRAC_MOBY_BEFORE);
    CHECK(peek<uint8_t>(GROUPS + 3 * 16 + 6) == 0x80);

    // 4. A non-boss class on Endako is never touched; nor is the boss on a planet not armed.
    place(6, 2169, 2, 10);
    poke<uint8_t>(GROUPS + 3 * 16 + 2, 0x80);
    gate(nullptr, 6, OPENRAC_MOBY_BEFORE);
    CHECK(peek<uint8_t>(GROUPS + 3 * 16 + 2) == 0x80);
    load_level(4);
    load_level(3);  // rematch off: a plain landing
    place(5, 3210, 6, 77);
    poke<uint8_t>(GROUPS + 3 * 16 + 6, 0x80);
    gate(nullptr, 5, OPENRAC_MOBY_BEFORE);
    CHECK(peek<uint8_t>(GROUPS + 3 * 16 + 6) == 0x80);

    // 5. Rematch setting "all" on Oozla: Swamp Monster I comes back by its group with no recipe.
    settings["rematch"] = "all";
    load_level(1);
    place(9, 2701, 4, 33);
    poke<uint8_t>(GROUPS + 1 * 16 + 4, 0x83);
    gate(nullptr, 9, OPENRAC_MOBY_BEFORE);
    CHECK(peek<uint8_t>(GROUPS + 1 * 16 + 4) == 0x03);

    // 6. Learning: the Endako boss dies; 15 s later his flags are a recipe, kept in the setting.
    load_level(3);
    const uint32_t yb = place(12, 3210, 7, 0x41);
    poke<uint8_t>(STORY + 0x55, 1);
    poke<uint8_t>(GROUPS + 3 * 16 + 7, 0x80);
    poke<uint8_t>(COUNTS + 3 * 0x400 + 0x20, 0x10);  // uid 0x41's count
    reinterpret_cast<void (*)(uint32_t, int32_t, int32_t)>(hooks.at("rac2.moby.record_death"))(yb, 0, 0);
    tick(15 * 60 + 1);
    std::printf("  learned = %s\n", settings["learned"].c_str());
    CHECK(settings["learned"] == "3:s55=00,g7=00,n41");
    // Rematch now on Endako puts them back.
    menu(1);
    CHECK(travelled == 3);
    load_level(3);
    CHECK(peek<uint8_t>(STORY + 0x55) == 0 && peek<uint8_t>(GROUPS + 3 * 16 + 7) == 0
          && peek<uint8_t>(COUNTS + 3 * 0x400 + 0x20) == 0);

    // 7. A reload after a death on the same planet keeps the boss as he is.
    poke<uint8_t>(STORY + 0x55, 1);
    load_level(3, 1);
    CHECK(peek<uint8_t>(STORY + 0x55) == 1);

    // 8. Learn from the menu after an unknown boss on Dobbo: the visit's changes become a recipe.
    load_level(9);
    poke<uint8_t>(STORY + 0x50, 3);
    menu(2);
    CHECK(settings["learned"].find("9:s50=00") != std::string::npos);

    // 9. A moby table pointer that is garbage (a float, mid-load) is never followed.
    poke<uint32_t>(MOBYS, 0x3C23D82Au);
    poke<uint32_t>(MOBYS + 8, 0x3C23E82Au);
    load_level(3);
    CHECK(gate(nullptr, 5, OPENRAC_MOBY_BEFORE) == 0);
    poke<uint32_t>(MOBYS, TABLE);
    poke<uint32_t>(MOBYS + 8, TABLE + 64 * 0x100u);
    // A death with a bad moby address is ignored.
    reinterpret_cast<void (*)(uint32_t, int32_t, int32_t)>(hooks.at("rac2.moby.record_death"))(0x3C23D82Au, 0, 0);
    CHECK(true);

    // 10. Rematch start: set on Oozla, then Rematch now puts Ratchet there once the level is back.
    settings["rematch"] = "off";
    load_level(1);
    menu(3);
    std::printf("  learned = %s\n", settings["learned"].c_str());
    CHECK(settings["learned"].find("1:p12.50/-40.25/7.00/1.500") != std::string::npos);
    places = 0;
    menu(1);
    CHECK(travelled == 1);
    tick(5);
    CHECK(places == 0);  // the level has not reloaded yet
    // The game first loads its in-between level 98, in a scene: not the planet yet.
    ++loads;
    poke<int32_t>(MAP, 98);
    phase = OPENRAC_PLAY_SCENE;
    tick(3);
    CHECK(places == 0);
    phase = OPENRAC_PLAY_LOADING;
    ++loads;
    load_level(1);
    tick();
    CHECK(places == 0);  // still loading
    phase = OPENRAC_PLAY_PLAYING;
    place_refusals = 0;
    hero_speed = 200.0f;  // the landing walks him out
    tick(60);
    CHECK(places == 0);  // not while he walks
    hero_speed = 0.0f;
    tick(9);
    CHECK(places == 0);
    tick(2);
    CHECK(places == 1 && placed[0] == 12.5f && placed[1] == -40.25f && placed[2] == 7.0f && placed[3] == 1.5f);
    CHECK(placed_flags == (OPENRAC_PLACE_INVULNERABLE | OPENRAC_PLACE_GROUND));
    tick(5);
    CHECK(places == 1);  // once only
    // Going Commando's OpenRAC has no hero_place: his position is written instead.
    place_refusals = 1000;
    menu(1);
    ++loads;
    load_level(1);
    tick(40);
    CHECK(peek<float>(0x189EA0) == 12.5f && peek<float>(0x189EA4) == -40.25f && peek<float>(0x189EA8) == 7.0f
          && peek<float>(0x189EB8) == 1.5f);
    place_refusals = 0;
    // A rematch on a planet without a start does not move him.
    load_level(16);
    menu(1);
    ++loads;
    load_level(16);
    tick();
    CHECK(places == 1);
    // Clear on Oozla: the start is gone from the setting, the learned flags stay.
    load_level(1);
    menu(4);
    CHECK(settings["learned"].find("1:p") == std::string::npos);
    CHECK(settings["learned"].find("3:s55=00") != std::string::npos);

    // 11. Swamp Monster I beaten, Rematch now at once: his kill counter is learned and cleared.
    settings["learned"] = "";
    tick();
    load_level(4);
    load_level(1);
    const uint32_t sm = place(20, 2701, 8, 0x1d0);
    poke<uint8_t>(GROUPS + 1 * 16 + 8, 0x80);
    poke<uint8_t>(COUNTS + 1 * 0x400 + 0xe8, 0x01);  // uid 0x1d0's count
    reinterpret_cast<void (*)(uint32_t, int32_t, int32_t)>(hooks.at("rac2.moby.record_death"))(sm, 0, 0);
    tick(30);  // far less than the learning delay
    menu(1);
    std::printf("  learned = %s\n", settings["learned"].c_str());
    CHECK(settings["learned"].find("n1d0") != std::string::npos);
    ++loads;
    load_level(1);
    CHECK(peek<uint8_t>(COUNTS + 1 * 0x400 + 0xe8) == 0 && peek<uint8_t>(GROUPS + 1 * 16 + 8) == 0);

    // 12. Quick rematch on Snivelak: no travel; the hero's flush byte asks the level loop to make
    // the level again in place, and that load (a resume) resets the boss.
    constexpr uint32_t FLUSH = 0x189E20 + 0x22C1;
    load_level(16);
    poke<uint8_t>(STORY + 0x83, 2);
    travelled = -2;
    menu(5);
    CHECK(travelled == -2 && peek<uint8_t>(FLUSH) == 1);
    poke<uint8_t>(FLUSH, 0);
    ++loads;
    load_level(16, 1);
    CHECK(peek<uint8_t>(STORY + 0x83) == 0);
    // A plain death after it keeps the boss as he is.
    poke<uint8_t>(STORY + 0x83, 2);
    load_level(16, 1);
    CHECK(peek<uint8_t>(STORY + 0x83) == 2);
    // One the game never carries out is dropped, so a later death does not reset him.
    menu(5);
    poke<uint8_t>(FLUSH, 0);
    tick(5 * 60 + 2);
    CHECK(notice_text.find("did not restart") != std::string::npos);
    load_level(16, 1);
    CHECK(peek<uint8_t>(STORY + 0x83) == 2);
    // Not in a scene.
    phase = OPENRAC_PLAY_SCENE;
    menu(5);
    CHECK(peek<uint8_t>(FLUSH) == 0);
    phase = OPENRAC_PLAY_PLAYING;

    // 13. Quick rematch on Oozla: Swamp Monster I's mobys come off both killed lists (by group 8
    // and by uid 228), others stay; with a start and a checkpoint, the respawn point moves there.
    constexpr uint32_t KILLED = 0x210D40 + 0x464, CP = 0x2119B0;
    load_level(4);
    load_level(1);
    menu(3);  // start at hero_at
    poke<uint8_t>(KILLED + 228, 10);
    poke<uint8_t>(KILLED + 229, 10);
    poke<uint8_t>(CP + 0x464 + 229, 10);
    poke<uint8_t>(KILLED + 5, 3);  // an enemy of group 1
    poke<int32_t>(CP, 1);
    places = 0;
    menu(5);
    CHECK(peek<uint8_t>(KILLED + 228) == 0 && peek<uint8_t>(KILLED + 229) == 0 && peek<uint8_t>(CP + 0x464 + 229) == 0);
    CHECK(peek<uint8_t>(KILLED + 5) == 3);
    CHECK(peek<float>(CP + 0x10) == 12.5f && peek<float>(CP + 0x14) == -40.25f && peek<float>(CP + 0x28) == 1.5f);
    poke<uint8_t>(FLUSH, 0);
    ++loads;
    load_level(1, 1);
    tick(400);
    CHECK(places == 1);  // and moved there after the restart too, in case the level's start did not

    // 14. Oozla's two bosses. Next boss picks Swamp Monster II: his start, his recipe, his gate only.
    settings["rematch"] = "off";
    load_level(4);
    load_level(1);
    menu(6);
    CHECK(notice_text.find("Swamp Monster II") != std::string::npos);
    hero_at[0] = 50.0f;
    menu(3);
    std::printf("  learned = %s\n", settings["learned"].c_str());
    CHECK(settings["learned"].find("1.2:p50.00/") != std::string::npos);
    poke<uint8_t>(GROUPS + 1 * 16 + 8, 0x80);  // Swamp Monster I beaten
    poke<uint8_t>(GROUPS + 1 * 16 + 3, 0x80);  // Swamp Monster II beaten
    menu(1);
    ++loads;
    load_level(1);
    CHECK(peek<uint8_t>(GROUPS + 1 * 16 + 8) == 0x80);  // the built-in Swamp Monster I recipe not used
    place(30, 2701, 8, 0x1e4);
    gate(nullptr, 30, OPENRAC_MOBY_BEFORE);
    CHECK(peek<uint8_t>(GROUPS + 1 * 16 + 8) == 0x80);  // nor his gate
    place(31, 2644, 3, 0x1f0);
    gate(nullptr, 31, OPENRAC_MOBY_BEFORE);
    CHECK(peek<uint8_t>(GROUPS + 1 * 16 + 3) == 0x00);  // Swamp Monster II back
    // Both beaten in one visit: each one's flags go to his own recipe.
    load_level(4);
    load_level(1);
    const uint32_t s1 = place(32, 2701, 8, 0x22);
    poke<uint8_t>(STORY + 0x60, 1);
    reinterpret_cast<void (*)(uint32_t, int32_t, int32_t)>(hooks.at("rac2.moby.record_death"))(s1, 0, 0);
    tick(60);
    const uint32_t s2 = place(33, 2644, 3, 0x24);
    reinterpret_cast<void (*)(uint32_t, int32_t, int32_t)>(hooks.at("rac2.moby.record_death"))(s2, 0, 0);
    poke<uint8_t>(STORY + 0x61, 1);  // his own, set as he dies
    tick(15 * 60 + 1);
    std::printf("  learned = %s\n", settings["learned"].c_str());
    CHECK(settings["learned"].find("1:s60=00") != std::string::npos);
    CHECK(settings["learned"].find("1.2:s61=00") != std::string::npos);

    // 15. The Box Breaker owned: in a Swamp Monster II rematch his pickup stays; otherwise it goes.
    auto pickup = reinterpret_cast<void (*)(uint32_t)>(hooks.at("rac2.moby.box_breaker_pickup.update"));
    poke<uint8_t>(0x1A7AF8 + 50, 1);
    load_level(4);
    load_level(1);  // a plain landing
    pickup(0x900000);
    CHECK(pickup_removed);
    menu(1);  // Swamp Monster II is still the chosen boss
    ++loads;
    load_level(1);
    pickup(0x900000);
    CHECK(!pickup_removed && peek<uint8_t>(0x1A7AF8 + 50) == 1);

    // 18. The log of story flags and bosses: Siberius with its boss in the moby table.
    load_level(7);
    place(20, 3679, 4, 0x55);
    menu(7);
    tick(1);

    // 19. Siberius: the rematch takes Tabora off the ship's map; beating the thief puts it back
    // without the game's own unlock (Tabora is still in the map's order list), and so does leaving.
    {
        constexpr uint32_t avail = 0x1A7BC8 + 8, visited = avail + 0x20;
        auto unlock = reinterpret_cast<void (*)(int32_t)>(hooks.at("rac2.planet.unlock"));
        poke<uint8_t>(avail, 1);
        poke<uint8_t>(visited, 1);
        load_level(7);
        menu(1);
        CHECK(travelled == 7);
        load_level(7);
        CHECK(peek<uint8_t>(avail) == 0 && peek<uint8_t>(visited) == 0);
        unlocked = -1;
        unlock(8);
        CHECK(unlocked == -1 && peek<uint8_t>(avail) == 1 && peek<uint8_t>(visited) == 1);
        unlock(8);
        CHECK(unlocked == 8);  // not hidden any more: the game's own unlock runs
        menu(1);
        load_level(7);
        CHECK(peek<uint8_t>(avail) == 0);
        load_level(3);
        CHECK(peek<uint8_t>(avail) == 1 && peek<uint8_t>(visited) == 1);
        unlocked = -1;
        unlock(9);
        CHECK(unlocked == 9);
    }

    // 20. Rematch point: a prompt by Snivelak's arena once the Thug Leader is beaten; its button
    // (Square, held back from the game) is Rematch now for him.
    {
        settings["learned"] = "";
        tick();
        phase = OPENRAC_PLAY_PLAYING;
        travelled = -2;
        poke<uint8_t>(STORY + 0x83, 0);
        auto new_level = [] { ++loads; prop_visible.clear(); props_shown = 0; };  // props go with a level
        new_level();
        load_level(16);
        hero_at[0] = 100.0f; hero_at[1] = 200.0f; hero_at[2] = 30.0f;
        menu(8);
        CHECK(settings["learned"].find("16:r100.00/200.00/30.00") != std::string::npos);
        tick();
        CHECK(hud_line.empty());  // not beaten: no prompt
        poke<uint8_t>(STORY + 0x83, 2);
        tick();
        std::printf("  hud = %s\n", hud_line.c_str());
        CHECK(hud_line == "Press # to fight Thug Leader again");
        button_kind = OPENRAC_BUTTONS_LETTERS;
        tick();
        CHECK(hud_line == "Press X to fight Thug Leader again");  // an Xbox pad
        button_kind = OPENRAC_BUTTONS_PLAYSTATION;
        hero_at[0] = 110.0f;
        tick();
        CHECK(hud_line.empty());  // walked away
        hero_at[0] = 101.0f;
        tick();
        CHECK(!hud_line.empty());
        uint8_t report[18];
        std::memset(report, 0xFF, sizeof report);
        report[1] = 0x7F;  // Square down
        pad.first(pad.second, 0, report, sizeof report);
        CHECK(report[1] == 0xFF);  // the game does not see it
        CHECK(props_shown == 8 && glow_tint[0] == 1.0f && glow_tint[2] < 0.5f);  // the yellow glow
        tick();
        // The fast refight: no travel, the level made again in place.
        CHECK(travelled == -2 && hud_line.empty() && peek<uint8_t>(0x189E20 + 0x22C1) == 1);
        poke<uint8_t>(0x189E20 + 0x22C1, 0);
        new_level();
        load_level(16, 1);
        CHECK(peek<uint8_t>(STORY + 0x83) == 0);
        tick();
        CHECK(hud_line.empty() && props_shown == 0);  // back for the rematch: no prompt, no glow
        menu(9);
        CHECK(settings["learned"].find("16:r") == std::string::npos);
    }

    // 21. The prompt is for beaten bosses only: Oozla's flags set on the way (group 12, group 0)
    // don't count; Encore remembers the kill, and the rematch forgets it.
    {
        load_level(1);
        travelled = -2;
        poke<uint8_t>(GROUPS + 1 * 16 + 8, 0x00);
        poke<uint8_t>(GROUPS + 1 * 16 + 12, 0xBF);
        poke<uint8_t>(GROUPS + 1 * 16 + 0, 0x80);
        poke<uint8_t>(GROUPS + 1 * 16 + 3, 0x03);
        hero_at[0] = 272.35f; hero_at[1] = 543.47f; hero_at[2] = 109.0f;  // Swamp Monster I's built-in point
        tick();
        CHECK(hud_line.empty());
        const uint32_t m1 = place(30, 2701, 8, 0xe4);
        reinterpret_cast<void (*)(uint32_t, int32_t, int32_t)>(hooks.at("rac2.moby.record_death"))(m1, 0, 0);
        tick();
        std::printf("  hud = %s\n", hud_line.c_str());
        CHECK(hud_line == "Press # to fight Swamp Monster I again");
        uint8_t report[18];
        std::memset(report, 0xFF, sizeof report);
        pad.first(pad.second, 0, report, sizeof report);  // released since the last press
        report[1] = 0x7F;
        pad.first(pad.second, 0, report, sizeof report);
        tick();
        CHECK(travelled == -2 && peek<uint8_t>(0x189E20 + 0x22C1) == 1);
        poke<uint8_t>(0x189E20 + 0x22C1, 0);
        ++loads;
        load_level(1, 1);
        tick();
        CHECK(hud_line.empty());
    }

    // 22. Saves: a kill in one save is not a beaten boss in another. Whether he is beaten is the
    // save's own memory (his group), and a boss Encore doesn't know learns his group at his death.
    {
        auto die = [](uint32_t m) { reinterpret_cast<void (*)(uint32_t, int32_t, int32_t)>(hooks.at("rac2.moby.record_death"))(m, 0, 0); };
        poke<uint8_t>(0x189E20 + 0x22C1, 0);
        hero_at[0] = 272.35f; hero_at[1] = 543.47f; hero_at[2] = 109.0f;  // Swamp Monster I's point
        poke<uint8_t>(GROUPS + 1 * 16 + 8, 0x00);
        ++loads;
        load_level(1);
        die(place(30, 2701, 8, 0xe4));
        tick();
        CHECK(hud_line == "Press # to fight Swamp Monster I again");  // seen dying this landing
        // Another save loaded (a new landing), where he was never beaten: no prompt.
        poke<uint8_t>(GROUPS + 1 * 16 + 8, 0x00);
        ++loads;
        load_level(1);
        tick();
        CHECK(hud_line.empty());
        // A save where he is beaten: the prompt, from that save's group 8.
        poke<uint8_t>(GROUPS + 1 * 16 + 8, 0x80);
        ++loads;
        load_level(1);
        tick();
        CHECK(hud_line == "Press # to fight Swamp Monster I again");

        // Endako's boss: his group isn't built in, so his death taught it (test 4: group 7, level
        // data, every save's).
        hero_at[0] = 437.10f; hero_at[1] = 371.40f; hero_at[2] = 155.0f;  // his built-in point
        poke<uint8_t>(GROUPS + 3 * 16 + 7, 0x00);
        ++loads;
        load_level(3);
        die(place(31, 3210, 7, 0x40));
        CHECK(settings["boss_groups"] == "3:7");
        poke<uint8_t>(GROUPS + 3 * 16 + 7, 0x00);  // another save, not beaten there
        ++loads;
        load_level(3);
        tick();
        CHECK(hud_line.empty());
        poke<uint8_t>(GROUPS + 3 * 16 + 7, 0x80);  // beaten in this one
        ++loads;
        load_level(3);
        tick();
        CHECK(hud_line == "Press # to fight Endako boss again");
    }

    // 23. Quick rematch on a planet landed on with the boss already beaten: the landing's copy of the
    // groups said he was done, so the restart in place left him out (0.5.19). Encore puts the copy
    // right too, and if he still isn't there, loads the planet at once.
    {
        constexpr uint32_t FLUSH = 0x189E20 + 0x22C1;
        auto empty_table = [] { std::memset(&memory[TABLE], 0, 64 * 0x100); place(0, 100, 1, 1); };
        settings["learned"] = "";
        tick();
        poke<uint8_t>(FLUSH, 0);
        poke<uint8_t>(GROUPS + 1 * 16 + 8, 0x80);  // Swamp Monster I beaten before landing
        ++loads;
        load_level(1);
        CHECK(peek<uint8_t>(LANDING + 8) == 0x80);
        travelled = -2;
        menu(5);
        CHECK(travelled == -2 && peek<uint8_t>(FLUSH) == 1);
        poke<uint8_t>(FLUSH, 0);
        ++loads;
        load_level(1, 1);
        CHECK(peek<uint8_t>(GROUPS + 1 * 16 + 8) == 0x00 && peek<uint8_t>(LANDING + 8) == 0x00);
        empty_table();
        place(5, 2701, 8, 0xe4);  // made from the corrected copy: he is back
        tick(20);
        CHECK(travelled == -2);

        // He is still missing after the restart: the planet is loaded at once.
        poke<uint8_t>(GROUPS + 1 * 16 + 8, 0x80);
        ++loads;
        load_level(1);
        menu(5);
        poke<uint8_t>(FLUSH, 0);
        ++loads;
        load_level(1, 1);
        empty_table();
        tick(20);
        std::printf("  notice = %s\n", notice_text.c_str());
        CHECK(travelled == 1);
        ++loads;
        load_level(1);
        CHECK(peek<uint8_t>(LANDING + 8) == 0x00);  // the full load took the reset groups

        // A copy not where Encore looks: no restart in place for a boss with groups, the planet at once.
        landing_copies = false;
        std::memset(&memory[LANDING], 0x55, 16);
        poke<uint8_t>(GROUPS + 1 * 16 + 8, 0x80);
        ++loads;
        load_level(1);
        travelled = -2;
        menu(5);
        CHECK(travelled == 1 && peek<uint8_t>(FLUSH) == 0);
        CHECK(peek<uint8_t>(LANDING + 8) == 0x55);  // never written
        landing_copies = true;

        // Snivelak's boss has no groups: his quick rematch is unchanged.
        ++loads;
        load_level(16);
        travelled = -2;
        menu(5);
        CHECK(travelled == -2 && peek<uint8_t>(FLUSH) == 1);
        poke<uint8_t>(FLUSH, 0);
        ++loads;
        load_level(16, 1);
        tick(20);
        CHECK(travelled == -2);  // no own moby known for him: not second-guessed
    }

    // 24. The thief: beaten when Tabora is unlocked (her win's Planet_Unlock), in the save played,
    // whatever her group 3 says; not while Encore has Tabora hidden for her rematch.
    {
        constexpr uint32_t TABORA = 0x1A7BC8 + 8, FLUSH = 0x189E20 + 0x22C1;
        poke<uint8_t>(FLUSH, 0);
        hero_at[0] = 484.10f; hero_at[1] = 227.80f; hero_at[2] = 217.20f;  // her built-in point
        poke<uint8_t>(GROUPS + 7 * 16 + 3, 0x00);
        poke<uint8_t>(TABORA, 0);
        poke<uint8_t>(TABORA + 0x20, 0);
        ++loads;
        load_level(7);
        tick();
        CHECK(hud_line.empty());  // a save before her win
        poke<uint8_t>(TABORA, 1);
        poke<uint8_t>(TABORA + 0x20, 1);
        ++loads;
        load_level(7);
        tick();
        std::printf("  hud = %s\n", hud_line.c_str());
        CHECK(hud_line == "Press # to fight the Thief again");
        travelled = -2;
        poke<int32_t>(0x2119B0, 1);  // a checkpoint this visit
        menu(5);
        CHECK(travelled == -2 && peek<uint8_t>(FLUSH) == 1);
        // Her built-in start, at the end of the chase: the game respawns him there.
        CHECK(peek<float>(0x2119B0 + 0x10) == 312.71f && peek<float>(0x2119B0 + 0x14) == 746.74f
              && peek<float>(0x2119B0 + 0x18) == 210.0f && peek<float>(0x2119B0 + 0x28) == -1.564f);
        poke<uint8_t>(FLUSH, 0);
        ++loads;
        load_level(7, 1);
        CHECK(peek<uint8_t>(TABORA) == 0);  // hidden for the chase
        tick();
        CHECK(hud_line.empty());  // her rematch is on
        reinterpret_cast<void (*)(int32_t)>(hooks.at("rac2.planet.unlock"))(8);  // she is beaten again
        CHECK(peek<uint8_t>(TABORA) == 1);
        tick();
        CHECK(hud_line == "Press # to fight the Thief again");
    }

    // 16. Not while loading.
    travelled = -2;
    phase = OPENRAC_PLAY_LOADING;
    menu(1);
    CHECK(travelled == -2);

    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
