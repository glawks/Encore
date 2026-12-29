// SPDX-License-Identifier: GPL-3.0-or-later
// The level data reader (src/placed_mobys.hpp): unpacking, the placed mobys, and refusing damage.
#include <algorithm>
#include <cstdio>
#include <string>

#include "gameplay_file.hpp"
#include "placed_mobys.hpp"

static int failures = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                 \
        }                                                               \
    } while (0)

using encore::Bytes;

static Bytes stream(std::initializer_list<int> packets) {
    Bytes b = {'W', 'A', 'D', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    for (const int p : packets) b.push_back(static_cast<std::uint8_t>(p));
    const std::uint32_t size = static_cast<std::uint32_t>(b.size());
    std::memcpy(&b[3], &size, 4);
    return b;
}

static std::string unpack(const Bytes& b) {
    Bytes out;
    return encore::wad_unpack(b.data(), b.size(), out) ? std::string(out.begin(), out.end()) : "refused";
}

int main() {
    // The same hand-made packets OpenRAC checks its own decoder with.
    CHECK(unpack(stream({0x01, 'a', 'b', 'c', 'd', 0xc0, 0x00})) == "abcdddddddd");
    CHECK(unpack(stream({0x01, 'x', 'y', 'z', 'w', 0x21, 0x02, 0x00, '!', '?'})) == "xyzwwww!?");
    CHECK(unpack(stream({0x01, 'a', 'b', 'c', 'd', 0x11, 0x02, 0x00, 'e', 'f'})) == "abcdef");
    CHECK(unpack(stream({0x01, 'a', 'b', 'c', 'd', 0x12, 0x00, 0x00, 0xee})) == "abcd");
    CHECK(unpack(stream({0x01, 'a', 'b', 'c', 'd', 0x21, 0xfc, 0x00})) == "refused");  // before the start
    CHECK(unpack(stream({0x01, 'a', 'b'})) == "refused");                              // cut short
    Bytes other = stream({0x01, 'a', 'b', 'c', 'd'});
    other[2] = 'X';
    CHECK(unpack(other) == "refused");
    Bytes large = stream({0x01, 'a', 'b', 'c', 'd'});
    large[6] = 0x7F;  // a size past what may be read
    CHECK(unpack(large) == "refused");

    const Bytes file = encore_test::gameplay_file({{100, 5, -1, 0, {}}, {6623, 77, 4, 1, {{0xD5C, 9}}}});
    const Bytes packed = encore_test::wad(file);
    Bytes back;
    CHECK(packed.size() < file.size() && encore::wad_unpack(packed.data(), packed.size(), back) && back == file);
    std::vector<encore::PlacedMoby> placed;
    CHECK(encore::placed_mobys(back, placed) && placed.size() == 2);
    CHECK(placed[0].oclass == 100 && placed[0].uid == 5 && placed[0].group == -1 && encore::placed_var(back, placed[0], 0) == -1);
    CHECK(placed[1].oclass == 6623 && placed[1].uid == 77 && placed[1].group == 4 && placed[1].flags == 1);
    CHECK(encore::placed_var(back, placed[1], 0xD5C) == 9 && encore::placed_var(back, placed[1], 0xD80) == -1);

    // Every way of cutting or damaging the file is refused or read inside its bounds.
    for (std::size_t n = 0; n < file.size(); n += 7) encore::placed_mobys(Bytes(file.begin(), file.begin() + n), placed);
    for (std::size_t i = 0; i < 0x1C0; ++i) {
        Bytes bad = file;
        bad[i] ^= 0xFF;
        if (encore::placed_mobys(bad, placed)) {
            for (const auto& m : placed) encore::placed_var(bad, m, 0xD5C);
        }
    }
    for (std::size_t i = 0; i < packed.size(); ++i) {
        Bytes bad = packed;
        bad[i] ^= 0xA5;
        encore::wad_unpack(bad.data(), bad.size(), back);
    }
    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
