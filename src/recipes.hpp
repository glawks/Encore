// SPDX-License-Identifier: GPL-3.0-or-later
// Encore: the rematch recipes and how they are learned, apart from the game so they can be tested
// on their own (tests/test_recipes.cpp).
//
// A recipe is what to put back on one level for its boss to set himself up again:
//   * story bytes (save chunk 5, g_game_flag_table, 256 bytes): offset -> value before the fight
//   * the level's object-group states (chunk 3004, 16 bytes a level): group -> byte before the fight
//   * the level's moby counts (chunk 3005, a nibble per moby uid): uids whose count goes back to 0
//
// Written as text, the same as the Luau version's "learned" setting:
//   level:entry,entry;level:entry,...   entry = s<off>=<val> | g<group>=<val> | n<uid>   (hex)
//                                               | p<x>/<y>/<z>/<yaw>  (decimal: where Rematch now
//                                                 puts the hero; the Luau version ignores it)
#pragma once

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace encore {

constexpr int kStorySize = 0x100;
constexpr int kGroupsPerLevel = 16;
constexpr int kCountsPerLevel = 0x400;
constexpr int kLevels = 37;  // Up Your Arsenal's; Going Commando has 31

// Where Rematch now puts the hero: a spot the player chose, just before the boss.
struct Start {
    bool set = false;
    float x = 0, y = 0, z = 0, yaw = 0;
};

struct Recipe {
    std::map<int, std::uint8_t> story;
    std::map<int, std::uint8_t> groups;
    std::set<int> counts;
    Start start;
    Start point;  // the rematch point: where the prompt to fight him again shows (no yaw)

    bool empty() const { return story.empty() && groups.empty() && counts.empty() && !start.set && !point.set; }
};

// Recipes by key: a planet's level and which of its bosses (0 the first). Written "1" for Oozla's
// first boss, "1.2" for its second.
using Recipes = std::map<int, Recipe>;

constexpr int kMaxBosses = 4;
constexpr int key(int level, int boss) { return level | (boss << 8); }
constexpr int key_level(int k) { return k & 0xFF; }
constexpr int key_boss(int k) { return k >> 8; }

inline std::string trim(const std::string& s) {
    std::size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\n' || s[a] == '\r')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\n' || s[b - 1] == '\r')) --b;
    return s.substr(a, b - a);
}

inline std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    std::size_t start = 0;
    for (;;) {
        const std::size_t at = s.find(sep, start);
        const std::string part = trim(s.substr(start, at == std::string::npos ? std::string::npos : at - start));
        if (!part.empty()) out.push_back(part);
        if (at == std::string::npos) break;
        start = at + 1;
    }
    return out;
}

// A hex number filling the whole of `s`; -1 for none.
inline long hex(const std::string& s) {
    if (s.empty() || s.size() > 6) return -1;
    char* end = nullptr;
    const long v = std::strtol(s.c_str(), &end, 16);
    return end != nullptr && *end == '\0' && v >= 0 ? v : -1;
}

// Reads recipes from text; what it cannot read is left out.
inline Recipes parse(const std::string& text) {
    Recipes out;
    for (const std::string& part : split(text, ';')) {
        const std::size_t colon = part.find(':');
        if (colon == std::string::npos) continue;
        char* end = nullptr;
        const std::string level_text = trim(part.substr(0, colon));
        const long level = std::strtol(level_text.c_str(), &end, 10);
        if (level_text.empty() || level < 0 || level >= kLevels) continue;
        long boss = 1;
        if (*end == '.') {
            const char* b = end + 1;
            boss = std::strtol(b, &end, 10);
            if (end == b) continue;
        }
        if (*end != '\0' || boss < 1 || boss > kMaxBosses) continue;
        const int k = key(static_cast<int>(level), static_cast<int>(boss - 1));
        Recipe& recipe = out[k];
        for (const std::string& entry : split(part.substr(colon + 1), ',')) {
            const char kind = entry[0];
            if (kind == 'p') {
                Start st;
                char tail = 0;
                if (std::sscanf(entry.c_str() + 1, "%f/%f/%f/%f%c", &st.x, &st.y, &st.z, &st.yaw, &tail) == 4
                    && std::isfinite(st.x) && std::isfinite(st.y) && std::isfinite(st.z) && std::isfinite(st.yaw)) {
                    st.set = true;
                    recipe.start = st;
                }
                continue;
            }
            if (kind == 'r') {
                Start pt;
                char tail = 0;
                if (std::sscanf(entry.c_str() + 1, "%f/%f/%f%c", &pt.x, &pt.y, &pt.z, &tail) == 3
                    && std::isfinite(pt.x) && std::isfinite(pt.y) && std::isfinite(pt.z)) {
                    pt.set = true;
                    recipe.point = pt;
                }
                continue;
            }
            const std::size_t eq = entry.find('=');
            const long key = hex(entry.substr(1, eq == std::string::npos ? std::string::npos : eq - 1));
            const long value = eq == std::string::npos ? 0 : hex(entry.substr(eq + 1));
            if (key < 0 || value < 0 || value > 0xFF) continue;
            if (kind == 's' && key < kStorySize) {
                recipe.story[static_cast<int>(key)] = static_cast<std::uint8_t>(value);
            } else if (kind == 'g' && key < kGroupsPerLevel) {
                recipe.groups[static_cast<int>(key)] = static_cast<std::uint8_t>(value);
            } else if (kind == 'n' && key < kCountsPerLevel * 2) {
                recipe.counts.insert(static_cast<int>(key));
            }
        }
        if (recipe.empty()) out.erase(k);
    }
    return out;
}

