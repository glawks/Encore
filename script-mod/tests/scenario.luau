local M = T.MEM
local STORY, GROUPS, COUNTS = 0x1395B8, 0x19B2E8, 0x19B4A8
T.map = 0x1A79F0
local function check(name, cond) print((cond and "PASS " or "FAIL ") .. name) if not cond then FAILED = true end end
-- 1. Snivelak, beaten (0x83 = 2): landing resets it.
buffer.writeu8(M, STORY + 0x83, 2)
T.load(16)
check("snivelak reset", buffer.readu8(M, STORY + 0x83) == 0)
-- 2. Oozla: auto learning on a boss death.
T.load(1)
buffer.writeu8(M, STORY + 0x40, 1)
buffer.writeu8(M, GROUPS + 16 + 3, 0x80)
local uid = 0x21 -- odd: high nibble of byte 0x10
buffer.writeu8(M, COUNTS + 0x400 + 0x10, 0x18) -- low nibble has bit 3 + count 0 (8), high nibble 1
-- noise: another enemy count raised
buffer.writeu8(M, COUNTS + 0x400 + 0x30, 0x02)
local moby = 0x200000
buffer.writeu16(M, moby + 0xAA, 2701)
buffer.writei16(M, moby + 0xB2, uid)
T.death(moby)
T.frames(15 * 60 + 1)
print("learned = " .. tostring(T.settings.learned))
check("learned oozla", string.find(T.settings.learned, "^1:") ~= nil)
check("learned only boss count", string.find(T.settings.learned, "n21") ~= nil and string.find(T.settings.learned, "n60") == nil)
-- leave and come back: flags reset
T.load(2)
T.load(1)
check("story reset", buffer.readu8(M, STORY + 0x40) == 0)
check("group reset", buffer.readu8(M, GROUPS + 16 + 3) == 0)
check("boss count cleared, bit 3 kept", buffer.readu8(M, COUNTS + 0x400 + 0x10) == 0x08)
check("noise count kept", buffer.readu8(M, COUNTS + 0x400 + 0x30) == 0x02)
-- 3. death reload on the same planet does not reset
buffer.writeu8(M, STORY + 0x40, 1)
T.load(1, 1)
check("resume keeps", buffer.readu8(M, STORY + 0x40) == 1)
-- 4. Learn key on Dobbo (unknown boss)
T.load(9)
buffer.writeu8(M, STORY + 0x50, 3)
buffer.writeu8(M, COUNTS + 9 * 0x400 + 5, 0x01) -- uid 10 count 1
T.press("F9")
check("key learned dobbo", string.find(T.settings.learned, "9:s50=00,n" .. string.format("%x", 10)) ~= nil)
-- 5. controller combo learns too (L2+R2 held, Select pressed): bits clear while held
T.load(7)
buffer.writeu8(M, STORY + 0x60, 1)
T.pad(bit32.bnot(0x0300) % 65536) -- L2 R2 held
T.pad(bit32.bnot(0x0301) % 65536) -- + Select
T.frames(1)
check("pad learned siberius", string.find(T.settings.learned, "7:s60=00") ~= nil)
-- 6. round trip: parse what was saved
print("final learned = " .. T.settings.learned)
-- 7. rematch off: nothing reset
T.settings.rematch = "off"
buffer.writeu8(M, STORY + 0x83, 2)
T.load(16)
check("off leaves snivelak", buffer.readu8(M, STORY + 0x83) == 2)
T.settings.rematch = "16"
T.load(3)
T.load(16)
check("single planet resets", buffer.readu8(M, STORY + 0x83) == 0)
-- 8. a big enemy elsewhere (a Protopet on Grelbin) is not a boss: nothing learned
T.settings.rematch = "all"
local before = T.settings.learned
T.load(19)
buffer.writeu8(M, STORY + 0x70, 1)
buffer.writeu16(M, moby + 0xAA, 2921)
T.death(moby)
T.frames(15 * 60 + 1)
check("protopet on grelbin ignored", T.settings.learned == before)
print(FAILED and "SOME FAILED" or "ALL PASSED")
