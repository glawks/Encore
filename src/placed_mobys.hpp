// SPDX-License-Identifier: GPL-3.0-or-later
// Encore: the mobys Up Your Arsenal's level data places, read before the level makes them.
//
// A level's gameplay file waits packed in memory while the level starts (level_wad_buffer; the
// game unpacks it a moment later in level_load_gameplay). It names every placed moby: its class,
// uid, object group and own variables. With it Encore knows a boss's uid and group on any save,
// also when the save's flags keep him out of the level, with nothing to learn first.
//
// The file is Insomniac's "WAD" LZ stream (docs of the format: OpenRAC's port/assets/disc/wad.cpp,
// after ReRAC). Everything is bounds checked: a stream or list that doesn't add up gives nothing.
// Apart from the game, so it can be tested on its own (tests/test_placed_mobys.cpp).
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace encore {

using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kWadHeader = 0x10;
constexpr std::size_t kMaxUnpacked = 16u << 20;  // far past any level's gameplay file

// Unpacks the WAD stream at `src`, of which `readable` bytes may be read. False on anything else.
inline bool wad_unpack(const std::uint8_t* src, std::size_t readable, Bytes& out) {
    out.clear();
    if (src == nullptr || readable < kWadHeader || std::memcmp(src, "WAD", 3) != 0) return false;
    std::uint32_t total = 0;
    std::memcpy(&total, src + 3, 4);  // the stream's size, header included
    if (total <= kWadHeader || total > readable) return false;
    const std::uint8_t* in = src + kWadHeader;
    const std::size_t end = total - kWadHeader;
    std::size_t at = 0;
    bool ok = true;
    auto next = [&]() -> std::size_t {
        if (at >= end) {
            ok = false;
            return 0;
        }
        return in[at++];
    };
    auto literals = [&](std::size_t n) {
        if (end - at < n || out.size() + n > kMaxUnpacked) {
            ok = false;
            return;
        }
        out.insert(out.end(), in + at, in + at + n);
        at += n;
    };
    while (ok && at < end) {
        const std::size_t flag = next();
        if (flag < 0x10) {  // a literal run
            literals(flag == 0 ? next() + 18 : flag + 3);
            continue;
        }
        std::size_t length = 0, back = 0, little = 0;
        if (flag < 0x20) {  // a far match, a pad or a dummy packet
            std::size_t ml = flag & 7;
            if (ml == 0) ml = next() + 7;
            const std::size_t b0 = next();
            const std::size_t far = next() * 0x40 + (b0 >> 2);
            const std::size_t a = (flag >> 3) & 1;
            if (a == 0 && far == 0) {
                if (ml != 1) {  // pad: on at the next 0x1000 bytes of packets
                    at = (at + 0xFFF) & ~std::size_t{0xFFF};
                    continue;
                }
                literals(b0 & 3);
                continue;
            }
            length = ml + 2;
            back = 0x4000 * (a + 1) + far;
            little = b0;
        } else if (flag < 0x40) {  // a medium or big match
            std::size_t ml = flag & 0x1F;
            if (ml == 0) ml = next() + 0x1F;
            const std::size_t b1 = next();
            length = ml + 2;
            back = next() * 0x40 + (b1 >> 2) + 1;
            little = b1;
        } else {  // a little match
            length = (flag >> 5) + 1;
            back = next() * 8 + ((flag >> 2) & 7) + 1;
            little = flag;
        }
        if (!ok || back == 0 || back > out.size() || out.size() + length > kMaxUnpacked) return false;
        // Byte by byte: a match may overlap what it writes.
        for (std::size_t i = 0; i < length; ++i) {
            const std::uint8_t byte = out[out.size() - back];
            out.push_back(byte);
        }
        literals(little & 3);
    }
    if (!ok) out.clear();
    return ok;
}

struct PlacedMoby {
    int oclass = 0;
    int uid = -1;
    int group = -1;  // its object group, -1 none
    int flags = 0;   // what keeps it out of the level: 1, 2 its group done; 4, 8 its kill count
    std::size_t vars = 0, vars_size = 0;  // its own variables, in the unpacked file (size 0: none)
};

// A 32-bit word of the unpacked file, `none` past its end.
inline std::int32_t word_at(const Bytes& file, std::size_t at, std::int32_t none = -1) {
    if (at > file.size() || file.size() - at < 4) return none;
    std::int32_t v = 0;
    std::memcpy(&v, file.data() + at, 4);
    return v;
}

// A variable of a placed moby, -1 when it has none there.
inline std::int32_t placed_var(const Bytes& file, const PlacedMoby& m, std::size_t offset) {
    return m.vars_size >= 4 && offset <= m.vars_size - 4 ? word_at(file, m.vars + offset) : -1;
}

// The placed mobys of an unpacked gameplay file (level_load_gameplay's section 0x4C, with the
// variables' directory 0x5C and data 0x60). False when the file is not one.
inline bool placed_mobys(const Bytes& file, std::vector<PlacedMoby>& out) {
    constexpr std::size_t kRecord = 0x6C;  // as far as the variables' index
    constexpr int kMaxPlaced = 0x1000;
    out.clear();
    const std::int32_t section = word_at(file, 0x4C, 0);
    const std::int32_t table = word_at(file, 0x5C, 0);
    const std::int32_t data = word_at(file, 0x60, 0);
    if (section <= 0 || table < 0 || data < 0) return false;
    const std::int32_t count = word_at(file, static_cast<std::size_t>(section));
    if (count <= 0 || count > kMaxPlaced) return false;
    std::size_t at = static_cast<std::size_t>(section) + 0x10;
    for (int i = 0; i < count; ++i) {
        const std::int32_t size = word_at(file, at);
        if (size < static_cast<std::int32_t>(kRecord) || size > 0x400 || file.size() - at < static_cast<std::size_t>(size)) {
            out.clear();
            return false;
        }
        PlacedMoby m;
        m.group = word_at(file, at + 0x04);
        m.flags = word_at(file, at + 0x0C);
        m.uid = word_at(file, at + 0x10);
        m.oclass = word_at(file, at + 0x28);
        const std::int32_t index = word_at(file, at + 0x68);
        if (index >= 0 && table > 0 && data > 0) {
            const std::size_t entry = static_cast<std::size_t>(table) + static_cast<std::size_t>(index) * 8;
            const std::int32_t offset = word_at(file, entry), length = word_at(file, entry + 4);
            const std::size_t start = static_cast<std::size_t>(data) + static_cast<std::size_t>(offset < 0 ? 0 : offset);
            if (offset >= 0 && length > 0 && start <= file.size() && file.size() - start >= static_cast<std::size_t>(length)) {
                m.vars = start;
                m.vars_size = static_cast<std::size_t>(length);
            }
        }
        out.push_back(m);
        at += static_cast<std::size_t>(size) & ~std::size_t{3};
    }
    return true;
}

}  // namespace encore
