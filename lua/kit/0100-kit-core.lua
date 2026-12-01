-- PPUC game kit: core (events, timers, hardware access, trace).
--
-- The kit is the generic framework custom games are written in (see
-- ARCHITECTURE.md). ppuc-pinmame loads the top-level .lua files of the
-- rules folder in filename order into one Lua state with only base, table,
-- string and math; the kit is therefore a set of numbered files sharing the
-- global `kit`:
--
--   0100-kit-core       events, timers, hardware, trace
--   0110-kit-settings   named settings with defaults and ranges
--   0120-kit-player     per-player and per-ball state, scoring
--   0130-kit-shots      named shots from switches
--   0140-kit-modes      the mode framework
--   0145-kit-media      sounds, videos, shows, shaker (from modes or events)
--   0150-kit-lamps      lamp claims by priority
--   0155-kit-gi         GI colors from the running modes, GI brightness (levels, effects)
--   0160-kit-multiball  interim ball feeder until ppuc has multiball
--   0170-kit-novice     optional novice play
--   0180-kit-tutorials  mode tutorials in attract mode
--   0190-kit-game       ppuc handlers -> kit events, game housekeeping

kit = kit or {}

-- Start / add-player checks: functions returning false veto (all must
-- pass); ppuc's single canStartGame / canAddPlayer handlers run them.
kit.startChecks = kit.startChecks or {}
kit.addPlayerChecks = kit.addPlayerChecks or {}
-- Before the next ball (kit.bonusDone): functions(done) that may hold it
-- back; one that returns true calls done() itself later (a buy-in offer).
kit.beforeNextBall = kit.beforeNextBall or {}

function kit.log(fmt, ...)
  print("[kit] " .. string.format(fmt, ...))
end

