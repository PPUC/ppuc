-- PPUC game kit: GI colors from the running modes.
--
-- A mode may declare a base color; while it runs, the GI strings (all, or
-- the ones it names) take that color instead of the configured one:
--
--   kit.mode{name = "car_chase", color = "FF3000", giStrings = {1, 2}, ...}
--   kit.mode{name = "bounty", color = {[1] = "FF0000", [2] = "00FF00"}, ...}
--                                       -- a colour per string (others keep theirs)
--
-- Brightness stays with GI dimming (GameCore / rules); this module only
-- sets the color program of a string. With several colored modes running,
-- the setting gi_stack_effect decides:
--   top    the highest-priority mode's color
--   cycle  hard switch between the active colors every gi_cycle_ms
--   fade   cross-fade between them over gi_cycle_ms
-- No colored mode: the string returns to its configured color.
--
-- The color program runs on the io-board (one GI string = one LED
-- segment), so a fade costs one RS485 message per change of the program,
-- not a stream of colors (ppuc.setGiProgram). No colored mode is sent as
-- "default", which gives every LED its configured color back - in VPX, where
-- the plugin does not know the configuration, the table's own. Without
-- ppuc.setGiProgram the kit traces the programs ({"ev":"gi", ...}) and logs
-- once.

local GI = {}
kit.gi = GI

kit.settings.define{
  {"gi_mode_colors", true, about = "GI strings take the color of the running mode"},
  {"gi_stack_effect", "fade", values = {"top", "cycle", "fade"},
   about = "several colored modes: highest priority only, hard switching or cross-fading"},
  {"gi_cycle_ms", 2000, min = 250, max = 10000},
}

local current = {}   -- string -> program key, to send changes only

