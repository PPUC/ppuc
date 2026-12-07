-- kit.video.bricks: a ball against a wall of bricks (0200-kit-video.lua).
--
-- A wall of the skin's bricks (bottles, crates, sacks) stands at the top;
-- "left" and "right" (held) move the paddle (a wagon) along the bottom,
-- "serve" sends the ball up from it. The ball bounces off the walls and the
-- paddle - where it meets the paddle sets its angle - and breaks the bricks
-- it hits; a brick with more hits takes them. The ball gets faster with
-- every few bricks. Each brick is worth its points; the wall cleared wins,
-- the ball lost costs a life, the lives gone or the time end it.
--
-- The skin (with its defaults):
--   name                      the video mode's name (required)
--   size = {640, 360}
--   seconds = 90, lives = 3
--   wall = {"BBBBBBBBBB", "CCCCCCCCCC", "SSSSSSSSSS", "SSSSSSSSSS"}
--                             rows of brick letters, " " for none
--   bricks = {B = {hits = 1, points = 3, color = "3A8A40", image = key},
--             C = {hits = 2, points = 2, color = "9A6A30"},
--             S = {hits = 1, points = 1, color = "C8B080"}}
--   paddle = {width = 70, height = 14, speed = 340}
--   ball = {radius = 5, speed = {220, 380}}   at first and at the fastest
--   faster = 6                bricks broken for each step faster (of 10)
--   controls = {left = {"left"}, right = {"right"}, serve = {"launch"}}
--   colors = {back, wall, paddle, wheel, ball, hud, life, time, timeLow}
--   images = {backdrop, paddle, ball, <brick image keys>}
--   sounds = {bounce, brick, crack, lost, win, lose}
--   texts = {win, lose}, style = "notice"
--   (started with {demo = true} the game plays itself)

local defaults = {
  grace = 4,   -- seconds past the time for the end's picture, before the engine's limit
  size = {640, 360}, seconds = 90, lives = 3,
  wall = {"BBBBBBBBBB", "CCCCCCCCCC", "SSSSSSSSSS", "SSSSSSSSSS"},
  bricks = {
    B = {hits = 1, points = 3, color = "3A8A40"},
    C = {hits = 2, points = 2, color = "9A6A30"},
    S = {hits = 1, points = 1, color = "C8B080"},
  },
  paddle = {width = 70, height = 14, speed = 340},
  ball = {radius = 5, speed = {220, 380}},
  faster = 6,
  controls = {left = {"left"}, right = {"right"}, serve = {"launch"}},
  colors = {back = "3A2414", wall = "5A3A20", paddle = "8A5A2A", wheel = "2A1A0A", ball = "E8E0D0",
            hud = "00000080", life = "E8C080", time = "E0C040", timeLow = "FF3030"},
  images = {}, sounds = {},
  texts = {win = "ALL BROKEN", lose = "OUT OF BALLS"},
  style = "notice",
}