inline std::string serialize(const Recipes& recipes) {
    std::string out;
    char buf[16];
    for (const auto& [k, recipe] : recipes) {
        std::string entries;
        auto add = [&entries](const char* text) {
            if (!entries.empty()) entries += ',';
            entries += text;
        };
        for (const auto& [off, value] : recipe.story) {
            std::snprintf(buf, sizeof buf, "s%02x=%02x", off, value);
            add(buf);
        }
        for (const auto& [group, value] : recipe.groups) {
            std::snprintf(buf, sizeof buf, "g%x=%02x", group, value);
            add(buf);
        }
        for (const int uid : recipe.counts) {
            std::snprintf(buf, sizeof buf, "n%x", uid);
            add(buf);
        }
        if (recipe.start.set) {
            char pos[96];
            std::snprintf(pos, sizeof pos, "p%.2f/%.2f/%.2f/%.3f", recipe.start.x, recipe.start.y,
                          recipe.start.z, recipe.start.yaw);
            add(pos);
        }
        if (recipe.point.set) {
            char pos[96];
            std::snprintf(pos, sizeof pos, "r%.2f/%.2f/%.2f", recipe.point.x, recipe.point.y, recipe.point.z);
            add(pos);
        }
        if (entries.empty()) continue;
        if (!out.empty()) out += ';';
        out += std::to_string(key_level(k));
        if (key_boss(k) > 0) out += "." + std::to_string(key_boss(k) + 1);
        out += ":" + entries;
    }
    return out;
}

// Every entry of `from` that `into` does not have yet; returns how many were added.
inline int merge(Recipe& into, const Recipe& from) {
    int added = 0;
    for (const auto& [k, v] : from.story) added += into.story.emplace(k, v).second ? 1 : 0;
    for (const auto& [k, v] : from.groups) added += into.groups.emplace(k, v).second ? 1 : 0;
    for (const int uid : from.counts) added += into.counts.insert(uid).second ? 1 : 0;
    if (from.start.set && !into.start.set) {
        into.start = from.start;
        ++added;
    }
    if (from.point.set && !into.point.set) {
        into.point = from.point;
        ++added;
    }
    return added;
}

// The tables of one level at one moment.
struct Snapshot {
    int level = -1;
    std::uint8_t story[kStorySize] = {};
    std::uint8_t groups[kGroupsPerLevel] = {};
    std::uint8_t counts[kCountsPerLevel] = {};
};

// Story bytes never put in a recipe: a once-per-arrival mark, and the item randomizer's tag.
inline bool story_skipped(int off) { return off == 0xA3 || (off >= 0xC0 && off <= 0xC7); }

// Up Your Arsenal's: what is not a fight's (skins 3E, C8, CB; planets visited 40 on; titanium bolts
// spent 45; Vid-Comics 51-54; collectibles B0-BE; lines heard, items lent D6, DB, E3).
inline bool story_skipped_rac3(int off) {
    return off == 0x3E || (off >= 0x40 && off <= 0x47) || (off >= 0x51 && off <= 0x54) || (off >= 0xB0 && off <= 0xBE)
           || off == 0xC8 || off == 0xCB || off == 0xD6 || off == 0xDB || off == 0xE3;
}

// What changed from `before` to `after`, as a recipe putting `before` back. With `boss_uid` (0 or
// more) only that moby's count is taken; with -1, every count the visit raised from 0.
inline Recipe diff(const Snapshot& before, const Snapshot& after, int boss_uid,
                   bool (*skipped)(int) = story_skipped) {
    Recipe r;
    for (int off = 0; off < kStorySize; ++off) {
        if (before.story[off] != after.story[off] && !skipped(off)) r.story[off] = before.story[off];
    }
    for (int g = 0; g < kGroupsPerLevel; ++g) {
        if (before.groups[g] != after.groups[g]) r.groups[g] = before.groups[g];
    }
    auto count = [](const std::uint8_t* counts, int uid) {
        const std::uint8_t b = counts[uid >> 1];
        return (uid & 1) ? (b >> 4) & 7 : b & 7;
    };
    if (boss_uid >= 0) {
        if (boss_uid < kCountsPerLevel * 2 && count(after.counts, boss_uid) != 0) r.counts.insert(boss_uid);
    } else {
        for (int uid = 0; uid < kCountsPerLevel * 2; ++uid) {
            if (count(before.counts, uid) == 0 && count(after.counts, uid) != 0) r.counts.insert(uid);
        }
    }
    return r;
}

// A moby count nibble with its count (low three bits) cleared; bit 3 is not part of it and stays.
inline std::uint8_t clear_count(std::uint8_t byte, bool high) {
    return high ? static_cast<std::uint8_t>(byte & 0x8F) : static_cast<std::uint8_t>(byte & 0xF8);
}

}  // namespace encore
