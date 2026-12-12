--!strict
-- Encore: boss rematches for Going Commando (README.md).
--
-- A boss in Going Commando stays gone because the game remembers the win in its progress tables:
--   * the story bytes (save chunk 5, g_game_flag_table, 256 bytes),
--   * the level's 16 object-group states (chunk 3004, g_moby_group_flags: bit 7 = group done),
--   * the level's moby counts (chunk 3005, g_moby_nibble_table: a nibble per moby uid, raised when
--     the moby is done; the low three bits are the count).
-- As the player lands on a planet chosen in the settings, the mod puts the boss's entries back to
-- their pre-fight values before the level reads them, so the boss sets himself up again.
--
-- Which entries belong to which boss: Snivelak's is proven by OpenRAC's save editor (story byte
-- 0x83: 0 not met, 1 fight under way, 2 beaten). The others are learned at run time: the mod
-- snapshots the tables as each level loads, and when a boss dies (a known boss class) or the player
-- presses the Learn key, it keeps what changed since the landing as that planet's recipe, saved in
-- the "learned" setting.

-- Addresses per disc (NTSC-U v1.01 from rac2-decomp's names; PAL and USA v2.00 from OpenRAC's
-- port/game/rac2-<disc>/release/release_names.json).
type Disc = { story: number, map: number, groups: number, counts: number }
local DISCS: { [string]: Disc } = {
	ntsc = { story = 0x001395B8, map = 0x001A79F0, groups = 0x0019B2E8, counts = 0x0019B4A8 },
	pal = { story = 0x00139638, map = 0x001A7A78, groups = 0x0019B368, counts = 0x0019B528 },
	ntsc2 = { story = 0x001395B8, map = 0x001A79F8, groups = 0x0019B2E8, counts = 0x0019B4A8 },
}

local STORY_SIZE = 0x100
local GROUPS_PER_LEVEL = 16
local COUNTS_PER_LEVEL = 0x400
local LEVELS = 31

local LEVEL_NAMES: { [number]: string } = {
	[0] = "Aranos", [1] = "Oozla", [2] = "Maktar Nebula", [3] = "Endako", [4] = "Barlow",
	[5] = "Feltzin System", [6] = "Notak", [7] = "Siberius", [8] = "Tabora", [9] = "Dobbo",
	[10] = "Hrugis Cloud", [11] = "Joba", [12] = "Todano", [13] = "Boldan", [14] = "Aranos Prison",
	[15] = "Gorn", [16] = "Snivelak", [17] = "Smolg", [18] = "Damosel", [19] = "Grelbin",
	[20] = "Yeedil", [22] = "Dobbo Orbit", [23] = "Damosel Orbit", [24] = "Ship Shack",
	[25] = "Wupash Nebula", [26] = "Jamming Array", [30] = "Insomniac Museum",
}

-- Boss classes per level, from rac2-decomp's docs/game/moby-dispatch.tsv and the bosses' update
-- code. A death of one of these on its own level starts learning. Every one of these bosses keeps its
-- win in an object group's "done" bit (g_moby_group_flags[group + level * 16] & 0x80, the group
-- being the moby's byte +0xB0, from the level's data on the disc) except Snivelak's, which uses
-- story byte 0x83. The arena bosses are left out: the arena replays them.
local BOSS_CLASSES: { [number]: { [number]: string } } = {
	[1] = { [2644] = "Swamp Monster II", [2701] = "Swamp Monster I", [2702] = "Swamp Monster I" },
	[3] = { [3210] = "Endako boss" },
	[16] = { [3961] = "Thug Leader (Snivelak)" },
	[23] = { [3967] = "Mothership" },
}

-- Story bytes never taken into a recipe: once-per-arrival marks, and the item randomizer's tag.
local STORY_SKIP: { [number]: boolean } = { [0xA3] = true }
for i = 0xC0, 0xC7 do
	STORY_SKIP[i] = true
end

-- A recipe: what to put back for one level.
type Recipe = {
	story: { [number]: number }, -- story byte offset -> value before the fight
	groups: { [number]: number }, -- group index -> byte before the fight
	counts: { [number]: boolean }, -- moby uid -> its count goes back to 0
}

local function new_recipe(): Recipe
	return { story = {}, groups = {}, counts = {} }
end