-- The ball is tilted (ppuc's GameCore): no shots, no scores, no awards.
function kit.tilted()
  return ppuc.game ~= nil and ppuc.game.tilted ~= nil and ppuc.game.tilted() == true
end

----------------------------------------------------------------------------
-- Events. ppuc allows one function per handler name; the kit owns them and
-- fans out. Names are plain strings: "ballStart", "shot:left_loop",
-- "car_chase.award" ...
----------------------------------------------------------------------------

local listeners = {}

function kit.on(event, fn)
  local list = listeners[event]
  if not list then
    list = {}
    listeners[event] = list
  end
  list[#list + 1] = fn
  return fn
end

function kit.off(event, fn)
  local list = listeners[event]
  if not list then return end
  for i = #list, 1, -1 do
    if list[i] == fn then table.remove(list, i) end
  end
end

-- One failing listener is reported and does not stop the others: a rules
-- bug must not brick the machine.
function kit.emit(event, ...)
  local list = listeners[event]
  if not list then return end
  local copy = {}
  for i, fn in ipairs(list) do copy[i] = fn end
  for _, fn in ipairs(copy) do
    local ok, err = pcall(fn, ...)
    if not ok then kit.log("listener for %s failed: %s", event, tostring(err)) end
  end
end

----------------------------------------------------------------------------
-- Hardware access. Everything that touches a device goes through here, so
-- a missing ppuc call or a device switched off in the settings is handled
-- in one place.
----------------------------------------------------------------------------

local hw = {}
kit.hw = hw

hw.lamps = {}      -- lamp -> "on" / "off" / "blink" as last driven
hw.lampKeys = {}   -- lamp -> state:rate:color, to send changes only
hw.coils = {}      -- coil -> 0/1 for held coils
hw.disabled = {}   -- coil -> reason; requests are dropped and logged once

local warned = {}
local function warnOnce(key, fmt, ...)
  if warned[key] then return end
  warned[key] = true
  kit.log(fmt, ...)
end

-- Clock in ms: ppuc.millis() when the host has it, otherwise a heartbeat.
local BEAT = 10
local virtualNow, heartbeat = 0, false
local function beat()
  virtualNow = virtualNow + BEAT
  ppuc.after(BEAT, beat)
end

function hw.now()
  if ppuc.millis then return ppuc.millis() end
  if not heartbeat then
    heartbeat = true
    ppuc.after(BEAT, beat)
  end
  return virtualNow
end

-- ppuc answers true or false
function hw.switch(n)
  return ppuc.switchState(n) == true
end

-- state: "on", "off" or "blink"; opts.rate = blink half-period in ms
-- (default 250), opts.color = "RRGGBB" for RGB inserts: ppuc.setLampColor,
-- sent when the color changes, back to the configured one without a color.
hw.colors = {}
hw.steadyByBlink = {}   -- lamp -> true: "on" without ppuc.setLamp, a blink to stop
function hw.lamp(n, state, opts)
  if state == true then state = "on" elseif state == false or state == nil then state = "off" end
  opts = opts or {}
  local rate = state == "blink" and (opts.rate or 250) or nil
  local key = state .. ":" .. tostring(rate) .. ":" .. tostring(opts.color)
  if hw.lampKeys[n] == key then return end
  hw.lampKeys[n] = key
  local was, wasColor = hw.lamps[n], hw.colors[n]
  hw.lamps[n] = state
  hw.colors[n] = opts.color
  kit.trace("lamp", {lamp = n, state = state, rate = rate, color = opts.color})
  if opts.color ~= wasColor and ppuc.setLampColor then ppuc.setLampColor(n, opts.color) end
  -- A steady lamp made of a blink (no ppuc.setLamp) is one too: without
  -- stopping it, a lamp once on never went off again.
  if (was == "blink" or hw.steadyByBlink[n]) and ppuc.stopBlinkLamp then ppuc.stopBlinkLamp(n) end
  hw.steadyByBlink[n] = nil
  if state == "blink" then
    ppuc.blinkLamp(n, rate, rate)
  elseif ppuc.setLamp then
    ppuc.setLamp(n, state == "on" and 1 or 0)
  elseif state == "on" then
    warnOnce("setLamp", "ppuc.setLamp missing: steady lamps use a slow blink")
    ppuc.blinkLamp(n, 600000, 1)
    hw.steadyByBlink[n] = true
  end
end

function hw.pulse(n, ms)
  if hw.disabled[n] then
    warnOnce("off" .. n, "coil %d is switched off (%s): pulse dropped", n, hw.disabled[n])
    return false
  end
  ppuc.pulseCoil(n, ms or 0)
  kit.trace("coil", {coil = n})
  return true
end

-- Hold a coil or motor on/off (gun motor, trap door hold, diverters).
function hw.hold(n, on)
  local v = on and 1 or 0
  if v == 1 and hw.disabled[n] then
    warnOnce("off" .. n, "coil %d is switched off (%s): hold dropped", n, hw.disabled[n])
    return false
  end
  if hw.coils[n] == v then return true end
  hw.coils[n] = v
  kit.trace(v == 1 and "coil" or "coil_off", {coil = n})
  -- ppuc.setCoil (ppuc branch lua-set-coil): on until off; power, hold
  -- power and the maximum on-time stay the coil's configuration, which the
  -- IO board enforces. ppuc.pulseCoil cannot stand in: a pulse cannot be
  -- ended early.
  if ppuc.setCoil then
    ppuc.setCoil(n, v == 1)
  else
    warnOnce("setCoil", "ppuc.setCoil missing: held coils are not driven")
  end
  return true
end

function hw.disable(n, reason)
  hw.disabled[n] = reason or "switched off"
  if hw.coils[n] == 1 then
    hw.coils[n] = nil
    if ppuc.setCoil then ppuc.setCoil(n, 0) end
  end
end

function hw.enable(n)
  hw.disabled[n] = nil
end

-- A coil's board-local fast-flip off (false) or on again (true): with it off
-- the boards no longer fire the coil from its own switch and take ppuc's
-- commands for it instead (ppuc.game.fastFlip). The pop bumpers dead for a
-- mode, flippers swapped or delayed by the rules, the buttons only inputs.
-- ppuc turns every one on again on a tilt and when a ball ends, so a mode that
-- outlives its ball switches it off again. A coil without a fastFlipSwitch is
-- an error there.
function hw.fastFlip(coil, enabled)
  if not (ppuc.game and ppuc.game.fastFlip) then
    warnOnce("fastFlip", "ppuc.game.fastFlip missing: coil %d keeps its fast-flip", coil)
    return false
  end
  ppuc.game.fastFlip(coil, enabled and true or false)
  return true
end

----------------------------------------------------------------------------
-- Timers: kit.after(ms, fn) returns a handle with :cancel(). Modes use
-- their own wrappers that cancel automatically when the mode stops.
----------------------------------------------------------------------------

local Timer = {}
Timer.__index = Timer
function Timer:cancel() self.cancelled = true end

function kit.after(ms, fn)
  local t = setmetatable({cancelled = false}, Timer)
  ppuc.after(math.max(0, math.floor(ms + 0.5)), function()
    if t.cancelled then return end
    t.cancelled = true
    local ok, err = pcall(fn)
    if not ok then kit.log("timer failed: %s", tostring(err)) end
  end)
  return t
end

----------------------------------------------------------------------------
-- Trace: JSON lines in the format of the trace ROM + probe
-- (tools/pinmame_probe, PROBE_TRACE), so a Lua run and a ROM run of one
-- scenario can be compared. Named game events are traced as
-- {"ev":"game","name":"car_chase.award",...}. Off unless kit.traceOn.
----------------------------------------------------------------------------

-- Set before the kit loads (e.g. a 0000-trace.lua with kit = {traceOn = true})
-- so files that only matter for tracing (rom_map.lua) see it at load time.
if kit.traceOn == nil then kit.traceOn = false end
-- kit.traceSink: function(line); default: print("TRACE " .. line)

local function jsonValue(v)
  local t = type(v)
  if t == "number" then
    if v == math.floor(v) then return string.format("%d", v) end
    return string.format("%.3f", v)
  elseif t == "boolean" then
    return v and "true" or "false"
  end
  return '"' .. tostring(v):gsub('[%c"\\]', function(c)
    return string.format("\\u%04x", c:byte())
  end) .. '"'
end

local ORDER = {
  deff = {"id"}, sound = {"id"}, score_row = {"row"},
  task_create = {"task"}, task_kill = {"task"},
  ball_feeder = {"balls", "save_s"}, flag_on = {"flag"}, flag_off = {"flag"},
  switch = {"sw", "on"}, coil = {"coil"}, score = {"player", "add", "total"},
  lamp = {"lamp", "on", "state"}, leff = {"id"}, gi = {"string", "effect", "colors"},
  sound_command = {"cmd"},
  game = {"name"},
}

function kit.trace(ev, fields)
  if not kit.traceOn then return end
  fields = fields or {}
  local parts = {string.format('"t":%.3f', hw.now() / 1000), '"ev":' .. jsonValue(ev)}
  local done = {}
  for _, k in ipairs(ORDER[ev] or {}) do
    if fields[k] ~= nil then
      parts[#parts + 1] = jsonValue(k) .. ":" .. jsonValue(fields[k])
      done[k] = true
    end
  end
  local rest = {}
  for k, v in pairs(fields) do
    if not done[k] and type(v) ~= "table" then rest[#rest + 1] = k end
  end
  table.sort(rest)
  for _, k in ipairs(rest) do
    parts[#parts + 1] = jsonValue(k) .. ":" .. jsonValue(fields[k])
  end
  local line = "{" .. table.concat(parts, ",") .. "}"
  if kit.traceSink then kit.traceSink(line) else print("TRACE " .. line) end
end
