-- kit.video: a library of small games for video modes (docs/VIDEO_MODES.md),
-- which a game skins instead of writing them: its pictures, colours, sounds
-- and numbers.
--
--   local play = kit.video.gallery{name = "shooting_gallery", seconds = 20, ...}
--   local play = kit.video.crossing{name = "river_crossing", lives = 3, ...}
--   play{onEnd = function(result) ... end}   -- true when it started
--
-- Each library game defines a video mode under the skin's `name` (its
-- pictures and sounds in the game folder's scoreboard/video/<name>/) and
-- returns a function that starts it, like video.start with the skin's time
-- limit and `grace` seconds more (2 unless the game says otherwise);
-- result.score is the game's points. A picture the skin does not name is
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
