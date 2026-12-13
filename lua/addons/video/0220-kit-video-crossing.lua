-- kit.video.crossing: across a road and a river (0200-kit-video.lua).
--
-- The runner starts on the bottom bank. "left" and "right" (the flipper
-- buttons) step sideways, "lockbar" hops one row forward. First a road, whose
-- lanes carry things that knock the runner back (in a Western: horses and
-- stagecoaches); then a bank to rest on; then a river, whose lanes carry
-- things to stand on (logs), and the water everywhere else. On the far bank
-- bandits walk to and fro: "launch" (a gun's trigger) shoots straight up,
-- and a bandit in the runner's column falls and comes back a little later.
-- Each row reached for the first time in a crossing is a point, a bandit
-- `bandits.points`, each crossing to the far bank `homePoints`, and the next
-- crossing runs faster. A knock or a fall costs a life and starts the
-- crossing again from the bottom; the game ends when the lives or the time
-- are gone, result.score its points. Which button does what is the skin's
-- `controls`.
--
-- The skin (with its defaults):
--   name                     the video mode's name (required)
--   size = {640, 360}        the canvas; rows of rowHeight from the bottom,
--   rowHeight = 30           a strip below the bottom bank for lives and time
--   seconds = 40, lives = 3, homePoints = 10, faster = 1.15 (per crossing)
--   step = 32                a sideways step, px
--   controls = {left = {"left"}, right = {"right"}, forward = {"lockbar"},
--               shoot = {"launch"}}        buttons per action
--   bandits = {count = 3, points = 5, speed = 40, back = 2.0, reload = 0.35, at = nil}
--                            on the far bank, walking at speed px/s; back after
--                            `back` s; `at` a list of their x instead of chance
--   road = {lanes}           lanes from the bottom: {speed, gap, things = {kinds}}
--   river = {lanes}          the same for the river; speed px/s (- : to the left)
--   things = {<kind> = {width, height, color, image}} what the lanes carry
--   colors = {bank, road, line, water, runner, life, time, timeLow, hud, bandit, shot}
--   images = {backdrop, runner = {file, frames}, bandit = {file, frames}, <kind> = file}
--                            the runner's sheet: frame 1 standing, 2 hopping,
--                            3 knocked over, 4 in the water; the bandit's:
--                            1 and 2 walking, 3 hit
--   sounds = {hop, knock, splash, home, over, shot, hit_bandit}
--   style = "notice"         the scoreboard style of the points
--   (started with {demo = true} the game plays itself: it shoots a bandit
--   straight above and walks under one near on a bank, hops when the next
--   row is a bank, a road lane free there for a moment or a log with room
--   on it, steps aside to where the way ahead is open when it is not, and
--   now and then on a bank for the look of it)

local defaults = {
  size = {640, 360}, rowHeight = 30, seconds = 40, lives = 3, homePoints = 10, faster = 1.15, step = 32,
  controls = {left = {"left"}, right = {"right"}, forward = {"lockbar"}, shoot = {"launch"}},
  bandits = {count = 3, points = 5, speed = 40, back = 2.0, reload = 0.35},
  road = {
    {speed = 70, gap = {150, 260}, things = {"horse"}},
    {speed = -55, gap = {220, 320}, things = {"coach"}},
    {speed = 110, gap = {140, 240}, things = {"horse"}},
    {speed = -80, gap = {200, 300}, things = {"coach", "horse"}},
  },
  river = {
    {speed = -50, gap = {60, 120}, things = {"log_long"}},
    {speed = 70, gap = {80, 150}, things = {"log"}},
    {speed = -90, gap = {70, 130}, things = {"log_long"}},
    {speed = 60, gap = {90, 160}, things = {"log"}},
  },
  things = {
    horse = {width = 44, height = 22, color = "8A5A2A"},
    coach = {width = 96, height = 24, color = "5A2A1A"},
    log = {width = 110, height = 20, color = "7A4A22"},
    log_long = {width = 170, height = 20, color = "6A4020"},
  },
  colors = {bank = "4A6A2A", road = "8A7A5A", line = "A89A70", water = "2A5A8A", runner = "E8C080",
            life = "E8C080", time = "E0C040", timeLow = "FF3030", hud = "1A1208", bandit = "202020",
            shot = "FFF0A0"},
  images = {}, sounds = {},
  style = "notice",
}

kit.video.register("crossing", defaults, function(S)
  local W, H, RH = S.size[1], S.size[2], S.rowHeight
  local V = kit.video
  -- rows from the bottom: 0 the start bank, the road lanes, a bank, the
  -- river lanes, the top bank
  local roadFirst = 1
  local middle = roadFirst + #S.road
  local riverFirst = middle + 1
  local top = riverFirst + #S.river
  local hud = H - (top + 1) * RH       -- the strip below the bottom bank

  local function rowY(row) return H - hud - (row + 1) * RH end   -- the row's top

  local function lane(row)
    if row >= roadFirst and row < middle then return S.road[row - roadFirst + 1], "road" end
    if row >= riverFirst and row < top then return S.river[row - riverFirst + 1], "river" end
  end

  local function between(range) return range[1] + math.random() * (range[2] - range[1]) end

  -- a lane's things, spread over the canvas and beyond its edges; the lane
  -- is a loop of its own length (span), so its gaps stay as they were made
  local function fill(def)
    local things, x = {}, -W * 0.25
    while x < W * 1.25 do
      local kind = def.things[math.random(#def.things)]
      local t = S.things[kind]
      things[#things + 1] = {kind = kind, x = x, w = t.width}
      x = x + t.width + between(def.gap)
    end
    things.span = x + W * 0.25
    return things
  end

  local function is(action, name)
    for _, button in ipairs(S.controls[action] or {}) do if button == name then return true end end
    return false
  end

  local function placeBandits(state)
    state.bandits = {}
    local B = S.bandits
    for i = 1, B.count do
      local x = B.at and B.at[i] or (W * (i - 0.5) / B.count + (math.random() - 0.5) * 60)
      state.bandits[i] = {x = x, dir = (i % 2 == 0) and -1 or 1, downFor = 0}
    end
  end

  local function shoot(state)
    if state.down or state.doneIn or state.reload > 0 then return end
    state.reload = S.bandits.reload
    state.shot = {x = state.x, from = state.row, age = 0}
    V.sound(S, "shot")
    for _, b in ipairs(state.bandits) do
      if b.downFor <= 0 and math.abs(b.x - state.x) <= 14 then
        b.downFor = S.bandits.back
        state.score = state.score + S.bandits.points
        state.banditsHit = state.banditsHit + 1
        V.sound(S, "hit_bandit")
        return
      end
    end
  end

  local function restart(state)
    state.row, state.x = 0, W / 2
    state.best = 0
    state.hop = 0
  end

  local function lose(state, how)
    state.lives = state.lives - 1
    state.down = {how = how, age = 0, row = state.row, x = state.x}
    V.sound(S, how == "water" and "splash" or "knock")
    if state.lives <= 0 then
      state.doneIn = 1.0
      V.sound(S, "over")
    end
  end

  local function hopTo(state, row, x)
    if state.down or state.doneIn then return end
    state.row = math.max(0, math.min(top, row))
    state.x = math.max(12, math.min(W - 12, x))
    state.hop = 0.12
    V.sound(S, "hop")
    if state.row > state.best then
      state.score = state.score + (state.row - state.best)
      state.best = state.row
    end
    if state.row == top then
      state.score = state.score + S.homePoints
      state.crossings = state.crossings + 1
      state.speed = state.speed * S.faster
      V.sound(S, "home")
      restart(state)
    end
  end

  -- The demo: shoots a bandit straight above, and hops forward when the
  -- next row is a bank, a road lane free there for a moment, or a log with
  -- room on it; it waits otherwise.
  local function free(state, row, x, seconds)
    local def = lane(row)
    for _, thing in ipairs(state.lanes[row]) do
      for t = 0, seconds, 0.1 do
        local tx = thing.x + def.speed * state.speed * t
        if x + 14 >= tx and x - 14 <= tx + thing.w then return false end
      end
    end
    return true
  end
  local function onLog(state, row, x)
    for _, thing in ipairs(state.lanes[row]) do
      if x >= thing.x + 12 and x <= thing.x + thing.w - 12 then return true end
    end
    return false
  end
  -- Whether the runner may stand at x in its row (a bank; a road lane free
  -- for a moment; a log with room).
  local function safe(state, row, x)
    local _, kind = lane(row)
    if kind == "road" then return free(state, row, x, 0.5) end
    if kind == "river" then return onLog(state, row, x) end
    return x >= 12 and x <= W - 12
  end
  local function ahead(state, x)
    local next = state.row + 1
    local _, kind = lane(next)
    return kind == nil or (kind == "road" and free(state, next, x, 0.8))
           or (kind == "river" and onLog(state, next, x))
  end
  local function demoStep(state, dt)
    state.think = (state.think or 0.6) - dt
    if state.think > 0 or state.down or state.doneIn or state.hop > 0 then return end
    state.think = 0.15
    -- a bandit straight above: shoot; one near, on a bank: walk under it
    local _, here = lane(state.row)
    local target
    for _, b in ipairs(state.bandits) do
      if b.downFor <= 0 then
        if math.abs(b.x - state.x) <= 10 and state.reload <= 0 then return shoot(state) end
        if not target or math.abs(b.x - state.x) < math.abs(target.x - state.x) then target = b end
      end
    end
    if here == nil and target and state.reload <= 0 and math.abs(target.x - state.x) < 3 * S.step then
      local dx = target.x > state.x and S.step or -S.step
      if safe(state, state.row, state.x + dx) then return hopTo(state, state.row, state.x + dx) end
    end
    if ahead(state, state.x) then return hopTo(state, state.row + 1, state.x) end
    -- blocked: a step aside, to where the way ahead is open
    for _, dx in ipairs(math.random() < 0.5 and {-S.step, S.step} or {S.step, -S.step}) do
      local x = state.x + dx
      if safe(state, state.row, x) and ahead(state, x) then return hopTo(state, state.row, x) end
    end
    -- now and then a step on a bank, for the look of it
    if here == nil and math.random() < 0.15 then
      local x = state.x + (math.random() < 0.5 and -S.step or S.step)
      if safe(state, state.row, x) then return hopTo(state, state.row, x) end
    end
  end

  local function drawThing(g, thing, y)
    local t = S.things[thing.kind]
    local image = t.image or V.image(S, thing.kind)
    if image then
      g.image(image, thing.x, y + (RH - t.height) / 2, {flip = thing.vx and thing.vx < 0})
    else
      g.fill(thing.x, y + (RH - t.height) / 2, t.width, t.height, t.color)
    end
  end

  video.define(S.name, {
    size = S.size,
    folder = S.folder,   -- the pictures' and sounds' folder, when not the name's
    seconds = S.seconds + (S.grace or 2),
    images = V.images(S),

    load = function(state, options)
      state.demo = options.demo and true or nil
      state.score, state.crossings, state.speed, state.banditsHit = 0, 0, 1, 0
      state.reload = 0
      placeBandits(state)
      state.lives = options.lives or S.lives
      state.left = S.seconds
      state.lanes = {}
      for row = roadFirst, top - 1 do
        local def = lane(row)
        if def then state.lanes[row] = fill(def) end
      end
      restart(state)
    end,

    button = function(state, name, down)
      if not down or state.demo then return end
      if is("forward", name) then hopTo(state, state.row + 1, state.x)
      elseif is("left", name) then hopTo(state, state.row, state.x - S.step)
      elseif is("right", name) then hopTo(state, state.row, state.x + S.step)
      elseif is("shoot", name) then shoot(state) end
    end,

    update = function(state, dt)
      if state.demo then demoStep(state, dt) end
      state.left = math.max(0, state.left - dt)
      if state.left <= 0 and not state.doneIn then state.doneIn = 0.3 end
      state.hop = math.max(0, state.hop - dt)
      state.reload = math.max(0, state.reload - dt)
      if state.shot then
        state.shot.age = state.shot.age + dt
        if state.shot.age > 0.12 then state.shot = nil end
      end
      for _, b in ipairs(state.bandits) do
        if b.downFor > 0 then
          b.downFor = b.downFor - dt
        else
          b.x = b.x + b.dir * S.bandits.speed * state.speed * dt
          if b.x < 16 or b.x > W - 16 then b.dir = -b.dir end
          b.x = math.max(16, math.min(W - 16, b.x))
          b.walk = (b.walk or 0) + dt
        end
      end
      -- the lanes move, and wrap
      for row, things in pairs(state.lanes) do
        local vx = lane(row).speed * state.speed
        local span = things.span
        for _, thing in ipairs(things) do
          thing.x = thing.x + vx * dt
          thing.vx = vx
          if vx > 0 and thing.x > span - W * 0.25 then thing.x = thing.x - span end
          if vx < 0 and thing.x + thing.w < -W * 0.25 then thing.x = thing.x + span end
        end
      end
      if state.down then
        state.down.age = state.down.age + dt
        if state.down.age > 0.8 and not state.doneIn then
          state.down = nil
          restart(state)
        end
      elseif not state.doneIn then
        local def, kind = lane(state.row)
        if kind then
          local under
          for _, thing in ipairs(state.lanes[state.row]) do
            if state.x >= thing.x and state.x <= thing.x + thing.w then under = thing end
          end
          if kind == "road" and under then
            lose(state, "knock")
          elseif kind == "river" then
            if not under then
              lose(state, "water")
            else
              -- carried by the log, and lost off its edge
              state.x = state.x + def.speed * state.speed * dt
              if state.x < 0 or state.x > W then lose(state, "water") end
            end
          end
        end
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
        g.clear(S.colors.hud)
        g.fill(0, rowY(0), W, RH, S.colors.bank)
        g.fill(0, rowY(middle - 1), W, #S.road * RH, S.colors.road)
        for row = roadFirst, middle - 2 do
          for x = 0, W, 48 do g.fill(x, rowY(row) - 1, 24, 2, S.colors.line) end
        end
        g.fill(0, rowY(middle), W, RH, S.colors.bank)
        g.fill(0, rowY(top - 1), W, #S.river * RH, S.colors.water)
        g.fill(0, rowY(top), W, RH, S.colors.bank)
      end
      for row, things in pairs(state.lanes) do
        for _, thing in ipairs(things) do drawThing(g, thing, rowY(row)) end
      end
      -- the bandits on the far bank, and the shot
      local bandit = V.image(S, "bandit")
      local by = rowY(top) + RH / 2
      for _, b in ipairs(state.bandits) do
        if bandit then
          local frame = b.downFor > 0 and 3 or (1 + math.floor((b.walk or 0) * 6) % 2)
          if b.downFor <= 0 or b.downFor > S.bandits.back - 0.6 then
            g.image(bandit, b.x, by, {anchor = "center", frame = frame, flip = b.dir < 0})
          end
        elseif b.downFor <= 0 then
          g.fill(b.x - 6, by - 8, 12, 16, S.colors.bandit)
          g.fill(b.x - 10, by - 12, 20, 4, S.colors.bandit)
        elseif b.downFor > S.bandits.back - 0.6 then
          g.fill(b.x - 8, by + 4, 16, 6, S.colors.bandit)   -- fallen
        end
      end
      if state.shot then
        local sx = state.shot.x
        g.blend("add")
        g.fill(sx - 1, rowY(top) + RH / 2, 2, rowY(state.shot.from) - rowY(top), S.colors.shot)
        g.circle(sx, rowY(state.shot.from) + 4, 6, S.colors.shot, true)
        g.blend("normal")
      end
      -- the runner
      local d = state.down
      local row, x = d and d.row or state.row, d and d.x or state.x
      local y = rowY(row) + RH / 2
      local runner = V.image(S, "runner")
      if runner then
        local frame = d and (d.how == "water" and 4 or 3) or (state.hop > 0 and 2 or 1)
        g.image(runner, x, y, {anchor = "center", frame = frame, alpha = d and math.max(0, 1 - d.age) or 1})
      elseif not (d and d.how == "water" and d.age > 0.2) then
        local lift = state.hop > 0 and 3 or 0
        g.circle(x, y - lift, 9, d and "C04040" or S.colors.runner, true)
        g.fill(x - 11, y - 12 - lift, 22, 4, d and "802020" or "3A2010")   -- the hat
      end
      if d and d.how == "water" then g.circle(x, y, 6 + d.age * 30, "C0E0FF") end
      -- lives, time, points
      for i = 1, state.lives do g.circle(10 + i * 18, H - hud / 2, 6, S.colors.life, true) end
      g.fill(W / 2 - 120, H - hud / 2 - 3, 240, 6, "3A2818")
      g.fill(W / 2 - 120, H - hud / 2 - 3, 240 * state.left / S.seconds, 6,
             state.left < 5 and S.colors.timeLow or S.colors.time)
      g.text(tostring(state.score), W - 10, H - hud - 2, {size = math.max(16, hud), align = "right", style = S.style})
    end,
  })
end)
