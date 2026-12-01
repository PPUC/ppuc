-- PPUC game kit: ppuc handlers.
--
-- ppuc calls one global function per event. The kit owns them and turns
-- them into kit events with the same name minus "on" (onBallStart ->
-- "ballStart"), so any number of files can listen. Switch changes become
-- "switchClosed"/"switchOpened" (shots and modes listen to those) and
-- "sw:<n>" for one-off listeners.

local function forward(name)
  local event = name:sub(3, 3):lower() .. name:sub(4)
  ppuc[name] = function(...) kit.emit(event, ...) end
end

for _, name in ipairs({
  "onGameStart", "onBallStart", "onBallEnd", "onGameEnd",
  "onAttractStart", "onAttractEnd", "onPlayerAdded", "onStartRejected",
  "onBallServed", "onBallServeFailed", "onBallStuck", "onBonusCount",
  "onExtraBall", "onTiltWarning", "onTilt", "onSlamTilt", "onBallSaved",
  "onReplay", "onMatch", "onCreditsChanged", "onLampChanged", "onCoilChanged",
  "onRulesUpdate", "onDmdFrame",
}) do
  forward(name)
end

ppuc.onScore = function(player, points, total)
  kit.trace("score", {player = player, add = points, total = total})
  kit.emit("score", player, points, total)
end

-- kit.closingSwitch: the switch whose closing is being handled, while its
-- handlers run (what it scores belongs to it, see kit.scoreboard.scoreSpots);
-- "switchHandled" once they all ran.
ppuc.onSwitchChanged = function(number, state)
  kit.trace("switch", {sw = number, on = state})
  if state == 1 then
    kit.closingSwitch = number
    kit.emit("switchClosed", number)
    kit.emit("sw:" .. number)
    kit.closingSwitch = nil
    kit.emit("switchHandled", number)
  else
    kit.emit("switchOpened", number)
  end
end

-- Query handlers: a game sets kit.canStartGame / kit.canAddPlayer, kit
-- features add to kit.startChecks / kit.addPlayerChecks (run after the
-- game's own check: a feature such as novice play opens a choice only
-- when nothing else vetoes the start).
function ppuc.canStartGame()
  if kit.canStartGame and kit.canStartGame() == false then return false end
  for _, check in ipairs(kit.startChecks) do
    if check() == false then return false end
  end
  return true
end

function ppuc.canAddPlayer(nextPlayer)
  if kit.canAddPlayer and kit.canAddPlayer(nextPlayer) == false then return false end
  for _, check in ipairs(kit.addPlayerChecks) do
    if check(nextPlayer) == false then return false end
  end
  return true
end

-- The bonus count must reach ppuc.game.bonusDone(). A game that counts a
-- bonus sets kit.bonusHandled = true and calls kit.bonusDone() when done:
-- what wants to come before the next ball (kit.beforeNextBall, a buy-in
-- offer) has its turn first.
kit.bonusHandled = false
function kit.bonusDone()
  local function done() if ppuc.game then ppuc.game.bonusDone() end end
  for _, hook in ipairs(kit.beforeNextBall) do
    if hook(done) then return end
  end
  done()
end
kit.on("bonusCount", function()
  if not kit.bonusHandled then kit.bonusDone() end
end)
