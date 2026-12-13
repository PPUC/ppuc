-- kit.video.gallery: a shooting gallery (0200-kit-video.lua).
--
-- Targets slide by on shelves, the sight sways up and down by itself, the
-- buttons "left" and "right" move it, "launch" fires (the skin's `controls`). A number
-- of shots in a number of seconds; each target kind is worth its points. The
-- game ends when the shots or the time are gone; result.score is the points.
--
-- The skin (with its defaults):
--   name                      the video mode's name (required)
--   size = {640, 360}         the canvas
--   seconds = 20, shots = 6
--   shelves = {110, 190, 270} the top of each shelf, from the canvas's top
--   sway = {175, 115, 2.1}    the sight's middle, its swing and its speed
--   sightSpeed = 260          px/s while "left" or "right" is held
--   targets = {               the kinds, by chance; speeds px/s, the middle
--     {kind = "bottle", points = 1, chance = 0.75, speed = {115, 165}, radius = 16, height = 64},
--     {kind = "hat", points = 3, chance = 0.25, speed = {170, 170}, radius = 18, height = 32}},
--   perShelf = 4              targets on each shelf
--   colors = {wall, shelf, counter, sight, flash, bullet, spent, time, timeLow}
--                             and one per target kind: {bottle = "...", hat = "..."}
--   images = {backdrop, sight, flash = {file, frames}, <kind> = {file, frames}}
--                             a target's sheet: frame 1 whole, then its hit frames
--   sounds = {shot, empty, hit_<kind>}
--   controls = {left = {"left"}, right = {"right"}, fire = {"launch"}}
--   style = "notice"          the scoreboard style of the points
--   (started with {demo = true} the game plays itself: it swings the sight
--   after a target, a hat first, and fires when the swaying sight is on it)

local defaults = {
  size = {640, 360}, seconds = 20, shots = 6,
  shelves = {110, 190, 270}, sway = {175, 115, 2.1}, sightSpeed = 260,
  targets = {
    {kind = "bottle", points = 1, chance = 0.75, speed = {115, 165}, radius = 16, height = 64},
    {kind = "hat", points = 3, chance = 0.25, speed = {170, 170}, radius = 18, height = 32},
  },
  perShelf = 4,
  colors = {wall = "5A3A20", shelf = "8A5A30", counter = "2A1A10", sight = "FF3030", flash = "FFE060",
            bullet = "D8C070", spent = "3A2818", time = "E0C040", timeLow = "FF3030",
            bottle = "3A8A40", hat = "302018"},
  images = {}, sounds = {},
  controls = {left = {"left"}, right = {"right"}, fire = {"launch"}},
  style = "notice",
}

kit.video.register("gallery", defaults, function(S)
  local W, H = S.size[1], S.size[2]
  local V = kit.video

  local function is(action, name)
    for _, button in ipairs(S.controls[action] or {}) do if button == name then return true end end
    return false
  end
  local function held(action)
    for _, button in ipairs(S.controls[action] or {}) do if video.held(button) then return true end end
    return false
  end

  local function pick()
    local r, sum = math.random(), 0
    for _, t in ipairs(S.targets) do
      sum = sum + t.chance
      if r <= sum then return t end
    end
    return S.targets[#S.targets]
  end

  local function spawn(shelf, x)
    local kind = pick()
    local dir = shelf % 2 == 0 and -1 or 1
    return {shelf = shelf, x = x, kind = kind,
            y = S.shelves[shelf] - kind.height / 2, r = kind.radius,
            vx = dir * (kind.speed[1] + (kind.speed[2] - kind.speed[1]) * (shelf - 1) / math.max(1, #S.shelves - 1))}
  end

  local function drawTarget(g, kind, x, y, frame, opts)
    local image = V.image(S, kind.kind)
    if image then
      opts = opts or {}
      opts.anchor, opts.frame = "bottom", frame
      g.image(image, x, y, opts)
      return
    end
    if frame > 1 then return end   -- shapes: a hit target is simply gone
    local color = S.colors[kind.kind] or "C0C0C0"
    g.circle(x, y - kind.height / 2, kind.radius, color, true)
  end

  local function fire(state)
    if state.shots <= 0 then V.sound(S, "empty"); return end
    state.shots = state.shots - 1
    state.fired = 0
    local sy = state.y or H / 2
    local hit
    for i, t in ipairs(state.targets) do
      if (t.x - state.x) ^ 2 + (t.y - sy) ^ 2 <= (t.r + 4) ^ 2 then
        hit = t
        state.score = state.score + t.kind.points
        state.bursts[#state.bursts + 1] = {x = t.x, y = S.shelves[t.shelf], kind = t.kind, age = 0, vx = t.vx}
        state.targets[i] = spawn(t.shelf, t.vx > 0 and -30 or W + 30)
        break
      end
    end
    V.sound(S, hit and ("hit_" .. hit.kind.kind) or "shot")
    if state.shots == 0 then state.doneIn = 0.8 end
  end

  -- The demo: picks a target on the canvas (a hat first, worth more, else
  -- the nearest), swings the sight after it and fires when the swaying
  -- sight is on it; a moment between shots.
  local function demoStep(state, dt)
    state.wait = math.max(0, (state.wait or 1.0) - dt)
    if state.doneIn or state.shots <= 0 then state.steer = 0 return end
    local t = state.target
    local still = false
    for _, c in ipairs(state.targets) do still = still or c == t end
    if not still or t.x < 30 or t.x > W - 30 then
      t = nil
      for _, c in ipairs(state.targets) do
        if c.x > 60 and c.x < W - 60 then
          local better = not t or (c.kind.points > t.kind.points) or
                         (c.kind.points == t.kind.points and math.abs(c.x - state.x) < math.abs(t.x - state.x))
          if better then t = c end
        end
      end
      state.target = t
    end
    if not t then state.steer = 0 return end
    local dx = t.x - state.x
    state.steer = math.abs(dx) < 2 and 0 or (dx > 0 and 1 or -1)
    local sy = state.y or H / 2
    if state.wait <= 0 and (t.x - state.x) ^ 2 + (t.y - sy) ^ 2 <= (t.r + 2) ^ 2 then
      fire(state)
      state.wait, state.target = 1.2 + math.random(), nil
    end
  end

  video.define(S.name, {
    size = S.size,
    folder = S.folder,   -- the pictures' and sounds' folder, when not the name's
    seconds = S.seconds + (S.grace or 2),
    images = V.images(S),

    load = function(state, options)
      state.demo = options.demo and true or nil
      state.score = 0
      state.shots = options.shots or S.shots
      state.left = S.seconds
      state.x, state.t = W / 2, 0
      state.bursts = {}
      state.targets = {}
      for shelf = 1, #S.shelves do
        for k = 0, S.perShelf - 1 do
          state.targets[#state.targets + 1] = spawn(shelf, 40 + k * W / S.perShelf + shelf * 30)
        end
      end
    end,

    button = function(state, name, down)
      if not down or state.demo or not is("fire", name) then return end
      fire(state)
    end,

    update = function(state, dt)
      state.t = state.t + dt
      state.left = math.max(0, state.left - dt)
      if state.left <= 0 and not state.doneIn then state.doneIn = 0.3 end
      if state.demo then demoStep(state, dt) end
      if held("left") or state.steer == -1 then state.x = state.x - S.sightSpeed * dt end
      if held("right") or state.steer == 1 then state.x = state.x + S.sightSpeed * dt end
      state.x = math.max(20, math.min(W - 20, state.x))
      state.y = S.sway[1] + S.sway[2] * math.sin(state.t * S.sway[3])
      for _, t in ipairs(state.targets) do
        t.x = t.x + t.vx * dt
        if t.vx > 0 and t.x > W + 40 then t.x = -40 end
        if t.vx < 0 and t.x < -40 then t.x = W + 40 end
      end
      for i = #state.bursts, 1, -1 do
        local b = state.bursts[i]
        b.age = b.age + dt
        if b.age > 0.5 then table.remove(state.bursts, i) end
      end
      if state.fired then
        state.fired = state.fired + dt
        if state.fired > 0.16 then state.fired = nil end
      end
      if state.doneIn then
        state.doneIn = state.doneIn - dt
        if state.doneIn <= 0 then video.finish(state.score) end
      end
    end,

    draw = function(state, g)
      local backdrop = V.image(S, "backdrop")
      if backdrop then
        g.image(backdrop, 0, 0)
      else
        g.clear(S.colors.counter)
        g.fill(0, 30, W, H - 80, S.colors.wall)
        for _, y in ipairs(S.shelves) do g.fill(0, y, W, 8, S.colors.shelf) end
      end
      for _, t in ipairs(state.targets) do
        drawTarget(g, t.kind, t.x, S.shelves[t.shelf], 1, {flip = t.vx < 0})
      end
      for _, b in ipairs(state.bursts) do
        local sheet = (S.images or {})[b.kind.kind]
        local frames = type(sheet) == "table" and sheet.hitFrames or 3
        if b.kind.kind == "hat" then
          -- a hat flies off, up and away
          drawTarget(g, b.kind, b.x + b.vx * b.age * 0.5, b.y - 260 * b.age + 300 * b.age * b.age,
                     b.age < 0.15 and 2 or 3, {rotation = b.age * 540, alpha = math.max(0, 1 - b.age * 1.6)})
        else
          drawTarget(g, b.kind, b.x, b.y, 2 + math.min(frames - 1, math.floor(b.age / 0.12)))
        end
        if not V.image(S, b.kind.kind) and b.age < 0.3 then
          g.circle(b.x, b.y - b.kind.height / 2, 10 + b.age * 60, S.colors.flash, false)
        end
      end
      local sy = state.y or H / 2
      if state.fired then
        local flash = V.image(S, "flash")
        g.blend("add")
        if flash then
          g.image(flash, state.x, sy, {anchor = "center", frame = 1 + math.min(3, math.floor(state.fired / 0.04)),
                                       scale = 1.4})
        else
          g.circle(state.x, sy, 14 + state.fired * 120, S.colors.flash, true)
        end
        g.blend("normal")
      end
      local sight = V.image(S, "sight")
      if sight then
        g.image(sight, state.x, sy, {anchor = "center"})
      else
        for d = 0, 2 do g.circle(state.x, sy, 17 + d, S.colors.sight) end
        g.fill(state.x - 28, sy - 1.5, 20, 3, S.colors.sight)
        g.fill(state.x + 8, sy - 1.5, 20, 3, S.colors.sight)
        g.fill(state.x - 1.5, sy - 28, 3, 20, S.colors.sight)
        g.fill(state.x - 1.5, sy + 8, 3, 20, S.colors.sight)
      end
      -- the shots left, the time, the points
      for i = 1, S.shots do
        g.fill(14 + (i - 1) * 16, H - 42, 8, 26, i <= state.shots and S.colors.bullet or S.colors.spent)
      end
      g.fill(W / 2 - 150, H - 30, 300, 8, S.colors.spent)
      g.fill(W / 2 - 150, H - 30, 300 * state.left / S.seconds, 8,
             state.left < 5 and S.colors.timeLow or S.colors.time)
      g.text(tostring(state.score), W - 14, H - 48, {size = 36, align = "right", style = S.style})
    end,
  })
end)
