-- kit.video.ride: a ride along a canyon trail (0200-kit-video.lua).
--
-- The trail scrolls down the canyon; the rider is near the bottom. "left"
-- and "right" (held) steer between the canyon walls, "jump" leaps over the
-- small things on the trail (rocks, a fallen fence) for a moment, "shoot"
-- fires up the trail at the bandits riding there. A big thing (a wagon, a
-- boulder, a cactus), a bandit or a wall costs a life; a small thing too,
-- unless jumped. The distance ridden is the points, each bandit shot more;
-- the ride gets faster. Lasting the time wins; the lives gone end it.
--
-- The skin (with its defaults):
--   name                      the video mode's name (required)
--   size = {640, 360}
--   seconds = 45, lives = 3
--   speed = {120, 220}        px a second down the canyon, at first and at
--                             the end of the time
--   steer = 200               px a second sideways
--   jump = 0.7                seconds in the air
--   reload = 0.35             seconds between shots
--   trail = {160, 360}        the trail's width, narrowest and widest
--   things = {                what lies on the trail, by chance
--     {kind = "rock", small = true, width = 26, height = 18, chance = 3, color = "8A7A6A"},
--     {kind = "fence", small = true, width = 60, height = 12, chance = 1, color = "8A5A2A"},
--     {kind = "boulder", width = 40, height = 36, chance = 2, color = "6A5A4A"},
--     {kind = "cactus", width = 22, height = 40, chance = 2, color = "3A7A3A"},
--     {kind = "wagon", width = 46, height = 70, chance = 1, color = "7A3A1A"}}
--   gap = {70, 160}           px between two things
--   bandits = {chance = 0.25, speed = 60, points = 25, width = 24, height = 36}
--                             a bandit rides up instead of a thing, slower
--                             than the trail, weaving
--   points = 1                for every 10 px ridden
--   controls = {left = {"left"}, right = {"right"}, jump = {"lockbar"},
--               shoot = {"launch"}}
--   colors = {canyon, wall, trail, rider, horse, bandit, shot, hud, life,
--             time, timeLow}
--   images = {rider = {file, frames} (riding, riding, jumping, down),
--             bandit = {file, frames} (riding, riding, hit), <kind> = file}
--   sounds = {shot, hit, jump, crash, win, lose}
--   texts = {win, lose}, style = "notice"
--   (started with {demo = true} the game plays itself)

local defaults = {
  grace = 4,   -- seconds past the time for the end's picture, before the engine's limit
  size = {640, 360}, seconds = 45, lives = 3,
  speed = {120, 220}, steer = 200, jump = 0.7, reload = 0.35,
  trail = {160, 360},
  things = {
    {kind = "rock", small = true, width = 26, height = 18, chance = 3, color = "8A7A6A"},
    {kind = "fence", small = true, width = 60, height = 12, chance = 1, color = "8A5A2A"},
    {kind = "boulder", width = 40, height = 36, chance = 2, color = "6A5A4A"},
    {kind = "cactus", width = 22, height = 40, chance = 2, color = "3A7A3A"},
    {kind = "wagon", width = 46, height = 70, chance = 1, color = "7A3A1A"},
  },
  gap = {70, 160},
  bandits = {chance = 0.25, speed = 60, points = 25, width = 24, height = 36},
  points = 1,
  controls = {left = {"left"}, right = {"right"}, jump = {"lockbar"}, shoot = {"launch"}},
  colors = {canyon = "8A4A2A", wall = "6A3418", trail = "C8A070", rider = "E8C080", horse = "6A3A1A",
            bandit = "202020", shot = "FFF0A0", hud = "00000080", life = "E8C080", time = "E0C040",
            timeLow = "FF3030"},
  images = {}, sounds = {},
  texts = {win = "SAFE IN TOWN", lose = "THROWN OFF"},
  style = "notice",
}

