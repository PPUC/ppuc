-- kit.video: a library of small games for video modes (docs/VIDEO_MODES.md),
-- which a game skins instead of writing them: its pictures, colours, sounds
-- and numbers. It is a kit add-on (addon.yaml beside this file), not part
-- of the kit itself: copied into a game as <game>/addons/video/, and named
-- in its game.yaml,
--
--   kit: true
--   kitAddons: [video]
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
-- The games are in this folder's 02xx-kit-video-<game>.lua; each says what
-- its skin may set, with its defaults.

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

-- A right or a wrong answer, for a skin with `mark = function(good) end`:
-- the game shows its own sign for it (a tick, a cross on the scoreboard,
-- kit.scoreboard.callout{image = ...}) beside the skin's good and bad sounds.
-- The sign is decoration: one that fails (a ppuc too old for picture
-- callouts) is said once, and the game plays on without it.
function V.mark(skin, good)
  if type(skin.mark) ~= "function" or skin.markFailed then return end
  local ok, err = pcall(skin.mark, good)
  if not ok then
    skin.markFailed = true
    print("[kit] video " .. tostring(skin.name) .. ": its mark failed, the game goes on without: " .. tostring(err))
  end
end

-- Which of the skin's actions a button is (controls = {action = {buttons}}),
-- and whether an action's button is held.
function V.action(skin, button)
  for action, buttons in pairs(skin.controls or {}) do
    for _, b in ipairs(buttons) do if b == button then return action end end
  end
  return nil
end
function V.held(skin, action)
  for _, button in ipairs((skin.controls or {})[action] or {}) do
    if video.held(button) then return true end
  end
  return false
end

-- The games' bottom line: lives left (left), the time (middle), the points
-- (right), in colors.life, time, timeLow, hud.
function V.hud(skin, g, state)
  local W, H = skin.size[1], skin.size[2]
  local c = skin.colors
  g.fill(0, H - 30, W, 30, c.hud or "00000080")
  for i = 1, (skin.lives or 0) do
    g.circle(16 + (i - 1) * 20, H - 15, 6, i <= (state.lives or 0) and (c.life or "E8C080") or "00000060", true)
  end
  if skin.seconds and state.left then
    g.fill(W / 2 - 140, H - 19, 280, 8, "00000060")
    g.fill(W / 2 - 140, H - 19, 280 * math.max(0, state.left) / skin.seconds, 8,
           state.left < 5 and (c.timeLow or "FF3030") or (c.time or "E0C040"))
  end
  g.text(tostring(state.score or 0), W - 10, H - 30, {size = 26, align = "right", style = skin.style})
end

-- A skin's text: a string, {en = ..., de = ...} (kit.t) or a function.
function V.text(value)
  if type(value) == "function" then return value() end
  if type(value) == "table" then return kit.t(value) end
  return value
end

-- The end of a game (reaction, memory): skin.ending = {win = key or scene,
-- lose = key or scene, seconds = 1.6, loseLine = text, loseStyle = style}.
-- A key is a picture of `images`, shown `seconds`; a scene is {image, count,
-- fps, sound, scale}: a sprite sheet played once with its sound, the end as
-- long as it is. loseLine (a text, see V.text): shown in loseStyle instead
-- of the points when lost (what the loss costs). pause = seconds: a lost
-- game's last picture stays that long before its end begins (the bad
-- sound and the game's mark heard and seen first, not over the scene).
local function endScene(skin, won)
  local e = (skin.ending or {})[won and "win" or "lose"]
  return type(e) == "table" and e or nil
end
local function beginEnding(skin, won)
  local scene = endScene(skin, won)
  if scene and scene.sound then V.sound(skin, scene.sound) else V.sound(skin, won and "win" or "lose") end
end
function V.startEnding(skin, won)
  local pause = not won and (skin.ending or {}).pause or 0
  if pause <= 0 then beginEnding(skin, won) end
  return {won = won, age = -pause}
end
-- The end's clock: its picture and sound begin when its pause is over.
function V.tickEnding(skin, ending, dt)
  local before = ending.age
  ending.age = ending.age + dt
  if before < 0 and ending.age >= 0 then beginEnding(skin, ending.won) end
end
function V.endingSeconds(skin, won)
  local scene = endScene(skin, won)
  if scene then return (scene.count or 1) / (scene.fps or 12.5) end
  return (skin.ending or {}).seconds or 1.6
end
-- Draws the end's picture or scene frame; false when the skin has neither.
function V.drawEndingPicture(skin, g, ending)
  if ending.age < 0 then return false end   -- its pause: the game's picture stays
  local scene = endScene(skin, ending.won)
  if scene and V.image(skin, scene.image) then
    g.clear("000000")
    g.image(V.image(skin, scene.image), 0, 0, {scale = scene.scale or 1,
            frame = math.min(scene.count or 1, 1 + math.floor(ending.age * (scene.fps or 12.5)))})
    return true
  end
  local key = (skin.ending or {})[ending.won and "win" or "lose"]
  local image = type(key) == "string" and V.image(skin, key)
  if image then g.image(image, 0, 0) return true end
  return false
end
-- The end's band and the points (or the loss's line).
function V.drawEndingText(skin, g, ending, score)
  if ending.age < 0 then return end
  local W, H = skin.size[1], skin.size[2]
  local e = skin.ending or {}
  g.fill(0, H * 0.78, W, H * 0.16, "000000A0")
  g.text(V.text(ending.won and skin.texts.win or skin.texts.lose), W / 2, H * 0.8,
         {size = 40, align = "center", style = skin.style})
  if not ending.won and e.loseLine then
    g.text(V.text(e.loseLine), W / 2, H * 0.4, {size = 64, align = "center", style = e.loseStyle or skin.style})
  else
    g.text(tostring(score), W / 2, H * 0.4, {size = 64, align = "center", style = skin.style})
  end
end

-- The games' end: a band with the skin's texts.win or texts.lose, the points
-- above it.
function V.drawEnd(skin, g, won, score)
  local W, H = skin.size[1], skin.size[2]
  g.fill(0, H * 0.4, W, H * 0.2, "000000B0")
  g.text(V.text((skin.texts or {})[won and "win" or "lose"]) or (won and "WELL DONE" or "TOO BAD"), W / 2, H * 0.41,
         {size = 36, align = "center", style = skin.style})
  g.text(tostring(score or 0), W / 2, H * 0.27, {size = 48, align = "center", style = skin.style})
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
      else   -- a round button: the flipper buttons, the lockbar's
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
    -- time enough for the longest end, its pause and a second
    local e = skin.ending or {}
    skin.grace = math.max(skin.grace or 2, math.max(V.endingSeconds(skin, true), V.endingSeconds(skin, false))
                          + (e.pause or 0) + 1)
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
