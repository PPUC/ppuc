-- Offline stand-in for ppuc-pinmame's Lua rules state.
--
-- Loads rules files into a sandbox with only what ppuc opens (base, table,
-- string, math; no require/io/os/coroutine/dofile/loadfile) and a mock
-- `ppuc` with virtual time, so the rules run without PinMAME, boards or
-- GameCore. The mock GameCore is deliberately small:
-- trough count, players, scores, per-player variables, ball save.
--
--   local sim = dofile("tools/sim.lua")
--   local s = sim.new{ballCount = 4, files = {...}}
--   s:startGame(); s:advance(1000); s:switch(43)
--   s.env.kit ...  -- the rules' globals

local sim = {}
sim.__index = sim

local SAFE = {
  "assert", "error", "ipairs", "next", "pairs", "pcall", "print", "rawequal",
  "rawget", "rawlen", "rawset", "select", "setmetatable", "getmetatable",
  "tonumber", "tostring", "type", "xpcall", "_VERSION",
}

function sim.new(opts)
  opts = opts or {}
  local s = setmetatable({}, sim)
  s.now = 0
  s.queue = {}          -- {due, seq, fn}
  s.seq = 0
  s.switches = {}
  s.pulses = {}         -- {t, coil, ms}
  s.held = {}
  s.lamps = {}
  s.log = {}            -- printed lines
  s.trace = {}          -- trace lines
  s.ballSaveUntil = 0
  s.game = {
    ballCount = opts.ballCount or 4, trough = opts.ballCount or 4,
    players = 0, player = 0, ball = 0, scores = {}, vars = {}, ballVars = {},
    inGame = false, tilted = false,
  }

  local env = {}
  for _, k in ipairs(SAFE) do env[k] = _G[k] end
  env.table, env.string, env.math = table, string, math
  env._G = env
  env.print = function(...)
    local parts = {}
    for i = 1, select("#", ...) do parts[i] = tostring(select(i, ...)) end
    local line = table.concat(parts, "\t")
    s.log[#s.log + 1] = line
    if opts.echo then io.write(line, "\n") end
  end
  s.env = env
  env.ppuc = s:makePpuc(opts)

  -- the kit picks these up when it loads
  env.kit = {traceOn = opts.trace ~= false,
             traceSink = function(line) s.trace[#s.trace + 1] = line end}
  for _, f in ipairs(opts.files or {}) do s:load(f) end
  return s
end

-- All .lua files of a folder in filename order (as ppuc loads --rules).
function sim.folder(dir)
  local list = {}
  local p = io.popen('ls "' .. dir .. '"/*.lua 2>/dev/null')
  for line in p:lines() do list[#list + 1] = line end
  p:close()
  table.sort(list)
  return list
end

function sim:load(path)
  local chunk, err = loadfile(path, "t", self.env)
  if not chunk then error(err, 2) end
  chunk()
end

function sim:schedule(ms, fn)
  self.seq = self.seq + 1
  self.queue[#self.queue + 1] = {due = self.now + ms, seq = self.seq, fn = fn}
end

function sim:makePpuc(opts)
  local s = self
  local g = self.game
  local p = {}
  function p.after(ms, fn) s:schedule(ms, fn) end
  if opts.millis ~= false then
    function p.millis() return s.now end
  end
  function p.switchState(n) return s.switches[n] == true end
  function p.pulseCoil(n, ms) s.pulses[#s.pulses + 1] = {t = s.now, coil = n, ms = ms}
    if s.onPulse then s.onPulse(n, ms) end
  end
  if opts.setOutputs ~= false then
    function p.setLamp(n, v) s.lamps[n] = v end
    function p.setCoil(n, v) s.held[n] = (v == true or (type(v) == "number" and v ~= 0)) and 1 or 0 end
  end
  function p.blinkLamp(n, on, off) s.lamps[n] = "blink" end
  function p.stopBlinkLamp(n) s.lamps[n] = 0 end
  -- like ppuc: s.lampColors[n] = "RRGGBB" while a lamp has a color of its own
  s.lampColors = {}
  function p.setLampColor(n, color)
    if type(n) ~= "number" or n < 1 or n > 255 then error("ppuc.setLampColor: lamp " .. tostring(n) .. " is not 1-255", 2) end
    if color == "" then color = nil end
    if color ~= nil and not (type(color) == "string" and color:gsub("^#", ""):match("^%x%x%x%x%x%x$")) then
      error("ppuc.setLampColor: color '" .. tostring(color) .. "' is not RRGGBB", 2)
    end
    s.lampColors[n] = color and color:gsub("^#", ""):upper() or nil
    return true
  end
  function p.ballSave(ms) s.ballSaveUntil = math.max(s.ballSaveUntil, s.now + ms) end
  function p.currentBall() return g.ball end
  function p.currentPlayer() return g.player end
  function p.attractMode() return not g.inGame end

  local game = {}
  p.game = game
  local function pl(n) return (n == nil or n == 0) and g.player or n end
  function game.inGame() return g.inGame end
  function game.state() return g.inGame and "ballInPlay" or "attract" end
  -- like GameCore: a start request asks the rules first
  function game.startGame()
    if p.canStartGame and p.canStartGame() == false then return end
    s:startGame()
  end
  function game.endGame()
    if not g.inGame then return end
    g.inGame = false
    s.gameEnded = true
    s.fastFlipOff = {}
    if p.onGameEnd then p.onGameEnd(g.players, 1, g.scores[1] or 0) end
  end
  function game.players() return g.players end
  function game.player() return g.player end
  function game.ball() return g.ball end
  function game.score(n) return g.scores[pl(n)] or 0 end
  function game.tilted() return g.tilted end
  function game.ballsInTrough() return g.trough end
  function game.ballsInPlay() return g.ballCount - g.trough end
  function game.addScore(points, n)
    if g.tilted or not g.inGame then return end
    local i = pl(n)
    g.scores[i] = (g.scores[i] or 0) + points
    if p.onScore then p.onScore(i, points, g.scores[i]) end
  end
  function game.get(name, n)
    local v = g.vars[pl(n)]
    return v and v[name] or 0
  end
  function game.set(name, value, n)
    local i = pl(n)
    g.vars[i] = g.vars[i] or {}
    g.vars[i][name] = value
  end
  function game.add(name, d, n) game.set(name, game.get(name, n) + d, n); return game.get(name, n) end
  function game.getBall(name) return g.ballVars[name] or 0 end
  function game.setBall(name, v) g.ballVars[name] = v end
  function game.bonusDone() s.bonusDone = true end
  -- like GameCore::SetGiLevel: every configured string (machine.gi) or one;
  -- s.gi[string] = level, "on" for the configured on level
  s.gi, s.giCalls = {}, {}
  function game.gi(level, n)
    local known = s.env.machine and s.env.machine.gi or {}
    if n ~= nil and not known[n] then error("ppuc.game.gi: GI string " .. tostring(n) .. " is not configured", 2) end
    s.giCalls[#s.giCalls + 1] = {level = level, string = n}
    local v = level == nil and "on" or level
    if n then s.gi[n] = v else for k in pairs(known) do s.gi[k] = v end end
  end
  -- like GameCore::SetFastFlip: a coil with a fastFlipSwitch (opts.fastFlipCoils,
  -- default Trinity's: flippers, slings, jets); s.fastFlipOff[coil] = true
  -- while the rules have it off. GameCore turns them all on again on a tilt,
  -- when a ball ends and when the game ends.
  s.fastFlipOff, s.fastFlipCalls = {}, {}
  local fastFlipCoils = {}
  for _, n in ipairs(opts.fastFlipCoils or {9, 10, 11, 12, 13, 33, 34, 45, 46, 47, 48}) do fastFlipCoils[n] = true end
  function game.fastFlip(coil, enabled)
    if type(enabled) ~= "boolean" then error("ppuc.game.fastFlip: enabled must be a boolean", 2) end
    if not fastFlipCoils[coil] then error("ppuc.game.fastFlip: coil " .. tostring(coil) .. " has no fastFlipSwitch", 2) end
    s.fastFlipCalls[#s.fastFlipCalls + 1] = {coil = coil, enabled = enabled}
    s.fastFlipOff[coil] = (not enabled) or nil
  end
  function game.fastFlipEnabled(coil) return not s.fastFlipOff[coil] end
  function game.extraBalls() return g.extraBalls or 0 end
  function game.awardExtraBall() g.extraBalls = (g.extraBalls or 0) + 1 end
  function game.endBall() s.ballEndedByRules = true end
  function game.serveBall() end
  return p
end

-- Runs every timer due up to now+ms in time order (timers may add timers).
function sim:advance(ms)
  local target = self.now + ms
  while true do
    local best, bi
    for i, e in ipairs(self.queue) do
      if e.due <= target and (not best or e.due < best.due or
          (e.due == best.due and e.seq < best.seq)) then
        best, bi = e, i
      end
    end
    if not best then break end
    table.remove(self.queue, bi)
    self.now = math.max(self.now, best.due)
    best.fn()
  end
  self.now = target
end

function sim:call(handler, ...)
  local fn = self.env.ppuc[handler]
  if fn then return fn(...) end
end

function sim:setSwitch(n, on)
  self.switches[n] = on or nil
  self:call("onSwitchChanged", n, on and 1 or 0)
end

-- A quick closed/open hit.
function sim:switch(n, holdMs)
  self:setSwitch(n, true)
  self:advance(holdMs or 50)
  self:setSwitch(n, false)
end

function sim:giOn()
  for k in pairs(self.env.machine and self.env.machine.gi or {}) do self.gi[k] = "on" end
end

-- The start button as GameCore handles it: rules may veto.
function sim:pressStart()
  self.env.ppuc.game.startGame()
end

function sim:startGame()
  local g = self.game
  g.inGame, g.players, g.player, g.ball = true, 1, 1, 1
  g.scores, g.vars = {[1] = 0}, {}
  self.gameEnded = false
  self:giOn()                     -- GameCore lights the GI at game and ball start
  self:call("onGameStart", 1)
  self:call("onBallStart", 1, 1)
  g.trough = g.trough - 1
  self:call("onBallServed", 1, 1)
end

function sim:endBall()
  local g = self.game
  self.fastFlipOff = {}           -- GameCore turns every fast-flip on at the drain
  self:call("onBallEnd", g.player, g.ball)
  self:call("onBonusCount", g.player, g.ball)
end

-- Trace events as tables (decoded with a tiny JSON reader for flat objects).
function sim:events(kind)
  local out = {}
  for _, line in ipairs(self.trace) do
    local e = {}
    local pos = 1
    while true do
      local ks, ke, k = line:find('"([%w_]+)":', pos)
      if not ks then break end
      local v
      if line:sub(ke + 1, ke + 1) == '"' then
        local q = line:find('"', ke + 2, true)
        v = line:sub(ke + 2, q - 1)
        pos = q + 1
      else
        local stop = line:find("[,}]", ke + 1)
        v = tonumber(line:sub(ke + 1, stop - 1))
        pos = stop
      end
      e[k] = v
    end
    if not kind or e.ev == kind then out[#out + 1] = e end
  end
  return out
end

return sim
