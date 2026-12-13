// SPDX-License-Identifier: GPL-3.0-or-later
// Tests of recipes.hpp: the text format (shared with the Luau version), merging and learning.
#include <cstdio>
#include <cstring>

#include "recipes.hpp"

static int failures = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                 \
        }                                                               \
    } while (0)

int main() {
    using namespace encore;
    // The Luau version's text reads the same.
    const std::string luau = "1:s40=00,g3=00,n21;7:s60=00,s83=00;9:s50=00,na";
    Recipes r = parse(luau);
    CHECK(r.size() == 3);
    CHECK(r[1].story.at(0x40) == 0 && r[1].groups.at(3) == 0 && r[1].counts.count(0x21) == 1);
    CHECK(r[9].counts.count(10) == 1);
    CHECK(serialize(r) == luau);
    // Junk is left out, whitespace is fine.
    Recipes j = parse(" 16 : s83=00 , zz, s999=1, g20=1 ; x:s1=1; 40:s1=1; 2:");
    CHECK(j.size() == 1 && j[16].story.size() == 1);
    CHECK(parse("").empty());
    // Built-ins as the mod has them.
    Recipes b = parse("16:s83=00;23:s88=00,sa1=00");
    CHECK(b[23].story.size() == 2 && b[16].story.at(0x83) == 0);
    // Merge keeps what was there.
    Recipe into = r[1];
    Recipe from;
    from.story[0x40] = 5;
    from.story[0x41] = 0;
    CHECK(merge(into, from) == 1 && into.story.at(0x40) == 0);
    // Learning a boss with a known uid takes only its count.
    Snapshot before, after;
    before.level = after.level = 3;
    after.story[0x10] = 1;
    after.story[0xA3] = 1;       // skipped
    after.groups[5] = 0x80;
    after.counts[0x20] = 0x31;   // uid 0x40 low nibble 1, uid 0x41 high nibble 3
    Recipe d = diff(before, after, 0x41);
    CHECK(d.story.size() == 1 && d.story.at(0x10) == 0);
    CHECK(d.groups.at(5) == 0);
    CHECK(d.counts.size() == 1 && d.counts.count(0x41) == 1);
    // By hand, every raised count.
    Recipe h = diff(before, after, -1);
    CHECK(h.counts.size() == 2 && h.counts.count(0x40) && h.counts.count(0x41));
    // A nibble's bit 3 stays.
    CHECK(clear_count(0x9F, true) == 0x8F && clear_count(0x9F, false) == 0x98);

    // A planet's second boss: its own key, written back the same; a bad boss number is left out.
    const Recipes two = parse("1:g8=00;1.2:g3=00,p1.00/2.00/3.00/0.000;1.9:g1=00;1.x:g1=00");
    CHECK(two.size() == 2 && two.at(key(1, 1)).groups.at(3) == 0);
    CHECK(serialize(two) == "1:g8=00;1.2:g3=00,p1.00/2.00/3.00/0.000");
    // A rematch start: parsed, written back the same, kept by a merge, junk ignored.
    const Recipes ps = parse("1:g8=00,p1.00/-2.50/3.00/0.500;2:p1/2/3/x;3:pnan/1/1/1");
    CHECK(ps.at(1).start.set && ps.at(1).start.y == -2.5f && ps.at(1).start.yaw == 0.5f);
    CHECK(serialize(ps) == "1:g8=00,p1.00/-2.50/3.00/0.500");
    Recipe keep = ps.at(1);
    Recipe later;
    later.start = {true, 9, 9, 9, 0};
    merge(keep, later);
    CHECK(keep.start.x == 1.0f);
    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
