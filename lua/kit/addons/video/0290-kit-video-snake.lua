-- kit.video.snake: a rattlesnake in the desert (0200-kit-video.lua).
--
-- The snake crawls on by itself, a cell at a time; "left" and "right" turn
-- it a quarter, to its own left or right (two buttons are enough). It eats
-- the eggs lying about and grows a cell for each; it crawls faster as it
-- grows. A rock at the edge or its own body costs a life (it starts again,
-- short); a length of `goal` wins, the lives gone or the time end it. Each
-- egg is worth its points.
--
-- The skin (with its defaults):
--   name                      the video mode's name (required)
--   size = {640, 360}
--   cell = 16                 px; the field is the canvas above the bottom line
--   seconds = 75, lives = 3, goal = 25, start = 4 (cells long)
--   step = {0.16, 0.07}       seconds a cell at first, and at the goal
--   eggs = 2                  lying about at once
--   points = 1
--   rocks = 6                 rocks lying in the field, by chance
--   controls = {left = {"left"}, right = {"right"}}
--   colors = {sand, dots, edge, snake, belly, head, egg, rock, hud, life,
--             time, timeLow}
--   images = {backdrop, egg, rock, head, body}
--   sounds = {turn, eat, hit, win, lose}
--   texts = {win, lose}, style = "notice"
--   (started with {demo = true} the game plays itself)

local defaults = {
  grace = 4,   -- seconds past the time for the end's picture, before the engine's limit
  size = {640, 360}, cell = 16, seconds = 75, lives = 3, goal = 25, start = 4,
  step = {0.16, 0.07}, eggs = 2, points = 1, rocks = 6,
  controls = {left = {"left"}, right = {"right"}},
  colors = {sand = "D8B880", dots = "C0A068", edge = "8A6A40", snake = "7A6A30", belly = "C8B070",
            head = "5A4A20", egg = "F0E8D8", rock = "7A7068", hud = "00000080", life = "E8C080",
            time = "E0C040", timeLow = "FF3030"},
  images = {}, sounds = {},
  texts = {win = "A FULL RATTLER", lose = "BITTEN THE DUST"},
  style = "notice",
}

-- the directions, clockwise: up, right, down, left
local DX = {0, 1, 0, -1}
local DY = {-1, 0, 1, 0}

