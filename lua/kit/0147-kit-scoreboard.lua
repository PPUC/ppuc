-- What the game tells PPUC's scoreboard (scoreboard/scoreboard.yaml in the
-- game folder) beyond what GameCore already knows.
--
-- Scores, ball, player and every kit.player / kit.ball value reach the
-- scoreboard by themselves: they live in GameCore, and a layout reads them as
-- {player.rank} or {ball.bonus_x}. Only what is not a number in GameCore
-- needs a hand: the name of the mode the player is in, shown as {value.mode}.
--
-- The mode shown is the highest-priority running mode a player would call a
-- mode: one with a tutorial, or one that says `scoreboard = "Its Name"` (or
-- {en = ..., de = ...}, see kit.t). A mode can say `scoreboard = false` to
-- stay off. The layout learns the language as {value.language}. Without a scoreboard
-- ppuc.scoreboardSet does nothing, so this costs nothing on other machines.
-- Callouts below.

kit.scoreboard = {}

local shown

local function title(m)
  if m.scoreboard == false then return nil end
  if type(m.scoreboard) == "string" or type(m.scoreboard) == "table" then return kit.t(m.scoreboard) end
  if m.tutorial and m.tutorial.title then return kit.t(m.tutorial.title) end
  return nil
end

-- The values as the rules last set them (kit.scoreboard.value(name)).
local values = {}
function kit.scoreboard.set(name, value)
  values[name] = value
  if ppuc and ppuc.scoreboardSet then ppuc.scoreboardSet(name, value) end
  kit.emit("scoreboardValue", name, value)
end
function kit.scoreboard.value(name) return values[name] end

-- The mode name to show now, or nil; and that mode.
function kit.scoreboard.modeTitle()
  for _, name in ipairs(kit.modes.list()) do
    local m = kit.modes.get(name)
    local t = m and title(m)
    if t then return t, m end
  end
  return nil
end

-- kit.scoreboard.coloredModes = true: a mode with a colour (color =
-- "RRGGBB") is named in value mode_RRGGBB instead of mode, for a layout
-- that draws each in its colour.
local shownKey = "mode"
local preview                    -- a mode shown but not running (kit.scoreboard.preview)
local function refresh()
  local t, m = kit.scoreboard.modeTitle()
  if preview then
    local p = kit.modes.get(preview)
    local pt = p and title(p)
    if pt then t, m = pt, p end
  end
  local key = "mode"
  if t and kit.scoreboard.coloredModes and type(m.color) == "string" then key = "mode_" .. m.color:upper() end
  if t ~= shown or key ~= shownKey then
    if key ~= shownKey then kit.scoreboard.set(shownKey, nil) end
    shown, shownKey = t, key
    kit.scoreboard.set(key, t)
  end
end

for _, event in ipairs({"modeStarted", "modeResumed", "modeStopped", "modeSuspended"}) do
  kit.on(event, refresh)
end

-- Timers on the scoreboard: kit.scoreboard.clock(owner, seconds) – a mode's
-- countdown with {clock = true} does it by itself, novice play for its game
-- clock; nil takes the owner's away. The one shown is the one set up last
-- that still runs, as "m:ss" in value clock, in the last clockLowSeconds
-- (10) in value clock_low instead (a layout draws that one red), and the
-- event "clock.count" for each of those seconds.
kit.scoreboard.clockValues = {normal = "clock", low = "clock_low"}
kit.scoreboard.clockLowSeconds = 10
local clocks = {}                -- {owner, seconds}, in the order they came
local shownClock = ""        -- nothing shown yet
-- "clock.count" {owner, seconds}: the shown timer counting down through its
-- last clockLowSeconds (10 .. 1), once a second, for a voice that counts.
local counted                    -- {owner, seconds} last told
local function tellCount(top)
  if not top then return end
  -- another timer, or time added: count anew
  if not counted or counted.owner ~= top.owner or top.seconds > counted.seconds then
    counted = {owner = top.owner, seconds = math.huge}
  end
  if top.seconds >= 1 and top.seconds <= kit.scoreboard.clockLowSeconds and top.seconds < counted.seconds then
    counted.seconds = top.seconds
    kit.emit("clock.count", {owner = top.owner, seconds = top.seconds})
  end
