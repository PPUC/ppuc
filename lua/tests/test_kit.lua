-- Tests for PPUC's game kit (lua/kit), offline in lua/sim.lua: the kit loaded
-- into a sandbox with ppuc mocked. Usage: lua/test.sh
-- (Moved from wpc-re, whose Dirty Harry tests stay with the games.)

local ROOT = arg and arg[1] or "."
local sim = dofile(ROOT .. "/sim.lua")

local function kitFiles()
  return sim.folder(ROOT .. "/kit")
end


local tests, failed = {}, 0
local function test(name, fn) tests[#tests + 1] = {name, fn} end
local function eq(a, b, what)
  if a ~= b then error(string.format("%s: expected %s, got %s", what or "value",
    tostring(b), tostring(a)), 2) end
end

-- a kit-only sim with a mode defined inline
local function kitSim(extra)
  local s = sim.new{files = kitFiles()}
  if extra then
    local chunk = assert(load(extra, "extra", "t", s.env))
    chunk()
  end
  return s
end

----------------------------------------------------------------------------
-- kit

test("sandbox matches ppuc: no require/io/os/coroutine", function()
  local s = kitSim()
  eq(s.env.require, nil, "require"); eq(s.env.io, nil, "io")
  eq(s.env.os, nil, "os"); eq(s.env.coroutine, nil, "coroutine")
end)

test("events: a failing listener does not stop the others", function()
  local s = kitSim()
  local k, hits = s.env.kit, 0
  k.on("x", function() error("boom") end)
  k.on("x", function() hits = hits + 1 end)
  k.emit("x")
  eq(hits, 1, "second listener ran")
end)

test("settings: ppuc adjustments supply the operator's values", function()
  local s = kitSim([[
    specs = {}
    ppuc.defineAdjustment = function(spec)
      specs[spec.name] = spec
      if spec.name == "ball_save_time" then return 9 end
      return spec.default
    end
    kit.settings.define{
      {"ball_save_time", 6, min = 3, max = 15, about = "seconds"},
      {"difficulty", "medium", values = {"easy", "medium", "hard"}, label = "Gun difficulty"},
    }
    kit.on("settingChanged", function(name, value) changed = name .. "=" .. tostring(value) end)
  ]])
  local k, env = s.env.kit, s.env
  eq(k.setting("ball_save_time"), 9, "operator value")
  eq(env.specs.ball_save_time.label, "Ball save time", "label from the name")
  eq(env.specs.ball_save_time.min, 3, "range passed on")
  eq(env.specs.difficulty.label, "Gun difficulty", "label given")
  eq(env.specs.difficulty.choices[3], "hard", "choices passed on")
  env.ppuc.onAdjustmentChanged("difficulty", "hard")
  eq(k.setting("difficulty"), "hard", "changed at the machine")
  eq(env.changed, "difficulty=hard", "settingChanged emitted")
  env.ppuc.onAdjustmentChanged("not_ours", 1)
end)

test("settings: defaults, clamp, enum check", function()
  local s = kitSim([[kit.settings.define{
    {"ball_save_time", 6, min = 3, max = 15},
    {"difficulty", "medium", values = {"easy", "medium", "hard"}},
    {"gun_disabled", false}}]])
  local k = s.env.kit
  eq(k.setting("ball_save_time"), 6, "default")
  k.settings.set("ball_save_time", 99)
  eq(k.setting("ball_save_time"), 15, "clamped")
  eq(pcall(k.settings.set, "difficulty", "insane"), false, "bad enum rejected")
  eq(pcall(k.settings.set, "gun_disabled", 1), false, "boolean only")
end)

test("player and ball state live in GameCore per player", function()
  local s = kitSim()
  local k = s.env.kit
  s:startGame()
  k.player.add("ramps", 2)
  k.player.set("played_x", true)
  eq(k.player.get("ramps"), 2, "player value")
  eq(k.player.is("played_x"), true, "boolean stored as 1")
  eq(s.game.vars[1].ramps, 2, "in GameCore")
  k.ball.set("hq_lit", true)
  eq(k.ball.is("hq_lit"), true, "ball value")
end)

test("a mode's penalty comes off its points; never more than the score", function()
  local s = kitSim([[
    kit.mode{name = "guess"}]])
  local k = s.env.kit
  s:startGame()
  k.score(5000000, "base")
  k.modes.start("guess")
  k.score(30000000, "guess")
  eq(k.penalty(25000000, "guess"), 25000000, "taken")
  eq(k.modes.get("guess").points, 5000000, "the mode's points: scored less taken")
  eq(k.penalty(50000000, "guess"), 10000000, "no more than the score holds")
  eq(k.modes.get("guess").points, -5000000, "the mode cost points")
  eq(k.points(-5000000), "-5,000,000", "a minus in front")
  eq(k.points(-123456), "-123,456", "no separator after the minus")
end)

test("shots: `after` – a make counts only after its entrance, in time, once", function()
  local s = kitSim([[
    kit.shots.define("ramp", {switches = {43}, after = {41}, afterMs = 3000})
    got = 0
    kit.onShot("ramp", function() got = got + 1 end)]])
  s:startGame()
  s:switch(43)
  eq(s.env.got, 0, "a make alone")
  s:switch(41); s:advance(500); s:switch(43)
  eq(s.env.got, 1, "entrance, then make")
  s:switch(43)
  eq(s.env.got, 1, "the entrance taken by the first make")
  s:switch(41); s:advance(3200); s:switch(43)
  eq(s.env.got, 1, "too late after the entrance")
end)

test("shots: loop group lock makes one orbit one shot", function()
  local s = kitSim([[
    kit.shots.define("left_loop", {switches = {71}, group = "loops", lockMs = 3000})
    kit.shots.define("right_loop", {switches = {42}, group = "loops", lockMs = 3000})
    got = {}
    kit.onShot("left_loop", function() got[#got + 1] = "L" end)
    kit.onShot("right_loop", function() got[#got + 1] = "R" end)]])
  s:startGame()
  s:switch(71); s:advance(500); s:switch(42)   -- one orbit from the left
  s:advance(3000); s:switch(42)                -- a new shot after the lock
  eq(table.concat(s.env.got), "LR", "shots")
end)

test("scoreboard: the running mode's name, highest priority first", function()
  local s = kitSim([[
    shown = {}
    ppuc.scoreboardSet = function(name, value) shown[#shown + 1] = name .. "=" .. tostring(value) end
    A = kit.mode{name = "a", priority = 200, tutorial = {title = "Car Chase", text = "."}}
    B = kit.mode{name = "b", priority = 300, scoreboard = "Stakeout"}
    C = kit.mode{name = "c", priority = 400}
    D = kit.mode{name = "d", priority = 500, scoreboard = false, tutorial = {title = "Hidden", text = "."}}
  ]])
  local k, env = s.env.kit, s.env
  s:startGame()
  k.modes.start("a")
  k.modes.start("c")      -- no title: not a mode a player would name
  k.modes.start("d")      -- asked to stay off
  k.modes.start("b")
  k.modes.stop("b", "done")
  k.modes.stop("a", "done")
  eq(table.concat(env.shown, ","), "mode=Car Chase,mode=Stakeout,mode=Car Chase,mode=nil", "shown")
end)

local MODE = [[
  kit.shots.define("ramp", {switches = {43}})
  M = kit.mode{name = "m", priority = 200}
  log = {}
  function M:onStart() self:lamp(5, "blink")
    self:countdown(3, 1000, function() self:stop("timeout") end) end
  function M:onStop(r) log[#log + 1] = "stop:" .. r end
  M:onShot("ramp", function(self) log[#log + 1] = "mode"; return self.consume end)
  kit.onShot("ramp", function() log[#log + 1] = "base" end)
  kit.lamps.set(5, "on")
]]

test("modes: shots go to running modes first, consume stops base", function()
  local s = kitSim(MODE)
  local k = s.env.kit
  s:startGame()
  s:switch(43)
  k.modes.start("m")
  s:switch(43)
  s.env.M.consume = true
  s:switch(43)
  eq(table.concat(s.env.log, ","), "base,mode,base,mode", "delivery")
end)

test("modes: countdown, pause, lamp claim released on stop", function()
  local s = kitSim(MODE)
  local k = s.env.kit
  s:startGame()
  k.modes.start("m")
  eq(s.lamps[5], "blink", "claimed")
  k.modes.pause()
  s:advance(10000)
  assert(k.modes.running("m"), "paused countdown does not run out")
  k.modes.resume()
  s:advance(3100)
  eq(k.modes.running("m"), false, "ran out after 3 steps")
  eq(s.env.log[1], "stop:timeout", "reason")
  eq(s.lamps[5], 1, "lamp back to base on")
end)

test("modes: ball end stops modes and cancels their timers", function()
  local s = kitSim(MODE)
  local k = s.env.kit
  s:startGame()
  k.modes.start("m")
  s:endBall()
  eq(k.modes.running("m"), false, "stopped")
  eq(s.env.log[1], "stop:ballEnd", "reason")
  s:advance(5000)
  eq(#s.env.log, 1, "no late timeout")
  eq(s.bonusDone, true, "bonus released by default")
end)

test("hardware: switched-off coil drops pulses and holds", function()
  local s = kitSim()
  local hw = s.env.kit.hw
  hw.disable(20, "gun_disabled")
  hw.hold(20, true)
  eq(s.held[20], nil, "not held")
  eq(hw.pulse(20, 30), false, "pulse dropped")
  hw.enable(20)
  hw.hold(20, true)
  eq(s.held[20], 1, "held again")
end)

test("hardware: fallbacks without setLamp/setCoil/millis", function()
  local s = sim.new{files = kitFiles(), setOutputs = false, millis = false}
  local hw = s.env.kit.hw
  hw.lamp(5, "on")
  eq(s.lamps[5], "blink", "slow blink stands in for on")
  local t0 = hw.now()
  s:advance(1000)
  local dt = hw.now() - t0
  assert(dt >= 990 and dt <= 1010, "heartbeat clock: " .. dt)
end)

-- trough model: Ball Release (1) moves a ball to the shooter lane (15),
-- the autoplunger (2) launches it.
local function troughModel(s, failKicks)
  local kicks = 0
  s.onPulse = function(coil)
    if coil == 1 then
      kicks = kicks + 1
      if kicks > (failKicks or 0) and s.game.trough > 0 and not s.switches[15] then
        s.game.trough = s.game.trough - 1
        s:schedule(300, function() s:setSwitch(15, true) end)
      end
    elseif coil == 2 and s.switches[15] then
      s:schedule(30, function() s:setSwitch(15, false) end)
    end
  end
  return function() return kicks end
end

local MB = [[kit.multiball.config{troughCoil = 1, shooterSwitch = 15, launchCoil = 2}]]

test("multiball: fills to 3 in play, a second call raises the target", function()
  local s = kitSim(MB)
  troughModel(s)
  s:startGame()
  s.env.kit.multiball(3, 7)
  s:advance(500)
  s.env.kit.multiball(4)
  s:advance(30000)
  eq(s.game.trough, 0, "all 4 in play")
  eq(s.ballSaveUntil, 7000, "ball save")
  eq(s:events("ball_feeder")[1].balls, 1, "traced like the ROM: 1 left in the trough")
end)

test("multiball: gives up after the retries", function()
  local s = kitSim(MB)
  local kicks = troughModel(s, 100)
  s:startGame()
  s.env.kit.multiball(3)
  s:advance(60000)
  eq(s.env.kit.multiball.running(), false, "gave up")
  eq(kicks(), 4, "first kick + 3 retries")
end)

local STACK = [[
  kit.shots.define("ramp", {switches = {43}})
  log = {}
  A = kit.mode{name = "a", priority = 200, group = "shell"}
  function A:onStart() self.cd = self:countdown(10, 1000, function() self:stop("timeout") end) end
  B = kit.mode{name = "b", priority = 200, group = "shell"}
  MB = kit.mode{name = "mb", priority = 300, pauses = {"shell"}}
  W = kit.mode{name = "wizard", priority = 400, stops = {"shell", "mb"}}
  P = kit.mode{name = "progress", priority = 10, persistent = true}
  function P:onStart() self:lamp(7, {"on", weak = true}) end
  function P:onBallStart() log[#log + 1] = "ballStart" end
]]

test("stacking: one mode per group, multiball pauses the group, wizard stops", function()
  local s = kitSim(STACK)
  local k = s.env.kit
  s:startGame()
  assert(k.modes.start("a"), "a starts")
  eq(k.modes.start("b"), false, "b refused while a (same group) runs")
  s:advance(3000)
  eq(s.env.A.cd.left, 7, "a counts")
  k.modes.start("mb")
  s:advance(5000)
  eq(s.env.A.cd.left, 7, "a paused by the multiball")
  k.modes.stop("mb", "drained")
  s:advance(2000)
  eq(s.env.A.cd.left, 5, "a runs again")
  s.env.A.cd:add(5)
  eq(s.env.A.cd.left, 10, "extended")
  k.modes.start("mb")
  k.modes.start("wizard")
  eq(k.modes.running("a"), false, "wizard stopped a")
  eq(k.modes.running("mb"), false, "wizard stopped the multiball")
end)

test("persistent modes: started at game start, survive ball end, see ball start", function()
  local s = kitSim(STACK)
  local k = s.env.kit
  s:startGame()
  assert(k.modes.running("progress"), "started with the game")
  s:endBall()
  assert(k.modes.running("progress"), "survives the ball end")
  s:call("onBallStart", 1, 2)
  eq(s.env.log[#s.env.log], "ballStart", "sees the ball start")
end)

test("lamps: top priority wins, weak claims only fill in, release falls back", function()
  local s = kitSim(STACK .. [[
    function A:onStart() self:lamp(7, {"blink", rate = "fast"}) end
    function MB:onStart() self:lamp(7, "on") end ]])
  local k = s.env.kit
  s:startGame()
  eq(s.lamps[7], 1, "weak progress claim shows when alone")
  k.modes.start("a")
  eq(s.lamps[7], "blink", "a's fast blink beats the weak claim")
  k.modes.start("mb")
  eq(s.lamps[7], 1, "the multiball (higher priority) wins")
  k.modes.stop("mb")
  eq(s.lamps[7], "blink", "back to a")
end)

test("lamps: shared claims alternate colors on a clear insert only", function()
  local src = STACK .. [[
    machine = {insert = {[7] = "clear"}}
    X = kit.mode{name = "x", priority = 200}
    Y = kit.mode{name = "y", priority = 200}
    function X:onStart() self:lamp(7, {"on", color = "FF0000", share = true}) end
    function Y:onStart() self:lamp(7, {"on", color = "0000FF", share = true}) end ]]
  local s = kitSim(src)
  local k = s.env.kit
  s:startGame()
  k.modes.start("x"); k.modes.start("y")
  local seen = {}
  for _ = 1, 4 do seen[k.hw.colors[7]] = true; s:advance(500) end
  assert(seen.FF0000 and seen["0000FF"], "alternates red and blue")
  s.env.machine.insert[7] = "red"
  k.modes.stop("y"); k.modes.start("y")
  seen = {}
  for _ = 1, 4 do seen[k.hw.colors[7]] = true; s:advance(500) end
  assert(seen.FF0000 and not seen["0000FF"], "colored insert: first claim only")
end)

local NOVICE = [[
  kit.novice.config{leftButton = 114, rightButton = 112, startButton = 13}
  kit.settings.set("novice_enabled", true)
]]

test("novice: start asks, left = novice, right/start/timeout = normal", function()
  local s = kitSim(NOVICE)
  local k = s.env.kit
  s:pressStart()
  eq(s.game.inGame, false, "start waits for the choice")
  assert(k.novice.choosing(), "choosing")
  s:switch(114)
  eq(s.game.inGame, true, "left button started the game")
  eq(k.novice.active, true, "novice game")
  s.env.ppuc.game.endGame()
  s:pressStart(); s:switch(112)
  eq(k.novice.active, false, "right button: normal game")
  s.env.ppuc.game.endGame()
  s:pressStart(); s:advance(10100)
  eq(s.game.inGame, true, "timeout starts a normal game")
  eq(k.novice.active, false, "timeout: normal")
end)

test("novice: disabled starts at once", function()
  local s = kitSim([[kit.novice.config{leftButton = 114, rightButton = 112}]])
  s:pressStart()
  eq(s.game.inGame, true, "started")
  eq(s.env.kit.novice.active, false, "normal")
end)

test("novice: the clock runs while the ball is out, a drain serves it again, last_ball ends after the drain", function()
  local s = kitSim(NOVICE .. [[kit.novice.config{shooterLane = 15}]])
  local k = s.env.kit
  local clocks = {}
  k.on("novice.clock", function(e) clocks[#clocks + 1] = e.left end)
  s:pressStart(); s:switch(114)
  eq(k.novice.active, true, "a novice game")
  s:setSwitch(15, true); s:advance(10000)
  eq(clocks[#clocks], 120, "the clock stands while the ball waits in the shooter lane")
  s:setSwitch(15, false)                 -- launched: the clock runs
  s:advance(60000)
  eq(clocks[#clocks], 60, "one minute left")
  s:endBall()                            -- a drain with time left
  eq(s.game.extraBalls, 1, "served again as a shoot again")
  s:advance(30000)
  eq(clocks[#clocks], 60, "the clock stood still while the ball was not out")
  eq(s.env.ppuc.canAddPlayer(2), false, "novice is single player (interim)")
  k.novice.resume()                      -- out again (a playfield switch)
  s:advance(61000)
  eq(k.novice.expired, true, "time is up")
  eq(s.game.inGame, true, "last_ball: still playing")
  s:endBall()
  eq(s.gameEnded, true, "the drain ends the game")
end)

test("novice: end_now ends the game when the time is up", function()
  local s = kitSim(NOVICE .. [[kit.settings.set("novice_time_up", "end_now")
    kit.settings.set("novice_minutes", 1)]])
  s:pressStart(); s:switch(114)
  s.env.kit.novice.resume()
  s:advance(59000)
  eq(s.game.inGame, true, "still playing")
  s:advance(2000)
  eq(s.gameEnded, true, "ended at once")
end)

local GIMODES = [[
  machine = {gi = {[1] = {name = "right", color = "FFFFFF"}, [2] = {name = "left", color = "FFFFFF"}}}
  R = kit.mode{name = "red", priority = 200, color = "FF0000"}
  G = kit.mode{name = "green", priority = 100, color = "00FF00", giStrings = {2}}
  N = kit.mode{name = "plain", priority = 300}
]]

local function lastGi(s, n)
  local ev = s:events("gi")
  for i = #ev, 1, -1 do if ev[i].string == n then return ev[i] end end
end

test("gi: mode colors, stacking effect, back to the configured color", function()
  local s = kitSim(GIMODES)
  local k = s.env.kit
  s:startGame()
  k.modes.start("red")
  eq(lastGi(s, 1).colors, "FF0000", "string 1 red")
  k.modes.start("plain")
  eq(lastGi(s, 1).colors, "FF0000", "a mode without color changes nothing")
  k.modes.start("green")
  eq(lastGi(s, 1).colors, "FF0000", "green does not touch string 1")
  eq(lastGi(s, 2).effect, "fade", "two colors on string 2 fade (default)")
  eq(lastGi(s, 2).colors, "FF0000,00FF00", "priority order")
  k.settings.set("gi_stack_effect", "top")
  eq(lastGi(s, 2).colors, "FF0000", "top: highest priority only")
  k.modes.stop("red"); k.modes.stop("green")
  eq(lastGi(s, 1).colors, "FFFFFF", "configured color again")
  eq(lastGi(s, 1).effect, "static", "static")
end)

test("media: mode table, direct call, override, missing ppuc call traced", function()
  local s = kitSim([[
    played = {}
    ppuc.soundCommand = function(c) played[#played + 1] = c end
    M = kit.mode{name = "m", priority = 100,
      media = {started = {sound = 0x0069}, award = {{sound = 1}, {sound = 2}}}}
    function M:onStart() self:sound(0x1001) end
  ]])
  local k = s.env.kit
  s:startGame()
  k.modes.start("m")
  s.env.M:emit("award")
  k.configure("m", {media = {award = {sound = 9}}})
  s.env.M:emit("award")
  eq(table.concat(s.env.played, ","), "105,4097,1,2,9", "order: started media, onStart, award list, override")
  eq(s:events("sound_command")[1].cmd, "0069", "traced")
end)

local MUST = [[
  kit.shots.define("ramp", {switches = {43}})
  kit.shots.define("loop", {switches = {42}})
  log = {}
  S = kit.mode{name = "scorpio", priority = 200, group = "shell",
    mustComplete = true, save = {"hits"}, blocks = {"shell", "wizard"}}
  function S:onStart()
    if not self.resumed then self.hits = 0 end
    log[#log + 1] = "start:" .. self.hits
    self.timer = self:countdown(3, 1000, function() log[#log + 1] = "onEnd called" end)
  end
  function S:onTimeUp() log[#log + 1] = "timeUp" end
  function S:onStop(r) log[#log + 1] = "stop:" .. r end
  S:onShot("ramp", function(self)
    self.hits = self.hits + 1
    if self.hits == 3 then self:stop("completed") end
  end)
  R = kit.mode{name = "restarts", priority = 210, mustComplete = true, whenTimeUp = "restart"}
  function R:onStart() self.timer = self:countdown(2, 1000) end
  O = kit.mode{name = "other", priority = 200, group = "shell"}
  W = kit.mode{name = "wizard", priority = 400, stops = {"shell"}}
]]

test("must complete: no timeout, timer holds or restarts, stop refused", function()
  local s = kitSim(MUST)
  local k = s.env.kit
  s:startGame()
  k.modes.start("scorpio"); k.modes.start("restarts")
  s:advance(10000)
  assert(k.modes.running("scorpio"), "still running after the timer")
  eq(table.concat(s.env.log, ","), "start:0,timeUp", "timeUp once, onEnd not called")
  eq(s.env.S.timer.left, 0, "holds at 0")
  s.env.S.timer:add(2)
  s:advance(2000)
  eq(s.env.log[#s.env.log], "timeUp", "add() runs it again, then timeUp again")
  eq(s.env.R.timer.left, 2, "restart: counts again from the start")
  eq(k.modes.stop("scorpio", "timeout"), false, "timeout refused")
  assert(k.modes.running("scorpio"), "still running")
  s:switch(43); s:switch(43); s:switch(43)
  eq(k.modes.running("scorpio"), false, "completed")
  eq(s.env.log[#s.env.log], "stop:completed", "stopped as completed")
end)

test("must complete: pending blocks its group and others, wizard cannot stop it", function()
  local s = kitSim(MUST)
  local k = s.env.kit
  local refused = {}
  k.on("modeRefused", function(n, by) refused[#refused + 1] = n .. "<" .. by end)
  s:startGame()
  k.modes.start("scorpio")
  eq(k.modes.pending("scorpio"), true, "pending while running")
  eq(k.modes.start("other"), false, "same group refused")
  eq(k.modes.blockedBy("wizard"), "scorpio", "wizard is blocked")
  eq(k.modes.start("wizard"), false, "wizard refused")
  eq(table.concat(refused, ","), "other<scorpio,wizard<scorpio", "refusals")
  k.modes.abandon("scorpio")
  eq(k.modes.pending("scorpio"), false, "abandoned")
  eq(s.env.log[#s.env.log], "stop:abandoned", "abandon stops it")
  assert(k.modes.start("other"), "group free again")
end)

test("must complete: survives the drain per player and resumes with its saved state", function()
  local s = kitSim(MUST)
  local k = s.env.kit
  local events = {}
  for _, e in ipairs({"scorpio.suspended", "scorpio.resumed", "scorpio.stopped"}) do
    k.on(e, function() events[#events + 1] = e end)
  end
  s:startGame()
  s.game.players = 2
  k.modes.start("scorpio")
  s:switch(43); s:switch(43)                   -- 2 of 3
  s:endBall()
  eq(k.modes.running("scorpio"), false, "not running between balls")
  eq(k.modes.pending("scorpio", 1), true, "pending for player 1")
  eq(table.concat(events, ","), "scorpio.suspended", "suspended, not stopped")
  -- player 2: free to play the group
  s.game.player = 2
  s:call("onBallStart", 2, 1)
  eq(k.modes.running("scorpio"), false, "not player 2's mode")
  eq(k.modes.pending("scorpio"), false, "nothing pending for player 2")
  assert(k.modes.start("other"), "player 2 may start a shell mode")
  s:endBall()
  -- player 1 again
  s.game.player = 1
  s:call("onBallStart", 1, 2)
  assert(k.modes.running("scorpio"), "resumed at player 1's next ball")
  eq(s.env.S.hits, 2, "saved hits restored")
  eq(s.env.log[#s.env.log - 0], "start:2", "onStart sees self.resumed and the saved state")
  s:switch(43)
  eq(k.modes.pending("scorpio", 1), false, "completed on the next ball")
  eq(table.concat(events, ","), "scorpio.suspended,scorpio.resumed,scorpio.stopped", "events")
end)

test("must complete: game end drops pending modes; persistent + mustComplete is an error", function()
  local s = kitSim(MUST)
  local k = s.env.kit
  s:startGame()
  k.modes.start("scorpio")
  s:endBall()
  s.env.ppuc.game.endGame()
  s:startGame()
  eq(k.modes.pending("scorpio"), false, "new game, nothing pending")
  eq(pcall(k.mode, {name = "bad", persistent = true, mustComplete = true}), false, "rejected")
end)

local TUT = [[
  machine = {lamp = {car_chase = 32}}
  kit.shots.define("left_ramp", {switches = {43}, lamps = {45}})
  kit.shots.define("left_loop", {switches = {71}, lamps = {61}})
  kit.tutorials.config{startDelayMs = 1000, durationMs = 4000, gapMs = 2000, nextButton = 112}
  A = kit.mode{name = "car_chase", color = "FF3000", config = {shots = {"left_ramp", "left_loop"}},
    tutorial = {text = "Shoot the left ramp and the left loop four times before the time runs out.",
                lamps = {"car_chase"}}}
  B = kit.mode{name = "hot_pursuit",
    tutorial = {title = "Hot Pursuit", text = "Alternate the ramps.", shots = {"left_ramp"}, durationMs = 2000}}
  C = kit.mode{name = "no_tutorial"}
  drawn = {}
  ppuc.dmd = {width = function() return 128 end, height = function() return 32 end,
    textWidth = function(t) return #t * 6 end, clear = function() drawn = {} end,
    text = function(x, y, t) drawn[#drawn + 1] = y .. ":" .. t end}
  slides = {}
  ppuc.showSlide = function(sl) slides[#slides + 1] = sl.title end
  ppuc.hideSlide = function() slides[#slides + 1] = "-" end
]]

test("tutorials: attract cycle, lamps from shots and names, DMD text, slides", function()
  local s = kitSim(TUT)
  local k = s.env.kit
  local shown = {}
  k.on("tutorial.show", function(e) shown[#shown + 1] = e.mode end)
  s:call("onAttractStart")
  s:advance(999)
  eq(k.tutorials.current(), nil, "waits for the start delay")
  s:advance(1)
  eq(k.tutorials.current().title, "Car Chase", "title from the mode name")
  eq(s.lamps[32], "blink", "named lamp flashes")
  eq(s.lamps[45], "blink", "config.shots lamps flash")
  eq(k.hw.colors[45], "FF3000", "in the mode color")
  s:call("onDmdFrame")
  eq(s.env.drawn[1], "0:Car Chase", "title on the top row")
  eq(#s.env.drawn, 4, "title + three rows of text")
  s:advance(3000)
  s:call("onDmdFrame")
  eq(s.env.drawn[2], "8:time runs out.", "second page later")
  s:advance(1000)
  eq(k.tutorials.current().mode, "hot_pursuit", "next mode")
  eq(s.lamps[32], 0, "previous lamps released")
  s:advance(2000)
  eq(k.tutorials.current(), nil, "rest after the last one")
  s:advance(2000)
  eq(k.tutorials.current().mode, "car_chase", "around again")
  s:switch(112)
  eq(k.tutorials.current().mode, "hot_pursuit", "next button steps")
  eq(table.concat(shown, ","), "car_chase,hot_pursuit,car_chase,hot_pursuit", "events")
  s:startGame()
  eq(k.tutorials.current(), nil, "a game start ends it")
  eq(s.lamps[45], 0, "lamps released")
  s:advance(20000)
  eq(#shown, 4, "no more tutorials during the game")
  eq(s.env.slides[1], "Car Chase", "slide shown through the proposed ppuc call")
  eq(s.env.slides[#s.env.slides], "-", "slide hidden")
end)

test("tutorials: a variant replaces one with kit.configure; play() shows one", function()
  local s = kitSim(TUT)
  local k = s.env.kit
  k.configure("hot_pursuit", {tutorial = {title = "Chase", text = "x", lamps = {7}}})
  assert(k.tutorials.play("hot_pursuit"), "played")
  eq(k.tutorials.current().title, "Chase", "replaced")
  eq(s.lamps[7], "blink", "its lamp")
  s:advance(8000)
  eq(k.tutorials.current(), nil, "ends by itself")
  eq(k.tutorials.play("no_tutorial"), false, "no tutorial, nothing shown")
end)

test("media: named sounds, steps, priority slots", function()
  local s = kitSim([[
    played = {}
    ppuc.soundCommand = function(c) played[#played + 1] = c end
    kit.media.sounds.seq = {{0, 1}, {500, 2}}
    kit.media.sounds.speech = {{0, 0x0300}, {800, 0x0301}, prio = 0x80, slot = "a", ms = 1000}
    kit.media.sounds.sling = {0x009e, prio = 0x10, slot = "a", ms = 300, yield = true}
    kit.media.sounds.loud = {0x0050, prio = 0x90, slot = "ab", ms = 100}
  ]])
  local k = s.env.kit
  k.media.sound("seq"); s:advance(600)
  eq(table.concat(s.env.played, ","), "1,2", "steps")
  s.env.played = {}
  k.media.sound("speech")
  eq(k.media.sound("sling"), false, "a lower priority waits out the speech")
  s:advance(1100)
  eq(k.media.sound("sling"), true, "slot free again")
  eq(k.media.sound("sling"), true, "equal priority cuts a yielding holder")
  k.media.sound("speech")
  k.media.sound("loud"); s:advance(1000)
  eq(table.concat(s.env.played, ","), "768,769,158,158,768,80", "the louder call cut the speech's 2nd step")
end)

----------------------------------------------------------------------------
-- Dirty Harry original













-- the next ball of player 1 (GameCore clears the ball values)
local function nextBall(s)
  s:endBall()
  s.game.ball, s.game.ballVars = s.game.ball + 1, {}
  s:call("onBallStart", 1, s.game.ball)
end

-- a Dirty Harry game with settings changed before the game starts











----------------------------------------------------------------------------

test("modes: a focus mode lets only its own points (and the bonus) count", function()
  local s = kitSim([[F = kit.mode{name = "f", priority = 200, focus = true}]])
  local k = s.env.kit
  s:startGame()
  eq(k.score(100, "jet"), 100, "no focus: everything counts")
  k.modes.start("f")
  eq(k.modes.focused(), s.env.F, "focused")
  eq(k.score(100, "jet"), 0, "a jet does not")
  eq(k.score(500, s.env.F), 500, "the mode's own")
  eq(k.score(700, "bonus"), 700, "the bonus")
  k.modes.stop("f")
  eq(k.modes.focused(), nil, "over")
  eq(k.score(100, "jet"), 100, "everything again")
end)

test("tilt: every ball device kicks its ball out, also one that arrives later", function()
  local s = kitSim([[
    kicked = {}
    kit.tilt.devices{[46] = function() kicked[#kicked + 1] = 46 end,
                     [47] = function() kicked[#kicked + 1] = 47 end}
  ]])
  s:startGame()
  s:setSwitch(46, true)
  s.game.tilted = true
  s.env.kit.emit("tilt")
  s:advance(400)
  eq(table.concat(s.env.kicked, ","), "46", "the held ball out")
  s:setSwitch(47, true)
  s:advance(400)
  eq(table.concat(s.env.kicked, ","), "46,47", "and the one that came later")
  s.game.tilted = false
  s:setSwitch(47, false); s:setSwitch(47, true)
  s:advance(400)
  eq(#s.env.kicked, 2, "not without a tilt")
end)

test("high scores: off until a game configures them; entry, table, reset", function()
  local s = kitSim()
  eq(#s.env.kit.tutorials.pages(), 0, "no pages without a table")
  s = kitSim([[
    kit.highScores.config{defaults = {{"AAA", 300}, {"BBB", 200}, {"CCC", 100}},
                          previousButton = 114, nextButton = 112, selectButtons = {13}}
  ]])
  local k = s.env.kit
  local values = {}
  s.env.ppuc.scoreboardSet = function(name, value) values[name] = value end
  eq(#k.tutorials.pages(), 3, "the Grand Champion and two more in attract")
  s:startGame()
  s.game.scores[1] = 250
  s.env.ppuc.game.endGame()
  s:advance(20)
  assert(k.highScores.entering(), "initials")
  eq(values.tip_title, "PLAYER 1  –  HIGH SCORE #1", "where")
  s.env.ppuc.game.startGame()
  assert(not s.game.inGame, "no start meanwhile")
  s:switch(112); s:switch(13)                    -- B
  s:switch(13); s:switch(13)                     -- A, A
  assert(not k.highScores.entering(), "in")
  local t = k.highScores.table()
  eq(t[2][1] .. t[2][2] .. " " .. t[3][1], "BAA250 BBB", "placed, CCC out")
  k.settings.set("high_score_reset", true)
  eq(k.highScores.table()[2][1], "BBB", "reset to the factory table")
  eq(k.setting("high_score_reset"), false, "the setting back off")
end)

test("high scores: a record beside the table – best player, strictly more, one entry, attract page, reset", function()
  local s = kitSim([[
    kit.highScores.config{defaults = {{"AAA", 300}, {"BBB", 200}},
                          previousButton = 114, nextButton = 112, selectButtons = {13}}
    kit.highScores.record{name = "champ", title = {en = "CHAMP"}, unit = {en = "ARRESTS"},
                          defaults = {"WAG", 2},
                          value = function(p) return kit.player.get("arrests", p) end}
  ]])
  local k = s.env.kit
  local values = {}
  s.env.ppuc.scoreboardSet = function(name, value) values[name] = value end
  local pages = k.tutorials.pages()
  eq(pages[3].title .. " " .. pages[3].text, "CHAMP WAG  2 ARRESTS", "its attract page after the table")
  s:startGame()
  k.player.set("arrests", 2)
  s.env.ppuc.game.endGame()
  s:advance(20)
  assert(not k.highScores.entering(), "equal is not enough")
  s:startGame()
  s.game.scores[1] = 250
  k.player.set("arrests", 3)
  s.env.ppuc.game.endGame()
  s:advance(20)
  eq(values.tip_title, "PLAYER 1  –  HIGH SCORE #1 + CHAMP", "one entry for both")
  s:switch(112); s:switch(13); s:switch(13); s:switch(13)     -- B A A
  local initials, value = k.highScores.recordValue("champ")
  eq(initials .. value, "BAA3", "the record")
  eq(k.highScores.table()[2][1], "BAA", "and the high score")
  k.settings.set("high_score_reset", true)
  initials, value = k.highScores.recordValue("champ")
  eq(initials .. value, "WAG2", "reset with the table")
end)

test("buy-in: offered after the last ball, a shoot-again with its ball save; next ball otherwise", function()
  local s = kitSim([[
    kit.settings.define{{"balls_per_game", 3}, {"buy_extra_ball", true}, {"buy_in_count", 1}}
    saves = {}
    kit.buyIn.config{button = 23, armBallSave = function(sec) saves[#saves + 1] = sec end,
                     texts = {price = {en = "a promise"}}}
  ]])
  local k = s.env.kit
  local values = {}
  s.env.ppuc.scoreboardSet = function(name, value) values[name] = value end
  s:startGame()
  s.bonusDone = false
  k.bonusDone()
  assert(s.bonusDone, "ball 1: on at once")
  s.game.ball, s.bonusDone = 3, false
  k.bonusDone()
  assert(not s.bonusDone, "the last ball: the offer first")
  eq(values.tip_title, "BUY EXTRA BALL?  Press Buy-In  (10)", "offered")
  eq(values.tip, "a promise", "the price")
  s:switch(23)
  eq(s.game.extraBalls, 1, "a shoot-again")
  assert(s.bonusDone, "and on")
  s:call("onExtraBall", 1)
  eq(s.env.saves[1], 20, "its ball save")
  s.game.extraBalls, s.bonusDone = 0, false
  k.bonusDone()
  assert(s.bonusDone, "one per game: no second offer")
end)

test("shooter: launch button, lock-out, a saved ball launched by itself, playfield start", function()
  local s = kitSim([[
    kit.shooter.config{lane = 15, launchButton = 11, flipperButton = 112, plunger = 2, lockMs = 3000,
                       isPlayfieldSwitch = function(sw) return sw >= 40 and sw < 80 end}
    launches, started = 0, nil
    kit.on("launch", function() launches = launches + 1 end)
    kit.on("playfieldStarted", function(sw) started = sw end)
  ]])
  local function pulsed()
    local n = 0
    for _, p in ipairs(s.pulses) do if p.coil == 2 then n = n + 1 end end
    return n
  end
  s:startGame()
  s:switch(11)
  eq(pulsed(), 0, "no ball in the lane: nothing")
  s:setSwitch(15, true)
  s:switch(11)
  eq(pulsed() .. "/" .. s.env.launches, "1/1", "launched, with the event")
  s:switch(11)
  eq(pulsed(), 1, "locked out")
  s:setSwitch(15, false)
  s:switch(43)
  eq(s.env.started, 43, "the playfield started")
  s:advance(4000)
  s:call("onBallSaved", 1, 1)
  s:setSwitch(15, true)
  s:advance(900)
  eq(pulsed() .. "/" .. s.env.launches, "2/1", "a saved ball: launched by itself, no launch event")
end)

test("shooter: a held ball stays in the lane until let go", function()
  local s = kitSim([[
    kit.shooter.config{lane = 15, launchButton = 11, plunger = 2, lockMs = 100}
  ]])
  local k = s.env.kit
  local function pulsed()
    local n = 0
    for _, p in ipairs(s.pulses) do if p.coil == 2 then n = n + 1 end end
    return n
  end
  s:startGame()
  s:setSwitch(15, true)
  k.shooter.hold(true)
  eq(k.shooter.launch(), false, "held: no launch")
  s:switch(11)
  eq(pulsed(), 0, "not by the button either")
  k.shooter.hold(false)
  eq(k.shooter.launch(), true, "let go: launched")
  eq(pulsed(), 1, "the plunger")
end)

test("lines: a running mode's line stays up, the score for a moment when it changes", function()
  local s = kitSim([[
    M = kit.mode{name = "m", priority = 200, scoreboard = "Mode",
                 tutorial = {text = "Shoot the ramps!"}}
    kit.lines.config{scoreMs = 1000}
  ]])
  local k = s.env.kit
  local values = {}
  s.env.ppuc.scoreboardSet = function(name, value) values[name] = value end
  s:startGame()
  k.modes.start("m")
  eq(values.tip, "Shoot the ramps!", "the line")
  eq(values.lines_player, "Player 1", "the player beside it")
  s:advance(20000)
  eq(values.tip, "Shoot the ramps!", "still up")
  k.score(100, "x")
  eq(values.tip, "", "the score shows")
  s:advance(1100)
  eq(values.tip, "Shoot the ramps!", "and the line again")
  k.modes.stop("m")
  eq(values.tip, "", "gone with the mode")
  local pages = k.lines.pages(string.rep("word ", 30))
  assert(#pages >= 2, "a long line in pages")
end)

test("modes: a chase over one lamp blinks, it does not stand lit", function()
  local s = kitSim([[C = kit.mode{name = "c", priority = 10}
    function C:onStart() self:chase({11}, {stepMs = 100}) end]])
  local k = s.env.kit
  s:startGame()
  k.modes.start("c")
  local seen = {}
  for _ = 1, 4 do
    seen[#seen + 1] = k.lamps.state(11)
    s:advance(100)
  end
  eq(table.concat(seen, ","), "on,off,on,off", "blinking")
end)

test("scoreboard: a mode's clock – m:ss, red in the last 10 s, the latest shown, gone with the mode", function()
  local s = kitSim([[
    T = kit.mode{name = "t", priority = 100}
    function T:onStart() self.cd = self:countdown(15, 1000, function() self:stop("timeout") end, {clock = true}) end
    U = kit.mode{name = "u", priority = 100}
    function U:onStart() self:countdown(70, 1000, nil, {clock = true}) end
  ]])
  local k = s.env.kit
  local values = {}
  s.env.ppuc.scoreboardSet = function(name, value) values[name] = value end
  s:startGame()
  k.modes.start("t")
  eq(values.clock, "0:15", "yellow")
  s:advance(5000)
  eq(values.clock .. "|" .. values.clock_low, "|0:10", "the last 10 s: red")
  k.modes.start("u")
  eq(values.clock, "1:10", "the latest timer shown")
  k.modes.stop("u")
  eq(values.clock_low, "0:10", "back to the other")
  s.env.T.cd:add(5)
  eq(values.clock, "0:15", "added time")
  s:advance(16000)
  eq((values.clock or "") .. (values.clock_low or ""), "", "gone with the mode")
end)

test("scoreboard: clock.count for each of a timer's last ten seconds", function()
  local s = kitSim([[
    T = kit.mode{name = "t", priority = 100}
    function T:onStart() self.cd = self:countdown(12, 1000, nil, {clock = true}) end
    told = {}
    kit.on("clock.count", function(d) told[#told + 1] = d.seconds end)
  ]])
  s:startGame()
  s.env.kit.modes.start("t")
  s:advance(12500)
  eq(table.concat(s.env.told, ","), "10,9,8,7,6,5,4,3,2,1", "ten to one, once each")
end)

for _, t in ipairs(tests) do
  local ok, err = pcall(t[2])
  print((ok and "ok   " or "FAIL ") .. t[1] .. (ok and "" or ("\n     " .. tostring(err))))
  if not ok then failed = failed + 1 end
end
print(string.format("\n%d tests, %d failed", #tests, failed))
if failed > 0 then os.exit(1) end
