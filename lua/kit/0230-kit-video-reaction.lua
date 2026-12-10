-- kit.video.reaction: a reaction game (0200-kit-video.lua).
--
-- Moves come one after another, by chance or in the skin's order: each is a
-- short clip (a sprite sheet played over the whole canvas) that asks for
-- buttons. From the move's cue frame on, the player has a moment to press
-- what it wants, in any order; a feint wants nothing, and pressing during it
-- is a mistake. A button too early (before the cue, or between moves), a
-- button the move does not want, or nothing in time is a mistake too. Each
-- move done is worth its points; the moves get faster and the moment shorter
-- as the game goes on. The game ends when the time is up (the win picture)
-- or the lives are gone (the lose picture); result.score is the points.
--
-- The skin (with its defaults):
--   name                      the video mode's name (required)
--   size = {640, 360}         the canvas
--   seconds = 30, lives = 1
--   window = {0.9, 0.45}      the moment to answer in, in seconds after the
--                             cue: at the start, and after `rampMoves` moves
--   speed = {1.0, 1.35}       the clips' speed, likewise
--   rampMoves = 16
--   pause = {0.5, 1.1}        the rest between moves, seconds, by chance
--   moves = {                 the kinds, by chance (`chance`, any scale)
--     {kind = "left", want = {"left"}, points = 1, chance = 1, label = "LEFT"},
--     {kind = "right", want = {"right"}, points = 1, chance = 1, label = "RIGHT"},
--     {kind = "launch", want = {"launch"}, points = 1, chance = 1, label = "FIRE"},
--     {kind = "feint", want = {}, points = 1, chance = 0.5, label = "..."}}
--                             each with its clips: clips = {{image = key,
--                             count = frames, fps = 12.5, cue = frame,
--                             hit = frame, sound = key}, ...}, one by chance;
--                             `want` are the skin's actions (`controls`)
--                             `every = n` on a move: it comes when the last n
--                             moves had none of it (a feint now and then)
--   between = 0.6             a move that wants several buttons: after the
--                             first, the others have at least this long,
--                             even past the moment
--   hints = false             (or a function that says, at the start) show
--                             the buttons: one at the left, one at the right
--                             and the gun left of it, lit while the move
--                             wants them, green once pressed
--   hintSpots = {left = {x, y}, right = {x, y}, launch = {x, y}, lockbar = ...}
--                             their middles; by default along the canvas's
--                             top, a little in from the edges, the gun at
--                             82 % of its width, the lockbar (when a move
--                             wants it) in the middle (kit.video.drawHints)
--                             a move's `without` = {...}: what it wants when
--                             a button of `want` is not on the machine (a
--                             feint on a lockbar: without = {}); none: it is
--                             left out (kit.video.usableMoves)
--   (started with {demo = true} the game plays itself: the wanted buttons a
--   human moment after the cue, nothing on a feint, the kinds in turn, the
--   least played first; the player's buttons do nothing)
--   sequence = nil            a list of move kinds to play in this order
--                             (then by chance), for a scripted start or tests
--   idle = nil                the clip between moves, played back and forth
--   ending = {win = key, lose = key, seconds = 1.6}
--                             the pictures (keys of `images`) at the end, or
--                             scenes {image, count, fps, sound, scale}
--                             played once; loseLine, loseStyle: a line
--                             instead of the points when lost
--                             (kit.video.startEnding); texts may be
--                             {en = ..., de = ...}
--   grace = 4                 seconds past `seconds` before the engine ends
--                             the mode: the last move's moment and the end
--                             (a new move starts only while its moment fits
--                             into the time left; the time up cuts the clip)
--   texts = {win, lose, early, late, wrong}   shown in the scoreboard style
--   colors = {back, figure, cue, feint, good, bad, time, timeLow, hint, hintOff, hintEdge}
--   images = {<key> = {file, frames = {width, height}}, ...}
--                             and hint_left, hint_right, hint_launch (two
--                             cells: off, lit) for the hints
--                             sprite sheets, their cells the size of the canvas
--   sounds = {<key> = file}   the clips' `sound` (played on their hit frame),
--                             good, bad, win, lose
--   controls = {left = {"left"}, right = {"right"}, launch = {"launch"}}
--   style = "notice"          the scoreboard style of the points and texts
--   mark = function(good)     called with every right and wrong answer (a
--                             tick or a cross the game shows, kit.video.mark)
--
-- A move without clips shows its label from the cue on, in `cue` (`feint`
-- for a feint) colour: a skin of colours alone is a reaction test.

local defaults = {
  size = {640, 360}, seconds = 30, lives = 1,
  window = {0.9, 0.45}, speed = {1.0, 1.35}, rampMoves = 16, pause = {0.5, 1.1},
  moves = {
    {kind = "left", want = {"left"}, points = 1, chance = 1, label = "LEFT"},
    {kind = "right", want = {"right"}, points = 1, chance = 1, label = "RIGHT"},
    {kind = "launch", want = {"launch"}, points = 1, chance = 1, label = "FIRE"},
    {kind = "feint", want = {}, points = 1, chance = 0.5, label = "..."},
  },
  ending = {seconds = 1.6},
  grace = 4,
  between = 0.6,
  hints = false,
  texts = {win = "WELL DONE", lose = "TOO BAD", early = "TOO EARLY", late = "TOO LATE", wrong = "WRONG"},
  colors = {back = "201810", figure = "605040", cue = "F0D060", feint = "807060",
            good = "60E060", bad = "FF3030", time = "E0C040", timeLow = "FF3030",
            hint = "F0D060", hintOff = "40302880", hintEdge = "000000C0"},
  images = {}, sounds = {},
  controls = {left = {"left"}, right = {"right"}, launch = {"launch"}},
  style = "notice",
}

-- A move with no clips gets one of a second and a half, its cue a third in.
local SHAPE_CLIP = {count = 15, fps = 10, cue = 5, hit = 5}

kit.video.register("reaction", defaults, function(S)
  local W, H = S.size[1], S.size[2]
  local V = kit.video

  -- The skin's action of a button, or nil.
  local function actionOf(button)
    for action, buttons in pairs(S.controls) do
      for _, b in ipairs(buttons) do if b == button then return action end end
    end
    return nil
  end



  local function lerp(range, k) return range[1] + (range[2] - range[1]) * k end
  local function ramp(state) return math.min(1, state.done / math.max(1, S.rampMoves)) end

  local function pickMove(state)
    local kind = S.sequence and S.sequence[state.played + 1]
    for _, m in ipairs(state.moves) do if m.kind == kind then return m end end
    if state.demo then
      local least, fewest = {}, math.huge
      for _, m in ipairs(state.moves) do
        local n = state.counts[m] or 0
        if m.kind ~= state.lastKind then
          if n < fewest then least, fewest = {m}, n elseif n == fewest then least[#least + 1] = m end
        end
      end
      if #least > 0 then return least[math.random(#least)] end
    end
    -- a kind with `every = n` comes when the last n moves had none of it
    for _, m in ipairs(state.moves) do
      local last = state.lastPlayed[m.kind]
      if m.every and state.played - (last or 0) >= m.every then return m end
    end
    local sum = 0
    for _, m in ipairs(state.moves) do
      if not (m.kind == state.lastKind and #m.want == 0) then sum = sum + (m.chance or 1) end
    end
    local r = math.random() * sum
    for _, m in ipairs(state.moves) do
      if not (m.kind == state.lastKind and #m.want == 0) then
        r = r - (m.chance or 1)
        if r <= 0 then return m end
      end
    end
    return state.moves[#state.moves]
  end

  local function startMove(state)
    local m = pickMove(state)
    local clips = m.clips or {}
    local clip = #clips > 0 and clips[math.random(#clips)] or SHAPE_CLIP
    local fps = (clip.fps or 12.5) * lerp(S.speed, ramp(state))
    state.move = {kind = m, clip = clip, t = 0, fps = fps,
                  cueAt = ((clip.cue or 1) - 1) / fps, hitAt = ((clip.hit or clip.cue or 1) - 1) / fps,
                  length = (clip.count or 1) / fps,
                  window = lerp(S.window, ramp(state)), pressed = {}, needs = #m.want}
    state.move.demoDelay = math.min(state.move.window * 0.5, 0.35 + 0.3 * math.random())
    state.counts[m.kind] = (state.counts[m.kind] or 0) + 1
    state.played = state.played + 1
    state.lastKind = m.kind
    state.lastPlayed[m.kind] = state.played
  end

  local function feedback(state, good, text)
    state.flash = {good = good, text = text, age = 0}
    V.sound(S, good and "good" or "bad")
    V.mark(S, good)
  end

  local function mistake(state, why)
    state.lives = state.lives - 1
    state.move = nil
    feedback(state, false, S.texts[why])
    if state.lives <= 0 then
      state.ending = V.startEnding(S, false)
    else
      state.rest = 1.0
    end
  end

  local function success(state)
    local m = state.move
    state.score = state.score + (m.kind.points or 1)
    state.done = state.done + 1
    m.answered = true
    feedback(state, true, nil)
  end

  -- The hints: what the move wants, lit from its cue, green once pressed.
  local function drawHints(g, state, m)
    local states = {}
    if m and not m.answered and m.t >= m.cueAt then
      for _, a in ipairs(m.kind.want) do states[a] = m.pressed[a] and "done" or "lit" end
    end
    V.drawHints(S, g, states, state.moves)
  end

  -- A button of the skin's `action`: from the player, or the demo's.
  local function press(state, action)
    local m = state.move
    if not m or m.answered then
      if m and m.answered then return end   -- the clip plays out; extra presses are forgiven
      return mistake(state, "early")
    end
    if m.t < m.cueAt then return mistake(state, "early") end
    local wanted = false
    for _, a in ipairs(m.kind.want) do if a == action then wanted = true end end
    if not wanted or m.pressed[action] then return mistake(state, "wrong") end
    m.pressed[action] = true
    m.needs = m.needs - 1
    if m.needs == 0 then
      success(state)
    else
      -- the next button may come a little later, even past the moment
      m.deadline = math.max(m.cueAt + m.window, m.t + S.between)
    end
  end

  -- The demo plays by itself: each wanted button a human moment after the
  -- cue, one after the other, nothing on a feint; and it picks the kind
  -- played least so far, so that a short demo shows them all.
  local function demoStep(state, m)
    if m.answered or m.t < m.cueAt then return end
    local k = 0
    for _, action in ipairs(m.kind.want) do
      if not m.pressed[action] then
        if m.t >= m.cueAt + m.demoDelay + k * 0.3 then press(state, action) end
        return
      end
      k = k + 1
    end
  end

  video.define(S.name, {
    size = S.size,
    folder = S.folder,   -- the pictures' and sounds' folder, when not the name's
    seconds = S.seconds + (S.grace or 2),
    images = V.images(S),

    load = function(state, options)
      state.score, state.done, state.played = 0, 0, 0
      state.lastPlayed, state.counts = {}, {}
      state.moves = V.usableMoves(S)
      state.demo = options and options.demo and true or nil
      if type(S.hints) == "function" then state.hints = S.hints() else state.hints = S.hints end
      state.lives = S.lives
      state.left = S.seconds
      state.t = 0
      state.rest = lerp(S.pause, math.random())
    end,

    button = function(state, name, down)
      if not down or state.ending or state.demo then return end
      local action = actionOf(name)
      if action then press(state, action) end
    end,

    update = function(state, dt)
      state.t = state.t + dt
      if state.flash then
        state.flash.age = state.flash.age + dt
        if state.flash.age > 0.7 then state.flash = nil end
      end
      if state.ending then
        V.tickEnding(S, state.ending, dt)
        if state.ending.age >= V.endingSeconds(S, state.ending.won) then video.finish(state.score, {won = state.ending.won}) end
        return
      end
      state.left = math.max(0, state.left - dt)
      local m = state.move
      if m then
        local before = m.t
        m.t = m.t + dt
        if state.demo then
          demoStep(state, m)
          if not state.move then return end
        end
        if before < m.hitAt and m.t >= m.hitAt and m.clip.sound then V.sound(S, m.clip.sound) end
        if not m.answered and m.t >= (m.deadline or m.cueAt + m.window) then
          if m.needs > 0 then return mistake(state, "late") end
          success(state)   -- a feint let pass
        end
        if m.answered and (m.t >= m.length or state.left <= 0) then
          state.move = nil
          state.rest = lerp(S.pause, math.random()) * lerp({1, 0.6}, ramp(state))
        end
        return
      end
      state.rest = (state.rest or 0) - dt
      if state.left <= 0 then
        state.ending = V.startEnding(S, true)
      elseif state.rest <= 0 and state.left > lerp(S.window, ramp(state)) + 1 then
        startMove(state)
      end
    end,

    draw = function(state, g)
      local m = state.move
      local ending = state.ending
      if ending and V.drawEndingPicture(S, g, ending) then
        -- the end's picture or scene
      elseif m and m.clip.image and V.image(S, m.clip.image) then
        local frame = math.min(m.clip.count or 1, 1 + math.floor(m.t * m.fps))
        g.image(V.image(S, m.clip.image), 0, 0, {frame = frame})
      elseif S.idle and V.image(S, S.idle.image) then
        local n = S.idle.count or 1
        local k = math.floor(state.t * (S.idle.fps or 12.5)) % math.max(1, 2 * n - 2)
        g.image(V.image(S, S.idle.image), 0, 0, {frame = 1 + (k < n and k or 2 * n - 2 - k)})
      else
        -- shapes: two figures facing each other, the move's label on the cue
        g.clear(S.colors.back)
        g.fill(W * 0.22, H * 0.35, W * 0.12, H * 0.5, S.colors.figure)
        g.circle(W * 0.28, H * 0.26, H * 0.08, S.colors.figure, true)
        g.fill(W * 0.66, H * 0.35, W * 0.12, H * 0.5, S.colors.figure)
        g.circle(W * 0.72, H * 0.26, H * 0.08, S.colors.figure, true)
        if m and m.t >= m.cueAt and not m.answered then
          g.fill(W * 0.36, H * 0.36, W * 0.28, H * 0.2, #m.kind.want == 0 and S.colors.feint or S.colors.cue)
          g.text(m.kind.label or m.kind.kind, W / 2, H * 0.38, {size = 44, align = "center", style = S.style})
        end
      end
      if ending and ending.age >= 0 then   -- in its pause the game stays on screen
        V.drawEndingText(S, g, ending, state.score)
        return
      end
      local f = state.flash
      if f then
        local a = math.max(0, 1 - f.age / 0.7)
        local edge = f.good and S.colors.good or S.colors.bad
        local alpha = string.format("%02X", math.floor(a * 200))
        g.fill(0, 0, W, 6, edge .. alpha)
        g.fill(0, H - 6, W, 6, edge .. alpha)
        g.fill(0, 0, 6, H, edge .. alpha)
        g.fill(W - 6, 0, 6, H, edge .. alpha)
        if f.text then g.text(f.text, W / 2, H * 0.22, {size = 36, align = "center", style = S.style}) end
      end
      if state.hints then drawHints(g, state, m) end
      -- lives, time, points
      for i = 1, S.lives do
        g.circle(18 + (i - 1) * 22, H - 22, 7, i <= state.lives and S.colors.good or S.colors.figure, true)
      end
      g.fill(W / 2 - 150, H - 26, 300, 8, "00000080")
      g.fill(W / 2 - 150, H - 26, 300 * state.left / S.seconds, 8,
             state.left < 5 and S.colors.timeLow or S.colors.time)
      g.text(tostring(state.score), W - 14, H - 52, {size = 36, align = "right", style = S.style})
    end,
  })
end)
