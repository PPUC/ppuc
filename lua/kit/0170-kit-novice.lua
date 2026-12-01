-- PPUC game kit: novice play (ARCHITECTURE.md, "Novice play").
--
-- Optional for any game: with the setting novice_enabled, the start button
-- asks for a choice – left flipper button novice, right flipper button (or
-- start again, or the timeout) normal. A novice game has no ball count, only
-- a clock of novice_minutes:
--
--   * the clock runs while the ball is out: from the launch (or the first
--     playfield switch) until it drains;
--   * a drained ball, with time left, is served to the shooter lane again at
--     once: a shoot again (ppuc.game.awardExtraBall), so the ball number
--     stays, and no bonus is counted (a game's bonus handler asks
--     kit.novice.active and calls ppuc.game.bonusDone() at once);
--   * when the time is over, novice_time_up decides: "last_ball" (play on
--     until the ball drains, then the game is over) or "end_now".
--
-- kit.novice.served() counts the balls served this game (1 for the first):
-- a game shows its ball-start things (a skill shot) only for the first.
--
-- The game tells the kit its buttons and its shooter lane once:
--   kit.novice.config{leftButton = machine.switch.lower_left_flipper_button,
--                     rightButton = machine.switch.lower_right_flipper_button,
--                     startButton = machine.switch.start_button,
--                     shooterLane = machine.switch.shooter_lane}
-- The clock runs when the shooter lane switch opens; a game that knows the
-- ball is out some other way (a playfield switch) calls kit.novice.resume().
--
-- Events for displays / media: "novice.choice" {seconds}, "novice.chosen"
-- {novice}, "novice.clock" {left} (seconds: at the game start and every
-- second while it runs), "novice.timeUp".
--
-- Interim (until GameCore has timed games, ARCHITECTURE.md): one player
-- only – a novice game refuses further players – and the game ends through
-- ppuc.game.endGame() when the next ball would start.

local N = {}
kit.novice = N

kit.settings.define{
  {"novice_enabled", false, about = "offer novice play at game start"},
  {"novice_minutes", 2, min = 1, max = 10, about = "novice game time"},
  {"novice_choice_seconds", 10, min = 3, max = 30},
  {"novice_time_up", "last_ball", values = {"last_ball", "end_now"},
   about = "when the time is over: play on until the ball drains, or end at once"},
  {"novice_high_scores", false, about = "novice games may enter the high-score table"},
}

local cfg = {leftButton = nil, rightButton = nil, startButton = nil, shooterLane = nil}
function N.config(t) for k, v in pairs(t) do cfg[k] = v end end

local choosing, approved, choice = false, false, false
local choiceTimer, ticker = nil, nil
N.active = false      -- this game is a novice game
N.expired = false     -- its time is over

local function finishChoice(novice)
  if not choosing then return end
  choosing = false
  if choiceTimer then choiceTimer:cancel() end
  choice = novice
  approved = true
  kit.trace("game", {name = "novice.chosen", novice = novice})
  kit.emit("novice.chosen", {novice = novice})
  if ppuc.game then ppuc.game.startGame() end
end

-- Start button: veto the start and ask, unless a choice was just made.
table.insert(kit.startChecks, function()
  if not kit.setting("novice_enabled") then choice = false; return true end
  if approved then approved = false; return true end
  if not choosing then
    choosing = true
    local secs = kit.setting("novice_choice_seconds")
    kit.emit("novice.choice", {seconds = secs})
    choiceTimer = kit.after(secs * 1000, function() finishChoice(false) end)
  end
  return false
end)

-- Interim: a novice game is single player.
table.insert(kit.addPlayerChecks, function() return not N.active end)

kit.on("switchClosed", function(sw)
  if not choosing then return end
  if sw == cfg.leftButton then finishChoice(true)
  elseif sw == cfg.rightButton or sw == cfg.startButton then finishChoice(false) end
end)

-- The clock: game time used, counted while the ball is out.
local used, runningSince, served = 0, nil, 0
local lastSaid

local function stopTicker()
  if ticker then ticker:cancel(); ticker = nil end
end

local function leftMs()
  local now = kit.hw.now()
  local u = used + (runningSince and (now - runningSince) or 0)
  return math.max(0, kit.setting("novice_minutes") * 60000 - u)
end

local function say()
  local left = math.ceil(leftMs() / 1000)
  if left ~= lastSaid then
    lastSaid = left
    kit.emit("novice.clock", {left = left})
  end
end

local function pause()
  if runningSince then
    used = used + (kit.hw.now() - runningSince)
    runningSince = nil
  end
  stopTicker()
  say()
end

local function tick()
  ticker = nil
  if not N.active or not runningSince then return end
  say()
  if leftMs() <= 0 then
    pause()
    N.expired = true
    kit.trace("game", {name = "novice.timeUp"})
    kit.emit("novice.timeUp", {})
    if kit.setting("novice_time_up") == "end_now" and ppuc.game then ppuc.game.endGame() end
    return
  end
  ticker = kit.after(250, tick)
end

local function resume()
  if not N.active or N.expired or runningSince then return end
  runningSince = kit.hw.now()
  stopTicker()
  ticker = kit.after(250, tick)
end

kit.on("gameStart", function()
  N.active, N.expired = choice, false
  choice, approved = false, false
  stopTicker()
  used, runningSince, served, lastSaid = 0, nil, 1, nil
  if N.active then say() end
end)

-- The ball leaves the shooter lane: the clock runs.
N.resume = resume
kit.on("switchOpened", function(sw)
  if sw == cfg.shooterLane then resume() end
end)

-- A drain: the clock stops.
kit.on("ballEnd", function()
  if not N.active then return end
  pause()
  served = served + 1
end)

-- After the drain, where GameCore takes an extra ball (it refuses one while
-- the ball is still draining): with time left the ball comes back at once;
-- with the time over ("last_ball") there is no next ball.
kit.on("bonusCount", function()
  if not N.active or not ppuc.game then return end
  if N.expired then ppuc.game.endGame() else ppuc.game.awardExtraBall() end
end)

kit.on("gameEnd", function()
  N.active = false
  stopTicker()
  runningSince = nil
end)

function N.choosing() return choosing end
function N.served() return served end
