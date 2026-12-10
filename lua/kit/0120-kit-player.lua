-- PPUC game kit: player and ball state, scoring.
--
-- kit.player.get("rank")       per player, lives for the game
-- kit.ball.get("loops")        per ball, cleared at ball start, kept on an
--                              extra ball (shoot again continues the ball)
-- kit.score(points, source)    adds to the current player
--
-- Values are stored in GameCore (ppuc.game.get/set and getBall/setBall),
-- so they follow the player through a multi-player game. GameCore stores
-- integers; booleans are kept as 0/1 and read back with kit.player.is().

local function store()
  if ppuc.game then return ppuc.game end
  -- Fallback when there is no GameCore (engine: pinmame, some tests).
  kit._localStore = kit._localStore or {vars = {}, ball = {}}
  local s = kit._localStore
  return {
    get = function(k) return s.vars[k] or 0 end,
    set = function(k, v) s.vars[k] = v end,
    getBall = function(k) return s.ball[k] or 0 end,
    setBall = function(k, v) s.ball[k] = v end,
  }
end

local function toInt(v)
  if v == true then return 1 elseif v == false or v == nil then return 0 end
  return math.floor(v)
end

kit.player = {
  get = function(name, player) return store().get(name, player or 0) end,
  set = function(name, value, player) store().set(name, toInt(value), player or 0) end,
  add = function(name, delta, player)
    local s = store()
    local v = s.get(name, player or 0) + delta
    s.set(name, toInt(v), player or 0)
    return v
  end,
  is = function(name, player) return store().get(name, player or 0) ~= 0 end,
}

kit.ball = {
  get = function(name) return store().getBall(name) end,
  set = function(name, value) store().setBall(name, toInt(value)) end,
  add = function(name, delta)
    local s = store()
    local v = s.getBall(name) + delta
    s.setBall(name, toInt(v))
    return v
  end,
  is = function(name) return store().getBall(name) ~= 0 end,
}

-- The playfield multiplier (WPC Score_Mult): every score is multiplied by
-- it. Reset to 1 at ball start.
kit.scoreMultiplier = 1
kit.on("ballStart", function() kit.scoreMultiplier = 1 end)

-- Scores points for the current player. `source` (a mode or a name) is
-- only for the trace and listeners. GameCore ignores scores while tilted.
-- While a mode with `focus = true` runs (kit.modes.focused), only its own
-- points count (source the mode itself) and the sources in kit.focusAllows
-- (the ball's bonus by default). kit.scoreFilter(points, source): a game's
-- own hook on top; false drops the score. opts.total = false: points the
-- mode gives that are not its own play (a start award, a side target):
-- they do not count in the mode's points (kit.modes, self.points).
kit.focusAllows = {bonus = true}
function kit.score(points, source, opts)
  if points <= 0 or kit.tilted() then return 0 end   -- a tilted ball scores nothing
  local focus = kit.modes and kit.modes.focused and kit.modes.focused()
  if focus and source ~= focus and not (type(source) == "string" and kit.focusAllows[source]) then
    return 0
  end
  if kit.scoreFilter and not kit.scoreFilter(points, source) then return 0 end
  points = points * kit.scoreMultiplier
  if ppuc.game then ppuc.game.addScore(points) end
  local name = type(source) == "table" and source.name or source
  kit.emit("scored", points, name, opts)
  return points
end

-- Takes points off (a wrong guess): the score never goes below 0 (ppuc).
-- A running mode as the source: they come off its points too (kit.modes,
-- self.points). Returns, and emits "penalty" with, what was taken.
function kit.penalty(points, source)
  if points <= 0 or kit.tilted() then return 0 end
  if ppuc.game then
    local before = ppuc.game.score and ppuc.game.score()
    if before then points = math.min(points, before) end
    if points <= 0 then return 0 end
    ppuc.game.addScore(-points)
  end
  local name = type(source) == "table" and source.name or source
  kit.emit("penalty", points, name)
  return points
end
