-- kit.video.memory: a game of watching and repeating (0200-kit-video.lua).
--
-- The moves are the reaction game's (0230-kit-video-reaction.lua): clips that
-- want buttons. Here the game shows a sequence of moves by chance, one after
-- the other, and the player repeats it with the buttons, move by move, in
-- order; a move that wants several buttons takes them in any order. Each
-- round's sequence is longer; repeating the last one wins (the win picture).
-- A button that is not the next move's, or none for too long, is a mistake:
-- a life, and the round is shown again; with the lives gone the game ends
-- (the lose picture). Buttons while the game shows are ignored. Every move
-- repeated is worth its points; result.score is the points.
--
-- The skin (with its defaults):
--   name                      the video mode's name (required)
--   size = {640, 360}         the canvas
--   rounds = {3, 5, 7, 9}     the length of each round's sequence
--   lives = 1
--   moves                     as kit.video.reaction's (kind, want, points,
--                             chance, label, without, clips = {{image,
--                             count, fps, cue, hit, sound}}); every kind may
--                             come; a move whose buttons the machine lacks
--                             and that has no others is left out
--   speed = 1.0               the clips' speed while the game shows them
--   gap = 0.4                 seconds between two moves shown
--   answer = 4                seconds for each move of the player's
--   between = 0.6             after the first button of a move that wants
--                             several, the others have at least this long
--   replay = true             a move repeated plays its clip, faster
--   replaySpeed = 1.5
--   pause = 1.2               seconds between the show and the player's
--                             turn, and after a round
--   interludes = {}           a scene played before a round, by the round's
--                             number: {[2] = {image, count, fps, sound,
--                             scale}}: a sprite sheet's frames over the
--                             whole canvas (scale: cells smaller than it),
--                             its sound (dialogue: whole) with its first
--                             frame; no buttons meanwhile
--   seconds = 240             the engine's limit, should anything hang
--   idle, ending, hints, hintSpots, controls, colors, images, sounds, style
--                             as kit.video.reaction's; texts adds watch,
--                             yours, round
--   (started with {demo = true} the game plays itself)
--
-- Sounds: a clip's own on its hit frame, good (a move repeated), bad, win,
-- lose, round (a round repeated).

local defaults = {
  size = {640, 360}, rounds = {3, 5, 7, 9}, lives = 1,
  moves = {
    {kind = "left", want = {"left"}, points = 1, chance = 1, label = "LEFT"},
    {kind = "right", want = {"right"}, points = 1, chance = 1, label = "RIGHT"},
    {kind = "launch", want = {"launch"}, points = 1, chance = 1, label = "FIRE"},
  },
  speed = 1.0, gap = 0.4, answer = 4, between = 0.6, replay = true, replaySpeed = 1.5, pause = 1.2,
  interludes = {},
  seconds = 240, grace = 2,
  ending = {seconds = 1.6},
  texts = {watch = "WATCH", yours = "YOUR TURN", round = "ROUND", win = "WELL DONE", lose = "TOO BAD",
           late = "TOO SLOW", wrong = "WRONG"},
  colors = {back = "201810", figure = "605040", cue = "F0D060", good = "60E060", bad = "FF3030",
            hint = "F0D060", hintOff = "40302880", hintEdge = "000000C0", time = "E0C040"},
  images = {}, sounds = {},
  controls = {left = {"left"}, right = {"right"}, launch = {"launch"}, lockbar = {"lockbar"}},
  hints = false,
  style = "notice",
}

-- A move without clips shows its label for a second.
local SHAPE_CLIP = {count = 10, fps = 10, cue = 1, hit = 1}