kit.video.register("ride", defaults, function(S)
  local W, H = S.size[1], S.size[2]
  local V = kit.video
  local RIDER_Y = H - 90
  local RW, RH = 22, 40

  local function lerp(a, b, k) return a + (b - a) * k end

  -- the trail's middle and width at a height on the screen: a slow wave
  local function trailAt(state, y)
    local d = state.dist + (H - y)
    local mid = W / 2 + math.sin(d / 420) * W * 0.18 + math.sin(d / 157) * W * 0.04
    local width = lerp(S.trail[1], S.trail[2], 0.5 + 0.5 * math.sin(d / 900))
    return mid, width
  end

  local function pickThing()
    local sum = 0
    for _, t in ipairs(S.things) do sum = sum + (t.chance or 1) end
    local r = math.random() * sum
    for _, t in ipairs(S.things) do
      r = r - (t.chance or 1)
      if r <= 0 then return t end
    end
    return S.things[1]
  end

  local function spawn(state)
    local y = -80
    local mid, width = trailAt(state, y)
    if math.random() < S.bandits.chance then
      local B = S.bandits
      state.bandits[#state.bandits + 1] = {x = mid + (math.random() - 0.5) * (width - 60), y = y,
                                           w = B.width, h = B.height, phase = math.random() * 6}
    else
      local kind = pickThing()
      state.things[#state.things + 1] = {kind = kind, x = mid + (math.random() - 0.5) * (width - kind.width - 20),
                                         y = y, w = kind.width, h = kind.height}
    end
    state.nextIn = lerp(S.gap[1], S.gap[2], math.random())
  end

  local function crash(state)
    if state.down or state.ending then return end
    state.lives = state.lives - 1
    state.down = 1.2
    V.sound(S, "crash")
    if state.lives <= 0 then
      state.ending = {won = false, age = 0}
      V.sound(S, "lose")
    end
  end

  local function shoot(state)
    if state.reload > 0 or state.down then return end
    state.reload = S.reload
    state.shots[#state.shots + 1] = {x = state.x, y = RIDER_Y - RH / 2}
    V.sound(S, "shot")
  end

  local function jump(state)
    if state.air > 0 or state.down then return end
    state.air = S.jump
    V.sound(S, "jump")
  end

  local function overlaps(a, ax, ay, bx, by, bw, bh)
    return math.abs(ax - bx) * 2 < a.w + bw and math.abs(ay - by) * 2 < a.h + bh
  end

  -- The demo: shoots a bandit ahead in its column, jumps a small thing just
  -- ahead, and steers to the side with the most room before a big one; it
  -- keeps to the trail's middle otherwise.
  local function demoStep(state)
    local x = state.x
    local goal
    local mid = trailAt(state, RIDER_Y)
    goal = mid
    for _, b in ipairs(state.bandits) do
      if not b.hit and b.y < RIDER_Y and b.y > 0 then
        if math.abs(b.x - x) < 10 then shoot(state) end
        if b.y > RIDER_Y - 220 then goal = b.x end
      end
    end
    for _, t in ipairs(state.things) do
      local ahead = RIDER_Y - t.y
      if ahead > 0 and ahead < 200 and math.abs(t.x - x) * 2 < t.w + RW + 16 then
        if t.kind.small then
          if ahead < 60 then jump(state) end
        else
          local m, width = trailAt(state, t.y)
          local leftRoom = (t.x - t.w / 2) - (m - width / 2)
          local rightRoom = (m + width / 2) - (t.x + t.w / 2)
          goal = leftRoom > rightRoom and (t.x - t.w / 2 - RW) or (t.x + t.w / 2 + RW)
        end
      end
    end
    state.steerTo = goal
  end

  video.define(S.name, {
    size = S.size,
    folder = S.folder,   -- the pictures' and sounds' folder, when not the name's
    seconds = S.seconds + (S.grace or 2),
    images = V.images(S),

    load = function(state, options)
      state.demo = options.demo and true or nil
      state.dist, state.score, state.lives, state.left = 0, 0, S.lives, S.seconds
      state.x = W / 2
      state.air, state.reload, state.nextIn = 0, 0, 120
      state.things, state.bandits, state.shots = {}, {}, {}
      state.t = 0
    end,

    button = function(state, name, down)
      if not down or state.demo or state.ending then return end
      local action = V.action(S, name)
      if action == "jump" then jump(state)
      elseif action == "shoot" then shoot(state) end
    end,

    update = function(state, dt)
      state.t = state.t + dt
      if state.ending then
        state.ending.age = state.ending.age + dt
        if state.ending.age > 2 then video.finish(state.score, {won = state.ending.won}) end
        return
      end
      state.left = state.left - dt
      if state.left <= 0 then
        state.ending = {won = true, age = 0}
        V.sound(S, "win")
        return
      end
      local speed = lerp(S.speed[1], S.speed[2], 1 - state.left / S.seconds)
      local dy = speed * dt
      state.dist = state.dist + dy
      state.ridden = (state.ridden or 0) + dy
      while state.ridden >= 10 do
        state.ridden = state.ridden - 10
        state.score = state.score + S.points
      end
      state.reload = math.max(0, state.reload - dt)
      state.air = math.max(0, state.air - dt)
      if state.down then
        state.down = state.down - dt
        if state.down <= 0 then
          state.down = nil
          state.x = trailAt(state, RIDER_Y)
        end
      end
      -- steering
      if state.demo then
        demoStep(state)
        local d = (state.steerTo or state.x) - state.x
        if math.abs(d) > 3 then state.x = state.x + (d > 0 and 1 or -1) * S.steer * dt end
      else
        if V.held(S, "left") then state.x = state.x - S.steer * dt end
        if V.held(S, "right") then state.x = state.x + S.steer * dt end
      end
      -- what comes down the trail
      state.nextIn = state.nextIn - dy
      if state.nextIn <= 0 then spawn(state) end
      for i = #state.things, 1, -1 do
        local t = state.things[i]
        t.y = t.y + dy
        if t.y > H + 80 then table.remove(state.things, i) end
      end
      for i = #state.bandits, 1, -1 do
        local b = state.bandits[i]
        b.y = b.y + dy - (b.hit and 0 or S.bandits.speed * dt)
        if not b.hit then
          b.x = b.x + math.sin(state.t * 2 + b.phase) * 40 * dt
          local m, width = trailAt(state, b.y)
          b.x = math.max(m - width / 2 + 16, math.min(m + width / 2 - 16, b.x))
        end
        if b.y > H + 80 then table.remove(state.bandits, i) end
      end
      for i = #state.shots, 1, -1 do
        local s = state.shots[i]
        s.y = s.y - 480 * dt
        local gone = s.y < -10
        for _, b in ipairs(state.bandits) do
          if not gone and not b.hit and math.abs(s.x - b.x) * 2 < b.w + 6 and math.abs(s.y - b.y) * 2 < b.h then
            b.hit = true
            state.score = state.score + S.bandits.points
            V.sound(S, "hit")
            gone = true
          end
        end
        for _, t in ipairs(state.things) do
          if not gone and not t.kind.small and math.abs(s.x - t.x) * 2 < t.w and math.abs(s.y - t.y) * 2 < t.h then
            gone = true   -- a shot into a boulder
          end
        end
        if gone then table.remove(state.shots, i) end
      end
      -- what the rider meets
      if not state.down then
        local me = {w = RW, h = RH}
        local mid, width = trailAt(state, RIDER_Y)
        if state.x - RW / 2 < mid - width / 2 or state.x + RW / 2 > mid + width / 2 then crash(state) end
        for _, t in ipairs(state.things) do
          if overlaps(me, state.x, RIDER_Y, t.x, t.y, t.w, t.h) and not (t.kind.small and state.air > 0) then
            crash(state)
          end
        end
        for _, b in ipairs(state.bandits) do
          if not b.hit and overlaps(me, state.x, RIDER_Y, b.x, b.y, b.w, b.h) then crash(state) end
        end
      end
    end,

    draw = function(state, g)
      local c = S.colors
      g.clear(c.canyon)
      -- the trail, in bands
      for y = 0, H, 12 do
        local mid, width = trailAt(state, y + 6)
        g.fill(mid - width / 2 - 10, y, width + 20, 12, c.wall)
        g.fill(mid - width / 2, y, width, 12, c.trail)
        if (math.floor((state.dist + H - y) / 24) % 2) == 0 then
          g.fill(mid - width / 2 + 8, y + 4, 3, 3, "00000020")
          g.fill(mid + width / 4, y + 8, 2, 2, "00000020")
        end
      end
      for _, t in ipairs(state.things) do
        local image = V.image(S, t.kind.kind)
        if image then
          g.image(image, t.x, t.y, {anchor = "center"})
        else
          g.fill(t.x - t.w / 2, t.y - t.h / 2, t.w, t.h, t.kind.color)
          g.fill(t.x - t.w / 2, t.y - t.h / 2, t.w, 3, "FFFFFF30")
          if t.kind.small then g.fill(t.x - t.w / 2, t.y + t.h / 2 - 3, t.w, 3, "00000040") end
        end
      end
      for _, b in ipairs(state.bandits) do
        local image = V.image(S, "bandit")
        if image then
          g.image(image, b.x, b.y, {anchor = "center", frame = b.hit and 3 or (1 + math.floor(state.t * 6) % 2)})
        elseif not b.hit then
          g.fill(b.x - 8, b.y - 4, 16, 22, c.horse)
          g.fill(b.x - 5, b.y - 16, 10, 14, c.bandit)
          g.fill(b.x - 8, b.y - 18, 16, 3, c.bandit)
        else
          g.fill(b.x - 12, b.y, 24, 8, c.bandit)
        end
      end
      for _, s in ipairs(state.shots) do g.fill(s.x - 1.5, s.y - 6, 3, 12, c.shot) end
      -- the rider: bigger in the air, blinking after a fall
      local blink = state.down and math.floor(state.t * 10) % 2 == 0
      if not blink then
        local k = state.air > 0 and 1 + 0.3 * math.sin(math.pi * (1 - state.air / S.jump)) or 1
        local image = V.image(S, "rider")
        if image then
          g.image(image, state.x, RIDER_Y, {anchor = "center", scale = k,
                                            frame = state.down and 4 or state.air > 0 and 3 or (1 + math.floor(state.t * 8) % 2)})
        else
          if state.air > 0 then g.circle(state.x, RIDER_Y + 18, 12, "00000040", true) end
          g.fill(state.x - 9 * k, RIDER_Y - 8 * k, 18 * k, 30 * k, c.horse)
          g.fill(state.x - 3 * k, RIDER_Y - 18 * k, 6 * k, 8 * k, c.horse)
          g.fill(state.x - 6 * k, RIDER_Y - 2 * k, 12 * k, 12 * k, c.rider)
          g.fill(state.x - 8 * k, RIDER_Y - 4 * k, 16 * k, 3 * k, "3A2818")
        end
      end
      V.hud(S, g, state)
      if state.ending then V.drawEnd(S, g, state.ending.won, state.score) end
    end,
  })
end)
