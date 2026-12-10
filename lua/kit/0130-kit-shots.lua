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
-- `after` (optional): the shot counts only when one of these switches
-- closed within `afterMs` before (a ramp: its entrance, then its make), so a
-- ball that reaches the make some other way – kicked onto the ramp's back
-- from a hole – is no shot:
--   kit.shots.define("left_ramp", {switches = {43}, after = {41}, afterMs = 3000})
-- The entrance is taken by the make: a second make needs a new entrance.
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
local closedAt = {}   -- a switch some shot's `after` names -> when it last closed (ms)

function Shots.define(name, def)
  def.name = name
  defs[name] = def
  for _, sw in ipairs(def.switches or {}) do
    bySwitch[sw] = bySwitch[sw] or {}
    table.insert(bySwitch[sw], name)
  end
  for _, sw in ipairs(def.after or {}) do closedAt[sw] = closedAt[sw] or false end
end

-- whether one of the shot's `after` switches closed in time (and takes it)
local function cameThrough(def, now)
  if not def.after then return true end
  for _, sw in ipairs(def.after) do
    local t = closedAt[sw]
    if t and now - t <= (def.afterMs or 3000) then
      closedAt[sw] = false
      return true
    end
  end
  kit.trace("game", {name = "shot.skipped", shot = def.name, reason = "after"})
  return false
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
  local now = kit.hw.now()
  if closedAt[sw] ~= nil then closedAt[sw] = now end
  local names = bySwitch[sw]
  if not names then return end
  for _, name in ipairs(names) do
    local def = defs[name]
    if def.group and locks[def.group] and now < locks[def.group] then
      -- same orbit / still locked
    elseif not cameThrough(def, now) then
      -- not through its entrance
    else
      if def.group and def.lockMs then locks[def.group] = now + def.lockMs end
      Shots.fire(name, {switch = sw})
    end
  end
end)

kit.on("ballStart", function()
  Shots.clearLocks()
  for sw in pairs(closedAt) do closedAt[sw] = false end
end)