kit.video.register("memory", defaults, function(S)
  local W, H = S.size[1], S.size[2]
  local V = kit.video

  local function actionOf(button)
    for action, buttons in pairs(S.controls) do
      for _, b in ipairs(buttons) do if b == button then return action end end
    end
    return nil
  end

  local function pick(state, last)
    local sum = 0
    for _, m in ipairs(state.moves) do
      if m ~= last then sum = sum + (m.chance or 1) end
    end
    local r = math.random() * sum
    for _, m in ipairs(state.moves) do
      if m ~= last then
        r = r - (m.chance or 1)
        if r <= 0 then return m end
      end
    end
    return state.moves[#state.moves]
  end

  -- A clip of a move, playing.
  local function playing(move, speed)
    local clips = move.clips or {}
    local clip = #clips > 0 and clips[math.random(#clips)] or SHAPE_CLIP
    local fps = (clip.fps or 12.5) * speed
    return {move = move, clip = clip, t = 0, fps = fps, length = (clip.count or 1) / fps,
            cueAt = ((clip.cue or 1) - 1) / fps, hitAt = ((clip.hit or clip.cue or 1) - 1) / fps}
  end

  local function say(state, text, good)
    state.flash = {text = text, good = good, age = 0}
  end

  -- A round: a new sequence, shown from its first move.
  local function show(state)
    if not state.sequence then
      state.sequence = {}
      local last
      for i = 1, S.rounds[state.round] do
        last = pick(state, last)
        state.sequence[i] = last
      end
    end
    state.phase, state.i, state.wait = "show", 1, S.pause
    state.clip = nil
    say(state, S.texts.watch, true)
  end

  local function yourTurn(state)
    state.phase, state.i, state.pressed = "input", 1, {}
    state.timer = S.answer
    say(state, S.texts.yours, true)
  end

  local function finish(state, won)
    state.ending = {won = won, age = 0}
    state.clip = nil
    V.sound(S, won and "win" or "lose")
  end

  local function mistake(state, why)
    state.lives = state.lives - 1
    say(state, S.texts[why], false)
    V.sound(S, "bad")
    if state.lives <= 0 then return finish(state, false) end
    show(state)          -- the same sequence again
    state.wait = S.pause + 0.6
  end

  local function repeated(state)
    local move = state.sequence[state.i]
    state.score = state.score + (move.points or 1)
    V.sound(S, "good")
    if S.replay then state.clip = playing(move, S.replaySpeed) end
    state.i, state.pressed, state.timer = state.i + 1, {}, S.answer
    state.demoAt = nil
    if state.i > #state.sequence then
      V.sound(S, "round")
      state.round = state.round + 1
      state.sequence = nil
      if state.round > #S.rounds then
        state.phase, state.wait = "won", S.pause
      else
        state.phase, state.wait = "next", S.pause
      end
    end
  end

  local function press(state, action)
    if state.phase ~= "input" then return end
    local move = state.sequence[state.i]
    local wanted = false
    for _, a in ipairs(move.want) do if a == action then wanted = true end end
    if not wanted or state.pressed[action] then return mistake(state, "wrong") end
    state.pressed[action] = true
    for _, a in ipairs(move.want) do
      if not state.pressed[a] then
        state.timer = math.max(state.timer, S.between)
        return
      end
    end
    repeated(state)
  end

  -- The demo: each wanted button a moment after the last, in order.
  local function demoStep(state, dt)
    if state.phase ~= "input" then return end
    state.demoAt = (state.demoAt or (0.5 + 0.4 * math.random())) - dt
    if state.demoAt > 0 then return end
    state.demoAt = 0.3
    for _, a in ipairs(state.sequence[state.i].want) do
      if not state.pressed[a] then return press(state, a) end
    end
  end

  video.define(S.name, {
    size = S.size,
    folder = S.folder,   -- the pictures' and sounds' folder, when not the name's
    seconds = S.seconds + (S.grace or 2),
    images = V.images(S),

    load = function(state, options)
      state.demo = options and options.demo and true or nil
      if type(S.hints) == "function" then state.hints = S.hints() else state.hints = S.hints end
      state.score, state.lives, state.round, state.t = 0, S.lives, 1, 0
      state.moves = V.usableMoves(S, false)   -- a move to repeat wants a button
      show(state)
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
        if state.flash.age > 1.2 then state.flash = nil end
      end
      if state.ending then
        state.ending.age = state.ending.age + dt
        if state.ending.age >= (S.ending.seconds or 1.6) then video.finish(state.score, {won = state.ending.won}) end
        return
      end
      local c = state.clip
      if c then
        local before = c.t
        c.t = c.t + dt
        if before < c.hitAt and c.t >= c.hitAt and c.clip.sound then V.sound(S, c.clip.sound) end
        if c.t >= c.length then state.clip = nil end
      end
      if state.phase == "show" then
        if state.clip then return end
        state.wait = state.wait - dt
        if state.wait > 0 then return end
        if state.i > #state.sequence then return yourTurn(state) end
        state.clip = playing(state.sequence[state.i], S.speed)
        state.i, state.wait = state.i + 1, S.gap
      elseif state.phase == "input" then
        if state.demo then demoStep(state, dt) end
        if state.phase ~= "input" then return end
        state.timer = state.timer - dt
        if state.timer <= 0 then mistake(state, "late") end
      elseif state.phase == "next" or state.phase == "won" then
        if state.clip then return end
        state.wait = state.wait - dt
        if state.wait > 0 then return end
        if state.phase == "won" then return finish(state, true) end
        local scene = S.interludes[state.round]
        if scene and scene.image and V.image(S, scene.image) then
          state.phase, state.flash = "interlude", nil
          state.interlude = {scene = scene, t = 0, fps = scene.fps or 12.5}
          if scene.sound then V.sound(S, scene.sound) end
          return
        end
        show(state)
        say(state, S.texts.round .. " " .. state.round, true)
      elseif state.phase == "interlude" then
        local it = state.interlude
        it.t = it.t + dt
        if it.t < (it.scene.count or 1) / it.fps then return end
        state.interlude = nil
        show(state)
        say(state, S.texts.round .. " " .. state.round, true)
      end
    end,

    draw = function(state, g)
      local ending = state.ending
      local endKey = ending and S.ending[ending.won and "win" or "lose"]
      local endImage = endKey and V.image(S, endKey)
      local c = state.clip
      local it = state.interlude
      if it then
        g.clear("000000")
        g.image(V.image(S, it.scene.image), 0, 0, {scale = it.scene.scale or 1,
                frame = math.min(it.scene.count or 1, 1 + math.floor(it.t * it.fps))})
        return
      end
      if endImage then
        g.image(endImage, 0, 0)
      elseif c and c.clip.image and V.image(S, c.clip.image) then
        g.image(V.image(S, c.clip.image), 0, 0, {frame = math.min(c.clip.count or 1, 1 + math.floor(c.t * c.fps))})
      elseif S.idle and V.image(S, S.idle.image) then
        local n = S.idle.count or 1
        local k = math.floor(state.t * (S.idle.fps or 12.5)) % math.max(1, 2 * n - 2)
        g.image(V.image(S, S.idle.image), 0, 0, {frame = 1 + (k < n and k or 2 * n - 2 - k)})
      else
        g.clear(S.colors.back)
        g.fill(W * 0.22, H * 0.35, W * 0.12, H * 0.5, S.colors.figure)
        g.fill(W * 0.66, H * 0.35, W * 0.12, H * 0.5, S.colors.figure)
        if c and c.t >= c.cueAt then
          g.fill(W * 0.36, H * 0.36, W * 0.28, H * 0.2, S.colors.cue)
          g.text(c.move.label or c.move.kind, W / 2, H * 0.38, {size = 44, align = "center", style = S.style})
        end
      end
      if ending then
        g.fill(0, H * 0.78, W, H * 0.16, "000000A0")
        g.text(ending.won and S.texts.win or S.texts.lose, W / 2, H * 0.8, {size = 40, align = "center", style = S.style})
        g.text(tostring(state.score), W / 2, H * 0.4, {size = 64, align = "center", style = S.style})
        return
      end
      if state.hints then
        local states = {}
        if state.phase == "show" and c and c.t >= c.cueAt then
          for _, a in ipairs(c.move.want) do states[a] = "lit" end
        elseif state.phase == "input" then
          for a in pairs(state.pressed) do states[a] = "done" end
        end
        V.drawHints(S, g, states, state.moves)
      end
      local f = state.flash
      if f then
        local a = math.max(0, 1 - f.age / 1.2)
        local edge = (f.good and S.colors.good or S.colors.bad) .. string.format("%02X", math.floor(a * 200))
        if not f.good then
          g.fill(0, 0, W, 6, edge)
          g.fill(0, H - 6, W, 6, edge)
          g.fill(0, 0, 6, H, edge)
          g.fill(W - 6, 0, 6, H, edge)
        end
        if f.text then g.text(f.text, W / 2, H * 0.22, {size = 36, align = "center", style = S.style}) end
      end
      -- the rounds (done, this one), the moves of this round repeated, lives, points
      for i = 1, #S.rounds do
        local color = i < state.round and S.colors.good or i == state.round and S.colors.time or S.colors.figure
        g.circle(18 + (i - 1) * 22, H - 22, 7, color, true)
      end
      if state.sequence and state.phase == "input" then
        local n = #state.sequence
        for i = 1, n do
          g.fill(W / 2 - n * 9 + (i - 1) * 18, H - 28, 12, 12, i < state.i and S.colors.good or S.colors.figure)
        end
        g.fill(W / 2 - 150, H - 10, 300 * math.max(0, state.timer) / S.answer, 4, S.colors.time)
      end
      g.text(tostring(state.score), W - 14, H - 52, {size = 36, align = "right", style = S.style})
    end,
  })
end)