-- Built-in recipes, in the "learned" setting's format (below). Snivelak's is proven (OpenRAC
-- launcher/docs/RAC2_SAVE_FORMAT.md, "snivelak-boss-beaten"). To ship more bosses, paste a
-- player's "Learned bosses" setting here: every copy of the mod then knows them.
local BUILTIN_TEXT = "16:s83=00"

local disc = DISCS[openrac.version]
if disc == nil then
	openrac.warn(`no addresses for disc '{openrac.version}': the mod does nothing`)
	return
end

local function log(...)
	openrac.log(...)
end

local function verbose(): boolean
	return openrac.setting("verbose") == true
end

-- The learned recipes, as the "learned" setting keeps them:
--   level:entry,entry;level:entry,...   entry = s<off>=<val> | g<group>=<val> | n<uid>   (hex)
local learned: { [number]: Recipe } = {}

local function parse(text: string): { [number]: Recipe }
	local out: { [number]: Recipe } = {}
	for part in string.gmatch(text, "[^;]+") do
		local level_text, body = string.match(part, "^%s*(%d+)%s*:(.*)$")
		local level = tonumber(level_text)
		if level ~= nil and body ~= nil then
			local recipe = new_recipe()
			for entry in string.gmatch(body, "[^,]+") do
				local kind, a, b = string.match(entry, "^%s*([sgn])(%x+)=?(%x*)%s*$")
				local key = if a ~= nil then tonumber(a, 16) else nil
				local value = if b ~= nil and b ~= "" then tonumber(b, 16) else 0
				if kind == "s" and key ~= nil and key < STORY_SIZE then
					recipe.story[key] = value or 0
				elseif kind == "g" and key ~= nil and key < GROUPS_PER_LEVEL then
					recipe.groups[key] = value or 0
				elseif kind == "n" and key ~= nil and key < COUNTS_PER_LEVEL * 2 then
					recipe.counts[key] = true
				end
			end
			out[level] = recipe
		end
	end
	return out
end

local BUILTIN = parse(BUILTIN_TEXT)

local function sorted_keys(t: { [number]: any }): { number }
	local keys = {}
	for k in t do
		table.insert(keys, k)
	end
	table.sort(keys)
	return keys
end

local function serialize(): string
	local parts = {}
	for _, level in sorted_keys(learned) do
		local recipe = learned[level]
		local entries = {}
		for _, off in sorted_keys(recipe.story) do
			table.insert(entries, string.format("s%02x=%02x", off, recipe.story[off]))
		end
		for _, group in sorted_keys(recipe.groups) do
			table.insert(entries, string.format("g%x=%02x", group, recipe.groups[group]))
		end
		for _, uid in sorted_keys(recipe.counts) do
			table.insert(entries, string.format("n%x", uid))
		end
		if #entries > 0 then
			table.insert(parts, `{level}:{table.concat(entries, ",")}`)
		end
	end
	return table.concat(parts, ";")
end

learned = parse((openrac.setting("learned") :: string?) or "")
openrac.on_settings(function()
	learned = parse((openrac.setting("learned") :: string?) or "")
end)

local function current_level(): number
	return openrac.read("i32", disc.map)
end

local function level_name(level: number): string
	return LEVEL_NAMES[level] or `level {level}`
end

local function rematch_wanted(level: number): boolean
	local choice = openrac.setting("rematch") :: string
	if choice == "off" then
		return false
	elseif choice == "all" then
		return true
	end
	return tonumber(choice) == level
end

-- Memory helpers ------------------------------------------------------------------------------

local function count_address(level: number, uid: number): (number, boolean)
	return disc.counts + level * COUNTS_PER_LEVEL + bit32.rshift(uid, 1), bit32.band(uid, 1) == 1
end

local function read_count(level: number, uid: number): number
	local address, high = count_address(level, uid)
	local byte = openrac.read("u8", address)
	return if high then bit32.rshift(byte, 4) else bit32.band(byte, 0xF)
end

local function clear_count(level: number, uid: number)
	local address, high = count_address(level, uid)
	local byte = openrac.read("u8", address)
	-- Only the count's three bits; bit 3 of the nibble is not part of it and stays.
	if high then
		byte = bit32.band(byte, 0x8F)
	else
		byte = bit32.band(byte, 0xF8)
	end
	openrac.write("u8", address, byte)
