-- kit.video: a library of small games for video modes (docs/VIDEO_MODES.md),
-- which a game skins instead of writing them: its pictures, colours, sounds
-- and numbers.
--
--   local play = kit.video.gallery{name = "shooting_gallery", seconds = 20, ...}
--   local play = kit.video.crossing{name = "river_crossing", lives = 3, ...}
--   play{onEnd = function(result) ... end}   -- true when it started
--
-- Each library game defines a video mode under the skin's `name` (its
-- pictures and sounds in the game folder's scoreboard/video/<name>/, or
-- <folder>/ when the skin names one, for games that share them) and
-- returns a function that starts it, like video.start with the skin's time
-- limit and `grace` seconds more (2 unless the game says otherwise);
-- result.score is the game's points, result.won true when a game that can
-- be won was. A picture the skin does not name is
-- drawn as shapes in the skin's colours, so a skin can be colours alone.
-- Without video modes (an engine without a screen for them, the simulator)
-- the play function returns false and nothing else happens.
--
-- The games are in 02xx-kit-video-<game>.lua; each says what its skin may
-- set, with its defaults.

kit.video = kit.video or {}
local V = kit.video

-- A copy of `defaults` with the skin's values over it; tables are merged
-- key by key (colours, images, sounds), lists are taken whole.
function V.skin(defaults, skin)
  local out = {}
  for k, v in pairs(defaults) do out[k] = v end
  for k, v in pairs(skin or {}) do
    if type(v) == "table" and type(out[k]) == "table" and #v == 0 and next(v) ~= nil then
      local merged = {}
      for k2, v2 in pairs(out[k]) do merged[k2] = v2 end
      for k2, v2 in pairs(v) do merged[k2] = v2 end
      out[k] = merged
    else
      out[k] = v
    end
  end
  return out
end

-- The pictures a skin names, for the mode's `images`: {name = "file.png"} or
-- {name = {"file.png", frames = {w, h}}}.
function V.images(skin)
  local list = {}
  for _, image in pairs(skin.images or {}) do list[#list + 1] = image end
  return list
end

-- The file of a skin's picture, or nil when it has none.
function V.image(skin, key)
  local image = (skin.images or {})[key]
  if type(image) == "table" then return image[1] end
  return image
end

-- A sound of the skin, when it names one.
function V.sound(skin, key)
  local file = (skin.sounds or {})[key]
  if file and video then video.sound(file) end
end

-- The moves a skin's game can play on this machine: a move that wants a
-- button no switch is (video.hasButton, through the skin's controls) plays
-- with its `without` buttons instead (a feint: {} rather than {"lockbar"}),
-- or is left out when it has none or `noneWanted` is false (a game that
-- needs every move to want something).
function V.usableMoves(skin, noneWanted)
  local function has(action)
    for _, button in ipairs((skin.controls or {})[action] or {action}) do
      if video.hasButton(button) then return true end
    end
    return false
  end
  local out = {}
  for _, m in ipairs(skin.moves or {}) do
    local ok = true
    for _, a in ipairs(m.want or {}) do ok = ok and has(a) end
    if ok then
      out[#out + 1] = m
    elseif m.without and (#m.without > 0 or noneWanted ~= false) then
      local copy = {}
      for k, v in pairs(m) do copy[k] = v end
      copy.want = m.without
      out[#out + 1] = copy
    end
  end
  return out
end

-- The hints, for games whose moves want buttons: a button at the left, one
-- at the right, the gun left of it and, when a move wants the lockbar, a
-- button in the middle, along the canvas's top (or the skin's hintSpots).
-- `states` says for each action "lit" (wanted now) or "done" (pressed).
-- Pictures hint_<action> (two cells: off, lit) when the skin has them, else
-- shapes in colors.hint, hintOff, hintEdge and good.
function V.hintSpots(skin, moves)
  if skin.hintSpots then return skin.hintSpots end
  local W, H = skin.size[1], skin.size[2]
  local spots = {left = {W * 0.06, H * 0.11}, right = {W * 0.94, H * 0.11}, launch = {W * 0.82, H * 0.11}}
  for _, m in ipairs(moves or skin.moves or {}) do
    for _, a in ipairs(m.want or {}) do
      if a == "lockbar" then spots.lockbar = {W * 0.5, H * 0.11} end
    end
  end
  return spots
end

function V.drawHints(skin, g, states, moves)
  local H = skin.size[2]
  local c = skin.colors
  for action, spot in pairs(V.hintSpots(skin, moves)) do
    local state = states[action]
    local x, y = spot[1], spot[2]
    local image = V.image(skin, "hint_" .. action)
    if image then
      g.image(image, x, y, {anchor = "center", frame = state and 2 or 1, alpha = state == "done" and 0.5 or 1})
    else
      local color = state == "lit" and c.hint or state == "done" and c.good or c.hintOff
      local k = H / 360
      if action == "launch" then
        -- a revolver, looking left: barrel, frame, grip
        g.fill(x - 40 * k, y - 14 * k, 50 * k, 10 * k, c.hintEdge)
        g.fill(x - 38 * k, y - 12 * k, 46 * k, 6 * k, color)
        g.fill(x + 6 * k, y - 18 * k, 22 * k, 18 * k, color)
        g.fill(x + 14 * k, y, 14 * k, 26 * k, color)
      elseif action == "lockbar" then
        -- a wide bar
        g.fill(x - 34 * k, y - 12 * k, 68 * k, 24 * k, c.hintEdge)
        g.fill(x - 31 * k, y - 9 * k, 62 * k, 18 * k, color)
      else
        g.circle(x, y, 18 * k + 3, c.hintEdge, true)
        g.circle(x, y, 18 * k, color, true)
      end
    end
  end
end

-- A library game: `define(skin)` defines its video mode, `defaults` is its
-- skin before the game's.
function V.register(game, defaults, define)
  V[game] = function(skin)
    skin = V.skin(defaults, skin)
    assert(type(skin.name) == "string" and skin.name ~= "", "kit.video." .. game .. ": a skin needs a name")
    if video == nil then return function() return false end end
    define(skin)
    return function(options)
      options = options or {}
      if not video.available() or video.active() then return false end
      local start = {seconds = (options.seconds or skin.seconds) + (skin.grace or 2), onEnd = options.onEnd}
      for k, v in pairs(options) do if start[k] == nil then start[k] = v end end
      return video.start(skin.name, start)
    end
  end
end
