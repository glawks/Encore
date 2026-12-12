-- Mock of OpenRAC's script API for testing Encore offline.
local MEM = buffer.create(32 * 1024 * 1024)
local settings = { rematch = "all", learn = true, learn_key = "F9", learned = "", verbose = true }
local hooks_before, hooks_after, frames, pads = {}, {}, {}, {}
local pressed_now = {}
LOG = {}
local function cat(...) local t = {} for i = 1, select("#", ...) do t[i] = tostring((select(i, ...))) end return table.concat(t, " ") end
openrac = {
  version = VERSION or "ntsc", game = "rac2", api = "1.42", platform = "test",
  log = function(...) table.insert(LOG, cat(...)) print("[log] " .. cat(...)) end,
  warn = function(...) table.insert(LOG, "WARN " .. cat(...)) print("[warn] " .. cat(...)) end,
  setting = function(k) return settings[k] end,
  set_setting = function(k, v) settings[k] = v return true end,
  on_settings = function(fn) end,
  before = function(id, fn) hooks_before[id] = fn end,
  after = function(id, fn) hooks_after[id] = fn end,
  on_frame = function(fn) table.insert(frames, fn) end,
  on_pad = function(fn) table.insert(pads, fn) end,
  pressed = function(b) return pressed_now[b] == true end,
  read = function(kind, a)
    if kind == "u8" then return buffer.readu8(MEM, a)
    elseif kind == "u16" then return buffer.readu16(MEM, a)
    elseif kind == "i16" then return buffer.readi16(MEM, a)
    elseif kind == "u32" then return buffer.readu32(MEM, a)
    elseif kind == "i32" then return buffer.readi32(MEM, a) end
    error("kind " .. kind)
  end,
  write = function(kind, a, v)
    if kind == "u8" then buffer.writeu8(MEM, a, v) elseif kind == "u32" then buffer.writeu32(MEM, a, v)
    elseif kind == "i32" then buffer.writei32(MEM, a, v) else error("kind " .. kind) end
  end,
}
T = {
  MEM = MEM, settings = settings,
  load = function(level, resume) buffer.writei32(MEM, T.map, level) hooks_before["rac2.level.load"](0, resume or 0) end,
  death = function(moby) hooks_after["rac2.moby.record_death"](moby, 0, 0) end,
  frames = function(n) for _ = 1, n do for _, f in frames do f() end end end,
  press = function(b) pressed_now[b] = true T.frames(1) pressed_now[b] = nil end,
  pad = function(word) local r = buffer.create(18) buffer.writeu16(r, 0, word) for _, f in pads do f(0, r) end end,
}
