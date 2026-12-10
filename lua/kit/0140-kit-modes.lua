-- PPUC game kit: modes.
--
-- A mode is one file: a table with a name, a priority, its own definitions
-- (config) and handlers. It only receives shots and switches while it
-- runs; its timers, delays and lamp claims are released when it stops, so
-- it cannot leak into the next mode.
--
--   local M = kit.mode{
--     name = "car_chase", priority = 200,
--     group = "shell",          -- at most one mode of this group runs
--     pauses = {"shell"},       -- (e.g. a multiball) freezes these groups/modes:
--                               -- their timers stand still, they get no shots
--     stops = {"shell"},        -- (e.g. a wizard mode) ends these when it starts
--     persistent = true,        -- runs the whole game (progress, selection, ...)
--     keepOverBallEnd = true,   -- survives a ball end (not the game end)
--     holdBalls = false,        -- a ball in a hole does not stop its clock
--                               -- (kit.modes.pause leaves its countdowns
--                               -- running), and kit.modes.holdBalls() is
--                               -- false while it runs: the game's holes kick
--                               -- the ball out at once and offer no choices
--                               -- (a mode timed to a film, say)
--     consumeShots = true,      -- lower modes and the base game never see its shots
--     mustComplete = true,      -- ends only when completed: no timeout, waits
--                               -- over a drain for the player's next ball
--     whenTimeUp = "restart",   -- (mustComplete) countdown at zero: "hold" or "restart"
--     save = {"hits"},          -- (mustComplete) fields of self kept until the next ball
--     blocks = {"wizard"},      -- (mustComplete) while pending these can't start
--                               -- (default: its own group)
--     tutorial = {title = "Car Chase", text = "...", shots = {...}, lamps = {...}},
--                               -- attract mode tutorial (kit/0180-kit-tutorials.lua)
--     color = "FF3000",         -- base color: GI strings take it while it runs
--                               -- ({[1] = "FF0000", [2] = "00FF00"}: per string)
--     giStrings = {1, 2},       -- (optional) only these GI strings
--     focus = true,             -- while it runs only its own points count
--                               -- (kit.score: sources kit.focusAllows lets
--                               -- through, such as the bonus, too); a game
--                               -- asks kit.modes.focused() before its own
--                               -- awards (stars, promotions, a skill shot)
--     config = {time = 20, shots = {"left_ramp"}, ...},
--   }
--   function M:onStart() ... end
--   function M:onStop(reason) ... end
--   function M:onBallStart(player, ball) ... end   -- while running
--   M:onShot({"left_ramp", "left_loop"}, function(self, shot, info) ... end)
--   M:onSwitch(73, function(self) ... end)
--
-- Inside handlers (self is the mode):
--   self:after(ms, fn)                     cancelled when the mode stops
--   self:countdown(count, stepMs, onEnd, {clock = true})
--                                          mode timer handle: .left, :add(n),
--                                          :set(n), :cancel(); publishes
--                                          "<mode>.timer" {left} each step
--                                          (must-complete modes: onEnd is not
--                                          called, see below)
--   self:lamp(n, state)                    claim, released on stop; state is
--                                          "on"/"off"/"blink" or a table
--                                          {"blink", rate = "fast", color =
--                                          "FF0000", share = true, weak = true}
--   self:chase(lamps, {stepMs, bounce})    idle chase with weak claims (any
--                                          normal claim on a lamp wins; a
--                                          single lamp blinks);
--                                          lamps is a list or a function
--                                          returning the current list;
--                                          handle :stop()
--   self:emit("award", {value = ...})      publishes "car_chase.award"
--   self:stop(reason)                      "completed", "timeout", ...
--   self:sound(cmd) / video / show / shaker media right here (kit/0145)
--
-- A mode's `media` table attaches sounds, videos, shows and shaker to its
-- events (kit/0145-kit-media.lua).
--
-- A shot handler that returns true keeps the shot from lower modes and the
-- base game (consumeShots does that for every handled shot).
--
-- Points: everything kit.score credits to a running mode (the mode or its
-- name as the source; not with opts.total = false) adds up in self.points, from 0 at its start (a
-- resumed mode goes on counting). "stopped" carries them: {reason,
-- points}; so does kit's "modeStopped" (name, reason, points).
--
-- kit.modes.start(name), .stop(name, reason), .running(name), .list(),
-- .pause() / .resume() (all countdowns, e.g. while the ball is held; not a
-- mode's with holdBalls = false), .holdBalls(),
-- .isPaused(mode), .pending(name, player), .pendingList(player),
-- .blockedBy(name), .abandon(name).
--
-- Must-complete modes ---------------------------------------------------------
--
-- A mode with mustComplete = true is something the player has to finish:
--   * only self:stop("completed") ends it; any other stop ("timeout",
--     "ballEnd", a wizard's `stops`) is refused and logged. The game end
--     and kit.modes.abandon(name) end it too.
--   * its countdowns do not end it: at zero the mode emits "timeUp" (and
--     calls self:onTimeUp(timer) if it has one), then the timer holds at 0
--     (whenTimeUp = "hold", the default; timer:add(n) starts it again) or
--     starts over (whenTimeUp = "restart"). The countdown's end function is
--     not called.
--   * at the ball end it is suspended for that player: the fields named in
--     `save` are kept, its timers and lamps are released, it emits
--     "suspended" (not "stopped": the mode is not over). At that player's
--     next ball it starts again with those fields restored and
--     self.resumed = true; it emits "resumed" and calls self:onResume() if
--     it has one, otherwise self:onStart().
--   * while it is pending (running or waiting for the next ball) the modes
--     and groups in `blocks` (default: its own group) are refused.
--     kit.modes.pending(name) / blockedBy(name) let other modes ask, e.g. a
--     mode selection that should not light the next mode yet.

local Modes = {}
kit.modes = Modes

local registry = {}   -- name -> mode table
local order = {}      -- mode names in definition order
local pendingByPlayer = {}  -- player -> name -> saved fields (suspended must-complete modes)
local active = {}     -- running modes, highest priority first
local pauseCount = 0  -- global pause (ball held, intro ...)

local Mode = {}
Mode.__index = Mode

-- Overrides a variant registers before the mode file loads (rules_*.lua
-- loads before modes/): kit.configure("car_chase", {time = 30}).
local overrides = {}

function kit.configure(name, values)
  overrides[name] = overrides[name] or {}
  for k, v in pairs(values) do
    if k == "media" and overrides[name].media then
      for e, a in pairs(v) do overrides[name].media[e] = a end
    else
      overrides[name][k] = v
    end
  end
  local m = registry[name]
  if m then
    for k, v in pairs(values) do
      if k == "media" then for e, a in pairs(v) do m.media[e] = a end
      elseif k == "tutorial" then m.tutorial = v; m.config.tutorial = v
      else m.config[k] = v end
    end
  end
end

local function asList(v)
  if v == nil then return {} end
  if type(v) == "string" then return {v} end
  return v
end

function kit.mode(def)
  if not def.name then error("mode needs a name", 2) end
  if registry[def.name] then error("mode defined twice: " .. def.name, 2) end
  def.priority = def.priority or 100
  def.config = def.config or {}
  for k, v in pairs(overrides[def.name] or {}) do def.config[k] = v end
  -- a variant may color a mode: kit.configure("car_chase", {color = "FF3000"})
  def.color = def.config.color or def.color
  def.giStrings = def.config.giStrings or def.giStrings
  -- media next to the rules (kit/0145-kit-media.lua); a variant replaces
  -- single entries with kit.configure(name, {media = {award = {...}}})
  def.media = def.media or {}
  for k, v in pairs(def.config.media or {}) do def.media[k] = v end
  def.pauses, def.stops = asList(def.pauses), asList(def.stops)
  if def.persistent then def.keepOverBallEnd = true end
  def.tutorial = def.config.tutorial or def.tutorial
  if def.mustComplete then
    if def.persistent then error("mode " .. def.name .. ": persistent and mustComplete exclude each other", 2) end
    def.keepOverBallEnd = false          -- suspended per player instead
    def.whenTimeUp = def.config.whenTimeUp or def.whenTimeUp or "hold"
    if def.whenTimeUp ~= "hold" and def.whenTimeUp ~= "restart" then
      error("mode " .. def.name .. ": whenTimeUp must be \"hold\" or \"restart\"", 2)
    end
    def.save = asList(def.save)
    def.blocks = def.blocks and asList(def.blocks) or (def.group and {def.group} or {})
  end
  def.shotHandlers = {}
  def.switchHandlers = {}
  def.running = false
  setmetatable(def, Mode)
  registry[def.name] = def
  order[#order + 1] = def.name
  return def
end

-- Handler registration (at load time) -------------------------------------

function Mode:onShot(shots, fn)
  for _, s in ipairs(asList(shots)) do
    self.shotHandlers[s] = self.shotHandlers[s] or {}
    table.insert(self.shotHandlers[s], fn)
  end
end

function Mode:onSwitch(sw, fn)
  self.switchHandlers[sw] = self.switchHandlers[sw] or {}
  table.insert(self.switchHandlers[sw], fn)
end

-- Stacking policy ----------------------------------------------------------

local function matches(m, list)
  for _, key in ipairs(list) do
    if key == m.name or (m.group and key == m.group) then return true end
  end
  return false
end

-- Paused: everything during a global pause; otherwise when a running mode
-- declares `pauses` for this mode or its group.
function Modes.isPaused(m)
  if pauseCount > 0 and m.holdBalls ~= false then return true end
  for _, other in ipairs(active) do
    if other ~= m and matches(m, other.pauses) then return true end
  end
  return false
end

-- Frozen by another running mode's `pauses` (not by the global pause: a
-- held ball does not stop the other balls' shots).
function Modes.frozen(m)
  for _, other in ipairs(active) do
    if other ~= m and matches(m, other.pauses) then return true end
  end
  return false
end

-- Helpers while running ----------------------------------------------------

function Mode:after(ms, fn)
  if not self.running then return nil end
  local t = kit.after(ms, function()
    if self.running then fn(self) end
  end)
  table.insert(self._timers, t)
  return t
end

function Mode:countdown(count, stepMs, onEnd, opts)
  local mode = self
  local cd = {left = count, cancelled = false}
  -- opts.clock: the countdown is the mode's timer on the scoreboard
  -- (kit.scoreboard.clock, in seconds)
  local function shown()
    if not (opts and opts.clock and kit.scoreboard and kit.scoreboard.clock) then return end
    local live = not cd.cancelled and cd.left > 0     -- (the mode's stop takes it away)
    kit.scoreboard.clock(mode.name, live and math.ceil(cd.left * stepMs / 1000) or nil)
  end
  cd.shown = shown
  function cd.add(_, n)
    cd.left = cd.left + n
    kit.emit(mode.name .. ".timer", {left = cd.left, added = n}, mode)
    shown()
  end
  function cd.set(_, n) cd.left = n; shown() end
  function cd.cancel() cd.cancelled = true; shown() end
  function cd.paused() return Modes.isPaused(mode) end
  local step
  -- a must-complete mode cannot time out: it says "timeUp" and holds at
  -- 0 or starts over (whenTimeUp)
  local function timeUp()
    mode:emit("timeUp", {})
    if mode.onTimeUp then
      local ok, err = pcall(mode.onTimeUp, mode, cd)
      if not ok then kit.log("mode %s onTimeUp failed: %s", mode.name, tostring(err)) end
    end
    if cd.cancelled or not mode.running then return end
    if mode.whenTimeUp == "restart" and cd.left <= 0 then
      cd.left = count
      kit.emit(mode.name .. ".timer", {left = cd.left, restarted = true}, mode)
    end
    if cd.left > 0 then mode:after(stepMs, step) else cd.holding = true end
  end
  if mode.mustComplete then
    function cd.add(_, n)
      cd.left = cd.left + n
      kit.emit(mode.name .. ".timer", {left = cd.left, added = n}, mode)
      shown()
      if cd.holding and cd.left > 0 then cd.holding = false; mode:after(stepMs, step) end
    end
  end
  shown()                        -- on the scoreboard from the start
  step = function()
    if cd.cancelled or not mode.running then return end
    if not Modes.isPaused(mode) then
      cd.left = cd.left - 1
      kit.emit(mode.name .. ".timer", {left = cd.left}, mode)
      shown()
      if cd.left <= 0 then
        if mode.mustComplete then return timeUp() end
        cd.cancelled = true
        shown()
        if onEnd then onEnd(mode) end
        return
      end
    end
    mode:after(stepMs, step)
  end
  mode:after(stepMs, step)
  table.insert(mode._timers, cd)
  return cd
end

-- An idle chase: one lamp of the list on at a time, stepping every
-- stepMs (forward, or back and forth with bounce). Weak claims, so a lit or
-- flashing lamp of the mode (or any other normal claim) shows instead.
function Mode:chase(lamps, opts)
  opts = opts or {}
  local stepMs = opts.stepMs or 100
  local h = {pos = 0, dir = 1, stopped = false}
  local mode = self
  local function list() return type(lamps) == "function" and lamps() or lamps end
  local function clear()
    for n in pairs(mode._chase) do
      if mode._chase[n] and mode._chase[n].h == h then
        mode._chase[n] = nil
        if kit.lamps then kit.lamps.refresh(n) end
      end
    end
  end
  local function step()
    if h.stopped or not mode.running then return end
    local l = list()
    clear()
    if #l > 0 then
      h.pos = h.pos + h.dir
      if opts.bounce and #l > 1 then
        if h.pos > #l then h.dir, h.pos = -1, #l - 1 elseif h.pos < 1 then h.dir, h.pos = 1, 2 end
      elseif h.pos > #l or h.pos < 1 then
        h.pos = 1
      end
      local n = l[h.pos]
      -- a chase over one lamp would hold it steadily on, as if it were lit:
      -- it blinks instead (on every other step)
      h.single = #l == 1 and not h.single
      if #l > 1 or h.single then
        mode._chase[n] = {h = h, claim = {"on", weak = true}}
        if kit.lamps then kit.lamps.refresh(n) end
      end
    end
    mode:after(stepMs, step)
  end
  function h.stop() h.stopped = true; clear() end
  step()
  return h
end

function Mode:lamp(n, state)
  if not self.running then return end
  self._lamps[n] = state
  if kit.lamps then kit.lamps.refresh(n) end
end

function Mode:emit(event, data)
  data = data or {}
  local name = self.name .. "." .. event
  local fields = {name = name}
  for k, v in pairs(data) do fields[k] = v end
  kit.trace("game", fields)
  kit.emit(name, data, self)
  if kit.media and self.media[event] then
    local ok, err = pcall(kit.media.run, self.media[event], data, self)
    if not ok then kit.log("mode %s media %s failed: %s", self.name, event, tostring(err)) end
  end
end

-- direct media calls from a handler
function Mode:sound(cmd) kit.media.sound(cmd) end
function Mode:video(v) kit.media.video(v) end
function Mode:show(name, value) kit.media.show(name, value) end
function Mode:shaker(value) kit.media.shaker(value) end

function Mode:stop(reason)
  Modes.stop(self.name, reason)
end

-- Framework ------------------------------------------------------------------

local function sortActive()
  table.sort(active, function(a, b)
    if a.priority ~= b.priority then return a.priority > b.priority end
    return a._started < b._started
  end)
end

local startSerial = 0

function Modes.get(name) return registry[name] end

function Modes.running(name)
  local m = registry[name]
  return m ~= nil and m.running
end

-- Running mode of a group, or nil.
function Modes.inGroup(group)
  for _, m in ipairs(active) do
    if m.group == group then return m end
  end
  return nil
end

local function currentPlayer()
  if ppuc.game and ppuc.game.player then return ppuc.game.player() end
  if ppuc.currentPlayer then return ppuc.currentPlayer() end
  return 1
end

-- True while a must-complete mode is not done for the player (default: the
-- player up): running now, or suspended until that player's next ball.
function Modes.pending(name, player)
  local m = registry[name]
  if not m or not m.mustComplete then return false end
  player = player or currentPlayer()
  if m.running and player == currentPlayer() then return true end
  local p = pendingByPlayer[player]
  return p ~= nil and p[name] ~= nil
end

-- Names of the player's pending must-complete modes, in definition order.
function Modes.pendingList(player)
  local out = {}
  for _, name in ipairs(order) do
    if Modes.pending(name, player) then out[#out + 1] = name end
  end
  return out
end

-- The pending must-complete mode that keeps `name` from starting, or nil.
function Modes.blockedBy(name)
  local m = registry[name]
  if not m then return nil end
  for _, other in ipairs(Modes.pendingList()) do
    local o = registry[other]
    if o ~= m and matches(m, o.blocks) then return other end
  end
  return nil
end

local function refreshAllLamps(list)
  if not kit.lamps then return end
  for n in pairs(list) do kit.lamps.refresh(n) end
end

-- Starts a mode. Refused (false) when it runs already or another mode of
-- its group runs; ends the modes listed in `stops` first.
function Modes.start(name, ...)
  local m = registry[name]
  if not m then error("unknown mode " .. tostring(name), 2) end
  if m.running then return false end
  local blocker = Modes.blockedBy(name)
  if blocker then
    kit.emit("modeRefused", name, blocker)
    return false
  end
  for _, other in ipairs(active) do
    if m.group and other.group == m.group and (other.mustComplete or not matches(other, m.stops)) then
      kit.emit("modeRefused", name, other.name)
      return false
    end
  end
  local toStop = {}
  for _, other in ipairs(active) do
    if matches(other, m.stops) and not other.mustComplete then toStop[#toStop + 1] = other.name end
  end
  for _, n in ipairs(toStop) do Modes.stop(n, "stoppedBy:" .. name) end

  return Modes._run(m, nil, ...)
end

-- Starts (saved == nil) or resumes (saved = the fields kept at the ball end)
function Modes._run(m, saved, ...)
  local name = m.name
  startSerial = startSerial + 1
  m.running, m._started, m._timers, m._lamps, m._chase = true, startSerial, {}, {}, {}
  m.resumed = saved ~= nil
  if not saved then m.points = 0 end
  if saved then
    for k, v in pairs(saved) do m[k] = v end
  end
  table.insert(active, m)
  sortActive()
  m:emit(saved and "resumed" or "started")
  local fn = saved and m.onResume or m.onStart
  if fn then
    local ok, err = pcall(fn, m, ...)
    if not ok then
      kit.log("mode %s failed to start: %s", name, tostring(err))
      Modes.stop(name, "error")
      return false
    end
  end
  kit.emit(saved and "modeResumed" or "modeStarted", name)
  return true
end

local ENDS_MUST_COMPLETE = {completed = true, gameEnd = true, gameStart = true,
                           error = true, abandoned = true}

-- Releases a running mode's timers, lamps and slot (stop and suspend).
local function release(m)
  m.running = false
  for _, t in ipairs(m._timers) do t:cancel() end
  for i = #active, 1, -1 do
    if active[i] == m then table.remove(active, i) end
  end
  local lamps = m._lamps
  for n in pairs(m._chase or {}) do lamps[n] = lamps[n] or "off" end
  m._lamps, m._chase = {}, {}
  refreshAllLamps(lamps)
end

function Modes.stop(name, reason)
  local m = registry[name]
  if not m or not m.running then return false end
  if m.mustComplete and not ENDS_MUST_COMPLETE[reason] then
    kit.log("mode %s must be completed: stop (%s) ignored", name, tostring(reason))
    return false
  end
  release(m)
  if m.onStop then
    local ok, err = pcall(m.onStop, m, reason)
    if not ok then kit.log("mode %s onStop failed: %s", name, tostring(err)) end
  end
  m:emit("stopped", {reason = reason, points = m.points or 0})
  kit.emit("modeStopped", name, reason, m.points or 0)
  return true
end

-- the points a running mode scored (kit.score's source, the mode or its name)
kit.on("scored", function(points, source, opts)
  if opts and opts.total == false then return end
  local m = source and registry[source]
  if m and m.running then m.points = (m.points or 0) + points end
end)
-- a penalty it gives (kit.penalty with the mode as its source) comes off them
kit.on("penalty", function(points, source)
  local m = source and registry[source]
  if m and m.running then m.points = (m.points or 0) - points end
end)

-- Ends a must-complete mode without completing it (running or pending for
-- any player), e.g. a rule that drops it. Emits "stopped" {reason = "abandoned"}.
function Modes.abandon(name)
  for _, p in pairs(pendingByPlayer) do p[name] = nil end
  local m = registry[name]
  if m and m.running then return Modes.stop(name, "abandoned") end
  return false
end

-- Ball end: a running must-complete mode keeps its `save` fields for the
-- player and steps aside until that player's next ball.
local function suspend(m, player)
  local saved = {}
  for _, k in ipairs(m.save) do saved[k] = m[k] end
  pendingByPlayer[player] = pendingByPlayer[player] or {}
  pendingByPlayer[player][m.name] = saved
  release(m)
  if m.onSuspend then
    local ok, err = pcall(m.onSuspend, m, player)
    if not ok then kit.log("mode %s onSuspend failed: %s", m.name, tostring(err)) end
  end
  m:emit("suspended", {player = player})
  kit.emit("modeSuspended", m.name, player)
end

local function resumePending(player)
  local p = pendingByPlayer[player]
  if not p then return end
  for _, name in ipairs(order) do
    local saved = p[name]
    if saved and not registry[name].running then
      p[name] = nil
      Modes._run(registry[name], saved)
    end
  end
end

function Modes.stopAll(reason, keepFilter)
  local list = {}
  for _, m in ipairs(active) do list[#list + 1] = m end
  for _, m in ipairs(list) do
    if not (keepFilter and keepFilter(m)) then Modes.stop(m.name, reason) end
  end
end

-- A mode with `focus = true` runs: the player's eyes on it alone.
function Modes.focused()
  for _, m in ipairs(active) do
    if m.focus then return m end
  end
  return nil
end

function Modes.list()
  local out = {}
  for _, m in ipairs(active) do out[#out + 1] = m.name end
  return out
end

function Modes.pause() pauseCount = pauseCount + 1 end
-- false while a running mode says holdBalls = false: the holes kick a ball
-- out at once, no awards held, no choices
function Modes.holdBalls()
  for _, m in ipairs(active) do
    if m.holdBalls == false then return false end
  end
  return true
end
function Modes.resume() if pauseCount > 0 then pauseCount = pauseCount - 1 end end
function Modes.paused() return pauseCount > 0 end

-- Lamp claims of running modes for one lamp, highest priority first:
-- {mode = m, priority = p, claim = state}. Used by kit.lamps.
function Modes.lampClaims(n)
  local out = {}
  for _, m in ipairs(active) do
    if m._lamps[n] ~= nil then
      out[#out + 1] = {mode = m, priority = m.priority, claim = m._lamps[n]}
    end
    if m._chase and m._chase[n] then
      out[#out + 1] = {mode = m, priority = m.priority, claim = m._chase[n].claim}
    end
  end
  return out
end

-- Called by kit.shots: running modes by priority. True = consumed.
function Modes.deliverShot(shot, info)
  local list = {}
  for _, m in ipairs(active) do list[#list + 1] = m end
  for _, m in ipairs(list) do
    if m.running and m.shotHandlers[shot] and not Modes.frozen(m) then
      for _, fn in ipairs(m.shotHandlers[shot]) do
        local ok, res = pcall(fn, m, shot, info)
        if not ok then kit.log("mode %s shot %s failed: %s", m.name, shot, tostring(res)) end
        if ok and res == true then return true end
      end
      if m.consumeShots then return true end
    end
  end
  return false
end

kit.on("switchClosed", function(sw)
  local list = {}
  for _, m in ipairs(active) do list[#list + 1] = m end
  for _, m in ipairs(list) do
    if m.running and not Modes.frozen(m) then
      for _, fn in ipairs(m.switchHandlers[sw] or {}) do
        local ok, err = pcall(fn, m, sw)
        if not ok then kit.log("mode %s switch %d failed: %s", m.name, sw, tostring(err)) end
      end
    end
  end
end)

local function startPersistent()
  local list = {}
  for _, m in pairs(registry) do
    if m.persistent and not m.running then list[#list + 1] = m end
  end
  table.sort(list, function(a, b) return a.name < b.name end)
  for _, m in ipairs(list) do Modes.start(m.name) end
end

kit.on("gameStart", function()
  Modes.stopAll("gameStart")
  pendingByPlayer = {}
  pauseCount = 0
  startPersistent()
end)

-- Ball start: running modes (persistent ones above all) refresh for the
-- player now up; a persistent mode that is not running is started.
kit.on("ballStart", function(player, ball)
  startPersistent()
  resumePending(player or currentPlayer())
  local list = {}
  for _, m in ipairs(active) do list[#list + 1] = m end
  for _, m in ipairs(list) do
    if m.running and m.onBallStart then
      local ok, err = pcall(m.onBallStart, m, player, ball)
      if not ok then kit.log("mode %s onBallStart failed: %s", m.name, tostring(err)) end
    end
  end
end)

-- Modes end with the ball unless keepOverBallEnd / persistent; must-complete
-- modes wait for the player's next ball.
kit.on("ballEnd", function(player)
  player = player or currentPlayer()
  local list = {}
  for _, m in ipairs(active) do
    if m.mustComplete then list[#list + 1] = m end
  end
  for _, m in ipairs(list) do suspend(m, player) end
  Modes.stopAll("ballEnd", function(m) return m.keepOverBallEnd end)
  pauseCount = 0
end)
kit.on("gameEnd", function()
  Modes.stopAll("gameEnd")
  pendingByPlayer = {}
  pauseCount = 0
end)

-- Modes with a tutorial, in definition order (kit/0180-kit-tutorials.lua).
function Modes.withTutorial()
  local out = {}
  for _, name in ipairs(order) do
    if registry[name].tutorial then out[#out + 1] = registry[name] end
  end
  return out
end