end
local function showClock()
  local top = clocks[#clocks]
  tellCount(top)
  local V = kit.scoreboard.clockValues
  local text, low = "", false
  if top then
    text = string.format("%d:%02d", top.seconds // 60, top.seconds % 60)
    low = top.seconds <= kit.scoreboard.clockLowSeconds
  end
  local key = text .. (low and "!" or "")
  if key == shownClock then return end
  shownClock = key
  kit.scoreboard.set(V.normal, low and "" or text)
  kit.scoreboard.set(V.low, low and text or "")
end
function kit.scoreboard.clock(owner, seconds)
  for i = #clocks, 1, -1 do
    if clocks[i].owner == owner then
      if seconds then clocks[i].seconds = seconds; return showClock() end
      table.remove(clocks, i)
    end
  end
  if seconds then clocks[#clocks + 1] = {owner = owner, seconds = seconds} end
  showClock()
end
function kit.scoreboard.clockShown()
  local top = clocks[#clocks]
  return top and top.owner, top and top.seconds
end
kit.on("modeStopped", function(name) kit.scoreboard.clock(name, nil) end)
kit.on("modeSuspended", function(name) kit.scoreboard.clock(name, nil) end)
kit.on("gameEnd", function() clocks = {}; showClock() end)

-- A mode shown, not running (its tutorial, a mode pick): its name stands for
-- the running one's meanwhile. kit.scoreboard.preview(name) / (nil).
function kit.scoreboard.preview(name)
  if preview == name then return end
  preview = name
  refresh()
end

-- The layout's own words follow the operator's language, and so does the
-- mode's name when the language is changed at the machine.
kit.scoreboard.set("language", kit.language())
kit.on("languageChanged", function(lang)
  kit.scoreboard.set("language", lang)
  shown = nil
  refresh()
end)

-- Callouts: a few words or a number over the scene for a moment. `spec` is
-- what ppuc.scoreboardCallout takes: a text or number, or
-- {text, spot, style, size, ms, effect, priority}, or {image = "file.png",
-- spot, size, ms, effect, priority}: a picture of the scoreboard folder,
-- `size` pixels of the layout high, over everything (a mark: a tick, a cross).
function kit.scoreboard.callout(spec)
  if ppuc and ppuc.scoreboardCallout then ppuc.scoreboardCallout(spec) end
end

-- Calls out every score of at least `min` points by itself, as the number:
-- kit.scoreboard.calloutScores(1000000). nil turns it off.
local calloutMin
function kit.scoreboard.calloutScores(min) calloutMin = min end

-- A shot often scores twice at once: 10,000,000 for the mode and 1,000,000
-- for the switch. The bigger one is the shot, so a smaller score does not
-- replace it for a moment.
local lastPoints, lastAt = 0, -1e9
-- A score the rules show some other way (an arrest's reward on its poster):
-- kit.scoreboard.skipScore(points) before it is scored, and the next score
-- of just these points is not called out.
local skip = {}
function kit.scoreboard.skipScore(points) skip[points] = kit.hw.now() end

-- Scores at the place they were made: what a switch scores while its
-- closing is handled (by every mode and rule together) pops up, added up,
-- at a spot of its own, small, whatever the amount; it is not called out in
-- the middle. kit.scoreboard.scoreSpots{[switch] = "spot", ...} or
-- {[switch] = {spot = "spot", ms = 900, effect = "pop"}}.
local scoreSpots = {}
local hit                        -- {switch, points} of the switch being handled
function kit.scoreboard.scoreSpots(map) scoreSpots = map or {} end
kit.on("switchHandled", function(number)
  if not hit or hit.switch ~= number then return end
  if ppuc.game and ppuc.game.tilted and ppuc.game.tilted() then hit = nil; return end
  local s = scoreSpots[number]
  if type(s) ~= "table" then s = {spot = s} end
  kit.scoreboard.callout{text = hit.points, spot = s.spot, effect = s.effect or "pop",
                         priority = s.priority or 1, ms = s.ms or 900}
  hit = nil
end)

kit.on("scored", function(points)
  if type(points) ~= "number" then return end
  local sw = kit.closingSwitch
  if sw and scoreSpots[sw] then
    if not hit or hit.switch ~= sw then hit = {switch = sw, points = 0} end
    hit.points = hit.points + points
    return
  end
  if not calloutMin or points < calloutMin then return end
  local now = kit.hw.now()
  if skip[points] then
    local at = skip[points]
    skip[points] = nil
    if now - at < 1000 then return end
  end
  if points < lastPoints and now - lastAt < 400 then return end
  lastPoints, lastAt = points, now
  kit.scoreboard.callout(points)
end)