local function strings()
  local out = {}
  for n in pairs(machine and machine.gi or {}) do out[#out + 1] = n end
  table.sort(out)
  return out
end

local function appliesTo(m, n)
  if not m.giStrings then return true end
  for _, s in ipairs(m.giStrings) do if s == n then return true end end
  return false
end

-- A mode shown, not running (its tutorial in attract or in Pick a Mode):
-- its colour comes first while it is shown. GI.preview(name) / GI.preview(nil).
local preview
function GI.preview(name)
  if preview == name then return end
  preview = name
  GI.refresh()
end

-- Colors for one string, highest priority first, without duplicates.
function GI.colorsFor(n)
  local out, seen = {}, {}
  if not kit.setting("gi_mode_colors") then return out end
  local list = kit.modes.list()
  if preview then list = {preview, table.unpack(list)} end
  for _, name in ipairs(list) do
    local m = kit.modes.get(name)
    local c = m and m.color
    if type(c) == "table" then c = c[n] end
    if c and appliesTo(m, n) and not seen[c] then
      seen[c] = true
      out[#out + 1] = c
    end
  end
  return out
end

-- The program for one string: {colors = {...}, effect = ..., periodMs = ...}
function GI.programFor(n)
  local colors = GI.colorsFor(n)
  if #colors == 0 then
    return {colors = {machine.gi[n].color}, effect = "static", default = true}
  end
  local effect = kit.setting("gi_stack_effect")
  if #colors == 1 or effect == "top" then
    return {colors = {colors[1]}, effect = "static"}
  end
  return {colors = colors, effect = effect, periodMs = kit.setting("gi_cycle_ms")}
end

local warned = false
function GI.refresh()
  for _, n in ipairs(strings()) do
    local p = GI.programFor(n)
    local key = p.effect .. ":" .. table.concat(p.colors, ",") .. ":" .. tostring(p.periodMs)
    if current[n] ~= key then
      current[n] = key
      kit.trace("gi", {string = n, effect = p.effect, colors = table.concat(p.colors, ","),
                       periodMs = p.periodMs})
      kit.emit("giProgram", n, p)
      if ppuc.setGiProgram then
        if p.default then
          ppuc.setGiProgram(n, nil, "default")
        else
          ppuc.setGiProgram(n, p.colors, p.effect, p.periodMs or 0)
        end
      elseif not warned then
        warned = true
        kit.log("ppuc.setGiProgram missing: GI colors are traced only")
      end
    end
  end
end

kit.on("modeStarted", GI.refresh)
kit.on("modeStopped", GI.refresh)
kit.on("settingChanged", function(name)
  if name:sub(1, 3) == "gi_" then GI.refresh() end
end)
kit.on("gameEnd", GI.refresh)

-- GI brightness (ppuc.game.gi, 0-8 per string; nil = the configured on
-- level). Three layers, as on the machine's ROM:
--
--   kit.gi.setLevel(level [, strings])   the rules' standing level (the ROM's
--       base level: on in a game, the power saver in attract)
--   kit.gi.effect(name, steps [, opts])  a light effect that takes the GI for
--       a while (the ROM's leffs: a shot's sweep dims, Gun Multiball goes
--       dark). steps: a level held until kit.gi.stop(name), or a list
--       {{level, ms}, ...} played once. opts: strings = {1, 2, 5} (default:
--       all), priority (default 0; the highest running effect has the GI, the
--       newest among equals). The same name again restarts it.
--   kit.gi.override(level) / release()   above everything (Trinity's mode
--       pick darkens the playfield); release gives back whatever is below.
--
-- GameCore lights every string at game, ball and attract start and darkens
-- them on a tilt; the kit follows: effects end with the ball and on a tilt,
-- nothing is sent while tilted, and what the rules have is sent again after
-- GameCore lit the GI.
GI.levels = {}         -- string -> standing level (nil: on)
GI.overridden = nil
local effects = {}     -- running effects by name
local effectSeq = 0
local sent = {}        -- string -> last level sent ("on" for nil, false: unknown)

local function covers(e, n)
  if not e.strings then return true end
  for _, s in ipairs(e.strings) do if s == n then return true end end
  return false
end

local function topEffect(n)
  local best
  for _, e in pairs(effects) do
    if covers(e, n) and (not best or e.priority > best.priority
        or (e.priority == best.priority and e.seq > best.seq)) then
      best = e
    end
  end
  return best
end

-- The level string n should have now (nil: on).
function GI.levelFor(n)
  if GI.overridden ~= nil then return GI.overridden end
  local e = topEffect(n)
  if e then return e.level end
  return GI.levels[n]
end

function GI.apply()
  if not (ppuc.game and ppuc.game.gi) or kit.tilted() then return end
  local want, changed, same, first = {}, {}, true, nil
  local all = strings()
  for _, n in ipairs(all) do
    local v = GI.levelFor(n)
    want[n] = v == nil and "on" or v
    if sent[n] ~= want[n] then changed[#changed + 1] = n end
    if first == nil then first = want[n] elseif want[n] ~= first then same = false end
  end
  if #changed == 0 then return end
  if same then
    ppuc.game.gi(first ~= "on" and first or nil)
    for _, n in ipairs(all) do sent[n] = first end
  else
    for _, n in ipairs(changed) do
      ppuc.game.gi(want[n] ~= "on" and want[n] or nil, n)
      sent[n] = want[n]
    end
  end
end

local function filterStrings(list)
  if not list then return nil end
  local known, out = {}, {}
  for _, n in ipairs(strings()) do known[n] = true end
  for _, n in ipairs(list) do if known[n] then out[#out + 1] = n end end
  return out
end

function GI.setLevel(level, list)
  local only = filterStrings(list)
  for _, n in ipairs(only or strings()) do GI.levels[n] = level end
  GI.apply()
end

function GI.stop(name)
  local e = effects[name]
  if not e then return end
  effects[name] = nil
  if e.timer then e.timer:cancel() end
  GI.apply()
end

function GI.effect(name, steps, opts)
  opts = opts or {}
  local old = effects[name]
  if old and old.timer then old.timer:cancel() end
  effectSeq = effectSeq + 1
  local e = {name = name, priority = opts.priority or 0, seq = effectSeq,
             strings = filterStrings(opts.strings)}
  effects[name] = e
  if type(steps) ~= "table" then
    e.level = steps
    GI.apply()
    return e
  end
  local i = 0
  local function step()
    if effects[name] ~= e then return end
    i = i + 1
    local s = steps[i]
    if not s then
      effects[name] = nil
      GI.apply()
      return
    end
    e.level = s[1]
    GI.apply()
    e.timer = kit.after(s[2], step)
  end
  step()
  return e
end

function GI.running(name) return effects[name] ~= nil end

function GI.override(level)
  GI.overridden = level
  GI.apply()
end
function GI.release()
  if GI.overridden == nil then return end
  GI.overridden = nil
  GI.apply()
end

local function stopEffects()
  for name, e in pairs(effects) do
    if e.timer then e.timer:cancel() end
    effects[name] = nil
  end
end
-- GameCore has just lit every string
local function lit()
  for _, n in ipairs(strings()) do sent[n] = "on" end
  GI.apply()
end
kit.on("gameStart", function() GI.levels = {}; lit() end)
kit.on("ballStart", lit)
kit.on("attractStart", lit)
kit.on("ballEnd", function() stopEffects(); GI.overridden = nil; GI.apply() end)
local function tiltedNow()
  stopEffects()
  for _, n in ipairs(strings()) do sent[n] = false end
end
kit.on("tilt", tiltedNow)
kit.on("slamTilt", tiltedNow)
kit.on("gameEnd", function() stopEffects(); GI.overridden = nil; GI.levels = {} end)
