-- PPUC game kit: shots.
--
-- Rules talk about shots ("left_loop"), not switch numbers. A game maps its
-- switches once (shots.lua):
--
--   kit.shots.define("left_loop",  {switches = {71}, group = "loops", lockMs = 3000})
--   kit.shots.define("right_loop", {switches = {42}, group = "loops", lockMs = 3000})
--   kit.shots.define("left_ramp",  {switches = {43}, lamps = {45}})
--
-- `lamps` (optional): the inserts that belong to the shot (its arrow);
-- mode tutorials flash them (kit/0180-kit-tutorials.lua).
--
-- A shot fires when one of its switches closes. Shots in a `group` share a
-- lock: the first switch decides the shot and the whole group is ignored
-- for lockMs (an orbit passes several loop switches but is one shot).
--
-- Delivery order: running modes by priority (kit.modes), then base
-- handlers registered with kit.onShot(name, fn). A handler that returns
-- true keeps the shot from everything below it.

local Shots = {}
kit.shots = Shots

local bySwitch = {}   -- switch -> list of shot names
local defs = {}
local locks = {}      -- group -> until (ms)
local base = {}       -- shot -> list of handlers

function Shots.define(name, def)
  def.name = name
  defs[name] = def
  for _, sw in ipairs(def.switches or {}) do
    bySwitch[sw] = bySwitch[sw] or {}
    table.insert(bySwitch[sw], name)
  end
end

function Shots.get(name) return defs[name] end

function kit.onShot(name, fn)
  base[name] = base[name] or {}
  table.insert(base[name], fn)
end

-- Fires a shot through modes and base handlers – none while tilted (also usable by rules that
-- detect a shot some other way, e.g. a ball device).
-- info.running / info.groups: the modes (and their groups) that were
-- running when the shot was made – a handler further down sees them even
-- if a mode above ended on this shot.
function Shots.fire(name, info)
  if kit.tilted() then return end   -- a tilted ball makes no shots (devices eject it, rules/tilt.lua)
  info = info or {}
  info.running, info.groups = {}, {}
  if kit.modes then
    for _, n in ipairs(kit.modes.list()) do
      info.running[n] = true
      local m = kit.modes.get(n)
      if m.group then info.groups[m.group] = true end
    end
  end
  kit.trace("game", {name = "shot", shot = name})
  if kit.modes and kit.modes.deliverShot(name, info) then return end
  for _, fn in ipairs(base[name] or {}) do
    local ok, res = pcall(fn, name, info)
    if not ok then kit.log("shot %s handler failed: %s", name, tostring(res)) end
    if ok and res == true then return end
  end
  kit.emit("shot:" .. name, info)
end

function Shots.clearLocks() locks = {} end

kit.on("switchClosed", function(sw)
  local names = bySwitch[sw]
  if not names then return end
  local now = kit.hw.now()
  for _, name in ipairs(names) do
    local def = defs[name]
    if def.group and locks[def.group] and now < locks[def.group] then
      -- same orbit / still locked
    else
      if def.group and def.lockMs then locks[def.group] = now + def.lockMs end
      Shots.fire(name, {switch = sw})
    end
  end
end)

kit.on("ballStart", Shots.clearLocks)