kit.video.register("snake", defaults, function(S)
  local W, H = S.size[1], S.size[2]
  local V = kit.video
  local CS = S.cell
  local CW = math.floor(W / CS)
  local CH = math.floor((H - 32) / CS)
  local OX = math.floor((W - CW * CS) / 2)

  local function key(x, y) return y * CW + x end

  local function blocked(state, x, y)
    if x < 0 or y < 0 or x >= CW or y >= CH then return true end
    if state.rocks[key(x, y)] then return true end
    return state.body[key(x, y)] ~= nil
  end

  local function placeEgg(state)
    for _ = 1, 200 do
      local x, y = math.random(0, CW - 1), math.random(0, CH - 1)
      if not blocked(state, x, y) and not state.eggs[key(x, y)] then
        state.eggs[key(x, y)] = true
        return
      end
    end
  end

  local function restart(state)
    state.snake, state.body = {}, {}
    local x, y = math.floor(CW / 2), math.floor(CH / 2)
    for i = 0, S.start - 1 do
      local c = {x = x - i, y = y}
      state.snake[#state.snake + 1] = c
      state.body[key(c.x, c.y)] = (state.body[key(c.x, c.y)] or 0) + 1
    end
    state.dir, state.turn = 2, 0
    state.wait = 0.6
  end

  local function stepTime(state)
    local k = math.min(1, (#state.snake - S.start) / math.max(1, S.goal - S.start))
    return S.step[1] + (S.step[2] - S.step[1]) * k
  end

  -- The demo: the shortest way to an egg that does not run into the body or
  -- a rock (a search over the field), else any free cell ahead.
  local function demoTurn(state)
    local head = state.snake[1]
    local from, queue = {[key(head.x, head.y)] = {d = nil}}, {{x = head.x, y = head.y}}
    local found
    local i = 1
    while queue[i] and not found do
      local c = queue[i]
      i = i + 1
      for d = 1, 4 do
        local first = from[key(c.x, c.y)].d or d
        if not (c.x == head.x and c.y == head.y and (d - state.dir) % 4 == 2) then   -- no turning back
          local nx, ny = c.x + DX[d], c.y + DY[d]
          if not blocked(state, nx, ny) and not from[key(nx, ny)] then
            from[key(nx, ny)] = {d = first}
            if state.eggs[key(nx, ny)] then found = first break end
            queue[#queue + 1] = {x = nx, y = ny}
          end
        end
      end
    end
    local want = found
    if not want then
      for _, d in ipairs({state.dir, state.dir % 4 + 1, (state.dir + 2) % 4 + 1}) do
        if not blocked(state, head.x + DX[d], head.y + DY[d]) then want = d break end
      end
    end
    if want and want ~= state.dir then
      state.turn = ((want - state.dir) % 4 == 1) and 1 or -1
    end
  end

  local function crawl(state)
    if state.demo then demoTurn(state) end
    if state.turn ~= 0 then
      state.dir = (state.dir - 1 + state.turn) % 4 + 1
      state.turn = 0
    end
    local head = state.snake[1]
    local nx, ny = head.x + DX[state.dir], head.y + DY[state.dir]
    local tail = state.snake[#state.snake]
    local eating = state.eggs[key(nx, ny)]
    -- the tail moves away this step, unless it grows
    if not eating then state.body[key(tail.x, tail.y)] = state.body[key(tail.x, tail.y)] - 1 end
    if not eating and state.body[key(tail.x, tail.y)] == 0 then state.body[key(tail.x, tail.y)] = nil end
    if blocked(state, nx, ny) then
      state.lives = state.lives - 1
      state.hit = {x = nx, y = ny, age = 0}
      V.sound(S, "hit")
      if state.lives <= 0 then
        state.ending = {won = false, age = 0}
        V.sound(S, "lose")
      else
        restart(state)
      end
      return
    end
    table.insert(state.snake, 1, {x = nx, y = ny})
    state.body[key(nx, ny)] = (state.body[key(nx, ny)] or 0) + 1
    if eating then
      state.eggs[key(nx, ny)] = nil
      state.score = state.score + S.points
      V.sound(S, "eat")
      if #state.snake >= S.goal then
        state.ending = {won = true, age = 0}
        V.sound(S, "win")
        return
      end
      placeEgg(state)
    else
      table.remove(state.snake)
    end
  end

  video.define(S.name, {
    size = S.size,
    folder = S.folder,   -- the pictures' and sounds' folder, when not the name's
    seconds = S.seconds + (S.grace or 2),
    images = V.images(S),

    load = function(state, options)
      state.demo = options.demo and true or nil
      state.score, state.lives, state.left = 0, S.lives, S.seconds
      state.rocks, state.eggs = {}, {}
      for _ = 1, S.rocks do
        local x, y = math.random(1, CW - 2), math.random(1, CH - 2)
        if math.abs(y - math.floor(CH / 2)) > 1 then state.rocks[key(x, y)] = true end
      end
      restart(state)
      for _ = 1, S.eggs do placeEgg(state) end
      state.clock = 0
    end,

    button = function(state, name, down)
      if not down or state.demo or state.ending then return end
      local action = V.action(S, name)
      if action == "left" then state.turn = -1; V.sound(S, "turn")
      elseif action == "right" then state.turn = 1; V.sound(S, "turn") end
    end,

    update = function(state, dt)
      if state.hit then
        state.hit.age = state.hit.age + dt
        if state.hit.age > 0.5 then state.hit = nil end
      end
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
      if state.wait > 0 then
        state.wait = state.wait - dt
        return
      end
      state.clock = state.clock + dt
      local step = stepTime(state)
      while state.clock >= step and not state.ending do
        state.clock = state.clock - step
        crawl(state)
      end
    end,

    draw = function(state, g)
      local c = S.colors
      g.clear(c.edge)
      local backdrop = V.image(S, "backdrop")
      if backdrop then
        g.image(backdrop, 0, 0)
      else
        g.fill(OX, 0, CW * CS, CH * CS, c.sand)
        for i = 0, 60 do   -- the sand's grain, the same every frame
          g.fill(OX + (i * 97) % (CW * CS), (i * 53) % (CH * CS), 2, 2, c.dots)
        end
      end
      for k in pairs(state.rocks) do
        local x, y = OX + (k % CW) * CS, math.floor(k / CW) * CS
        local image = V.image(S, "rock")
        if image then g.image(image, x, y) else
          g.circle(x + CS / 2, y + CS / 2, CS / 2, c.rock, true)
          g.circle(x + CS / 2 - 2, y + CS / 2 - 2, CS / 5, "FFFFFF30", true)
        end
      end
      for k in pairs(state.eggs) do
        local x, y = OX + (k % CW) * CS, math.floor(k / CW) * CS
        local image = V.image(S, "egg")
        if image then g.image(image, x, y) else
          g.circle(x + CS / 2, y + CS / 2 + 1, CS / 2 - 3, c.egg, true)
        end
      end
      local n = #state.snake
      for i = n, 1, -1 do
        local s = state.snake[i]
        local x, y = OX + s.x * CS, s.y * CS
        local w = i == n and CS / 2 - 3 or CS / 2 - 1
        if i == 1 then
          local image = V.image(S, "head")
          if image then g.image(image, x + CS / 2, y + CS / 2, {anchor = "center", rotation = (state.dir - 1) * 90})
          else
            g.circle(x + CS / 2, y + CS / 2, CS / 2, c.head, true)
            g.fill(x + CS / 2 + DX[state.dir] * 4 - 1, y + CS / 2 + DY[state.dir] * 4 - 1, 3, 3, "000000")
          end
        else
          g.circle(x + CS / 2, y + CS / 2, w, c.snake, true)
          if i % 2 == 0 then g.circle(x + CS / 2, y + CS / 2, w / 2, c.belly, true) end
        end
      end
      if state.hit then
        g.circle(OX + state.hit.x * CS + CS / 2, state.hit.y * CS + CS / 2, 6 + state.hit.age * 30, "FF303080", false)
      end
      g.text(n .. "/" .. S.goal, OX + 8, 4, {size = 22, align = "left", style = S.style})
      V.hud(S, g, state)
      if state.ending then V.drawEnd(S, g, state.ending.won, state.score) end
    end,
  })
end)
