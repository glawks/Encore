// SPDX-License-Identifier: GPL-3.0-or-later
// For the tests: a small gameplay file as Up Your Arsenal's levels have it, and its WAD stream.
#pragma once

#include <cstdint>
#include <cstring>
#include <vector>

namespace encore_test {

using Bytes = std::vector<std::uint8_t>;

struct Moby {
    int oclass, uid, group, flags;
    std::vector<std::pair<int, int>> vars;  // offset, value: his own variables
};

inline void put(Bytes& b, std::size_t at, std::int32_t v) {
    if (b.size() < at + 4) b.resize(at + 4);
    std::memcpy(&b[at], &v, 4);
}

inline Bytes gameplay_file(const std::vector<Moby>& mobys) {
    constexpr int kSize = 0x88, kVars = 0xD80;
    const int count = static_cast<int>(mobys.size());
    const int section = 0xA0, table = section + 0x10 + count * kSize, data = table + count * 8;
    Bytes b(static_cast<std::size_t>(data + count * kVars));
    put(b, 0x4C, section);
    put(b, 0x5C, table);
    put(b, 0x60, data);
    put(b, section, count);
    for (int i = 0; i < count; ++i) {
        const Moby& m = mobys[i];
        const std::size_t r = section + 0x10 + i * kSize;
        put(b, r, kSize);
        put(b, r + 0x04, m.group);
        put(b, r + 0x0C, m.flags);
        put(b, r + 0x10, m.uid);
        put(b, r + 0x28, m.oclass);
        put(b, r + 0x68, m.vars.empty() ? -1 : i);
        put(b, table + i * 8, i * kVars);
        put(b, table + i * 8 + 4, kVars);
        for (const auto& [at, value] : m.vars) put(b, data + i * kVars + at, value);
    }
    return b;
}

// A stream of literal runs with a dummy packet between them (two runs never touch), runs of one byte
// as matches.
inline Bytes wad(const Bytes& file) {
    Bytes out = {'W', 'A', 'D', 0, 0, 0, 0, 'T', 'E', 'S', 'T', 0, 0, 0, 0, 0};
    std::size_t at = 0;
    while (at < file.size()) {
        std::size_t run = 0;
        while (at > 0 && at + run < file.size() && run < 200 && file[at + run] == file[at - 1]) ++run;
        if (run >= 40) {  // a big match, one byte back
            out.insert(out.end(), {0x20, static_cast<std::uint8_t>(run - 0x21), 0x00, 0x00});
            at += run;
            continue;
        }
        const std::size_t n = std::min<std::size_t>(file.size() - at, 18);
        if (n < 4) {
            out.insert(out.end(), {0x11, static_cast<std::uint8_t>(n), 0x00});
        } else {
            out.insert(out.end(), {0x11, 0x00, 0x00, static_cast<std::uint8_t>(n - 3)});
        }
        out.insert(out.end(), file.begin() + at, file.begin() + at + n);
        at += n;
    }
    const std::uint32_t size = static_cast<std::uint32_t>(out.size());
    std::memcpy(&out[3], &size, 4);
    return out;
}

}  // namespace encore_test
