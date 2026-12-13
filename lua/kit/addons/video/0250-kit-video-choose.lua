-- kit.video.choose: a choice before a video mode (0200-kit-video.lua).
--
-- Shows the choices side by side; the "left" and "right" buttons move the
-- choice, "pick" takes it, and when the time is up the one chosen then is
-- taken. The chosen game starts at once with the same options (its onEnd,
-- a demo), so for the rule the choice and the game are one mode: its
-- result is the game's. Stopped or tilted before a choice, onEnd gets that.
--
--   local play = kit.video.choose{name = "duel_choice", choices = {
--     {label = "REACTION", image = "reaction", play = playReaction},
--     {label = "MEMORY", image = "memory", play = playMemory}}}
--   play{onEnd = function(result) ... end}
--
-- The skin (with its defaults):
--   name                      the video mode's name (required)
--   size = {640, 360}
--   choices                   {label (text, or a function giving it),
--                             image (a key of images, the choice's picture),
--                             play (a library game's play function)}
--   default = 1               the choice at first
--   seconds = 8               the time to choose
--   title = "CHOOSE"          (text, or a function giving it)
--   backdrop = nil            a key of images behind it all
--   controls = {left = {"left"}, right = {"right"}, pick = {"launch", "lockbar"}}
--                             (the lockbar takes it too: closer to the hands
--                             than the launch button, where there is one)
--   colors = {back, dim (over the backdrop), panel, chosen, time}
--   images, sounds = {move, pick}, style = "notice"
--   (started with {demo = true} it takes the default after a moment, or
--   options.choice, an index)
--
-- Event "video.choose" {name, open}: open = true when the choice is shown,
-- false once one is taken or the choice ends without one (a game lights the
-- buttons that take it, e.g. a lockbar lamp).

local defaults = {
  size = {640, 360}, choices = {}, default = 1, seconds = 8, title = "CHOOSE",
  controls = {left = {"left"}, right = {"right"}, pick = {"launch", "lockbar"}},
  colors = {back = "201810", dim = "00000099", panel = "00000090", chosen = "F0D060", time = "E0C040"},
  images = {}, sounds = {}, style = "notice",
}

kit.video.register("choose", defaults, function(S)
  local W, H = S.size[1], S.size[2]
  local V = kit.video

  local function actionOf(button)
    for action, buttons in pairs(S.controls) do
      for _, b in ipairs(buttons) do if b == button then return action end end
    end
    return nil
  end
  local function text(t) if type(t) == "function" then return t() end return t end

  local function closed(state)
    if state.open then
      state.open = nil
      if kit.emit then kit.emit("video.choose", {name = S.name, open = false}) end
    end
  end

  local function pick(state)
    if state.picked then return end
    state.picked = S.choices[state.choice]
    closed(state)
    V.sound(S, "pick")
    video.finish(0)
  end

  video.define(S.name, {
    size = S.size,
    folder = S.folder,   -- the pictures' and sounds' folder, when not the name's
    images = V.images(S),
    seconds = S.seconds + (S.grace or 2),

    load = function(state, options)
      state.choice = math.max(1, math.min(#S.choices, options.choice or S.default))
      state.left, state.t, state.demo = S.seconds, 0, options.demo and true or nil
      -- The chosen game follows with the same options: the rule's onEnd is
      -- the game's.
      local onEnd = options.onEnd
      state.open = true
      if kit.emit then kit.emit("video.choose", {name = S.name, open = true}) end
      options.onEnd = function(result)
        closed(state)
        local chosen = state.picked
        if result.reason == "finished" and chosen and chosen.play then
          local follow = {onEnd = onEnd, demo = options.demo}
          if chosen.play(follow) then return end
        end
        if onEnd then onEnd(result) end
      end
    end,

    button = function(state, name, down)
      if not down or state.demo or state.picked then return end
      local action = actionOf(name)
      if action == "left" and state.choice > 1 then
        state.choice = state.choice - 1
        V.sound(S, "move")
      elseif action == "right" and state.choice < #S.choices then
        state.choice = state.choice + 1
        V.sound(S, "move")
      elseif action == "pick" then
        pick(state)
      end
    end,

    update = function(state, dt)
      state.t = state.t + dt
      state.left = state.left - dt
      if state.demo and state.t > 1.5 then pick(state) end
      if state.left <= 0 then pick(state) end
    end,

    draw = function(state, g)
      local backdrop = S.backdrop and V.image(S, S.backdrop)
      if backdrop then
        g.image(backdrop, 0, 0)
        g.fill(0, 0, W, H, S.colors.dim)   -- quieter behind the choices
      else
        g.clear(S.colors.back)
      end
      g.text(text(S.title), W / 2, H * 0.06, {size = 40, align = "center", style = S.style})
      local n = #S.choices
      local pw = W * 0.8 / math.max(1, n)
      local ph = pw * H / W
      for i, c in ipairs(S.choices) do
        local x = W * 0.1 + (i - 1) * pw + pw * 0.05
        local y = H * 0.24
        local w = pw * 0.9
        local h = ph * 0.9
        if i == state.choice then g.fill(x - 6, y - 6, w + 12, h + 12, S.colors.chosen) end
        g.fill(x, y, w, h, S.colors.panel)
        local image = c.image and V.image(S, c.image)
        if image then g.image(image, x, y, {scale = w / W}) end
        g.text(text(c.label), x + w / 2, y + h + 14, {size = 30, align = "center", style = S.style})
      end
      g.fill(W / 2 - 150, H - 26, 300 * math.max(0, state.left) / S.seconds, 8, S.colors.time)
    end,
  })
end)