end

-- Reads `size` bytes from `address` into a buffer (four at a time: fewer calls into the game).
local function snapshot_block(address: number, size: number): buffer
	local out = buffer.create(size)
	for i = 0, size - 4, 4 do
		buffer.writeu32(out, i, openrac.read("u32", address + i))
	end
	return out
end

type Snapshot = { level: number, story: buffer, groups: buffer, counts: buffer }

local function snapshot(level: number): Snapshot
	return {
		level = level,
		story = snapshot_block(disc.story, STORY_SIZE),
		groups = snapshot_block(disc.groups + level * GROUPS_PER_LEVEL, GROUPS_PER_LEVEL),
		counts = snapshot_block(disc.counts + level * COUNTS_PER_LEVEL, COUNTS_PER_LEVEL),
	}
end

-- Rematch -------------------------------------------------------------------------------------

local function apply(level: number, recipe: Recipe, what: string): number
	local n = 0
	for off, value in recipe.story do
		local address = disc.story + off
		local was = openrac.read("u8", address)
		if was ~= value then
			openrac.write("u8", address, value)
			n += 1
			if verbose() then
				log(`{what}: story byte 0x{string.format("%02X", off)} {was} -> {value}`)
			end
		end
	end
	for group, value in recipe.groups do
		local address = disc.groups + level * GROUPS_PER_LEVEL + group
		local was = openrac.read("u8", address)
		if was ~= value then
			openrac.write("u8", address, value)
			n += 1
			if verbose() then
				log(`{what}: group {group} 0x{string.format("%02X", was)} -> 0x{string.format("%02X", value)}`)
			end
		end
	end
	for uid in recipe.counts do
		if read_count(level, uid) ~= 0 then
			clear_count(level, uid)
			n += 1
			if verbose() then
				log(`{what}: moby {uid}'s count cleared`)
			end
		end
	end
	return n
end

local function rematch(level: number)
	local recipes: { Recipe } = {}
	if BUILTIN[level] ~= nil then
		table.insert(recipes, BUILTIN[level])
	end
	if learned[level] ~= nil then
		table.insert(recipes, learned[level])
	end
	if #recipes == 0 then
		if verbose() then
			log(`{level_name(level)}: no boss known here yet`)
		end
		return
	end
	local n = 0
	for _, recipe in recipes do
		n += apply(level, recipe, level_name(level))
	end
	if n > 0 then
		log(`{level_name(level)}: boss reset for a rematch ({n} flags put back)`)
	else
		log(`{level_name(level)}: boss not beaten yet, nothing to reset`)
	end
end

-- Learning ------------------------------------------------------------------------------------

local arrival: Snapshot? = nil -- the tables as the level was landed on (after any rematch reset)
local boss_uid: number? = nil -- the boss that died on this visit, when a known class did
local boss_seen_tick: number? = nil
local learn_pending = false -- a learn was taken this visit: take it again as the player leaves
local tick = 0

local LEARN_DELAY = 15 * 60 -- ticks after a boss's death before learning (his scene sets flags)

-- What changed since the landing, merged into the level's learned recipe.
local function learn(reason: string)
	local before = arrival
	if before == nil then
		return
	end
	local level = before.level
	local recipe = learned[level] or new_recipe()
	local added = 0
	local after = snapshot(level) -- one pass of word reads, then compared here

	for off = 0, STORY_SIZE - 1 do
		local was = buffer.readu8(before.story, off)
		local now = buffer.readu8(after.story, off)
		if was ~= now and not STORY_SKIP[off] and recipe.story[off] == nil then
			recipe.story[off] = was
			added += 1
		end
	end
	for group = 0, GROUPS_PER_LEVEL - 1 do
		local was = buffer.readu8(before.groups, group)
		local now = buffer.readu8(after.groups, group)
		if was ~= now and recipe.groups[group] == nil then
			recipe.groups[group] = was
			added += 1
		end
	end
	if boss_uid ~= nil then
		-- The boss's own count only: the others are the enemies and crates of the visit.
		if recipe.counts[boss_uid] == nil and read_count(level, boss_uid) ~= 0 then
			recipe.counts[boss_uid] = true
			added += 1
		end
	else
		-- Learned by the key, the boss unknown: every count the visit raised from 0.
		for i = 0, COUNTS_PER_LEVEL - 1 do
			local was = buffer.readu8(before.counts, i)
			local now = buffer.readu8(after.counts, i)
			if was ~= now then
				if bit32.band(was, 7) == 0 and bit32.band(now, 7) ~= 0 and not recipe.counts[i * 2] then
					recipe.counts[i * 2] = true
					added += 1
				end
				if bit32.band(was, 0x70) == 0 and bit32.band(now, 0x70) ~= 0 and not recipe.counts[i * 2 + 1] then
					recipe.counts[i * 2 + 1] = true
					added += 1
				end
			end
		end
	end

	if added == 0 then
		if verbose() then
			log(`{level_name(level)}: {reason}: nothing new to learn`)
		end
		return
	end
	learned[level] = recipe
	local text = serialize()
	if openrac.set_setting("learned", text) then
		log(`{level_name(level)}: {reason}: learned {added} flags; the boss can be rematched here now`)
	else
		openrac.warn(`{level_name(level)}: {reason}: learned {added} flags but could not save them (setting too long?)`)
	end
	if verbose() then
		log(`learned: {text}`)
	end