kit.video.register("bricks", defaults, function(S)
  local W, H = S.size[1], S.size[2]
  local V = kit.video
  local P = S.paddle
  local PADDLE_Y = H - 52
  local TOP = 30
  local cols = 0
  for _, row in ipairs(S.wall) do cols = math.max(cols, #row) end
  local BW = math.floor((W - 40) / math.max(1, cols))
  local BH = 18

  local function build(state)
    state.bricks = {}
    for r, row in ipairs(S.wall) do
      for c = 1, #row do
        local letter = row:sub(c, c)
        local kind = S.bricks[letter]
        if kind then
          state.bricks[#state.bricks + 1] = {x = 20 + (c - 1) * BW, y = TOP + (r - 1) * BH, kind = kind,
                                             hits = kind.hits or 1}
        end
      end
    end
  end

  local function speed(state)
    local k = math.min(1, math.floor(state.broken / S.faster) / 10)
    return S.ball.speed[1] + (S.ball.speed[2] - S.ball.speed[1]) * k
  end

  local function serve(state)
    if not state.waiting or state.ending then return end
    state.waiting = false
    local a = -math.pi / 2 + (math.random() - 0.5) * 0.8
    local v = speed(state)
    state.vx, state.vy = math.cos(a) * v, math.sin(a) * v
  end

  local function lost(state)
    state.lives = state.lives - 1
    V.sound(S, "lost")
    if state.lives <= 0 then
      state.ending = {won = false, age = 0}
      V.sound(S, "lose")
    else
      state.waiting = true
      state.serveIn = 1.0
    end
  end

  local function setSpeed(state)
    local v = speed(state)
    local now = math.sqrt(state.vx ^ 2 + state.vy ^ 2)
    if now > 0 then state.vx, state.vy = state.vx * v / now, state.vy * v / now end
  end

  -- The demo: keeps the paddle under where the ball will come down, a
  -- little off its middle for an angle; serves after a moment.
  local function demoTarget(state)
    if state.waiting then return W / 2 end
    if state.vy < 0 then return state.bx end
    -- the ball's x where it reaches the paddle, folded off the side walls
    local t = (PADDLE_Y - state.by) / state.vy
    local x = state.bx + state.vx * t
    local span = W - 2 * S.ball.radius
    x = (x - S.ball.radius) % (2 * span)
    if x > span then x = 2 * span - x end
    return x + S.ball.radius + (state.aim or 0)
  end

  video.define(S.name, {
    size = S.size,
    folder = S.folder,   -- the pictures' and sounds' folder, when not the name's
    seconds = S.seconds + (S.grace or 2),
    images = V.images(S),

    load = function(state, options)
      state.demo = options.demo and true or nil
      state.score, state.lives, state.left, state.broken = 0, S.lives, S.seconds, 0
      state.px = W / 2
      state.waiting, state.vx, state.vy = true, 0, 0
      build(state)
    end,

    button = function(state, name, down)
      if not down or state.demo then return end
      if V.action(S, name) == "serve" then serve(state) end
    end,

    update = function(state, dt)
      if state.ending then
        state.ending.age = state.ending.age + dt
        if state.ending.age > 2 then video.finish(state.score, {won = state.ending.won}) end
        return
      end
      state.left = state.left - dt
      if state.left <= 0 then
        state.ending = {won = false, age = 0}
        V.sound(S, "lose")
        return
      end
      -- the paddle
      if state.demo then
        local goal = demoTarget(state)
        local d = goal - state.px
        if math.abs(d) > 4 then state.px = state.px + (d > 0 and 1 or -1) * P.speed * dt end
        if state.waiting then
          state.serveIn = (state.serveIn or 1.0) - dt
          if state.serveIn <= 0 then serve(state) end
        end
      else
        if V.held(S, "left") then state.px = state.px - P.speed * dt end
        if V.held(S, "right") then state.px = state.px + P.speed * dt end
      end
      state.px = math.max(P.width / 2, math.min(W - P.width / 2, state.px))
      local r = S.ball.radius
      if state.waiting then
        state.bx, state.by = state.px, PADDLE_Y - r - 1
        return
      end
      -- the ball, in small steps so that it does not pass through a brick
      local steps = math.max(1, math.ceil(math.sqrt(state.vx ^ 2 + state.vy ^ 2) * dt / 4))
      for _ = 1, steps do
        state.bx = state.bx + state.vx * dt / steps
        state.by = state.by + state.vy * dt / steps
        if state.bx < r then state.bx, state.vx = r, math.abs(state.vx); V.sound(S, "bounce") end
        if state.bx > W - r then state.bx, state.vx = W - r, -math.abs(state.vx); V.sound(S, "bounce") end
        if state.by < r then state.by, state.vy = r, math.abs(state.vy); V.sound(S, "bounce") end
        -- the paddle: the angle from where it meets it
        if state.vy > 0 and state.by + r >= PADDLE_Y and state.by + r <= PADDLE_Y + P.height
           and math.abs(state.bx - state.px) <= P.width / 2 + r then
          local k = (state.bx - state.px) / (P.width / 2)
          local a = -math.pi / 2 + math.max(-1, math.min(1, k)) * 1.05
          local v = speed(state)
          state.vx, state.vy = math.cos(a) * v, math.sin(a) * v
          state.aim = (math.random() - 0.5) * P.width * 0.6
          V.sound(S, "bounce")
        end
        if state.by > H then return lost(state) end
        for i = #state.bricks, 1, -1 do
          local b = state.bricks[i]
          if state.bx + r > b.x and state.bx - r < b.x + BW and state.by + r > b.y and state.by - r < b.y + BH then
            -- off the side it came through
            local fromSide = math.min(math.abs(state.bx - b.x), math.abs(state.bx - b.x - BW)) <
                             math.min(math.abs(state.by - b.y), math.abs(state.by - b.y - BH))
            if fromSide then state.vx = -state.vx else state.vy = -state.vy end
            b.hits = b.hits - 1
            if b.hits <= 0 then
              table.remove(state.bricks, i)
              state.score = state.score + (b.kind.points or 1)
              state.broken = state.broken + 1
              setSpeed(state)
              V.sound(S, "brick")
              if #state.bricks == 0 then
                state.ending = {won = true, age = 0}
                V.sound(S, "win")
                return
              end
            else
              V.sound(S, "crack")
            end
            break
          end
        end
      end
    end,

    draw = function(state, g)
      local c = S.colors
      g.clear(c.back)
      local backdrop = V.image(S, "backdrop")
      if backdrop then g.image(backdrop, 0, 0) end
      g.fill(0, 0, W, 4, c.wall)
      for _, b in ipairs(state.bricks) do
        local image = b.kind.image and V.image(S, b.kind.image)
        if image then
          g.image(image, b.x, b.y, {alpha = b.hits < (b.kind.hits or 1) and 0.6 or 1})
        else
          g.fill(b.x + 1, b.y + 1, BW - 2, BH - 2, b.kind.color)
          g.fill(b.x + 1, b.y + 1, BW - 2, 3, "FFFFFF30")
          if b.hits < (b.kind.hits or 1) then g.line(b.x + 6, b.y + 4, b.x + BW - 8, b.y + BH - 4, "00000080") end
        end
      end
      local image = V.image(S, "paddle")
      if image then
        g.image(image, state.px, PADDLE_Y, {anchor = "top"})
      else
        g.fill(state.px - P.width / 2, PADDLE_Y, P.width, P.height - 4, c.paddle)
        g.fill(state.px - P.width / 2, PADDLE_Y, P.width, 2, "FFFFFF40")
        g.circle(state.px - P.width / 3, PADDLE_Y + P.height - 3, 5, c.wheel, true)
        g.circle(state.px + P.width / 3, PADDLE_Y + P.height - 3, 5, c.wheel, true)
      end
      if state.bx then
        local ball = V.image(S, "ball")
        if ball then g.image(ball, state.bx, state.by, {anchor = "center"})
        else g.circle(state.bx, state.by, S.ball.radius, c.ball, true) end
      end
      V.hud(S, g, state)
      if state.ending then V.drawEnd(S, g, state.ending.won, state.score) end
    end,
  })
end)