end

-- Hooks ---------------------------------------------------------------------------------------

local last_level: number? = nil

openrac.before("rac2.level.load", function(_load: number, resume: number)
	local level = current_level()
	if level < 0 or level >= LEVELS then
		return
	end

	-- Leaving a level where something was learned: take what its last scenes set too.
	if learn_pending and arrival ~= nil and openrac.setting("learn") == true then
		learn("on leaving")
	end

	-- A reload after a death on the same planet is not a new landing: keep the boss as he is.
	local fresh = not (resume ~= 0 and last_level == level)
	last_level = level
	if not fresh then
		return
	end

	if rematch_wanted(level) then
		rematch(level)
	end

	arrival = snapshot(level)
	boss_uid = nil
	boss_seen_tick = nil
	learn_pending = false
end)

openrac.after("rac2.moby.record_death", function(moby: number, _flags: number, _arg: number)
	if moby == 0 then
		return
	end
	local level = current_level()
	local classes = BOSS_CLASSES[level]
	if classes == nil then
		return
	end
	local class = openrac.read("u16", moby + 0xAA)
	local name = classes[class]
	if name == nil then
		return
	end
	local uid = openrac.read("i16", moby + 0xB2)
	log(`{name} beaten (class {class}, moby {uid}, group {openrac.read("u8", moby + 0xB0)}) on {level_name(level)}`)
	if boss_seen_tick == nil then
		if uid >= 0 then
			boss_uid = uid
		end
		boss_seen_tick = tick
	end
end)

-- The Learn key, or L2 + R2 held and Select pressed on the first controller.
local SELECT, L2, R2 = 0x0001, 0x0100, 0x0200
local pad_select_was = false
local pad_learn = false

openrac.on_pad(function(port: number, report: buffer)
	if port ~= 0 or buffer.len(report) < 2 then
		return
	end
	local held = bit32.bnot(buffer.readu16(report, 0)) -- a bit is clear while held
	local select_now = bit32.band(held, SELECT) ~= 0
	if select_now and not pad_select_was and bit32.band(held, L2) ~= 0 and bit32.band(held, R2) ~= 0 then
		pad_learn = true
	end
	pad_select_was = select_now
end)

local function key_pressed(): boolean
	local binds = (openrac.setting("learn_key") :: string?) or ""
	for bind in string.gmatch(binds, "[^,]+") do
		if openrac.pressed(bind) then
			return true
		end
	end
	return false
end

openrac.on_frame(function()
	tick += 1
	if key_pressed() or pad_learn then
		pad_learn = false
		if arrival == nil then
			log("Learn: land on a planet first")
		else
			boss_uid = nil -- by hand: the boss is not known, take the visit's counts too
			learn("learn key")
			learn_pending = true
		end
	end
	if boss_seen_tick ~= nil and not learn_pending and tick - boss_seen_tick >= LEARN_DELAY then
		if openrac.setting("learn") == true then
			learn("boss beaten")
			learn_pending = true
		end
	end
end)

log(`ready on {openrac.version}: rematch '{openrac.setting("rematch")}', {#sorted_keys(learned)} planets learned`)
